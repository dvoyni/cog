// Linux's Wayland mouse and cursor, as wayland_mouse.c and wayland_cursor.c read and set them: positions in pixels at
// scale 2 and their change as the delta, the five buttons with the leave releasing those still down, each listed in the
// ordered events, the wheel's value120, discrete and continuous axes closed by frames, listed precise by their source,
// the lock's locked and unlocked with relative motion as the delta, the cursor's shapes through cursor-shape-v1 with
// the last enter's serial, hiding, and the theme's image without it; then locking and changing shapes with the
// compositor's own requests, with no protocol error (api.md, Input and Window: Cursor; architecture.md, Input, Window
// and Testing). cog_test_run runs once per process, so each test runs its body in a child, on a Wayland window under
// the compositor WAYLAND_DISPLAY names.
//
// No client can move another's pointer on Wayland, and a compositor without a seat, as headless weston is, has no
// pointer at all, so the tests hand the pointer's, relative-pointer's and pointer-constraints' events on through the
// listeners' own calls in wayland.h, with a pointer and managers of the test's own whose requests it records. Real
// use is left to the checklist. Each body reads the input snapshot it takes itself, between steps, so events the
// compositor sends meanwhile do not reach what it reads.

// unsetenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "platform/builtin/linux/wayland.h"

#include <linux/input-event-codes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
}

// Whether a compositor offering xdg-shell answers WAYLAND_DISPLAY, through a connection of the test's own: NULL, or
// why not.
static const char *why_no_compositor(void) {
    const char *why_not = cog_wayland_connect();
    if (why_not) return why_not;
    size_t count;
    const char *const *globals = cog_wayland_globals(&count);
    bool xdg_shell = false;
    for (size_t i = 0; i < count; i++) xdg_shell = xdg_shell || strcmp(globals[i], "xdg_wm_base") == 0;
    cog_wayland_disconnect();
    return xdg_shell ? nullptr : "the Wayland compositor offers no xdg-shell, so no window opens on it";
}

#define SKIP_WITHOUT_WAYLAND_COMPOSITOR()                                                                              \
    do {                                                                                                               \
        const char *no_compositor_ = why_no_compositor();                                                              \
        if (no_compositor_) SKIP("no Wayland compositor answers: %s", no_compositor_);                                 \
    } while (0)

// The child's output with the one line telling that Wayland is taken anyway, where the compositor lacks fifo-v1, left
// out.
static void drop_anyway_line(struct test_child *child) {
    static const char anyway[] = "WARN: cog_run: the window is Wayland's anyway, paced by frame callbacks: ";
    char *line = strstr(child->output, anyway);
    if (!line) return;
    char *end = strchr(line, '\n');
    end = end ? end + 1 : line + strlen(line);
    memmove(line, end, strlen(end) + 1);
}

static void check_wayland_child(struct test_child *child) {
    drop_anyway_line(child);
    check_child(child);
}

// A fake surface, so the tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Runs body on a Wayland window, with no X11 display to fall back to.
static void run_on_wayland(cog_test_fn body) {
    unsetenv("DISPLAY");
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr));
}

// The window activated, as the compositor's configure at its own size says, so that it has focus.
static void activate_window(void) {
    cog_size size = cog_wayland_logical_size();
    cog_wayland_hear_toplevel_configure(size.w, size.h, (const uint32_t[]){XDG_TOPLEVEL_STATE_ACTIVATED}, 1);
    cog_wayland_take_configure();
}

// ---- The pointer, at scale 2

static struct {
    cog_vec2 entered, entered_delta, moved, moved_delta, moved_again_delta, after_leave;
    char entered_events[128], moved_events[128], moved_again_events[128], after_leave_events[128];
} positions_read;

