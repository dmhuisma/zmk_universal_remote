#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/pm/device.h>
#include <zephyr/retention/retention.h>

#include <hal/nrf_gpio.h>
#include <hal/nrf_power.h>
#include <soc.h>

#include <dt_lvgl.h>

#include <zmk/activity.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>

#include "ir_rx_enable.h"
#include "remote_power.h"

LOG_MODULE_REGISTER(remote_sleep, CONFIG_ZMK_LOG_LEVEL);

// Deep sleep, with CONFIG_ZMK_SLEEP: ZMK's idle sleep is System OFF, so waking
// is a reboot. Before sleep, the MPU6050 is armed for wake-on-motion and its
// INT pin becomes the wake source; on boot, src/remote_power.c undoes
// wake-on-motion. Without CONFIG_ZMK_SLEEP, src/light_sleep.c is built instead.
//
// The MPU6050 runs from the battery. ZMK suspends EXT_POWER on the way to
// sleep, cutting VCC to the display, the touch controller and the I2C
// pull-ups, so every pin to them is released before it does.

// Adafruit nRF52 bootloader (0.5.0 and later) GPREGRET value that skips its DFU
// checks, and so its 500 ms double-reset window, on the next boot only. The
// bootloader clears it, so a double reset still enters the bootloader later.
#define BOOTLOADER_MAGIC_SKIP 0x6D

// GPREGRET2, which nothing else uses. Like GPREGRET it is kept through System
// OFF and cleared at power-on, so it carries the screen shown at sleep, and how
// far its page was scrolled, over to the wake. It is only 8 bits wide:
//   bits 0-3  the screen's index plus one; 0 leaves the default screen
//   bits 4-7  the page's scroll offset in SCROLL_STEP pixel steps
// No page scrolls at present, so the offset is always 0; it is kept for a
// page that grows past the screen.
#define SCREEN_GPREGRET 1
#define SCREEN_BITS 4
#define SCREEN_MASK BIT_MASK(SCREEN_BITS)
#define SCROLL_MAX_STEPS BIT_MASK(8 - SCREEN_BITS)

// The offset is rounded to the nearest step, so a page comes back within half
// a step of where it was. Top and bottom come back exactly: LVGL clamps a
// rounded-up offset to the end of the page. Offsets past SCROLL_MAX_STEPS
// steps (120 px) come back at that offset instead.
#define SCROLL_STEP 8

// The MPU6050 INT pin, active high.
#define IMU_INT_PIN NRF_DT_GPIOS_TO_PSEL(DT_PATH(zephyr_user), imu_int_gpios)

#define UI_NODE DT_NODELABEL(ui)
#define UI_SCREEN(node_id) DEVICE_DT_GET(node_id),
#define UI_SCREEN_ID(node_id) DT_PROP(node_id, id),

#define TRY(expr)                                                                                  \
    do {                                                                                           \
        err = (expr);                                                                              \
        if (err < 0) {                                                                             \
            return err;                                                                            \
        }                                                                                          \
    } while (0)

static const struct device *const backlight = DEVICE_DT_GET(DT_CHOSEN(zmk_backlight));
// GPREGRET, where ZMK also writes the bootloader's magic values.
static const struct device *const boot_magic = DEVICE_DT_GET(DT_CHOSEN(zmk_magic_boot_mode));
static const struct device *const ui = DEVICE_DT_GET(UI_NODE);
static const struct device *const ui_screens[] = {
    DT_FOREACH_CHILD_STATUS_OKAY(UI_NODE, UI_SCREEN)};
static const char *const ui_screen_ids[] = {DT_FOREACH_CHILD_STATUS_OKAY(UI_NODE, UI_SCREEN_ID)};

BUILD_ASSERT(ARRAY_SIZE(ui_screens) <= SCREEN_MASK,
             "Too many screens to keep the one shown at sleep in GPREGRET2");

static int enable_motion_wake(void)
{
    int err = remote_power_mpu_arm();

    // Only SENSE is set, with no interrupt: SENSE alone wakes the nRF52 from
    // System OFF, while a Zephyr level interrupt keeps firing for as long as
    // the latched INT is high, starving the sleep path. If INT is already high
    // at power-off, the nRF52 just wakes straight away.
    //
    // Set even if arming failed, so the pin still wakes the remote when driven
    // high by hand, or with the MPU6050 missing. The pull-down holds it low
    // otherwise. It goes after arming, which ends with INT released.
    nrf_gpio_cfg_sense_input(IMU_INT_PIN, NRF_GPIO_PIN_PULLDOWN, NRF_GPIO_PIN_SENSE_HIGH);

    return err;
}

// The display and touch controller's pins, and the IR receiver.
static int release_pins(void)
{
    int err;

    TRY(remote_power_release_display_pins());

    // In case sleep came in the middle of learning a code.
    TRY(ir_rx_set_enabled(false));

    // The backlight's pwm-leds device starts after EXT_POWER, so ZMK would
    // suspend it, and with it PWM0 and the backlight pin, while VCC is still
    // on. Skipped, PWM0 starts before EXT_POWER and is suspended after it.
    pm_device_busy_set(backlight);

    return 0;
}

