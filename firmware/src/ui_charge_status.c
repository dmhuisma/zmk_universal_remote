// The charge icons in the status bar, on revisions with their own charger
// (rev 2 on; CONFIG_UNIVERSAL_REMOTE_CHARGE_STATUS).
//
// Two signals tell the state apart:
//   - USB power, from the nRF's own VBUS detect (POWER.USBREGSTATUS). It
//     works without ZMK's USB stack, which split peripherals (dongle mode)
//     don't build.
//   - The MCP73831's STAT output, through a divider to charge-done-gpios: low
//     while charging, high once the charge is done. On battery the divider
//     holds it low.
//
//   USB  STAT  shown
//   no   -     nothing
//   yes  low   charging icon
//   yes  high  charged icon
//
// With USB but no battery STAT floats, the divider pulls it low and the
// charging icon shows.
//
// Neither signal raises an event on every build, so they're polled once a
// second while the remote is active. While it's idle the screen is off, so
// polling stops and picks up again, at once, when the remote wakes.

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <hal/nrf_power.h>

#include <zmk/activity.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>

#include <dt_lvgl.h>

LOG_MODULE_REGISTER(ui_charge_status, CONFIG_ZMK_LOG_LEVEL);

#define CHARGE_POLL_INTERVAL K_SECONDS(1)

#define USER_NODE DT_PATH(zephyr_user)

enum charge_state {
    CHARGE_STATE_NONE,
    CHARGE_STATE_CHARGING,
    CHARGE_STATE_DONE,
};

static const struct gpio_dt_spec charge_done = GPIO_DT_SPEC_GET(USER_NODE, charge_done_gpios);

#define UI_CHARGE_ICON(node_id, prop, idx) DEVICE_DT_GET(DT_PHANDLE_BY_IDX(node_id, prop, idx)),

// Every screen has its own copy of the status bar, and so of each icon.
static const struct device *const charging_icons[] = {
    DT_FOREACH_PROP_ELEM(USER_NODE, ui_charging_icons, UI_CHARGE_ICON)};
static const struct device *const charged_icons[] = {
    DT_FOREACH_PROP_ELEM(USER_NODE, ui_charged_icons, UI_CHARGE_ICON)};

// The state the icons are to show. Both start hidden, which is
// CHARGE_STATE_NONE.
static atomic_t shown_state = ATOMIC_INIT(CHARGE_STATE_NONE);

static struct dt_lvgl_async icons_async;

static void set_icons_hidden(const struct device *const *icons, size_t count, bool hidden)
{
    for (size_t i = 0; i < count; i++) {
        int err = dt_lvgl_widget_set_hidden(icons[i], hidden);
        if (err < 0) {
            LOG_WRN("Could not update charge icon: %d", err);
        }
    }
}

// Runs on the LVGL thread. Updating every icon here takes one slot of
// dt-lvgl's queue, where the widget setters' async forms would take one per
// icon, and a change that comes in while this is queued is picked up with it.
static void update_icons(void *user_data)
{
    ARG_UNUSED(user_data);

    enum charge_state state = (enum charge_state)atomic_get(&shown_state);

    set_icons_hidden(charging_icons, ARRAY_SIZE(charging_icons),
                     state != CHARGE_STATE_CHARGING);
    set_icons_hidden(charged_icons, ARRAY_SIZE(charged_icons), state != CHARGE_STATE_DONE);
}

static enum charge_state read_charge_state(void)
{
    if (!nrf_power_usbregstatus_vbusdet_get(NRF_POWER)) {
        return CHARGE_STATE_NONE;
    }

    int done = gpio_pin_get_dt(&charge_done);
    if (done < 0) {
        LOG_WRN("Could not read charge status: %d", done);
        return CHARGE_STATE_NONE;
    }

    return done ? CHARGE_STATE_DONE : CHARGE_STATE_CHARGING;
}

static void charge_poll_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(charge_poll_work, charge_poll_handler);

static void charge_poll_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    enum charge_state state = read_charge_state();

    if (atomic_set(&shown_state, state) != state) {
        LOG_DBG("Charge state %d", state);

        int err = dt_lvgl_async_submit(&icons_async);
        if (err < 0 && err != -EALREADY) {
            LOG_WRN("Could not schedule charge icon update: %d", err);
        }
    }

    if (zmk_activity_get_state() == ZMK_ACTIVITY_ACTIVE) {
        k_work_reschedule(&charge_poll_work, CHARGE_POLL_INTERVAL);
    }
}

static int ui_charge_status_listener(const zmk_event_t *eh)
{
    const struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);

    if (ev == NULL) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (ev->state == ZMK_ACTIVITY_ACTIVE) {
        k_work_reschedule(&charge_poll_work, K_NO_WAIT);
    } else {
        k_work_cancel_delayable(&charge_poll_work);
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(ui_charge_status, ui_charge_status_listener);
ZMK_SUBSCRIPTION(ui_charge_status, zmk_activity_state_changed);

static int ui_charge_status_init(void)
{
    if (!gpio_is_ready_dt(&charge_done)) {
        LOG_ERR("Charge status GPIO not ready");
        return -ENODEV;
    }

    // No pull: the divider sets the level, and holds it low on battery, so
    // the pin costs nothing in sleep.
    int err = gpio_pin_configure_dt(&charge_done, GPIO_INPUT);
    if (err < 0) {
        LOG_ERR("Could not configure charge status GPIO: %d", err);
        return err;
    }

    dt_lvgl_async_init(&icons_async, update_icons, NULL);

    // dt-lvgl runs an update queued before its thread starts once every
    // screen exists.
    k_work_schedule(&charge_poll_work, K_NO_WAIT);

    return 0;
}

SYS_INIT(ui_charge_status_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
