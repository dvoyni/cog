// The mouse: moves the system measured itself, recorded with their own delta, and on macOS AppKit's events posted to
// the application's own queue: the position in window pixels, the delta, also while the cursor is locked, five buttons
// and wheel notches, the moves, buttons and turns listed in the ordered events (api.md, Input; architecture.md, Input:
// Mouse). cog_test_run runs once per process, so each engine test runs its body in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#include <stdio.h>
#include <string.h>

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
}

// A move the system measured places the mouse and adds its own delta, not the move from the last position, and is
// listed; a delta alone, or a measured move where the mouse is, leaves the position and lists nothing.

TEST_CHILD(records_measured_motion) {
    cog_plugin_register_builtins();
    test_get_apis();
    char events[256];
    cog_input_mouse_motion((cog_vec2){10, 20}, (cog_vec2){7, -3});
    cog_input_mouse_motion((cog_vec2){40, 5}, (cog_vec2){3, 1});
    cog_input_snapshot();
    check_vec2((cog_vec2){40, 5}, platform_api->get_mouse_position());
    check_vec2((cog_vec2){10, -2}, platform_api->get_mouse_delta());
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("move left 10,20 mouse | move left 40,5 mouse", events);
    cog_input_mouse_delta((cog_vec2){2, 6});
    cog_input_mouse_motion((cog_vec2){40, 5}, (cog_vec2){1, 1});
    cog_input_snapshot();
    check_vec2((cog_vec2){40, 5}, platform_api->get_mouse_position());
    check_vec2((cog_vec2){3, 7}, platform_api->get_mouse_delta());
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("", events);
    cog_input_snapshot();
    check_vec2((cog_vec2){}, platform_api->get_mouse_delta());
}

TEST(a_measured_move_reads_its_position_and_its_own_delta_and_is_listed_and_a_delta_alone_leaves_the_position) {
    struct test_child child;
    SPAWN(records_measured_motion, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// AppKit's events posted to the application's own queue: macOS's own translation, which Windows' tests check with
// SendInput in win32_mouse_tests.c and X11's with XTest in x11_mouse_tests.c; input_tests.c injects the mouse through
// cog/test.h on every system.

#if TARGET_OS_OSX

#include <stdlib.h>

// Posting the mouse's events acts as the user's own mouse would, and the lock moves the real cursor, so these run only
// on CI's disposable runner.
#define SKIP_UNLESS_POSTING()                                                                                          \
    do {                                                                                                               \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
        if (!on_github_actions()) SKIP("posts mouse events, which only CI's disposable runner may");                  \
    } while (0)

// A fake surface, so these tests make no GPU device.

static cog_gfx_texture acquire_once_open(void) {
    return (cog_gfx_texture){cog_window_is_open() ? 1 : 0};
}

static void present_nothing(void) {}

// An update, so that each takes the snapshot the body reads after its step.
static void update_nothing(void *) {}

// Runs body in a window of the default size on the fake surface, with update, checking body returned 0.
#define RUN_WINDOWED(update, body)                                                                                     \
    do {                                                                                                               \
        cog_hooks.acquire = acquire_once_open;                                                                         \
        cog_hooks.present = present_nothing;                                                                           \
        platform_api->on_update((update), nullptr);                                                                    \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, (body), nullptr));                                          \
    } while (0)

// The window as AppKit has it, read as the body starts.
static cog_macos_window_info window;

// Where x and y, AppKit's points up from the content's bottom left, are in window pixels from the top left.
static cog_vec2 pixels(double x, double y) {
    return (cog_vec2){(float)(x * window.scale), (float)((window.height - y) * window.scale)};
}

// A move and a drag read as their position; a move on the title bar, outside the content, leaves it.

static cog_vec2 moved, dragged, on_title_bar;

