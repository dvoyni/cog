// Window events and state: events delivered on the update's thread at the start of the next update, in order, close's
// default quitting, callbacks replaced and removed, and the snapshot's focus, minimised state, scale and safe area,
// injected with cog/test.h's calls offscreen, and on macOS from the real window (api.md, Window events and lifecycle,
// Tests; architecture.md, Window events and lifecycle, Testing). cog_test_run runs once per process, so each engine
// test runs its body in a child.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if TARGET_OS_OSX
#include <unistd.h>
#endif

// Injections refused outside cog_test_run's body, and their wrong arguments.

TEST(an_injection_outside_cog_test_run_records_nothing_and_fails) {
    EXPECT_ERROR("platform_api->test_window_close: valid only in cog_test_run's body");
    platform_api->test_window_close();
    CHECK(!cog_events_recorded());
}

// What the callbacks heard, in order, each as a word or two and a space: written on the update's thread, read by the
// body once its step has waited for the update.
static char heard[1024];

static void hear(const char *what) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s ", what);
}

// The thread the events since the last update were heard on, and the updates that followed events on another thread
// and on the same.
static uint32_t event_thread = UINT32_MAX;
static uint32_t updates_unlike_their_events, updates_like_their_events;

static void heard_on_this_thread(void) {
    event_thread = core_api->job_get_thread_index();
}

static void check_the_events_thread(void) {
    if (event_thread == UINT32_MAX) return;
    if (event_thread == core_api->job_get_thread_index())
        updates_like_their_events++;
    else
        updates_unlike_their_events++;
    event_thread = UINT32_MAX;
}

static void hear_close(void *) {
    heard_on_this_thread();
    hear("close");
}

static void hear_resize(void *, cog_size size) {
    heard_on_this_thread();
    char what[32];
    snprintf(what, sizeof what, "resize %dx%d", (int)size.w, (int)size.h);
    hear(what);
}

static void hear_focus(void *, bool focused) {
    heard_on_this_thread();
    hear(focused ? "focus" : "blur");
}

static uint64_t updates_heard;

static void hear_update(void *) {
    check_the_events_thread();
    updates_heard++;
    hear("update");
}

static void hear_all(void) {
    platform_api->on_window_close(hear_close, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->on_window_focus(hear_focus, nullptr);
    platform_api->on_update(hear_update, nullptr);
}

// A fake surface, so engine tests that read no pixels make no GPU device, and the renders it counts.
static uint64_t renders;

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void count_render(void *, cog_gfx_texture) {
    renders++;
}

static void use_fake_surface(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_render(count_render, nullptr);
}

// Runs body offscreen on the fake surface, checking it returned 0.
#define RUN_OFFSCREEN(body)                                                                                            \
    do {                                                                                                               \
        use_fake_surface();                                                                                            \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

// Events injected in one step: delivered in order before the update, on its thread.

static char heard_after_first[1024];

static int body_injecting_three(void *) {
    platform_api->test_step();
    snprintf(heard_after_first, sizeof heard_after_first, "%s", heard);
    heard[0] = 0;
    platform_api->test_window_resize((cog_size){640, 480});
    platform_api->test_window_focus(false);
    platform_api->test_window_close();
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(delivers_three_in_order) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_injecting_three);
    CHECK_EQ_STR("update ", heard_after_first);
    CHECK_EQ_STR("resize 640x480 blur close update update ", heard);
    CHECK_EQ_UINT(1, updates_like_their_events);
    CHECK_EQ_UINT(0, updates_unlike_their_events);
}

TEST(resize_focus_and_close_injected_in_one_step_reach_their_callbacks_in_order_on_the_updates_thread_before_it) {
    struct test_child child;
    SPAWN(delivers_three_in_order, &child);
    check_child(&child);
}

// Close: with no callback the next step quits, running no update; with one, the engine runs on until
// platform_api->quit.

static bool stepped[3];

static int body_closing(void *) {
    stepped[0] = platform_api->test_step();
    platform_api->test_window_close();
    stepped[1] = platform_api->test_step();
    stepped[2] = platform_api->test_step();
    return 0;
}

TEST_CHILD(quits_on_close_without_a_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(hear_update, nullptr);
    RUN_OFFSCREEN(body_closing);
    CHECK(stepped[0]);
    CHECK(!stepped[1]);
    CHECK(!stepped[2]);
    CHECK_EQ_UINT(1, updates_heard);
    CHECK_EQ_UINT(1, renders);
}

TEST(with_no_close_callback_an_injected_close_makes_the_next_step_return_false_running_no_update) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(quits_on_close_without_a_callback, &child);
    check_child(&child);
}

