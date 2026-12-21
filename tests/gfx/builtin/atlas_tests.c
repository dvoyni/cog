// Atlases that grow by pages and sprites inserted from raw pixels: the packer and the pages through gfx's private
// header, cells aligned for mips and their padding filled, creates and inserts refused with why, every page full, an
// atlas's texture, sprites placed from a job and uploaded, pages added under the same texture handle with their pixels
// read from the device, sprites drawn from their layer and UV through one texture binding before and after a page is
// added, sprites that never bleed under linear filtering, at the smallest mip or wrapped, pages' mips generated once a
// frame, sprites made stale by their atlas's destroy, sprites as managed and unmanaged resources, and a sprite waiting
// for an atlas whose id still loads (api.md, Atlases; architecture.md, Graphics, Atlases and Resources). Engine tests
// run in a child each.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const unsigned char pixels_16x16[16 * 16 * 4] = {255};
static const unsigned char pixels_4x4[4 * 4 * 4] = {255};

// ---- the packer, with no adapter

// Whether a and b, each grown by margin on every side, overlap.
static bool overlap(const int32_t a[4], const int32_t b[4], int32_t margin) {
    return a[0] - margin < b[0] + b[2] + margin && b[0] - margin < a[0] + a[2] + margin &&
           a[1] - margin < b[1] + b[3] + margin && b[1] - margin < a[1] + a[3] + margin;
}

TEST(a_hundred_sprites_of_mixed_sizes_go_inside_the_page_apart_by_their_padding_and_one_that_does_not_fit_is_refused) {
    constexpr int32_t page = 2048, padding = 2;
    constexpr int count = 100;
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, (cog_gfx_cells){page, padding, 1});
    int32_t placed[count][4];
    cog_rng rng = core_api->rng_seed(1);
    for (int i = 0; i < count; i++) {
        cog_size size = {core_api->rng_range(&rng, 1, 96), core_api->rng_range(&rng, 1, 64)};
        int32_t x = -1, y = -1;
        CHECK(cog_gfx_packer_place(&packer, size, &x, &y));
        int32_t *rect = placed[i];
        rect[0] = x, rect[1] = y, rect[2] = size.w, rect[3] = size.h;
        CHECK(x >= padding && y >= padding && x + size.w + padding <= page && y + size.h + padding <= page);
        // Each sprite's padding is its own, so neighbours sit twice the padding apart.
        for (int j = 0; j < i; j++) CHECK(!overlap(rect, placed[j], padding));
    }
    // A cell larger than the page never fits; one that would fit an empty page is refused once the page is full.
    int32_t x, y;
    cog_gfx_cell cell;
    CHECK(!cog_gfx_cell_of(packer.cells, (cog_size){page - 2 * padding + 1, 1}, &cell));
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){page - 2 * padding + 1, 1}, &x, &y));
    CHECK(cog_gfx_cell_of(packer.cells, (cog_size){page - 2 * padding, page - 2 * padding}, &cell));
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){page - 2 * padding, page - 2 * padding}, &x, &y));
    while (cog_gfx_packer_place(&packer, (cog_size){60, 60}, &x, &y)) {}
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){60, 60}, &x, &y));
    cog_gfx_packer_release(&packer);
}

TEST(a_page_size_sprite_fills_an_empty_page_without_padding_and_then_nothing_fits) {
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, (cog_gfx_cells){64, 0, 1});
    int32_t x = -1, y = -1;
    CHECK(cog_gfx_packer_place(&packer, (cog_size){64, 64}, &x, &y));
    CHECK_EQ_INT(0, x);
    CHECK_EQ_INT(0, y);
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){1, 1}, &x, &y));
    cog_gfx_packer_release(&packer);
}

TEST(sprites_of_one_height_share_a_shelf_left_to_right) {
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, (cog_gfx_cells){64, 1, 1});
    int32_t x[3], y[3];
    for (int i = 0; i < 3; i++) CHECK(cog_gfx_packer_place(&packer, (cog_size){8, 8}, &x[i], &y[i]));
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(1 + 10 * i, x[i]);
        CHECK_EQ_INT(1, y[i]);
    }
    cog_gfx_packer_release(&packer);
}

// A thousand sprites of mixed sizes on pages of 256, each placed as the test's own packers, one per page, would place
// it first-fit: the pages before its own all refuse it, and a page is added only then.
TEST(a_thousand_sprites_of_mixed_sizes_fill_pages_without_overlapping_adding_a_page_only_when_none_holds_the_next) {
    constexpr int32_t page = 256, padding = 1;
    constexpr int count = 1000;
    cog_gfx_pages pages;
    cog_gfx_pages_init(&pages, (cog_gfx_cells){page, padding, 1}, cog_gfx_max_pages);
    cog_gfx_packer mirrors[cog_gfx_max_pages];
    uint32_t mirror_count = 1;
    cog_gfx_packer_init(&mirrors[0], (cog_gfx_cells){page, padding, 1});
    static int32_t placed[count][5];
    bool into_a_gap = false;
    cog_rng rng = core_api->rng_seed(7);
    for (int i = 0; i < count; i++) {
        cog_size size = {core_api->rng_range(&rng, 1, 64), core_api->rng_range(&rng, 1, 64)};
        uint32_t layer = UINT32_MAX;
        int32_t x = -1, y = -1;
        CHECK(cog_gfx_pages_place(&pages, size, &layer, &x, &y));
        // The mirrors before its page refuse it, its own places it at the same pixel, and a page is added only for it.
        CHECK(layer <= mirror_count && layer < cog_gfx_max_pages);
        for (uint32_t m = 0; m < layer; m++) {
            int32_t mx, my;
            CHECK(!cog_gfx_packer_place(&mirrors[m], size, &mx, &my));
        }
        if (layer == mirror_count) cog_gfx_packer_init(&mirrors[mirror_count++], pages.cells);
        CHECK_EQ_UINT(mirror_count, pages.count);
        int32_t mx = -1, my = -1;
        CHECK(cog_gfx_packer_place(&mirrors[layer], size, &mx, &my));
        CHECK_EQ_INT(mx, x);
        CHECK_EQ_INT(my, y);
        into_a_gap |= layer + 1 < pages.count;
        int32_t *rect = placed[i];
        rect[0] = x, rect[1] = y, rect[2] = size.w, rect[3] = size.h, rect[4] = (int32_t)layer;
        CHECK(x >= padding && y >= padding && x + size.w + padding <= page && y + size.h + padding <= page);
        for (int j = 0; j < i; j++) CHECK(placed[j][4] != rect[4] || !overlap(rect, placed[j], padding));
    }
    // Several pages, and later small sprites went into earlier pages' gaps.
    CHECK(pages.count > 2);
    CHECK(into_a_gap);
    for (uint32_t m = 0; m < mirror_count; m++) cog_gfx_packer_release(&mirrors[m]);
    cog_gfx_pages_release(&pages);
}

