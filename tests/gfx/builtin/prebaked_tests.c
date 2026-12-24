// Prebaked atlases and their regions (api.md, Atlases; architecture.md, Graphics, Atlases, Resources and Errors): what
// each call refuses, on the atlas of the other kind too; then, each in a child stepping an offscreen cog_test_run,
// regions added before the image has decoded, after, and from jobs, PENDING with size 0 until then, then READY at their
// rectangles; a rectangle that leaves the image, and an image that does not decode, of an id's and of none; the image's
// format and mips; regions and atlases destroyed; an atlas whose id still loads; and a device loss, an id's atlas loaded
// again and the game's own created again into its handle, keeping every handle and rectangle, or failing where they are
// no longer the same. What they draw is scene's prebaked_tests.c's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "allocations.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/resources.h"
#include "gfx/served.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- what the tests share

static cog_gfx_atlas create(cog_bytes file) {
    return gfx_api->atlas_create_image(core_api->new_resource_id(), file, nullptr);
}

static cog_gfx_sprite add(cog_gfx_atlas atlas, float x, float y, float w, float h) {
    return gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, (cog_rect){x, y, w, h}, nullptr);
}

static cog_gfx_atlas packed_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
}

static bool is_ready(cog_gfx_sprite sprite) {
    return gfx_api->sprite_get_state(sprite) == COG_RESOURCE_READY;
}

static bool has_size(cog_gfx_sprite sprite, int32_t w, int32_t h) {
    cog_size size = gfx_api->sprite_get_info(sprite).size;
    return size.w == w && size.h == h;
}

static bool has_uv(cog_gfx_sprite sprite, float x, float y, float w, float h) {
    cog_rect uv = gfx_api->sprite_get_info(sprite).uv;
    return uv.x == x && uv.y == y && uv.w == w && uv.h == h;
}

static void settle(cog_gfx_sprite sprite) {
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
}

static void settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
}

static void hold_images(bool held) {
    __atomic_store_n(&cog_gfx_image_decodes_held, held, __ATOMIC_RELEASE);
}

// The errors heard in place of being written, from any thread.
static struct {
    cog_mutex lock;
    int count;
    char messages[16][256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR) return;
    core_api->mutex_lock(&heard.lock);
    if (heard.count < 16) snprintf(heard.messages[heard.count], sizeof heard.messages[0], "%s", message);
    heard.count++;
    core_api->mutex_unlock(&heard.lock);
}

// How many of the errors heard name text.
static int heard_times(const char *text) {
    int times = 0;
    core_api->mutex_lock(&heard.lock);
    for (int i = 0; i < heard.count && i < 16; i++) times += strstr(heard.messages[i], text) != nullptr;
    core_api->mutex_unlock(&heard.lock);
    return times;
}

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

static void run(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

// A child running body on the builtins, and the test spawning it.
#define RUNS(child_name, body, test_name)                                                                              \
    BODY(body)                                                                                                         \
    TEST_CHILD(child_name) {                                                                                           \
        cog_plugin_register_builtins();                                                                                \
        test_get_apis();                                                                                               \
        run(body_##body);                                                                                              \
    }                                                                                                                  \
    TEST(test_name) {                                                                                                  \
        struct test_child child;                                                                                       \
        SPAWN(child_name, &child);                                                                                     \
        check_child(&child);                                                                                           \
    }

// ---- refused at the call

TEST(a_prebaked_atlas_of_no_file_or_an_unknown_filter_returns_0_and_handle_0_is_silent) {
    EXPECT_ERROR("gfx_api->atlas_create_image: file is empty");
    EXPECT_ERROR("gfx_api->atlas_create_image: desc->filter is no cog_gfx_filter");
    CHECK_EQ_UINT(0, create((cog_bytes){rgba_png, 0}).id);
    CHECK_EQ_UINT(0, gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png),
                                                 &(cog_gfx_atlas_image_desc){.filter = COG_GFX_FILTER_NEAREST + 1})
                         .id);
    CHECK_EQ_STR("gfx_api->atlas_create_image: desc->filter is no cog_gfx_filter", core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->atlas_create_image((cog_resource){}, COG_BYTES(rgba_png), nullptr).id);
    CHECK_EQ_UINT(0, add((cog_gfx_atlas){}, 0, 0, 1, 1).id);
}

