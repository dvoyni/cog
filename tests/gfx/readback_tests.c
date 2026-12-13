// Texture readback: the offscreen target, the window's and an RGBA8 texture read back exactly, polled from PENDING to
// READY, data kept until closed, reads refused outside the render callback, inside a pass and for stale textures,
// handle 0, and the probe helper's failures (api.md, Readback; architecture.md, Graphics, Readback, and Testing).
// Engine tests run in a child each.

#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Handle 0, and the calls refused outside the render callback.

TEST(handle_0_reads_nothing_polls_failed_and_gives_no_data_silently) {
    CHECK_EQ_UINT(0, cog_gfx_read_texture((cog_gfx_texture){}, nullptr).id);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, cog_gfx_readback_poll((cog_gfx_readback){}));
    cog_bytes data = cog_gfx_readback_get_data((cog_gfx_readback){});
    CHECK_EQ_PTR(nullptr, data.ptr);
    CHECK_EQ_UINT(0, data.size);
    // Silently: the harness fails the test on any error logged.
    cog_gfx_readback_close((cog_gfx_readback){});
}

TEST(a_read_outside_the_render_callback_returns_0_names_the_call_and_is_logged) {
    EXPECT_ERROR("cog_gfx_read_texture: valid only inside the render callback");
    CHECK_EQ_UINT(0, cog_gfx_read_texture((cog_gfx_texture){1}, nullptr).id);
    CHECK_EQ_STR("cog_gfx_read_texture: valid only inside the render callback", cog_get_last_error());
}

#if TARGET_OS_OSX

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
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = clear}});
    cog_gfx_pass_end();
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
    cog_on_render(render_clearing, nullptr);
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
    PROBE(EVERYWHERE(320, 240, 0, 0, 255, 255));
}

static int body_clearing_the_window(void *) {
    check_window_cleared();
    return 0;
}

TEST_CHILD(reads_the_window) {
    cog_on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_clearing_the_window, nullptr));
}

TEST(the_windows_target_cleared_to_red_reads_back_exactly_in_bgra_order) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN_DRAWN(reads_the_window, &child);
    check_child(&child);
}

// Polled from PENDING to READY, offscreen in the step that started it, with data kept until closed.

static cog_gfx_readback started;
static cog_gfx_readback_state state_at_start;
static cog_bytes data_at_start = {.size = 1};

static void render_reading_once(void *, cog_gfx_texture target) {
    if (started.id) return;
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 1, 0, 1}}});
    cog_gfx_pass_end();
    started = cog_gfx_read_texture(target, &(cog_gfx_texture_region){});
    state_at_start = cog_gfx_readback_poll(started);
    data_at_start = cog_gfx_readback_get_data(started);
}

static const uint8_t green[4] = {0, 255, 0, 255};

static void check_polled(void) {
    CHECK(cog_test_step());
    CHECK(started.id != 0);
    CHECK_EQ_INT(COG_GFX_READBACK_PENDING, state_at_start);
    CHECK_EQ_PTR(nullptr, data_at_start.ptr);
    CHECK_EQ_UINT(0, data_at_start.size);
    // Offscreen, the step that started it waited for the GPU.
    CHECK_EQ_INT(COG_GFX_READBACK_READY, cog_gfx_readback_poll(started));
    cog_bytes data = cog_gfx_readback_get_data(started);
    CHECK_EQ_UINT(4 * 3 * 4, data.size);
    // Kept, unchanged, over later frames until closed.
    for (int i = 0; i < 3; i++) CHECK(cog_test_step());
    cog_bytes later = cog_gfx_readback_get_data(started);
    CHECK_EQ_PTR(data.ptr, later.ptr);
    CHECK_EQ_UINT(data.size, later.size);
    for (size_t i = 0; i < later.size; i += 4) CHECK(memcmp((const uint8_t *)later.ptr + i, green, 4) == 0);
    cog_gfx_readback_close(started);
    CHECK_EQ_INT(COG_GFX_READBACK_FAILED, cog_gfx_readback_poll(started));
    CHECK_EQ_UINT(0, cog_gfx_readback_get_data(started).size);
    cog_gfx_readback_close(started);
}

