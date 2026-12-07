#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/iterable_sections.h>
#include <zephyr/sys/util.h>

#include <dt-bindings/bthome.h>

#include "bthome_value.h"

// Listens for BTHome v2 advertisements (https://bthome.io/format/) from the
// devices in the devicetree (universal-remote,bthome-device), and hands the
// values in them to whatever subscribed (src/bthome_observer.c). The observer
// knows nothing about what the values mean: to show another value, add a
// subscription, here in C or as a universal-remote,bthome-label node.
//
//   static void on_setpoint(const struct bthome_observer_sub *sub,
//                           const struct bthome_value *value)
//   {
//       // value is NULL while the device is out of touch.
//   }
//
//   BTHOME_OBSERVER_SUBSCRIBE(climate_setpoint,
//       .device = BTHOME_OBSERVER_DEVICE(DT_NODELABEL(hvac_esp)),
//       .object_id = BTHOME_OBJ_TEMPERATURE,
//       .index = 0,
//       .callback = on_setpoint);

// A universal-remote,bthome-device node. Its fields are the observer's own.
struct bthome_observer_device {
    const char *name;
    // As in bt_addr_t: least significant byte first.
    uint8_t address[6];
    // BT_ADDR_LE_PUBLIC or BT_ADDR_LE_RANDOM, or BTHOME_OBSERVER_ADDRESS_ANY.
    uint8_t address_type;
    uint32_t stale_after_ms;
    struct bthome_observer_device_state *state;
};

#define BTHOME_OBSERVER_ADDRESS_ANY 0xFF

#define BTHOME_OBSERVER_DEVICE_NAME(node_id) UTIL_CAT(bthome_observer_device_, DT_DEP_ORD(node_id))

#define BTHOME_OBSERVER_DEVICE_DECLARE(node_id)                                                    \
    extern const struct bthome_observer_device BTHOME_OBSERVER_DEVICE_NAME(node_id);

DT_FOREACH_STATUS_OKAY(universal_remote_bthome_device, BTHOME_OBSERVER_DEVICE_DECLARE)

// The device a universal-remote,bthome-device node describes:
// BTHOME_OBSERVER_DEVICE(DT_NODELABEL(hvac_esp)).
#define BTHOME_OBSERVER_DEVICE(node_id) (&BTHOME_OBSERVER_DEVICE_NAME(node_id))

struct bthome_observer_sub;

// Called on the system work queue when the value first arrives, when it
// changes, and when it comes back after going stale; value is NULL when the
// device hasn't been heard from for its stale-after-ms. Changes that arrive
// faster than the work queue runs are coalesced: only the latest is
// delivered. Keep it short and don't block (dt_lvgl_*_async is fine).
typedef void (*bthome_observer_cb_t)(const struct bthome_observer_sub *sub,
                                     const struct bthome_value *value);

// The observer's own state for a subscription.
struct bthome_observer_sub_state {
    struct bthome_value value;
    atomic_t flags;
};

struct bthome_observer_sub {
    const struct bthome_observer_device *device;
    // BTHOME_OBJ_*.
    uint8_t object_id;
    // 0 for the first object with this ID in a packet, 1 for the second, and
    // so on: BTHome tells two values of one type apart only by their order.
    uint8_t index;
    bthome_observer_cb_t callback;
    void *user_data;
    // Set by BTHOME_OBSERVER_SUBSCRIBE.
    struct bthome_observer_sub_state *state;
};

// Registers a subscription at build time, as ZMK_LISTENER does, so adding one
// doesn't change the observer. The rest of the arguments are designated
// initialisers of struct bthome_observer_sub.
#define BTHOME_OBSERVER_SUBSCRIBE(name, ...)                                                       \
    static struct bthome_observer_sub_state UTIL_CAT(name, _bthome_state);                         \
    const STRUCT_SECTION_ITERABLE(bthome_observer_sub, name) = {                                   \
        __VA_ARGS__,                                                                               \
        .state = &UTIL_CAT(name, _bthome_state),                                                   \
    }

// For a subscription defined in another file.
#define BTHOME_OBSERVER_SUB_DECLARE(name) extern const struct bthome_observer_sub name

// The latest value, for reading it when needed, such as when a screen opens.
// 0: current. -ESTALE: the last value received, from a device now out of
// touch. -ENODATA: nothing yet.
int bthome_observer_get(const struct bthome_observer_sub *sub, struct bthome_value *value);

// Scans continuously for the next duration_ms, rather than part of the time,
// so a value about to change arrives at once: call it when something is
// likely to change an observed value, such as a button press sent to Home
// Assistant. A longer boost already running is kept. The observer boosts
// itself for CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_WAKE_BOOST_MS on waking.
// Callable from any thread; does nothing while the remote is asleep.
void bthome_observer_boost(uint32_t duration_ms);
