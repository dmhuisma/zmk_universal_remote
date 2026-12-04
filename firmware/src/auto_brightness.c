#define DT_DRV_COMPAT universal_remote_auto_brightness

#include <errno.h>
#include <stdlib.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/led.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <auto_brightness.h>
#include <auto_brightness_curve.h>

LOG_MODULE_REGISTER(auto_brightness, CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS_LOG_LEVEL);

// The screen backlight: an LED device for ZMK's backlight that drives the
// backlight PWM, and, with CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS, dims it
// below the brightness ZMK sets as an ambient light sensor reads less light.
// See dts/bindings/led/universal-remote,auto-brightness.yaml.
//
// ZMK's brightness stays the setting: it is what the More screen shows and
// ZMK saves, and the dimming never changes it. The dimming is a factor
// (include/auto_brightness_curve.h) the PWM duty is scaled by. A thread reads
// the sensor while the backlight is on, sets the factor the light calls for
// as the target, and fades the factor to it.
//
// The PWM is driven directly rather than through a pwm-leds device, whose
// whole-percent duty steps would show in a fade at low brightness.

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1,
             "Exactly one universal-remote,auto-brightness node is supported");

#define AB_NODE DT_DRV_INST(0)

static const struct pwm_dt_spec led_pwms[] = {DT_FOREACH_CHILD_SEP(AB_NODE, PWM_DT_SPEC_GET, (, ))};
BUILD_ASSERT(ARRAY_SIZE(led_pwms) == 1, "The auto-brightness node needs exactly one LED child");

static const struct pwm_dt_spec *const backlight = &led_pwms[0];

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)

BUILD_ASSERT(DT_PROP(AB_NODE, floor_percent) >= 0 && DT_PROP(AB_NODE, floor_percent) <= 100,
             "floor-percent must be 0-100");
BUILD_ASSERT(DT_PROP(AB_NODE, dark_lux) >= 1, "dark-lux must be at least 1");
BUILD_ASSERT(DT_PROP(AB_NODE, bright_lux) > DT_PROP(AB_NODE, dark_lux),
             "bright-lux must be above dark-lux");

static const struct device *const sensor = DEVICE_DT_GET(DT_PHANDLE(AB_NODE, sensor));

static const struct auto_brightness_curve curve = {
    .floor_permille = DT_PROP(AB_NODE, floor_percent) * 10,
    .dark_millilux = DT_PROP(AB_NODE, dark_lux) * 1000,
    .bright_millilux = DT_PROP(AB_NODE, bright_lux) * 1000,
};

#define SAMPLE_INTERVAL_MS DT_PROP(AB_NODE, sample_interval_ms)
#define BRIGHTEN_MS DT_PROP(AB_NODE, brighten_ms)
#define DIM_MS DT_PROP(AB_NODE, dim_ms)

// The fade's step. 50 ms steps over the default fades are too small to see.
#define FADE_STEP_MS 50

// A new reading only moves the target if it calls for a factor this
// different, so the fade doesn't hunt over small changes in the light.
#define TARGET_HYSTERESIS_PERMILLE 20

// After this many failed readings in a row, give up dimming until a reading
// succeeds again: a dimmed screen with nothing to undim it is worse than a
// bright one.
#define MAX_FAILED_READINGS 3

// The sensor's first reading, after it starts, takes one integration time:
// 100 ms by default, up to 400 ms.
#define SENSOR_FIRST_READING_MS 450

#endif // IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)

static K_MUTEX_DEFINE(lock);

static struct {
    // ZMK's brightness, 0-100% duty.
    uint8_t level;
    // The factor the backlight is driven at.
    uint16_t factor;
#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    // The factor being faded to.
    uint16_t target;
    bool enabled;
    // The sensor started at boot, and isn't powered off for light sleep.
    bool sensor_started;
    bool sensor_ready;
    // When the sensor's first reading after power returned is ready.
    int64_t sensor_ready_at;
    // False from when the backlight comes on until the next reading, or the
    // decision not to dim. The first factor after that is set at once
    // rather than faded to, so a screen turned on in the dark doesn't start
    // bright and fade down.
    bool settled;
    bool sample_now;
    uint8_t failed_readings;
    int64_t next_sample;
    // Where and when the fade to target started.
    uint16_t fade_from;
    int64_t fade_start;
#endif
} state = {
#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    // Until the first reading, dimmed: brightening a dark screen once the
    // light is known looks better than dimming a bright one.
    .factor = DT_PROP(AB_NODE, floor_percent) * 10,
    .target = DT_PROP(AB_NODE, floor_percent) * 10,
    .enabled = true,
#else
    .factor = AUTO_BRIGHTNESS_FACTOR_FULL,
#endif
};

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
static K_SEM_DEFINE(wake, 0, 1);
// Held through each read of the sensor, so its power is only cut between reads.
static K_MUTEX_DEFINE(sensor_lock);
#endif