TEST(a_region_of_parts_of_pixels_of_no_pixels_or_of_a_wrong_desc_returns_0_with_why) {
    EXPECT_ERROR("gfx_api->atlas_add_region: rect {0.5, 0, 2, 2} is not whole pixels, of at least 1 a side");
    EXPECT_ERROR("gfx_api->atlas_add_region: rect {0, 0, 2, 0} is not whole pixels, of at least 1 a side");
    EXPECT_ERROR("gfx_api->atlas_add_region: rect {0, nan, 2, 2} is not whole pixels, of at least 1 a side");
    EXPECT_ERROR("gfx_api->atlas_add_region: desc->flags 0x4 has flags no COG_GFX_SPRITE_* names");
    EXPECT_ERROR("gfx_api->atlas_add_region: desc->size {3, 0}: only one side is 0");
    cog_gfx_atlas atlas = create(COG_BYTES(rgba_png));
    CHECK_EQ_UINT(0, add(atlas, 0.5f, 0, 2, 2).id);
    CHECK_EQ_UINT(0, add(atlas, 0, 0, 2, 0).id);
    CHECK_EQ_UINT(0, add(atlas, 0, fabsf(NAN), 2, 2).id);
    const cog_rect rect = {0, 0, 2, 2};
    CHECK_EQ_UINT(0, gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, rect,
                                               &(cog_gfx_sprite_desc){.flags = 4}).id);
    CHECK_EQ_UINT(0, gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, rect,
                                               &(cog_gfx_sprite_desc){.size = {3, 0}}).id);
    gfx_api->atlas_destroy(atlas);
}

static void *keep_pixels(void *, const uint8_t *, cog_size, cog_size *) {
    return nullptr;
}

static const uint8_t four_pixels[2 * 2 * 4];

TEST(what_writes_pixels_is_refused_by_a_prebaked_atlas_and_a_region_by_one_cog_packs_naming_the_call) {
#define PREBAKED ": the atlas is prebaked, its pixels never change: gfx_api->atlas_add_region adds its sprites"
    static const char update[] =
        "gfx_api->sprite_update: the sprite is a region of a prebaked atlas, whose pixels never change";
    static const char region[] = "gfx_api->atlas_add_region: the atlas is one cog packs, not prebaked: only one of "
                                 "gfx_api->atlas_create_image has regions";
    EXPECT_ERROR("gfx_api->atlas_insert" PREBAKED);
    EXPECT_ERROR("gfx_api->atlas_insert_image" PREBAKED);
    EXPECT_ERROR("gfx_api->atlas_insert_image_transformed" PREBAKED);
    EXPECT_ERROR(update);
    EXPECT_ERROR(region);
    cog_gfx_atlas atlas = create(COG_BYTES(rgba_png)), packed = packed_atlas();
    CHECK_EQ_UINT(0, gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(four_pixels), (cog_size){2, 2},
                                           nullptr).id);
    CHECK_EQ_STR("gfx_api->atlas_insert" PREBAKED, core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png), nullptr).id);
    CHECK_EQ_STR("gfx_api->atlas_insert_image" PREBAKED, core_api->get_last_error());
    CHECK_EQ_UINT(0, gfx_api->atlas_insert_image_transformed(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png),
                                                             keep_pixels, nullptr, nullptr).id);
    CHECK_EQ_STR("gfx_api->atlas_insert_image_transformed" PREBAKED, core_api->get_last_error());
    gfx_api->sprite_update(add(atlas, 0, 0, 2, 2), COG_BYTES(four_pixels));
    CHECK_EQ_STR(update, core_api->get_last_error());
    CHECK_EQ_UINT(0, add(packed, 0, 0, 2, 2).id);
    CHECK_EQ_STR(region, core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
    gfx_api->atlas_destroy(packed);
}

