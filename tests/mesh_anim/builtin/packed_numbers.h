// What the tests of morph targets share: the numbers of packed targets and of moved vertices read as WGSL reads them.

#pragma once

#include "cog.h"

#include <math.h>
#include <stdint.h>

// A signed number of bits bits at shift of number, over the most it can be, as unpack2x16snorm and unpack4x8snorm have
// it.
static inline float read_snorm(uint32_t number, uint32_t shift, uint32_t bits) {
    const int32_t value = (int32_t)(number << (32 - bits - shift)) >> (32 - bits);
    return (float)value / (float)((1 << (bits - 1)) - 1);
}

// As cog:wgsl/packed_normal's cog_unpack_normal.
static inline cog_vec3 unpack_normal(uint32_t number) {
    float x = read_snorm(number, 0, 16), y = read_snorm(number, 16, 16);
    const float z = 1 - fabsf(x) - fabsf(y), fold = fmaxf(-z, 0);
    x += x >= 0 ? -fold : fold;
    y += y >= 0 ? -fold : fold;
    return cog_vec3_normalize((cog_vec3){x, y, z});
}
