#define DT_DRV_COMPAT universal_remote_remote_key

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <drivers/behavior.h>

#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/keymap.h>

LOG_MODULE_REGISTER(remote_keys, CONFIG_ZMK_LOG_LEVEL);

// Key positions whose binding runs on the remote itself, rather than through
// the keymap: a universal-remote,remote-key node (universal_remote.keymap)
// runs its binding, such as an IR code, when its key-position is pressed. In
// dongle mode the keymap runs on the dongle, so a key bound there only works
// while the dongle is connected; these work without it.
//
// The press still goes on to the keymap, on the remote or on the dongle,
// which binds &none at these positions. &none passes the press on, so this
// listener sees it whether it runs before or after the keymap's.

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

struct remote_key {
    uint32_t position;
    struct zmk_behavior_binding binding;
};

#define REMOTE_KEY(n)                                                                              \
    {.position = DT_INST_PROP(n, key_position),                                                    \
     .binding = ZMK_KEYMAP_EXTRACT_BINDING(0, DT_DRV_INST(n))},

static const struct remote_key keys[] = {DT_INST_FOREACH_STATUS_OKAY(REMOTE_KEY)};

static int remote_keys_listener(const zmk_event_t *eh)
{
    const struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);
    if (ev == NULL) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    for (size_t i = 0; i < ARRAY_SIZE(keys); i++) {
        if (keys[i].position != ev->position) {
            continue;
        }

        struct zmk_behavior_binding_event event = {
            .position = ev->position,
            .timestamp = ev->timestamp,
#if IS_ENABLED(CONFIG_ZMK_SPLIT)
            .source = ZMK_POSITION_STATE_CHANGE_SOURCE_LOCAL,
#endif
        };

        int err = zmk_behavior_invoke_binding(&keys[i].binding, event, ev->state);
        if (err < 0) {
            LOG_ERR("Failed to %s key %u: %d", ev->state ? "press" : "release", ev->position,
                    err);
        }
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(remote_keys, remote_keys_listener);
ZMK_SUBSCRIPTION(remote_keys, zmk_position_state_changed);

#endif
