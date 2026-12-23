// Readback: the offscreen target, the window's and an RGBA8 texture read back exactly, polled from PENDING to READY,
// data kept until closed, reads refused outside the render callback, inside a pass and for stale textures, handle 0,
// and the probe helper's failures; regions of a mip, an array layer, a cube face, a 3D slice and the screen, every
// uncompressed colour format and a DEPTH32F depth, a read between two passes, buffer ranges, polled from a job too,
// the textures, regions and ranges refused, and a pending read abandoned; and whole frames, offscreen and the window's,
// asked for outside the render callback and inside it, while minimised, and refused on a worker (api.md, Readback; architecture.md,
// Graphics, Readback, and Testing). Engine tests run in a child each.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Handle 0, and the calls refused outside the render callback.

TEST(handle_0_reads_nothing_polls_failed_and_gives_no_data_silently) {
    CHECK_EQ_UINT(0, gfx_api->read_texture((cog_gfx_texture){}, nullptr).id);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll((cog_gfx_readback){}));
    cog_bytes data = gfx_api->readback_get_data((cog_gfx_readback){});
    CHECK_EQ_PTR(nullptr, data.ptr);
    CHECK_EQ_UINT(0, data.size);
    // Silently: the harness fails the test on any error logged.
    gfx_api->readback_close((cog_gfx_readback){});
}

TEST(a_read_outside_the_render_callback_returns_0_names_the_call_and_is_logged) {
    EXPECT_ERROR("gfx_api->read_texture: valid only inside the render callback");
    CHECK_EQ_UINT(0, gfx_api->read_texture((cog_gfx_texture){1}, nullptr).id);
    CHECK_EQ_STR("gfx_api->read_texture: valid only inside the render callback", core_api->get_last_error());
}

TEST(a_buffer_read_outside_the_render_callback_returns_0_names_the_call_and_is_logged) {
    EXPECT_ERROR("gfx_api->read_buffer: valid only inside the render callback");
    CHECK_EQ_UINT(0, gfx_api->read_buffer((cog_gfx_buffer){1}, 0, 4).id);
    CHECK_EQ_STR("gfx_api->read_buffer: valid only inside the render callback", core_api->get_last_error());
}

TEST(a_buffer_read_of_handle_0_returns_0_silently) {
    CHECK_EQ_UINT(0, gfx_api->read_buffer((cog_gfx_buffer){}, 0, 4).id);
}

// Advances *logs past a line starting with start and ending in " is stale", false if the next line is not one.
static bool past_stale(const char **logs, const char *start) {
    if (strncmp(*logs, start, strlen(start)) != 0) return false;
    const char *end = strstr(*logs, " is stale\n");
    if (end) *logs = end + strlen(" is stale\n");
    return end;
}

// The offscreen target cleared to red, black and white, at a width whose rows a copy pads.

static cog_vec4 clear;

static void render_clearing(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = clear}});
    gfx_api->pass_end();
    probe_read(target);
}

// The corners and the middle of a w by h target, each expected to read the bytes given.
#define EVERYWHERE(w, h, ...)                                                                                          \
    {0, 0, {__VA_ARGS__}}, {(w) - 1, 0, {__VA_ARGS__}}, {0, (h) - 1, {__VA_ARGS__}},                                   \
        {(w) - 1, (h) - 1, {__VA_ARGS__}}, {(w) / 2, (h) / 2, {__VA_ARGS__}}

static void check_clears(void) {
    clear = (cog_vec4){1, 0, 0, 1};
    PROBE(EVERYWHERE(70, 33, 0, 0, 255, 255));
    clear = (cog_vec4){0, 0, 0, 1};
    PROBE(EVERYWHERE(70, 33, 0, 0, 0, 255));
    clear = (cog_vec4){1, 1, 1, 1};
    PROBE(EVERYWHERE(70, 33, 255, 255, 255, 255));
}

static int body_clearing(void *) {
    check_clears();
    return 0;
}

TEST_CHILD(reads_the_offscreen_target) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {70, 33}}, body_clearing, nullptr));
}

TEST(the_offscreen_target_cleared_to_red_black_and_white_reads_back_exactly_in_bgra_order) {
    struct test_child child;
    SPAWN(reads_the_offscreen_target, &child);
    check_child(&child);
}

// The window's target, cleared to red.

// A 320 by 240 window has at least as many pixels at any scale.
static void check_window_cleared(void) {
    clear = (cog_vec4){1, 0, 0, 1};
    PROBE(EVERYWHERE(320, 240, SCREEN_BYTES(255, 0, 0)));
}

static int body_clearing_the_window(void *) {
    check_window_cleared();
    return 0;
}

TEST_CHILD(reads_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_clearing_the_window, nullptr));
}

TEST(the_windows_target_cleared_to_red_reads_back_exactly_in_the_screen_formats_order) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN_DRAWN(reads_the_window, &child);
    check_child(&child);
}

// Polled from PENDING to READY, offscreen in the step that started it, with data kept until closed.

static cog_gfx_readback started;
static cog_gfx_readback_state state_at_start;
static cog_bytes data_at_start = {.size = 1};
static cog_size size_at_start;

