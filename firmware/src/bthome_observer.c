#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net_buf.h>
#include <zephyr/spinlock.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <zmk/activity.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>

#include "bthome_observer.h"
#include "bthome_parse.h"

LOG_MODULE_REGISTER(bthome_observer, CONFIG_ZMK_LOG_LEVEL);

// Receives BTHome v2 advertisements from the devices in the devicetree and
// hands their values to the subscriptions (include/bthome_observer.h).
//
// It scans while ZMK is active and stops when it goes idle, so light and deep
// sleep cost nothing. The scan is passive. Mostly it is duty-cycled
// (CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_SCAN_*), which hears any one
// advertisement only about 10 % of the time: enough to keep values current,
// but a device advertising once a second can go unheard for 10 s or more. So
// for a few seconds when a value is likely to be wanted or about to change,
// after waking and after a button press (bthome_observer_boost()), it scans
// continuously, and hears the first advertisement.
//
// The scan callback runs on the Bluetooth RX thread. It drops other devices
// at once, skips a packet identical to the last one (a device repeats each
// packet, and resends unchanged values), and otherwise stores each
// subscription's value and marks it pending. Callbacks then run on the system
// work queue, with the latest value of each.

#define DT_DRV_COMPAT universal_remote_bthome_device

#define BTHOME_UUID 0xfcd2
// The device info byte after the UUID: the version in bits 5-7, and bit 0 set
// for an encrypted packet.
#define BTHOME_VERSION(info) (((info) >> 5) & 0x7)
#define BTHOME_ENCRYPTED BIT(0)

// The UUID and the device info byte, ahead of the objects.
#define BTHOME_HEADER_LEN 3

// Long enough for any service data in a legacy advertisement. A longer one,
// from an extended advertisement, is parsed every time instead.
#define LAST_PAYLOAD_MAX 29

#define SCAN_RETRY K_MSEC(100)
#define SCAN_START_RETRY K_SECONDS(1)

// struct bthome_observer_sub_state flags.
enum {
    SUB_HAS_VALUE,
    SUB_STALE,
    SUB_PENDING,
};

struct bthome_observer_device_state {
    int64_t last_seen;
    bool stale;
    bool warned_encrypted;
    uint8_t last_len;
    uint8_t last[LAST_PAYLOAD_MAX];
};

// The address as printed, most significant byte first, reversed into
// bt_addr_t order. The indices must be literals: devicetree macros paste them
// into names, so an expression such as 5 - i would not be evaluated.
#define ADDRESS_BYTE(inst, i) DT_INST_PROP_BY_IDX(inst, address, i)

#define ADDRESS_TYPE(inst)                                                                         \
    (DT_INST_ENUM_IDX(inst, address_type) == 0   ? BT_ADDR_LE_PUBLIC                               \
     : DT_INST_ENUM_IDX(inst, address_type) == 1 ? BT_ADDR_LE_RANDOM                               \
                                                 : BTHOME_OBSERVER_ADDRESS_ANY)

#define BTHOME_DEVICE_DEFINE(inst)                                                                 \
    BUILD_ASSERT(DT_INST_PROP_LEN(inst, address) == 6,                                             \
                 "A BTHome device's address is 6 bytes");                                          \
    static struct bthome_observer_device_state device_state_##inst;                                \
    const struct bthome_observer_device BTHOME_OBSERVER_DEVICE_NAME(DT_DRV_INST(inst)) = {         \
        .name = DT_NODE_FULL_NAME(DT_DRV_INST(inst)),                                              \
        .address = {ADDRESS_BYTE(inst, 5), ADDRESS_BYTE(inst, 4), ADDRESS_BYTE(inst, 3),           \
                    ADDRESS_BYTE(inst, 2), ADDRESS_BYTE(inst, 1), ADDRESS_BYTE(inst, 0)},          \
        .address_type = ADDRESS_TYPE(inst),                                                        \
        .stale_after_ms = DT_INST_PROP(inst, stale_after_ms),                                      \
        .state = &device_state_##inst,                                                             \
    };

DT_INST_FOREACH_STATUS_OKAY(BTHOME_DEVICE_DEFINE)

