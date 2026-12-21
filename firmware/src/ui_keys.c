#define DT_DRV_COMPAT universal_remote_ui_key

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <dt_lvgl.h>

#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>

LOG_MODULE_REGISTER(ui_keys, CONFIG_ZMK_LOG_LEVEL);

// Some touchscreen buttons press a key position instead of being sent over
// BTHome: a click on the button of a universal-remote,ui-key node
// (universal_remote_ui.dtsi) taps its key-position, which sends what is bound
// there. The positions are matrix cells with no switch
// (universal_remote_layers.h). A key press reaches the keymap wherever it
// runs: on the remote, or on the dongle in dongle mode. An IR code is bound
// by a universal-remote,remote-key node instead, which sends it from the
// remote itself (src/remote_keys.c), with or without the dongle.

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

struct ui_key {
    const struct device *button;
    uint32_t position;
};

#define UI_KEY(n)                                                                                  \
    {.button = DEVICE_DT_GET(DT_INST_PHANDLE(n, button)),                                          \
     .position = DT_INST_PROP(n, key_position)},

static const struct ui_key keys[] = {DT_INST_FOREACH_STATUS_OKAY(UI_KEY)};

// Taps wait here for the system work queue, where ZMK handles the matrix's
// key presses.
#define UI_KEYS_QUEUE_SIZE 8

K_MSGQ_DEFINE(ui_key_taps, sizeof(uint32_t), UI_KEYS_QUEUE_SIZE, 4);

static void raise_position(uint32_t position, bool pressed)
{
    int err = raise_zmk_position_state_changed((struct zmk_position_state_changed){
        .source = ZMK_POSITION_STATE_CHANGE_SOURCE_LOCAL,
        .position = position,
        .state = pressed,
        .timestamp = k_uptime_get(),
    });
    if (err < 0) {
        LOG_ERR("Failed to %s key %u: %d", pressed ? "press" : "release", position, err);
    }
}

static void tap_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    uint32_t position;
    while (k_msgq_get(&ui_key_taps, &position, K_NO_WAIT) == 0) {
        raise_position(position, true);
        raise_position(position, false);
    }
}

static K_WORK_DEFINE(tap_work, tap_handler);

// On the dt-lvgl thread.
static void ui_keys_event(const struct dt_lvgl_event *event, void *user_data)
{
    ARG_UNUSED(user_data);

    if (event->event != DT_LVGL_EVENT_CLICKED) {
        return;
    }

    for (size_t i = 0; i < ARRAY_SIZE(keys); i++) {
        if (keys[i].button != event->widget) {
            continue;
        }

        if (k_msgq_put(&ui_key_taps, &keys[i].position, K_NO_WAIT) < 0) {
            LOG_WRN("Dropped a tap of key %u", keys[i].position);
            return;
        }
        k_work_submit(&tap_work);
        return;
    }
}

static struct dt_lvgl_event_callback ui_keys_event_callback;

static int ui_keys_init(void)
{
    dt_lvgl_event_callback_init(&ui_keys_event_callback, ui_keys_event, NULL);
    return dt_lvgl_event_callback_register(&ui_keys_event_callback);
}

SYS_INIT(ui_keys_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);

#endif