// ---- added before the image has decoded, after, and from jobs

typedef struct job_regions {
    cog_gfx_atlas atlas;
    cog_gfx_sprite sprites[16];
} job_regions;

static bool add_one(void *payload, uint32_t index) {
    job_regions *r = payload;
    r->sprites[index] = add(r->atlas, (float)index, (float)(15 - index), 1, 1);
    return true;
}

static void adding_regions(void) {
    hold_images(true);
    cog_gfx_atlas atlas = create(COG_BYTES(quadrants_jpg));
    cog_gfx_sprite before = add(atlas, 4, 2, 8, 6);
    cog_gfx_sprite designed = gfx_api->atlas_add_region(
        core_api->new_resource_id(), atlas, (cog_rect){0, 0, 16, 16},
        &(cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP, .pivot = {0, -0.5f}, .nine_slice = {1, 2, 3, 4}, .size = {31, 33}});
    static job_regions jobs[2];
    jobs[0].atlas = jobs[1].atlas = atlas;
    run_job(add_one, &jobs[0], 16);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(before));
    CHECK_EQ_UINT(atlas.id, gfx_api->sprite_get_info(before).atlas.id);
    CHECK(has_size(before, 0, 0) && has_uv(before, 0, 0, 0, 0));
    CHECK_EQ_INT(0, gfx_api->sprite_get_info(before).desc.size.w);
    CHECK_EQ_INT(31, gfx_api->sprite_get_info(designed).desc.size.w);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(atlas.id, &cog_gfx_atlas_resource));

    hold_images(false);
    settle(before);
    CHECK(is_ready(before) && has_size(before, 8, 6) && has_uv(before, 0.25f, 0.125f, 0.5f, 0.375f));
    CHECK_EQ_UINT(0, gfx_api->sprite_get_info(before).layer);
    CHECK_EQ_INT(8, gfx_api->sprite_get_info(before).desc.size.w);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(designed);
    CHECK(is_ready(designed) && has_size(designed, 16, 16) && has_uv(designed, 0, 0, 1, 1));
    CHECK(info.desc.size.w == 31 && info.desc.size.h == 33 && info.desc.pivot.y == -0.5f);
    CHECK(info.desc.nine_slice.left == 1 && info.desc.nine_slice.bottom == 4);
    CHECK_EQ_UINT(COG_GFX_SPRITE_WRAP, info.desc.flags);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(atlas.id, &cog_gfx_atlas_resource));

    // Added since, they are ready at once.
    cog_gfx_sprite after = add(atlas, 8, 8, 8, 8);
    CHECK(is_ready(after) && has_size(after, 8, 8) && has_uv(after, 0.5f, 0.5f, 0.5f, 0.5f));
    run_job(add_one, &jobs[1], 16);
    for (int i = 0; i < 32; i++) {
        cog_gfx_sprite sprite = jobs[i / 16].sprites[i % 16];
        CHECK(is_ready(sprite) && has_uv(sprite, (float)(i % 16) / 16, (float)(15 - i % 16) / 16, 1.0f / 16, 1.0f / 16));
    }

    // One destroyed is stale, and the others stay as they were.
    gfx_api->sprite_destroy(before);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(is_ready(after) && is_ready(designed) && is_ready(jobs[0].sprites[3]));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(gfx_api->atlas_get_texture(atlas)));
    CHECK_EQ_STR("", core_api->get_last_error());
}

RUNS(adds_regions, adding_regions,
     regions_added_before_the_image_decodes_after_and_from_jobs_read_pending_with_size_0_then_ready_at_their_rects)

