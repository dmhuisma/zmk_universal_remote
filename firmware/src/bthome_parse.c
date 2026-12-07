#include <errno.h>
#include <string.h>

#include <dt-bindings/bthome.h>

#include "bthome_parse.h"

// Decodes BTHome v2 objects (https://bthome.io/format/). The table follows
// bthome-ble's MEAS_TYPES, the parser Home Assistant uses, so a packet reads
// the same here as there. This file has no Zephyr dependencies, so
// tests/bthome_parse can build it on its own.

enum object_kind {
    // Not a known object: its length is unknown, so nothing after it can be
    // read.
    KIND_UNKNOWN,
    // A little-endian integer of `size` bytes.
    KIND_UNSIGNED,
    KIND_SIGNED,
    // A length byte, then that many bytes: text and raw.
    KIND_LENGTH_PREFIXED,
    // An opcode, then a byte whose low 5 bits are the length of the
    // arguments that follow.
    KIND_COMMAND,
};

struct object_type {
    uint8_t kind;
    uint8_t size;
    int8_t exponent;
    // A factor that isn't a power of ten, multiplied into the raw value.
    uint8_t multiplier;
};

#define U(size, exponent) {KIND_UNSIGNED, size, exponent, 1}
#define S(size, exponent) {KIND_SIGNED, size, exponent, 1}
#define BINARY U(1, 0)