#define BTHOME_DEVICE_REF(inst) BTHOME_OBSERVER_DEVICE(DT_DRV_INST(inst)),

static const struct bthome_observer_device *const devices[] = {
    DT_INST_FOREACH_STATUS_OKAY(BTHOME_DEVICE_REF)};

static const struct bt_le_scan_param scan_param = BT_LE_SCAN_PARAM_INIT(
    BT_LE_SCAN_TYPE_PASSIVE, BT_LE_SCAN_OPT_NONE,
    BT_GAP_MS_TO_SCAN_INTERVAL(CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_SCAN_INTERVAL_MS),
    BT_GAP_MS_TO_SCAN_WINDOW(CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_SCAN_WINDOW_MS));

// Continuous: the window is the whole interval, which only sets how often the
// scan moves to the next advertising channel.
static const struct bt_le_scan_param boost_scan_param =
    BT_LE_SCAN_PARAM_INIT(BT_LE_SCAN_TYPE_PASSIVE, BT_LE_SCAN_OPT_NONE,
                          BT_GAP_SCAN_FAST_INTERVAL, BT_GAP_SCAN_FAST_INTERVAL);

BUILD_ASSERT(CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_SCAN_WINDOW_MS <=
                 CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_SCAN_INTERVAL_MS,
             "The scan window can't be longer than the scan interval");

// Guards the device and subscription state the scan callback writes and the
// work queue reads.
static struct k_spinlock lock;

static void deliver(struct k_work *work);
static K_WORK_DEFINE(deliver_work, deliver);