// Regions added by a job while the image decodes and is uploaded, whichever comes first for each.
static void adding_while_decoding(void) {
    static job_regions regions[8];
    for (int i = 0; i < 8; i++) {
        hold_images(true);
        regions[i].atlas = create(COG_BYTES(quadrants_jpg));
        cog_job job = core_api->job_run(add_one, &regions[i], 16, COG_JOB_BACKGROUND);
        hold_images(false);
        while (!core_api->job_is_done(job)) CHECK(platform_api->test_step());
        core_api->job_release(job);
        for (int r = 0; r < 16; r++) {
            settle(regions[i].sprites[r]);
            CHECK(is_ready(regions[i].sprites[r]));
            CHECK(has_uv(regions[i].sprites[r], (float)r / 16, (float)(15 - r) / 16, 1.0f / 16, 1.0f / 16));
        }
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

RUNS(adds_while_decoding, adding_while_decoding, regions_added_by_a_job_while_a_prebaked_atlas_decodes_are_all_ready)

// ---- failing: a rectangle that leaves the image, and an image that does not decode

static void load_bad_sheet(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, COG_BYTES(rgba_png), nullptr);
    gfx_api->atlas_add_region(core_api->resource_id("bad/rect#outside"), atlas, (cog_rect){0, 0, 5, 1}, nullptr);
}

static void load_bad_image(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, (cog_bytes){rgba_png, 60}, nullptr);
    gfx_api->atlas_add_region(core_api->resource_id("bad/image#a"), atlas, (cog_rect){0, 0, 1, 1}, nullptr);
}

static void failing_regions(void) {
    core_api->on_log(hear, nullptr);
    hold_images(true);
    cog_gfx_atlas atlas = create(COG_BYTES(rgba_png));
    cog_gfx_sprite inside = add(atlas, 1, 1, 3, 3), outside[] = {add(atlas, 1, 0, 4, 1), add(atlas, 0, -1, 1, 1),
                                                                 add(atlas, 1e10f, 0, 1, 1), {}};
    hold_images(false);
    settle(inside);
    outside[3] = add(atlas, 0, 2, 1, 3);
    CHECK(is_ready(inside));
    for (int i = 0; i < 4; i++) CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(outside[i]));
    CHECK_EQ_INT(4, heard.count);
    CHECK_EQ_INT(1, heard_times("rect {1, 0, 4, 1} leaves the image of {4, 4}"));
    CHECK_EQ_INT(1, heard_times("rect {0, 2, 1, 3} leaves the image of {4, 4}"));
    // Each destroyed with its atlas, failed or not.
    gfx_api->atlas_destroy(atlas);

    // An image that does not decode fails its atlas and every region of it, added before or after.
    heard.count = 0;
    cog_gfx_atlas cut = create((cog_bytes){rgba_png, 60});
    cog_gfx_sprite first = add(cut, 0, 0, 1, 1);
    settle(first);
    cog_gfx_sprite second = add(cut, 0, 0, 1, 1);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(first));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(second));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(cut.id, &cog_gfx_atlas_resource));
    while (gfx_api->texture_get_state(gfx_api->atlas_get_texture(cut)) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    char name[40];
    snprintf(name, sizeof name, "atlas 0x%016" PRIx64 ": ", cut.id);
    CHECK_EQ_INT(3, heard_times(name)); // its own failure, and each region's naming it
    snprintf(name, sizeof name, "sprite 0x%016" PRIx64 ": ", first.id);
    CHECK_EQ_INT(1, heard_times(name));
    snprintf(name, sizeof name, "sprite 0x%016" PRIx64 ": ", second.id);
    CHECK_EQ_INT(1, heard_times(name));

    // An id's: the id fails, logged once, and an unmanaged region of its atlas reads FAILED.
    heard.count = 0;
    cog_plugin_register_loader("bad/rect", false, load_bad_sheet, nullptr);
    cog_plugin_register_loader("bad/image", false, load_bad_image, nullptr);
    const char *ids[] = {"bad/rect", "bad/image"};
    core_api->resources_load(ids, 1);
    settle_id(ids[0]);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(ids[0]));
    CHECK_EQ_INT(1, heard_times("\"bad/rect#outside\": sprite: into atlas \"bad/rect\": rect {0, 0, 5, 1} leaves"));
    CHECK_EQ_INT(1, heard.count);
    hold_images(true);
    core_api->resources_load(&ids[1], 1);
    cog_gfx_atlas managed = {core_api->resource_id(ids[1]).id};
    while (state_of(core_api->resource_id("bad/image#a").id, &cog_gfx_sprite_resource) != COG_RESOURCE_PENDING ||
           !gfx_api->atlas_get_texture(managed).id)
        CHECK(platform_api->test_step());
    cog_gfx_sprite unmanaged = add(managed, 0, 0, 1, 1);
    hold_images(false);
    settle(unmanaged);
    settle_id(ids[1]);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(ids[1]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(unmanaged));
    CHECK_EQ_INT(1, heard_times("\"bad/image\": atlas: "));
    CHECK_EQ_INT(1, heard_times("into atlas \"bad/image\": "));
    CHECK_EQ_INT(3, heard.count);
    core_api->on_log(nullptr, nullptr);
}

