// Atlases that grow by pages and sprites inserted from raw pixels: the packer and the pages through gfx's private
// header, creates and inserts refused with why, every page full, an atlas's texture, sprites placed from a job and
// uploaded, pages added under the same texture handle with their pixels read from the device, sprites drawn from their
// layer and UV through one texture binding before and after a page is added, sprites made stale by their atlas's
// destroy, sprites as managed and unmanaged resources, and a sprite waiting for an atlas whose id still loads (api.md,
// Atlases; architecture.md, Graphics, Atlases and Resources). Engine tests run in a child each.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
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
    cog_gfx_packer_init(&packer, page, padding);
    int32_t placed[count][4];
    cog_rng rng = cog_rng_seed(1);
    for (int i = 0; i < count; i++) {
        cog_size size = {cog_rng_range(&rng, 1, 96), cog_rng_range(&rng, 1, 64)};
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
    CHECK(!cog_gfx_packer_fits(&packer, (cog_size){page - 2 * padding + 1, 1}));
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){page - 2 * padding + 1, 1}, &x, &y));
    CHECK(cog_gfx_packer_fits(&packer, (cog_size){page - 2 * padding, page - 2 * padding}));
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){page - 2 * padding, page - 2 * padding}, &x, &y));
    while (cog_gfx_packer_place(&packer, (cog_size){60, 60}, &x, &y)) {}
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){60, 60}, &x, &y));
    cog_gfx_packer_release(&packer);
}

TEST(a_page_size_sprite_fills_an_empty_page_without_padding_and_then_nothing_fits) {
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, 64, 0);
    int32_t x = -1, y = -1;
    CHECK(cog_gfx_packer_place(&packer, (cog_size){64, 64}, &x, &y));
    CHECK_EQ_INT(0, x);
    CHECK_EQ_INT(0, y);
    CHECK(!cog_gfx_packer_place(&packer, (cog_size){1, 1}, &x, &y));
    cog_gfx_packer_release(&packer);
}

TEST(sprites_of_one_height_share_a_shelf_left_to_right) {
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, 64, 1);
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
    cog_gfx_pages_init(&pages, page, padding, cog_gfx_max_pages);
    cog_gfx_packer mirrors[cog_gfx_max_pages];
    uint32_t mirror_count = 1;
    cog_gfx_packer_init(&mirrors[0], page, padding);
    static int32_t placed[count][5];
    bool into_a_gap = false;
    cog_rng rng = cog_rng_seed(7);
    for (int i = 0; i < count; i++) {
        cog_size size = {cog_rng_range(&rng, 1, 64), cog_rng_range(&rng, 1, 64)};
        uint32_t layer = UINT32_MAX;
        int32_t x = -1, y = -1;
        CHECK(cog_gfx_pages_place(&pages, size, &layer, &x, &y));
        // The mirrors before its page refuse it, its own places it at the same pixel, and a page is added only for it.
        CHECK(layer <= mirror_count && layer < cog_gfx_max_pages);
        for (uint32_t m = 0; m < layer; m++) {
            int32_t mx, my;
            CHECK(!cog_gfx_packer_place(&mirrors[m], size, &mx, &my));
        }
        if (layer == mirror_count) cog_gfx_packer_init(&mirrors[mirror_count++], page, padding);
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
    cog_gfx_pages_init(&pages, 64, 1, 2);
    uint32_t layer;
    int32_t x, y;
    CHECK(!cog_gfx_pages_fits(&pages, (cog_size){63, 1}));
    CHECK(!cog_gfx_pages_place(&pages, (cog_size){63, 1}, &layer, &x, &y));
    CHECK_EQ_UINT(1, pages.count);
    for (uint32_t i = 0; i < 2; i++) {
        CHECK(cog_gfx_pages_place(&pages, (cog_size){62, 62}, &layer, &x, &y));
        CHECK_EQ_UINT(i, layer);
    }
    CHECK(cog_gfx_pages_fits(&pages, (cog_size){1, 1}));
    CHECK(!cog_gfx_pages_place(&pages, (cog_size){1, 1}, &layer, &x, &y));
    CHECK_EQ_UINT(2, pages.count);
    cog_gfx_pages_release(&pages);
}

// ---- creates and inserts refused with why

