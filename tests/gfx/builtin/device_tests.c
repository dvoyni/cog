// The device and the window's surface under cog_run and windowed test runs: the screen format, the render callback's
// target cleared by a pass and presented waiting for the display, passes refused outside the render callback, given a
// stale texture or begun twice, a device or surface that cannot be made, and the surface dropped and made again on the
// same device, as Android's native window goes and comes, and a frame asked for drawn offscreen while the window is
// minimised or occluded, vsync taken off and put back between frames, and the surface waited for before one (api.md,
// Handles and formats, Passes, Readback, Vsync; architecture.md, Main loop, Graphics, Window and Errors), each in a
// child.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/linux/x11.h"
#endif

// Passes refused outside the render callback.

// Begins a pass from the first update, keeping the last error it set.
static char refused_with[96];

static void update_beginning_a_pass(void *) {
    gfx_api->pass_begin(&(cog_gfx_pass){});
    snprintf(refused_with, sizeof refused_with, "%s", core_api->get_last_error());
    platform_api->quit();
}

TEST_CHILD(begins_a_pass_from_the_update) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(update_beginning_a_pass, nullptr);
    cog_run();
    CHECK_EQ_STR("gfx_api->pass_begin: valid only inside the render callback", refused_with);
}

TEST(a_pass_begun_from_the_update_does_nothing_sets_the_last_error_and_is_logged) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(begins_a_pass_from_the_update, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: gfx_api->pass_begin: valid only inside the render callback\n", after_version(&child));
}

// The screen format.

// Read by the update before the setter's, and by the first that reads the window created.
static cog_gfx_format format_before_setter = COG_GFX_FORMAT_RGBA32F, format_once_created;

static void update_reading_the_format(void *) {
    updates++;
    if (updates == 1) {
        format_before_setter = gfx_api->get_screen_format();
        platform_api->set_window_title("cog");
    } else if (platform_api->is_window_created()) {
        format_once_created = gfx_api->get_screen_format();
        platform_api->quit();
    }
}

TEST_CHILD(reads_the_screen_format) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_format, nullptr);
    cog_run();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, format_before_setter);
    CHECK_EQ_INT(COG_GFX_FORMAT_BGRA8_SRGB, format_once_created);
}

TEST(the_screen_format_is_none_before_the_window_and_bgra8_srgb_in_the_update_after_it_opened) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_screen_format, &child);
    check_child(&child);
}

// The render callback's target, cleared.

// Renders counted, by the render callbacks.
static uint64_t renders;

// Whether the window was occluded at a step's acquire before the renders wanted, which drew nothing.
static bool ended_occluded;

// Steps until the render callbacks have counted the renders *wanted asks for: 1 if the engine quits first. A step whose
// acquire found the window occluded ends the body there, since an occluded window is not drawn.
static int step_until_rendered(void *wanted) {
    while (renders < *(const uint64_t *)wanted) {
        if (!platform_api->test_step()) return 1;
        if (cog_gfx_window_occluded) {
            ended_occluded = true;
            return 0;
        }
    }
    return 0;
}

// Runs a windowed test until rendered wanted times. False where the window was occluded, printing run.h's never_drawn
// as SPAWN_DRAWN asks, and where the engine quit first, failing the test.
static bool run_drawn(uint64_t wanted) {
    if (cog_test_run(&(cog_test_desc){.size = {320, 240}}, step_until_rendered, &wanted) != 0)
        return test_check(false, __FILE__, __LINE__, "the engine quit before the renders wanted");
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
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    gfx_api->pass_end();
    errors_left |= *core_api->get_last_error() != 0;
    renders++;
}

TEST_CHILD(clears_the_target) {
    test_register_builtins();
    test_get_apis();
    on_the_main_thread = true;
    platform_api->on_render(render_clearing, nullptr);
    if (!run_drawn(renders_wanted)) return;
    CHECK_EQ_UINT(renders_wanted, renders);
    CHECK(renders_on_the_main_thread);
    CHECK(targets_given);
    CHECK(!errors_left);
#if defined(__wasm__)
    // The browser shows the canvas itself.
    CHECK(!cog_loop_has_presented());
#else
    CHECK(cog_loop_has_presented());
#endif
}

TEST(each_frame_renders_on_the_main_thread_with_a_target_a_pass_clears_without_errors) {
    struct test_child child;
    SPAWN_DRAWN(clears_the_target, &child);
    check_child(&child);
}

