// Atlas sprites from images, their states, updates and freed space (api.md, Atlases; architecture.md, Graphics,
// Atlases, Resources and Errors): the packer giving cells back and merging freed neighbours, through gfx's private
// header; inserts, updates and destroys refused at the call, and a destroyed sprite's handle stale; then, each in a
// child stepping an offscreen cog_test_run, images PENDING with size 0 until decoded, then READY and drawn from their
// layer and UV, their channels kept in order into RGBA8_SRGB, R8 and RG8 atlases; files that fail once decoding and
// images larger than a page, logged naming the atlas; updates drawn, held while their sprite decodes; and destroyed
// sprites' places taken again. Each probe draws the 16 x 16 pixels of a sprite's page from the sprite's top left, a
// pixel for each texel.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// ---- the packer giving cells back

TEST(a_freed_cell_takes_a_sprite_of_its_size_again_at_the_same_place) {
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, (cog_gfx_cells){64, 1, 1});
    int32_t x[3], y[3];
    for (int i = 0; i < 3; i++) CHECK(cog_gfx_packer_place(&packer, (cog_size){8, 8}, &x[i], &y[i]));
    cog_gfx_packer_free(&packer, x[1], y[1]);
    int32_t again_x = -1, again_y = -1;
    CHECK(cog_gfx_packer_place(&packer, (cog_size){8, 8}, &again_x, &again_y));
    CHECK_EQ_INT(x[1], again_x);
    CHECK_EQ_INT(y[1], again_y);
    cog_gfx_packer_release(&packer);
}

TEST(freed_neighbours_on_a_shelf_merge_into_room_for_a_wider_sprite) {
    // Three 8×8 sprites in cells of 10 fill the first shelf of a 30-pixel page. Freeing the outer two, then the middle,
    // which merges with both, leaves the shelf's 30 pixels, which a 28×8 sprite takes only if they merged; otherwise it
    // would cut a shelf from the empty rows below.
    cog_gfx_packer packer;
    cog_gfx_packer_init(&packer, (cog_gfx_cells){30, 1, 1});
    int32_t x[3], y[3];
    for (int i = 0; i < 3; i++) CHECK(cog_gfx_packer_place(&packer, (cog_size){8, 8}, &x[i], &y[i]));
    cog_gfx_packer_free(&packer, x[0], y[0]);
    cog_gfx_packer_free(&packer, x[2], y[2]);
    cog_gfx_packer_free(&packer, x[1], y[1]);
    int32_t wide_x = -1, wide_y = -1;
    CHECK(cog_gfx_packer_place(&packer, (cog_size){28, 8}, &wide_x, &wide_y));
    CHECK_EQ_INT(1, wide_x);
    CHECK_EQ_INT(1, wide_y);
    cog_gfx_packer_release(&packer);
}

TEST(a_page_whose_every_sprite_is_freed_in_any_order_takes_a_page_sized_sprite_again) {
    constexpr int32_t page = 128;
    constexpr int most = 400;
    static int32_t placed[most][2];
    for (uint64_t seed = 1; seed <= 8; seed++) {
        cog_rng rng = core_api->rng_seed(seed);
        cog_gfx_packer packer;
        cog_gfx_packer_init(&packer, (cog_gfx_cells){page, 1, 1});
        // Sprites of mixed sizes, as many as the page takes of a few hundred.
        int count = 0;
        for (int i = 0; i < most; i++) {
            cog_size size = {core_api->rng_range(&rng, 1, 24), core_api->rng_range(&rng, 1, 24)};
            if (cog_gfx_packer_place(&packer, size, &placed[count][0], &placed[count][1])) count++;
        }
        CHECK(count > 20);
        int32_t x, y;
        CHECK(!cog_gfx_packer_place(&packer, (cog_size){page - 2, page - 2}, &x, &y));
        // Freed in a shuffled order.
        for (int i = count - 1; i > 0; i--) {
            int j = core_api->rng_range(&rng, 0, i);
            int32_t swap[2] = {placed[i][0], placed[i][1]};
            memcpy(placed[i], placed[j], sizeof swap);
            memcpy(placed[j], swap, sizeof swap);
        }
        for (int i = 0; i < count; i++) cog_gfx_packer_free(&packer, placed[i][0], placed[i][1]);
        CHECK_EQ_UINT(1, packer.count);
        CHECK(cog_gfx_packer_place(&packer, (cog_size){page - 2, page - 2}, &x, &y));
        CHECK_EQ_INT(1, x);
        CHECK_EQ_INT(1, y);
        cog_gfx_packer_release(&packer);
    }
}

