#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// One decoded BTHome object (include/bthome_observer.h delivers them), and
// helpers to turn it into numbers and text without floating point.

#ifdef CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_MAX_BYTES
#define BTHOME_VALUE_MAX_BYTES CONFIG_UNIVERSAL_REMOTE_BTHOME_OBSERVER_MAX_BYTES
#else
#define BTHOME_VALUE_MAX_BYTES 16
#endif

enum bthome_value_type {
    // Every fixed-size object: sensors, binary sensors, counts, events.
    BTHOME_VALUE_NUMBER,
    // Length-prefixed objects: text, raw and command. Longer ones are cut to
    // BTHOME_VALUE_MAX_BYTES.
    BTHOME_VALUE_BYTES,
};

struct bthome_value {
    enum bthome_value_type type;
    union {
        struct {
            // The value is raw * 10^exponent: a temperature of 0x02 (sint16,
            // 0.01 °C) sent as 2150 is raw 2150, exponent -2, 21.50 °C.
            // Signed objects are sign-extended. A factor that isn't a power of
            // ten, such as 0x58's 0.35, is already multiplied into raw.
            int64_t raw;
            int8_t exponent;
        } number;
        struct {
            uint8_t len;
            uint8_t data[BTHOME_VALUE_MAX_BYTES];
        } bytes;
    };
};

// Whether two values are the same: same type and number, or same bytes.
bool bthome_value_equal(const struct bthome_value *a, const struct bthome_value *b);

// A number in units of 10^exponent, rounded half away from zero: 21.45 °C
// (raw 2145, exponent -2) is 215 at exponent -1. -EINVAL for bytes, -ERANGE if
// it doesn't fit.
int bthome_value_scaled(const struct bthome_value *value, int8_t exponent, int32_t *out);

// Writes a number with this many decimals, rounded half away from zero, so
// 21.45 °C with 1 decimal is "21.5"; or bytes as they are, for text. Always
// NUL-terminated. Returns the length written, -ENOSPC if buf is too small or
// -EINVAL for more than 9 decimals.
int bthome_value_format(const struct bthome_value *value, uint8_t decimals, char *buf,
                        size_t size);