// A stale texture, and no attachment.

static bool stale_refused, stale_not_begun;

static void render_stale_then_empty(void *, cog_gfx_texture target) {
    renders++;
    // Destroyed inside the render callback, it is gone at once.
    uint8_t pixel[4] = {};
    cog_gfx_texture destroyed = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = COG_BYTES(pixel)});
    gfx_api->texture_destroy(destroyed);
    uint64_t stale = destroyed.id;
    char expected[96];
    snprintf(expected, sizeof expected, "gfx_api->pass_begin: resource 0x%016llx is stale", (unsigned long long)stale);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0].texture = {stale}});
    stale_refused = strcmp(core_api->get_last_error(), expected) == 0;
    // It draws nothing, and ends logging nothing; one with no attachment does the same, and a pass on the target
    // begins.
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){});
    gfx_api->pass_end();
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0].texture = target});
    gfx_api->pass_end();
    stale_not_begun = strcmp(core_api->get_last_error(), expected) == 0;
}

TEST_CHILD(begins_a_stale_pass_and_an_empty_one) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_stale_then_empty, nullptr);
    if (!run_drawn(1)) return;
    CHECK(stale_refused);
    CHECK(stale_not_begun);
}

TEST(a_pass_on_a_stale_texture_logs_it_and_is_not_begun_and_one_with_no_attachment_does_nothing_silently) {
    struct test_child child;
    SPAWN_DRAWN(begins_a_stale_pass_and_an_empty_one, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The stale texture's log alone.
    const char *logs = after_version(&child);
    const char *stale = "ERROR: gfx_api->pass_begin: resource 0x";
    CHECK(strncmp(logs, stale, strlen(stale)) == 0);
    const char *end = strstr(logs, " is stale\n");
    CHECK(end);
    CHECK_EQ_STR("", end + strlen(" is stale\n"));
}

// One pass at a time, and one left begun.

static bool second_refused;

static void render_twice_begun(void *, cog_gfx_texture target) {
    renders++;
    cog_gfx_pass pass = {.color[0].texture = target};
    gfx_api->pass_begin(&pass);
    gfx_api->pass_begin(&pass);
    second_refused = strcmp(core_api->get_last_error(), "gfx_api->pass_begin: a pass is begun already: end it first") == 0;
}

TEST_CHILD(begins_a_pass_twice_and_leaves_it_begun) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_twice_begun, nullptr);
    if (!run_drawn(1)) return;
    CHECK(second_refused);
}

TEST(a_pass_begun_while_one_is_fails_and_one_left_begun_ends_with_the_render_callback) {
    struct test_child child;
    SPAWN_DRAWN(begins_a_pass_twice_and_leaves_it_begun, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The second begin's log alone: the device found nothing wrong with the frame.
    CHECK_EQ_STR("ERROR: gfx_api->pass_begin: a pass is begun already: end it first\n", after_version(&child));
}

// A device or surface that cannot be made.

static void run_opening_the_window(void) {
    platform_api->set_window_title("cog");
    cog_run();
}

TEST_CHILD(fails_to_make_the_device) {
    test_register_builtins();
    test_get_apis();
    cog_gfx_device_failure = "forced by a test";
    run_opening_the_window();
}

TEST(a_device_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_device, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_run: no GPU device: forced by a test\n", after_version(&child));
}

TEST_CHILD(fails_to_make_the_surface) {
    test_register_builtins();
    test_get_apis();
    cog_gfx_surface_failure = "forced by a test";
    run_opening_the_window();
}

TEST(a_surface_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_surface, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_run: the window's surface cannot be made: forced by a test\n", after_version(&child));
}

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
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = window_clear}});
    gfx_api->pass_end();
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
    cog_gfx_readback frame_readback = gfx_api->read_frame();
    for (int i = 0; i < 3; i++) platform_api->test_step();
    CHECK_EQ_UINT(renders_before, window_renders);
    // A frame asked for waits as long as none is drawn, and reads the first that is.
    CHECK_EQ_INT(COG_GFX_READBACK_PENDING, gfx_api->readback_poll(frame_readback));
    cog_gfx_window window;
    find_window_source(&window);
    cog_gfx_open_window(&window);
    window_clear = (cog_vec4){0, 1, 0, 1};
    PROBE(WINDOW_CLEARED(0, 255, 0));
    CHECK_EQ_PTR(device, cog_gfx_device());
    if (!probe_step_until_landed(&frame_readback, __FILE__, __LINE__)) return;
    const uint8_t green[] = {0, 255, 0, 255};
    CHECK(memcmp(gfx_api->readback_get_data(frame_readback).ptr, green, sizeof green) == 0);
    gfx_api->readback_close(frame_readback);
}