TEST(a_cell_given_back_on_a_page_is_taken_there_again_and_no_page_is_added) {
    cog_gfx_pages pages;
    cog_gfx_pages_init(&pages, (cog_gfx_cells){64, 1, 1}, 4);
    uint32_t layer[2];
    int32_t x[2], y[2];
    for (int i = 0; i < 2; i++) CHECK(cog_gfx_pages_place(&pages, (cog_size){62, 62}, &layer[i], &x[i], &y[i]));
    CHECK_EQ_UINT(1, layer[1]);
    cog_gfx_pages_free(&pages, layer[0], x[0], y[0]);
    uint32_t again = UINT32_MAX;
    int32_t again_x, again_y;
    CHECK(cog_gfx_pages_place(&pages, (cog_size){62, 62}, &again, &again_x, &again_y));
    CHECK_EQ_UINT(0, again);
    CHECK_EQ_UINT(2, pages.count);
    cog_gfx_pages_release(&pages);
}

// ---- refused at the call, and stale

static cog_gfx_atlas atlas_of(cog_gfx_format format) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = format, .page_size = 64});
}

static cog_gfx_sprite insert_image(cog_gfx_atlas atlas, cog_bytes file) {
    return gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, file, nullptr);
}

TEST(an_empty_image_file_returns_0_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("gfx_api->atlas_insert_image: file is empty");
    EXPECT_ERROR("gfx_api->atlas_insert_image: file.ptr is NULL with a size of 5");
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8_SRGB);
    CHECK_EQ_UINT(0, insert_image(atlas, (cog_bytes){rgba_png, 0}).id);
    CHECK_EQ_STR("gfx_api->atlas_insert_image: file is empty", core_api->get_last_error());
    CHECK_EQ_UINT(0, insert_image(atlas, (cog_bytes){nullptr, 5}).id);
    CHECK_EQ_STR("gfx_api->atlas_insert_image: file.ptr is NULL with a size of 5", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

TEST(an_image_into_an_atlas_of_other_than_8_bit_channels_or_with_flags_unnamed_returns_0_with_why) {
    static const char refused[] = "gfx_api->atlas_insert_image: the atlas is RGBA16F, and images go only into R8, RG8, "
                                  "RGBA8, RGBA8_SRGB, BGRA8 and BGRA8_SRGB atlases";
    EXPECT_ERROR(refused);
    EXPECT_ERROR("gfx_api->atlas_insert_image: desc->flags 0x4 has flags no COG_GFX_SPRITE_* names");
    cog_gfx_atlas floats = atlas_of(COG_GFX_FORMAT_RGBA16F);
    CHECK_EQ_UINT(0, insert_image(floats, COG_BYTES(rgba_png)).id);
    CHECK_EQ_STR(refused, core_api->get_last_error());
    gfx_api->atlas_destroy(floats);
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_R8);
    CHECK_EQ_UINT(0, gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(rgba_png),
                                                 &(cog_gfx_sprite_desc){.flags = 4})
                     .id);
    CHECK_EQ_STR("gfx_api->atlas_insert_image: desc->flags 0x4 has flags no COG_GFX_SPRITE_* names",
                 core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

TEST(images_into_handle_0_and_sprite_calls_given_handle_0_do_nothing_and_log_nothing) {
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8);
    CHECK_EQ_UINT(0, gfx_api->atlas_insert_image((cog_resource){}, atlas, COG_BYTES(rgba_png), nullptr).id);
    CHECK_EQ_UINT(0, insert_image((cog_gfx_atlas){}, COG_BYTES(rgba_png)).id);
    static const unsigned char pixels[4 * 4 * 4] = {};
    gfx_api->sprite_update((cog_gfx_sprite){}, COG_BYTES(pixels));
    gfx_api->sprite_destroy((cog_gfx_sprite){});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state((cog_gfx_sprite){}));
    gfx_api->atlas_destroy(atlas);
}