static int body_moving(void *) {
    cog_macos_read_window(&window);
    cog_macos_post_mouse_move(40, 30, 0, 0, -1);
    platform_api->test_step();
    moved = platform_api->get_mouse_position();
    cog_macos_post_mouse_move(61.5, 22, 0, 0, 0);
    platform_api->test_step();
    dragged = platform_api->get_mouse_position();
    cog_macos_post_mouse_move(40, window.height + 10, 0, 0, -1);
    platform_api->test_step();
    on_title_bar = platform_api->get_mouse_position();
    return 0;
}

TEST_CHILD(posts_moves) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_WINDOWED(update_nothing, body_moving);
    check_vec2(pixels(40, 30), moved);
    check_vec2(pixels(61.5, 22), dragged);
    check_vec2(pixels(61.5, 22), on_title_bar);
}

TEST(a_posted_move_or_drag_reads_its_position_in_window_pixels_from_the_top_left_at_the_backing_scale) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_moves, &child);
    check_child(&child);
}

// The events' deltas add up within a step, and read zero in the next.

static cog_vec2 summed, after;

static int body_summing_deltas(void *) {
    platform_api->test_step();
    cog_macos_post_mouse_move(50, 50, 7, -3, -1);
    cog_macos_post_mouse_move(52, 52, 3, 1, -1);
    platform_api->test_step();
    summed = platform_api->get_mouse_delta();
    platform_api->test_step();
    after = platform_api->get_mouse_delta();
    return 0;
}

TEST_CHILD(posts_deltas) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_WINDOWED(update_nothing, body_summing_deltas);
    check_vec2((cog_vec2){10, -2}, summed);
    check_vec2((cog_vec2){}, after);
}

TEST(posted_motion_by_7_minus_3_and_3_1_in_one_step_reads_a_delta_of_10_minus_2_and_0_0_in_the_next) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_deltas, &child);
    check_child(&child);
}

// While the cursor is locked, motion reads in the delta and the position stays.

static bool lock_in_update;

static void update_locking(void *) {
    if (!lock_in_update) return;
    lock_in_update = false;
    platform_api->set_cursor_locked(true);
}

static bool locked;
static cog_vec2 before_lock, locked_position, locked_delta;

static int body_moving_locked(void *) {
    cog_macos_read_window(&window);
    // A lock holds only while the window has focus, which CI's runner never gives it.
    if (!cog_window_reported()->focused) platform_api->test_window_focus(true);
    cog_macos_post_mouse_move(40, 30, 0, 0, -1);
    lock_in_update = true;
    platform_api->test_step();
    before_lock = platform_api->get_mouse_position();
    platform_api->test_step();
    locked = platform_api->is_cursor_locked();
    cog_macos_post_mouse_move(100, 80, 5, 4, -1);
    cog_macos_post_mouse_move(20, 10, -1, 2, 0);
    platform_api->test_step();
    locked_position = platform_api->get_mouse_position();
    locked_delta = platform_api->get_mouse_delta();
    return 0;
}

TEST_CHILD(posts_motion_while_locked) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_WINDOWED(update_locking, body_moving_locked);
    check_vec2(pixels(40, 30), before_lock);
    CHECK(locked);
    check_vec2(before_lock, locked_position);
    check_vec2((cog_vec2){4, 6}, locked_delta);
}

TEST(while_the_cursor_is_locked_posted_motion_reads_in_the_delta_and_the_position_stays_where_it_was) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_motion_while_locked, &child);
    check_child(&child);
}

// Each of the five buttons, posted down and up in one step: pressed and released, not down, and listed as a press and
// a release at the mouse; then none of the three.

static bool pressed[COG_MOUSE_BUTTON_COUNT], released[COG_MOUSE_BUTTON_COUNT], down[COG_MOUSE_BUTTON_COUNT],
    others[COG_MOUSE_BUTTON_COUNT], later[COG_MOUSE_BUTTON_COUNT], listed[COG_MOUSE_BUTTON_COUNT];

