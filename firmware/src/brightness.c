#include <stdio.h>
#include <stdlib.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <zmk/backlight.h>

#include <dt_lvgl.h>

#include <auto_brightness.h>

LOG_MODULE_REGISTER(brightness, CONFIG_ZMK_LOG_LEVEL);

// The More screen's brightness keys step the screen backlight 5% at a time,
// from 5% to 100%. ZMK's backlight saves the new level to flash and restores
// it at boot, CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE after the last change.
//
// The percentage shown is how bright the screen looks, not the PWM duty: the
// eye's response is roughly a power law, so equal duty steps look huge at the
// dark end and barely change anything at the bright end. Each step's duty is
// 100 * (step / 20)^2.5, except at the bottom, where that falls under 1% and
// the backlight only takes whole percents, so it rises 1% a step instead.
//
// On revisions with a light sensor (CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS),
// the stepper's middle turns auto brightness on and off, and an AUTO badge
// there, lit while it's on, takes the level bar's place. The brightness set
// is then the brightest the screen gets: src/auto_brightness.c dims it in
// dim light. The choice is saved, and auto brightness starts on.
static const uint8_t step_duty[] = {1,  2,  3,  4,  5,  6,  7,  10, 14, 18,
                                    22, 28, 34, 41, 49, 57, 67, 77, 88, 100};

#define BRIGHTNESS_STEP_PERCENT (100 / ARRAY_SIZE(step_duty))

static const struct device *const down_key = DEVICE_DT_GET(DT_NODELABEL(brightness_down));
static const struct device *const up_key = DEVICE_DT_GET(DT_NODELABEL(brightness_up));
static const struct device *const value_label = DEVICE_DT_GET(DT_NODELABEL(brightness_value));

// Only UI_STEPPER has the level bar; UI_AUTO_STEPPER has the AUTO badge.
#define HAS_LEVEL_BAR DT_NODE_EXISTS(DT_NODELABEL(brightness_bar))
#define HAS_AUTO_TOGGLE DT_NODE_EXISTS(DT_NODELABEL(brightness_auto))
#define AUTO_BRIGHTNESS (HAS_AUTO_TOGGLE && IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS))

#if HAS_LEVEL_BAR
static const struct device *const level_bar = DEVICE_DT_GET(DT_NODELABEL(brightness_bar));
#endif

#if HAS_AUTO_TOGGLE
static const struct device *const auto_badge = DEVICE_DT_GET(DT_NODELABEL(brightness_auto_badge));
#endif

#if AUTO_BRIGHTNESS
static const struct device *const auto_toggle = DEVICE_DT_GET(DT_NODELABEL(brightness_auto));
static const struct device *const dimmer = DEVICE_DT_GET_ONE(universal_remote_auto_brightness);

// The saved choice, until settings commit hands it to the dimmer.
static bool auto_enabled = true;
#endif

// The step whose duty is nearest the backlight's. The backlight need not be
// on a step: CONFIG_ZMK_BACKLIGHT_BRT_START, for one, can be any duty.
static size_t current_step(void)
{
    int duty = zmk_backlight_get_brt();
    size_t nearest = 0;

    for (size_t i = 1; i < ARRAY_SIZE(step_duty); i++) {
        if (abs(step_duty[i] - duty) < abs(step_duty[nearest] - duty)) {
            nearest = i;
        }
    }

    return nearest;
}

static unsigned int step_percent(size_t step)
{
    return (step + 1) * BRIGHTNESS_STEP_PERCENT;
}

static void format_step(char *text, size_t len, size_t step)
{
    snprintf(text, len, "%u%%", step_percent(step));
}

#if AUTO_BRIGHTNESS
// Runs on the dt-lvgl thread.
static void toggle_auto(void)
{
    auto_enabled = !auto_enabled;

    int err = auto_brightness_set_enabled(dimmer, auto_enabled);
    if (err < 0) {
        LOG_ERR("Could not set auto brightness: %d", err);
    }

    err = dt_lvgl_widget_set_checked(auto_badge, auto_enabled);
    if (err < 0) {
        LOG_WRN("Could not update the auto brightness badge: %d", err);
    }

    err = settings_save_one("brightness/auto", &auto_enabled, sizeof(auto_enabled));
    if (err < 0) {
        LOG_ERR("Could not save auto brightness: %d", err);
    }
}
#endif