TEST(pages_refuse_a_cell_larger_than_a_page_and_one_past_their_last_page) {
    cog_gfx_pages pages;
    cog_gfx_pages_init(&pages, (cog_gfx_cells){64, 1, 1}, 2);
    uint32_t layer;
    int32_t x, y;
    cog_gfx_cell cell;
    CHECK(!cog_gfx_cell_of(pages.cells, (cog_size){63, 1}, &cell));
    CHECK(!cog_gfx_pages_place(&pages, (cog_size){63, 1}, &layer, &x, &y));
    CHECK_EQ_UINT(1, pages.count);
    for (uint32_t i = 0; i < 2; i++) {
        CHECK(cog_gfx_pages_place(&pages, (cog_size){62, 62}, &layer, &x, &y));
        CHECK_EQ_UINT(i, layer);
    }
    CHECK(cog_gfx_cell_of(pages.cells, (cog_size){1, 1}, &cell));
    CHECK(!cog_gfx_pages_place(&pages, (cog_size){1, 1}, &layer, &x, &y));
    CHECK_EQ_UINT(2, pages.count);
    cog_gfx_pages_release(&pages);
}

// ---- cells aligned for mips, and their padding filled

// For N mips from 1 to 4, a few hundred sprites of mixed sizes on pages whose padding is 2^(N-1), as an atlas pads them
// by default, and on pages of a larger padding: each starts on a multiple of 2^(N-1), and keeps at least the padding
// from the page's edges and from its neighbours' own.
TEST(for_1_to_4_mips_every_sprite_starts_on_a_multiple_of_2_to_the_n_minus_1_padded_by_at_least_as_many_or_more) {
    constexpr int32_t page = 256;
    constexpr int count = 300;
    static int32_t placed[count][5];
    cog_rng rng = core_api->rng_seed(3);
    for (int32_t mips = 1; mips <= 4; mips++) {
        int32_t align = 1 << (mips - 1);
        for (int32_t padding = align; padding <= align * 2 + 1; padding += align + 1) {
            cog_gfx_pages pages;
            cog_gfx_pages_init(&pages, (cog_gfx_cells){page, padding, align}, cog_gfx_max_pages);
            for (int i = 0; i < count; i++) {
                cog_size size = {core_api->rng_range(&rng, 1, 40), core_api->rng_range(&rng, 1, 40)};
                uint32_t layer;
                int32_t x, y;
                CHECK(cog_gfx_pages_place(&pages, size, &layer, &x, &y));
                CHECK(x % align == 0 && y % align == 0);
                CHECK(x >= padding && y >= padding && x + size.w + padding <= page && y + size.h + padding <= page);
                int32_t *rect = placed[i];
                rect[0] = x, rect[1] = y, rect[2] = size.w, rect[3] = size.h, rect[4] = (int32_t)layer;
                for (int j = 0; j < i; j++) CHECK(placed[j][4] != rect[4] || !overlap(rect, placed[j], padding));
            }
            cog_gfx_pages_release(&pages);
        }
    }
}

// The places of two 3×3 sprites inserted side by side into an atlas of mips and padding: the first's cell starts the
// page, so its place is the padding before it.
static void check_padded(uint32_t mips, uint32_t padding, int32_t before, int32_t apart) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 256, .mips = mips, .padding = padding});
    static const unsigned char pixels[9] = {};
    cog_gfx_sprite_info info[2];
    for (int i = 0; i < 2; i++)
        info[i] = gfx_api->sprite_get_info(
            gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){3, 3}, nullptr));
    CHECK_EQ_INT(before, (int32_t)(info[0].uv.x * 256));
    CHECK_EQ_INT(before, (int32_t)(info[0].uv.y * 256));
    CHECK_EQ_INT(apart, (int32_t)((info[1].uv.x - info[0].uv.x) * 256) - 3);
    CHECK_EQ_INT(before, (int32_t)(info[1].uv.y * 256));
    gfx_api->atlas_destroy(atlas);
}

TEST(an_atlas_pads_by_a_pixel_without_mips_and_2_to_the_n_minus_1_with_n_and_keeps_a_larger_padding) {
    check_padded(0, 0, 1, 2);
    check_padded(1, 3, 3, 6);
    check_padded(2, 0, 2, 5); // a cell of 2 + 3 + 2 rounded up to 8
    check_padded(4, 0, 8, 21); // a cell of 8 + 3 + 8 rounded up to 24
    check_padded(4, 2, 8, 21);
    check_padded(3, 5, 8, 13); // 5 before rounded up to 8, and at least 5 after
    check_padded(3, 9, 12, 21);
}

// A 3×2 sprite of 16-bit pixels, 1 to 6 by rows, in a cell of 7×6 with two pixels of padding before it.
static const uint16_t six[6] = {1, 2, 3, 4, 5, 6};
constexpr cog_gfx_cell six_cell = {{7, 6}, 2};

static void check_cell(bool wrap, const uint16_t expected[6][7]) {
    uint16_t cell[6][7];
    memset(cell, 0xff, sizeof cell);
    cog_gfx_fill_cell(cell, six_cell, six, (cog_size){3, 2}, sizeof six[0], wrap);
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 7; x++) {
            if (cell[y][x] == expected[y][x]) continue;
            printf("wrap %d: the cell's pixel at (%d, %d) is %u, not %u\n", wrap, x, y, cell[y][x], expected[y][x]);
            CHECK(false);
        }
}

TEST(a_cells_padding_copies_the_nearest_edge_pixel_corners_included_and_a_wrapped_sprites_its_opposite_edge) {
    static const uint16_t clamped[6][7] = {
        {1, 1, 1, 2, 3, 3, 3}, {1, 1, 1, 2, 3, 3, 3}, {1, 1, 1, 2, 3, 3, 3},
        {4, 4, 4, 5, 6, 6, 6}, {4, 4, 4, 5, 6, 6, 6}, {4, 4, 4, 5, 6, 6, 6},
    };
    static const uint16_t wrapped[6][7] = {
        {2, 3, 1, 2, 3, 1, 2}, {5, 6, 4, 5, 6, 4, 5}, {2, 3, 1, 2, 3, 1, 2},
        {5, 6, 4, 5, 6, 4, 5}, {2, 3, 1, 2, 3, 1, 2}, {5, 6, 4, 5, 6, 4, 5},
    };
    check_cell(false, clamped);
    check_cell(true, wrapped);
}

// ---- creates and inserts refused with why