static void check_atlas_refused(const cog_gfx_atlas_desc *desc, const char *error) {
    CHECK_EQ_UINT(0, cog_gfx_atlas_create(cog_new_resource_id(), desc).id);
    CHECK_EQ_STR(error, cog_get_last_error());
}

TEST(an_atlas_of_a_compressed_format_format_none_or_a_page_above_8192_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_atlas_create: desc is NULL");
    EXPECT_ERROR("cog_gfx_atlas_create: format is NONE");
    EXPECT_ERROR("cog_gfx_atlas_create: format is compressed or depth, not uncompressed");
    EXPECT_ERROR("cog_gfx_atlas_create: page_size 8193 is above 8192");
    EXPECT_ERROR("cog_gfx_atlas_create: filter is no cog_gfx_filter");
    EXPECT_ERROR("cog_gfx_atlas_create: mips is not supported yet");
    EXPECT_ERROR("cog_gfx_atlas_create: padding 32 leaves no room on a page of 64");
    check_atlas_refused(nullptr, "cog_gfx_atlas_create: desc is NULL");
    check_atlas_refused(&(cog_gfx_atlas_desc){}, "cog_gfx_atlas_create: format is NONE");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_BC7},
                        "cog_gfx_atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_ASTC_4X4},
                        "cog_gfx_atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_DEPTH32F},
                        "cog_gfx_atlas_create: format is compressed or depth, not uncompressed");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 8193},
                        "cog_gfx_atlas_create: page_size 8193 is above 8192");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .filter = (cog_gfx_filter)2},
                        "cog_gfx_atlas_create: filter is no cog_gfx_filter");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .mips = 4},
                        "cog_gfx_atlas_create: mips is not supported yet");
    check_atlas_refused(&(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64, .padding = 32},
                        "cog_gfx_atlas_create: padding 32 leaves no room on a page of 64");
}

static cog_gfx_atlas rgba8_atlas(uint32_t page_size) {
    return cog_gfx_atlas_create(cog_new_resource_id(),
                                &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = page_size});
}

// An unmanaged sprite of size from pixels, with the default desc.
static cog_gfx_sprite insert(cog_gfx_atlas atlas, cog_bytes pixels, cog_size size) {
    return cog_gfx_atlas_insert(cog_new_resource_id(), atlas, pixels, size, nullptr);
}

static void check_insert_refused(cog_gfx_atlas atlas, cog_bytes pixels, cog_size size, const char *error) {
    CHECK_EQ_UINT(0, insert(atlas, pixels, size).id);
    CHECK_EQ_STR(error, cog_get_last_error());
}

TEST(inserting_pixels_of_the_wrong_length_or_a_sprite_larger_than_the_page_returns_0_with_why) {
    EXPECT_ERROR("cog_gfx_atlas_insert: pixels are 64 bytes, not the 1024 of {16, 16} in the atlas's format");
    EXPECT_ERROR("cog_gfx_atlas_insert: {64, 4} with its padding is larger than the atlas's page of 64");
    EXPECT_ERROR("cog_gfx_atlas_insert: pixels.ptr is NULL");
    EXPECT_ERROR("cog_gfx_atlas_insert: {0, 4}: a side is 0 or less");
    EXPECT_ERROR("cog_gfx_atlas_insert: desc->flags 0x4 has flags no cog_gfx_sprite_flags names");
    cog_gfx_atlas atlas = rgba8_atlas(64);
    CHECK(atlas.id != 0);
    check_insert_refused(atlas, COG_BYTES(pixels_4x4), (cog_size){16, 16},
                         "cog_gfx_atlas_insert: pixels are 64 bytes, not the 1024 of {16, 16} in the atlas's format");
    static const unsigned char row[64 * 4 * 4] = {};
    check_insert_refused(atlas, COG_BYTES(row), (cog_size){64, 4},
                         "cog_gfx_atlas_insert: {64, 4} with its padding is larger than the atlas's page of 64");
    check_insert_refused(atlas, (cog_bytes){nullptr, 64}, (cog_size){4, 4}, "cog_gfx_atlas_insert: pixels.ptr is NULL");
    check_insert_refused(atlas, COG_BYTES(pixels_4x4), (cog_size){0, 4},
                         "cog_gfx_atlas_insert: {0, 4}: a side is 0 or less");
    CHECK_EQ_UINT(0, cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4},
                                          &(cog_gfx_sprite_desc){.flags = 4})
                         .id);
    CHECK_EQ_STR("cog_gfx_atlas_insert: desc->flags 0x4 has flags no cog_gfx_sprite_flags names", cog_get_last_error());
    cog_gfx_atlas_destroy(atlas);
}