static void render_reading_once(void *, cog_gfx_texture target) {
    if (started.id) return;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 1, 0, 1}}});
    gfx_api->pass_end();
    started = gfx_api->read_texture(target, &(cog_gfx_texture_region){});
    state_at_start = gfx_api->readback_poll(started);
    data_at_start = gfx_api->readback_get_data(started);
    size_at_start = gfx_api->readback_get_size(started);
}

static const uint8_t green[4] = {0, 255, 0, 255};

static void check_polled(void) {
    CHECK(platform_api->test_step());
    CHECK(started.id != 0);
    CHECK_EQ_INT(COG_GFX_READBACK_PENDING, state_at_start);
    CHECK_EQ_PTR(nullptr, data_at_start.ptr);
    CHECK_EQ_UINT(0, data_at_start.size);
    CHECK_EQ_INT(4, size_at_start.w); // drawn, so known already
    // Offscreen, the step that started it waited for the GPU.
    CHECK_EQ_INT(COG_GFX_READBACK_READY, gfx_api->readback_poll(started));
    cog_bytes data = gfx_api->readback_get_data(started);
    CHECK_EQ_UINT(4 * 3 * 4, data.size);
    CHECK_EQ_INT(4, gfx_api->readback_get_size(started).w);
    CHECK_EQ_INT(3, gfx_api->readback_get_size(started).h);
    // Kept, unchanged, over later frames until closed.
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    cog_bytes later = gfx_api->readback_get_data(started);
    CHECK_EQ_PTR(data.ptr, later.ptr);
    CHECK_EQ_UINT(data.size, later.size);
    for (size_t i = 0; i < later.size; i += 4) CHECK(memcmp((const uint8_t *)later.ptr + i, green, 4) == 0);
    gfx_api->readback_close(started);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, gfx_api->readback_poll(started));
    CHECK_EQ_UINT(0, gfx_api->readback_get_data(started).size);
    gfx_api->readback_close(started);
}

static int body_polling(void *) {
    check_polled();
    return 0;
}

TEST_CHILD(polls_a_readback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_reading_once, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {4, 3}}, body_polling, nullptr));
}

TEST(a_readback_reads_pending_with_no_data_when_started_ready_once_its_step_returns_kept_until_closed_failed_after) {
    struct test_child child;
    SPAWN(polls_a_readback, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The closed readback's stale uses, logged, each naming the child's id.
    const char *logs = after_version(&child);
    CHECK(past_stale(&logs, "ERROR: gfx_api->readback_poll: readback 0x"));
    CHECK(past_stale(&logs, "ERROR: gfx_api->readback_get_data: readback 0x"));
    CHECK(past_stale(&logs, "ERROR: gfx_api->readback_close: readback 0x"));
    CHECK_EQ_STR("", logs);
}

// An RGBA8 texture, read as it was uploaded.

static const uint8_t pixels[2 * 2 * 4] = {255, 0, 0, 255, 0, 128, 0, 255, 0, 0, 64, 255, 1, 2, 3, 4};
static cog_gfx_texture rgba8;
static cog_gfx_readback texture_read;

static void render_reading_the_texture(void *, cog_gfx_texture) {
    if (!texture_read.id) texture_read = gfx_api->read_texture(rgba8, nullptr);
}

static void check_texture_read(void) {
    rgba8 = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                               .format = COG_GFX_FORMAT_RGBA8,
                                                               .size = {2, 2},
                                                               .data = COG_BYTES(pixels),
                                                           });
    // Uploaded at the step's start, and read in its render.
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_GFX_READBACK_READY, gfx_api->readback_poll(texture_read));
    cog_bytes data = gfx_api->readback_get_data(texture_read);
    CHECK_EQ_UINT(sizeof pixels, data.size);
    CHECK(memcmp(pixels, data.ptr, sizeof pixels) == 0);
    gfx_api->readback_close(texture_read);
    gfx_api->texture_destroy(rgba8);
}

static int body_reading_the_texture(void *) {
    check_texture_read();
    return 0;
}

TEST_CHILD(reads_an_rgba8_texture) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_reading_the_texture, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_reading_the_texture, nullptr));
}

TEST(an_rgba8_texture_reads_back_the_bytes_it_was_created_with) {
    struct test_child child;
    SPAWN(reads_an_rgba8_texture, &child);
    check_child(&child);
}

// Reads refused inside a pass and for a stale texture; handle 0 inside the render callback.

static char in_pass[96], of_stale[96], expected_stale[96];
static bool in_pass_0, stale_0, zero_0, zero_silent;

static void render_refused(void *, cog_gfx_texture target) {
    if (in_pass[0]) return;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0].texture = target});
    in_pass_0 = !gfx_api->read_texture(target, nullptr).id;
    snprintf(in_pass, sizeof in_pass, "%s", core_api->get_last_error());
    gfx_api->pass_end();
    cog_gfx_texture stale = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                               .format = COG_GFX_FORMAT_RGBA8,
                                                                               .size = {2, 2},
                                                                           });
    gfx_api->texture_destroy(stale);
    snprintf(expected_stale, sizeof expected_stale, "gfx_api->read_texture: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    stale_0 = !gfx_api->read_texture(stale, nullptr).id;
    snprintf(of_stale, sizeof of_stale, "%s", core_api->get_last_error());
    zero_0 = !gfx_api->read_texture((cog_gfx_texture){}, nullptr).id;
    zero_silent = strcmp(of_stale, core_api->get_last_error()) == 0;
}