RUNS(fails_regions, failing_regions,
     a_rect_that_leaves_the_image_and_an_image_that_does_not_decode_fail_the_sprite_and_its_id_logged_naming_the_atlas)

// ---- the image's format and mips

static const cog_gfx_texture_shape *shape_of(cog_gfx_atlas atlas) {
    const cog_gfx_object *texture = core_api->resource_object(gfx_api->atlas_get_texture(atlas).id,
                                                              &cog_gfx_texture_resource, "test", nullptr, nullptr);
    return &texture->texture;
}

static void making_mips(void) {
    static const struct {
        cog_gfx_atlas_image_desc desc;
        cog_gfx_format format;
        uint32_t mips;
    } cases[] = {
        {{}, COG_GFX_FORMAT_RGBA8_SRGB, 1},
        {{.mips = 1, .linear = true}, COG_GFX_FORMAT_RGBA8, 1},
        {{.mips = 3}, COG_GFX_FORMAT_RGBA8_SRGB, 3},
        {{.mips = COG_GFX_ALL_MIPS}, COG_GFX_FORMAT_RGBA8_SRGB, 5},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_gfx_atlas atlas =
            gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_jpg), &cases[i].desc);
        cog_gfx_sprite sprite = add(atlas, 0, 0, 8, 8);
        settle(sprite);
        CHECK(is_ready(sprite));
        const cog_gfx_texture_shape *shape = shape_of(atlas);
        CHECK_EQ_INT(cases[i].format, shape->format);
        CHECK_EQ_UINT(cases[i].mips, shape->mips);
        CHECK_EQ_INT(COG_GFX_TEXTURE_2D_ARRAY, shape->type);
        CHECK_EQ_UINT(1, shape->layers);
        gfx_api->atlas_destroy(atlas);
    }
    CHECK_EQ_STR("", core_api->get_last_error());
    core_api->on_log(hear, nullptr);
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(quadrants_jpg),
                                                      &(cog_gfx_atlas_image_desc){.mips = 6});
    cog_gfx_sprite sprite = add(atlas, 0, 0, 8, 8);
    settle(sprite);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(sprite));
    CHECK(heard_times("mips is 6, more than the 5 of a full chain of its {16, 16} image") >= 2);
    core_api->on_log(nullptr, nullptr);
}

RUNS(makes_mips, making_mips, a_prebaked_atlas_has_the_format_and_the_mips_its_desc_asks_for_and_fails_for_more_than_its_image_has)

// ---- destroyed, leaving nothing behind

// Makes a prebaked atlas and regions, destroyed while its image waits to be decoded, or once it is ready.
static void use_a_prebaked_atlas(bool decoded) {
    hold_images(!decoded);
    cog_gfx_atlas atlas = create(COG_BYTES(rgba_png));
    cog_gfx_sprite sprites[] = {add(atlas, 0, 0, 1, 1), add(atlas, 1, 1, 1, 1)};
    if (decoded) settle(sprites[0]);
    gfx_api->sprite_destroy(sprites[0]);
    cog_gfx_texture texture = gfx_api->atlas_get_texture(atlas);
    gfx_api->atlas_destroy(atlas);
    // Its other region and its texture went with it.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(sprites[1].id, &cog_gfx_sprite_resource));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(texture.id, &cog_gfx_texture_resource));
    hold_images(false);
}

