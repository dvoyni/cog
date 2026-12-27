// Atlases and fonts through a device loss (api.md, Atlases, Fonts, Tests; architecture.md, Graphics, Atlases and Fonts;
// Resources, Device loss): each in a child stepping an offscreen cog_test_run, platform_api->test_lose_device losing
// the device at the next step. A managed atlas and an unmanaged one keep their handles, their texture's handle and
// pages, and every sprite's info, the managed sprites' reload taking no new place; managed sprites from pixels, a
// sheet's frames among them, from a PNG, and from one through a transform, which runs again, draw as before once their
// ids read ready again, magnified to their padding and from the smallest mip, with no game code; a reload's pixels or
// image of another size fail its sprite, logged once; an unmanaged sprite draws transparent black until the game
// updates it, from the lost event or after; and a font's glyphs, a fallback's included, read PENDING after the loss and
// are rasterized again into their places by themselves, its layout unchanged. Single-thread mode runs the same tests,
// the refills made on the main thread over steps.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/resources.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// ---- what the tests share

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// 4×4 RGBA pixels of one colour, opaque.
static void solid(unsigned char pixels[4 * 4 * 4], unsigned char r, unsigned char g, unsigned char b) {
    for (int i = 0; i < 16; i++) memcpy(&pixels[i * 4], (unsigned char[]){r, g, b, 255}, 4);
}

// The lost events heard, and what each then does.
static uint32_t losses;
static void (*on_lost)(void);

static void lost(void *) {
    losses++;
    if (on_lost) on_lost();
}

// Steps until id no longer reads PENDING.
static void settle_id(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
}

// Steps until sprite no longer reads PENDING.
static void settle_sprite(cog_gfx_sprite sprite) {
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
}

// Loses the device at the next step, and steps until the loss has been taken, the new device made and what the old one
// held lost, however many steps that takes: natively the loss's own step, on the web, where the device is let go at
// the loss and the new one comes some steps later, the step it comes in.
static void lose(void) {
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device()) CHECK(platform_api->test_step());
}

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

static uint32_t layers_made(cog_gfx_texture texture) {
    WGPUTexture gpu = gpu_of(texture);
    return gpu ? wgpuTextureGetDepthOrArrayLayers(gpu) : 0;
}

// Sprites drawn over cells of a 32 by 16 target, 8 pixels a side, four to a row: a quad each, sampling its page at a
// mip level, through one pipeline and sampler.
static const char sprites_wgsl[] =
    "@group(0) @binding(0) var pages: texture_2d_array<f32>;\n"
    "@group(0) @binding(1) var sampled: sampler;\n"
    "struct Out {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) layer: u32,\n"
    "    @location(2) @interpolate(flat) level: f32,\n"
    "}\n"
    "@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f, @location(2) layer: f32,\n"
    "              @location(3) level: f32) -> Out {\n"
    "    return Out(vec4f(position, 0, 1), uv, u32(layer), level);\n"
    "}\n"
    "@fragment fn fs(in: Out) -> @location(0) vec4f {\n"
    "    return textureSampleLevel(pages, sampled, in.uv, in.layer, in.level);\n"
    "}\n";

constexpr int32_t cell = 8, cells_across = 4;
static const cog_size target_size = {32, 16};

// What is drawn: the pages of one atlas, sampled with a filter, and each cell's quad. The pipeline, its shader and
// sampler, and the quads' buffers are a loader's, so a loss requests them again too.
static struct {
    cog_gfx_texture pages;
    cog_gfx_filter filter;
    float quads[8][36];
    uint32_t count;
    bool shown;
} drawn;

static const char drawn_id[] = "loss/drawn";

// The handle of the drawing's sub-id named label.
static cog_resource drawn_part(const char *label) {
    char id[48];
    snprintf(id, sizeof id, "%s#%s", drawn_id, label);
    return core_api->resource_id(id);
}

static cog_resource quad_part(uint32_t i) {
    char label[16];
    snprintf(label, sizeof label, "quad/%u", i);
    return drawn_part(label);
}

