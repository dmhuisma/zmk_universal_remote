#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/led.h>
#include <zephyr/init.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/pm/device.h>

#include <dt_lvgl.h>

#include <zmk/activity.h>
#include <zmk/backlight.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>

#include "auto_brightness.h"
#include "ir_rx_enable.h"
#include "motion_pointer.h"
#include "remote_power.h"

LOG_MODULE_REGISTER(remote_light_sleep, CONFIG_ZMK_LOG_LEVEL);

// Light sleep, without CONFIG_ZMK_SLEEP (src/sleep.c is deep sleep, with it).
//
// When ZMK goes idle (CONFIG_ZMK_IDLE_TIMEOUT), the remote powers down as far
// as deep sleep does, but stays in System ON: the BLE connection is kept, and
// the key matrix still wakes the remote through its interrupts, so the key
// that wakes it goes through the keymap and over BLE at once. VCC, the rail to
// the display, the touch controller, the light sensor and the I2C pull-ups, is
// cut, and the MPU6050, on the battery, wakes the remote on motion.
//
// All of it runs on a work queue of its own, never in the path of a key
// press. The screen comes back while the key is already on its way.
//
// EXT_POWER's pin is driven directly rather than through ZMK's ext_power API,
// which saves the rail's state to flash on every change: a flash write each
// way, and a reset while asleep would boot with VCC off.

BUILD_ASSERT(IS_ENABLED(CONFIG_ZMK_POINTING),
             "Waking on motion marks activity with an input event, which ZMK only counts "
             "with CONFIG_ZMK_POINTING");

#define DISPLAY_DBI DT_PARENT(DT_CHOSEN(zephyr_display))
#define EXT_POWER_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(zmk_ext_power_generic)
#define BACKLIGHT_NODE DT_CHOSEN(zmk_backlight)

// As ZMK's ext_power_generic.c waits after switching VCC on at boot.
#define EXT_POWER_DELAY_MS DT_PROP_OR(EXT_POWER_NODE, init_delay_ms, 0)

// How long to wait for the LVGL thread to stop between frames, and to draw a
// whole frame.
#define LVGL_PAUSE_TIMEOUT K_MSEC(500)
#define LVGL_RESUME_TIMEOUT K_MSEC(1000)

#define LIGHT_SLEEP_STACK_SIZE 2048
// Preemptible, below the LVGL thread (5), which it waits on to draw.
#define LIGHT_SLEEP_PRIORITY 7

static const struct device *const display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct device *const spi = DEVICE_DT_GET(DT_PHANDLE(DISPLAY_DBI, spi_dev));
static const struct device *const i2c = DEVICE_DT_GET(DT_NODELABEL(i2c0));
static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(cst816));
static const struct device *const backlight = DEVICE_DT_GET(BACKLIGHT_NODE);
static const struct gpio_dt_spec ext_power = GPIO_DT_SPEC_GET(EXT_POWER_NODE, control_gpios);
static const struct gpio_dt_spec imu_int = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), imu_int_gpios);

// The PWMs behind the backlight's LEDs, one per LED as ZMK's backlight.c
// counts them.
#define BACKLIGHT_PWM(node_id) DEVICE_DT_GET(DT_PWMS_CTLR(node_id)),
static const struct device *const backlight_pwms[] = {
    DT_FOREACH_CHILD(BACKLIGHT_NODE, BACKLIGHT_PWM)};

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
#define AUTO_BRIGHTNESS_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(universal_remote_auto_brightness)
static const struct device *const dimmer = DEVICE_DT_GET(AUTO_BRIGHTNESS_NODE);
static const struct device *const light_sensor =
    DEVICE_DT_GET(DT_PHANDLE(AUTO_BRIGHTNESS_NODE, sensor));
#endif

#define HAS_MOTION_POINTER DT_HAS_COMPAT_STATUS_OKAY(universal_remote_motion_pointer)

static struct k_work_q light_sleep_q;
static K_THREAD_STACK_DEFINE(light_sleep_stack, LIGHT_SLEEP_STACK_SIZE);

// Only the light sleep work queue uses these.
static bool powered_down;
#if IS_ENABLED(CONFIG_IR_RX)
static bool ir_rx_was_enabled;
#endif