static int body_moving(void *) {
    platform_api->test_step();
    cog_wayland_take_scale(2);
    cog_input_snapshot();
    cog_wayland_hear_pointer_enter(5, 10, 20);
    cog_input_snapshot();
    positions_read.entered = platform_api->get_mouse_position();
    positions_read.entered_delta = platform_api->get_mouse_delta();
    describe_input_events(positions_read.entered_events, sizeof positions_read.entered_events);
    cog_wayland_hear_pointer_motion(30.5, 40.25);
    cog_input_snapshot();
    positions_read.moved = platform_api->get_mouse_position();
    positions_read.moved_delta = platform_api->get_mouse_delta();
    describe_input_events(positions_read.moved_events, sizeof positions_read.moved_events);
    cog_wayland_hear_pointer_motion(32, 41);
    cog_wayland_hear_pointer_motion(35, 40);
    cog_input_snapshot();
    positions_read.moved_again_delta = platform_api->get_mouse_delta();
    describe_input_events(positions_read.moved_again_events, sizeof positions_read.moved_again_events);
    // Over a libdecor frame's decorations, or elsewhere, the pointer's motion is not the window's.
    cog_wayland_hear_pointer_leave();
    cog_wayland_hear_pointer_motion(1, 1);
    cog_input_snapshot();
    positions_read.after_leave = platform_api->get_mouse_position();
    describe_input_events(positions_read.after_leave_events, sizeof positions_read.after_leave_events);
    return 0;
}

TEST_CHILD(wayland_mouse_moves_at_scale_2) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_moving);
    check_vec2((cog_vec2){20, 40}, positions_read.entered);
    check_vec2((cog_vec2){0, 0}, positions_read.entered_delta);
    check_vec2((cog_vec2){61, 80.5f}, positions_read.moved);
    check_vec2((cog_vec2){41, 40.5f}, positions_read.moved_delta);
    check_vec2((cog_vec2){9, -0.5f}, positions_read.moved_again_delta);
    check_vec2((cog_vec2){70, 80}, positions_read.after_leave);
    CHECK_EQ_STR("move left 20,40 mouse", positions_read.entered_events);
    CHECK_EQ_STR("move left 61,80.5 mouse", positions_read.moved_events);
    CHECK_EQ_STR("move left 64,82 mouse | move left 70,80 mouse", positions_read.moved_again_events);
    CHECK_EQ_STR("", positions_read.after_leave_events);
}

TEST(at_scale_2_a_wayland_pointers_enter_and_motion_give_the_position_in_pixels_and_its_change_as_the_delta) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_mouse_moves_at_scale_2, &child);
    check_wayland_child(&child);
}

// ---- The buttons

static struct {
    bool down[COG_MOUSE_BUTTON_COUNT], pressed[COG_MOUSE_BUTTON_COUNT], released[COG_MOUSE_BUTTON_COUNT];
    bool down_after_leave[COG_MOUSE_BUTTON_COUNT], released_by_leave[COG_MOUSE_BUTTON_COUNT];
    cog_vec2 position;
    char pressed_events[512], leave_events[256];
} buttons_read;