TEST(sprites_past_the_first_pages_room_go_on_a_page_added_and_once_every_page_is_full_an_insert_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_atlas_insert: every one of the atlas's 256 pages is full");
    // Nine 16×16 sprites in cells of 18 fill a 64-pixel page, three shelves of three; the tenth goes on a page added.
    cog_gfx_atlas atlas = rgba8_atlas(64);
    for (int i = 0; i < 9; i++)
        CHECK_EQ_UINT(0, cog_gfx_sprite_get_info(insert(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16})).layer);
    cog_gfx_sprite_info tenth = cog_gfx_sprite_get_info(insert(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16}));
    CHECK_EQ_UINT(1, tenth.layer);
    CHECK_EQ_FLOAT(1.0f / 64, tenth.uv.x, 0);
    CHECK_EQ_FLOAT(1.0f / 64, tenth.uv.y, 0);
    cog_gfx_atlas_destroy(atlas);
    // A 62×62 sprite in its cell of 64 fills a page: once every page is full, the next is refused.
    atlas = cog_gfx_atlas_create(cog_new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .page_size = 64});
    static const unsigned char page_r8[62 * 62] = {};
    for (uint32_t i = 0; i < cog_gfx_max_pages; i++)
        CHECK_EQ_UINT(i, cog_gfx_sprite_get_info(insert(atlas, COG_BYTES(page_r8), (cog_size){62, 62})).layer);
    check_insert_refused(atlas, (cog_bytes){page_r8, 1}, (cog_size){1, 1},
                         "cog_gfx_atlas_insert: every one of the atlas's 256 pages is full");
    cog_gfx_atlas_destroy(atlas);
}

TEST(a_sprite_keeps_its_desc_and_reads_its_place_as_a_uv_rectangle_on_layer_0) {
    cog_gfx_atlas atlas = rgba8_atlas(64);
    cog_gfx_sprite_desc desc = {.flags = COG_GFX_SPRITE_WRAP, .pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}};
    cog_gfx_sprite sprite =
        cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, &desc);
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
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
    cog_gfx_atlas_destroy(atlas);
}

TEST(after_its_atlas_is_destroyed_a_sprite_is_stale_and_its_info_zero) {
    EXPECT_ERROR("cog_gfx_sprite_get_info: resource 0x");
    EXPECT_ERROR("cog_gfx_atlas_get_texture: resource 0x");
    EXPECT_ERROR("cog_gfx_texture_get_state: resource 0x");
    cog_gfx_atlas atlas = rgba8_atlas(0);
    cog_gfx_texture texture = cog_gfx_atlas_get_texture(atlas);
    CHECK(texture.id != 0);
    cog_gfx_sprite sprites[2];
    for (int i = 0; i < 2; i++) {
        sprites[i] = insert(atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
        CHECK(sprites[i].id != 0);
    }
    cog_gfx_atlas_destroy(atlas);
    for (int i = 0; i < 2; i++) {
        char stale[96];
        snprintf(stale, sizeof stale, "cog_gfx_sprite_get_info: resource 0x%016llx is stale",
                 (unsigned long long)sprites[i].id);
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprites[i]);
        CHECK_EQ_STR(stale, cog_get_last_error());
        CHECK(info.atlas.id == 0 && info.size.w == 0 && info.uv.w == 0);
    }
    CHECK_EQ_UINT(0, cog_gfx_atlas_get_texture(atlas).id);
    // Its page went with it, its handle stale.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(texture));
}

