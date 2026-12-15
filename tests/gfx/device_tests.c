// The device and the window's surface under cog_run: the screen format, the render callback's target cleared by a
// pass, passes refused outside the render callback, given a stale texture or begun twice, a device or surface that
// cannot be made, and the surface dropped and made again on the same device, as Android's native window goes and comes
// (api.md, Handles and formats, Passes; architecture.md, Graphics, Window and Errors), each in a child.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include "platform/linux/wayland.h"
#include "platform/linux/x11.h"
#endif

// Passes refused outside the render callback.

// Begins a pass from the first update, keeping the last error it set.
static char refused_with[96];

static void update_beginning_a_pass(void *) {
    cog_gfx_pass_begin(&(cog_gfx_pass){});
    snprintf(refused_with, sizeof refused_with, "%s", cog_get_last_error());
    cog_quit();
}

TEST_CHILD(begins_a_pass_from_the_update) {
    cog_on_update(update_beginning_a_pass, nullptr);
    cog_run();
    CHECK_EQ_STR("cog_gfx_pass_begin: valid only inside the render callback", refused_with);
}

TEST(a_pass_begun_from_the_update_does_nothing_sets_the_last_error_and_is_logged) {
    struct test_child child;
    SPAWN(begins_a_pass_from_the_update, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_gfx_pass_begin: valid only inside the render callback\n", after_version(&child));
}

// The screen format.

// Read by the update before the setter's, and by the first that reads the window created.
static cog_gfx_format format_before_setter = COG_GFX_FORMAT_RGBA32F, format_once_created;

static void update_reading_the_format(void *) {
    updates++;
    if (updates == 1) {
        format_before_setter = cog_gfx_get_screen_format();
        cog_set_window_title("cog");
    } else if (cog_is_window_created()) {
        format_once_created = cog_gfx_get_screen_format();
        cog_quit();
    }
}

TEST_CHILD(reads_the_screen_format) {
    cog_on_update(update_reading_the_format, nullptr);
    cog_run();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, format_before_setter);
    CHECK_EQ_INT(COG_GFX_FORMAT_BGRA8_SRGB, format_once_created);
}

TEST(the_screen_format_is_none_before_the_window_and_bgra8_srgb_in_the_update_after_it_opened) {
    SKIP_IF_WEB_LACKS(1616);
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_screen_format, &child);
    check_child(&child);
}

// The render callback's target, cleared.

// Whether quit_if_occluded ended the run. Kept from that frame on, since a later frame's acquire, before the run ends,
// may find the window shown again.
static bool ended_occluded;

// Whether the test's own callback ended the run, its work done, before any occlusion did.
static bool test_ended;

// Ends the run from a test's callback, its work done.
static void end_run(void) {
    test_ended = true;
    cog_quit();
}

// On the main thread, at step 2: ends the run where wgpu reported the window occluded at the last acquire, since an
// occluded window is not drawn. A run the test already ended stays drawn, though a later frame finds it occluded.
static void quit_if_occluded(void *) {
    if (!cog_gfx_window_occluded || test_ended) return;
    ended_occluded = true;
    cog_quit();
}

// Opens the window from the first update, and has each frame end the run once the window is occluded.
static void update_opening(void *) {
    if (updates++ == 0) cog_set_window_title("cog");
    cog_loop_queue(quit_if_occluded, nullptr, 0);
}

// Renders counted, by the render callbacks.
static uint64_t renders;

// Runs with the window open; false where the run ended on an occluded window, which was not drawn, as run.h's
// SPAWN_DRAWN tells.
static bool run_drawn(void) {
    cog_run();
    if (!ended_occluded) return true;
    printf("%s\n", never_drawn);
    return false;
}

// Renders wanted, and whether each was on the main thread, given a target, and left no last error.
constexpr uint64_t renders_wanted = 10;
static bool renders_on_the_main_thread = true, targets_given = true, errors_left;

// Set on the main thread alone, where the child's body runs.
static thread_local bool on_the_main_thread;

static void render_clearing(void *, cog_gfx_texture target) {
    renders_on_the_main_thread &= on_the_main_thread;
    targets_given &= target.id != 0;
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    cog_gfx_pass_end();
    errors_left |= *cog_get_last_error() != 0;
    __atomic_fetch_add(&renders, 1, __ATOMIC_RELAXED);
}