static uint64_t closes;
static bool steps_after_close[5];

static void count_close(void *) {
    closes++;
}

static void quit_two_updates_after_the_close(void *) {
    hear_update(nullptr);
    static uint64_t closed_at;
    if (closes && !closed_at) closed_at = updates_heard;
    if (closed_at && updates_heard == closed_at + 2) platform_api->quit();
}

static int body_closing_then_stepping(void *) {
    platform_api->test_window_close();
    for (int i = 0; i < 5; i++) steps_after_close[i] = platform_api->test_step();
    return 0;
}

TEST_CHILD(runs_on_after_close_with_a_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_window_close(count_close, nullptr);
    platform_api->on_update(quit_two_updates_after_the_close, nullptr);
    RUN_OFFSCREEN(body_closing_then_stepping);
    CHECK_EQ_UINT(1, closes);
    CHECK(steps_after_close[0]);
    CHECK(steps_after_close[1]);
    CHECK(!steps_after_close[2]);
    CHECK(!steps_after_close[3]);
    CHECK_EQ_UINT(3, updates_heard);
}

TEST(with_a_close_callback_an_injected_close_calls_it_once_and_the_engine_runs_on_until_cog_quit) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_on_after_close_with_a_callback, &child);
    check_child(&child);
}

// Without an update callback, events are still delivered, and close still quits.

static bool stepped_without_update[2];

static int body_closing_without_update(void *) {
    platform_api->test_window_focus(false);
    stepped_without_update[0] = platform_api->test_step();
    platform_api->test_window_close();
    stepped_without_update[1] = platform_api->test_step();
    return 0;
}

TEST_CHILD(delivers_without_an_update_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_window_focus(hear_focus, nullptr);
    RUN_OFFSCREEN(body_closing_without_update);
    CHECK_EQ_STR("blur ", heard);
    CHECK(stepped_without_update[0]);
    CHECK(!stepped_without_update[1]);
}

TEST(with_no_update_callback_events_are_still_delivered_and_close_quits) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(delivers_without_an_update_callback, &child);
    check_child(&child);
}

// Removed callbacks: an event whose callback is NULL as it is delivered is dropped, from then on.

static int body_removing_callbacks(void *) {
    platform_api->test_window_resize((cog_size){800, 600});
    platform_api->test_window_focus(false);
    platform_api->test_step();
    platform_api->on_window_resize(nullptr, nullptr);
    platform_api->test_window_resize((cog_size){640, 480});
    platform_api->test_window_focus(true);
    platform_api->test_step();
    // Removed after the event, before its delivery.
    platform_api->test_window_focus(false);
    platform_api->on_window_focus(nullptr, nullptr);
    platform_api->test_step();
    platform_api->test_window_resize((cog_size){320, 240});
    platform_api->test_window_focus(true);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(drops_events_with_no_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_removing_callbacks);
    CHECK_EQ_STR("resize 800x600 blur update focus update update update ", heard);
}

TEST(an_event_whose_callback_was_set_to_null_before_its_delivery_is_dropped_from_then_on) {
    struct test_child child;
    SPAWN(drops_events_with_no_callback, &child);
    check_child(&child);
}

// A size or focus that does not change records no event.

static int body_reporting_the_same(void *) {
    platform_api->test_window_resize((cog_size){1280, 720});
    platform_api->test_window_focus(true);
    platform_api->test_window_scale(2);
    platform_api->test_window_minimize(false);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(records_no_event_for_the_same_state) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_reporting_the_same);
    CHECK_EQ_STR("update ", heard);
}