static int body_stepping_once(void *) {
    platform_api->test_step();
    return 0;
}

TEST_CHILD(reads_in_a_pass_and_a_stale_texture) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_once, nullptr));
    CHECK(in_pass_0);
    CHECK_EQ_STR("gfx_api->read_texture: valid only outside passes: end the pass first", in_pass);
    CHECK(stale_0);
    CHECK_EQ_STR(expected_stale, of_stale);
    CHECK(zero_0);
    CHECK(zero_silent);
}

TEST(a_read_inside_a_pass_or_of_a_stale_texture_returns_0_and_is_logged_and_of_handle_0_returns_0_silently) {
    struct test_child child;
    SPAWN(reads_in_a_pass_and_a_stale_texture, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logs = after_version(&child);
    const char *pass = "ERROR: gfx_api->read_texture: valid only outside passes: end the pass first\n";
    CHECK(strncmp(logs, pass, strlen(pass)) == 0);
    logs += strlen(pass);
    CHECK(past_stale(&logs, "ERROR: gfx_api->read_texture: resource 0x"));
    CHECK_EQ_STR("", logs);
}

// The probe helper's failure.

static void probe_wrong(void) {
    clear = (cog_vec4){1, 0, 0, 1};
    PROBE({1, 2, {0, 0, 255, 255}}, {3, 1, {255, 0, 0, 255}});
}

static int body_probing_wrong(void *) {
    probe_wrong();
    return 0;
}

TEST_CHILD(probes_a_wrong_pixel) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    cog_test_run(&(cog_test_desc){.offscreen = true, .size = {4, 3}}, body_probing_wrong, nullptr);
}

TEST(the_probe_helper_fails_naming_the_point_and_both_colours) {
    struct test_child child;
    SPAWN(probes_a_wrong_pixel, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "the pixel at (3, 1) is (0, 0, 255, 255), not (255, 0, 0, 255)"));
    // The point that matched is not named.
    CHECK(!strstr(child.output, "(1, 2)"));
}

// ---- Regions, formats, depth and buffers, each read the next render starts, its bytes checked once its step returns.

// A read the next render starts: of the render's target's region, of texture's, or of buffer's range; and the readback
// it started, with the last error then.
typedef struct queued_read {
    bool screen;
    cog_gfx_texture texture;
    cog_gfx_texture_region region;
    cog_gfx_buffer buffer;
    uint64_t offset, size;
    cog_gfx_readback readback;
    char error[160]; // the last error once started
} queued_read;

static queued_read reads[24];
static uint32_t read_count;
static bool clear_screen;            // the target cleared to red before the reads
static cog_gfx_texture depth_target; // cleared to 0.25 before the reads, if any

static void render_reads(void *, cog_gfx_texture target) {
    if (clear_screen) {
        gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
        gfx_api->pass_end();
    }
    if (depth_target.id) {
        gfx_api->pass_begin(&(cog_gfx_pass){.depth = {.texture = depth_target, .clear = {0.25f}}});
        gfx_api->pass_end();
    }
    for (uint32_t i = 0; i < read_count; i++) {
        queued_read *r = &reads[i];
        if (r->readback.id) continue;
        if (r->buffer.id)
            r->readback = gfx_api->read_buffer(r->buffer, r->offset, r->size);
        else
            r->readback = gfx_api->read_texture(r->screen ? target : r->texture, &r->region);
        snprintf(r->error, sizeof r->error, "%s", core_api->get_last_error());
    }
}

// Queues a read for the next render: its index.
static uint32_t queue_read(queued_read r) {
    reads[read_count] = r;
    return read_count++;
}

static uint32_t read_region(cog_gfx_texture texture, cog_gfx_texture_region region) {
    return queue_read((queued_read){.texture = texture, .region = region});
}

// Bytes for a texture's data: seed, then each the next 13 on, 1 to 61, which no 16- or 32-bit float reads as infinite
// or NaN, so every format stores them as they are.
static void fill(uint8_t *bytes, size_t size, uint32_t seed) {
    for (size_t i = 0; i < size; i++) bytes[i] = (uint8_t)(1 + (seed + i * 13) % 61);
}

// Copies the w by h pixels of pixel_bytes at x, y of rows width pixels wide into region, tightly packed.
static void cut(const uint8_t *rows, size_t width, size_t pixel_bytes, size_t x, size_t y, size_t w, size_t h,
                uint8_t *region) {
    for (size_t row = 0; row < h; row++)
        memcpy(region + row * w * pixel_bytes, rows + ((y + row) * width + x) * pixel_bytes, w * pixel_bytes);
}

// Whether read i landed READY with exactly size bytes from want.
static bool read_gave(uint32_t i, const void *want, size_t size) {
    if (gfx_api->readback_poll(reads[i].readback) != COG_GFX_READBACK_READY) return false;
    cog_bytes data = gfx_api->readback_get_data(reads[i].readback);
    return data.size == size && memcmp(data.ptr, want, size) == 0;
}

static void close_reads(void) {
    for (uint32_t i = 0; i < read_count; i++) gfx_api->readback_close(reads[i].readback);
    read_count = 0;
}

