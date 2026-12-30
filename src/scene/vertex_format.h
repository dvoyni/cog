// A mesh's vertices read on the CPU (architecture.md, Scene, Meshes): where each attribute of a layout lies in a
// vertex, and what a shader reads of it, whatever its format. Scene's builtin and mesh_anim share it, inline and
// outside every implementation, so neither brings the other.

#ifndef COG_SCENE_VERTEX_FORMAT_H
#define COG_SCENE_VERTEX_FORMAT_H

#include "cog.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// How a vertex format's components are stored.
typedef enum scene_component_kind {
    SCENE_COMPONENT_FLOAT, SCENE_COMPONENT_HALF, SCENE_COMPONENT_UNORM, SCENE_COMPONENT_SNORM, SCENE_COMPONENT_UINT,
    SCENE_COMPONENT_SINT, SCENE_COMPONENT_PACKED
} scene_component_kind;

typedef struct scene_vertex_format {
    uint8_t count, kind, bytes; // components, their scene_component_kind, and each one's bytes
} scene_vertex_format;

// The vertex format that format is, NULL for NONE and for a value no cog_gfx_vertex_format names.
static inline const scene_vertex_format *scene_get_vertex_format(uint8_t format) {
#define FORMAT(count, kind, bytes) {count, SCENE_COMPONENT_##kind, bytes}
    static const scene_vertex_format formats[] = {
        [COG_GFX_VERTEX_FLOAT32] = FORMAT(1, FLOAT, 4),   [COG_GFX_VERTEX_FLOAT32X2] = FORMAT(2, FLOAT, 4),
        [COG_GFX_VERTEX_FLOAT32X3] = FORMAT(3, FLOAT, 4), [COG_GFX_VERTEX_FLOAT32X4] = FORMAT(4, FLOAT, 4),
        [COG_GFX_VERTEX_FLOAT16X2] = FORMAT(2, HALF, 2),  [COG_GFX_VERTEX_FLOAT16X4] = FORMAT(4, HALF, 2),
        [COG_GFX_VERTEX_UNORM8X2] = FORMAT(2, UNORM, 1),  [COG_GFX_VERTEX_UNORM8X4] = FORMAT(4, UNORM, 1),
        [COG_GFX_VERTEX_SNORM8X2] = FORMAT(2, SNORM, 1),  [COG_GFX_VERTEX_SNORM8X4] = FORMAT(4, SNORM, 1),
        [COG_GFX_VERTEX_UNORM16X2] = FORMAT(2, UNORM, 2), [COG_GFX_VERTEX_UNORM16X4] = FORMAT(4, UNORM, 2),
        [COG_GFX_VERTEX_SNORM16X2] = FORMAT(2, SNORM, 2), [COG_GFX_VERTEX_SNORM16X4] = FORMAT(4, SNORM, 2),
        [COG_GFX_VERTEX_UINT8X2] = FORMAT(2, UINT, 1),    [COG_GFX_VERTEX_UINT8X4] = FORMAT(4, UINT, 1),
        [COG_GFX_VERTEX_SINT8X2] = FORMAT(2, SINT, 1),    [COG_GFX_VERTEX_SINT8X4] = FORMAT(4, SINT, 1),
        [COG_GFX_VERTEX_UINT16X2] = FORMAT(2, UINT, 2),   [COG_GFX_VERTEX_UINT16X4] = FORMAT(4, UINT, 2),
        [COG_GFX_VERTEX_SINT16X2] = FORMAT(2, SINT, 2),   [COG_GFX_VERTEX_SINT16X4] = FORMAT(4, SINT, 2),
        [COG_GFX_VERTEX_UINT32] = FORMAT(1, UINT, 4),     [COG_GFX_VERTEX_UINT32X2] = FORMAT(2, UINT, 4),
        [COG_GFX_VERTEX_UINT32X3] = FORMAT(3, UINT, 4),   [COG_GFX_VERTEX_UINT32X4] = FORMAT(4, UINT, 4),
        [COG_GFX_VERTEX_SINT32] = FORMAT(1, SINT, 4),     [COG_GFX_VERTEX_SINT32X2] = FORMAT(2, SINT, 4),
        [COG_GFX_VERTEX_SINT32X3] = FORMAT(3, SINT, 4),   [COG_GFX_VERTEX_SINT32X4] = FORMAT(4, SINT, 4),
        [COG_GFX_VERTEX_UNORM10_10_10_2] = FORMAT(4, PACKED, 1),
    };
#undef FORMAT
    return format < sizeof formats / sizeof *formats && formats[format].count ? &formats[format] : nullptr;
}