TEST(a_resize_to_the_same_size_or_focus_kept_records_no_event_and_scale_and_minimising_record_none) {
    struct test_child child;
    SPAWN(records_no_event_for_the_same_state, &child);
    check_child(&child);
}

// The snapshot: offscreen, the target as a focused window at scale 1, all safe, with no on-screen keyboard; then what
// the injections report, read from the next step's update.

typedef struct window_read {
    cog_size size;
    cog_rect safe_area, keyboard_area;
    bool focused, minimized;
    float scale;
} window_read;

static window_read read_now(void) {
    return (window_read){platform_api->get_window_size(),     platform_api->get_window_safe_area(),
                         text_input_api->get_keyboard_area(), platform_api->has_window_focus(),
                         platform_api->is_window_minimized(), platform_api->get_window_scale()};
}

static window_read read_in_update;

static void update_reading(void *) {
    updates_heard++;
    read_in_update = read_now();
}

static window_read at_start, injected, before_step, resized, keyboard_hidden;

static int body_injecting_state(void *) {
    platform_api->test_step();
    at_start = read_in_update;
    platform_api->test_window_focus(false);
    platform_api->test_window_scale(2);
    platform_api->test_window_safe_area((cog_rect){10, 20, 300, 200});
    platform_api->test_window_keyboard_area((cog_rect){0, 200, 640, 160});
    before_step = read_now();
    platform_api->test_step();
    injected = read_in_update;
    platform_api->test_window_resize((cog_size){400, 300});
    platform_api->test_step();
    resized = read_in_update;
    platform_api->test_window_keyboard_area((cog_rect){});
    platform_api->test_step();
    keyboard_hidden = read_in_update;
    return 0;
}

#define CHECK_RECT(x_expected, y_expected, w_expected, h_expected, rect)                                               \
    do {                                                                                                               \
        cog_rect checked = (rect);                                                                                     \
        CHECK_EQ_FLOAT(x_expected, checked.x, 0);                                                                      \
        CHECK_EQ_FLOAT(y_expected, checked.y, 0);                                                                      \
        CHECK_EQ_FLOAT(w_expected, checked.w, 0);                                                                      \
        CHECK_EQ_FLOAT(h_expected, checked.h, 0);                                                                      \
    } while (0)

TEST_CHILD(reads_the_injected_state) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {640, 360}}, body_injecting_state,
                                 nullptr));
    CHECK_EQ_INT(640, at_start.size.w);
    CHECK_EQ_INT(360, at_start.size.h);
    CHECK_RECT(0, 0, 640, 360, at_start.safe_area);
    CHECK_RECT(0, 0, 0, 0, at_start.keyboard_area);
    CHECK(at_start.focused);
    CHECK(!at_start.minimized);
    CHECK_EQ_FLOAT(1, at_start.scale, 0);
    // Until the next step, the body reads the snapshot its last update read.
    CHECK(before_step.focused);
    CHECK_EQ_FLOAT(1, before_step.scale, 0);
    CHECK_RECT(0, 0, 0, 0, before_step.keyboard_area);
    CHECK(!injected.focused);
    CHECK_EQ_FLOAT(2, injected.scale, 0);
    CHECK_RECT(10, 20, 300, 200, injected.safe_area);
    CHECK_RECT(0, 200, 640, 160, injected.keyboard_area);
    CHECK_EQ_INT(400, resized.size.w);
    CHECK_EQ_INT(300, resized.size.h);
    CHECK_RECT(0, 0, 400, 300, resized.safe_area);
    CHECK_EQ_FLOAT(2, resized.scale, 0);
    CHECK_RECT(0, 0, 0, 0, keyboard_hidden.keyboard_area);
}

TEST(offscreen_the_target_reads_as_a_focused_window_at_scale_1_all_safe_with_no_keyboard_and_injections_show_from_the_next_update) {
    struct test_child child;
    SPAWN(reads_the_injected_state, &child);
    check_child(&child);
}