TEST(an_update_of_pixels_not_of_the_sprites_size_or_null_does_nothing_sets_the_last_error_and_logs_it) {
    EXPECT_ERROR("gfx_api->sprite_update: pixels are 16 bytes, not the 64 of {4, 4} in the atlas's format");
    EXPECT_ERROR("gfx_api->sprite_update: pixels.ptr is NULL");
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8);
    static const unsigned char pixels[4 * 4 * 4] = {};
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    CHECK(sprite.id != 0);
    gfx_api->sprite_update(sprite, (cog_bytes){pixels, 16});
    CHECK_EQ_STR("gfx_api->sprite_update: pixels are 16 bytes, not the 64 of {4, 4} in the atlas's format",
                 core_api->get_last_error());
    gfx_api->sprite_update(sprite, (cog_bytes){nullptr, 64});
    CHECK_EQ_STR("gfx_api->sprite_update: pixels.ptr is NULL", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

TEST(a_destroyed_sprites_handle_is_stale_and_each_use_of_it_is_logged) {
    EXPECT_ERROR("gfx_api->sprite_get_state: resource 0x");
    EXPECT_ERROR("gfx_api->sprite_update: resource 0x");
    EXPECT_ERROR("gfx_api->sprite_destroy: resource 0x");
    EXPECT_ERROR("gfx_api->sprite_get_info: resource 0x");
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8);
    static const unsigned char pixels[4 * 4 * 4] = {};
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    CHECK(sprite.id != 0);
    gfx_api->sprite_destroy(sprite);
    char stale[96];
    snprintf(stale, sizeof stale, "resource 0x%016" PRIx64 " is stale", sprite.id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(sprite));
    CHECK(strstr(core_api->get_last_error(), stale));
    gfx_api->sprite_update(sprite, COG_BYTES(pixels));
    CHECK(strstr(core_api->get_last_error(), "gfx_api->sprite_update: ") && strstr(core_api->get_last_error(), stale));
    gfx_api->sprite_destroy(sprite);
    CHECK(strstr(core_api->get_last_error(), "gfx_api->sprite_destroy: ") && strstr(core_api->get_last_error(), stale));
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    CHECK(info.atlas.id == 0 && info.size.w == 0);
    gfx_api->atlas_destroy(atlas);
}

#include "gfx/builtin/probe.h"

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Loads the texels of a page of an atlas from (X, Y) at each pixel of the target.
static const char page_wgsl[] = "#const X=0\n"
                                "#const Y=0\n"
                                "#const LAYER=0\n"
                                "@group(0) @binding(0) var pages: texture_2d_array<f32>;\n"
                                "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
                                "    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);\n"
                                "}\n"
                                "@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {\n"
                                "    return textureLoad(pages, vec2i(X, Y) + vec2i(at.xy), LAYER, 0);\n"
                                "}\n";

// What the render callback draws: the pages through the pipeline once given, over a clear of magenta.
static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_texture pages;
} shown;

static void render_shown(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (shown.pipeline.id) {
        gfx_api->set_pipeline(shown.pipeline);
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = shown.pages});
        gfx_api->draw(0, 3, 1);
    }
    gfx_api->pass_end();
    probe_read(target);
}

// Draws, from now on, the page sprite is on from its top left, as its layer and UV place it: false if the engine
// quits before the pipeline is ready.
static bool show(cog_gfx_sprite sprite) {
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    shown.pages = gfx_api->atlas_get_texture(info.atlas);
    float page = (float)gfx_api->texture_get_size(shown.pages).w;
    char x[24], y[24], layer[24];
    snprintf(x, sizeof x, "X=%d", (int)(info.uv.x * page));
    snprintf(y, sizeof y, "Y=%d", (int)(info.uv.y * page));
    snprintf(layer, sizeof layer, "LAYER=%u", info.layer);
    const char *defines[] = {x, y, layer};
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), page_wgsl, defines, 3);
    shown.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &(cog_gfx_pipeline_desc){
                                                                         .shader = shader,
                                                                         .vertex = "vs",
                                                                         .fragment = "fs",
                                                                         .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                                                     });
    while (gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(shown.pipeline) == COG_RESOURCE_READY;
}