static int body_polling(void *) {
    check_polled();
    return 0;
}

TEST_CHILD(polls_a_readback) {
    cog_on_render(render_reading_once, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {4, 3}}, body_polling, nullptr));
}

TEST(a_readback_reads_pending_with_no_data_when_started_ready_once_its_step_returns_kept_until_closed_failed_after) {
    struct test_child child;
    SPAWN(polls_a_readback, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The closed readback's stale uses, logged, each naming the child's id.
    const char *logs = after_version(&child);
    CHECK(past_stale(&logs, "ERROR: cog_gfx_readback_poll: readback 0x"));
    CHECK(past_stale(&logs, "ERROR: cog_gfx_readback_get_data: readback 0x"));
    CHECK(past_stale(&logs, "ERROR: cog_gfx_readback_close: readback 0x"));
    CHECK_EQ_STR("", logs);
}

// An RGBA8 texture, read as it was uploaded.

static const uint8_t pixels[2 * 2 * 4] = {255, 0, 0, 255, 0, 128, 0, 255, 0, 0, 64, 255, 1, 2, 3, 4};
static cog_gfx_texture rgba8;
static cog_gfx_readback texture_read;

static void render_reading_the_texture(void *, cog_gfx_texture) {
    if (!texture_read.id) texture_read = cog_gfx_read_texture(rgba8, nullptr);
}

static void check_texture_read(void) {
    rgba8 = cog_gfx_texture_create(cog_new_resource_id(), &(cog_gfx_texture_desc){
                                                              .format = COG_GFX_FORMAT_RGBA8,
                                                              .size = {2, 2},
                                                              .data = COG_BYTES(pixels),
                                                          });
    // Uploaded at the step's start, and read in its render.
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_GFX_READBACK_READY, cog_gfx_readback_poll(texture_read));
    cog_bytes data = cog_gfx_readback_get_data(texture_read);
    CHECK_EQ_UINT(sizeof pixels, data.size);
    CHECK(memcmp(pixels, data.ptr, sizeof pixels) == 0);
    cog_gfx_readback_close(texture_read);
    cog_gfx_texture_destroy(rgba8);
}

static int body_reading_the_texture(void *) {
    check_texture_read();
    return 0;
}

TEST_CHILD(reads_an_rgba8_texture) {
    cog_on_render(render_reading_the_texture, nullptr);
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
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0].texture = target});
    in_pass_0 = !cog_gfx_read_texture(target, nullptr).id;
    snprintf(in_pass, sizeof in_pass, "%s", cog_get_last_error());
    cog_gfx_pass_end();
    cog_gfx_texture stale = cog_gfx_texture_create(cog_new_resource_id(), &(cog_gfx_texture_desc){
                                                                              .format = COG_GFX_FORMAT_RGBA8,
                                                                              .size = {2, 2},
                                                                          });
    cog_gfx_texture_destroy(stale);
    snprintf(expected_stale, sizeof expected_stale, "cog_gfx_read_texture: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    stale_0 = !cog_gfx_read_texture(stale, nullptr).id;
    snprintf(of_stale, sizeof of_stale, "%s", cog_get_last_error());
    zero_0 = !cog_gfx_read_texture((cog_gfx_texture){}, nullptr).id;
    zero_silent = strcmp(of_stale, cog_get_last_error()) == 0;
}

static int body_stepping_once(void *) {
    cog_test_step();
    return 0;
}

TEST_CHILD(reads_in_a_pass_and_a_stale_texture) {
    cog_on_render(render_refused, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_once, nullptr));
    CHECK(in_pass_0);
    CHECK_EQ_STR("cog_gfx_read_texture: valid only outside passes: end the pass first", in_pass);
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
    const char *pass = "ERROR: cog_gfx_read_texture: valid only outside passes: end the pass first\n";
    CHECK(strncmp(logs, pass, strlen(pass)) == 0);
    logs += strlen(pass);
    CHECK(past_stale(&logs, "ERROR: cog_gfx_read_texture: resource 0x"));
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
    cog_on_render(render_clearing, nullptr);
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

#endif
