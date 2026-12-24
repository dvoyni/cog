// The compressed formats, each with its block, and blocks of one colour in each of them, made here by hand, for the
// tests of compressed textures: no encoder is in the repository.

#pragma once

#include "cog.h"

#include <stdint.h>
#include <string.h>

typedef struct compressed_format {
    cog_gfx_format format;
    const char *name;     // as errors name it
    const char *feature;  // the compression of WebGPU's it needs
    int32_t block;        // its blocks' side, in pixels
    uint32_t block_bytes;
    cog_gfx_format plain; // the uncompressed format of the same channels and colour space
} compressed_format;

static const compressed_format compressed_formats[] = {
    {COG_GFX_FORMAT_BC1, "BC1", "texture-compression-bc", 4, 8, COG_GFX_FORMAT_RGBA8},
    {COG_GFX_FORMAT_BC1_SRGB, "BC1_SRGB", "texture-compression-bc", 4, 8, COG_GFX_FORMAT_RGBA8_SRGB},
    {COG_GFX_FORMAT_BC4, "BC4", "texture-compression-bc", 4, 8, COG_GFX_FORMAT_R8},
    {COG_GFX_FORMAT_BC5, "BC5", "texture-compression-bc", 4, 16, COG_GFX_FORMAT_RG8},
    {COG_GFX_FORMAT_BC7, "BC7", "texture-compression-bc", 4, 16, COG_GFX_FORMAT_RGBA8},
    {COG_GFX_FORMAT_BC7_SRGB, "BC7_SRGB", "texture-compression-bc", 4, 16, COG_GFX_FORMAT_RGBA8_SRGB},
    {COG_GFX_FORMAT_ASTC_4X4, "ASTC_4X4", "texture-compression-astc", 4, 16, COG_GFX_FORMAT_RGBA8},
    {COG_GFX_FORMAT_ASTC_4X4_SRGB, "ASTC_4X4_SRGB", "texture-compression-astc", 4, 16, COG_GFX_FORMAT_RGBA8_SRGB},
    {COG_GFX_FORMAT_ASTC_6X6, "ASTC_6X6", "texture-compression-astc", 6, 16, COG_GFX_FORMAT_RGBA8},
    {COG_GFX_FORMAT_ASTC_6X6_SRGB, "ASTC_6X6_SRGB", "texture-compression-astc", 6, 16, COG_GFX_FORMAT_RGBA8_SRGB},
    {COG_GFX_FORMAT_ASTC_8X8, "ASTC_8X8", "texture-compression-astc", 8, 16, COG_GFX_FORMAT_RGBA8},
    {COG_GFX_FORMAT_ASTC_8X8_SRGB, "ASTC_8X8_SRGB", "texture-compression-astc", 8, 16, COG_GFX_FORMAT_RGBA8_SRGB},
};

constexpr uint32_t compressed_format_count = sizeof compressed_formats / sizeof *compressed_formats;

static inline const compressed_format *find_compressed_format(cog_gfx_format format) {
    for (uint32_t i = 0; i < compressed_format_count; i++)
        if (compressed_formats[i].format == format) return &compressed_formats[i];
    return nullptr;
}

// The longest side of a texture of two blocks by two, and the most bytes of its blocks.
constexpr int32_t max_blocks_side = 16;
constexpr size_t max_blocks_bytes = 4 * 16;

// An opaque colour every format here holds exactly: red and blue of BC1's 5 bits, green of its 6, widened to 8 by
// repeating their high bits, each odd, as BC7's shared low bit must be 1 for an alpha of 255.
typedef struct block_colour {
    uint8_t r, g, b;
} block_colour;

static const block_colour block_colours[] = {{57, 211, 107}, {165, 65, 239}, {239, 113, 41},
                                             {41, 199, 247}, {181, 223, 57}, {107, 81, 165}};

// The colour of the block at column and row of mip in a texture of two blocks by two: mip 0's four, then one for each
// smaller mip.
static inline block_colour block_colour_at(uint32_t mip, int32_t column, int32_t row) {
    return block_colours[mip ? 3 + mip : (uint32_t)(row * 2 + column)];
}

// A block of BC4: value as both its ends, and every pixel the first.
static inline void make_channel_block(uint8_t value, uint8_t block[8]) {
    memset(block, 0, 8);
    block[0] = block[1] = value;
}

// Puts the low count bits of value into block at bit *at, the lowest first, and moves *at past them.
static inline void put_bits(uint8_t *block, uint32_t *at, uint32_t count, uint32_t value) {
    for (uint32_t i = 0; i < count; i++, (*at)++)
        if (value >> i & 1) block[*at / 8] |= (uint8_t)(1u << *at % 8);
}

// A block of BC7's mode 6: each channel's 7 high bits as both ends, a low bit of 1 for each end, and every pixel the
// first end.
static inline void make_bc7_block(block_colour colour, uint8_t block[16]) {
    memset(block, 0, 16);
    uint32_t at = 0;
    put_bits(block, &at, 7, 1u << 6);
    const uint8_t channels[] = {colour.r, colour.g, colour.b, 255};
    for (int i = 0; i < 4; i++) {
        put_bits(block, &at, 7, channels[i] >> 1);
        put_bits(block, &at, 7, channels[i] >> 1);
    }
    put_bits(block, &at, 2, 3);
}

// ASTC's void-extent block, which every block size shares: its mark, no extent, and the colour in 16 bits a channel.
static inline void make_astc_block(block_colour colour, uint8_t block[16]) {
    memset(block, 0xff, 16);
    block[0] = 0xfc;
    block[1] = 0xfd;
    const uint8_t channels[] = {colour.r, colour.g, colour.b, 255};
    for (int i = 0; i < 4; i++) block[8 + 2 * i] = block[9 + 2 * i] = channels[i];
}

// A block of BC1: colour as both its ends, and every pixel the first.
static inline void make_bc1_block(block_colour colour, uint8_t block[8]) {
    uint32_t packed = (uint32_t)(colour.r >> 3) << 11 | (uint32_t)(colour.g >> 2) << 5 | colour.b >> 3;
    memset(block, 0, 8);
    block[0] = block[2] = (uint8_t)packed;
    block[1] = block[3] = (uint8_t)(packed >> 8);
}

// Writes a block of format of colour all over, the channels it has not left out, format->block_bytes of it.
static inline void make_block(const compressed_format *format, block_colour colour, uint8_t *block) {
    switch (format->format) {
    case COG_GFX_FORMAT_BC1:
    case COG_GFX_FORMAT_BC1_SRGB: make_bc1_block(colour, block); break;
    case COG_GFX_FORMAT_BC4: make_channel_block(colour.r, block); break;
    case COG_GFX_FORMAT_BC5:
        make_channel_block(colour.r, block);
        make_channel_block(colour.g, block + 8);
        break;
    case COG_GFX_FORMAT_BC7:
    case COG_GFX_FORMAT_BC7_SRGB: make_bc7_block(colour, block); break;
    default: make_astc_block(colour, block); break;
    }
}
