#pragma once

// The arithmetic of the auto-brightness dimmer (src/auto_brightness.c), kept
// free of Zephyr so tests/auto_brightness can check it on its own.
//
// A "factor" is how bright the screen looks, in permille of the set
// brightness: 1000 is the set brightness, floor_permille the dimmest.

#include <stdint.h>

#define AUTO_BRIGHTNESS_FACTOR_FULL 1000

struct auto_brightness_curve {
    // The factor at or below dark_millilux.
    uint16_t floor_permille;
    // At least 1000 (1 lux), and less than bright_millilux.
    uint32_t dark_millilux;
    uint32_t bright_millilux;
};

// The factor for a light level, rising with its logarithm from the floor at
// dark_millilux to AUTO_BRIGHTNESS_FACTOR_FULL at bright_millilux.
uint16_t auto_brightness_factor(const struct auto_brightness_curve *curve, uint32_t millilux);

// Where a fade from `from` to target is, elapsed_ms after it started: a fade
// over the whole range (floor to full) takes brighten_ms going up and dim_ms
// going down. Worked out from the fade's start rather than step by step, so
// rounding never adds up and the fade takes its time however irregular the
// steps. Never overshoots.
uint16_t auto_brightness_fade(uint16_t from, uint16_t target, uint16_t floor_permille,
                              uint32_t elapsed_ms, uint32_t brighten_ms, uint32_t dim_ms);

// The PWM pulse for the set brightness level (0-100, PWM duty in percent, as
// ZMK's backlight sets it) dimmed by factor. Perceived brightness goes as
// duty^(1/2.5) (src/brightness.c), so the duty is scaled by factor^2.5.
// Not below 1% duty, the lowest brightness step, unless level is lower.
uint32_t auto_brightness_pulse(uint32_t period, uint8_t level, uint16_t factor);
