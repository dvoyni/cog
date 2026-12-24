// Compressed textures of blocks of blocks.h's colours shown and probed, for the tests of those made from data and from
// files.

#pragma once

#include "cog.h"
#include "gfx/blocks.h"
#include "gfx/builtin/lacks.h"
#include "gfx/builtin/probe.h"
#include "gfx/builtin/shown.h"

#include <stdio.h>
#include <string.h>

// What the target holds, in BGRA order, where a texture of format's channels and colour space is of colour: a channel
// it lacks draws 0, an sRGB colour is decoded and encoded back, and a linear one encoded.
static inline probe_point expect_colour(const compressed_format *format, int32_t x, int32_t y, block_colour colour) {
    uint8_t channels[] = {colour.r, colour.g, colour.b};
    int kept = format->plain == COG_GFX_FORMAT_R8 ? 1 : format->plain == COG_GFX_FORMAT_RG8 ? 2 : 3;
    for (int i = 0; i < 3; i++) {
        if (i >= kept) channels[i] = 0;
        if (format->plain != COG_GFX_FORMAT_RGBA8_SRGB) channels[i] = srgb_byte(channels[i] / 255.0);
    }
    // A device may decode a block to a value one away, which encoding widens in the darker colours.
    return (probe_point){x, y, {channels[2], channels[1], channels[0], 255}, 2};
}

// Whether mip of texture, 2D, or of an array's layer 0, side pixels a side, draws each of its blocks' colours, up to the
// block's edges.
static inline bool draws_mip(const compressed_format *format, cog_gfx_texture texture, uint32_t mip, int32_t side,
                             bool array) {
    int32_t inside = format->block - 1, edges[] = {0, inside, format->block, side - 1};
    probe_point points[16];
    size_t count = 0;
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++) {
            int32_t x = edges[column], y = edges[row];
            if (x < side && y < side)
                points[count++] = expect_colour(format, x, y, block_colour_at(mip, x / format->block, y / format->block));
        }
    if (show(texture, mip, 0, array) && probe_check(points, count, __FILE__, __LINE__)) return true;
    printf("mip %u of %s\n", mip, format->name);
    return false;
}

// Runs check on each format of feature's, or names feature where the device lacks it.
static inline void check_each_format(const char *feature, void (*check)(const compressed_format *format)) {
    for (uint32_t i = 0; i < compressed_format_count; i++) {
        const compressed_format *format = &compressed_formats[i];
        if (strcmp(format->feature, feature)) continue;
        if (!gfx_api->is_format_supported(format->format)) {
            printf("%s%s\n", lacks, feature);
            return;
        }
        check(format);
    }
}