static void press(uint32_t button, bool down) {
    cog_wayland_hear_pointer_button(button, down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
}

static int body_pressing(void *) {
    platform_api->test_step();
    cog_wayland_hear_pointer_enter(1, 5, 5);
    cog_input_snapshot();
    press(BTN_LEFT, true);
    press(BTN_RIGHT, true);
    press(BTN_MIDDLE, true);
    press(BTN_MIDDLE, false);
    press(BTN_SIDE, true);
    press(BTN_EXTRA, true);
    press(BTN_EXTRA, false);
    press(BTN_TASK, true); // none of cog's
    cog_input_snapshot();
    for (int i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) {
        buttons_read.down[i] = platform_api->is_mouse_button_down((cog_mouse_button)i);
        buttons_read.pressed[i] = platform_api->is_mouse_button_pressed((cog_mouse_button)i);
        buttons_read.released[i] = platform_api->is_mouse_button_released((cog_mouse_button)i);
    }
    buttons_read.position = platform_api->get_mouse_position();
    describe_input_events(buttons_read.pressed_events, sizeof buttons_read.pressed_events);
    cog_wayland_hear_pointer_leave();
    cog_input_snapshot();
    for (int i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) {
        buttons_read.down_after_leave[i] = platform_api->is_mouse_button_down((cog_mouse_button)i);
        buttons_read.released_by_leave[i] = platform_api->is_mouse_button_released((cog_mouse_button)i);
    }
    describe_input_events(buttons_read.leave_events, sizeof buttons_read.leave_events);
    return 0;
}

TEST_CHILD(wayland_mouse_presses_five_buttons) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_pressing);
    // Left, right, middle, back, forward.
    static const bool down[] = {true, true, false, true, false}, released[] = {false, false, true, false, true};
    for (int i = 0; i < COG_MOUSE_BUTTON_COUNT; i++) {
        CHECK(buttons_read.down[i] == down[i]);
        CHECK(buttons_read.pressed[i]);
        CHECK(buttons_read.released[i] == released[i]);
        CHECK(!buttons_read.down_after_leave[i]);
        CHECK(buttons_read.released_by_leave[i] == down[i]);
    }
    // Each listed in order at the pointer, the leave's as releases.
    char expected[512];
    snprintf(expected, sizeof expected,
             "press left %1$g,%2$g mouse | press right %1$g,%2$g mouse | press middle %1$g,%2$g mouse | "
             "release middle %1$g,%2$g mouse | press back %1$g,%2$g mouse | press forward %1$g,%2$g mouse | "
             "release forward %1$g,%2$g mouse",
             (double)buttons_read.position.x, (double)buttons_read.position.y);
    CHECK_EQ_STR(expected, buttons_read.pressed_events);
    snprintf(expected, sizeof expected,
             "release left %1$g,%2$g mouse | release right %1$g,%2$g mouse | release back %1$g,%2$g mouse",
             (double)buttons_read.position.x, (double)buttons_read.position.y);
    CHECK_EQ_STR(expected, buttons_read.leave_events);
}

TEST(wayland_pointer_buttons_read_as_the_five_buttons_and_its_leave_releases_those_still_down) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_mouse_presses_five_buttons, &child);
    check_wayland_child(&child);
}

// ---- The wheel

static struct {
    cog_vec2 before_frame, value120, discrete, continuous, inverted;
} wheel_read;

static cog_vec2 snapshot_wheel(void) {
    cog_input_snapshot();
    return platform_api->get_mouse_wheel();
}

static int body_scrolling(void *) {
    platform_api->test_step();
    cog_wayland_hear_pointer_enter(1, 5, 5);
    // value120 counts over discrete steps and the continuous value, once a frame closes it.
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_VERTICAL_SCROLL, -15);
    cog_wayland_hear_pointer_axis_discrete(WL_POINTER_AXIS_VERTICAL_SCROLL, -3);
    cog_wayland_hear_pointer_axis_value120(WL_POINTER_AXIS_VERTICAL_SCROLL, -120);
    wheel_read.before_frame = snapshot_wheel();
    cog_wayland_hear_pointer_frame();
    wheel_read.value120 = snapshot_wheel();
    // Discrete steps count over the continuous value.
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_HORIZONTAL_SCROLL, 30);
    cog_wayland_hear_pointer_axis_discrete(WL_POINTER_AXIS_HORIZONTAL_SCROLL, 2);
    cog_wayland_hear_pointer_axis_discrete(WL_POINTER_AXIS_VERTICAL_SCROLL, 1);
    cog_wayland_hear_pointer_frame();
    wheel_read.discrete = snapshot_wheel();
    // The continuous value over 10, of two frames.
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_VERTICAL_SCROLL, 10);
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_HORIZONTAL_SCROLL, -2.5);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_VERTICAL_SCROLL, 5);
    cog_wayland_hear_pointer_frame();
    wheel_read.continuous = snapshot_wheel();
    // Natural scrolling's inverted axis, turned back to the device's own direction.
    cog_wayland_hear_pointer_axis_relative_direction(WL_POINTER_AXIS_VERTICAL_SCROLL,
                                                     WL_POINTER_AXIS_RELATIVE_DIRECTION_INVERTED);
    cog_wayland_hear_pointer_axis_value120(WL_POINTER_AXIS_VERTICAL_SCROLL, 240);
    cog_wayland_hear_pointer_frame();
    wheel_read.inverted = snapshot_wheel();
    return 0;
}