static void pm_run(const struct device *dev, enum pm_device_action action)
{
    // A device with zephyr,deferred-init that never started.
    if (!device_is_ready(dev)) {
        return;
    }

    int err = pm_device_action_run(dev, action);
    if (err < 0 && err != -EALREADY) {
        LOG_WRN("%s: power action %d failed (%d)", dev->name, action, err);
    }
}

static void backlight_pwms_run(enum pm_device_action action)
{
    for (size_t i = 0; i < ARRAY_SIZE(backlight_pwms); i++) {
        pm_run(backlight_pwms[i], action);
    }
}

// Resuming PWM0 sets its outputs back to inactive, the backlight off, so ZMK's
// brightness is set again once there is a frame on the screen. Through the LED
// device rather than zmk_backlight_on() or zmk_backlight_set_brt(), which save
// it to flash.
static void backlight_restore(void)
{
    uint8_t brightness = zmk_backlight_get_brt();

    for (size_t i = 0; i < ARRAY_SIZE(backlight_pwms); i++) {
        int err = led_set_brightness(backlight, i, brightness);
        if (err < 0) {
            LOG_WRN("Could not set the backlight (%d)", err);
        }
    }
}

// Motion wakes the remote by marking activity: ZMK counts any input event
// (with CONFIG_ZMK_POINTING), and from no device none of the remote's input
// listeners sees it.
static void motion_activity_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    int err = input_report_key(NULL, INPUT_KEY_WAKEUP, 1, true, K_MSEC(100));
    if (err == 0) {
        err = input_report_key(NULL, INPUT_KEY_WAKEUP, 0, true, K_MSEC(100));
    }
    if (err < 0) {
        LOG_WRN("Could not report the motion wake (%d)", err);
    }
}

static K_WORK_DEFINE(motion_activity_work, motion_activity_handler);

static struct gpio_callback imu_int_cb;

static void imu_int_isr(const struct device *port, struct gpio_callback *cb, gpio_port_pins_t pins)
{
    ARG_UNUSED(port);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);

    k_work_submit(&motion_activity_work);
}

// The INT pin is in the GPIO port's sense-edge-mask (the revision overlays),
// so this edge interrupt uses the low-power pin sense rather than a GPIOTE
// channel. INT latches high, so one edge per motion until it is disarmed.
static int motion_wake_enable(void)
{
    int err = gpio_pin_configure_dt(&imu_int, GPIO_INPUT);
    if (err < 0) {
        return err;
    }

    return gpio_pin_interrupt_configure_dt(&imu_int, GPIO_INT_EDGE_TO_ACTIVE);
}

static void power_down(void)
{
    int64_t start = k_uptime_get();
    int err;

    // First, everything that uses what is on VCC stops.
#if HAS_MOTION_POINTER
    motion_pointer_suspend();
#endif

    err = dt_lvgl_pause(LVGL_PAUSE_TIMEOUT);
    if (err < 0) {
        LOG_WRN("Could not pause LVGL (%d)", err);
    }

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    auto_brightness_set_sensor_powered(dimmer, false);
#endif

#if IS_ENABLED(CONFIG_IR_RX)
    // In case idle came in the middle of learning a code. The receiver is on
    // its own supply, not VCC, but is only needed while learning.
    ir_rx_was_enabled = ir_rx_is_enabled();
    if (ir_rx_was_enabled) {
        ir_rx_set_enabled(false);
    }
#endif

    // The I2C pull-ups are on VCC, so before it goes.
    err = remote_power_mpu_arm();
    if (err < 0) {
        LOG_ERR("Could not arm MPU6050 wake-on-motion (%d)", err);
    }
    err = motion_wake_enable();
    if (err < 0) {
        LOG_ERR("Could not set up the motion wake interrupt (%d)", err);
    }

    err = remote_power_display_sleep();
    if (err < 0) {
        LOG_WRN("Could not put the display to sleep (%d)", err);
    }
    pm_run(display, PM_DEVICE_ACTION_TURN_OFF);

    pm_run(touch, PM_DEVICE_ACTION_SUSPEND);
    pm_run(touch, PM_DEVICE_ACTION_TURN_OFF);

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    pm_run(light_sensor, PM_DEVICE_ACTION_SUSPEND);
    pm_run(light_sensor, PM_DEVICE_ACTION_TURN_OFF);
#endif

    // The buses' pins go to their sleep states, released.
    pm_run(spi, PM_DEVICE_ACTION_SUSPEND);
    pm_run(i2c, PM_DEVICE_ACTION_SUSPEND);

    err = remote_power_release_display_pins();
    if (err < 0) {
        LOG_ERR("Could not release the display pins (%d)", err);
    }

    gpio_pin_set_dt(&ext_power, 0);

    // PWM0 holds the backlight pin high, the backlight off, until VCC is gone,
    // as in deep sleep (universal_remote_common.dtsi).
    backlight_pwms_run(PM_DEVICE_ACTION_SUSPEND);

    LOG_INF("Light sleep in %lld ms", k_uptime_get() - start);
}