static bool step_until_settled(cog_gfx_sprite sprite) {
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return true;
}

// Runs body offscreen in a 16 by 16 target, drawing what is shown, failing the child if cog_test_run does.
static void run_shown(cog_test_fn body) {
    platform_api->on_render(render_shown, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body, nullptr));
}

static void hold_images(bool held) {
    __atomic_store_n(&cog_gfx_image_decodes_held, held, __ATOMIC_RELEASE);
}

// A linear channel's byte, as the sRGB target stores it, within a step of its rounding.
#define LINEAR(byte) srgb_byte((byte) / 255.0)

// ---- PENDING with size 0 until decoded, then READY and drawn

static void check_decoded(void) {
    hold_images(true);
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8_SRGB);
    cog_gfx_sprite png = insert_image(atlas, COG_BYTES(rgba_png));
    cog_gfx_sprite jpeg = insert_image(atlas, COG_BYTES(quadrants_jpg));
    CHECK(png.id && jpeg.id);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    cog_gfx_sprite sprites[] = {png, jpeg};
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[i]));
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
        CHECK_EQ_UINT(atlas.id, info.atlas.id);
        CHECK(info.size.w == 0 && info.size.h == 0 && info.uv.w == 0);
    }
    hold_images(false);
    CHECK(step_until_settled(png) && step_until_settled(jpeg));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(png));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(jpeg));
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(png);
    CHECK(info.size.w == 4 && info.size.h == 4 && info.uv.w == 4.0f / 64);
    info = gfx_api->sprite_get_info(jpeg);
    CHECK(info.size.w == 16 && info.size.h == 16 && info.uv.h == 16.0f / 64);
    CHECK(show(png));
    PROBE(RGBA_PNG_AT(0, 0), RGBA_PNG_AT(1, 0), RGBA_PNG_AT(3, 0), RGBA_PNG_AT(2, 1), RGBA_PNG_AT(0, 2),
          RGBA_PNG_AT(1, 3), RGBA_PNG_AT(3, 3));
    CHECK(show(jpeg));
    PROBE(QUADRANTS);
    CHECK_EQ_STR("", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

BODY(check_decoded)

TEST_CHILD(decodes_images_into_atlases) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_decoded);
}

TEST(an_image_sprite_reads_pending_with_size_0_until_decoded_then_ready_at_its_size_and_draws_its_pixels) {
    struct test_child child;
    SPAWN(decodes_images_into_atlases, &child);
    check_child(&child);
}

// ---- channels kept in order

static void check_channels(void) {
    cog_gfx_atlas r8 = atlas_of(COG_GFX_FORMAT_R8), rg8 = atlas_of(COG_GFX_FORMAT_RG8);
    cog_gfx_sprite grey = insert_image(r8, COG_BYTES(grey_png)), rgb = insert_image(rg8, COG_BYTES(rgb_png));
    CHECK(step_until_settled(grey) && step_until_settled(rgb));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(grey));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(rgb));
    // Grey in R, rows of 0, 64, 128 and 255; an R8 texel loads as (r, 0, 0, 1).
    CHECK(show(grey));
    PROBE({0, 0, BGRA(0, 0, 0, 255)}, {3, 1, BGRA(LINEAR(64), 0, 0, 255), 1}, {1, 2, BGRA(LINEAR(128), 0, 0, 255), 1},
          {2, 3, BGRA(255, 0, 0, 255)});
    // R and G kept, B dropped: (x, y) is R 40x + 10 and G 40y + 20; an RG8 texel loads as (r, g, 0, 1).
    CHECK(show(rgb));
    PROBE({0, 0, BGRA(LINEAR(10), LINEAR(20), 0, 255), 1}, {3, 0, BGRA(LINEAR(130), LINEAR(20), 0, 255), 1},
          {1, 2, BGRA(LINEAR(50), LINEAR(100), 0, 255), 1}, {3, 3, BGRA(LINEAR(130), LINEAR(140), 0, 255), 1});
    CHECK_EQ_STR("", core_api->get_last_error());
    gfx_api->atlas_destroy(r8);
    gfx_api->atlas_destroy(rg8);
}