TEST_CHILD(wayland_mouse_scrolls) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_scrolling);
    check_vec2((cog_vec2){0, 0}, wheel_read.before_frame);
    check_vec2((cog_vec2){0, 1}, wheel_read.value120);
    check_vec2((cog_vec2){2, -1}, wheel_read.discrete);
    check_vec2((cog_vec2){-0.25f, -1.5f}, wheel_read.continuous);
    check_vec2((cog_vec2){0, 2}, wheel_read.inverted);
}

TEST(a_wayland_axis_value120_of_minus_120_gives_a_notch_on_y_and_discrete_and_continuous_axes_count_at_their_frame) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_mouse_scrolls, &child);
    check_wayland_child(&child);
}

// Each frame's turn listed, precise where its axis source is a finger or a continuous device, and where no source is
// told, as by a pointer older than version 5, where it turns a fraction of a notch; a wheel's or a tilted wheel's is
// not. At scale 1, whatever the compositor's output, so the positions listed are the surface's own.

static char precise_events[512];

static int body_scrolling_precisely(void *) {
    platform_api->test_step();
    cog_wayland_take_scale(1);
    cog_wayland_hear_pointer_enter(1, 5, 6);
    cog_wayland_hear_pointer_axis_source(WL_POINTER_AXIS_SOURCE_WHEEL);
    cog_wayland_hear_pointer_axis_value120(WL_POINTER_AXIS_VERTICAL_SCROLL, -120);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis_source(WL_POINTER_AXIS_SOURCE_FINGER);
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_VERTICAL_SCROLL, 10);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis_source(WL_POINTER_AXIS_SOURCE_CONTINUOUS);
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_HORIZONTAL_SCROLL, 20);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis_source(WL_POINTER_AXIS_SOURCE_WHEEL_TILT);
    cog_wayland_hear_pointer_axis_discrete(WL_POINTER_AXIS_HORIZONTAL_SCROLL, 1);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis(WL_POINTER_AXIS_VERTICAL_SCROLL, 5);
    cog_wayland_hear_pointer_frame();
    cog_wayland_hear_pointer_axis_discrete(WL_POINTER_AXIS_VERTICAL_SCROLL, 1);
    cog_wayland_hear_pointer_frame();
    cog_input_snapshot();
    describe_input_events(precise_events, sizeof precise_events);
    return 0;
}

TEST_CHILD(wayland_mouse_scrolls_precisely) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_scrolling_precisely);
    CHECK_EQ_STR("move left 5,6 mouse | wheel 0,1 at 5,6 mouse | wheel 0,-1 at 5,6 mouse precise | "
                 "wheel 2,0 at 5,6 mouse precise | wheel 1,0 at 5,6 mouse | wheel 0,-0.5 at 5,6 mouse precise | "
                 "wheel 0,-1 at 5,6 mouse",
                 precise_events);
}

TEST(a_wayland_frame_from_a_finger_or_continuous_source_lists_its_turn_precise_and_a_wheels_or_a_whole_notch_not) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_mouse_scrolls_precisely, &child);
    check_wayland_child(&child);
}

// ---- A pointer and managers of the test's own, whose requests are heard in order

static int fake_pointer, fake_shape_manager, fake_shape_device, fake_constraints, fake_lock;
static char heard[1024];