TEST(every_call_ignores_handle_0_silently) {
    cog_gfx_atlas atlas = rgba8_atlas(64);
    CHECK_EQ_UINT(0, cog_gfx_atlas_create((cog_resource){}, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8}).id);
    cog_gfx_sprite into_0 =
        cog_gfx_atlas_insert((cog_resource){}, atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, nullptr);
    CHECK_EQ_UINT(0, into_0.id);
    CHECK_EQ_UINT(0, insert((cog_gfx_atlas){}, COG_BYTES(pixels_4x4), (cog_size){4, 4}).id);
    CHECK_EQ_UINT(0, cog_gfx_atlas_get_texture((cog_gfx_atlas){}).id);
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info((cog_gfx_sprite){});
    CHECK(info.atlas.id == 0 && info.size.w == 0);
    cog_gfx_atlas_destroy((cog_gfx_atlas){});
    cog_gfx_atlas_destroy(atlas);
}

#if TARGET_OS_OSX

#include "gfx/native/native.h"
#include "probe.h"

// Steps until sprite is no longer PENDING, and checks it READY.
static void step_until_ready(cog_gfx_sprite sprite) {
    while (state_of(sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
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
    cog_gfx_texture texture = cog_gfx_atlas_get_texture(in.atlas);
    CHECK(texture.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(in.atlas.id, &cog_gfx_atlas_resource));
    run_job(insert_two, &in, 1);
    cog_gfx_sprite_info info[2];
    for (int i = 0; i < 2; i++) {
        CHECK(in.sprites[i].id != 0);
        info[i] = cog_gfx_sprite_get_info(in.sprites[i]);
        CHECK_EQ_UINT(in.atlas.id, info[i].atlas.id);
        CHECK_EQ_UINT(0, info[i].layer);
        CHECK(on_whole_pixels(info[i], page_size, (cog_size){16, 16}));
    }
    CHECK(in.sprites[0].id != in.sprites[1].id);
    CHECK(info[0].uv.x != info[1].uv.x || info[0].uv.y != info[1].uv.y);
    step_until_ready(in.sprites[1]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, state_of(in.sprites[i].id, &cog_gfx_sprite_resource));
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(in.atlas.id, &cog_gfx_atlas_resource));
    CHECK_EQ_UINT(texture.id, cog_gfx_atlas_get_texture(in.atlas).id);
    cog_size size = cog_gfx_texture_get_size(texture);
    CHECK_EQ_INT((int32_t)page_size, size.w);
    CHECK_EQ_INT((int32_t)page_size, size.h);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(texture));
    cog_gfx_atlas_destroy(in.atlas);
    CHECK(cog_test_step());
}

static int body_inserting_from_a_job(void *) {
    check_inserting_from_a_job();
    return 0;
}

TEST_CHILD(inserts_from_a_job) {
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

// The GPU texture handle holds, made.
static WGPUTexture gpu_of(cog_gfx_texture texture) {
    const cog_gfx_object *object = cog_resource_object(texture.id, &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return object ? object->gpu : nullptr;
}

static void mapped(WGPUMapAsyncStatus status, WGPUStringView, void *ok, void *) {
    *(bool *)ok = status == WGPUMapAsyncStatus_Success;
}

constexpr uint32_t grown_page = 64; // RGBA8 rows of 256 bytes, as a copy into a buffer aligns them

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
    wgpuDevicePoll(device, true, nullptr);
    if (ok) memcpy(pixels, wgpuBufferGetConstMappedRange(buffer, 0, bytes), bytes);
    wgpuBufferUnmap(buffer);
    wgpuBufferRelease(buffer);
    wgpuQueueRelease(queue);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    return ok;
}

// Whether sprite i's pixels are at its place on its page, at its corners, and the padding left of it is empty.
static bool at_its_place(cog_gfx_sprite sprite, int i, cog_gfx_texture texture) {
    static unsigned char pixels[grown_page * grown_page * 4];
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
    if (!read_page(texture, info.layer, pixels)) return false;
    int32_t x = (int32_t)(info.uv.x * grown_page), y = (int32_t)(info.uv.y * grown_page);
    const unsigned char *colour = colored[i], empty[4] = {};
    int32_t points[][3] = {{x, y, 1}, {x + 15, y, 1}, {x, y + 15, 1}, {x + 15, y + 15, 1}, {x - 1, y, 0}};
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
    cog_gfx_texture texture = cog_gfx_atlas_get_texture(atlas);
    cog_gfx_sprite sprites[12];
    insert_coloured(atlas, sprites, 0, 9);
    step_until_ready(sprites[8]);
    CHECK_EQ_UINT(1, layers_made(texture));
    for (int i = 0; i < 9; i++) CHECK(at_its_place(sprites[i], i, texture));
    // Three more go on a page added: the texture grows under its handle, still the page size, the first page's
    // sprites unchanged by it.
    WGPUTexture before = gpu_of(texture);
    insert_coloured(atlas, sprites, 9, 12);
    for (int i = 9; i < 12; i++) CHECK_EQ_UINT(1, cog_gfx_sprite_get_info(sprites[i]).layer);
    step_until_ready(sprites[11]);
    CHECK_EQ_UINT(texture.id, cog_gfx_atlas_get_texture(atlas).id);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(texture));
    cog_size size = cog_gfx_texture_get_size(texture);
    CHECK_EQ_INT((int32_t)grown_page, size.w);
    CHECK_EQ_INT((int32_t)grown_page, size.h);
    CHECK(gpu_of(texture) != before);
    CHECK_EQ_UINT(2, layers_made(texture));
    for (int i = 0; i < 12; i++) CHECK(at_its_place(sprites[i], i, texture));
    cog_gfx_atlas_destroy(atlas);
    // Pages added before the texture's upload are made with it, every sprite at its place.
    atlas = rgba8_atlas(grown_page);
    texture = cog_gfx_atlas_get_texture(atlas);
    insert_coloured(atlas, sprites, 0, 12);
    step_until_ready(sprites[11]);
    CHECK_EQ_UINT(2, layers_made(texture));
    for (int i = 0; i < 12; i++) CHECK(at_its_place(sprites[i], i, texture));
    cog_gfx_atlas_destroy(atlas);
    CHECK(cog_test_step());
}

