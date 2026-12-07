#pragma once

// BTHome v2 object IDs (https://bthome.io/format/), for devicetree and C
// alike. src/bthome.c sends some of them; src/bthome_parse.c decodes all of
// them for src/bthome_observer.c. Comments give the format as sent and the
// factor that scales it: "sint16, 0.01" is a little-endian signed 16-bit
// integer in hundredths.

#define BTHOME_OBJ_PACKET_ID 0x00          // uint8
#define BTHOME_OBJ_BATTERY 0x01            // uint8, %
#define BTHOME_OBJ_TEMPERATURE 0x02        // sint16, 0.01 °C
#define BTHOME_OBJ_HUMIDITY 0x03           // uint16, 0.01 %
#define BTHOME_OBJ_PRESSURE 0x04           // uint24, 0.01 hPa
#define BTHOME_OBJ_ILLUMINANCE 0x05        // uint24, 0.01 lx
#define BTHOME_OBJ_MASS_KG 0x06            // uint16, 0.01 kg
#define BTHOME_OBJ_MASS_LB 0x07            // uint16, 0.01 lb
#define BTHOME_OBJ_DEW_POINT 0x08          // sint16, 0.01 °C
#define BTHOME_OBJ_COUNT 0x09              // uint8
#define BTHOME_OBJ_ENERGY 0x0A             // uint24, 0.001 kWh
#define BTHOME_OBJ_POWER 0x0B              // uint24, 0.01 W
#define BTHOME_OBJ_VOLTAGE 0x0C            // uint16, 0.001 V
#define BTHOME_OBJ_PM2_5 0x0D              // uint16, µg/m³
#define BTHOME_OBJ_PM10 0x0E               // uint16, µg/m³
#define BTHOME_OBJ_GENERIC_BOOLEAN 0x0F    // uint8, 0 or 1
#define BTHOME_OBJ_POWER_ON 0x10           // uint8, 0 or 1
#define BTHOME_OBJ_OPENING 0x11            // uint8, 0 or 1
#define BTHOME_OBJ_CO2 0x12                // uint16, ppm
#define BTHOME_OBJ_TVOC 0x13               // uint16, µg/m³
#define BTHOME_OBJ_MOISTURE 0x14           // uint16, 0.01 %
#define BTHOME_OBJ_BATTERY_LOW 0x15        // uint8, 0 or 1
#define BTHOME_OBJ_BATTERY_CHARGING 0x16   // uint8, 0 or 1
#define BTHOME_OBJ_CARBON_MONOXIDE 0x17    // uint8, 0 or 1
#define BTHOME_OBJ_COLD 0x18               // uint8, 0 or 1
#define BTHOME_OBJ_CONNECTIVITY 0x19       // uint8, 0 or 1
#define BTHOME_OBJ_DOOR 0x1A               // uint8, 0 or 1
#define BTHOME_OBJ_GARAGE_DOOR 0x1B        // uint8, 0 or 1
#define BTHOME_OBJ_GAS_DETECTED 0x1C       // uint8, 0 or 1
#define BTHOME_OBJ_HEAT 0x1D               // uint8, 0 or 1
#define BTHOME_OBJ_LIGHT 0x1E              // uint8, 0 or 1
#define BTHOME_OBJ_LOCK 0x1F               // uint8, 0 or 1
#define BTHOME_OBJ_MOISTURE_DETECTED 0x20  // uint8, 0 or 1
#define BTHOME_OBJ_MOTION 0x21             // uint8, 0 or 1
#define BTHOME_OBJ_MOVING 0x22             // uint8, 0 or 1
#define BTHOME_OBJ_OCCUPANCY 0x23          // uint8, 0 or 1
#define BTHOME_OBJ_PLUG 0x24               // uint8, 0 or 1
#define BTHOME_OBJ_PRESENCE 0x25           // uint8, 0 or 1
#define BTHOME_OBJ_PROBLEM 0x26            // uint8, 0 or 1
#define BTHOME_OBJ_RUNNING 0x27            // uint8, 0 or 1
#define BTHOME_OBJ_SAFETY 0x28             // uint8, 0 or 1
#define BTHOME_OBJ_SMOKE 0x29              // uint8, 0 or 1
#define BTHOME_OBJ_SOUND 0x2A              // uint8, 0 or 1
#define BTHOME_OBJ_TAMPER 0x2B             // uint8, 0 or 1
#define BTHOME_OBJ_VIBRATION 0x2C          // uint8, 0 or 1
#define BTHOME_OBJ_WINDOW 0x2D             // uint8, 0 or 1
#define BTHOME_OBJ_HUMIDITY_8 0x2E         // uint8, %
#define BTHOME_OBJ_MOISTURE_8 0x2F         // uint8, %
#define BTHOME_OBJ_BUTTON 0x3A             // uint8, event
#define BTHOME_OBJ_COMMAND 0x3B            // opcode and length-prefixed arguments
#define BTHOME_OBJ_DIMMER 0x3C             // uint16, event: direction, then steps
#define BTHOME_OBJ_COUNT_16 0x3D           // uint16
#define BTHOME_OBJ_COUNT_32 0x3E           // uint32
#define BTHOME_OBJ_ROTATION 0x3F           // sint16, 0.1 °
#define BTHOME_OBJ_DISTANCE_MM 0x40        // uint16, mm
#define BTHOME_OBJ_DISTANCE_M 0x41         // uint16, 0.1 m
#define BTHOME_OBJ_DURATION 0x42           // uint24, 0.001 s
#define BTHOME_OBJ_CURRENT 0x43            // uint16, 0.001 A
#define BTHOME_OBJ_SPEED 0x44              // uint16, 0.01 m/s
#define BTHOME_OBJ_TEMPERATURE_0_1 0x45    // sint16, 0.1 °C
#define BTHOME_OBJ_UV_INDEX 0x46           // uint8, 0.1
#define BTHOME_OBJ_VOLUME_0_1 0x47         // uint16, 0.1 L
#define BTHOME_OBJ_VOLUME_ML 0x48          // uint16, mL
#define BTHOME_OBJ_VOLUME_FLOW_RATE 0x49   // uint16, 0.001 m³/h
#define BTHOME_OBJ_VOLTAGE_0_1 0x4A        // uint16, 0.1 V
#define BTHOME_OBJ_GAS 0x4B                // uint24, 0.001 m³
#define BTHOME_OBJ_GAS_32 0x4C             // uint32, 0.001 m³
#define BTHOME_OBJ_ENERGY_32 0x4D          // uint32, 0.001 kWh
#define BTHOME_OBJ_VOLUME 0x4E             // uint32, 0.001 L
#define BTHOME_OBJ_WATER 0x4F              // uint32, 0.001 L
#define BTHOME_OBJ_TIMESTAMP 0x50          // uint32, s since the Unix epoch
#define BTHOME_OBJ_ACCELERATION 0x51       // uint16, 0.001 m/s²
#define BTHOME_OBJ_GYROSCOPE 0x52          // uint16, 0.001 °/s
#define BTHOME_OBJ_TEXT 0x53               // length-prefixed UTF-8
#define BTHOME_OBJ_RAW 0x54                // length-prefixed bytes
#define BTHOME_OBJ_VOLUME_STORAGE 0x55     // uint32, 0.001 L
#define BTHOME_OBJ_CONDUCTIVITY 0x56       // uint16, µS/cm
#define BTHOME_OBJ_TEMPERATURE_1 0x57      // sint8, °C
#define BTHOME_OBJ_TEMPERATURE_0_35 0x58   // sint8, 0.35 °C
#define BTHOME_OBJ_COUNT_S8 0x59           // sint8
#define BTHOME_OBJ_COUNT_S16 0x5A          // sint16
#define BTHOME_OBJ_COUNT_S32 0x5B          // sint32
#define BTHOME_OBJ_POWER_S32 0x5C          // sint32, 0.01 W
#define BTHOME_OBJ_CURRENT_S16 0x5D        // sint16, 0.001 A
#define BTHOME_OBJ_DIRECTION 0x5E          // uint16, 0.01 °
#define BTHOME_OBJ_PRECIPITATION 0x5F      // uint16, 0.1 mm
#define BTHOME_OBJ_CHANNEL 0x60            // uint8
#define BTHOME_OBJ_ROTATIONAL_SPEED 0x61   // uint16, rpm
#define BTHOME_OBJ_SPEED_S32 0x62          // sint32, 0.000001 m/s
#define BTHOME_OBJ_ACCELERATION_S32 0x63   // sint32, 0.000001 m/s²
#define BTHOME_OBJ_LIGHT_LEVEL 0x64        // uint8
#define BTHOME_OBJ_SETTINGS_REVISION 0x65  // uint8
#define BTHOME_OBJ_FREQUENCY 0x66          // uint16, 0.01 Hz
#define BTHOME_OBJ_PROGRESS 0x67           // uint8, %
#define BTHOME_OBJ_DEVICE_TYPE_ID 0xF0     // uint16
#define BTHOME_OBJ_FIRMWARE_VERSION 0xF1   // uint32
#define BTHOME_OBJ_FIRMWARE_VERSION_24 0xF2 // uint24

// Whether an object ID is one the decoder knows, and so can be observed. A
// packet is only readable up to its first unknown object, as its length is
// unknown too.
#define BTHOME_OBJ_IS_KNOWN(id)                                                                    \
    ((id) <= 0x2F || ((id) >= 0x3A && (id) <= 0x67) || ((id) >= 0xF0 && (id) <= 0xF2))