static const struct object_type object_types[] = {
    [BTHOME_OBJ_PACKET_ID] = U(1, 0),
    [BTHOME_OBJ_BATTERY] = U(1, 0),
    [BTHOME_OBJ_TEMPERATURE] = S(2, -2),
    [BTHOME_OBJ_HUMIDITY] = U(2, -2),
    [BTHOME_OBJ_PRESSURE] = U(3, -2),
    [BTHOME_OBJ_ILLUMINANCE] = U(3, -2),
    [BTHOME_OBJ_MASS_KG] = U(2, -2),
    [BTHOME_OBJ_MASS_LB] = U(2, -2),
    [BTHOME_OBJ_DEW_POINT] = S(2, -2),
    [BTHOME_OBJ_COUNT] = U(1, 0),
    [BTHOME_OBJ_ENERGY] = U(3, -3),
    [BTHOME_OBJ_POWER] = U(3, -2),
    [BTHOME_OBJ_VOLTAGE] = U(2, -3),
    [BTHOME_OBJ_PM2_5] = U(2, 0),
    [BTHOME_OBJ_PM10] = U(2, 0),
    [BTHOME_OBJ_GENERIC_BOOLEAN] = BINARY,
    [BTHOME_OBJ_POWER_ON] = BINARY,
    [BTHOME_OBJ_OPENING] = BINARY,
    [BTHOME_OBJ_CO2] = U(2, 0),
    [BTHOME_OBJ_TVOC] = U(2, 0),
    [BTHOME_OBJ_MOISTURE] = U(2, -2),
    [BTHOME_OBJ_BATTERY_LOW] = BINARY,
    [BTHOME_OBJ_BATTERY_CHARGING] = BINARY,
    [BTHOME_OBJ_CARBON_MONOXIDE] = BINARY,
    [BTHOME_OBJ_COLD] = BINARY,
    [BTHOME_OBJ_CONNECTIVITY] = BINARY,
    [BTHOME_OBJ_DOOR] = BINARY,
    [BTHOME_OBJ_GARAGE_DOOR] = BINARY,
    [BTHOME_OBJ_GAS_DETECTED] = BINARY,
    [BTHOME_OBJ_HEAT] = BINARY,
    [BTHOME_OBJ_LIGHT] = BINARY,
    [BTHOME_OBJ_LOCK] = BINARY,
    [BTHOME_OBJ_MOISTURE_DETECTED] = BINARY,
    [BTHOME_OBJ_MOTION] = BINARY,
    [BTHOME_OBJ_MOVING] = BINARY,
    [BTHOME_OBJ_OCCUPANCY] = BINARY,
    [BTHOME_OBJ_PLUG] = BINARY,
    [BTHOME_OBJ_PRESENCE] = BINARY,
    [BTHOME_OBJ_PROBLEM] = BINARY,
    [BTHOME_OBJ_RUNNING] = BINARY,
    [BTHOME_OBJ_SAFETY] = BINARY,
    [BTHOME_OBJ_SMOKE] = BINARY,
    [BTHOME_OBJ_SOUND] = BINARY,
    [BTHOME_OBJ_TAMPER] = BINARY,
    [BTHOME_OBJ_VIBRATION] = BINARY,
    [BTHOME_OBJ_WINDOW] = BINARY,
    [BTHOME_OBJ_HUMIDITY_8] = U(1, 0),
    [BTHOME_OBJ_MOISTURE_8] = U(1, 0),
    [BTHOME_OBJ_BUTTON] = U(1, 0),
    [BTHOME_OBJ_COMMAND] = {KIND_COMMAND, 0, 0, 1},
    [BTHOME_OBJ_DIMMER] = U(2, 0),
    [BTHOME_OBJ_COUNT_16] = U(2, 0),
    [BTHOME_OBJ_COUNT_32] = U(4, 0),
    [BTHOME_OBJ_ROTATION] = S(2, -1),
    [BTHOME_OBJ_DISTANCE_MM] = U(2, 0),
    [BTHOME_OBJ_DISTANCE_M] = U(2, -1),
    [BTHOME_OBJ_DURATION] = U(3, -3),
    [BTHOME_OBJ_CURRENT] = U(2, -3),
    [BTHOME_OBJ_SPEED] = U(2, -2),
    [BTHOME_OBJ_TEMPERATURE_0_1] = S(2, -1),
    [BTHOME_OBJ_UV_INDEX] = U(1, -1),
    [BTHOME_OBJ_VOLUME_0_1] = U(2, -1),
    [BTHOME_OBJ_VOLUME_ML] = U(2, 0),
    [BTHOME_OBJ_VOLUME_FLOW_RATE] = U(2, -3),
    [BTHOME_OBJ_VOLTAGE_0_1] = U(2, -1),
    [BTHOME_OBJ_GAS] = U(3, -3),
    [BTHOME_OBJ_GAS_32] = U(4, -3),
    [BTHOME_OBJ_ENERGY_32] = U(4, -3),
    [BTHOME_OBJ_VOLUME] = U(4, -3),
    [BTHOME_OBJ_WATER] = U(4, -3),
    [BTHOME_OBJ_TIMESTAMP] = U(4, 0),
    [BTHOME_OBJ_ACCELERATION] = U(2, -3),
    [BTHOME_OBJ_GYROSCOPE] = U(2, -3),
    [BTHOME_OBJ_TEXT] = {KIND_LENGTH_PREFIXED, 0, 0, 1},
    [BTHOME_OBJ_RAW] = {KIND_LENGTH_PREFIXED, 0, 0, 1},
    [BTHOME_OBJ_VOLUME_STORAGE] = U(4, -3),
    [BTHOME_OBJ_CONDUCTIVITY] = U(2, 0),
    [BTHOME_OBJ_TEMPERATURE_1] = S(1, 0),
    [BTHOME_OBJ_TEMPERATURE_0_35] = {KIND_SIGNED, 1, -2, 35},
    [BTHOME_OBJ_COUNT_S8] = S(1, 0),
    [BTHOME_OBJ_COUNT_S16] = S(2, 0),
    [BTHOME_OBJ_COUNT_S32] = S(4, 0),
    [BTHOME_OBJ_POWER_S32] = S(4, -2),
    [BTHOME_OBJ_CURRENT_S16] = S(2, -3),
    [BTHOME_OBJ_DIRECTION] = U(2, -2),
    [BTHOME_OBJ_PRECIPITATION] = U(2, -1),
    [BTHOME_OBJ_CHANNEL] = U(1, 0),
    [BTHOME_OBJ_ROTATIONAL_SPEED] = U(2, 0),
    [BTHOME_OBJ_SPEED_S32] = S(4, -6),
    [BTHOME_OBJ_ACCELERATION_S32] = S(4, -6),
    [BTHOME_OBJ_LIGHT_LEVEL] = U(1, 0),
    [BTHOME_OBJ_SETTINGS_REVISION] = U(1, 0),
    [BTHOME_OBJ_FREQUENCY] = U(2, -2),
    [BTHOME_OBJ_PROGRESS] = U(1, 0),
};

