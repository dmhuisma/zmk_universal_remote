#pragma once

// What deep sleep (src/sleep.c) and light sleep (src/light_sleep.c) share,
// in src/remote_power.c. Both cut VCC, the switched rail to the display, the
// touch controller, the light sensor and the I2C pull-ups, while the MPU6050
// stays on the battery to wake the remote on motion.

// Arms the MPU6050's wake-on-motion: its INT pin goes high, and stays high,
// on motion. Needs the I2C bus, so before VCC is cut.
int remote_power_mpu_arm(void);

// Undoes remote_power_mpu_arm() and releases the latched interrupt. The
// MPU6050 keeps its registers through a nRF52 reset, so also at boot.
int remote_power_mpu_disarm(void);

// Display Off, then Sleep In, so the panel is idle when VCC goes.
int remote_power_display_sleep(void);

// Releases the GPIOs to the display header (J1), which would otherwise power
// the display and touch controller through their input protection once VCC is
// cut. The SPI, I2C and PWM pins go to their sleep states with their devices.
int remote_power_release_display_pins(void);

// Sets the display's CS, DC and reset pins up again, as their drivers did at
// boot, once VCC is back. The touch controller's pins are its driver's.
int remote_power_restore_display_pins(void);

// Clocks the I2C bus free. VCC, and the I2C pull-ups with it, going off and
// on can leave the MPU6050 holding SDA low.
int remote_power_i2c_recover(void);