// The screen's page: the status bar and tab bar around it are not scrollable.
// NULL for a screen without a scrollable page.
static lv_obj_t *screen_page(lv_obj_t *screen)
{
    uint32_t count = lv_obj_get_child_count(screen);

    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *child = lv_obj_get_child(screen, i);

        if (lv_obj_has_flag(child, LV_OBJ_FLAG_SCROLLABLE)) {
            return child;
        }
    }

    return NULL;
}

// This only reads the active screen and its page's scroll offset, so it does
// not need the LVGL thread.
static void save_screen(void)
{
    lv_obj_t *active = lv_screen_active();
    uint32_t value = 0;

    for (size_t i = 0; i < ARRAY_SIZE(ui_screens); i++) {
        if (dt_lvgl_screen_get(ui_screens[i]) == active) {
            value = i + 1;
            break;
        }
    }

    lv_obj_t *page = value != 0 ? screen_page(active) : NULL;
    if (page != NULL) {
        int32_t scroll_y = CLAMP(lv_obj_get_scroll_y(page), 0, INT16_MAX);
        uint32_t steps = MIN((scroll_y + SCROLL_STEP / 2) / SCROLL_STEP, SCROLL_MAX_STEPS);

        value |= steps << SCREEN_BITS;
    }

    nrf_power_gpregret_set(NRF_POWER, SCREEN_GPREGRET, value);
}

static uint8_t restored_value;
static struct dt_lvgl_async restore_scroll_async;

// On the LVGL thread. dt-lvgl runs async calls queued at boot once it has
// created every screen, a moment after the first frame, so a scrolled page
// is drawn at the top first.
static void restore_scroll_on_lvgl_thread(void *user_data)
{
    ARG_UNUSED(user_data);

    size_t index = (restored_value & SCREEN_MASK) - 1;
    int32_t scroll_y = (restored_value >> SCREEN_BITS) * SCROLL_STEP;

    lv_obj_t *page = screen_page(dt_lvgl_screen_get(ui_screens[index]));
    if (page != NULL) {
        // This lays the page out first, and clamps to the end of the page.
        lv_obj_scroll_to_y(page, scroll_y, LV_ANIM_OFF);
    }
}

// Before the LVGL thread starts (static threads start after the APPLICATION
// level), so dt-lvgl creates and draws the screen shown at sleep first, and
// the default screen is never drawn.
static void restore_screen(void)
{
    uint32_t value = nrf_power_gpregret_get(NRF_POWER, SCREEN_GPREGRET);
    uint32_t screen = value & SCREEN_MASK;

    nrf_power_gpregret_set(NRF_POWER, SCREEN_GPREGRET, 0);

    if (screen == 0 || screen > ARRAY_SIZE(ui_screens)) {
        return;
    }

    int err = dt_lvgl_set_startup_screen(ui, ui_screen_ids[screen - 1]);
    if (err < 0) {
        LOG_WRN("Could not restore the screen shown at sleep (%d)", err);
        return;
    }

    if ((value >> SCREEN_BITS) == 0) {
        return;
    }

    restored_value = value;
    dt_lvgl_async_init(&restore_scroll_async, restore_scroll_on_lvgl_thread, NULL);

    err = dt_lvgl_async_submit(&restore_scroll_async);
    if (err < 0) {
        LOG_WRN("Could not restore the page's scroll offset (%d)", err);
    }
}

// Runs before ZMK suspends the devices and powers off.
static void prepare_for_sleep(void)
{
    save_screen();

    // The I2C pull-ups are on VCC, so this goes before the pins are released.
    int err = enable_motion_wake();
    if (err < 0) {
        LOG_ERR("Could not arm MPU6050 wake-on-motion (%d); the INT pin is still a wake source",
                err);
    }

    // ZMK then skips the display when it suspends devices, as it is already
    // suspended, and sends it nothing more.
    err = remote_power_display_sleep();
    if (err < 0) {
        LOG_WRN("Could not put the display to sleep (%d)", err);
    }

    err = release_pins();
    if (err < 0) {
        LOG_ERR("Could not release the display pins (%d)", err);
    }

    // GPREGRET is kept through System OFF, so waking goes straight to the app.
    uint8_t magic = BOOTLOADER_MAGIC_SKIP;
    err = retention_write(boot_magic, 0, &magic, sizeof(magic));
    if (err < 0) {
        LOG_WRN("Could not set the bootloader skip flag (%d)", err);
    }
}

static int sleep_listener(const zmk_event_t *eh)
{
    const struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);

    if (ev != NULL && ev->state == ZMK_ACTIVITY_SLEEP) {
        prepare_for_sleep();
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(remote_sleep, sleep_listener);
ZMK_SUBSCRIPTION(remote_sleep, zmk_activity_state_changed);

// The MPU6050 is disarmed at boot by src/remote_power.c.
static int sleep_init(void)
{
    restore_screen();
    return 0;
}

SYS_INIT(sleep_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