// Minimising: render stops, updates go on at their rate, and restoring brings render back.

static uint64_t updates_minimised, renders_minimised, updates_restored, renders_restored;

static int body_minimising(void *) {
    platform_api->test_step();
    platform_api->test_window_minimize(true);
    for (int i = 0; i < 4; i++) platform_api->test_step();
    updates_minimised = updates_heard;
    renders_minimised = renders;
    if (!read_in_update.minimized) return 1;
    platform_api->test_window_minimize(false);
    for (int i = 0; i < 3; i++) platform_api->test_step();
    updates_restored = updates_heard;
    renders_restored = renders;
    return read_in_update.minimized ? 2 : 0;
}

TEST_CHILD(stops_rendering_while_minimised) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading, nullptr);
    RUN_OFFSCREEN(body_minimising);
    CHECK_EQ_UINT(5, updates_minimised);
    CHECK_EQ_UINT(1, renders_minimised);
    CHECK_EQ_UINT(8, updates_restored);
    CHECK_EQ_UINT(4, renders_restored);
}

TEST(an_injected_minimise_reads_minimised_and_stops_render_while_updates_go_on_and_restoring_renders_again) {
    struct test_child child;
    SPAWN(stops_rendering_while_minimised, &child);
    check_child(&child);
}

// Offscreen, an injected resize resizes the target the render draws into, under the same handle.

static cog_size target_sizes[3];
static uint64_t target_ids[3];
static uint32_t target_renders;
static bool errors_left;

static void render_reading_the_target(void *, cog_gfx_texture target) {
    if (target_renders < 3) {
        target_sizes[target_renders] = cog_gfx_target_size();
        target_ids[target_renders] = target.id;
    }
    target_renders++;
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    gfx_api->pass_end();
    errors_left |= *core_api->get_last_error() != 0;
}

static cog_size size_after_resize;

static int body_resizing_the_target(void *) {
    platform_api->test_step();
    platform_api->test_window_resize((cog_size){96, 48});
    platform_api->test_step();
    size_after_resize = platform_api->get_window_size();
    platform_api->test_window_resize((cog_size){20, 30});
    platform_api->test_step();
    return 0;
}

TEST_CHILD(resizes_the_offscreen_target) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 32}}, body_resizing_the_target,
                                 nullptr));
    CHECK_EQ_STR("resize 96x48 resize 20x30 ", heard);
    CHECK_EQ_INT(96, size_after_resize.w);
    CHECK_EQ_INT(48, size_after_resize.h);
    CHECK_EQ_UINT(3, target_renders);
    CHECK_EQ_INT(64, target_sizes[0].w);
    CHECK_EQ_INT(32, target_sizes[0].h);
    CHECK_EQ_INT(96, target_sizes[1].w);
    CHECK_EQ_INT(48, target_sizes[1].h);
    CHECK_EQ_INT(20, target_sizes[2].w);
    CHECK_EQ_INT(30, target_sizes[2].h);
    CHECK_EQ_UINT(target_ids[0], target_ids[1]);
    CHECK_EQ_UINT(target_ids[0], target_ids[2]);
    CHECK(!errors_left);
}

TEST(offscreen_an_injected_resize_calls_the_resize_callback_and_the_target_drawn_into_takes_the_new_size) {
    struct test_child child;
    SPAWN(resizes_the_offscreen_target, &child);
    check_child(&child);
}

// Wrong arguments change nothing.

static window_read after_bad;

static int body_injecting_wrong_arguments(void *) {
    platform_api->test_window_resize((cog_size){0, 480});
    platform_api->test_window_scale(0);
    platform_api->test_window_scale(-1);
    platform_api->test_step();
    after_bad = read_in_update;
    return 0;
}

TEST_CHILD(refuses_wrong_arguments) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    RUN_OFFSCREEN(body_injecting_wrong_arguments);
    CHECK_EQ_STR("", heard);
    CHECK_EQ_INT(1280, after_bad.size.w);
    CHECK_EQ_FLOAT(1, after_bad.scale, 0);
}