static cog_gfx_texture texture_of(cog_gfx_texture_type type, cog_gfx_format format, cog_size size, uint32_t layers,
                                  uint32_t mips) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                               .type = type,
                                                               .format = format,
                                                               .size = size,
                                                               .layers = layers,
                                                               .mips = mips,
                                                           });
}

// A child running checks, whose CHECKs return from it, offscreen in a target of w by h pixels, 0 by 0 for the default,
// rendering with render.
#define OFFSCREEN_CHILD(child, render, w, h, checks)                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }                                                                                                                  \
    TEST_CHILD(child) {                                                                                                \
        cog_plugin_register_builtins();                                                                                \
        test_get_apis();                                                                                               \
        platform_api->on_render(render, nullptr);                                                                      \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {w, h}}, body_##checks, nullptr));    \
    }

// A mip, an array layer, a cube face and a 3D slice, each written whole by an update, read whole and in part; and a
// part of the screen cleared to red, in BGRA order.

static void check_regions(void) {
    uint8_t mip1[4 * 3 * 4], layer2[5 * 3 * 4], face3[4 * 4 * 4], slice2[4 * 4 * 4], part[4 * 4 * 4];
    fill(mip1, sizeof mip1, 1);
    fill(layer2, sizeof layer2, 2);
    fill(face3, sizeof face3, 3);
    fill(slice2, sizeof slice2, 4);
    cog_gfx_texture mips = texture_of(COG_GFX_TEXTURE_2D, COG_GFX_FORMAT_RGBA8, (cog_size){8, 6}, 1, 3);
    cog_gfx_texture array = texture_of(COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_FORMAT_RGBA8, (cog_size){5, 3}, 3, 1);
    cog_gfx_texture cube = texture_of(COG_GFX_TEXTURE_CUBE, COG_GFX_FORMAT_RGBA8, (cog_size){4, 4}, 6, 1);
    cog_gfx_texture volume = texture_of(COG_GFX_TEXTURE_3D, COG_GFX_FORMAT_RGBA8, (cog_size){4, 4}, 4, 1);
    gfx_api->texture_update(mips, &(cog_gfx_texture_region){.mip = 1}, COG_BYTES(mip1));
    gfx_api->texture_update(array, &(cog_gfx_texture_region){.layer = 2, .size = {5, 3}}, COG_BYTES(layer2));
    gfx_api->texture_update(cube, &(cog_gfx_texture_region){.layer = 3}, COG_BYTES(face3));
    gfx_api->texture_update(volume, &(cog_gfx_texture_region){.layer = 2}, COG_BYTES(slice2));
    uint32_t whole_mip = read_region(mips, (cog_gfx_texture_region){.mip = 1});
    uint32_t part_mip = read_region(mips, (cog_gfx_texture_region){.mip = 1, .x = 1, .y = 1, .size = {2, 2}});
    uint32_t whole_layer = read_region(array, (cog_gfx_texture_region){.layer = 2});
    uint32_t part_layer = read_region(array, (cog_gfx_texture_region){.layer = 2, .x = 2, .y = 1, .size = {3, 2}});
    uint32_t whole_face = read_region(cube, (cog_gfx_texture_region){.layer = 3});
    uint32_t part_slice = read_region(volume, (cog_gfx_texture_region){.layer = 2, .x = 1, .size = {3, 4}});
    uint32_t screen = queue_read((queued_read){.screen = true, .region = {.x = 1, .y = 1, .size = {2, 2}}});
    clear_screen = true;
    // Uploaded and written at the step's start, then read in its render.
    CHECK(platform_api->test_step());
    CHECK(read_gave(whole_mip, mip1, sizeof mip1));
    cut(mip1, 4, 4, 1, 1, 2, 2, part);
    CHECK(read_gave(part_mip, part, 2 * 2 * 4));
    CHECK(read_gave(whole_layer, layer2, sizeof layer2));
    cut(layer2, 5, 4, 2, 1, 3, 2, part);
    CHECK(read_gave(part_layer, part, 3 * 2 * 4));
    CHECK(read_gave(whole_face, face3, sizeof face3));
    cut(slice2, 4, 4, 1, 0, 3, 4, part);
    CHECK(read_gave(part_slice, part, 3 * 4 * 4));
    const uint8_t red[] = {0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255};
    CHECK(read_gave(screen, red, sizeof red));
    CHECK_EQ_INT(2, gfx_api->readback_get_size(reads[screen].readback).w);
    close_reads();
}

OFFSCREEN_CHILD(reads_regions, render_reads, 6, 5, check_regions)

TEST(regions_of_a_mip_an_array_layer_a_cube_face_a_3d_slice_and_the_screen_read_back_their_bytes_rows_packed) {
    struct test_child child;
    SPAWN(reads_regions, &child);
    check_child(&child);
}

// Every uncompressed colour format, read as stored; a DEPTH32F depth attachment cleared to 0.25, whole and in part.