static void update_until_rendered(void *payload) {
    update_opening(payload);
    if (__atomic_load_n(&renders, __ATOMIC_RELAXED) >= renders_wanted) end_run();
}

TEST_CHILD(clears_the_target) {
    on_the_main_thread = true;
    cog_on_update(update_until_rendered, nullptr);
    cog_on_render(render_clearing, nullptr);
    if (!run_drawn()) return;
    CHECK(renders >= renders_wanted);
    CHECK(renders_on_the_main_thread);
    CHECK(targets_given);
    CHECK(!errors_left);
}

TEST(each_frame_renders_on_the_main_thread_with_a_target_a_pass_clears_without_errors) {
    SKIP_IF_WEB_LACKS(1616);
    struct test_child child;
    SPAWN_DRAWN(clears_the_target, &child);
    check_child(&child);
}

// A stale texture, and no attachment.

static bool stale_refused, stale_not_begun;

static void render_stale_then_empty(void *, cog_gfx_texture target) {
    if (__atomic_fetch_add(&renders, 1, __ATOMIC_RELAXED)) return;
    // Destroyed inside the render callback, it is gone at once.
    uint8_t pixel[4] = {};
    cog_gfx_texture destroyed = cog_gfx_texture_create(
        cog_new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = COG_BYTES(pixel)});
    cog_gfx_texture_destroy(destroyed);
    uint64_t stale = destroyed.id;
    char expected[96];
    snprintf(expected, sizeof expected, "cog_gfx_pass_begin: resource 0x%016llx is stale", (unsigned long long)stale);
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0].texture = {stale}});
    stale_refused = strcmp(cog_get_last_error(), expected) == 0;
    // It draws nothing, and ends logging nothing; one with no attachment does the same, and a pass on the target
    // begins.
    cog_gfx_pass_end();
    cog_gfx_pass_begin(&(cog_gfx_pass){});
    cog_gfx_pass_end();
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0].texture = target});
    cog_gfx_pass_end();
    stale_not_begun = strcmp(cog_get_last_error(), expected) == 0;
    end_run();
}

TEST_CHILD(begins_a_stale_pass_and_an_empty_one) {
    cog_on_update(update_opening, nullptr);
    cog_on_render(render_stale_then_empty, nullptr);
    if (!run_drawn()) return;
    CHECK(stale_refused);
    CHECK(stale_not_begun);
}

