#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bthome_value.h"

// Finds the index-th object with this ID (0 for the first) in a BTHome v2
// object list: the service data after the UUID and the device info byte.
//
// Returns 0 with the value decoded, -ENOENT if the packet doesn't have it,
// -EBADMSG if the list stops being readable before it (a truncated object, or
// an object ID this decoder doesn't know, whose length is unknown too), or
// -EINVAL if object_id itself is unknown.
int bthome_parse_find(const uint8_t *objects, size_t len, uint8_t object_id, uint8_t index,
                      struct bthome_value *value);