static const cog_gfx_format color_formats[] = {
    COG_GFX_FORMAT_R8,      COG_GFX_FORMAT_RG8,     COG_GFX_FORMAT_RGBA8,  COG_GFX_FORMAT_RGBA8_SRGB,
    COG_GFX_FORMAT_BGRA8,   COG_GFX_FORMAT_BGRA8_SRGB, COG_GFX_FORMAT_RGB10A2, COG_GFX_FORMAT_R16F,
    COG_GFX_FORMAT_RG16F,   COG_GFX_FORMAT_RGBA16F, COG_GFX_FORMAT_R32F,   COG_GFX_FORMAT_RG32F,
    COG_GFX_FORMAT_RGBA32F, COG_GFX_FORMAT_R32U,
};
constexpr uint32_t color_format_count = sizeof color_formats / sizeof color_formats[0];

static void check_formats(void) {
    static uint8_t stored[color_format_count][3 * 2 * 16];
    size_t sizes[color_format_count];
    for (uint32_t i = 0; i < color_format_count; i++) {
        sizes[i] = 3 * 2 * cog_gfx_pixel_bytes(color_formats[i]);
        fill(stored[i], sizes[i], i);
        cog_gfx_texture texture = gfx_api->texture_create(
            core_api->new_resource_id(),
            &(cog_gfx_texture_desc){.format = color_formats[i], .size = {3, 2}, .data = {stored[i], sizes[i]}});
        read_region(texture, (cog_gfx_texture_region){});
    }
    depth_target = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                                       .format = COG_GFX_FORMAT_DEPTH32F,
                                                                       .size = {5, 3},
                                                                       .render_target = true,
                                                                   });
    uint32_t whole_depth = read_region(depth_target, (cog_gfx_texture_region){});
    uint32_t part_depth = read_region(depth_target, (cog_gfx_texture_region){.x = 1, .y = 1, .size = {3, 2}});
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < color_format_count; i++) {
        if (read_gave(i, stored[i], sizes[i])) continue;
        char message[64];
        snprintf(message, sizeof message, "%s did not read back as stored", cog_gfx_format_name(color_formats[i]));
        CHECK_EQ_STR("", message);
    }
    float quarters[5 * 3];
    for (int i = 0; i < 5 * 3; i++) quarters[i] = 0.25f;
    CHECK(read_gave(whole_depth, quarters, 5 * 3 * sizeof(float)));
    CHECK(read_gave(part_depth, quarters, 3 * 2 * sizeof(float)));
    close_reads();
}

OFFSCREEN_CHILD(reads_formats, render_reads, 0, 0, check_formats)

TEST(every_uncompressed_colour_format_reads_back_as_stored_and_a_depth32f_attachment_cleared_to_a_quarter_reads_it) {
    struct test_child child;
    SPAWN(reads_formats, &child);
    check_child(&child);
}

// A read between two passes, which shows the first's red and not the second's blue.

static cog_gfx_readback between, after;

static void render_two_passes(void *, cog_gfx_texture target) {
    if (between.id) return;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    gfx_api->pass_end();
    between = gfx_api->read_texture(target, nullptr);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}});
    gfx_api->pass_end();
    after = gfx_api->read_texture(target, nullptr);
}

// Whether readback is READY with every pixel of size bytes in pixel's.
static bool every_pixel(cog_gfx_readback readback, size_t size, const uint8_t pixel[4]) {
    if (gfx_api->readback_poll(readback) != COG_GFX_READBACK_READY) return false;
    cog_bytes data = gfx_api->readback_get_data(readback);
    if (data.size != size) return false;
    for (size_t i = 0; i < size; i += 4)
        if (memcmp((const uint8_t *)data.ptr + i, pixel, 4) != 0) return false;
    return true;
}

static void check_between_passes(void) {
    CHECK(platform_api->test_step());
    const uint8_t red[] = {0, 0, 255, 255}, blue[] = {255, 0, 0, 255};
    CHECK(every_pixel(between, 3 * 2 * 4, red));
    CHECK(every_pixel(after, 3 * 2 * 4, blue));
    gfx_api->readback_close(between);
    gfx_api->readback_close(after);
}

OFFSCREEN_CHILD(reads_between_passes, render_two_passes, 3, 2, check_between_passes)

TEST(a_read_between_two_passes_shows_the_first_passs_pixels_and_not_the_seconds) {
    struct test_child child;
    SPAWN(reads_between_passes, &child);
    check_child(&child);
}

// A buffer's range and the whole of it; the range polled and read from a job, on a worker where there are workers.

typedef struct job_read {
    cog_gfx_readback readback;
    cog_gfx_readback_state state;
    uint8_t data[64];
    size_t size;
    uint32_t thread;
} job_read;

static bool read_in_job(void *payload, uint32_t) {
    job_read *j = payload;
    j->state = gfx_api->readback_poll(j->readback);
    cog_bytes data = gfx_api->readback_get_data(j->readback);
    j->size = data.size;
    if (data.size <= sizeof j->data) memcpy(j->data, data.ptr, data.size);
    j->thread = core_api->job_get_thread_index();
    return true;
}