static void load_drawn(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->sampler_create(drawn_part("sampler"), &(cog_gfx_sampler_desc){
                                                       .filter = drawn.filter,
                                                       .mip_filter = COG_GFX_FILTER_NEAREST,
                                                       .address = COG_GFX_ADDRESS_CLAMP,
                                                   });
    cog_gfx_shader shader = gfx_api->shader_create(drawn_part("shader"), sprites_wgsl, nullptr, 0);
    gfx_api->pipeline_create(res, &(cog_gfx_pipeline_desc){
                                      .shader = shader,
                                      .vertex = "vs",
                                      .fragment = "fs",
                                      .buffers[0] = {.stride = 24,
                                                     .attributes = {{0, COG_GFX_VERTEX_FLOAT32X2, 0},
                                                                    {1, COG_GFX_VERTEX_FLOAT32X2, 8},
                                                                    {2, COG_GFX_VERTEX_FLOAT32, 16},
                                                                    {3, COG_GFX_VERTEX_FLOAT32, 20}}},
                                      .color[0] = COG_GFX_FORMAT_BGRA8_SRGB,
                                  });
    for (uint32_t i = 0; i < drawn.count; i++)
        gfx_api->buffer_create(quad_part(i), COG_GFX_BUFFER_VERTEX, COG_BYTES(drawn.quads[i]));
}

static void render_drawn(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 1, 1}}});
    if (drawn.shown) {
        gfx_api->set_pipeline((cog_gfx_pipeline){core_api->resource_id(drawn_id).id});
        gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.texture = drawn.pages});
        gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.sampler = {drawn_part("sampler").id}});
        for (uint32_t i = 0; i < drawn.count; i++) {
            gfx_api->set_vertex_buffers(&(cog_gfx_buffer){quad_part(i).id}, 1);
            gfx_api->draw(0, 6, 0, 1);
        }
    }
    gfx_api->pass_end();
    probe_read(target);
}

// Draws sprite over cell i, from atlas's pages, sampled at level: magnified twice for a 4×4 sprite, so its corners
// read its padding.
static void draw_sprite(cog_gfx_sprite sprite, uint32_t i, float level) {
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
    float left = -1 + (float)(i % cells_across) * 0.5f, top = 1 - (float)(i / cells_across);
    float right = left + 0.5f, bottom = top - 1, layer = (float)info.layer;
    float u0 = info.uv.x, v0 = info.uv.y, u1 = info.uv.x + info.uv.w, v1 = info.uv.y + info.uv.h;
    const float vertices[36] = {
        left,  top,    u0, v0, layer, level, right, top,    u1, v0, layer, level, left, bottom, u0, v1, layer, level,
        right, top,    u1, v0, layer, level, right, bottom, u1, v1, layer, level, left, bottom, u0, v1, layer, level,
    };
    memcpy(drawn.quads[i], vertices, sizeof vertices);
    if (i >= drawn.count) drawn.count = i + 1;
}

// Draws the sprites given to draw_sprite from atlas's pages, sampled with filter, from the render after the drawing's
// id is ready.
static void show(cog_gfx_atlas atlas, cog_gfx_filter filter) {
    drawn.pages = gfx_api->atlas_get_texture(atlas);
    drawn.filter = filter;
    core_api->loader_register(drawn_id, 0, load_drawn, nullptr);
    const char *id = drawn_id;
    core_api->resources_load(&id, 1);
    settle_id(drawn_id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(drawn_id));
    drawn.shown = true;
}

// The target as the next render draws it, every byte, into bytes: false, failing the test, if it is not read.
static bool read_target(uint8_t bytes[32 * 16 * 4]) {
    bool read = probe_step_until_read(__FILE__, __LINE__);
    cog_bytes data = gfx_api->readback_get_data(probe.readback);
    read = read && data.size == (size_t)target_size.w * (size_t)target_size.h * 4;
    if (read) memcpy(bytes, data.ptr, data.size);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return read;
}

// Runs body offscreen in the 32 by 16 target, drawing what drawn holds, hearing the lost event.
static void run_drawn(cog_test_fn body) {
    platform_api->on_render(render_drawn, nullptr);
    gfx_api->on_lost(lost, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = target_size}, body, nullptr));
}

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