static int dropping_and_making_the_surface(void *) {
    drop_and_make_the_surface();
    return 0;
}

TEST_CHILD(drops_and_makes_the_surface) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_window, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, dropping_and_making_the_surface, nullptr));
}

TEST(a_dropped_surface_renders_nothing_and_a_new_one_renders_on_the_same_device) {
    cog_gfx_window window;
    if (!find_window_source(&window)) SKIP("this system's tests make no window surface of their own");
    struct test_child child;
    SPAWN_DRAWN(drops_and_makes_the_surface, &child);
    check_child(&child);
}

// ---- vsync, off and on between frames

// Clears the window to green or blue for a step and checks it is drawn, with vsync then as expected.
static void check_drawn_with_vsync(bool expected) {
    window_clear = window_clear.y > 0 ? (cog_vec4){0, 0, 1, 1} : (cog_vec4){0, 1, 0, 1};
    uint8_t green = window_clear.y > 0 ? 255 : 0;
    PROBE(WINDOW_CLEARED(255 - green, green, 0));
    CHECK_EQ_INT(expected, gfx_api->is_vsync_on());
    CHECK(cog_loop_has_presented());
}

static void switch_vsync(void) {
    // Asked off before the window opened, where the surface offers nothing else.
    check_drawn_with_vsync(true);
    gfx_api->set_vsync(true);
    check_drawn_with_vsync(true);
    cog_gfx_only_vsync_offered = false;
    gfx_api->set_vsync(false);
    CHECK(gfx_api->is_vsync_on());
    check_drawn_with_vsync(false);
    check_drawn_with_vsync(false);
    gfx_api->set_vsync(true);
    check_drawn_with_vsync(true);
}

static int switching_vsync(void *) {
    switch_vsync();
    return 0;
}

TEST_CHILD(switches_vsync) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_window, nullptr);
    cog_gfx_only_vsync_offered = true;
    gfx_api->set_vsync(false);
    CHECK(gfx_api->is_vsync_on());
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, switching_vsync, nullptr));
}

TEST(vsync_is_taken_off_and_put_back_at_the_next_frame_and_stays_on_where_the_surface_offers_nothing_else) {
    struct test_child child;
    SPAWN_DRAWN(switches_vsync, &child);
    check_child(&child);
}

// ---- the wait for the surface before a frame, as cog_run's frames begin with it

static void wait_for_the_surface(void) {
    gfx_api->wait_for_surface();
    gfx_api->wait_for_surface(); // the same texture is still held
    check_drawn_with_vsync(true);
    // The surface is configured anew after the wait, as for a resize.
    gfx_api->wait_for_surface();
    gfx_api->set_vsync(false);
    check_drawn_with_vsync(false);
    gfx_api->wait_for_surface();
    gfx_api->lose_device();
    uint64_t renders_before = window_renders;
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(renders_before, window_renders);
    check_drawn_with_vsync(false);
    gfx_api->wait_for_surface();
    cog_gfx_drop_surface();
    gfx_api->wait_for_surface();
}

static int waiting_for_the_surface(void *) {
    wait_for_the_surface();
    return 0;
}

TEST_CHILD(waits_for_the_surface) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_window, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, waiting_for_the_surface, nullptr));
}

TEST(a_frame_draws_into_the_texture_waited_for_or_a_new_one_once_the_surface_or_the_device_has_changed) {
    struct test_child child;
    SPAWN_DRAWN(waits_for_the_surface, &child);
    check_child(&child);
}

// ---- a frame asked for while nothing of the window shows

// Steps until the window reads minimised as asked, and once restored is shown, however long its system takes: minimised
// for real on macOS and Windows, and by injection on Linux, where only a window manager minimises one.
static void minimize_window(bool minimized) {
#if defined(_WIN32)
    ShowWindow(cog_windows_window(), minimized ? SW_SHOWMINNOACTIVE : SW_SHOWNOACTIVATE);
#elif TARGET_OS_OSX
    cog_macos_minimize_window(minimized);
#else
    platform_api->test_window_minimize(minimized);
#endif
    while (cog_window_reported()->minimized != minimized || (!minimized && cog_gfx_window_occluded))
        if (!platform_api->test_step()) return;
}