static int body_growing(void *) {
    check_growing();
    return 0;
}

TEST_CHILD(grows_by_pages) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_growing, nullptr));
}

TEST(inserting_past_the_first_pages_room_adds_a_page_under_the_same_texture_handle_keeping_the_first_pages_pixels) {
    struct test_child child;
    SPAWN(grows_by_pages, &child);
    check_child(&child);
}

// ---- sprites drawn from their layer and UV, before and after a page is added, through one texture binding

static const char pages_wgsl[] =
    "@group(0) @binding(0) var pages: texture_2d_array<f32>;\n"
    "@group(0) @binding(1) var nearest: sampler;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) layer: u32 }\n"
    "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f, @location(2) layer: f32) -> Out {\n"
    "    return Out(vec4f(position, 0, 1), uv, u32(layer));\n"
    "}\n"
    "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
    "    return textureSample(pages, nearest, in.uv, in.layer);\n"
    "}\n";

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
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (drawn.pipeline.id) {
        cog_gfx_set_pipeline(drawn.pipeline);
        cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.pages});
        cog_gfx_set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = drawn.sampler});
        for (uint32_t i = 0; i < drawn.count; i++) {
            cog_gfx_set_vertex_buffers(&drawn.quads[i], 1);
            cog_gfx_draw(0, 6, 1);
        }
    }
    cog_gfx_pass_end();
    probe_read(target);
}

// Sprite i's quad over its cell: position, its UV rectangle's corner and its layer, for each of two triangles.
static void quad_for(cog_gfx_sprite sprite, uint32_t i) {
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
    float left = -1 + (float)(i % cells_across) * 0.5f, top = 1 - (float)(i / cells_across) * (2.0f / 3);
    float right = left + 0.5f, bottom = top - 2.0f / 3;
    float u0 = info.uv.x, v0 = info.uv.y, u1 = info.uv.x + info.uv.w, v1 = info.uv.y + info.uv.h;
    float layer = (float)info.layer;
    const float vertices[] = {
        left, top, u0, v0, layer, right, top, u1, v0, layer, left, bottom, u0, v1, layer,
        right, top, u1, v0, layer, right, bottom, u1, v1, layer, left, bottom, u0, v1, layer,
    };
    drawn.quads[i] = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
}

// Inserts sprites from to to, coloured, into atlas, each given its quad and drawn from the next render.
static void insert_drawn(cog_gfx_atlas atlas, uint32_t from, uint32_t to) {
    for (uint32_t i = from; i < to; i++) {
        drawn.sprites[i] = insert(atlas, COG_BYTES(colored[i]), (cog_size){16, 16});
        quad_for(drawn.sprites[i], i);
    }
    drawn.count = to;
}