// How many times the sink heard text, an error message whole.
static int heard_times(const char *text) {
    int times = 0;
    for (int i = 0; i < heard_count(); i++) times += !strcmp(heard.messages[i], text);
    return times;
}

// ---- atlases kept: their handles, their textures' handles and pages, and every sprite's info

// A loader's atlas of three 16×16 sprites, a page each, in its sub-ids: its calls, whether the last reloaded, and
// whether each of its inserts gave back the handle it was given.
static struct {
    uint32_t calls;
    bool reload;
    bool same_handles;
} kept_loader;

static const cog_gfx_atlas_desc paged = {.format = COG_GFX_FORMAT_RGBA8, .page_size = 32};
static unsigned char pixels_16x16[16 * 16 * 4];

static void load_kept(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    kept_loader.calls++;
    kept_loader.reload = reload;
    cog_gfx_atlas atlas = gfx_api->atlas_create(res, &paged);
    kept_loader.same_handles = atlas.id == res.id;
    for (int i = 0; i < 3; i++) {
        char id[32];
        snprintf(id, sizeof id, "loss/kept#sprite/%d", i);
        cog_resource sub = core_api->resource_id(id);
        cog_gfx_sprite sprite = gfx_api->atlas_insert(sub, atlas, COG_BYTES(pixels_16x16), (cog_size){16, 16}, nullptr);
        kept_loader.same_handles &= sprite.id == sub.id;
    }
}

static void keeping_atlases(void) {
    memset(pixels_16x16, 200, sizeof pixels_16x16);
    core_api->loader_register("loss/kept", 0, load_kept, nullptr);
    const char *id = "loss/kept";
    core_api->resources_load(&id, 1);
    cog_gfx_atlas managed = {core_api->resource_id(id).id};
    cog_gfx_atlas unmanaged = gfx_api->atlas_create(core_api->new_resource_id(), &paged);
    cog_gfx_sprite sprites[6];
    for (int i = 0; i < 3; i++) {
        char sub[32];
        snprintf(sub, sizeof sub, "loss/kept#sprite/%d", i);
        sprites[i] = (cog_gfx_sprite){core_api->resource_id(sub).id};
        sprites[3 + i] = gfx_api->atlas_insert(core_api->new_resource_id(), unmanaged, COG_BYTES(pixels_16x16),
                                               (cog_size){16, 16}, nullptr);
    }
    settle_id(id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    for (int i = 3; i < 6; i++) settle_sprite(sprites[i]);
    cog_gfx_atlas atlases[] = {managed, unmanaged};
    cog_gfx_texture textures[2];
    for (int a = 0; a < 2; a++) {
        textures[a] = gfx_api->atlas_get_texture(atlases[a]);
        CHECK_EQ_UINT(3, layers_made(textures[a]));
    }
    cog_gfx_sprite_info infos[6];
    for (int i = 0; i < 6; i++) {
        infos[i] = gfx_api->sprite_get_info(sprites[i]);
        CHECK_EQ_UINT(atlases[i / 3].id, infos[i].atlas.id);
        CHECK_EQ_UINT(i % 3, infos[i].layer);
    }

    lose();
    settle_id(id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
    // The id was requested again, and its loader's creates gave back the handles they were given.
    CHECK_EQ_UINT(2, kept_loader.calls);
    CHECK(kept_loader.reload);
    CHECK(kept_loader.same_handles);
    CHECK_EQ_UINT(1, losses);
    for (int a = 0; a < 2; a++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, state_of(atlases[a].id, &cog_gfx_atlas_resource));
        CHECK_EQ_UINT(textures[a].id, gfx_api->atlas_get_texture(atlases[a]).id);
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(textures[a]));
        // Made again with the pages it had, and no page more: the reload's inserts took no new place.
        CHECK_EQ_UINT(3, layers_made(textures[a]));
    }
    for (int i = 0; i < 6; i++) {
        CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprites[i]));
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprites[i]);
        CHECK(!memcmp(&infos[i], &info, sizeof info));
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(keeping_atlases)

TEST_CHILD(keeps_atlases) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_keeping_atlases);
}