static void check_atlas_refused(const cog_gfx_atlas_desc *desc, const char *error) {
    CHECK_EQ_UINT(0, gfx_api->atlas_create(core_api->new_resource_id(), desc).id);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

TEST(an_atlas_of_a_compressed_format_format_none_or_a_page_above_8192_is_refused_with_why) {
    EXPECT_ERROR("gfx_api->atlas_create: desc is NULL");
    EXPECT_ERROR("gfx_api->atlas_create: format is NONE");
    EXPECT_ERROR("gfx_api->atlas_create: format is compressed or depth, not uncompressed");
    EXPECT_ERROR("gfx_api->atlas_create: page_size 8193 is above 8192");
    EXPECT_ERROR("gfx_api->atlas_create: filter is no cog_gfx_filter");
    EXPECT_ERROR("gfx_api->atlas_create: padding 32 leaves no room on a page of 64");
    check_atlas_refused(nullptr, "gfx_api->atlas_create: desc is NULL");
    check_atlas_refused(&(cog_gfx_atlas_desc){}, "gfx_api->atlas_create: format is NONE");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_BC7},
                        "gfx_api->atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_ASTC_4X4},
                        "gfx_api->atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_DEPTH32F},
                        "gfx_api->atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 8193},
                        "gfx_api->atlas_create: page_size 8193 is above 8192");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .filter = (cog_gfx_filter)2},
                        "gfx_api->atlas_create: filter is no cog_gfx_filter");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64, .padding = 32},
                        "gfx_api->atlas_create: padding 32 leaves no room on a page of 64");
}

TEST(an_atlas_of_more_mips_than_its_pages_have_mips_its_format_has_not_or_padding_for_them_filling_a_page_is_refused) {
    EXPECT_ERROR("gfx_api->atlas_create: mips is 8, more than the 7 of a full chain of page_size 64");
    EXPECT_ERROR("gfx_api->atlas_create: mips is 4, but the texture is R32U, an integer format, whose mips are not "
                 "generated");
    EXPECT_ERROR("gfx_api->atlas_create: mips 6 pads each sprite by 32, leaving no room on a page of 64");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64, .mips = 8},
                        "gfx_api->atlas_create: mips is 8, more than the 7 of a full chain of page_size 64");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R32U, .mips = 4},
                        "gfx_api->atlas_create: mips is 4, but the texture is R32U, an integer format, whose mips are "
                        "not generated");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64, .mips = 6},
                        "gfx_api->atlas_create: mips 6 pads each sprite by 32, leaving no room on a page of 64");
    // 6 mips of a 128-pixel page pad by 32, leaving room.
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 128, .mips = 6});
    CHECK(atlas.id != 0);
    gfx_api->atlas_destroy(atlas);
}

static cog_gfx_atlas rgba8_atlas(uint32_t page_size) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = page_size});
}

// An unmanaged sprite of size from pixels, with the default desc.
static cog_gfx_sprite insert(cog_gfx_atlas atlas, cog_bytes pixels, cog_size size) {
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, pixels, size, nullptr);
}

static void check_insert_refused(cog_gfx_atlas atlas, cog_bytes pixels, cog_size size, const char *error) {
    CHECK_EQ_UINT(0, insert(atlas, pixels, size).id);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

TEST(inserting_pixels_of_the_wrong_length_or_a_sprite_larger_than_the_page_returns_0_with_why) {
    EXPECT_ERROR("gfx_api->atlas_insert: pixels are 64 bytes, not the 1024 of {16, 16} in the atlas's format");
    EXPECT_ERROR("gfx_api->atlas_insert: {64, 4} with its padding is larger than the atlas's page of 64");
    EXPECT_ERROR("gfx_api->atlas_insert: pixels.ptr is NULL");
    EXPECT_ERROR("gfx_api->atlas_insert: {0, 4}: a side is 0 or less");
    EXPECT_ERROR("gfx_api->atlas_insert: desc->flags 0x4 has flags no COG_GFX_SPRITE_* names");
    cog_gfx_atlas atlas = rgba8_atlas(64);
    CHECK(atlas.id != 0);
    check_insert_refused(atlas, COG_BYTES(pixels_4x4), (cog_size){16, 16},
                         "gfx_api->atlas_insert: pixels are 64 bytes, not the 1024 of {16, 16} in the atlas's format");
    static const unsigned char row[64 * 4 * 4] = {};
    check_insert_refused(atlas, COG_BYTES(row), (cog_size){64, 4},
                         "gfx_api->atlas_insert: {64, 4} with its padding is larger than the atlas's page of 64");
    check_insert_refused(atlas, (cog_bytes){nullptr, 64}, (cog_size){4, 4}, "gfx_api->atlas_insert: pixels.ptr is NULL");
    check_insert_refused(atlas, COG_BYTES(pixels_4x4), (cog_size){0, 4},
                         "gfx_api->atlas_insert: {0, 4}: a side is 0 or less");
    CHECK_EQ_UINT(0, gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4},
                                           &(cog_gfx_sprite_desc){.flags = 4})
                     .id);
    CHECK_EQ_STR("gfx_api->atlas_insert: desc->flags 0x4 has flags no COG_GFX_SPRITE_* names", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

TEST(sprites_past_the_first_pages_room_go_on_a_page_added_and_once_every_page_is_full_an_insert_is_refused_with_why) {
    EXPECT_ERROR("gfx_api->atlas_insert: every one of the atlas's 256 pages is full");
    // Nine 16×16 sprites in cells of 18 fill a 64-pixel page, three shelves of three; the tenth goes on a page added.
    cog_gfx_atlas atlas = rgba8_atlas(64);
    for (int i = 0; i < 9; i++)
        CHECK_EQ_UINT(0, gfx_api->sprite_get_info(insert(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16})).layer);
    cog_gfx_sprite_info tenth = gfx_api->sprite_get_info(insert(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16}));
    CHECK_EQ_UINT(1, tenth.layer);
    CHECK_EQ_FLOAT(1.0f / 64, tenth.uv.x, 0);
    CHECK_EQ_FLOAT(1.0f / 64, tenth.uv.y, 0);
    gfx_api->atlas_destroy(atlas);
    // A 62×62 sprite in its cell of 64 fills a page: once every page is full, the next is refused.
    atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                  &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64});
    static const unsigned char page_r8[62 * 62] = {};
    for (uint32_t i = 0; i < cog_gfx_max_pages; i++)
        CHECK_EQ_UINT(i, gfx_api->sprite_get_info(insert(atlas, COG_BYTES(page_r8), (cog_size){62, 62})).layer);
    check_insert_refused(atlas, (cog_bytes){page_r8, 1}, (cog_size){1, 1},
                         "gfx_api->atlas_insert: every one of the atlas's 256 pages is full");
    gfx_api->atlas_destroy(atlas);
}

TEST(a_sprite_keeps_its_desc_and_reads_its_place_as_a_uv_rectangle_on_layer_0) {
    cog_gfx_atlas atlas = rgba8_atlas(64);
    cog_gfx_sprite_desc desc = {.flags = COG_GFX_SPRITE_WRAP, .pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}};
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, &desc);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    CHECK_EQ_UINT(atlas.id, info.atlas.id);
    CHECK_EQ_UINT(0, info.layer);
    // The first cell, at the top left, the default padding of a pixel in from it.
    CHECK_EQ_FLOAT(1.0f / 64, info.uv.x, 0);
    CHECK_EQ_FLOAT(1.0f / 64, info.uv.y, 0);
    CHECK_EQ_FLOAT(4.0f / 64, info.uv.w, 0);
    CHECK_EQ_FLOAT(4.0f / 64, info.uv.h, 0);
    CHECK_EQ_INT(4, info.size.w);
    CHECK_EQ_INT(4, info.size.h);
    CHECK(memcmp(&desc, &info.desc, sizeof desc) == 0);
    gfx_api->atlas_destroy(atlas);
}

