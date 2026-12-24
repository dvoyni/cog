// Compressed textures drawn: in each format the device has, a texture of two blocks by two, each of a colour of its
// own, with its mips updated down to one smaller than a block, beside the same pixels uncompressed, both drawing the
// same colours, sRGB's as they were given and linear's encoded (api.md, Textures; architecture.md, Graphics). Each
// runs in a child stepping an offscreen cog_test_run, and is skipped where the device lacks the compression.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/blocks.h"
#include "gfx/builtin/lacks.h"
#include "gfx/builtin/shown.h"
#include "gfx/builtin/shown_blocks.h"
#include "run.h"
#include "test.h"

#include <string.h>

// The same pixels as mip 0 of the compressed texture's, in format's uncompressed counterpart.
static cog_gfx_texture create_plain(const compressed_format *format) {
    static uint8_t pixels[max_blocks_side * max_blocks_side * 4];
    int32_t side = 2 * format->block;
    size_t size = 0;
    for (int32_t y = 0; y < side; y++)
        for (int32_t x = 0; x < side; x++) {
            block_colour colour = block_colour_at(0, x / format->block, y / format->block);
            const uint8_t channels[] = {colour.r, colour.g, colour.b, 255};
            size_t pixel_bytes = format->plain == COG_GFX_FORMAT_R8 ? 1 : format->plain == COG_GFX_FORMAT_RG8 ? 2 : 4;
            memcpy(pixels + size, channels, pixel_bytes);
            size += pixel_bytes;
        }
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = format->plain, .size = {side, side}, .data = {pixels, size}});
}

// Two blocks by two, a full chain of mips, the first by data and the next two, a whole block and half of one a side,
// by updates.
static cog_gfx_texture create_compressed(const compressed_format *format) {
    uint8_t blocks[max_blocks_bytes];
    int32_t side = 2 * format->block;
    for (int32_t i = 0; i < 4; i++)
        make_block(format, block_colour_at(0, i % 2, i / 2), blocks + (size_t)i * format->block_bytes);
    cog_gfx_texture texture =
        gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                 .format = format->format,
                                                                 .size = {side, side},
                                                                 .mips = COG_GFX_ALL_MIPS,
                                                                 .data = {blocks, 4 * (size_t)format->block_bytes},
                                                             });
    for (uint32_t mip = 1; mip < 3; mip++) {
        make_block(format, block_colour_at(mip, 0, 0), blocks);
        gfx_api->texture_update(texture, &(cog_gfx_texture_region){.mip = mip},
                                (cog_bytes){blocks, format->block_bytes});
    }
    return texture;
}

static void check_drawn(const compressed_format *format) {
    int32_t side = 2 * format->block;
    CHECK(draws_mip(format, create_plain(format), 0, side, false));
    cog_gfx_texture compressed = create_compressed(format);
    CHECK(draws_mip(format, compressed, 0, side, false));
    CHECK(draws_mip(format, compressed, 1, side / 2, false));
    CHECK(draws_mip(format, compressed, 2, side / 4, false));
    CHECK_EQ_STR("", core_api->get_last_error());
}

static int body_drawing_bc(void *) {
    check_each_format("texture-compression-bc", check_drawn);
    return 0;
}

static int body_drawing_astc(void *) {
    check_each_format("texture-compression-astc", check_drawn);
    return 0;
}

TEST_CHILD(draws_bc) {
    test_register_builtins();
    test_get_apis();
    run_shown(body_drawing_bc);
}

TEST_CHILD(draws_astc) {
    test_register_builtins();
    test_get_apis();
    run_shown(body_drawing_astc);
}

TEST(bc_textures_srgb_and_linear_draw_as_uncompressed_ones_of_the_same_colours_their_mips_too) {
    struct test_child child;
    SPAWN(draws_bc, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

TEST(astc_textures_of_each_block_size_srgb_and_linear_draw_as_uncompressed_ones_of_the_same_colours_their_mips_too) {
    struct test_child child;
    SPAWN(draws_astc, &child);
    CHECK_CHILD_OR_SKIP(&child);
}
