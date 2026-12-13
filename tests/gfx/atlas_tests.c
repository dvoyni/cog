// Atlases of one page and sprites inserted from raw pixels: the packer through gfx's private header, creates and
// inserts refused with why, an atlas's texture, sprites placed from a job and uploaded, sprites made stale by their
// atlas's destroy, sprites as managed and unmanaged resources, and a sprite waiting for an atlas whose id still loads
// (api.md, Atlases; architecture.md, Graphics, Atlases and Resources). Engine tests run in a child each.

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
    EXPECT_ERROR("cog_gfx_atlas_insert: no room is left on the atlas's page");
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
    // Nine 16×16 sprites in cells of 18 fill a 64-pixel page, three shelves of three; the tenth finds no room.
    for (int i = 0; i < 9; i++)
        CHECK(insert(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16}).id);
    check_insert_refused(atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16},
                         "cog_gfx_atlas_insert: no room is left on the atlas's page");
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
    while (state_of(in.sprites[1].id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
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
    while (state_of(sprite.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(sprite.id, &cog_gfx_sprite_resource));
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