static void letting_go(void) {
    // Each use of a stale handle is logged.
    core_api->on_log(hear, nullptr);
    for (int i = 0; i < 4; i++) {
        use_a_prebaked_atlas(true);
        for (int step = 0; step < 4; step++) CHECK(platform_api->test_step());
    }
    int64_t live = test_allocations_count_live();
    for (int i = 0; i < 4; i++) use_a_prebaked_atlas(true);
    while (test_allocations_count_live() > live) CHECK(platform_api->test_step());
    // Destroyed first, its image is let go of once a job has decoded it, some steps on.
    for (int i = 0; i < 4; i++) use_a_prebaked_atlas(false);
    while (test_allocations_count_live() > live) CHECK(platform_api->test_step());
    core_api->on_log(nullptr, nullptr);
}

BODY(letting_go)

TEST_CHILD(lets_go) {
    cog_plugin_register_builtins();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
    run(body_letting_go);
}

TEST(a_prebaked_atlas_destroyed_while_decoding_or_after_takes_its_regions_and_texture_and_leaves_nothing_behind) {
    struct test_child child;
    SPAWN(lets_go, &child);
    check_child(&child);
}

// ---- an atlas whose id still loads

// Creates its atlas, prebaked, or for "late/packed" one cog packs.
static void load_late(void *, cog_resource res, const char *id, cog_bytes, bool) {
    if (!strcmp(id, "late/packed"))
        gfx_api->atlas_create(res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    else
        gfx_api->atlas_create_image(res, COG_BYTES(rgba_png), nullptr);
}

static void waiting_for_an_id(void) {
    serve(FILES({"late/packed", "x"}, {"late/sheet", "x"}), true);
    cog_plugin_register_loader("late/*", true, load_late, nullptr);
    core_api->on_log(hear, nullptr);
    cog_gfx_atlas sheet = gfx_api->atlas_get("late/sheet"), packed = gfx_api->atlas_get("late/packed");
    cog_gfx_sprite region = add(sheet, 1, 0, 2, 4), outside = add(sheet, 3, 0, 2, 1), refused = add(packed, 0, 0, 1, 1);
    cog_gfx_sprite pixels = gfx_api->atlas_insert(core_api->new_resource_id(), sheet, COG_BYTES(four_pixels),
                                                  (cog_size){2, 2}, nullptr);
    while (held_count() < 2) CHECK(platform_api->test_step());
    CHECK(region.id && outside.id && refused.id && pixels.id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(region));
    CHECK_EQ_INT(0, heard.count);
    answer_held();
    settle(region);
    settle(outside);
    settle(refused);
    settle(pixels);
    CHECK(is_ready(region) && has_size(region, 2, 4) && has_uv(region, 0.25f, 0, 0.5f, 1));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(outside));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(refused));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(pixels));
    CHECK_EQ_INT(1, heard_times("into atlas \"late/sheet\": rect {3, 0, 2, 1} leaves the image of {4, 4}"));
    CHECK_EQ_INT(1, heard_times("into atlas \"late/packed\": the atlas is one cog packs, not prebaked"));
    CHECK_EQ_INT(1, heard_times("into atlas \"late/sheet\": the atlas is prebaked, its pixels never change"));
    CHECK_EQ_INT(3, heard.count);
    core_api->on_log(nullptr, nullptr);
}

RUNS(waits_for_an_id, waiting_for_an_id,
     a_region_of_an_atlas_whose_id_still_loads_waits_for_it_and_fails_where_cog_packs_it_as_pixels_do_where_it_is_prebaked)

// ---- a device loss

// What the sheet's loader makes it of, and how often it ran: the file, and its region's rectangle.
static cog_bytes sheet_file = {quadrants_jpg, sizeof quadrants_jpg};
static cog_rect sheet_rect = {8, 0, 8, 8};
static uint32_t sheet_loads; // atomically
static bool sheet_of_pixels; // inserts pixels in its region's place, in an atlas of its own