TEST(a_managed_and_an_unmanaged_atlas_keep_their_handles_texture_handles_pages_and_sprites_infos_after_a_loss) {
    struct test_child child;
    SPAWN(keeps_atlases, &child);
    check_child(&child);
}

// ---- managed sprites drawn as before: a sheet's frames from pixels, and a PNG, at their edges and smallest mip

// A sheet: an sRGB atlas of four mips, linear, and three 4×4 frames of red, green and blue in its sub-ids. A picture:
// the RGBA PNG, inserted into the sheet's atlas. Their loaders' calls.
static uint32_t sheet_calls, picture_calls;

static void load_sheet(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    sheet_calls++;
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        res, &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 128, .mips = 4});
    static const unsigned char colours[3][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    for (int i = 0; i < 3; i++) {
        unsigned char pixels[4 * 4 * 4];
        solid(pixels, colours[i][0], colours[i][1], colours[i][2]);
        char id[32];
        snprintf(id, sizeof id, "loss/sheet#frame/%d", i);
        gfx_api->atlas_insert(core_api->resource_id(id), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
    }
}

static void load_picture(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    picture_calls++;
    gfx_api->atlas_insert_image(res, gfx_api->atlas_get("loss/sheet"), COG_BYTES(rgba_png), nullptr);
}

static void drawing_managed_sprites_again(void) {
    core_api->loader_register("loss/sheet", 0, load_sheet, nullptr);
    core_api->loader_register("loss/picture", 0, load_picture, nullptr);
    const char *ids[] = {"loss/sheet", "loss/picture"};
    core_api->resources_load(ids, 2);
    cog_gfx_sprite sprites[] = {gfx_api->sprite_get("loss/sheet#frame/0"), gfx_api->sprite_get("loss/sheet#frame/1"),
                                gfx_api->sprite_get("loss/sheet#frame/2"), gfx_api->sprite_get("loss/picture")};
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[i]));
    // Each sprite magnified from mip 0 in the top row, and from the smallest mip below it.
    for (uint32_t i = 0; i < 4; i++) {
        draw_sprite(sprites[i], i, 0);
        draw_sprite(sprites[i], i + 4, 3);
    }
    show(gfx_api->atlas_get("loss/sheet"), COG_GFX_FILTER_LINEAR);
    static uint8_t before[32 * 16 * 4], after[32 * 16 * 4];
    CHECK(read_target(before));
    // Drawn: the red frame's corner at mip 0 and at the smallest mip, through its padding, in BGRA order.
    static const uint8_t red[4] = {0, 0, 255, 255};
    CHECK(!memcmp(&before[0], red, 4));
    CHECK(!memcmp(&before[(cell * target_size.w + cell - 1) * 4], red, 4));

    lose();
    // Lost, each sprite reads PENDING until its id's reload has refilled it.
    for (int i = 0; i < 4; i++) CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[i]));
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[i]));
    for (int i = 0; i < 4; i++) CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprites[i]));
    settle_id(drawn_id);
    CHECK_EQ_UINT(2, sheet_calls);
    CHECK_EQ_UINT(2, picture_calls);
    CHECK(read_target(after));
    for (int32_t y = 0; y < target_size.h; y++) {
        for (int32_t x = 0; x < target_size.w; x++) {
            const uint8_t *was = &before[(y * target_size.w + x) * 4], *is = &after[(y * target_size.w + x) * 4];
            if (!memcmp(was, is, 4)) continue;
            char message[128];
            snprintf(message, sizeof message, "(%d, %d) reads (%u, %u, %u, %u), not (%u, %u, %u, %u) as before", x, y,
                     is[0], is[1], is[2], is[3], was[0], was[1], was[2], was[3]);
            CHECK(test_check(false, __FILE__, __LINE__, message));
        }
    }
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(drawing_managed_sprites_again)

TEST_CHILD(draws_managed_sprites_again) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_drawing_managed_sprites_again);
}

TEST(a_sheets_frames_and_a_png_sprite_draw_as_before_at_their_edges_and_smallest_mip_once_their_ids_are_ready_again) {
    struct test_child child;
    SPAWN(draws_managed_sprites_again, &child);
    check_child(&child);
}