TEST(an_injected_size_with_a_side_of_0_or_a_scale_of_0_or_less_changes_nothing_and_fails) {
    struct test_child child;
    SPAWN(refuses_wrong_arguments, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "ERROR: platform_api->test_window_resize: {0, 480}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "ERROR: platform_api->test_window_scale: scale is 0, not more than 0\n"));
    CHECK(strstr(child.output, "ERROR: platform_api->test_window_scale: scale is -1, not more than 0\n"));
}

// The real window, on the fake surface: resized, minimised, closed and quit through AppKit, giving the same events, and
// its backing scale read as the window's scale. AppKit's own translation: Windows' tests drive their window in
// win32_tests.c and win32_window_tests.c, X11's in x11_tests.c.

#if TARGET_OS_OSX

static window_read real_resized;
static float real_scale;
static double backing_scale;
static uint64_t renders_while_minimised, renders_restored_real, updates_while_minimised;
static bool steps_on_close[2], step_after_terminate, step_without_callback;
static uint64_t closes_real;
static const char *never_came = ""; // what the window never read before the engine quit, if anything

static void count_close_real(void *) {
    closes_real++;
}

// Steps a millisecond apart until the window reads minimised as asked, however long that takes: AppKit minimises with
// an animation, whose end comes as an event. False if the engine quits first.
static bool step_until_minimised(bool minimised) {
    while (platform_api->is_window_minimized() != minimised) {
        if (!platform_api->test_step()) return false;
        usleep(1000);
    }
    return true;
}

static int body_driving_the_real_window(void *) {
    platform_api->test_step();
    cog_macos_window_info info;
    cog_macos_read_window(&info);
    backing_scale = info.scale;
    real_scale = read_in_update.scale;

    cog_macos_resize_window((cog_size){400, 300});
    platform_api->test_step();
    real_resized = read_in_update;

    cog_macos_minimize_window(true);
    if (!step_until_minimised(true)) {
        never_came = "the engine quit before the window read minimised after miniaturize:";
        return 1;
    }
    uint64_t renders_at = renders, updates_at = updates_heard;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    renders_while_minimised = renders - renders_at;
    updates_while_minimised = updates_heard - updates_at;
    cog_macos_minimize_window(false);
    if (!step_until_minimised(false)) {
        never_came = "the engine quit before the window read restored after deminiaturize:";
        return 1;
    }
    renders_at = renders;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    renders_restored_real = renders - renders_at;

    platform_api->on_window_close(count_close_real, nullptr);
    cog_macos_close_window();
    steps_on_close[0] = platform_api->test_step();
    cog_macos_terminate();
    steps_on_close[1] = platform_api->test_step();
    platform_api->on_window_close(nullptr, nullptr);
    cog_macos_close_window();
    step_without_callback = platform_api->test_step();
    return 0;
}

TEST_CHILD(drives_the_real_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    use_fake_surface();
    int code = cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_driving_the_real_window, nullptr);
    CHECK_EQ_STR("", never_came);
    CHECK_EQ_INT(0, code);
    CHECK(backing_scale >= 1);
    CHECK_EQ_FLOAT(backing_scale, real_scale, 0);
    CHECK(strstr(heard, "resize 400x300 "));
    CHECK_EQ_INT(400, real_resized.size.w);
    CHECK_EQ_INT(300, real_resized.size.h);
    CHECK_RECT(0, 0, 400, 300, real_resized.safe_area);
    CHECK_EQ_UINT(0, renders_while_minimised);
    CHECK_EQ_UINT(3, updates_while_minimised);
    CHECK_EQ_UINT(3, renders_restored_real);
    CHECK(steps_on_close[0]);
    CHECK(steps_on_close[1]);
    CHECK_EQ_UINT(2, closes_real);
    CHECK(!step_without_callback);
}

TEST(the_real_windows_resize_minimise_close_and_quit_give_the_same_events_and_its_scale_reads_the_backing_scale) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(drives_the_real_window, &child);
    check_child(&child);
}

#endif
