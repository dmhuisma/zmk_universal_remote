#include <auto_brightness_curve.h>

// log2(x) in Q16 fixed point, for x >= 1.
static int32_t log2_q16(uint32_t x)
{
    int32_t integer = 31 - __builtin_clz(x);
    // x / 2^integer, in [1, 2), as Q31.
    uint64_t mantissa = (uint64_t)x << (31 - integer);
    int32_t fraction = 0;

    // Squaring the mantissa doubles its logarithm: each square that reaches
    // 2 gives the next bit of the fraction.
    for (int bit = 15; bit >= 0; bit--) {
        mantissa = (mantissa * mantissa) >> 31;
        if (mantissa >= (UINT64_C(2) << 31)) {
            mantissa >>= 1;
            fraction |= 1 << bit;
        }
    }

    return (integer << 16) | fraction;
}

static uint32_t isqrt64(uint64_t x)
{
    uint64_t root = 0;
    uint64_t bit = UINT64_C(1) << 62;

    while (bit > x) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (x >= root + bit) {
            x -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }

    return (uint32_t)root;
}

uint16_t auto_brightness_factor(const struct auto_brightness_curve *curve, uint32_t millilux)
{
    if (millilux <= curve->dark_millilux) {
        return curve->floor_permille;
    }
    if (millilux >= curve->bright_millilux) {
        return AUTO_BRIGHTNESS_FACTOR_FULL;
    }

    int64_t log_dark = log2_q16(curve->dark_millilux);
    int64_t span = log2_q16(curve->bright_millilux) - log_dark;
    int64_t position = log2_q16(millilux) - log_dark;
    int64_t range = AUTO_BRIGHTNESS_FACTOR_FULL - curve->floor_permille;

    return curve->floor_permille + (uint16_t)((range * position + span / 2) / span);
}

uint16_t auto_brightness_fade(uint16_t from, uint16_t target, uint16_t floor_permille,
                              uint32_t elapsed_ms, uint32_t brighten_ms, uint32_t dim_ms)
{
    uint32_t distance = target > from ? target - from : from - target;
    uint32_t duration_ms = target > from ? brighten_ms : dim_ms;
    uint32_t range = AUTO_BRIGHTNESS_FACTOR_FULL - floor_permille;

    if (distance == 0 || duration_ms == 0 || range == 0) {
        return target;
    }

    uint64_t moved = (uint64_t)range * elapsed_ms / duration_ms;

    if (moved >= distance) {
        return target;
    }
    return target > from ? from + (uint16_t)moved : from - (uint16_t)moved;
}

uint32_t auto_brightness_pulse(uint32_t period, uint8_t level, uint16_t factor)
{
    if (level == 0) {
        return 0;
    }
    if (factor > AUTO_BRIGHTNESS_FACTOR_FULL) {
        factor = AUTO_BRIGHTNESS_FACTOR_FULL;
    }

    // (factor / 1000)^2.5 in ppm: (factor / 1000)^2, in ppm, is factor^2,
    // and sqrt(factor / 1000), in ppm, is sqrt(factor * 10^9).
    uint64_t scale_ppm = (uint64_t)factor * factor * isqrt64((uint64_t)factor * 1000000000) /
                         1000000;
    uint64_t pulse = (uint64_t)period * level * scale_ppm / 100000000;
    // 1% duty, no more than the undimmed pulse since level is at least 1.
    uint64_t min_pulse = (uint64_t)period / 100;

    return (uint32_t)(pulse < min_pulse ? min_pulse : pulse);
}