static void hear(const char *format, ...) {
    size_t length = strlen(heard);
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(heard + length, sizeof heard - length, format, arguments);
    va_end(arguments);
}

static struct wp_cursor_shape_device_v1 *get_fake_shape_device(struct wp_cursor_shape_manager_v1 *manager,
                                                               struct wl_pointer *pointer) {
    hear(manager == (void *)&fake_shape_manager && pointer == (void *)&fake_pointer ? "device " : "device-of-another ");
    return (struct wp_cursor_shape_device_v1 *)&fake_shape_device;
}

static void set_fake_shape(struct wp_cursor_shape_device_v1 *device, uint32_t serial, uint32_t shape) {
    hear(device == (void *)&fake_shape_device ? "shape %u %u " : "shape-of-another ", serial, shape);
}

static struct wl_surface *theme_surface_set;

static void set_fake_cursor(struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, int32_t, int32_t) {
    if (pointer != (void *)&fake_pointer) {
        hear("cursor-of-another ");
        return;
    }
    if (surface) theme_surface_set = surface;
    hear(surface == cog_wayland_surface() ? "cursor %u window "
         : surface                        ? "cursor %u surface "
                                          : "cursor %u none ",
         serial);
}

static struct zwp_locked_pointer_v1 *lock_fake_pointer(struct zwp_pointer_constraints_v1 *constraints,
                                                       struct wl_surface *surface, struct wl_pointer *pointer) {
    bool own = constraints == (void *)&fake_constraints && pointer == (void *)&fake_pointer;
    hear(own && surface == cog_wayland_surface() ? "lock " : "lock-another ");
    return (struct zwp_locked_pointer_v1 *)&fake_lock;
}

static void destroy_fake_lock(struct zwp_locked_pointer_v1 *lock) {
    hear(lock == (void *)&fake_lock ? "unlock " : "unlock-another ");
}

// The fakes in place of the compositor's own, cursor-shape-v1's manager where shaped.
static void use_fake_pointer(bool shaped) {
    cog_wayland_pointer = (struct wl_pointer *)&fake_pointer;
    cog_wayland_cursor_shape_manager = shaped ? (struct wp_cursor_shape_manager_v1 *)&fake_shape_manager : nullptr;
    cog_wayland_pointer_constraints = (struct zwp_pointer_constraints_v1 *)&fake_constraints;
    cog_wayland_cursor_requests = (cog_wayland_cursor_calls){
        .get_shape_device = get_fake_shape_device,
        .set_shape = set_fake_shape,
        .set_cursor = set_fake_cursor,
        .lock_pointer = lock_fake_pointer,
        .destroy_locked_pointer = destroy_fake_lock,
    };
}

// What heard holds, from its start, and heard emptied.
static void take_heard(char *taken, size_t size) {
    snprintf(taken, size, "%s", heard);
    heard[0] = '\0';
}

// ---- The lock

// The lock as each update read it, the last.
static bool locked_in_update;

static void update_reading_the_lock(void *) {
    locked_in_update = platform_api->is_cursor_locked();
}

static struct {
    char asked[64], heard_locked[64], heard_unlocked[64], heard_let_go[64];
    bool before, after_locked, after_unlocked;
    cog_vec2 position_before, locked_position, locked_delta, unlocked_position, unlocked_delta, moved_delta;
} lock_read;