// ---- a reload's pixels or image of another size fail its sprite, logged once

static cog_gfx_atlas growing_atlas;

static void load_growing(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    static unsigned char pixels[8 * 8 * 4];
    cog_size size = reload ? (cog_size){8, 8} : (cog_size){4, 4};
    gfx_api->atlas_insert(res, growing_atlas, (cog_bytes){pixels, (size_t)size.w * (size_t)size.h * 4}, size, nullptr);
}

static void load_growing_image(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    gfx_api->atlas_insert_image(res, growing_atlas, reload ? COG_BYTES(quadrants_jpg) : COG_BYTES(rgba_png), nullptr);
}

static void failing_resized_sprites(void) {
    core_api->on_log(hear, nullptr);
    growing_atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                          &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    core_api->loader_register("loss/growing", 0, load_growing, nullptr);
    core_api->loader_register("loss/growing.png", 0, load_growing_image, nullptr);
    const char *ids[] = {"loss/growing", "loss/growing.png"};
    core_api->resources_load(ids, 2);
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[i]));

    lose();
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(ids[i]));
    // Found later, by the reload and the image's decoding: no call failed. Logged once each, after their ids failed.
    CHECK_EQ_STR("", core_api->get_last_error());
    while (heard_count() < 2) CHECK(platform_api->test_step());
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(2, heard_count());
    CHECK_EQ_INT(1,
                 heard_times("\"loss/growing\": sprite: its reload's pixels are {8, 8}, not the {4, 4} of its place"));
    char expected[256];
    snprintf(expected, sizeof expected,
             "\"loss/growing.png\": sprite: into atlas 0x%016" PRIx64
             ": its reload's image is {16, 16}, not the {4, 4} of its place",
             growing_atlas.id);
    CHECK_EQ_INT(1, heard_times(expected));
    core_api->on_log(nullptr, nullptr);
}

BODY(failing_resized_sprites)

TEST_CHILD(fails_resized_sprites) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_failing_resized_sprites);
}

TEST(a_reloads_insert_of_pixels_or_an_image_of_another_size_fails_its_sprite_logged_once) {
    struct test_child child;
    SPAWN(fails_resized_sprites, &child);
    check_child(&child);
}

#define MAGENTA {255, 0, 255, 255}

// Cell 0's corners and a pixel inside, each in BGRA order, and the clear past it.
#define CELL_0(b, g, r, a)                                                                                             \
    {0, 0, {b, g, r, a}}, {3, 4, {b, g, r, a}}, {7, 7, {b, g, r, a}}, {8, 8, MAGENTA}

// ---- a managed sprite's transform runs again into its place, and one of another size then fails it

static uint32_t transform_calls;

// The image's own size of pixels of 255, or a pixel wider once payload says so.
static void *make_white(void *payload, const uint8_t *, cog_size size, cog_size *out_size) {
    __atomic_add_fetch(&transform_calls, 1, __ATOMIC_ACQ_REL);
    const bool *wider = payload;
    *out_size = (cog_size){size.w + *wider, size.h};
    size_t bytes = (size_t)(out_size->w * out_size->h) * 4;
    return memset(core_api->alloc(bytes), 255, bytes);
}

static void load_transformed(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    // A sprite that stays its size, and one whose reload's transform makes it wider.
    static const bool same = false, wider = true;
    gfx_api->atlas_insert_image_transformed(res, growing_atlas, COG_BYTES(rgba_png), make_white,
                                            (void *)(payload && reload ? &wider : &same), nullptr);
}