BODY(check_channels)

TEST_CHILD(keeps_channels_in_order) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_channels);
}

TEST(a_greyscale_png_puts_its_grey_in_an_r8_atlases_r_and_an_rgb_png_keeps_its_r_and_g_in_an_rg8_atlas) {
    struct test_child child;
    SPAWN(keeps_channels_in_order, &child);
    check_child(&child);
}

// ---- failing once decoding, logged naming the atlas

// The errors the child's own sink heard, from any thread.
static struct {
    cog_mutex lock;
    int count;
    char messages[8][256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR) return;
    core_api->mutex_lock(&heard.lock);
    if (heard.count < 8) snprintf(heard.messages[heard.count++], sizeof heard.messages[0], "%s", message);
    core_api->mutex_unlock(&heard.lock);
}

static int heard_count(void) {
    core_api->mutex_lock(&heard.lock);
    int count = heard.count;
    core_api->mutex_unlock(&heard.lock);
    return count;
}

// Whether the sink heard text, an error message whole.
static bool heard_it(const char *text) {
    for (int i = 0; i < heard_count(); i++)
        if (!strcmp(heard.messages[i], text)) return true;
    return false;
}

// Whether the sink heard an error message starting with start.
static bool heard_starting(const char *start) {
    for (int i = 0; i < heard_count(); i++)
        if (!strncmp(heard.messages[i], start, strlen(start))) return true;
    return false;
}

static const char not_an_image[] = "this is no image";

static void check_failing(void) {
    core_api->on_log(hear, nullptr);
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8_SRGB);
    cog_gfx_sprite garbage = insert_image(atlas, COG_BYTES(not_an_image));
    cog_gfx_sprite truncated = insert_image(atlas, (cog_bytes){rgba_png, sizeof rgba_png / 2});
    cog_gfx_sprite wide = insert_image(atlas, COG_BYTES(wide_png));
    cog_gfx_sprite failing[] = {garbage, truncated, wide};
    for (int i = 0; i < 3; i++) {
        CHECK(failing[i].id != 0);
        CHECK(step_until_settled(failing[i]));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(failing[i]));
    }
    // An update held while its sprite decodes is checked once it is placed: one not of its size is logged then.
    hold_images(true);
    cog_gfx_sprite held = insert_image(atlas, COG_BYTES(rgba_png));
    static const unsigned char short_pixels[16] = {};
    gfx_api->sprite_update(held, COG_BYTES(short_pixels));
    hold_images(false);
    CHECK(step_until_settled(held));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(held));
    // Found later: no call failed. The failures are logged once their sprites read FAILED, from the worker that
    // decoded them, so the sink waits for each.
    CHECK_EQ_STR("", core_api->get_last_error());
    while (heard_count() < 4) CHECK(platform_api->test_step());
    CHECK_EQ_INT(4, heard_count());
    char expected[256];
    snprintf(expected, sizeof expected, "sprite 0x%016" PRIx64 ": into atlas 0x%016" PRIx64 ": not a PNG or JPEG",
             garbage.id, atlas.id);
    CHECK(heard_it(expected));
    snprintf(expected, sizeof expected,
             "sprite 0x%016" PRIx64 ": into atlas 0x%016" PRIx64 ": the PNG does not decode: ", truncated.id, atlas.id);
    CHECK(heard_starting(expected));
    snprintf(expected, sizeof expected,
             "sprite 0x%016" PRIx64 ": into atlas 0x%016" PRIx64
             ": {16385, 1} with its padding is larger than the atlas's page of 64",
             wide.id, atlas.id);
    CHECK(heard_it(expected));
    snprintf(expected, sizeof expected,
             "gfx_api->sprite_update: sprite 0x%016" PRIx64
             ": pixels are 16 bytes, not the 64 of {4, 4} in the atlas's format",
             held.id);
    CHECK(heard_it(expected));
    core_api->on_log(nullptr, nullptr);
    gfx_api->atlas_destroy(atlas);
}