// Runs on the dt-lvgl thread.
static void brightness_ui_event(const struct dt_lvgl_event *event, void *user_data)
{
    ARG_UNUSED(user_data);

    if (event->event != DT_LVGL_EVENT_CLICKED) {
        return;
    }

#if AUTO_BRIGHTNESS
    if (event->widget == auto_toggle) {
        toggle_auto();
        return;
    }
#endif

    size_t step = current_step();

    if (event->widget == down_key) {
        step = step > 0 ? step - 1 : 0;
    } else if (event->widget == up_key) {
        step = MIN(step + 1, ARRAY_SIZE(step_duty) - 1);
    } else {
        return;
    }

    int err = zmk_backlight_set_brt(step_duty[step]);
    if (err < 0) {
        LOG_ERR("Could not set the backlight: %d", err);
        return;
    }

    char text[8];
    format_step(text, sizeof(text), step);
    err = dt_lvgl_widget_set_text(value_label, text);
    if (err < 0) {
        LOG_WRN("Could not update the brightness label: %d", err);
    }

#if HAS_LEVEL_BAR
    err = dt_lvgl_widget_set_value(level_bar, step_percent(step), true);
    if (err < 0) {
        LOG_WRN("Could not update the brightness bar: %d", err);
    }
#endif
}

// ZMK loads the saved backlight level in main(), after SYS_INIT, and settings
// commit handlers run once everything is loaded.
static int brightness_settings_commit(void)
{
    char text[8];

    size_t step = current_step();

    format_step(text, sizeof(text), step);
    int err = dt_lvgl_widget_set_text_async(value_label, text);
    if (err < 0) {
        LOG_WRN("Could not update the brightness label: %d", err);
    }

#if HAS_LEVEL_BAR
    err = dt_lvgl_widget_set_value_async(level_bar, step_percent(step), false);
    if (err < 0) {
        LOG_WRN("Could not update the brightness bar: %d", err);
    }
#endif

#if AUTO_BRIGHTNESS
    err = auto_brightness_set_enabled(dimmer, auto_enabled);
    if (err < 0) {
        LOG_ERR("Could not set auto brightness: %d", err);
    }

    err = dt_lvgl_widget_set_checked_async(auto_badge, auto_enabled);
    if (err < 0) {
        LOG_WRN("Could not update the auto brightness badge: %d", err);
    }
#elif HAS_AUTO_TOGGLE
    // The stepper has the toggle but the firmware can't dim: hide its badge.
    err = dt_lvgl_widget_set_hidden_async(auto_badge, true);
    if (err < 0) {
        LOG_WRN("Could not hide the auto brightness badge: %d", err);
    }
#endif

    return 0;
}

#if AUTO_BRIGHTNESS
static int brightness_settings_set(const char *name, size_t len, settings_read_cb read_cb,
                                   void *cb_arg)
{
    if (!settings_name_steq(name, "auto", NULL)) {
        return -ENOENT;
    }
    if (len != sizeof(auto_enabled)) {
        return -EINVAL;
    }

    int err = read_cb(cb_arg, &auto_enabled, sizeof(auto_enabled));

    return err < 0 ? err : 0;
}
#else
#define brightness_settings_set NULL
#endif

SETTINGS_STATIC_HANDLER_DEFINE(brightness, "brightness", NULL, brightness_settings_set,
                               brightness_settings_commit, NULL);

static struct dt_lvgl_event_callback brightness_event_callback;

static int brightness_init(void)
{
    dt_lvgl_event_callback_init(&brightness_event_callback, brightness_ui_event, NULL);
    return dt_lvgl_event_callback_register(&brightness_event_callback);
}

SYS_INIT(brightness_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