static int body_locking(void *) {
    platform_api->test_step();
    cog_wayland_take_scale(1);
    use_fake_pointer(true);
    activate_window();
    cog_wayland_hear_pointer_enter(9, 10, 10);
    cog_input_snapshot();
    lock_read.position_before = platform_api->get_mouse_position();
    heard[0] = '\0';
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    take_heard(lock_read.asked, sizeof lock_read.asked);
    lock_read.before = locked_in_update;
    // Locked: relative motion adds up, pointer motion is dropped.
    cog_wayland_hear_locked();
    take_heard(lock_read.heard_locked, sizeof lock_read.heard_locked);
    cog_wayland_hear_relative_motion(3, 4);
    cog_wayland_hear_pointer_motion(50, 50);
    cog_wayland_hear_relative_motion(-1, 0.5);
    cog_input_snapshot();
    lock_read.locked_position = platform_api->get_mouse_position();
    lock_read.locked_delta = platform_api->get_mouse_delta();
    platform_api->test_step();
    lock_read.after_locked = locked_in_update;
    // Unlocked, the persistent lock kept: relative motion adds nothing, and the first motion places the mouse.
    cog_wayland_hear_unlocked();
    take_heard(lock_read.heard_unlocked, sizeof lock_read.heard_unlocked);
    cog_wayland_hear_relative_motion(7, 7);
    cog_wayland_hear_pointer_motion(20, 30);
    cog_input_snapshot();
    lock_read.unlocked_position = platform_api->get_mouse_position();
    lock_read.unlocked_delta = platform_api->get_mouse_delta();
    cog_wayland_hear_pointer_motion(21, 30);
    cog_input_snapshot();
    lock_read.moved_delta = platform_api->get_mouse_delta();
    platform_api->test_step();
    lock_read.after_unlocked = locked_in_update;
    platform_api->set_cursor_locked(false);
    platform_api->test_step();
    take_heard(lock_read.heard_let_go, sizeof lock_read.heard_let_go);
    return 0;
}

TEST_CHILD(wayland_cursor_locks) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_lock, nullptr);
    run_on_wayland(body_locking);
    CHECK_EQ_STR("lock ", lock_read.asked);
    CHECK(!lock_read.before);
    // Locked, the cursor is hidden.
    CHECK_EQ_STR("cursor 9 none ", lock_read.heard_locked);
    check_vec2(lock_read.position_before, lock_read.locked_position);
    check_vec2((cog_vec2){2, 4.5f}, lock_read.locked_delta);
    CHECK(lock_read.after_locked);
    CHECK_EQ_STR("shape 9 1 ", lock_read.heard_unlocked);
    check_vec2((cog_vec2){20, 30}, lock_read.unlocked_position);
    check_vec2((cog_vec2){0, 0}, lock_read.unlocked_delta);
    check_vec2((cog_vec2){1, 0}, lock_read.moved_delta);
    CHECK(!lock_read.after_unlocked);
    CHECK_EQ_STR("unlock ", lock_read.heard_let_go);
}

TEST(a_wayland_lock_fed_locked_reads_true_at_the_next_update_with_relative_motion_as_the_delta_and_unlocked_false) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_cursor_locks, &child);
    check_wayland_child(&child);
}

static struct {
    char heard_asked[64];
    bool after_asked, after_locked;
} unconstrained_read;

static int body_locking_unconstrained(void *) {
    platform_api->test_step();
    use_fake_pointer(true);
    cog_wayland_pointer_constraints = nullptr;
    activate_window();
    cog_wayland_hear_pointer_enter(3, 10, 10);
    heard[0] = '\0';
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    unconstrained_read.after_asked = locked_in_update;
    cog_wayland_hear_locked();
    platform_api->test_step();
    unconstrained_read.after_locked = locked_in_update;
    take_heard(unconstrained_read.heard_asked, sizeof unconstrained_read.heard_asked);
    return 0;
}

TEST_CHILD(wayland_cursor_locks_without_pointer_constraints) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_lock, nullptr);
    run_on_wayland(body_locking_unconstrained);
    CHECK_EQ_STR("", unconstrained_read.heard_asked);
    CHECK(!unconstrained_read.after_asked);
    CHECK(!unconstrained_read.after_locked);
}

TEST(without_pointer_constraints_a_wayland_lock_asked_reads_false) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_cursor_locks_without_pointer_constraints, &child);
    check_wayland_child(&child);
}

// ---- The shapes

static char shapes_heard[512];