TEST(after_its_atlas_is_destroyed_a_sprite_is_stale_and_its_info_zero) {
    EXPECT_ERROR("gfx_api->sprite_get_info: resource 0x");
    EXPECT_ERROR("gfx_api->atlas_get_texture: resource 0x");
    EXPECT_ERROR("gfx_api->texture_get_state: resource 0x");
    cog_gfx_atlas atlas = rgba8_atlas(0);
    cog_gfx_texture texture = gfx_api->atlas_get_texture(atlas);
    CHECK(texture.id != 0);
    cog_gfx_sprite sprites[2];
    for (int i = 0; i < 2; i++) {
        sprites[i] = insert(atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
        CHECK(sprites[i].id != 0);
    }
    gfx_api->atlas_destroy(atlas);
    for (int i = 0; i < 2; i++) {
        char stale[96];
        snprintf(stale, sizeof stale, "gfx_api->sprite_get_info: resource 0x%016llx is stale",
                 (unsigned long long)sprites[i].id);
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
        CHECK_EQ_STR(stale, core_api->get_last_error());
        CHECK(info.atlas.id == 0 && info.size.w == 0 && info.uv.w == 0);
    }
    CHECK_EQ_UINT(0, gfx_api->atlas_get_texture(atlas).id);
    // Its page went with it, its handle stale.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(texture));
}

TEST(every_call_ignores_handle_0_silently) {
    cog_gfx_atlas atlas = rgba8_atlas(64);
    CHECK_EQ_UINT(0, gfx_api->atlas_create((cog_resource){}, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8}).id);
    cog_gfx_sprite into_0 =
        gfx_api->atlas_insert((cog_resource){}, atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, nullptr);
    CHECK_EQ_UINT(0, into_0.id);
    CHECK_EQ_UINT(0, insert((cog_gfx_atlas){}, COG_BYTES(pixels_4x4), (cog_size){4, 4}).id);
    CHECK_EQ_UINT(0, gfx_api->atlas_get_texture((cog_gfx_atlas){}).id);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info((cog_gfx_sprite){});
    CHECK(info.atlas.id == 0 && info.size.w == 0);
    gfx_api->atlas_destroy((cog_gfx_atlas){});
    gfx_api->atlas_destroy(atlas);
}

#include "gfx/builtin/gpu.h"
#include "gfx/builtin/probe.h"

// Steps until sprite is no longer PENDING, and checks it READY.
static void step_until_ready(cog_gfx_sprite sprite) {
    while (state_of(sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(sprite.id, &cog_gfx_sprite_resource));
}

// ---- inserts from a job, uploaded, and the atlas's texture

typedef struct inserted {
    cog_gfx_atlas atlas;
    cog_gfx_sprite sprites[2];
} inserted;

static bool insert_two(void *payload, uint32_t) {
    inserted *in = payload;
    for (int i = 0; i < 2; i++)
        in->sprites[i] = insert(in->atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16});
    return true;
}

// Whether info's UV rectangle is a place of size pixels on a page of page_size, in it whole.
static bool on_whole_pixels(cog_gfx_sprite_info info, uint32_t page_size, cog_size size) {
    float x = info.uv.x * (float)page_size, y = info.uv.y * (float)page_size;
    return x == (float)(int32_t)x && y == (float)(int32_t)y && x >= 1 && y >= 1 &&
           info.uv.w * (float)page_size == (float)size.w && info.uv.h * (float)page_size == (float)size.h &&
           x + (float)size.w <= (float)page_size && y + (float)size.h <= (float)page_size;
}

static void check_inserting_from_a_job(void) {
    constexpr uint32_t page_size = 256;
    inserted in = {.atlas = rgba8_atlas(page_size)};
    cog_gfx_texture texture = gfx_api->atlas_get_texture(in.atlas);
    CHECK(texture.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(in.atlas.id, &cog_gfx_atlas_resource));
    run_job(insert_two, &in, 1);
    cog_gfx_sprite_info info[2];
    for (int i = 0; i < 2; i++) {
        CHECK(in.sprites[i].id != 0);
        info[i] = gfx_api->sprite_get_info(in.sprites[i]);
        CHECK_EQ_UINT(in.atlas.id, info[i].atlas.id);
        CHECK_EQ_UINT(0, info[i].layer);
        CHECK(on_whole_pixels(info[i], page_size, (cog_size){16, 16}));
    }
    CHECK(in.sprites[0].id != in.sprites[1].id);
    CHECK(info[0].uv.x != info[1].uv.x || info[0].uv.y != info[1].uv.y);
    step_until_ready(in.sprites[1]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, state_of(in.sprites[i].id, &cog_gfx_sprite_resource));
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(in.atlas.id, &cog_gfx_atlas_resource));
    CHECK_EQ_UINT(texture.id, gfx_api->atlas_get_texture(in.atlas).id);
    cog_size size = gfx_api->texture_get_size(texture);
    CHECK_EQ_INT((int32_t)page_size, size.w);
    CHECK_EQ_INT((int32_t)page_size, size.h);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    gfx_api->atlas_destroy(in.atlas);
    CHECK(platform_api->test_step());
}

static int body_inserting_from_a_job(void *) {
    check_inserting_from_a_job();
    return 0;
}

TEST_CHILD(inserts_from_a_job) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_inserting_from_a_job, nullptr));
}

TEST(two_sprites_inserted_from_a_job_are_placed_at_once_uploaded_after_and_the_atlas_texture_keeps_its_handle) {
    struct test_child child;
    SPAWN(inserts_from_a_job, &child);
    check_child(&child);
}

// ---- pages added: the texture grown under its handle, its pages' pixels read straight from the device

// Sprite i's colour, RGBA, over every pixel of a 16×16 sprite.
static unsigned char colored[12][16 * 16 * 4];

static void fill_colours(void) {
    for (int i = 0; i < 12; i++)
        for (int p = 0; p < 16 * 16; p++) {
            unsigned char *at = &colored[i][p * 4];
            at[0] = (unsigned char)(20 * i + 10), at[1] = (unsigned char)(250 - 20 * i), at[2] = (unsigned char)(7 * i);
            at[3] = 255;
        }
}

constexpr uint32_t grown_page = 64; // RGBA8 rows of 256 bytes, as a copy into a buffer aligns them

#if defined(__wasm__)
#include "gfx/builtin/web/web.h"
#else
#include "wgpu.h"
#endif

// The GPU texture handle holds, made.
static WGPUTexture gpu_of(cog_gfx_texture texture) {
    const cog_gfx_object *object = core_api->resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return object ? object->gpu : nullptr;
}