// Whether a shader reads format as floats.
static inline bool scene_is_read_as_floats(const scene_vertex_format *format) {
    return format->kind != SCENE_COMPONENT_UINT && format->kind != SCENE_COMPONENT_SINT;
}

typedef struct scene_vertex_layout {
    uint32_t offsets[16]; // each location's
    uint32_t stride;
    uint32_t attribute_count;
    // The first of a format no cog_gfx_vertex_format names, with nothing after it laid out; 16 for none.
    uint32_t wrong_location;
} scene_vertex_layout;

// Where layout's attributes lie: in location order, each aligned to its size up to 4 bytes, the stride rounded up to 4.
static inline scene_vertex_layout scene_lay_out_vertex(const cog_mesh_layout *layout) {
    scene_vertex_layout laid = {.wrong_location = 16};
    uint32_t offset = 0;
    for (uint32_t location = 0; location < 16; location++) {
        if (layout->formats[location] == COG_GFX_VERTEX_NONE) continue;
        const scene_vertex_format *format = scene_get_vertex_format(layout->formats[location]);
        if (!format) {
            laid.wrong_location = location;
            return laid;
        }
        laid.attribute_count++;
        const uint32_t size = (uint32_t)format->count * format->bytes, align = size < 4 ? size : 4;
        offset = (offset + align - 1) / align * align;
        laid.offsets[location] = offset;
        offset += size;
    }
    laid.stride = (offset + 3) / 4 * 4;
    return laid;
}

// A half float's value.
static inline float scene_read_half(uint16_t h) {
    uint32_t exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
    float value = exponent == 0    ? ldexpf((float)mantissa, -24)
                  : exponent == 31 ? (mantissa ? NAN : INFINITY)
                                   : ldexpf((float)(mantissa | 0x400), (int)exponent - 25);
    return h & 0x8000 ? -value : value;
}

// The unsigned and signed integers of bytes 1, 2 or 4 at p.
static inline uint32_t scene_read_unsigned(const unsigned char *p, uint32_t bytes) {
    uint32_t value = 0;
    memcpy(&value, p, bytes);
    return value;
}

static inline int32_t scene_read_signed(const unsigned char *p, uint32_t bytes) {
    uint32_t shift = 32 - 8 * bytes;
    return (int32_t)(scene_read_unsigned(p, bytes) << shift) >> shift;
}

// Component c of an attribute of format f at p, as a shader reads it, integers as their values; 0 past its components.
static inline float scene_read_component(const scene_vertex_format *f, const unsigned char *p, uint32_t c) {
    if (c >= f->count) return 0;
    if (f->kind == SCENE_COMPONENT_PACKED) {
        uint32_t packed = scene_read_unsigned(p, 4);
        return c < 3 ? (float)((packed >> (10 * c)) & 0x3ff) / 1023.0f : (float)(packed >> 30) / 3.0f;
    }
    p += c * f->bytes;
    float value;
    uint32_t bits = 8 * f->bytes;
    switch (f->kind) {
    case SCENE_COMPONENT_FLOAT: memcpy(&value, p, 4); return value;
    case SCENE_COMPONENT_HALF: return scene_read_half((uint16_t)scene_read_unsigned(p, 2));
    case SCENE_COMPONENT_UNORM: return (float)scene_read_unsigned(p, f->bytes) / (float)((1u << bits) - 1);
    case SCENE_COMPONENT_SNORM:
        return fmaxf((float)scene_read_signed(p, f->bytes) / (float)((1u << (bits - 1)) - 1), -1.0f);
    case SCENE_COMPONENT_UINT: return (float)scene_read_unsigned(p, f->bytes);
    case SCENE_COMPONENT_SINT: return (float)scene_read_signed(p, f->bytes);
    }
    return 0;
}

// The first three components of an attribute of format f at p.
static inline cog_vec3 scene_read_vec3(const scene_vertex_format *f, const unsigned char *p) {
    return (cog_vec3){scene_read_component(f, p, 0), scene_read_component(f, p, 1), scene_read_component(f, p, 2)};
}

#endif // COG_SCENE_VERTEX_FORMAT_H