static void check_buffer(void) {
    uint8_t contents[64];
    fill(contents, sizeof contents, 5);
    cog_gfx_buffer buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, COG_BYTES(contents));
    uint32_t range = queue_read((queued_read){.buffer = buffer, .offset = 8, .size = 20});
    uint32_t whole = queue_read((queued_read){.buffer = buffer, .size = sizeof contents});
    CHECK(platform_api->test_step());
    CHECK(read_gave(range, contents + 8, 20));
    CHECK(read_gave(whole, contents, sizeof contents));
    CHECK_EQ_INT(0, gfx_api->readback_get_size(reads[whole].readback).w); // no pixels
    job_read in_job = {.readback = reads[range].readback};
    cog_job job = core_api->job_run(read_in_job, &in_job, 1, COG_JOB_HIGH);
    // Where there are workers, one runs it, the main thread waiting on its being done.
    if (core_api->job_get_worker_count()) {
        while (!core_api->job_is_done(job)) {}
        CHECK(in_job.thread != 0);
    } else {
        core_api->job_wait(job);
    }
    core_api->job_release(job);
    CHECK_EQ_INT(COG_GFX_READBACK_READY, in_job.state);
    CHECK_EQ_UINT(20, in_job.size);
    CHECK(memcmp(in_job.data, contents + 8, 20) == 0);
    close_reads();
}

OFFSCREEN_CHILD(reads_a_buffer, render_reads, 0, 0, check_buffer)

TEST(a_buffers_range_reads_back_its_bytes_the_same_polled_and_read_from_a_job) {
    struct test_child child;
    SPAWN(reads_a_buffer, &child);
    check_child(&child);
}

// Textures and regions refused, each returning 0 with the last error set and logged.

static cog_gfx_texture bc1, depth16, stencil, msaa, plain;

// The end of a format's refusal.
#define ONLY_READ "only uncompressed colour formats and DEPTH32F are"

static const struct {
    const cog_gfx_texture *texture;
    cog_gfx_texture_region region;
    const char *error;
} texture_refusals[] = {
    {&bc1, {}, "gfx_api->read_texture: the texture is BC1, a format not read back: " ONLY_READ},
    {&depth16, {}, "gfx_api->read_texture: the texture is DEPTH16, a format not read back: " ONLY_READ},
    {&stencil, {}, "gfx_api->read_texture: the texture is DEPTH24_STENCIL8, a format not read back: " ONLY_READ},
    {&msaa, {}, "gfx_api->read_texture: the texture is multisampled, which is not read back: read its resolve texture"},
    {&plain, {.mip = 2}, "gfx_api->read_texture: region->mip 2 is past the texture's 2 mips"},
    {&plain, {.layer = 1}, "gfx_api->read_texture: region->layer 1 is past the 1 layers of mip 0"},
    {&plain, {.x = 3, .size = {2, 2}}, "gfx_api->read_texture: region {3, 0, 2, 2} is outside mip 0's {4, 4}"},
    {&plain, {.mip = 1, .y = 2, .size = {1, 1}}, "gfx_api->read_texture: region {0, 2, 1, 1} is outside mip 1's {2, 2}"},
    {&plain, {.x = 1, .y = 1}, "gfx_api->read_texture: region's size is {0, 0}, the whole mip, from {1, 1}, not {0, 0}"},
};
constexpr uint32_t texture_refusal_count = sizeof texture_refusals / sizeof texture_refusals[0];

static cog_gfx_texture render_target_of(cog_gfx_format format, uint32_t samples) {
    return gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                               .format = format,
                                                               .size = {4, 4},
                                                               .samples = samples,
                                                               .render_target = true,
                                                           });
}

static void check_texture_refusals(void) {
    static const uint8_t block[8] = {};
    bc1 = gfx_api->texture_create(core_api->new_resource_id(), &(cog_gfx_texture_desc){
                                                             .format = COG_GFX_FORMAT_BC1,
                                                             .size = {4, 4},
                                                             .data = COG_BYTES(block),
                                                         });
    depth16 = render_target_of(COG_GFX_FORMAT_DEPTH16, 1);
    stencil = render_target_of(COG_GFX_FORMAT_DEPTH24_STENCIL8, 1);
    msaa = render_target_of(COG_GFX_FORMAT_RGBA8, 4);
    plain = texture_of(COG_GFX_TEXTURE_2D, COG_GFX_FORMAT_RGBA8, (cog_size){4, 4}, 1, 2);
    for (uint32_t i = 0; i < texture_refusal_count; i++)
        read_region(*texture_refusals[i].texture, texture_refusals[i].region);
    CHECK(platform_api->test_step());
    for (uint32_t i = 0; i < texture_refusal_count; i++) {
        CHECK_EQ_UINT(0, reads[i].readback.id);
        CHECK_EQ_STR(texture_refusals[i].error, reads[i].error);
    }
    read_count = 0;
}

OFFSCREEN_CHILD(refuses_textures, render_reads, 0, 0, check_texture_refusals)

// Each error's line as logged, "ERROR: " and the error, in order, written into log.
#define LOGGED(errors, count, log)                                                                                     \
    do {                                                                                                               \
        size_t at_ = 0;                                                                                                \
        for (uint32_t i_ = 0; i_ < (count); i_++)                                                                      \
            at_ += (size_t)snprintf((log) + at_, sizeof(log) - at_, "ERROR: %s\n", (errors)[i_].error);               \
    } while (0)