// Cell i's corners and centre, each reading sprite i's colour in BGRA order, or the magenta clear if it is not drawn.
static void cell_points(uint32_t i, bool shown, probe_point points[3]) {
    int32_t x = (int32_t)(i % cells_across) * cell, y = (int32_t)(i / cells_across) * cell;
    const unsigned char *c = colored[i];
    probe_point colour = {.bytes = {c[2], c[1], c[0], 255}}, magenta = {.bytes = {255, 0, 255, 255}};
    probe_point expected = shown ? colour : magenta;
    int32_t at[3][2] = {{x, y}, {x + cell / 2, y + cell / 2}, {x + cell - 1, y + cell - 1}};
    for (int p = 0; p < 3; p++) {
        points[p] = expected;
        points[p].x = at[p][0];
        points[p].y = at[p][1];
    }
}

// Checks every cell of the next render: the first shown drawn with their sprites' colours, the rest cleared.
static bool cells_drawn(uint32_t shown, const char *file, int line) {
    probe_point points[12 * 3];
    for (uint32_t i = 0; i < 12; i++) cell_points(i, i < shown, &points[i * 3]);
    return probe_check(points, 12 * 3, file, line);
}

static void check_drawing_pages(void) {
    fill_colours();
    // sRGB pages, sampled linear and drawn into the sRGB target, keep each byte.
    cog_gfx_atlas atlas = cog_gfx_atlas_create(
        cog_new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = grown_page});
    drawn.pages = cog_gfx_atlas_get_texture(atlas);
    drawn.sampler = cog_gfx_sampler_create(cog_new_resource_id(), &(cog_gfx_sampler_desc){
                                                                      .filter = COG_GFX_FILTER_NEAREST,
                                                                      .mip_filter = COG_GFX_FILTER_NEAREST,
                                                                      .address = COG_GFX_ADDRESS_CLAMP,
                                                                  });
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), pages_wgsl, nullptr, 0);
    drawn.pipeline = cog_gfx_pipeline_create(
        cog_new_resource_id(), &(cog_gfx_pipeline_desc){
                                   .shader = shader,
                                   .vertex = "vs",
                                   .fragment = "fs",
                                   .buffers[0] = {.stride = 20,
                                                  .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0},
                                                                 {1, COG_GFX_VERTEX_FLOAT32X2, 8},
                                                                 {2, COG_GFX_VERTEX_FLOAT32, 16}}},
                                   .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                               });
    // The nine sprites of the first page, drawn before it grows: the other cells stay clear.
    insert_drawn(atlas, 0, 9);
    while (cog_gfx_pipeline_get_state(drawn.pipeline) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_pipeline_get_state(drawn.pipeline));
    if (!cells_drawn(9, __FILE__, __LINE__)) return;
    // Three more, inserted between two renders onto a page added, draw from it in the very next render, through the
    // same binding of the same texture handle; the first page's sprites are unchanged by the growth.
    insert_drawn(atlas, 9, 12);
    for (uint32_t i = 0; i < 12; i++) CHECK_EQ_UINT(i < 9 ? 0 : 1, cog_gfx_sprite_get_info(drawn.sprites[i]).layer);
    uint32_t renders = drawn.renders;
    if (!cells_drawn(12, __FILE__, __LINE__)) return;
    CHECK_EQ_UINT(renders + 1, drawn.renders);
    CHECK_EQ_UINT(drawn.pages.id, cog_gfx_atlas_get_texture(atlas).id);
    CHECK_EQ_UINT(2, layers_made(drawn.pages));
    drawn.pipeline = (cog_gfx_pipeline){};
    cog_gfx_atlas_destroy(atlas);
    CHECK(cog_test_step());
}

static int body_drawing_pages(void *) {
    check_drawing_pages();
    return 0;
}

TEST_CHILD(draws_sprites_from_their_pages) {
    cog_on_render(render_sprites, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {32, 24}}, body_drawing_pages, nullptr));
}

TEST(each_sprite_draws_from_its_layer_and_uv_before_and_after_a_page_is_added_and_new_ones_in_the_next_render) {
    struct test_child child;
    SPAWN(draws_sprites_from_their_pages, &child);
    check_child(&child);
}

// ---- managed and unmanaged sprites