static void load_sheet(void *, cog_resource res, const char *, cog_bytes, bool) {
    __atomic_add_fetch(&sheet_loads, 1, __ATOMIC_ACQ_REL);
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, sheet_file, &(cog_gfx_atlas_image_desc){.mips = 2});
    cog_resource green = core_api->resource_id("sheet#green");
    if (sheet_of_pixels)
        gfx_api->atlas_insert(green, gfx_api->atlas_create(core_api->resource_id("sheet#packed"), &(cog_gfx_atlas_desc){
                                                               .format = COG_GFX_FORMAT_RGBA8, .page_size = 64}),
                              COG_BYTES(four_pixels), (cog_size){2, 2}, nullptr);
    else
        gfx_api->atlas_add_region(green, atlas, sheet_rect, nullptr);
}

// A region of the sheet under an id of its own.
static void load_apart(void *, cog_resource res, const char *, cog_bytes, bool) {
    gfx_api->atlas_add_region(res, gfx_api->atlas_get("sheet"), (cog_rect){0, 8, 8, 8}, nullptr);
}

// Loses the device at the next step, and steps until the loss has been taken, as atlas_loss_tests.c's does.
static void lose(void) {
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device()) CHECK(platform_api->test_step());
}

static const char *const sheet_ids[] = {"sheet", "apart"};

static void load_sheets(void) {
    cog_plugin_register_loader("sheet", false, load_sheet, nullptr);
    cog_plugin_register_loader("apart", false, load_apart, nullptr);
    core_api->resources_load(sheet_ids, 2);
    settle_id("sheet");
    settle_id("apart");
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("sheet"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("apart"));
}

static void keeping_regions(void) {
    load_sheets();
    cog_gfx_atlas sheet = {core_api->resource_id("sheet").id}, own = create(COG_BYTES(quadrants_jpg));
    enum { ADDED = 4 };
    cog_gfx_sprite sprites[ADDED + 1] = {{core_api->resource_id("sheet#green").id},
                                         {core_api->resource_id("apart").id},
                                         add(sheet, 0, 0, 16, 16),
                                         add(own, 8, 8, 8, 8)};
    settle(sprites[3]);
    const cog_gfx_texture textures[] = {gfx_api->atlas_get_texture(sheet), gfx_api->atlas_get_texture(own)};
    cog_gfx_sprite_info infos[ADDED];
    for (int i = 0; i < ADDED; i++) {
        CHECK(is_ready(sprites[i]));
        infos[i] = gfx_api->sprite_get_info(sprites[i]);
    }
    // Twice, the second loss finding everything as the first did.
    for (uint32_t loss = 1; loss <= 2; loss++) {
        hold_images(true);
        lose();
        for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
        // The sheet's id is loaded again, and the game's own atlas waits for it; every rectangle stays.
        while (__atomic_load_n(&sheet_loads, __ATOMIC_ACQUIRE) < loss + 1) CHECK(platform_api->test_step());
        for (int i = 0; i < ADDED; i++) {
            CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[i]));
            cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
            CHECK(!memcmp(&infos[i], &info, sizeof info));
        }
        CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(own.id, &cog_gfx_atlas_resource));
        // Their textures are there, empty, as a packed atlas's are.
        for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(textures[i]));
        // One added meanwhile is laid out at once, and ready with the others.
        sprites[ADDED] = add(own, 0, 0, 8, 4);
        CHECK(has_size(sprites[ADDED], 8, 4));
        CHECK_EQ_UINT(own.id, gfx_api->atlas_create_image((cog_resource){own.id}, COG_BYTES(quadrants_jpg), nullptr).id);
        hold_images(false);
        for (int i = 0; i <= ADDED; i++) settle(sprites[i]);
        settle_id("sheet");
        settle_id("apart");
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("sheet"));
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("apart"));
        for (int i = 0; i < ADDED; i++) {
            CHECK(is_ready(sprites[i]));
            cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
            CHECK(!memcmp(&infos[i], &info, sizeof info));
        }
        CHECK(is_ready(sprites[ADDED]));
        CHECK_EQ_UINT(textures[0].id, gfx_api->atlas_get_texture(sheet).id);
        CHECK_EQ_UINT(textures[1].id, gfx_api->atlas_get_texture(own).id);
        for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(textures[i]));
        CHECK_EQ_UINT(2, shape_of(sheet)->mips);
        CHECK_EQ_UINT(loss + 1, sheet_loads);
    }
    CHECK_EQ_STR("", core_api->get_last_error());
    // Not lost, it is not created again.
    core_api->on_log(hear, nullptr);
    CHECK_EQ_UINT(0, gfx_api->atlas_create_image((cog_resource){own.id}, COG_BYTES(quadrants_jpg), nullptr).id);
    CHECK_EQ_INT(1, heard_times("holds a atlas already"));
    CHECK(is_ready(sprites[3]));
    core_api->on_log(nullptr, nullptr);
}