// Waits for the maps asked for so far and delivers their results.
static void wait_for_maps(WGPUDevice device) {
#if defined(__wasm__)
    (void)device;
    cog_gfx_web_poll();
#else
    wgpuDevicePoll(device, true, nullptr);
#endif
}

static void mapped(WGPUMapAsyncStatus status, WGPUStringView, void *ok, void *) {
    *(bool *)ok = status == WGPUMapAsyncStatus_Success;
}

// Reads layer of the 64-pixel RGBA8 pages of texture into pixels, as the writes landed so far left it.
static bool read_page(cog_gfx_texture texture, uint32_t layer, unsigned char pixels[grown_page * grown_page * 4]) {
    WGPUDevice device = cog_gfx_device();
    constexpr uint32_t bytes = grown_page * grown_page * 4;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(
        device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = bytes});
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
    wgpuCommandEncoderCopyTextureToBuffer(
        encoder,
        &(WGPUTexelCopyTextureInfo){
            .texture = gpu_of(texture), .origin = {0, 0, layer}, .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.layout = {.bytesPerRow = grown_page * 4, .rowsPerImage = grown_page},
                                   .buffer = buffer},
        &(WGPUExtent3D){grown_page, grown_page, 1});
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    WGPUQueue queue = wgpuDeviceGetQueue(device);
    wgpuQueueSubmit(queue, 1, &commands);
    bool ok = false;
    wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, bytes,
                       (WGPUBufferMapCallbackInfo){
                           .mode = WGPUCallbackMode_AllowProcessEvents, .callback = mapped, .userdata1 = &ok});
    wait_for_maps(device);
    if (ok) memcpy(pixels, wgpuBufferGetConstMappedRange(buffer, 0, bytes), bytes);
    wgpuBufferUnmap(buffer);
    wgpuBufferRelease(buffer);
    wgpuQueueRelease(queue);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    return ok;
}

// Whether sprite i's pixels are at its place on its page, at its corners, its padding filled from them, and the pixel
// past its padding, which no cell takes on a page of nine, empty.
static bool at_its_place(cog_gfx_sprite sprite, int i, cog_gfx_texture texture) {
    static unsigned char pixels[grown_page * grown_page * 4];
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    if (!read_page(texture, info.layer, pixels)) return false;
    int32_t x = (int32_t)(info.uv.x * grown_page), y = (int32_t)(info.uv.y * grown_page);
    const unsigned char *colour = colored[i], empty[4] = {};
    int32_t points[][3] = {{x, y, 1},          {x + 15, y, 1},     {x, y + 15, 1}, {x + 15, y + 15, 1},
                           {x - 1, y - 1, 1}, {x + 16, y + 16, 1}, {63, 63, 0}};
    for (size_t p = 0; p < sizeof points / sizeof points[0]; p++) {
        const unsigned char *at = &pixels[(points[p][1] * grown_page + points[p][0]) * 4];
        if (memcmp(at, points[p][2] ? colour : empty, 4) != 0) {
            printf("sprite %d on page %u at (%d, %d) reads (%u, %u, %u, %u)\n", i, info.layer, points[p][0],
                   points[p][1], at[0], at[1], at[2], at[3]);
            return false;
        }
    }
    return true;
}

static uint32_t layers_made(cog_gfx_texture texture) {
    return wgpuTextureGetDepthOrArrayLayers(gpu_of(texture));
}

static void insert_coloured(cog_gfx_atlas atlas, cog_gfx_sprite *sprites, int from, int to) {
    for (int i = from; i < to; i++)
        sprites[i] = insert(atlas, COG_BYTES(colored[i]), (cog_size){16, 16});
}

static void check_growing(void) {
    fill_colours();
    // Nine sprites fill the first page, three shelves of three cells of 18.
    cog_gfx_atlas atlas = rgba8_atlas(grown_page);
    cog_gfx_texture texture = gfx_api->atlas_get_texture(atlas);
    cog_gfx_sprite sprites[12];
    insert_coloured(atlas, sprites, 0, 9);
    step_until_ready(sprites[8]);
    CHECK_EQ_UINT(1, layers_made(texture));
    for (int i = 0; i < 9; i++) CHECK(at_its_place(sprites[i], i, texture));
    // Three more go on a page added: the texture grows under its handle, still the page size, the first page's
    // sprites unchanged by it.
    WGPUTexture before = gpu_of(texture);
    insert_coloured(atlas, sprites, 9, 12);
    for (int i = 9; i < 12; i++) CHECK_EQ_UINT(1, gfx_api->sprite_get_info(sprites[i]).layer);
    step_until_ready(sprites[11]);
    CHECK_EQ_UINT(texture.id, gfx_api->atlas_get_texture(atlas).id);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    cog_size size = gfx_api->texture_get_size(texture);
    CHECK_EQ_INT((int32_t)grown_page, size.w);
    CHECK_EQ_INT((int32_t)grown_page, size.h);
    CHECK(gpu_of(texture) != before);
    CHECK_EQ_UINT(2, layers_made(texture));
    for (int i = 0; i < 12; i++) CHECK(at_its_place(sprites[i], i, texture));
    gfx_api->atlas_destroy(atlas);
    // Pages added before the texture's upload are made with it, every sprite at its place.
    atlas = rgba8_atlas(grown_page);
    texture = gfx_api->atlas_get_texture(atlas);
    insert_coloured(atlas, sprites, 0, 12);
    step_until_ready(sprites[11]);
    CHECK_EQ_UINT(2, layers_made(texture));
    for (int i = 0; i < 12; i++) CHECK(at_its_place(sprites[i], i, texture));
    gfx_api->atlas_destroy(atlas);
    CHECK(platform_api->test_step());
}

static int body_growing(void *) {
    check_growing();
    return 0;
}

TEST_CHILD(grows_by_pages) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_growing, nullptr));
}

TEST(inserting_past_the_first_pages_room_adds_a_page_under_the_same_texture_handle_keeping_the_first_pages_pixels) {
    struct test_child child;
    SPAWN(grows_by_pages, &child);
    check_child(&child);
}

// ---- sprites drawn from their layer and UV, before and after a page is added, through one texture binding

// A shader drawing quads from pages, each pixel the colour sample gives.
#define SPRITES_WGSL(sample)                                                                                           \
    "@group(0) @binding(0) var pages: texture_2d_array<f32>;\n"                                                        \
    "@group(0) @binding(1) var sampled: sampler;\n"                                                                    \
    "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) layer: u32 }\n" \
    "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f, @location(2) layer: f32) -> Out {\n"          \
    "    return Out(vec4f(position, 0, 1), uv, u32(layer));\n"                                                         \
    "}\n"                                                                                                              \
    "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"                                                               \
    "    return " sample ";\n"                                                                                         \
    "}\n"

static const char pages_wgsl[] = SPRITES_WGSL("textureSample(pages, sampled, in.uv, in.layer)");

// Sprite i is drawn over cell i of a 32 by 24 target, 8 pixels a side, four to a row from the top left.
constexpr int32_t cell = 8, cells_across = 4;