static const char sprites_id[] = "gen/sprites";
static cog_gfx_atlas shared_atlas;

static void load_sprite(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_atlas_insert(res, shared_atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4}, nullptr);
}

static void check_managed_and_unmanaged(void) {
    shared_atlas = rgba8_atlas(64);
    cog_gfx_sprite unmanaged = insert(shared_atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
    cog_gfx_sprite managed = cog_gfx_sprite_get(sprites_id);
    CHECK_EQ_UINT(cog_resource_id(sprites_id).id, managed.id);
    while (cog_get_resource_state(sprites_id) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(sprites_id));
    CHECK_EQ_UINT(managed.id, cog_gfx_sprite_get(sprites_id).id);
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(managed);
    CHECK_EQ_UINT(shared_atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    // Unloading the id destroys its sprite, and keeps its handle, which reads nothing, silently.
    const char *ids[] = {sprites_id};
    cog_resources_unload(ids, 1);
    info = cog_gfx_sprite_get_info(managed);
    CHECK(info.atlas.id == 0 && info.size.w == 0);
    CHECK_EQ_UINT(managed.id, cog_resource_id(sprites_id).id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(managed.id, &cog_gfx_sprite_resource));
    // The unmanaged one survives it.
    CHECK(cog_test_step());
    info = cog_gfx_sprite_get_info(unmanaged);
    CHECK_EQ_UINT(shared_atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(unmanaged.id, &cog_gfx_sprite_resource));
    cog_gfx_atlas_destroy(shared_atlas);
    CHECK(cog_test_step());
}

static int body_managed_and_unmanaged(void *) {
    check_managed_and_unmanaged();
    return 0;
}

TEST_CHILD(inserts_managed_and_unmanaged_sprites) {
    cog_on_resource_request(sprites_id, false, load_sprite, nullptr);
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
    cog_mutex_lock(&held_read.lock);
    held_read.asked = true;
    held_read.request = request;
    cog_mutex_unlock(&held_read.lock);
}

static void answer_none(void *, cog_fs_request request, const char *) {
    cog_fs_complete(request, COG_FS_NOT_FOUND);
}

static bool read_asked(void) {
    cog_mutex_lock(&held_read.lock);
    bool asked = held_read.asked;
    cog_mutex_unlock(&held_read.lock);
    return asked;
}

static const char held_atlas[] = "held/page.atlas";

static void load_atlas(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_atlas_create(res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
}

static void check_waiting_for_the_atlas(void) {
    cog_fs fs = cog_fs_create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    cog_fs_mount_read_only(fs, "held", 10);
    cog_gfx_atlas atlas = cog_gfx_atlas_get(held_atlas);
    cog_gfx_sprite sprite = insert(atlas, COG_BYTES(pixels_4x4), (cog_size){4, 4});
    CHECK(sprite.id != 0);
    // While the atlas's file is held, its id loads and the sprite waits, unplaced.
    while (!read_asked()) CHECK(cog_test_step());
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_get_resource_state(held_atlas));
    cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
    CHECK_EQ_UINT(atlas.id, info.atlas.id);
    CHECK_EQ_INT(4, info.size.w);
    CHECK_EQ_FLOAT(0, info.uv.w, 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(sprite.id, &cog_gfx_sprite_resource));
    // Once the file comes, the atlas exists, and the sprite is placed on it and uploaded.
    cog_fs_complete_read(held_read.request, COG_FS_OK, (cog_bytes){"atlas", 5});
    step_until_ready(sprite);
    info = cog_gfx_sprite_get_info(sprite);
    CHECK(on_whole_pixels(info, 64, (cog_size){4, 4}));
    while (cog_get_resource_state(held_atlas) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(held_atlas));
}

static int body_waiting_for_the_atlas(void *) {
    check_waiting_for_the_atlas();
    return 0;
}

TEST_CHILD(inserts_into_an_atlas_still_loading) {
    cog_on_resource_request("held/*.atlas", true, load_atlas, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_waiting_for_the_atlas, nullptr));
}

TEST(a_sprite_inserted_into_an_atlas_whose_id_still_loads_is_placed_once_the_atlas_exists_with_no_error) {
    struct test_child child;
    SPAWN(inserts_into_an_atlas_still_loading, &child);
    check_child(&child);
}

#endif