// The device information objects, far from the others.
static const struct object_type device_info_types[] = {
    [BTHOME_OBJ_DEVICE_TYPE_ID - 0xF0] = U(2, 0),
    [BTHOME_OBJ_FIRMWARE_VERSION - 0xF0] = U(4, 0),
    [BTHOME_OBJ_FIRMWARE_VERSION_24 - 0xF0] = U(3, 0),
};

static const struct object_type unknown = {KIND_UNKNOWN, 0, 0, 1};

static const struct object_type *object_type(uint8_t id)
{
    if (id < sizeof(object_types) / sizeof(object_types[0])) {
        return &object_types[id];
    }

    if (id >= 0xF0 &&
        (size_t)(id - 0xF0) < sizeof(device_info_types) / sizeof(device_info_types[0])) {
        return &device_info_types[id - 0xF0];
    }

    return &unknown;
}

static void decode(const struct object_type *type, const uint8_t *data, size_t len,
                   struct bthome_value *value)
{
    memset(value, 0, sizeof(*value));

    if (type->kind == KIND_UNSIGNED || type->kind == KIND_SIGNED) {
        uint64_t raw = 0;

        for (size_t i = 0; i < len; i++) {
            raw |= (uint64_t)data[i] << (8 * i);
        }

        int64_t number = (int64_t)raw;
        if (type->kind == KIND_SIGNED && (data[len - 1] & 0x80)) {
            number = (int64_t)(raw | (~(uint64_t)0 << (8 * len)));
        }

        value->type = BTHOME_VALUE_NUMBER;
        value->number.raw = number * type->multiplier;
        value->number.exponent = type->exponent;
        return;
    }

    value->type = BTHOME_VALUE_BYTES;
    value->bytes.len = (uint8_t)(len < BTHOME_VALUE_MAX_BYTES ? len : BTHOME_VALUE_MAX_BYTES);
    memcpy(value->bytes.data, data, value->bytes.len);
}

int bthome_parse_find(const uint8_t *objects, size_t len, uint8_t object_id, uint8_t index,
                      struct bthome_value *value)
{
    if (object_type(object_id)->kind == KIND_UNKNOWN) {
        return -EINVAL;
    }

    size_t pos = 0;
    uint8_t seen = 0;

    while (pos < len) {
        uint8_t id = objects[pos++];
        const struct object_type *type = object_type(id);
        size_t data_len;

        switch (type->kind) {
        case KIND_UNSIGNED:
        case KIND_SIGNED:
            data_len = type->size;
            break;
        case KIND_LENGTH_PREFIXED:
            if (pos >= len) {
                return -EBADMSG;
            }
            data_len = objects[pos++];
            break;
        case KIND_COMMAND: {
            // The opcode, the length byte, then the arguments. The value is
            // the opcode and the arguments, as bthome-ble keeps them.
            if (pos + 2 > len) {
                return -EBADMSG;
            }
            size_t args_len = objects[pos + 1] & 0x1F;
            if (pos + 2 + args_len > len) {
                return -EBADMSG;
            }
            if (id == object_id && seen++ == index) {
                uint8_t command[1 + 0x1F];
                command[0] = objects[pos];
                memcpy(&command[1], &objects[pos + 2], args_len);
                decode(type, command, 1 + args_len, value);
                return 0;
            }
            pos += 2 + args_len;
            continue;
        }
        default:
            return -EBADMSG;
        }

        if (pos + data_len > len) {
            return -EBADMSG;
        }

        if (id == object_id && seen++ == index) {
            decode(type, &objects[pos], data_len, value);
            return 0;
        }

        pos += data_len;
    }

    return -ENOENT;
}