static void stale_check(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(stale_work, stale_check);

static void scan_update(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(scan_work, scan_update);

// Only touched on the system work queue. awake is set from waking to going
// idle, and scanning while a scan is running, in boosted mode or not.
static bool awake;
static bool scanning;
static bool boosted;

// The uptime the boost lasts until, under lock.
static int64_t boost_until;

static const struct bthome_observer_device *find_device(const bt_addr_le_t *addr)
{
    for (size_t i = 0; i < ARRAY_SIZE(devices); i++) {
        const struct bthome_observer_device *device = devices[i];

        if (memcmp(addr->a.val, device->address, sizeof(device->address)) == 0 &&
            (device->address_type == BTHOME_OBSERVER_ADDRESS_ANY ||
             device->address_type == addr->type)) {
            return device;
        }
    }

    return NULL;
}

struct service_data {
    const uint8_t *data;
    uint8_t len;
};

static bool find_bthome_data(struct bt_data *data, void *user_data)
{
    struct service_data *found = user_data;

    if (data->type == BT_DATA_SVC_DATA16 && data->data_len >= BTHOME_HEADER_LEN &&
        sys_get_le16(data->data) == BTHOME_UUID) {
        found->data = data->data;
        found->len = data->data_len;
        return false;
    }

    return true;
}

// Stores each subscription's value from a new packet. Returns whether any
// changed.
static bool update_subs(const struct bthome_observer_device *device, const uint8_t *objects,
                        size_t len)
{
    bool changed_any = false;

    STRUCT_SECTION_FOREACH(bthome_observer_sub, sub) {
        if (sub->device != device) {
            continue;
        }

        struct bthome_value value;
        int err = bthome_parse_find(objects, len, sub->object_id, sub->index, &value);
        if (err < 0) {
            // Not every packet has to carry every value: keep the last one.
            if (err != -ENOENT) {
                LOG_DBG("%s: object 0x%02x #%u unreadable: %d", device->name, sub->object_id,
                        sub->index, err);
            }
            continue;
        }

        struct bthome_observer_sub_state *state = sub->state;
        K_SPINLOCK(&lock) {
            if (!atomic_test_bit(&state->flags, SUB_HAS_VALUE) ||
                atomic_test_bit(&state->flags, SUB_STALE) ||
                !bthome_value_equal(&state->value, &value)) {
                state->value = value;
                atomic_set_bit(&state->flags, SUB_HAS_VALUE);
                atomic_clear_bit(&state->flags, SUB_STALE);
                atomic_set_bit(&state->flags, SUB_PENDING);
                changed_any = true;
            }
        }
    }

    return changed_any;
}

static void handle_packet(const struct bthome_observer_device *device, const uint8_t *data,
                          uint8_t len)
{
    struct bthome_observer_device_state *state = device->state;
    uint8_t info = data[2];

    if (BTHOME_VERSION(info) != 2) {
        return;
    }

    if (info & BTHOME_ENCRYPTED) {
        if (!state->warned_encrypted) {
            state->warned_encrypted = true;
            LOG_WRN("%s sends encrypted BTHome, which isn't supported", device->name);
        }
        return;
    }

    bool came_back = false;
    bool same = false;

    K_SPINLOCK(&lock) {
        state->last_seen = k_uptime_get();
        came_back = state->stale;
        state->stale = false;

        same = !came_back && len == state->last_len && memcmp(data, state->last, len) == 0;
        if (!same) {
            if (len <= sizeof(state->last)) {
                memcpy(state->last, data, len);
                state->last_len = len;
            } else {
                state->last_len = 0;
            }
        }
    }

    if (came_back) {
        LOG_INF("%s is back", device->name);
        // The stale check stops once every device is stale.
        k_work_schedule(&stale_work, K_MSEC(device->stale_after_ms));
    }

    if (same) {
        return;
    }

    if (update_subs(device, data + BTHOME_HEADER_LEN, len - BTHOME_HEADER_LEN)) {
        k_work_submit(&deliver_work);
    }
}

static void scan_cb(const bt_addr_le_t *addr, int8_t rssi, uint8_t adv_type,
                    struct net_buf_simple *buf)
{
    ARG_UNUSED(rssi);
    ARG_UNUSED(adv_type);

    const struct bthome_observer_device *device = find_device(addr);
    if (device == NULL) {
        return;
    }

    struct service_data found = {0};
    bt_data_parse(buf, find_bthome_data, &found);
    if (found.data != NULL) {
        handle_packet(device, found.data, found.len);
    }
}


static void deliver(struct k_work *work)
{
    ARG_UNUSED(work);

    STRUCT_SECTION_FOREACH(bthome_observer_sub, sub) {
        struct bthome_observer_sub_state *state = sub->state;

        if (!atomic_test_and_clear_bit(&state->flags, SUB_PENDING)) {
            continue;
        }

        struct bthome_value value;
        bool stale;

        K_SPINLOCK(&lock) {
            value = state->value;
            stale = atomic_test_bit(&state->flags, SUB_STALE);
        }

        if (sub->callback != NULL) {
            sub->callback(sub, stale ? NULL : &value);
        }
    }
}

// Marks a device's values stale, for those that have one.
static bool mark_stale(const struct bthome_observer_device *device)
{
    bool marked = false;

    STRUCT_SECTION_FOREACH(bthome_observer_sub, sub) {
        if (sub->device != device) {
            continue;
        }

        atomic_t *flags = &sub->state->flags;
        if (atomic_test_bit(flags, SUB_HAS_VALUE) && !atomic_test_and_set_bit(flags, SUB_STALE)) {
            atomic_set_bit(flags, SUB_PENDING);
            marked = true;
        }
    }

    return marked;
}

static void stale_check(struct k_work *work)
{
    ARG_UNUSED(work);

    if (!awake) {
        return;
    }

    int64_t now = k_uptime_get();
    int64_t next = INT64_MAX;
    bool notify = false;

    for (size_t i = 0; i < ARRAY_SIZE(devices); i++) {
        const struct bthome_observer_device *device = devices[i];
        struct bthome_observer_device_state *state = device->state;
        bool went_stale = false;

        if (device->stale_after_ms == 0) {
            continue;
        }

        K_SPINLOCK(&lock) {
            if (!state->stale) {
                int64_t deadline = state->last_seen + device->stale_after_ms;

                if (now >= deadline) {
                    state->stale = true;
                    // The next packet is news, even if it's the same as
                    // the last.
                    state->last_len = 0;
                    went_stale = true;
                } else {
                    next = MIN(next, deadline);
                }
            }
        }

        if (went_stale) {
            LOG_INF("%s out of touch for %u ms", device->name, device->stale_after_ms);
            notify |= mark_stale(device);
        }
    }

    if (notify) {
        k_work_submit(&deliver_work);
    }

    if (next != INT64_MAX) {
        k_work_reschedule(&stale_work, K_MSEC(next - now));
    }
}

static void scan_stop(void)
{
    if (!scanning) {
        return;
    }

    int err = bt_le_scan_stop();
    if (err < 0) {
        LOG_WRN("Could not stop the BTHome scan: %d", err);
    }
    scanning = false;
}

// Extends the boost to at least until.
static void boost_extend(int64_t until)
{
    K_SPINLOCK(&lock) {
        boost_until = MAX(boost_until, until);
    }
}

// Runs the scan to match ZMK's activity state and the boost: stopped while
// idle, continuous while boosted, duty-cycled otherwise.
static void scan_update(struct k_work *work)
{
    ARG_UNUSED(work);

    if (zmk_activity_get_state() != ZMK_ACTIVITY_ACTIVE) {
        if (awake) {
            awake = false;
            k_work_cancel_delayable(&stale_work);
            scan_stop();
        }
        return;
    }

    // Bluetooth is ready once ZMK has loaded its settings during boot.
    if (!bt_is_ready()) {
        k_work_reschedule(&scan_work, SCAN_RETRY);
        return;
    }

    int64_t now = k_uptime_get();

    if (!awake) {
        awake = true;
        boost_extend(now + CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_WAKE_BOOST_MS);

        // Values from before sleep stand until their devices really are out
        // of touch, rather than going stale the moment the remote wakes.
        K_SPINLOCK(&lock) {
            for (size_t i = 0; i < ARRAY_SIZE(devices); i++) {
                devices[i]->state->last_seen = now;
            }
        }
        k_work_reschedule(&stale_work, K_NO_WAIT);
    }

    int64_t until;
    K_SPINLOCK(&lock) {
        until = boost_until;
    }
    bool boost = now < until;

    // A running scan's parameters can't change: stop it to switch modes.
    if (scanning && boosted != boost) {
        scan_stop();
    }

    if (!scanning) {
        int err = bt_le_scan_start(boost ? &boost_scan_param : &scan_param, scan_cb);
        if (err < 0) {
            LOG_WRN("Could not start the BTHome scan: %d", err);
            k_work_reschedule(&scan_work, SCAN_START_RETRY);
            return;
        }
        scanning = true;
        boosted = boost;
        LOG_DBG("BTHome scan %s", boost ? "boosted" : "duty-cycled");
    }

    if (boost) {
        k_work_reschedule(&scan_work, K_MSEC(until - now));
    }
}

void bthome_observer_boost(uint32_t duration_ms)
{
    boost_extend(k_uptime_get() + duration_ms);
    k_work_reschedule(&scan_work, K_NO_WAIT);
}

int bthome_observer_get(const struct bthome_observer_sub *sub, struct bthome_value *value)
{
    struct bthome_observer_sub_state *state = sub->state;
    int ret = 0;

    K_SPINLOCK(&lock) {
        if (!atomic_test_bit(&state->flags, SUB_HAS_VALUE)) {
            ret = -ENODATA;
            K_SPINLOCK_BREAK;
        }

        *value = state->value;
        if (atomic_test_bit(&state->flags, SUB_STALE)) {
            ret = -ESTALE;
        }
    }

    return ret;
}

static int bthome_observer_listener(const zmk_event_t *eh)
{
    if (as_zmk_activity_state_changed(eh) != NULL) {
        k_work_reschedule(&scan_work, K_NO_WAIT);
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(bthome_observer, bthome_observer_listener);
ZMK_SUBSCRIPTION(bthome_observer, zmk_activity_state_changed);

static int bthome_observer_init(void)
{
    STRUCT_SECTION_FOREACH(bthome_observer_sub, sub) {
        if (sub->device == NULL || !BTHOME_OBJ_IS_KNOWN(sub->object_id)) {
            LOG_ERR("BTHome subscription %p: no device, or unknown object 0x%02x", (void *)sub,
                    sub->object_id);
        }
    }

    k_work_schedule(&scan_work, K_NO_WAIT);
    return 0;
}

SYS_INIT(bthome_observer_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