static void transforming_again(void) {
    core_api->on_log(hear, nullptr);
    growing_atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                          &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    core_api->loader_register("loss/same", 0, load_transformed, nullptr);
    core_api->loader_register("loss/wider", 0, load_transformed, &growing_atlas);
    const char *ids[] = {"loss/same", "loss/wider"};
    core_api->resources_load(ids, 2);
    cog_gfx_sprite same = gfx_api->sprite_get(ids[0]);
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    for (int i = 0; i < 2; i++) CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[i]));
    CHECK_EQ_UINT(2, __atomic_load_n(&transform_calls, __ATOMIC_ACQUIRE));
    cog_gfx_sprite_info placed = gfx_api->sprite_get_info(same);
    draw_sprite(same, 0, 0);
    show(growing_atlas, COG_GFX_FILTER_NEAREST);
    PROBE(CELL_0(255, 255, 255, 255));

    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    lose();
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(same));
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    for (int i = 0; i < 2; i++) settle_id(ids[i]);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[0]));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(ids[1]));
    CHECK_EQ_UINT(4, __atomic_load_n(&transform_calls, __ATOMIC_ACQUIRE));
    cog_gfx_sprite_info kept = gfx_api->sprite_get_info(same);
    CHECK(!memcmp(&placed, &kept, sizeof placed));
    settle_id(drawn_id);
    PROBE(CELL_0(255, 255, 255, 255));
    while (heard_count() < 1) CHECK(platform_api->test_step());
    CHECK_EQ_INT(1, heard_count());
    char expected[256];
    snprintf(expected, sizeof expected,
             "\"loss/wider\": sprite: into atlas 0x%016" PRIx64
             ": its reload's transform gave {5, 4}, not the {4, 4} of its place",
             growing_atlas.id);
    CHECK_EQ_INT(1, heard_times(expected));
    core_api->on_log(nullptr, nullptr);
}

BODY(transforming_again)

TEST_CHILD(transforms_again) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_transforming_again);
}

TEST(a_managed_sprites_transform_runs_again_into_its_place_after_a_loss_and_one_giving_another_size_fails_it) {
    struct test_child child;
    SPAWN(transforms_again, &child);
    check_child(&child);
}

// ---- an unmanaged sprite: transparent black until the game updates it

static cog_gfx_sprite unmanaged_sprite;
static unsigned char yellow[4 * 4 * 4];

static void refill_unmanaged(void) {
    gfx_api->sprite_update(unmanaged_sprite, COG_BYTES(yellow));
}

static void refilling_an_unmanaged_sprite(void) {
    solid(yellow, 255, 255, 0);
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 64});
    unmanaged_sprite = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(yellow), (cog_size){4, 4}, nullptr);
    settle_sprite(unmanaged_sprite);
    draw_sprite(unmanaged_sprite, 0, 0);
    show(atlas, COG_GFX_FILTER_NEAREST);
    PROBE(CELL_0(0, 255, 255, 255));

    // Lost with nothing to refill it: kept, ready, in its place, and transparent black.
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(unmanaged_sprite);
    lose();
    while (losses < 1) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(unmanaged_sprite));
    cog_gfx_sprite_info kept = gfx_api->sprite_get_info(unmanaged_sprite);
    CHECK(!memcmp(&info, &kept, sizeof info));
    settle_id(drawn_id);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    PROBE(CELL_0(0, 0, 0, 0));
    // Updated, it draws as before.
    refill_unmanaged();
    PROBE(CELL_0(0, 255, 255, 255));

    // Updated from the lost event, it draws as before the loss once that update lands.
    on_lost = refill_unmanaged;
    lose();
    while (losses < 2) CHECK(platform_api->test_step());
    settle_id(drawn_id);
    PROBE(CELL_0(0, 255, 255, 255));
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(refilling_an_unmanaged_sprite)

TEST_CHILD(refills_an_unmanaged_sprite) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_refilling_an_unmanaged_sprite);
}

TEST(an_unmanaged_sprite_draws_transparent_black_after_a_loss_until_the_game_updates_it_then_draws_as_before) {
    struct test_child child;
    SPAWN(refills_an_unmanaged_sprite, &child);
    check_child(&child);
}

// ---- a font's glyphs, a fallback's included, rasterized again by themselves