// What the render callback draws: each sprite given a vertex buffer, from the atlas's texture, bound the same way
// every render, and how many renders it has drawn.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_texture pages;
    cog_gfx_sampler sampler;
    cog_gfx_sprite sprites[12];
    cog_gfx_buffer quads[12];
    uint32_t count;
    uint32_t renders;
} drawn;

static void render_sprites(void *, cog_gfx_texture target) {
    drawn.renders++;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (drawn.pipeline.id) {
        gfx_api->set_pipeline(drawn.pipeline);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.pages});
        gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = drawn.sampler});
        for (uint32_t i = 0; i < drawn.count; i++) {
            gfx_api->set_vertex_buffers(&drawn.quads[i], 1);
            gfx_api->draw(0, 6, 1);
        }
    }
    gfx_api->pass_end();
    probe_read(target);
}

// A quad over cell i drawing the rectangle from (u0, v0) to (u1, v1) of layer: position, UV corner and layer, for each
// of two triangles.
static void quad_over(uint32_t i, float u0, float v0, float u1, float v1, float layer) {
    float left = -1 + (float)(i % cells_across) * 0.5f, top = 1 - (float)(i / cells_across) * (2.0f / 3);
    float right = left + 0.5f, bottom = top - 2.0f / 3;
    const float vertices[] = {
        left, top, u0, v0, layer, right, top, u1, v0, layer, left, bottom, u0, v1, layer,
        right, top, u1, v0, layer, right, bottom, u1, v1, layer, left, bottom, u0, v1, layer,
    };
    drawn.quads[i] = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
}

// Sprite i's quad over its cell.
static void quad_for(cog_gfx_sprite sprite, uint32_t i) {
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    quad_over(i, info.uv.x, info.uv.y, info.uv.x + info.uv.w, info.uv.y + info.uv.h, (float)info.layer);
}

// Inserts sprites from to to, coloured, of size, at most 16×16, into atlas, each given its quad and drawn from the next
// render.
static void insert_drawn(cog_gfx_atlas atlas, uint32_t from, uint32_t to, cog_size size) {
    for (uint32_t i = from; i < to; i++) {
        drawn.sprites[i] = insert(atlas, (cog_bytes){colored[i], (size_t)size.w * (size_t)size.h * 4}, size);
        quad_for(drawn.sprites[i], i);
    }
    drawn.count = to;
}

// Cell i's corners and centre, each reading sprite i's colour in BGRA order, within tolerance, or the magenta clear if
// it is not drawn.
static void cell_points(uint32_t i, bool shown, uint8_t tolerance, probe_point points[3]) {
    int32_t x = (int32_t)(i % cells_across) * cell, y = (int32_t)(i / cells_across) * cell;
    const unsigned char *c = colored[i];
    probe_point colour = {.bytes = {c[2], c[1], c[0], 255}, .tolerance = tolerance},
                magenta = {.bytes = {255, 0, 255, 255}};
    probe_point expected = shown ? colour : magenta;
    int32_t at[3][2] = {{x, y}, {x + cell / 2, y + cell / 2}, {x + cell - 1, y + cell - 1}};
    for (int p = 0; p < 3; p++) {
        points[p] = expected;
        points[p].x = at[p][0];
        points[p].y = at[p][1];
    }
}

// Checks every cell of the next render: the first shown drawn with their sprites' colours, within tolerance, the rest
// cleared.
static bool cells_drawn(uint32_t shown, uint8_t tolerance, const char *file, int line) {
    probe_point points[12 * 3];
    for (uint32_t i = 0; i < 12; i++) cell_points(i, i < shown, tolerance, &points[i * 3]);
    return probe_check(points, 12 * 3, file, line);
}

// An sRGB atlas of pages of page_size and of mips: sampled linear and drawn into the sRGB target, its pages keep each
// byte.
static cog_gfx_atlas srgb_atlas(uint32_t page_size, uint32_t mips) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                              .page_size = page_size,
                                                                              .mips = mips});
}

// Draws from atlas's pages through wgsl, sampled with filter, at the next render, once the pipeline is ready.
static void draw_through(cog_gfx_atlas atlas, const char *wgsl, cog_gfx_filter filter) {
    drawn.pages = gfx_api->atlas_get_texture(atlas);
    drawn.sampler = gfx_api->sampler_create(core_api->new_resource_id(), &(cog_gfx_sampler_desc){
                                                                       .filter = filter,
                                                                       .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                       .address = COG_GFX_ADDRESS_CLAMP,
                                                                   });
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    drawn.pipeline = gfx_api->pipeline_create(
        core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                    .shader = shader,
                                    .vertex = "vs",
                                    .fragment = "fs",
                                    .buffers[0] = {.stride = 20,
                                                   .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0},
                                                                  {1, COG_GFX_VERTEX_FLOAT32X2, 8},
                                                                  {2, COG_GFX_VERTEX_FLOAT32, 16}}},
                                    .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                });
    while (gfx_api->pipeline_get_state(drawn.pipeline) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->pipeline_get_state(drawn.pipeline));
}

// Ends a check of drawn sprites: nothing more drawn, and atlas destroyed and let go.
static void finish_drawn(cog_gfx_atlas atlas) {
    drawn.pipeline = (cog_gfx_pipeline){};
    gfx_api->atlas_destroy(atlas);
    CHECK(platform_api->test_step());
}

// cog_test_run's body: the check *payload points to.
static int run_check(void *payload) {
    (*(void (**)(void))payload)();
    return 0;
}

// Runs check offscreen, on a 32 by 24 target, its renders drawing the sprites drawn holds.
static void run_drawn(void (*check)(void)) {
    platform_api->on_render(render_sprites, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {32, 24}}, run_check, &check));
}

static void check_drawing_pages(void) {
    fill_colours();
    cog_gfx_atlas atlas = srgb_atlas(grown_page, 1);
    draw_through(atlas, pages_wgsl, COG_GFX_FILTER_NEAREST);
    // The nine sprites of the first page, drawn before it grows: the other cells stay clear.
    insert_drawn(atlas, 0, 9, (cog_size){16, 16});
    if (!cells_drawn(9, 0, __FILE__, __LINE__)) return;
    // Three more, inserted between two renders onto a page added, draw from it in the very next render, through the
    // same binding of the same texture handle; the first page's sprites are unchanged by the growth.
    insert_drawn(atlas, 9, 12, (cog_size){16, 16});
    for (uint32_t i = 0; i < 12; i++) CHECK_EQ_UINT(i < 9 ? 0 : 1, gfx_api->sprite_get_info(drawn.sprites[i]).layer);
    uint32_t renders = drawn.renders;
    if (!cells_drawn(12, 0, __FILE__, __LINE__)) return;
    CHECK_EQ_UINT(renders + 1, drawn.renders);
    CHECK_EQ_UINT(drawn.pages.id, gfx_api->atlas_get_texture(atlas).id);
    CHECK_EQ_UINT(2, layers_made(drawn.pages));
    finish_drawn(atlas);
}