// With lock held.
static int apply(void)
{
    uint32_t pulse = auto_brightness_pulse(backlight->period, state.level, state.factor);
    int err = pwm_set_pulse_dt(backlight, pulse);

    if (err < 0) {
        LOG_ERR("Could not set the backlight PWM: %d", err);
    }

    return err;
}

static int auto_brightness_set_brightness(const struct device *dev, uint32_t led, uint8_t value)
{
    ARG_UNUSED(dev);

    // Zephyr LED brightness is 0-100.
    if (led != 0 || value > 100) {
        return -EINVAL;
    }

    k_mutex_lock(&lock, K_FOREVER);

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    if (state.level == 0 && value > 0) {
        state.settled = false;
        state.sample_now = true;
    }
#endif
    state.level = value;
    int err = apply();

    k_mutex_unlock(&lock);

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)
    k_sem_give(&wake);
#endif

    return err;
}

static const struct led_driver_api auto_brightness_api = {
    .set_brightness = auto_brightness_set_brightness,
};

#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)

// With lock held. Sets the target, and the factor too if it isn't settled;
// otherwise a fade to it starts from where the factor is.
static void set_target(uint16_t target)
{
    if (!state.settled) {
        state.target = target;
        state.factor = target;
        state.settled = true;
        apply();
        return;
    }

    if (target != state.target) {
        state.target = target;
        state.fade_from = state.factor;
        state.fade_start = k_uptime_get();
    }
}

int auto_brightness_set_enabled(const struct device *dev, bool enabled)
{
    ARG_UNUSED(dev);

    k_mutex_lock(&lock, K_FOREVER);

    state.enabled = enabled;
    if (enabled) {
        state.sample_now = true;
    } else {
        set_target(AUTO_BRIGHTNESS_FACTOR_FULL);
    }

    k_mutex_unlock(&lock);
    k_sem_give(&wake);

    LOG_INF("Auto brightness %s", enabled ? "on" : "off");

    return 0;
}

bool auto_brightness_is_enabled(const struct device *dev)
{
    ARG_UNUSED(dev);

    return state.enabled;
}

// Without lock held: the read takes a few milliseconds of I2C.
static int read_millilux(uint32_t *millilux)
{
    struct sensor_value lux;
    int err = sensor_sample_fetch_chan(sensor, SENSOR_CHAN_LIGHT);

    if (err == 0) {
        err = sensor_channel_get(sensor, SENSOR_CHAN_LIGHT, &lux);
    }
    if (err < 0) {
        return err;
    }

    int64_t value = (int64_t)lux.val1 * 1000 + lux.val2 / 1000;

    *millilux = (uint32_t)CLAMP(value, 0, UINT32_MAX);
    return 0;
}

// With lock held, which it drops for the read.
static void sample(void)
{
    uint32_t millilux = 0;

    k_mutex_unlock(&lock);
    k_mutex_lock(&sensor_lock, K_FOREVER);
    // Powered off while the lock was dropped: the read would only fail.
    int err = state.sensor_ready ? read_millilux(&millilux) : -EAGAIN;
    k_mutex_unlock(&sensor_lock);
    k_mutex_lock(&lock, K_FOREVER);

    if (err == -EAGAIN) {
        return;
    }

    // Turned off, or the backlight turned off, during the read.
    if (!state.enabled || state.level == 0) {
        return;
    }

    if (err < 0) {
        // The LTR-329 driver gives -EINVAL for a reading that is nearly all
        // infrared, such as one taken during an IR LED burst, and -EBUSY for
        // no new data. Both pass; only a run of failures counts.
        if (state.failed_readings < MAX_FAILED_READINGS) {
            state.failed_readings++;
            if (state.failed_readings == MAX_FAILED_READINGS) {
                LOG_WRN("Light sensor readings failing (%d), not dimming", err);
                set_target(AUTO_BRIGHTNESS_FACTOR_FULL);
            }
        }
        return;
    }

    state.failed_readings = 0;

    uint16_t target = auto_brightness_factor(&curve, millilux);

    LOG_DBG("%u.%03u lux: %u.%u%% of the set brightness", millilux / 1000, millilux % 1000,
            target / 10, target % 10);

    if (!state.settled || abs((int)target - (int)state.target) >= TARGET_HYSTERESIS_PERMILLE) {
        set_target(target);
    }
}