static int body_shaping(void *) {
    platform_api->test_step();
    use_fake_pointer(true);
    heard[0] = '\0';
    // The arrow at the enter, and each shape set after with its serial.
    cog_wayland_hear_pointer_enter(21, 10, 10);
    for (cog_cursor shape = COG_CURSOR_TEXT; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        platform_api->test_step();
    }
    // A new enter sets the shape again with its own serial; hiding sets no surface, and showing the shape kept.
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->test_step();
    cog_wayland_hear_pointer_enter(22, 10, 10);
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    platform_api->set_cursor(COG_CURSOR_TEXT);
    platform_api->test_step();
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    // While the pointer is elsewhere, nothing is set until it enters.
    cog_wayland_hear_pointer_leave();
    platform_api->set_cursor(COG_CURSOR_WAIT);
    platform_api->test_step();
    cog_wayland_hear_pointer_enter(23, 10, 10);
    take_heard(shapes_heard, sizeof shapes_heard);
    return 0;
}

TEST_CHILD(wayland_cursor_sets_shapes) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_shaping);
    CHECK_EQ_STR("device shape 21 1 shape 21 9 shape 21 4 shape 21 8 shape 21 26 shape 21 27 shape 21 15 shape 21 6 "
                 "shape 21 29 shape 21 28 shape 21 13 shape 21 4 shape 22 4 cursor 22 none shape 22 9 shape 23 6 ",
                 shapes_heard);
}

TEST(with_cursor_shape_v1_each_wayland_cursor_set_sends_its_shape_with_the_last_enters_serial_and_hiding_no_surface) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_cursor_sets_shapes, &child);
    check_wayland_child(&child);
}

static struct {
    char heard_entering[64], heard_hidden[64];
    bool own_surface;
} theme_read;

static int body_using_the_theme(void *) {
    platform_api->test_step();
    use_fake_pointer(false);
    cog_wayland_take_scale(2);
    heard[0] = '\0';
    cog_wayland_hear_pointer_enter(31, 10, 10);
    take_heard(theme_read.heard_entering, sizeof theme_read.heard_entering);
    theme_read.own_surface = theme_surface_set && theme_surface_set != cog_wayland_surface();
    platform_api->set_cursor(COG_CURSOR_RESIZE_H);
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    take_heard(theme_read.heard_hidden, sizeof theme_read.heard_hidden);
    return 0;
}

TEST_CHILD(wayland_cursor_uses_the_theme) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_using_the_theme);
    CHECK_EQ_STR("cursor 31 surface ", theme_read.heard_entering);
    CHECK(theme_read.own_surface);
    CHECK_EQ_STR("cursor 31 none ", theme_read.heard_hidden);
}

TEST(without_cursor_shape_v1_the_wayland_cursor_is_the_themes_image_on_a_surface_of_its_own) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    const char *no_library = cog_wayland_cursor_load();
    if (no_library) SKIP("%s, so there is no theme", no_library);
    struct test_child child;
    SPAWN(wayland_cursor_uses_the_theme, &child);
    check_wayland_child(&child);
}

// ---- With the compositor's own requests: locking and changing shapes give no protocol error, which would end the run.
// Where the compositor has no seat, as headless weston, there is no pointer, so nothing is sent.

static int body_locking_and_shaping(void *) {
    platform_api->test_step();
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        platform_api->test_step();
    }
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    platform_api->set_cursor_visible(true);
    platform_api->set_cursor_locked(false);
    platform_api->test_step();
    // A round trip, so the compositor has answered every request.
    cog_wayland.wl_display_roundtrip(cog_wayland_connection());
    platform_api->test_step();
    return 0;
}

TEST_CHILD(wayland_cursor_locks_and_shapes_with_the_compositor) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_on_wayland(body_locking_and_shaping);
}

TEST(under_a_wayland_compositor_locking_and_changing_cursor_shapes_gives_no_protocol_error) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_cursor_locks_and_shapes_with_the_compositor, &child);
    check_wayland_child(&child);
}

#endif