TEST_CHILD(draws_sprites_from_their_pages) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_drawn(check_drawing_pages);
}

TEST(each_sprite_draws_from_its_layer_and_uv_before_and_after_a_page_is_added_and_new_ones_in_the_next_render) {
    struct test_child child;
    SPAWN(draws_sprites_from_their_pages, &child);
    check_child(&child);
}

// ---- sprites that never bleed: under linear filtering, at the smallest mip, and wrapped

// Twelve 4×4 sprites packed side by side, a pixel of padding between neighbours, each drawn magnified twice over its
// cell with linear filtering: its corners sample half a pixel nearer its edges than its outermost pixels' centres, so
// they read its padding, filled from its own edges.
static void check_filtering(void) {
    fill_colours();
    cog_gfx_atlas atlas = srgb_atlas(grown_page, 1);
    draw_through(atlas, pages_wgsl, COG_GFX_FILTER_LINEAR);
    insert_drawn(atlas, 0, 12, (cog_size){4, 4});
    cog_gfx_sprite_info first = gfx_api->sprite_get_info(drawn.sprites[0]),
                        second = gfx_api->sprite_get_info(drawn.sprites[1]);
    CHECK_EQ_FLOAT(6.0f / grown_page, second.uv.x - first.uv.x, 0);
    if (!cells_drawn(12, 1, __FILE__, __LINE__)) return;
    finish_drawn(atlas);
}

TEST_CHILD(draws_sprites_filtered) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_drawn(check_filtering);
}

TEST(sprites_of_solid_colours_packed_side_by_side_and_drawn_magnified_with_linear_filtering_show_only_their_own) {
    struct test_child child;
    SPAWN(draws_sprites_filtered, &child);
    check_child(&child);
}

// As pages_wgsl, sampling the smallest of four mips.
static const char smallest_mip_wgsl[] = SPRITES_WGSL("textureSampleLevel(pages, sampled, in.uv, in.layer, 3.0)");

// Twelve 16×16 sprites on a page of 128 with four mips, so 2×2 texels each at the smallest level, 8×8 there: each
// drawn from it with linear filtering shows only its own colour, its corners reading its padding there too.
static void check_smallest_mip(void) {
    fill_colours();
    cog_gfx_atlas atlas = srgb_atlas(128, 4);
    draw_through(atlas, smallest_mip_wgsl, COG_GFX_FILTER_LINEAR);
    insert_drawn(atlas, 0, 12, (cog_size){16, 16});
    for (uint32_t i = 0; i < 12; i++) CHECK_EQ_UINT(0, gfx_api->sprite_get_info(drawn.sprites[i]).layer);
    if (!cells_drawn(12, 1, __FILE__, __LINE__)) return;
    finish_drawn(atlas);
}

TEST_CHILD(draws_sprites_at_the_smallest_mip) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_drawn(check_smallest_mip);
}

TEST(with_four_mips_each_sprite_sampled_at_the_smallest_level_shows_only_its_own_colour) {
    struct test_child child;
    SPAWN(draws_sprites_at_the_smallest_mip, &child);
    check_child(&child);
}

// A 4×4 sprite whose first column, or row when rows, is red, its last blue and the rest green.
static void edges(bool rows, unsigned char pixels[4 * 4 * 4]) {
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            int at = rows ? y : x;
            unsigned char *p = &pixels[(y * 4 + x) * 4];
            p[0] = at == 0 ? 255 : 0, p[1] = at == 1 || at == 2 ? 255 : 0, p[2] = at == 3 ? 255 : 0, p[3] = 255;
        }
}

// A quad over cell i sampling sprite at one point, from its top left in its sizes, wherever it draws.
static void point_quad(cog_gfx_sprite sprite, uint32_t i, float across, float down) {
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    float u = info.uv.x + across * info.uv.w, v = info.uv.y + down * info.uv.h;
    quad_over(i, u, v, u, v, (float)info.layer);
}

// Wrapped and plain sprites red at one edge and blue at the other, sampled with linear filtering exactly on an edge,
// halfway between the sprite's outermost pixel and its padding's first: a wrapped one blends its opposite edges, red
// and blue half each, in linear space; a plain one shows its own edge's colour.
static void check_wrapping(void) {
    cog_gfx_atlas atlas = srgb_atlas(grown_page, 1);
    draw_through(atlas, pages_wgsl, COG_GFX_FILTER_LINEAR);
    unsigned char columns[4 * 4 * 4], rows[4 * 4 * 4];
    edges(false, columns);
    edges(true, rows);
    cog_gfx_sprite_desc wrap = {.flags = COG_GFX_SPRITE_WRAP};
    cog_gfx_sprite wrapped[2], plain[2];
    for (int i = 0; i < 2; i++) {
        cog_bytes pixels = i ? COG_BYTES(rows) : COG_BYTES(columns);
        wrapped[i] = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, pixels, (cog_size){4, 4}, &wrap);
        plain[i] = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, pixels, (cog_size){4, 4}, nullptr);
    }
    uint8_t half = srgb_byte(0.5);
    probe_point blended = {.bytes = {half, 0, half, 255}, .tolerance = 1}, red = {.bytes = {0, 0, 255, 255}},
                blue = {.bytes = {255, 0, 0, 255}};
    // Each cell's sprite, the point on its edge it samples, and the colour it reads there.
    const struct {
        cog_gfx_sprite sprite;
        float across, down;
        probe_point colour;
    } sampled[] = {
        {wrapped[0], 1, 0.5f, blended}, {wrapped[0], 0, 0.5f, blended}, {wrapped[1], 0.5f, 0, blended},
        {wrapped[1], 0.5f, 1, blended}, {plain[0], 1, 0.5f, blue},      {plain[0], 0, 0.5f, red},
        {plain[1], 0.5f, 0, red},       {plain[1], 0.5f, 1, blue},
    };
    probe_point points[8];
    for (uint32_t i = 0; i < 8; i++) {
        point_quad(sampled[i].sprite, i, sampled[i].across, sampled[i].down);
        points[i] = sampled[i].colour;
        points[i].x = (int32_t)(i % cells_across) * cell + cell / 2;
        points[i].y = (int32_t)(i / cells_across) * cell + cell / 2;
    }
    drawn.count = 8;
    if (!probe_check(points, 8, __FILE__, __LINE__)) return;
    finish_drawn(atlas);
}

TEST_CHILD(draws_wrapped_sprites) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_drawn(check_wrapping);
}

TEST(a_wrapped_sprite_sampled_with_linear_filtering_across_its_edge_into_its_padding_blends_its_own_opposite_edges) {
    struct test_child child;
    SPAWN(draws_wrapped_sprites, &child);
    check_child(&child);
}

// ---- mips generated once a frame, for the pages written