BODY(check_failing)

TEST_CHILD(fails_images_into_atlases) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_failing);
}

TEST(a_file_no_image_a_truncated_one_and_one_larger_than_a_page_fail_logged_naming_the_atlas_with_no_last_error) {
    struct test_child child;
    SPAWN(fails_images_into_atlases, &child);
    check_child(&child);
}

// ---- PENDING with size 0 until decoded, then READY at its size, or FAILED, undrawn

static void check_settled(void) {
    core_api->on_log(hear, nullptr);
    hold_images(true);
    cog_gfx_atlas rgba = atlas_of(COG_GFX_FORMAT_RGBA8_SRGB), r8 = atlas_of(COG_GFX_FORMAT_R8);
    cog_gfx_sprite png = insert_image(rgba, COG_BYTES(rgba_png)), grey = insert_image(r8, COG_BYTES(grey_png));
    cog_gfx_sprite wrapped = gfx_api->atlas_insert_image(core_api->new_resource_id(), rgba, COG_BYTES(rgb_png),
                                                         &(cog_gfx_sprite_desc){.flags = COG_GFX_SPRITE_WRAP});
    cog_gfx_sprite webp = insert_image(rgba, COG_BYTES(dot_webp));
    cog_gfx_sprite truncated = insert_image(rgba, (cog_bytes){rgba_png, sizeof rgba_png / 2});
    cog_gfx_sprite sprites[] = {png, grey, wrapped, webp, truncated};
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    for (int i = 0; i < 5; i++) {
        CHECK(sprites[i].id != 0);
        CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[i]));
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
        CHECK(info.size.w == 0 && info.size.h == 0 && info.uv.w == 0);
    }
    hold_images(false);
    for (int i = 0; i < 5; i++) CHECK(step_until_settled(sprites[i]));
    // An R8 atlas takes a greyscale PNG, and a sprite wraps, decoded alike.
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprites[i]));
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
        CHECK(info.size.w == 4 && info.size.h == 4 && info.uv.w == 4.0f / 64);
    }
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(webp));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->sprite_get_state(truncated));
    CHECK_EQ_INT(0, gfx_api->sprite_get_info(webp).size.w);
    // Found later: no call failed. Each failure is logged once its sprite reads FAILED, from the worker that decoded
    // it, so the sink waits for both.
    CHECK_EQ_STR("", core_api->get_last_error());
    while (heard_count() < 2) CHECK(platform_api->test_step());
    char expected[256];
    snprintf(expected, sizeof expected, "sprite 0x%016" PRIx64 ": into atlas 0x%016" PRIx64 ": not a PNG or JPEG",
             webp.id, rgba.id);
    CHECK(heard_it(expected));
    snprintf(expected, sizeof expected,
             "sprite 0x%016" PRIx64 ": into atlas 0x%016" PRIx64 ": the PNG does not decode: ", truncated.id, rgba.id);
    CHECK(heard_starting(expected));
    core_api->on_log(nullptr, nullptr);
    gfx_api->atlas_destroy(rgba);
    gfx_api->atlas_destroy(r8);
}

BODY(check_settled)

TEST_CHILD(sprite_settles_undrawn) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body_check_settled, nullptr));
}