// With lock held. Reads the sensor if a reading is due, takes a fade step,
// and returns how long the thread can wait before the next call.
static k_timeout_t step(void)
{
    int64_t now = k_uptime_get();
    bool reading = state.sensor_ready && state.enabled && state.level > 0;
    // Back from light sleep, waiting for the sensor's first reading.
    bool warming = reading && now < state.sensor_ready_at;

    if (reading && !warming && (state.sample_now || now >= state.next_sample)) {
        state.sample_now = false;
        state.next_sample = now + SAMPLE_INTERVAL_MS;
        sample();
    }

    if (state.factor != state.target) {
        now = k_uptime_get();
        state.factor = auto_brightness_fade(state.fade_from, state.target, curve.floor_permille,
                                            (uint32_t)(now - state.fade_start), BRIGHTEN_MS,
                                            DIM_MS);
        apply();
    }

    if (state.level == 0) {
        return K_FOREVER;
    }
    if (state.factor != state.target) {
        return K_MSEC(FADE_STEP_MS);
    }
    if (reading) {
        int64_t next = warming ? state.sensor_ready_at : state.next_sample;

        return K_MSEC(MAX(next - now, 0));
    }
    return K_FOREVER;
}

int auto_brightness_set_sensor_powered(const struct device *dev, bool powered)
{
    ARG_UNUSED(dev);

    // Lock order as in sample(): lock is never held while taking sensor_lock.
    k_mutex_lock(&sensor_lock, K_FOREVER);
    k_mutex_lock(&lock, K_FOREVER);

    if (state.sensor_started) {
        state.sensor_ready = powered;
        if (powered) {
            state.sensor_ready_at = k_uptime_get() + SENSOR_FIRST_READING_MS;
            state.sample_now = true;
            state.failed_readings = 0;
        }
    }

    k_mutex_unlock(&lock);
    k_mutex_unlock(&sensor_lock);
    k_sem_give(&wake);

    return 0;
}

// Starts the sensor, which has zephyr,deferred-init so that its start-up
// wait (100 ms for the LTR-329) runs here instead of holding up boot.
static void start_sensor(void)
{
    int err = device_init(sensor);

    // -ENOENT: not deferred, so started at boot.
    if (err < 0 && !(err == -ENOENT && device_is_ready(sensor))) {
        LOG_ERR("Light sensor %s didn't start (%d), not dimming", sensor->name, err);
        k_mutex_lock(&lock, K_FOREVER);
        set_target(AUTO_BRIGHTNESS_FACTOR_FULL);
        k_mutex_unlock(&lock);
        return;
    }

    k_sleep(K_MSEC(SENSOR_FIRST_READING_MS));

    k_mutex_lock(&lock, K_FOREVER);
    state.sensor_started = true;
    state.sensor_ready = true;
    state.sample_now = true;
    k_mutex_unlock(&lock);
}

static void auto_brightness_thread(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    start_sensor();

    for (;;) {
        k_mutex_lock(&lock, K_FOREVER);
        k_timeout_t timeout = step();
        k_mutex_unlock(&lock);

        k_sem_take(&wake, timeout);
    }
}

// Started after the APPLICATION init level, so after EXT_POWER has powered
// the sensor and the backlight device below is ready.
K_THREAD_DEFINE(auto_brightness_tid, CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS_THREAD_STACK_SIZE,
                auto_brightness_thread, NULL, NULL, NULL,
                CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS_THREAD_PRIORITY, 0, 0);

#else // IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)

int auto_brightness_set_enabled(const struct device *dev, bool enabled)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(enabled);

    return -ENOTSUP;
}

bool auto_brightness_is_enabled(const struct device *dev)
{
    ARG_UNUSED(dev);

    return false;
}

int auto_brightness_set_sensor_powered(const struct device *dev, bool powered)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(powered);

    return -ENOTSUP;
}

#endif // IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS)

static int auto_brightness_init(const struct device *dev)
{
    ARG_UNUSED(dev);

    if (!pwm_is_ready_dt(backlight)) {
        LOG_ERR("Backlight PWM not ready");
        return -ENODEV;
    }

    k_mutex_lock(&lock, K_FOREVER);
    int err = apply();
    k_mutex_unlock(&lock);

    return err;
}

DEVICE_DT_INST_DEFINE(0, auto_brightness_init, NULL, NULL, NULL, POST_KERNEL,
                      CONFIG_LED_INIT_PRIORITY, &auto_brightness_api);