static void check_mips_per_frame(void) {
    // On pages of 64 with four mips, cells are 8 + 8 + 8 = 24 for 8×8 sprites and 8 + 40 + 8 = 56 for 40×40 ones: a
    // small sprite on the first page leaves no room there for a large one, which goes on a second.
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64, .mips = 4});
    static const unsigned char small[8 * 8 * 4] = {}, large[40 * 40 * 4] = {};
    cog_gfx_sprite first[2] = {insert(atlas, COG_BYTES(small), (cog_size){8, 8}),
                               insert(atlas, COG_BYTES(large), (cog_size){40, 40})};
    CHECK_EQ_UINT(1, gfx_api->sprite_get_info(first[1]).layer);
    for (int i = 0; i < 2; i++) step_until_ready(first[i]);
    CHECK(platform_api->test_step());
    CHECK(cog_gfx_layer_mips_generated[0] >= 1 && cog_gfx_layer_mips_generated[1] >= 1);
    // Two inserts into the first page between two steps, and none into the second: the first page's mips are made
    // once, and the second's not at all.
    memset(cog_gfx_layer_mips_generated, 0, sizeof cog_gfx_layer_mips_generated);
    cog_gfx_sprite two[2] = {insert(atlas, COG_BYTES(small), (cog_size){8, 8}),
                             insert(atlas, COG_BYTES(small), (cog_size){8, 8})};
    for (int i = 0; i < 2; i++) CHECK_EQ_UINT(0, gfx_api->sprite_get_info(two[i]).layer);
    CHECK(platform_api->test_step());
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, state_of(two[i].id, &cog_gfx_sprite_resource));
    CHECK_EQ_UINT(1, cog_gfx_layer_mips_generated[0]);
    CHECK_EQ_UINT(0, cog_gfx_layer_mips_generated[1]);
    // A frame with no write generates none.
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, cog_gfx_layer_mips_generated[0]);
    CHECK_EQ_UINT(0, cog_gfx_layer_mips_generated[1]);
    gfx_api->atlas_destroy(atlas);
    CHECK(platform_api->test_step());
}

static int body_mips_per_frame(void *) {
    check_mips_per_frame();
    return 0;
}

TEST_CHILD(generates_mips_per_frame) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_mips_per_frame, nullptr));
}

TEST(two_inserts_into_one_page_and_none_into_another_in_one_frame_make_the_first_pages_mips_once_and_not_the_other) {
    struct test_child child;
    SPAWN(generates_mips_per_frame, &child);
    check_child(&child);
}

// ---- managed and unmanaged sprites

static const char sprites_id[] = "gen/sprites";
static cog_gfx_atlas shared_atlas;

static void load_sprite(void *, cog_resource res, const char *, cog_bytes, bool) {
    gfx_api->atlas_insert(res, shared_atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, nullptr);
}

static void check_managed_and_unmanaged(void) {
    shared_atlas = rgba8_atlas(64);
    cog_gfx_sprite unmanaged = insert(shared_atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
    cog_gfx_sprite managed = gfx_api->sprite_get(sprites_id);
    CHECK_EQ_UINT(core_api->resource_id(sprites_id).id, managed.id);
    while (core_api->get_resource_state(sprites_id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(sprites_id));
    CHECK_EQ_UINT(managed.id, gfx_api->sprite_get(sprites_id).id);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(managed);
    CHECK_EQ_UINT(shared_atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    // Unloading the id destroys its sprite, and keeps its handle, which reads nothing, silently.
    const char *ids[] = {sprites_id};
    core_api->resources_unload(ids, 1);
    info = gfx_api->sprite_get_info(managed);
    CHECK(info.atlas.id == 0 && info.size.w == 0);
    CHECK_EQ_UINT(managed.id, core_api->resource_id(sprites_id).id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(managed.id, &cog_gfx_sprite_resource));
    // The unmanaged one survives it.
    CHECK(platform_api->test_step());
    info = gfx_api->sprite_get_info(unmanaged);
    CHECK_EQ_UINT(shared_atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(unmanaged.id, &cog_gfx_sprite_resource));
    gfx_api->atlas_destroy(shared_atlas);
    CHECK(platform_api->test_step());
}

static int body_managed_and_unmanaged(void *) {
    check_managed_and_unmanaged();
    return 0;
}

TEST_CHILD(inserts_managed_and_unmanaged_sprites) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_loader(sprites_id, false, load_sprite, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_managed_and_unmanaged, nullptr));
}

TEST(a_loaders_sprite_is_its_ids_and_goes_when_it_is_unloaded_while_an_unmanaged_one_survives) {
    struct test_child child;
    SPAWN(inserts_managed_and_unmanaged_sprites, &child);
    check_child(&child);
}

// ---- a sprite waiting for an atlas whose id still loads: the atlas's file is held by a game file system

static struct {
    cog_mutex lock;
    bool asked;
    cog_fs_request request;
} held_read;

static void hold_read(void *, cog_fs_request request, const char *) {
    core_api->mutex_lock(&held_read.lock);
    held_read.asked = true;
    held_read.request = request;
    core_api->mutex_unlock(&held_read.lock);
}

static void answer_none(void *, cog_fs_request request, const char *) {
    platform_api->fs_complete(request, COG_FS_NOT_FOUND);
}

static bool read_asked(void) {
    core_api->mutex_lock(&held_read.lock);
    bool asked = held_read.asked;
    core_api->mutex_unlock(&held_read.lock);
    return asked;
}

static const char held_atlas[] = "held/page.atlas";

static void load_atlas(void *, cog_resource res, const char *, cog_bytes, bool) {
    gfx_api->atlas_create(res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
}

static void check_waiting_for_the_atlas(void) {
    cog_fs fs = platform_api->fs_create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    platform_api->fs_mount_read_only(fs, "held", 10);
    cog_gfx_atlas atlas = gfx_api->atlas_get(held_atlas);
    cog_gfx_sprite sprite = insert(atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
    CHECK(sprite.id != 0);
    // While the atlas's file is held, its id loads and the sprite waits, unplaced.
    while (!read_asked()) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(held_atlas));
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    CHECK_EQ_UINT(atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    CHECK_EQ_FLOAT(0, info.uv.w, 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(sprite.id, &cog_gfx_sprite_resource));
    // Once the file comes, the atlas exists, and the sprite is placed on it and uploaded.
    platform_api->fs_complete_read(held_read.request, COG_FS_OK, (cog_bytes){"atlas", 5});
    step_until_ready(sprite);
    info = gfx_api->sprite_get_info(sprite);
    CHECK(on_whole_pixels(info, 64, (cog_size){4, 4}));
    while (core_api->get_resource_state(held_atlas) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(held_atlas));
}

static int body_waiting_for_the_atlas(void *) {
    check_waiting_for_the_atlas();
    return 0;
}

TEST_CHILD(inserts_into_an_atlas_still_loading) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_loader("held/*.atlas", true, load_atlas, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_waiting_for_the_atlas, nullptr));
}

TEST(a_sprite_inserted_into_an_atlas_whose_id_still_loads_is_placed_once_the_atlas_exists_with_no_error) {
    struct test_child child;
    SPAWN(inserts_into_an_atlas_still_loading, &child);
    check_child(&child);
}

