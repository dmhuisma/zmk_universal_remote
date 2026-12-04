#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/pm/device.h>

#include "remote_power.h"

LOG_MODULE_REGISTER(remote_power, CONFIG_ZMK_LOG_LEVEL);

// The MPU6050 register sequences follow the ESPHome project's
// accelerometer.yaml.

// AD0 is low.
#define MPU6050_ADDR 0x68

#define MPU6050_CONFIG 0x1A
#define MPU6050_ACCEL_CONFIG 0x1C
#define MPU6050_MOT_THR 0x1F
#define MPU6050_MOT_DUR 0x20
#define MPU6050_INT_PIN_CFG 0x37
#define MPU6050_INT_ENABLE 0x38
#define MPU6050_INT_STATUS 0x3A
#define MPU6050_MOT_DETECT_CTRL 0x69
#define MPU6050_PWR_MGMT_1 0x6B
#define MPU6050_PWR_MGMT_2 0x6C

// Wake-on-motion threshold (CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_THRESHOLD),
// documented as ~2 mg per count. Lower is more sensitive.
#define MPU6050_MOTION_THRESHOLD CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_THRESHOLD

// How often the accelerometer samples while asleep: PWR_MGMT_2's LP_WAKE_CTRL
// (CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_RATE_*). Motion is only seen at the
// next sample, so this sets the wake latency, and the MPU6050's current.
#if IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_RATE_1_25HZ)
#define MPU6050_LP_WAKE_CTRL 0
#elif IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_RATE_20HZ)
#define MPU6050_LP_WAKE_CTRL 2
#elif IS_ENABLED(CONFIG_UNIVERSAL_REMOTE_MOTION_WAKE_RATE_40HZ)
#define MPU6050_LP_WAKE_CTRL 3
#else
#define MPU6050_LP_WAKE_CTRL 1
#endif

// Generous: the datasheet gives the accelerometer tens of milliseconds to start.
#define MPU6050_ACCEL_STARTUP_MS 50

// After EXT_POWER (81 in ZMK's ext_power_generic.c, which waits for VCC to
// settle) and before the CST816 driver first uses the bus.
#define I2C_RECOVER_INIT_PRIORITY 82
BUILD_ASSERT(I2C_RECOVER_INIT_PRIORITY < CONFIG_INPUT_INIT_PRIORITY,
             "The I2C bus must be recovered before the touch driver starts");

#define DISPLAY_DBI DT_PARENT(DT_CHOSEN(zephyr_display))
#define TOUCH_NODE DT_NODELABEL(cst816)

#define TRY(expr)                                                                                  \
    do {                                                                                           \
        err = (expr);                                                                              \
        if (err < 0) {                                                                             \
            return err;                                                                            \
        }                                                                                          \
    } while (0)

static const struct device *const i2c = DEVICE_DT_GET(DT_NODELABEL(i2c0));
static const struct device *const display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static const struct gpio_dt_spec display_cs =
    GPIO_DT_SPEC_GET_BY_IDX(DT_PHANDLE(DISPLAY_DBI, spi_dev), cs_gpios, 0);
static const struct gpio_dt_spec display_dc = GPIO_DT_SPEC_GET(DISPLAY_DBI, dc_gpios);
static const struct gpio_dt_spec display_reset = GPIO_DT_SPEC_GET(DISPLAY_DBI, reset_gpios);
static const struct gpio_dt_spec touch_irq = GPIO_DT_SPEC_GET(TOUCH_NODE, irq_gpios);
static const struct gpio_dt_spec touch_reset = GPIO_DT_SPEC_GET(TOUCH_NODE, rst_gpios);

static int mpu6050_write(uint8_t reg, uint8_t value)
{
    return i2c_reg_write_byte(i2c, MPU6050_ADDR, reg, value);
}

static int mpu6050_read(uint8_t reg, uint8_t *value)
{
    return i2c_reg_read_byte(i2c, MPU6050_ADDR, reg, value);
}