TEST(a_read_of_a_compressed_depth16_depth24_stencil8_or_multisampled_texture_or_outside_its_level_returns_0_logged) {
    struct test_child child;
    SPAWN(refuses_textures, &child);
    CHECK_EQ_INT(0, child.exit_code);
    char log[2048];
    LOGGED(texture_refusals, texture_refusal_count, log);
    // A device without BC compression, as a phone's GPU may be, logs the BC1 texture's failure first.
    const char *output = after_version(&child);
    static const char lacks_bc[] = ": the device lacks texture-compression-bc, which BC1 needs\n";
    const char *lacks = strstr(output, lacks_bc);
    if (lacks && strncmp(output, "ERROR: texture 0x", 17) == 0 && !memchr(output, '\n', (size_t)(lacks - output)))
        output = lacks + strlen(lacks_bc);
    CHECK_EQ_STR(log, output);
}

// Buffer ranges refused, each returning 0 with the last error set and logged: inside a pass, past the end, off
// multiples of 4; and handle 0, silently.

static const struct {
    bool in_pass;
    uint64_t offset, size;
    const char *error;
} buffer_refusals[] = {
    {true, 0, 4, "gfx_api->read_buffer: valid only outside passes: end the pass first"},
    {false, 60, 8, "gfx_api->read_buffer: a range of 8 bytes at 60 runs past the buffer's 64"},
    {false, 2, 4, "gfx_api->read_buffer: a range of 4 bytes at 2: both must be multiples of 4, the size above 0"},
    {false, 0, 6, "gfx_api->read_buffer: a range of 6 bytes at 0: both must be multiples of 4, the size above 0"},
    {false, 0, 0, "gfx_api->read_buffer: a range of 0 bytes at 0: both must be multiples of 4, the size above 0"},
};
constexpr uint32_t buffer_refusal_count = sizeof buffer_refusals / sizeof buffer_refusals[0];

static cog_gfx_buffer refused_buffer;
static char buffer_errors[buffer_refusal_count][128];
static bool buffer_reads_0, zero_buffer_silent;

static void render_refusing_buffers(void *, cog_gfx_texture target) {
    if (!refused_buffer.id || buffer_errors[0][0]) return;
    buffer_reads_0 = true;
    for (uint32_t i = 0; i < buffer_refusal_count; i++) {
        if (buffer_refusals[i].in_pass) gfx_api->pass_begin(&(cog_gfx_pass){.color[0].texture = target});
        buffer_reads_0 &= !gfx_api->read_buffer(refused_buffer, buffer_refusals[i].offset, buffer_refusals[i].size).id;
        snprintf(buffer_errors[i], sizeof buffer_errors[i], "%s", core_api->get_last_error());
        if (buffer_refusals[i].in_pass) gfx_api->pass_end();
    }
    buffer_reads_0 &= !gfx_api->read_buffer((cog_gfx_buffer){}, 0, 4).id;
    zero_buffer_silent = strcmp(buffer_errors[buffer_refusal_count - 1], core_api->get_last_error()) == 0;
}

static void check_buffer_refusals(void) {
    uint8_t contents[64] = {};
    refused_buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, COG_BYTES(contents));
    CHECK(platform_api->test_step());
    CHECK(buffer_reads_0);
    for (uint32_t i = 0; i < buffer_refusal_count; i++) CHECK_EQ_STR(buffer_refusals[i].error, buffer_errors[i]);
    CHECK(zero_buffer_silent);
}

OFFSCREEN_CHILD(refuses_buffer_ranges, render_refusing_buffers, 0, 0, check_buffer_refusals)

TEST(a_buffer_read_in_a_pass_past_the_end_or_off_multiples_of_4_returns_0_logged_and_of_handle_0_returns_0_silently) {
    struct test_child child;
    SPAWN(refuses_buffer_ranges, &child);
    CHECK_EQ_INT(0, child.exit_code);
    char log[1024];
    LOGGED(buffer_refusals, buffer_refusal_count, log);
    CHECK_EQ_STR(log, after_version(&child));
}

// A pending read closed: its staging buffer is held until its copy completes, then freed, and its handle is stale.

static uint32_t staged_before, staged_while_pending, staged_after_close;
static cog_gfx_readback_state closed_state = COG_GFX_READBACK_PENDING;

static void render_abandoning(void *, cog_gfx_texture target) {
    if (closed_state != COG_GFX_READBACK_PENDING) return;
    staged_before = cog_gfx_staging_buffer_count();
    cog_gfx_readback readback = gfx_api->read_texture(target, nullptr);
    staged_while_pending = cog_gfx_staging_buffer_count();
    gfx_api->readback_close(readback);
    staged_after_close = cog_gfx_staging_buffer_count();
    closed_state = gfx_api->readback_poll(readback);
}

static void check_abandoned(void) {
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, staged_before);
    CHECK_EQ_UINT(1, staged_while_pending);
    // Closing leaves the copy to complete, and its step waited for it.
    CHECK_EQ_UINT(1, staged_after_close);
    CHECK_EQ_UINT(0, cog_gfx_staging_buffer_count());
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, closed_state);
}

OFFSCREEN_CHILD(abandons_a_read, render_abandoning, 0, 0, check_abandoned)

