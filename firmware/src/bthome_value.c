#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "bthome_value.h"

// Number helpers for struct bthome_value, in integers only: printf without
// float support can't print a double, and the libc in use may not print
// 64-bit integers either. No Zephyr dependencies, for tests/bthome_parse.

#define MAX_DECIMALS 9

bool bthome_value_equal(const struct bthome_value *a, const struct bthome_value *b)
{
    if (a->type != b->type) {
        return false;
    }

    if (a->type == BTHOME_VALUE_NUMBER) {
        return a->number.raw == b->number.raw && a->number.exponent == b->number.exponent;
    }

    return a->bytes.len == b->bytes.len && memcmp(a->bytes.data, b->bytes.data, a->bytes.len) == 0;
}

static uint64_t power_of_ten(unsigned int n)
{
    uint64_t result = 1;

    while (n-- > 0) {
        result *= 10;
    }

    return result;
}

// The number in units of 10^exponent, rounded half away from zero, as a sign
// and a magnitude. -ERANGE if it doesn't fit in 64 bits.
static int rescale(const struct bthome_value *value, int8_t exponent, bool *negative,
                   uint64_t *magnitude)
{
    if (value->type != BTHOME_VALUE_NUMBER) {
        return -EINVAL;
    }

    int64_t raw = value->number.raw;
    *negative = raw < 0;
    uint64_t m = *negative ? (uint64_t)0 - (uint64_t)raw : (uint64_t)raw;
    int shift = value->number.exponent - exponent;

    if (shift > 0) {
        // 10^19 is past 64 bits.
        if (shift > 18) {
            return m == 0 ? 0 : -ERANGE;
        }
        uint64_t factor = power_of_ten(shift);
        if (m > UINT64_MAX / factor) {
            return -ERANGE;
        }
        m *= factor;
    } else if (shift < 0) {
        if (-shift > 19) {
            m = 0;
        } else {
            uint64_t divisor = power_of_ten(-shift);
            uint64_t rest = m % divisor;
            m /= divisor;
            if (rest >= divisor - rest) {
                m++;
            }
        }
    }

    *magnitude = m;
    if (m == 0) {
        *negative = false;
    }

    return 0;
}

int bthome_value_scaled(const struct bthome_value *value, int8_t exponent, int32_t *out)
{
    bool negative;
    uint64_t magnitude;
    int err = rescale(value, exponent, &negative, &magnitude);
    if (err < 0) {
        return err;
    }

    if (magnitude > (negative ? (uint64_t)INT32_MAX + 1 : (uint64_t)INT32_MAX)) {
        return -ERANGE;
    }

    *out = negative ? (int32_t)(0 - magnitude) : (int32_t)magnitude;
    return 0;
}

int bthome_value_format(const struct bthome_value *value, uint8_t decimals, char *buf,
                        size_t size)
{
    if (size == 0) {
        return -ENOSPC;
    }

    if (value->type == BTHOME_VALUE_BYTES) {
        if (value->bytes.len >= size) {
            return -ENOSPC;
        }
        memcpy(buf, value->bytes.data, value->bytes.len);
        buf[value->bytes.len] = '\0';
        return value->bytes.len;
    }

    if (decimals > MAX_DECIMALS) {
        return -EINVAL;
    }

    bool negative;
    uint64_t magnitude;
    int err = rescale(value, -(int8_t)decimals, &negative, &magnitude);
    if (err < 0) {
        return err;
    }

    // Digits from the right: at least one before the point.
    char digits[24];
    size_t count = 0;
    do {
        digits[count++] = '0' + magnitude % 10;
        magnitude /= 10;
    } while (magnitude > 0 || count < (size_t)decimals + 1);

    size_t len = negative + count + (decimals > 0);
    if (len >= size) {
        return -ENOSPC;
    }

    size_t pos = 0;
    if (negative) {
        buf[pos++] = '-';
    }
    while (count > 0) {
        if (count == decimals) {
            buf[pos++] = '.';
        }
        buf[pos++] = digits[--count];
    }
    buf[pos] = '\0';

    return pos;
}