int remote_power_mpu_arm(void)
{
    uint8_t accel_config;
    uint8_t int_status;
    int err;

    // Disable interrupts while reconfiguring. Accel only, on the internal
    // oscillator (required once the gyros are in standby), temp disabled.
    TRY(mpu6050_write(MPU6050_INT_ENABLE, 0x00));
    TRY(mpu6050_write(MPU6050_PWR_MGMT_1, 0x08));
    TRY(mpu6050_write(MPU6050_PWR_MGMT_2, 0x07));
    // No low-pass filter, as at power-on. src/motion_pointer.c sets one while
    // it reads the gyroscope, and sleep can come while it is.
    TRY(mpu6050_write(MPU6050_CONFIG, 0x00));

    // After power-up the MPU6050 sits in sleep mode until the write above.
    // Give the accelerometer time to start, or the reference held below is
    // taken from unsettled samples and reads as motion straight away.
    k_msleep(MPU6050_ACCEL_STARTUP_MS);

    // Keep the ±2 g range; reset the motion high-pass filter.
    TRY(mpu6050_read(MPU6050_ACCEL_CONFIG, &accel_config));
    accel_config &= ~0x07;
    TRY(mpu6050_write(MPU6050_ACCEL_CONFIG, accel_config));

    // Threshold held for one sample; 1 ms accel on-delay and a motion counter
    // decrement of 1.
    TRY(mpu6050_write(MPU6050_MOT_THR, MPU6050_MOTION_THRESHOLD));
    TRY(mpu6050_write(MPU6050_MOT_DUR, 1));
    TRY(mpu6050_write(MPU6050_MOT_DETECT_CTRL, 0x15));

    // INT active-high, push-pull, latched until INT_STATUS is read.
    TRY(mpu6050_write(MPU6050_INT_PIN_CFG, 0x20));
    TRY(mpu6050_read(MPU6050_INT_STATUS, &int_status));
    TRY(mpu6050_write(MPU6050_INT_ENABLE, 0x40));

    // Let the filter settle, then hold the current orientation as the
    // reference so any change from it counts as motion.
    TRY(mpu6050_write(MPU6050_ACCEL_CONFIG, accel_config | 0x01));
    k_msleep(10);
    TRY(mpu6050_write(MPU6050_ACCEL_CONFIG, accel_config | 0x07));

    // Low-power accel cycling at MPU6050_LP_WAKE_CTRL's rate, gyros off.
    TRY(mpu6050_write(MPU6050_PWR_MGMT_2, (MPU6050_LP_WAKE_CTRL << 6) | 0x07));
    TRY(mpu6050_write(MPU6050_PWR_MGMT_1, 0x28));

    // Release anything latched while the reference was being set up.
    TRY(mpu6050_read(MPU6050_INT_STATUS, &int_status));

    return 0;
}

int remote_power_mpu_disarm(void)
{
    uint8_t value;
    int err;

    TRY(mpu6050_write(MPU6050_INT_ENABLE, 0x00));
    TRY(mpu6050_read(MPU6050_INT_STATUS, &value));

    // Leave cycle mode and bring the gyros out of standby.
    TRY(mpu6050_read(MPU6050_PWR_MGMT_1, &value));
    TRY(mpu6050_write(MPU6050_PWR_MGMT_1, value & ~0x20));
    TRY(mpu6050_write(MPU6050_PWR_MGMT_2, 0x00));

    // Clear the motion high-pass filter "hold" setting.
    TRY(mpu6050_read(MPU6050_ACCEL_CONFIG, &value));
    TRY(mpu6050_write(MPU6050_ACCEL_CONFIG, value & ~0x07));

    return 0;
}

int remote_power_display_sleep(void)
{
    int err;

    TRY(display_blanking_on(display));
    TRY(pm_device_action_run(display, PM_DEVICE_ACTION_SUSPEND));

    return 0;
}

// The GPIOs to the display header (J1).
static const struct gpio_dt_spec *const display_pins[] = {
    &display_cs, &display_dc, &display_reset, &touch_reset, &touch_irq,
};

// The pins are disconnected rather than driven low: with VCC off, nothing
// pulls them up. On rev 1, TP_RST is on P0.10, and the matrix holds its NFC
// pad partner P0.09 high through sleep, which leaks current between the two
// if P0.10 is driven low.
//
// The display, SPI and touch drivers set these pins' direction only at init
// (or, for light sleep, on power-up), so they stay released even if the LVGL
// thread draws again before power-off.
int remote_power_release_display_pins(void)
{
    int err;

    // The touch IRQ goes low with VCC.
    TRY(gpio_pin_interrupt_configure_dt(&touch_irq, GPIO_INT_DISABLE));

    for (size_t i = 0; i < ARRAY_SIZE(display_pins); i++) {
        TRY(gpio_pin_configure_dt(display_pins[i], GPIO_DISCONNECTED));
    }

    return 0;
}

int remote_power_restore_display_pins(void)
{
    int err;

    // As spi_context.h and mipi_dbi_spi.c set them up.
    TRY(gpio_pin_configure_dt(&display_cs, GPIO_OUTPUT_INACTIVE));
    TRY(gpio_pin_configure_dt(&display_dc, GPIO_OUTPUT));
    TRY(gpio_pin_configure_dt(&display_reset, GPIO_OUTPUT_INACTIVE));

    return 0;
}

int remote_power_i2c_recover(void)
{
    if (!device_is_ready(i2c)) {
        return -ENODEV;
    }

    return i2c_recover_bus(i2c);
}

// VCC, and the I2C pull-ups with it, was off through deep sleep while the
// MPU6050 stayed powered, so clock the bus free before the touch controller
// first uses it.
static int boot_i2c_recover(void)
{
    int err = remote_power_i2c_recover();
    if (err < 0 && err != -ENODEV) {
        LOG_WRN("Could not recover the I2C bus (%d)", err);
    }

    return 0;
}

SYS_INIT(boot_i2c_recover, POST_KERNEL, I2C_RECOVER_INIT_PRIORITY);

// Waking from deep sleep is a reboot, and the MPU6050 is still armed. Done on
// every boot: a reset during light sleep leaves it armed too.
static int boot_mpu_disarm(void)
{
    if (!device_is_ready(i2c)) {
        LOG_ERR("I2C bus is not ready");
        return 0;
    }

    int err = remote_power_mpu_disarm();
    if (err < 0) {
        LOG_WRN("Could not clear MPU6050 wake-on-motion (%d)", err);
    }

    return 0;
}

SYS_INIT(boot_mpu_disarm, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