static void power_up(void)
{
    int64_t start = k_uptime_get();
    int err;

    // PWM0 first: it drives the backlight pin high, off, before VCC returns.
    backlight_pwms_run(PM_DEVICE_ACTION_RESUME);

    gpio_pin_set_dt(&ext_power, 1);
    k_msleep(EXT_POWER_DELAY_MS);

    err = remote_power_restore_display_pins();
    if (err < 0) {
        LOG_ERR("Could not set the display pins up (%d)", err);
    }

    pm_run(i2c, PM_DEVICE_ACTION_RESUME);
    err = remote_power_i2c_recover();
    if (err < 0) {
        LOG_WRN("Could not recover the I2C bus (%d)", err);
    }
    pm_run(spi, PM_DEVICE_ACTION_RESUME);

    gpio_pin_interrupt_configure_dt(&imu_int, GPIO_INT_DISABLE);
    err = remote_power_mpu_disarm();
    if (err < 0) {
        LOG_WRN("Could not clear MPU6050 wake-on-motion (%d)", err);
    }
#if HAS_MOTION_POINTER
    motion_pointer_resume();
#endif

    // The display before the rest, so the screen is back soonest.
    pm_run(display, PM_DEVICE_ACTION_TURN_ON);
    pm_run(display, PM_DEVICE_ACTION_RESUME);

    // Draws a whole frame, then unblanks.
    err = dt_lvgl_resume(LVGL_RESUME_TIMEOUT);
    if (err < 0) {
        LOG_WRN("Could not resume LVGL (%d)", err);
    }
    backlight_restore();

    LOG_INF("Screen back in %lld ms", k_uptime_get() - start);

    pm_run(touch, PM_DEVICE_ACTION_TURN_ON);
    pm_run(touch, PM_DEVICE_ACTION_RESUME);

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    pm_run(light_sensor, PM_DEVICE_ACTION_TURN_ON);
    pm_run(light_sensor, PM_DEVICE_ACTION_RESUME);
    auto_brightness_set_sensor_powered(dimmer, true);
#endif

#if IS_ENABLED(CONFIG_IR_RX)
    if (ir_rx_was_enabled) {
        ir_rx_set_enabled(true);
    }
#endif

    LOG_INF("Awake in %lld ms", k_uptime_get() - start);
}

// Brings the power in line with ZMK's activity state. A change while this
// runs submits it again, so it ends matching the latest state.
static void light_sleep_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    bool idle = zmk_activity_get_state() != ZMK_ACTIVITY_ACTIVE;

    if (idle && !powered_down) {
        power_down();
        powered_down = true;
    } else if (!idle && powered_down) {
        power_up();
        powered_down = false;
    }
}

static K_WORK_DEFINE(light_sleep_work, light_sleep_handler);

static int light_sleep_listener(const zmk_event_t *eh)
{
    if (as_zmk_activity_state_changed(eh) != NULL) {
        k_work_submit_to_queue(&light_sleep_q, &light_sleep_work);
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(remote_light_sleep, light_sleep_listener);
ZMK_SUBSCRIPTION(remote_light_sleep, zmk_activity_state_changed);

static int light_sleep_init(void)
{
    static const struct k_work_queue_config config = {.name = "light_sleep"};

    k_work_queue_start(&light_sleep_q, light_sleep_stack,
                       K_THREAD_STACK_SIZEOF(light_sleep_stack), LIGHT_SLEEP_PRIORITY, &config);

    gpio_init_callback(&imu_int_cb, imu_int_isr, BIT(imu_int.pin));
    int err = gpio_add_callback_dt(&imu_int, &imu_int_cb);
    if (err < 0) {
        LOG_ERR("Could not add the motion wake callback (%d)", err);
    }

    return 0;
}

SYS_INIT(light_sleep_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