#if TARGET_OS_OSX
// Steps until an acquire finds the window occluded as asked, as one another window covers is.
static void occlude_window(bool occluded) {
    cog_macos_show_window(!occluded);
    do {
        if (!platform_api->test_step()) return;
    } while (cog_gfx_window_occluded != occluded);
}
#endif

static bool is_window_hidden(void) {
    return cog_window_reported()->minimized || cog_gfx_window_occluded;
}

static void check_frame_read_unseen(void (*hide)(bool hidden)) {
    window_clear = (cog_vec4){1, 0, 0, 1};
    PROBE(WINDOW_CLEARED(0, 0, 255));
    // One drawn into the window just before it hides still lands.
    cog_gfx_readback last_shown = gfx_api->read_frame();
    CHECK(platform_api->test_step());
    hide(true);
    while (gfx_api->readback_poll(last_shown) == COG_GFX_READBACK_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_GFX_READBACK_READY, gfx_api->readback_poll(last_shown));
    gfx_api->readback_close(last_shown);
    // Nothing is drawn but the one frame asked for, at the window's size. A state the system itself reports meanwhile, as
    // a Wayland compositor does as it focuses a new window, ends a minimise that is injected: what was read of a window
    // shown again tells nothing, so it is hidden and read anew.
    cog_gfx_readback unseen = {};
    uint64_t renders_idle, renders_asked, renders_landed;
    bool has_presented;
    int tries = 0;
    do {
        CHECK(tries++ < 10);
        if (unseen.id) gfx_api->readback_close(unseen);
        if (!is_window_hidden()) hide(true);
        uint64_t renders_before = window_renders;
        for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
        renders_idle = window_renders - renders_before;
        window_clear = (cog_vec4){0, 0, 1, 1};
        unseen = gfx_api->read_frame();
        CHECK(platform_api->test_step());
        renders_asked = window_renders - renders_before;
        has_presented = cog_loop_has_presented();
        while (gfx_api->readback_poll(unseen) == COG_GFX_READBACK_PENDING) CHECK(platform_api->test_step());
        renders_landed = window_renders - renders_before;
    } while (!is_window_hidden());
    CHECK_EQ_UINT(0, renders_idle);
    CHECK_EQ_UINT(1, renders_asked);
    CHECK(!has_presented);
    CHECK_EQ_UINT(1, renders_landed);
    CHECK_EQ_INT(COG_GFX_READBACK_READY, gfx_api->readback_poll(unseen));
    cog_size size = gfx_api->readback_get_size(unseen);
    CHECK_EQ_INT(320, size.w);
    CHECK_EQ_INT(240, size.h);
    cog_bytes data = gfx_api->readback_get_data(unseen);
    CHECK_EQ_UINT(320 * 240 * 4, data.size);
    const uint8_t blue[] = {SCREEN_BYTES(0, 0, 255)};
    for (size_t i = 0; i < data.size; i += 4) CHECK(memcmp((const uint8_t *)data.ptr + i, blue, 4) == 0);
    gfx_api->readback_close(unseen);
    // The window's own next frame is right.
    hide(false);
    window_clear = (cog_vec4){0, 1, 0, 1};
    PROBE(WINDOW_CLEARED(0, 255, 0));
    CHECK(cog_loop_has_presented());
}

static int reading_an_unseen_frame(void *payload) {
    check_frame_read_unseen(*(void (**)(bool))payload);
    return 0;
}

static void read_a_frame_unseen(void (*hide)(bool hidden)) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_window, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, reading_an_unseen_frame, &hide));
}

TEST_CHILD(reads_a_minimised_windows_frame) {
    read_a_frame_unseen(minimize_window);
}

TEST(a_minimised_window_draws_only_a_frame_asked_for_offscreen_at_its_size_and_its_own_next_frame_is_right) {
    struct test_child child;
    SPAWN_DRAWN(reads_a_minimised_windows_frame, &child);
    check_child(&child);
}

#if TARGET_OS_OSX
TEST_CHILD(reads_an_occluded_windows_frame) {
    read_a_frame_unseen(occlude_window);
}

TEST(an_occluded_window_draws_only_a_frame_asked_for_offscreen_at_its_size_and_its_own_next_frame_is_right) {
    struct test_child child;
    SPAWN_DRAWN(reads_an_occluded_windows_frame, &child);
    check_child(&child);
}
#endif
#endif