static int body_clicking_each_button(void *) {
    platform_api->test_step();
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        cog_macos_post_mouse_button(button, true, 40, 30);
        cog_macos_post_mouse_button(button, false, 40, 30);
        platform_api->test_step();
        pressed[button] = platform_api->is_mouse_button_pressed(button);
        released[button] = platform_api->is_mouse_button_released(button);
        down[button] = platform_api->is_mouse_button_down(button);
        char events[256], expected[128];
        describe_input_events(events, sizeof events);
        cog_vec2 at = platform_api->get_mouse_position();
        snprintf(expected, sizeof expected, "press %1$s %2$g,%3$g mouse | release %1$s %2$g,%3$g mouse",
                 input_button_names[button], (double)at.x, (double)at.y);
        listed[button] = strcmp(events, expected) == 0;
        for (cog_mouse_button other = COG_MOUSE_LEFT; other < COG_MOUSE_BUTTON_COUNT; other++)
            if (other != button) others[button] |= platform_api->is_mouse_button_pressed(other);
        platform_api->test_step();
        later[button] = platform_api->is_mouse_button_pressed(button) || platform_api->is_mouse_button_released(button);
    }
    return 0;
}

TEST_CHILD(posts_each_button) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_WINDOWED(update_nothing, body_clicking_each_button);
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        CHECK(pressed[button] && released[button]);
        CHECK(!down[button] && !others[button] && !later[button]);
        CHECK(listed[button]);
    }
}

TEST(each_of_the_five_buttons_posted_down_and_up_reads_pressed_and_released_as_its_cog_mouse_button) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_each_button, &child);
    check_child(&child);
}

// The wheel in notches, +Y away from the user and +X to the right: a line a notch, a precise device's ten points a
// notch, and natural scrolling's inverted deltas turned back; each turn listed at the mouse, precise where its deltas
// are.

static cog_vec2 away, sideways, inverted, precise, none;
static bool away_listed, precise_listed;

// Whether the step listed turns of notches 0,y on Y alone, at the mouse, precise where said.
static bool turns_listed(int turns, float y, bool precise_turns) {
    char events[256], expected[256] = "";
    describe_input_events(events, sizeof events);
    cog_vec2 at = platform_api->get_mouse_position();
    for (int i = 0; i < turns; i++)
        snprintf(expected + strlen(expected), sizeof expected - strlen(expected), "%swheel 0,%g at %g,%g mouse%s",
                 i ? " | " : "", (double)y, (double)at.x, (double)at.y, precise_turns ? " precise" : "");
    return strcmp(events, expected) == 0;
}

static int body_scrolling(void *) {
    platform_api->test_step();
    cog_macos_post_scroll(40, 30, 0, 1, false, false);
    platform_api->test_step();
    away = platform_api->get_mouse_wheel();
    away_listed = turns_listed(1, 1, false);
    cog_macos_post_scroll(40, 30, -1, 0, false, false);
    platform_api->test_step();
    sideways = platform_api->get_mouse_wheel();
    cog_macos_post_scroll(40, 30, 1, -1, false, true);
    platform_api->test_step();
    inverted = platform_api->get_mouse_wheel();
    cog_macos_post_scroll(40, 30, 0, 5, true, false);
    cog_macos_post_scroll(40, 30, 0, 5, true, false);
    platform_api->test_step();
    precise = platform_api->get_mouse_wheel();
    precise_listed = turns_listed(2, 0.5f, true);
    platform_api->test_step();
    none = platform_api->get_mouse_wheel();
    return 0;
}

TEST_CHILD(posts_scrolls) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_WINDOWED(update_nothing, body_scrolling);
    check_vec2((cog_vec2){0, 1}, away);
    check_vec2((cog_vec2){1, 0}, sideways);
    check_vec2((cog_vec2){1, 1}, inverted);
    check_vec2((cog_vec2){0, 1}, precise);
    check_vec2((cog_vec2){}, none);
    CHECK(away_listed);
    CHECK(precise_listed);
}

TEST(a_posted_line_away_reads_0_1_a_sideways_line_reads_in_x_and_two_precise_half_lines_read_0_1_listed_precise) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_scrolls, &child);
    check_child(&child);
}

#endif