TEST(a_pass_on_a_stale_texture_logs_it_and_is_not_begun_and_one_with_no_attachment_does_nothing_silently) {
    SKIP_IF_WEB_LACKS(1616);
    struct test_child child;
    SPAWN_DRAWN(begins_a_stale_pass_and_an_empty_one, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The stale texture's log alone.
    const char *logs = after_version(&child);
    const char *stale = "ERROR: cog_gfx_pass_begin: resource 0x";
    CHECK(strncmp(logs, stale, strlen(stale)) == 0);
    const char *end = strstr(logs, " is stale\n");
    CHECK(end);
    CHECK_EQ_STR("", end + strlen(" is stale\n"));
}

// One pass at a time, and one left begun.

static bool second_refused;

static void render_twice_begun(void *, cog_gfx_texture target) {
    if (__atomic_fetch_add(&renders, 1, __ATOMIC_RELAXED)) return;
    cog_gfx_pass pass = {.color[0].texture = target};
    cog_gfx_pass_begin(&pass);
    cog_gfx_pass_begin(&pass);
    second_refused = strcmp(cog_get_last_error(), "cog_gfx_pass_begin: a pass is begun already: end it first") == 0;
    end_run();
}

TEST_CHILD(begins_a_pass_twice_and_leaves_it_begun) {
    cog_on_update(update_opening, nullptr);
    cog_on_render(render_twice_begun, nullptr);
    if (!run_drawn()) return;
    CHECK(second_refused);
}

TEST(a_pass_begun_while_one_is_fails_and_one_left_begun_ends_with_the_render_callback) {
    SKIP_IF_WEB_LACKS(1616);
    struct test_child child;
    SPAWN_DRAWN(begins_a_pass_twice_and_leaves_it_begun, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The second begin's log alone: the device found nothing wrong with the frame.
    CHECK_EQ_STR("ERROR: cog_gfx_pass_begin: a pass is begun already: end it first\n", after_version(&child));
}

// Forces the native device's making to fail, natively alone until #1637.
#if !WEB_LACKS(1637)
// A device or surface that cannot be made.

static void run_opening_the_window(void) {
    cog_set_window_title("cog");
    cog_run();
}

TEST_CHILD(fails_to_make_the_device) {
    cog_gfx_device_failure = "forced by a test";
    run_opening_the_window();
}

TEST(a_device_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_IF_WEB_LACKS(1616);
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_device, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_run: no GPU device: forced by a test\n", after_version(&child));
}

TEST_CHILD(fails_to_make_the_surface) {
    cog_gfx_surface_failure = "forced by a test";
    run_opening_the_window();
}

TEST(a_surface_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_IF_WEB_LACKS(1616);
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_surface, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_run: the window's surface cannot be made: forced by a test\n", after_version(&child));
}
#endif

// ---- the surface dropped, then made again on the same device: natively, since the web's canvas keeps its one surface
#if !defined(__wasm__)

// The window's size, as each system's window code gives gfx.
static cog_size surface_pixels(void) {
    return cog_window_reported()->size;
}

// What the test's window gives gfx to draw into, as its system's window code gives it; false on Android and iOS, whose
// tests run offscreen.
static bool find_window_source(cog_gfx_window *window) {
#if defined(_WIN32)
    *window = (cog_gfx_window){.hwnd = cog_windows_window(), .hinstance = GetModuleHandleW(nullptr)};
#elif TARGET_OS_OSX
    *window = (cog_gfx_window){.metal_layer = cog_macos_metal_layer()};
#elif defined(__linux__) && !defined(__ANDROID__)
    if (cog_wayland_surface())
        *window =
            (cog_gfx_window){.wayland_display = cog_wayland_connection(), .wayland_surface = cog_wayland_surface()};
    else
        *window = (cog_gfx_window){.xlib_display = cog_x11_connection(), .xlib_window = cog_x11_window()};
#else
    return false;
#endif
    window->pixels = surface_pixels;
    return true;
}

static cog_vec4 window_clear;
static uint64_t window_renders;

static void render_window(void *, cog_gfx_texture target) {
    window_renders++;
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = window_clear}});
    cog_gfx_pass_end();
    probe_read(target);
}

// A 320 by 240 window has at least as many pixels at any scale.
#define WINDOW_CLEARED(b, g, r) {0, 0, {b, g, r, 255}}, {319, 239, {b, g, r, 255}}, {160, 120, {b, g, r, 255}}

static void drop_and_make_the_surface(void) {
    window_clear = (cog_vec4){1, 0, 0, 1};
    PROBE(WINDOW_CLEARED(0, 0, 255));
    WGPUDevice device = cog_gfx_device();
    cog_gfx_drop_surface();
    uint64_t renders_before = window_renders;
    for (int i = 0; i < 3; i++) cog_test_step();
    CHECK_EQ_UINT(renders_before, window_renders);
    cog_gfx_window window;
    find_window_source(&window);
    cog_gfx_open_window(&window);
    window_clear = (cog_vec4){0, 1, 0, 1};
    PROBE(WINDOW_CLEARED(0, 255, 0));
    CHECK_EQ_PTR(device, cog_gfx_device());
}

static int dropping_and_making_the_surface(void *) {
    drop_and_make_the_surface();
    return 0;
}

TEST_CHILD(drops_and_makes_the_surface) {
    cog_on_render(render_window, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, dropping_and_making_the_surface, nullptr));
}

TEST(a_dropped_surface_renders_nothing_and_a_new_one_renders_on_the_same_device) {
    cog_gfx_window window;
    if (!find_window_source(&window)) SKIP("this system's tests make no window surface of their own");
    struct test_child child;
    SPAWN_DRAWN(drops_and_makes_the_surface, &child);
    check_child(&child);
}
#endif