TEST(a_pending_read_closed_frees_its_staging_buffer_once_its_copy_completes_and_its_handle_polls_failed_and_stale) {
    struct test_child child;
    SPAWN(abandons_a_read, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logs = after_version(&child);
    CHECK(past_stale(&logs, "ERROR: gfx_api->readback_poll: readback 0x"));
    CHECK_EQ_STR("", logs);
}

// Whole frames: one asked for in the body and one inside the render callback, before anything is drawn, each reading
// what read_texture gives of the target once the callback has drawn all it draws but the pass it leaves begun.

static struct {
    bool wanted;                      // the next render starts both
    cog_gfx_readback frame_readback;  // read_frame's, asked for as the render starts
    cog_gfx_readback target_readback; // read_texture's of the target, as the render ends
} started_reads;

static void render_framed(void *, cog_gfx_texture target) {
    if (started_reads.wanted) started_reads.frame_readback = gfx_api->read_frame();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}});
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    gfx_api->pass_end();
    if (started_reads.wanted) started_reads.target_readback = gfx_api->read_texture(target, nullptr);
    started_reads.wanted = false;
    // Left begun, for the frame's end to end.
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .keep = true}});
}

// Returns from the checks, the test failed unless the window is occluded, where readback does not land READY.
#define STEP_UNTIL_LANDED(readback)                                                                                    \
    do {                                                                                                               \
        if (!probe_step_until_landed(&(readback), __FILE__, __LINE__)) return;                                         \
    } while (0)

static void check_frames(void) {
    cog_gfx_readback frame_readback = gfx_api->read_frame();
    CHECK(frame_readback.id != 0);
    CHECK_EQ_INT(COG_GFX_READBACK_PENDING, gfx_api->readback_poll(frame_readback));
    CHECK_EQ_INT(0, gfx_api->readback_get_size(frame_readback).w);
    started_reads.wanted = true;
    STEP_UNTIL_LANDED(frame_readback);
    STEP_UNTIL_LANDED(started_reads.frame_readback);
    STEP_UNTIL_LANDED(started_reads.target_readback);
    CHECK_EQ_UINT(0, cog_gfx_staging_buffer_count());
    cog_size size = gfx_api->readback_get_size(started_reads.target_readback);
    cog_bytes want = gfx_api->readback_get_data(started_reads.target_readback);
    CHECK(size.w > 0 && size.h > 0);
    const uint8_t red[] = {SCREEN_BYTES(255, 0, 0)};
    CHECK(every_pixel(started_reads.target_readback, (size_t)size.w * (size_t)size.h * 4, red));
    cog_gfx_readback frames[] = {frame_readback, started_reads.frame_readback};
    for (int i = 0; i < 2; i++) {
        cog_size got = gfx_api->readback_get_size(frames[i]);
        cog_bytes data = gfx_api->readback_get_data(frames[i]);
        CHECK(got.w == size.w && got.h == size.h && data.size == want.size);
        CHECK(memcmp(data.ptr, want.ptr, want.size) == 0);
        gfx_api->readback_close(frames[i]);
    }
    gfx_api->readback_close(started_reads.target_readback);
    // With no render callback of the game's, the default one's frame is read as well.
    platform_api->on_render(nullptr, nullptr);
    frame_readback = gfx_api->read_frame();
    STEP_UNTIL_LANDED(frame_readback);
    CHECK_EQ_INT(size.w, gfx_api->readback_get_size(frame_readback).w);
    gfx_api->readback_close(frame_readback);
}

// A width whose rows a copy pads.
OFFSCREEN_CHILD(reads_frames, render_framed, 70, 33, check_frames)

TEST(a_frame_asked_for_anywhere_reads_the_whole_target_as_the_frame_ends_whatever_renders_it) {
    struct test_child child;
    SPAWN(reads_frames, &child);
    check_child(&child);
}

static uint64_t frames_drawn;

static void render_counted(void *, cog_gfx_texture target) {
    frames_drawn++;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    gfx_api->pass_end();
}

static void check_minimised_frame(void) {
    platform_api->test_window_minimize(true);
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, frames_drawn);
    cog_gfx_readback frame_readback = gfx_api->read_frame();
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, frames_drawn);
    const uint8_t red[] = {SCREEN_BYTES(255, 0, 0)};
    CHECK(every_pixel(frame_readback, 5 * 3 * 4, red));
    gfx_api->readback_close(frame_readback);
}

OFFSCREEN_CHILD(reads_a_minimised_frame, render_counted, 5, 3, check_minimised_frame)

TEST(a_minimised_run_renders_only_the_frame_asked_for) {
    struct test_child child;
    SPAWN(reads_a_minimised_frame, &child);
    check_child(&child);
}

TEST_CHILD(reads_the_windows_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_framed, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_check_frames, nullptr));
}

TEST(a_windows_frame_asked_for_reads_what_the_window_shows) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN_DRAWN(reads_the_windows_frames, &child);
    check_child(&child);
}

static bool read_frame_in_job(void *payload, uint32_t) {
    *(cog_gfx_readback *)payload = gfx_api->read_frame();
    return true;
}

TEST(a_frame_asked_for_on_a_worker_returns_0_and_is_logged) {
    if (!core_api->job_get_worker_count()) SKIP("single-thread mode has no worker");
    EXPECT_ERROR("gfx_api->read_frame: valid only on the main thread");
    cog_gfx_readback readback = {1};
    cog_job job = core_api->job_run(read_frame_in_job, &readback, 1, COG_JOB_HIGH);
    while (!core_api->job_is_done(job)) {}
    core_api->job_release(job);
    CHECK_EQ_UINT(0, readback.id);
}
