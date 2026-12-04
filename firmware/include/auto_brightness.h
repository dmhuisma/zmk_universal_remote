#pragma once

#include <stdbool.h>

#include <zephyr/device.h>

// The auto-brightness dimmer (src/auto_brightness.c): dims the screen
// backlight in dim light, with CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS.

// Turns the dimming on or off. Off, the backlight fades up to the set
// brightness. On by default; src/brightness.c saves the choice.
int auto_brightness_set_enabled(const struct device *dev, bool enabled);

bool auto_brightness_is_enabled(const struct device *dev);

// The light sensor's power is about to be cut (false), or is back and the
// sensor set up again (true), for light sleep (src/light_sleep.c). Off, the
// sensor isn't read, and this waits for a reading under way to finish. Back
// on, readings start again after the sensor's first integration time. The
// dimming stays where it was until then. -ENOTSUP without
// CONFIG_UNIVERSAL_REMOTE_AUTO_BRIGHTNESS.
int auto_brightness_set_sensor_powered(const struct device *dev, bool powered);