TEST(image_sprites_read_pending_with_size_0_until_decoded_then_ready_at_their_size_or_failed_for_a_webp_or_bad_png) {
    struct test_child child;
    SPAWN(sprite_settles_undrawn, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- updates

// 4×4 RGBA pixels of one colour.
static void solid(unsigned char pixels[4 * 4 * 4], unsigned char r, unsigned char g, unsigned char b) {
    for (int i = 0; i < 16; i++) memcpy(pixels + i * 4, (unsigned char[]){r, g, b, 255}, 4);
}

static void check_updates(void) {
    unsigned char red[4 * 4 * 4], green[4 * 4 * 4], blue[4 * 4 * 4];
    solid(red, 255, 0, 0), solid(green, 0, 255, 0), solid(blue, 0, 0, 255);
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8_SRGB);
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(red), (cog_size){4, 4}, nullptr);
    CHECK(step_until_settled(sprite));
    CHECK(show(sprite));
    PROBE({0, 0, BGRA(255, 0, 0, 255)}, {3, 3, BGRA(255, 0, 0, 255)});
    // Its drawn pixels change, its padding with them.
    gfx_api->sprite_update(sprite, COG_BYTES(green));
    PROBE({0, 0, BGRA(0, 255, 0, 255)}, {3, 3, BGRA(0, 255, 0, 255)}, {4, 4, BGRA(0, 255, 0, 255)});
    // An image's sprite still decoding holds its updates, logging nothing, and shows the last once placed.
    hold_images(true);
    cog_gfx_sprite image = insert_image(atlas, COG_BYTES(rgba_png));
    gfx_api->sprite_update(image, COG_BYTES(red));
    gfx_api->sprite_update(image, COG_BYTES(blue));
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(image));
    hold_images(false);
    CHECK(step_until_settled(image));
    CHECK(show(image));
    PROBE({0, 0, BGRA(0, 0, 255, 255)}, {3, 3, BGRA(0, 0, 255, 255)});
    CHECK_EQ_STR("", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

BODY(check_updates)

TEST_CHILD(updates_sprites) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_updates);
}

TEST(an_update_changes_a_sprites_drawn_pixels_and_one_of_a_sprite_still_decoding_shows_once_it_is_placed) {
    struct test_child child;
    SPAWN(updates_sprites, &child);
    check_child(&child);
}

// ---- freed space taken again

static void check_freed(void) {
    static const unsigned char pixels[16 * 16 * 4] = {};
    static const unsigned char page_pixels[62 * 62 * 4] = {};
    cog_gfx_atlas atlas = atlas_of(COG_GFX_FORMAT_RGBA8);
    // Nine 16×16 sprites in cells of 18 fill the 64-pixel page.
    cog_gfx_sprite sprites[9];
    for (int i = 0; i < 9; i++) {
        sprites[i] = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16}, nullptr);
        CHECK_EQ_UINT(0, gfx_api->sprite_get_info(sprites[i]).layer);
    }
    for (int i = 0; i < 9; i++) CHECK(step_until_settled(sprites[i]));
    // The middle one destroyed, once written: a sprite of its size takes its place, on the same page.
    cog_gfx_sprite_info middle = gfx_api->sprite_get_info(sprites[4]);
    gfx_api->sprite_destroy(sprites[4]);
    sprites[4] = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){16, 16}, nullptr);
    cog_gfx_sprite_info again = gfx_api->sprite_get_info(sprites[4]);
    CHECK_EQ_UINT(0, again.layer);
    CHECK_EQ_FLOAT(middle.uv.x, again.uv.x, 0);
    CHECK_EQ_FLOAT(middle.uv.y, again.uv.y, 0);
    CHECK(step_until_settled(sprites[4]));
    // Every one destroyed: a page-sized sprite fits the page again, and no page is added.
    for (int i = 0; i < 9; i++) gfx_api->sprite_destroy(sprites[i]);
    cog_gfx_sprite whole =
        gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(page_pixels), (cog_size){62, 62}, nullptr);
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(whole);
    CHECK_EQ_UINT(0, info.layer);
    CHECK_EQ_FLOAT(1.0f / 64, info.uv.x, 0);
    CHECK_EQ_FLOAT(1.0f / 64, info.uv.y, 0);
    CHECK(step_until_settled(whole));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(whole));
    CHECK_EQ_STR("", core_api->get_last_error());
    gfx_api->atlas_destroy(atlas);
}

BODY(check_freed)

TEST_CHILD(frees_sprites_space) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_shown(body_check_freed);
}

TEST(a_destroyed_sprites_place_takes_one_of_its_size_and_a_page_emptied_takes_a_page_sized_one) {
    struct test_child child;
    SPAWN(frees_sprites_space, &child);
    check_child(&child);
}