static const unsigned char jetbrains_mono[] = {
#embed "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};
static const unsigned char noto_sans_symbols[] = {
#embed "../../../vendor/test_fonts/NotoSansSymbols2-Subset.ttf"
};

// A font's R8 pages are 2048 pixels a side, a row of 2048 bytes as a copy into a buffer aligns them.
constexpr uint32_t font_page = 2048;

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

// Reads the first R8 page of texture into pixels, as the writes landed so far left it.
static bool read_font_page(cog_gfx_texture texture, uint8_t *pixels) {
    WGPUDevice device = cog_gfx_device();
    constexpr uint32_t bytes = font_page * font_page;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(
        device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = bytes});
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
    wgpuCommandEncoderCopyTextureToBuffer(
        encoder, &(WGPUTexelCopyTextureInfo){.texture = gpu_of(texture), .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.layout = {.bytesPerRow = font_page, .rowsPerImage = font_page}, .buffer = buffer},
        &(WGPUExtent3D){font_page, font_page, 1});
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

// The glyphs of a text mixing the font's own characters and the fallback's knight, laid out.
static const char mixed_text[] = "Ag \xE2\x99\x9E!";
constexpr uint32_t mixed_glyphs = 5, mixed_drawn = 4;

static void rasterizing_glyphs_again(void) {
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono), nullptr);
    cog_gfx_font symbols = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(noto_sans_symbols), nullptr);
    gfx_api->font_set_fallback(font, symbols);
    gfx_api->font_preload(font, mixed_text);
    cog_gfx_text_style style = {.size = 1};
    cog_gfx_text_glyph glyphs[8], again[8];
    CHECK_EQ_UINT(mixed_glyphs, gfx_api->font_layout_text(font, mixed_text, &style, glyphs, 8));
    cog_gfx_sprite sprites[mixed_drawn];
    uint32_t drawn_count = 0;
    for (uint32_t i = 0; i < mixed_glyphs; i++)
        if (glyphs[i].sprite.id) sprites[drawn_count++] = glyphs[i].sprite;
    CHECK_EQ_UINT(mixed_drawn, drawn_count);
    for (uint32_t i = 0; i < mixed_drawn; i++) settle_sprite(sprites[i]);
    for (uint32_t i = 0; i < mixed_drawn; i++) CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprites[i]));
    // The knight comes from the fallback, into the font's own atlas.
    cog_gfx_atlas atlas = gfx_api->font_get_atlas(font);
    for (uint32_t i = 0; i < mixed_drawn; i++) CHECK_EQ_UINT(atlas.id, gfx_api->sprite_get_info(sprites[i]).atlas.id);
    cog_gfx_texture texture = gfx_api->atlas_get_texture(atlas);
    uint32_t rasterized = __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE);
    CHECK_EQ_UINT(mixed_drawn, rasterized);
    static uint8_t before[font_page * font_page], after[font_page * font_page];
    CHECK(read_font_page(texture, before));

    lose();
    // Lost, each glyph reads PENDING until rasterized again, in the background, with no game code.
    for (uint32_t i = 0; i < mixed_drawn; i++) CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(sprites[i]));
    for (uint32_t i = 0; i < mixed_drawn; i++) settle_sprite(sprites[i]);
    for (uint32_t i = 0; i < mixed_drawn; i++) CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(sprites[i]));
    CHECK_EQ_UINT(2 * mixed_drawn, __atomic_load_n(&cog_gfx_glyphs_rasterized, __ATOMIC_ACQUIRE));
    // Into the same places of the same texture, the same pixels, and laid out with the same sprites.
    CHECK_EQ_UINT(texture.id, gfx_api->atlas_get_texture(atlas).id);
    CHECK(read_font_page(texture, after));
    CHECK(!memcmp(before, after, sizeof before));
    CHECK_EQ_UINT(mixed_glyphs, gfx_api->font_layout_text(font, mixed_text, &style, again, 8));
    CHECK(!memcmp(glyphs, again, sizeof glyphs[0] * mixed_glyphs));
    CHECK_EQ_UINT(1, losses);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(rasterizing_glyphs_again)

TEST_CHILD(rasterizes_glyphs_again) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_rasterizing_glyphs_again);
}

TEST(a_fonts_glyphs_a_fallbacks_included_are_rasterized_again_into_their_places_after_a_loss_with_no_game_code) {
    struct test_child child;
    SPAWN(rasterizes_glyphs_again, &child);
    check_child(&child);
}