RUNS(keeps_regions, keeping_regions,
     after_a_loss_an_ids_prebaked_atlas_is_loaded_again_and_the_games_own_created_again_into_its_handle_with_every_region)

static void losing_while_decoding(void) {
    hold_images(true);
    cog_gfx_atlas atlas = create(COG_BYTES(quadrants_jpg));
    cog_gfx_sprite sprite = add(atlas, 8, 0, 8, 8);
    CHECK(platform_api->test_step());
    lose();
    hold_images(false);
    // Nothing was lost: its image goes to the new device as it decodes.
    settle(sprite);
    CHECK(is_ready(sprite) && has_size(sprite, 8, 8));
    CHECK_EQ_STR("", core_api->get_last_error());
}

RUNS(loses_while_decoding, losing_while_decoding, a_prebaked_atlas_still_decoding_at_a_loss_is_ready_once_decoded)

static void failing_changed_sheets(void) {
    load_sheets();
    core_api->on_log(hear, nullptr);
    // Another rectangle for its region, then, loaded anew, an image of another size.
    sheet_rect.w = 4;
    lose();
    settle_id("sheet");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("sheet"));
    CHECK_EQ_INT(1, heard_times("\"sheet#green\": sprite: into atlas \"sheet\": its reload added a region of another rect"));
    settle_id("apart");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("apart"));
    core_api->resources_unload(sheet_ids, 2);
    // The one the other id's region holds, as its dependency, has gone with it.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("sheet"));
    load_sheets();
    heard.count = 0;
    sheet_file = COG_BYTES(rgba_png);
    lose();
    settle_id("sheet");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("sheet"));
    CHECK_EQ_INT(1, heard_times("\"sheet\": atlas: its reload's image is {4, 4}, not the {16, 16} it had"));
    settle_id("apart");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("apart"));

    // Pixels where its region was.
    core_api->resources_unload(sheet_ids, 2);
    sheet_file = COG_BYTES(quadrants_jpg);
    load_sheets();
    heard.count = 0;
    sheet_of_pixels = true;
    lose();
    settle_id("sheet");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("sheet"));
    CHECK_EQ_INT(1, heard_times("\"sheet#green\": sprite: its reload inserted pixels where its region"));

    // The game's own, created again of an image of another size, and of one that does not decode.
    const cog_bytes files[] = {COG_BYTES(rgba_png), {quadrants_jpg, 40}};
    for (int i = 0; i < 2; i++) {
        cog_gfx_atlas own = create(COG_BYTES(quadrants_jpg));
        cog_gfx_sprite sprite = add(own, 0, 0, 8, 8);
        settle(sprite);
        lose();
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprite));
        heard.count = 0;
        CHECK_EQ_UINT(own.id, gfx_api->atlas_create_image((cog_resource){own.id}, files[i], nullptr).id);
        settle(sprite);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(sprite));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, state_of(own.id, &cog_gfx_atlas_resource));
        if (!i) CHECK_EQ_INT(2, heard_times("its reload's image is {4, 4}, not the {16, 16} it had"));
        gfx_api->atlas_destroy(own);
    }
    core_api->on_log(nullptr, nullptr);
}

RUNS(fails_changed_sheets, failing_changed_sheets,
     a_reload_after_a_loss_that_gives_another_rect_or_an_image_of_another_size_fails_the_id)
