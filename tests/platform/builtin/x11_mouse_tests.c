// Linux's mouse on X11, through XInput 2: scroll valuators' events fed through platform's private header, and under an
// X server, XTest's motion read as the position in window pixels and its change, raw motion while the cursor is locked,
// the five buttons, the wheel's buttons, and a focus loss releasing what is down, each listed in the ordered events, a
// valuator's turn of a fraction of a notch as precise, the focus loss as cancels (api.md, Input; architecture.md, Input
// and Testing). cog_test_run runs once per process, so each engine test runs its body in a child.
//
// XTest's motion and buttons act on the X server as the user's own mouse would, so those tests run only on CI's
// disposable runner, where GITHUB_ACTIONS is "true", under its own Xvfb. The test's connection and cog's are two
// clients of the server: XTest's events have been delivered once the test's XSync returns, and cog_x11_sync then reads
// them, for the next step to take. A window manager's passive grabs, as openbox's on buttons 1 to 3, give a button's
// events once it has handled them, so the button tests step until a button reads as it should.
//
// Each child unsets WAYLAND_DISPLAY, so its window is X11's under a Wayland compositor too.

// unsetenv and usleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "platform/builtin/linux/x11.h"

#include <X11/extensions/XTest.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
}

// Scroll valuators, fed: a touchpad of device id 11 whose valuator 2 scrolls down by 15 a notch and valuator 3 right by
// 10, its X valuator 0 beside them.

static XIScrollClassInfo fed_vertical = {
    .type = XIScrollClass, .sourceid = 11, .number = 2, .scroll_type = XIScrollTypeVertical, .increment = 15};
static XIScrollClassInfo fed_horizontal = {
    .type = XIScrollClass, .sourceid = 11, .number = 3, .scroll_type = XIScrollTypeHorizontal, .increment = 10};
static XIAnyClassInfo *fed_classes[] = {(XIAnyClassInfo *)&fed_vertical, (XIAnyClassInfo *)&fed_horizontal};
static XIDeviceInfo fed_device = {.deviceid = 11, .classes = fed_classes, .num_classes = 2};
static int fed_queries;

static XIDeviceInfo *query_fed_device(Display *, int id, int *count) {
    fed_queries++;
    *count = id == fed_device.deviceid ? 1 : 0;
    return *count ? &fed_device : nullptr;
}

static void free_nothing(XIDeviceInfo *) {}

static void feed(int type, void *data) {
    cog_x11_read_xi2_event(&(XGenericEventCookie){.type = GenericEvent, .evtype = type, .data = data});
}

// An XI2 motion of the touchpad over the window's point 50, 60, moving the valuators numbers name to values, with
// flags.
static void feed_motion_flagged(int flags, int count, const int *numbers, double *values) {
    unsigned char mask[1] = {};
    for (int i = 0; i < count; i++) XISetMask(mask, numbers[i]);
    feed(XI_Motion, &(XIDeviceEvent){.evtype = XI_Motion,
                                     .deviceid = 2,
                                     .sourceid = 11,
                                     .event_x = 50,
                                     .event_y = 60,
                                     .flags = flags,
                                     .valuators = {.mask_len = sizeof mask, .mask = mask, .values = values}});
}

static void feed_motion(int count, const int *numbers, double *values) {
    feed_motion_flagged(0, count, numbers, values);
}

static void feed_button(int button, int type, int flags) {
    feed(type, &(XIDeviceEvent){.evtype = type, .deviceid = 2, .sourceid = 11, .detail = button, .flags = flags});
}

static void feed_emulated_click(int button) {
    feed_button(button, XI_ButtonPress, XIPointerEmulated);
    feed_button(button, XI_ButtonRelease, XIPointerEmulated);
}

TEST_CHILD(x11_mouse_scrolls_by_valuators) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_xi.XIQueryDevice = query_fed_device;
    cog_xi.XIFreeDeviceInfo = free_nothing;
    // The first values set where the changes count from.
    feed_motion(3, (const int[]){0, 2, 3}, (double[]){500, 100, 40});
    feed_motion(1, (const int[]){2}, (double[]){145});
    feed_motion(2, (const int[]){0, 3}, (double[]){510, 55});
    feed_emulated_click(5);
    feed_emulated_click(7);
    cog_input_snapshot();
    check_vec2((cog_vec2){1.5f, -3}, platform_api->get_mouse_wheel());
    // X11 tells no precise device, so each turn is listed precise where it holds a fraction of a notch.
    char events[256];
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("move left 50,60 mouse | wheel 0,-3 at 50,60 mouse | wheel 1.5,0 at 50,60 mouse precise", events);
    // Entering the window, the next values set where the changes count from again; a button not emulated counts.
    feed(XI_Enter, &(XIEnterEvent){.evtype = XI_Enter, .deviceid = 2, .sourceid = 11});
    feed_motion(2, (const int[]){2, 3}, (double[]){400, -20});
    feed_button(4, XI_ButtonPress, 0);
    feed_button(4, XI_ButtonRelease, 0);
    cog_input_snapshot();
    check_vec2((cog_vec2){0, 1}, platform_api->get_mouse_wheel());
    feed_motion(1, (const int[]){2}, (double[]){370});
    cog_input_snapshot();
    check_vec2((cog_vec2){0, 2}, platform_api->get_mouse_wheel());
    // The valuators' motion the server emulates from a wheel's button adds nothing, and the next counts from it.
    feed_motion_flagged(XIPointerEmulated, 1, (const int[]){2}, (double[]){355});
    feed_motion(1, (const int[]){2}, (double[]){385});
    cog_input_snapshot();
    check_vec2((cog_vec2){0, -2}, platform_api->get_mouse_wheel());
    CHECK_EQ_INT(1, fed_queries);
    // The devices changed: the touchpad's valuators asked again, and their next values counting from there.
    feed(XI_HierarchyChanged, &(XIHierarchyEvent){.evtype = XI_HierarchyChanged});
    feed_motion(1, (const int[]){2}, (double[]){0});
    cog_input_snapshot();
    check_vec2((cog_vec2){0, 0}, platform_api->get_mouse_wheel());
    CHECK_EQ_INT(2, fed_queries);
}

TEST(x11_xi2_scroll_valuators_fed_add_their_change_over_the_increment_precise_in_fractions_emulated_buttons_nothing) {
    struct test_child child;
    SPAWN(x11_mouse_scrolls_by_valuators, &child);
    check_child(&child);
}

// Under an X server: the test's own connection, and libXtst's calls the tests make.

static Display *test_connection;

static struct {
    typeof(XTestQueryExtension) *XTestQueryExtension;
    typeof(XTestFakeMotionEvent) *XTestFakeMotionEvent;
    typeof(XTestFakeRelativeMotionEvent) *XTestFakeRelativeMotionEvent;
    typeof(XTestFakeButtonEvent) *XTestFakeButtonEvent;
} test_xtest;

// Why XTest's pointer cannot be moved here, NULL when it can; otherwise the test's connection is open, and stays open
// until the program ends, since an X server resets as its last client leaves.
static const char *why_no_x11_pointer(void) {
    if (!on_github_actions()) return "moving the pointer acts on the X server as the user's mouse, so it is left to CI";
    const char *why = cog_xlib_load();
    if (why) return why;
    const char *name = getenv("DISPLAY");
    if (!name || !*name) return "DISPLAY is not set, so no X11 window can open";
    if (!test_connection) test_connection = cog_xlib.XOpenDisplay(nullptr);
    if (!test_connection) return "the X11 display does not open, so no X11 window can";
    void *xtst = dlopen("libXtst.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!xtst) return "libXtst.so.6 could not be loaded, so the pointer cannot be moved";
    test_xtest.XTestQueryExtension = (typeof(XTestQueryExtension) *)dlsym(xtst, "XTestQueryExtension");
    test_xtest.XTestFakeMotionEvent = (typeof(XTestFakeMotionEvent) *)dlsym(xtst, "XTestFakeMotionEvent");
    test_xtest.XTestFakeRelativeMotionEvent =
        (typeof(XTestFakeRelativeMotionEvent) *)dlsym(xtst, "XTestFakeRelativeMotionEvent");
    test_xtest.XTestFakeButtonEvent = (typeof(XTestFakeButtonEvent) *)dlsym(xtst, "XTestFakeButtonEvent");
    if (!test_xtest.XTestQueryExtension || !test_xtest.XTestFakeMotionEvent ||
        !test_xtest.XTestFakeRelativeMotionEvent || !test_xtest.XTestFakeButtonEvent)
        return "libXtst.so.6 lacks a call the tests make";
    int event_base, error_base, major, minor;
    if (!test_xtest.XTestQueryExtension(test_connection, &event_base, &error_base, &major, &minor))
        return "the X server has no XTest, so the pointer cannot be moved";
    return nullptr;
}

#define SKIP_WITHOUT_X11_POINTER()                                                                                     \
    do {                                                                                                               \
        const char *no_pointer_ = why_no_x11_pointer();                                                                \
        if (no_pointer_) SKIP("%s", no_pointer_);                                                                      \
    } while (0)

// The test's requests done, and every event they gave cog's connection read, for the next step to take.
static void sync_both(void) {
    cog_xlib.XSync(test_connection, False);
    cog_x11_sync();
}

// The pointer moved by XTest to the window's point x, y, in pixels from its top left corner.
static void move_pointer(int x, int y) {
    Window root = DefaultRootWindow(test_connection), child;
    int root_x, root_y;
    cog_xlib.XTranslateCoordinates(test_connection, cog_x11_window(), root, x, y, &root_x, &root_y, &child);
    test_xtest.XTestFakeMotionEvent(test_connection, -1, root_x, root_y, CurrentTime);
    sync_both();
}

static void post_button(unsigned button, bool down) {
    test_xtest.XTestFakeButtonEvent(test_connection, button, down, CurrentTime);
    sync_both();
}

static void click(unsigned button) {
    post_button(button, true);
    post_button(button, false);
}

// A fake surface, so these tests make no GPU device, and updates, each of which takes the snapshot the body reads after
// a step.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void update_nothing(void *) {}

static int run_window(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

// Steps, the test's requests synced first, until done reads true, giving the server time between steps: false if the
// engine quits first.
static bool step_until(bool (*done)(void)) {
    while (true) {
        sync_both();
        if (!platform_api->test_step()) return false;
        if (done()) return true;
        usleep(1000);
    }
}

static bool is_focused(void) {
    return platform_api->has_window_focus();
}

static bool is_unfocused(void) {
    return !platform_api->has_window_focus();
}

// In the child: its own connection, opened as its body starts, and the window shown, with the keyboard's focus put on
// it where focused is asked: false where either fails.
static bool open_test_connection(bool focused) {
    if (why_no_x11_pointer()) return false;
    sync_both();
    if (!platform_api->test_step()) return false;
    if (!focused) return true;
    cog_xlib.XSetInputFocus(test_connection, cog_x11_window(), RevertToNone, CurrentTime);
    return step_until(is_focused);
}

// XTest's motion over the window: its point, then another, read at the next update in window pixels, the second with
// the change from the first as its delta, and listed as a move.

static cog_vec2 position_first, position_second, delta_second;
static char events_second[256];

static int body_moving(void *) {
    if (!open_test_connection(false)) return 1;
    move_pointer(40, 30);
    platform_api->test_step();
    position_first = platform_api->get_mouse_position();
    move_pointer(100, 75);
    platform_api->test_step();
    position_second = platform_api->get_mouse_position();
    delta_second = platform_api->get_mouse_delta();
    describe_input_events(events_second, sizeof events_second);
    return 0;
}

TEST_CHILD(x11_mouse_moves) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_moving));
    check_vec2((cog_vec2){40, 30}, position_first);
    check_vec2((cog_vec2){100, 75}, position_second);
    check_vec2((cog_vec2){60, 45}, delta_second);
    CHECK_EQ_STR("move left 100,75 mouse", events_second);
}

TEST(x11_xtest_motion_over_the_window_reads_its_point_in_window_pixels_at_the_next_update_and_its_change_as_delta) {
    SKIP_WITHOUT_X11_POINTER();
    struct test_child child;
    SPAWN(x11_mouse_moves, &child);
    check_child(&child);
}

// Locked, XTest's relative motions of 15, -7 and 5, 0: a delta of 20, -7 at the next update, the device's own counts
// unaccelerated, while the position stays.

static cog_vec2 position_before_lock, position_locked, delta_locked;

static int body_moving_locked(void *) {
    if (!open_test_connection(true)) return 1;
    move_pointer(160, 120);
    platform_api->test_step();
    position_before_lock = platform_api->get_mouse_position();
    platform_api->set_cursor_locked(true);
    if (!step_until(platform_api->is_cursor_locked)) return 2;
    // The raw motion's selection, made as the lock was held, sent before the motions.
    cog_x11_sync();
    test_xtest.XTestFakeRelativeMotionEvent(test_connection, 15, -7, CurrentTime);
    test_xtest.XTestFakeRelativeMotionEvent(test_connection, 5, 0, CurrentTime);
    sync_both();
    platform_api->test_step();
    position_locked = platform_api->get_mouse_position();
    delta_locked = platform_api->get_mouse_delta();
    return 0;
}

TEST_CHILD(x11_mouse_moves_locked) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_moving_locked));
    check_vec2((cog_vec2){160, 120}, position_before_lock);
    check_vec2(position_before_lock, position_locked);
    check_vec2((cog_vec2){20, -7}, delta_locked);
}

TEST(x11_xtest_relative_motions_while_the_cursor_is_locked_add_up_to_their_raw_delta_while_the_position_stays) {
    SKIP_WITHOUT_X11_POINTER();
    struct test_child child;
    SPAWN(x11_mouse_moves_locked, &child);
    check_child(&child);
}

// XTest's buttons 1, 2, 3, 8 and 9 over the window: left, middle, right, back and forward, down and pressed at the
// update their press shows at, released and up at the one their release shows at, each listed there at the pointer.

static const struct {
    unsigned x11_button;
    cog_mouse_button button;
} posted_buttons[] = {{1, COG_MOUSE_LEFT},
                      {2, COG_MOUSE_MIDDLE},
                      {3, COG_MOUSE_RIGHT},
                      {8, COG_MOUSE_BACK},
                      {9, COG_MOUSE_FORWARD}};

static constexpr size_t posted_button_count = sizeof posted_buttons / sizeof *posted_buttons;

static cog_mouse_button watched_button;

static bool is_watched_button_down(void) {
    return platform_api->is_mouse_button_down(watched_button);
}

static bool is_watched_button_up(void) {
    return !platform_api->is_mouse_button_down(watched_button);
}

static bool are_posted_buttons_down(void) {
    for (size_t i = 0; i < posted_button_count; i++)
        if (!platform_api->is_mouse_button_down(posted_buttons[i].button)) return false;
    return true;
}

static char misread[512];

static void note_misread(unsigned x11_button, const char *when) {
    size_t length = strlen(misread);
    snprintf(misread + length, sizeof misread - length, "button %u %s; ", x11_button, when);
}

// Whether the update's ordered events list kind of button at 160, 120, as the mouse's.
static bool lists(const char *kind, cog_mouse_button button) {
    char events[512], expected[64];
    describe_input_events(events, sizeof events);
    snprintf(expected, sizeof expected, "%s %s 160,120 mouse", kind, input_button_names[button]);
    return strstr(events, expected) != nullptr;
}

static int body_pressing(void *) {
    if (!open_test_connection(false)) return 1;
    move_pointer(160, 120);
    for (size_t i = 0; i < posted_button_count; i++) {
        watched_button = posted_buttons[i].button;
        post_button(posted_buttons[i].x11_button, true);
        if (!step_until(is_watched_button_down)) return 2;
        if (!platform_api->is_mouse_button_pressed(watched_button) || platform_api->is_mouse_button_released(watched_button) ||
            !lists("press", watched_button))
            note_misread(posted_buttons[i].x11_button, "at its press");
        post_button(posted_buttons[i].x11_button, false);
        if (!step_until(is_watched_button_up)) return 3;
        if (!platform_api->is_mouse_button_released(watched_button) || !lists("release", watched_button))
            note_misread(posted_buttons[i].x11_button, "at its release");
    }
    return 0;
}

TEST_CHILD(x11_mouse_presses) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_pressing));
    CHECK_EQ_STR("", misread);
}

TEST(x11_xtest_buttons_1_2_3_8_and_9_read_as_left_middle_right_back_and_forward_down_then_released) {
    SKIP_WITHOUT_X11_POINTER();
    struct test_child child;
    SPAWN(x11_mouse_presses, &child);
    check_child(&child);
}

// XTest's buttons 4, 5, 6 and 7 over the window, each clicked: a notch each at the update it shows at, +Y, -Y, -X and
// +X.

static cog_vec2 wheel_read[4];

static bool has_wheel_moved(void) {
    cog_vec2 wheel = platform_api->get_mouse_wheel();
    return wheel.x != 0 || wheel.y != 0;
}

static int body_scrolling(void *) {
    if (!open_test_connection(false)) return 1;
    move_pointer(160, 120);
    for (unsigned i = 0; i < 4; i++) {
        click(4 + i);
        if (!step_until(has_wheel_moved)) return 2;
        wheel_read[i] = platform_api->get_mouse_wheel();
    }
    return 0;
}

TEST_CHILD(x11_mouse_scrolls) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_scrolling));
    check_vec2((cog_vec2){0, 1}, wheel_read[0]);
    check_vec2((cog_vec2){0, -1}, wheel_read[1]);
    check_vec2((cog_vec2){-1, 0}, wheel_read[2]);
    check_vec2((cog_vec2){1, 0}, wheel_read[3]);
}

TEST(x11_xtest_buttons_4_and_5_give_a_notch_up_and_down_on_y_and_6_and_7_left_and_right_on_x) {
    SKIP_WITHOUT_X11_POINTER();
    struct test_child child;
    SPAWN(x11_mouse_scrolls, &child);
    check_child(&child);
}

// The focus moved away while every button is down: each released at the update the loss shows at, listed as a cancel.

static char held_on_focus_loss[512];

static int body_losing_focus(void *) {
    if (!open_test_connection(true)) return 1;
    move_pointer(160, 120);
    for (size_t i = 0; i < posted_button_count; i++) post_button(posted_buttons[i].x11_button, true);
    if (!step_until(are_posted_buttons_down)) return 2;
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 3;
    for (size_t i = 0; i < posted_button_count; i++) {
        cog_mouse_button button = posted_buttons[i].button;
        if (platform_api->is_mouse_button_down(button) || !platform_api->is_mouse_button_released(button) || !lists("cancel", button)) {
            size_t length = strlen(held_on_focus_loss);
            snprintf(held_on_focus_loss + length, sizeof held_on_focus_loss - length, "button %u; ",
                     posted_buttons[i].x11_button);
        }
        post_button(posted_buttons[i].x11_button, false);
    }
    return 0;
}

TEST_CHILD(x11_mouse_loses_focus) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_losing_focus));
    CHECK_EQ_STR("", held_on_focus_loss);
}

TEST(x11_focus_moved_away_by_the_test_releases_every_mouse_button_still_down) {
    SKIP_WITHOUT_X11_POINTER();
    struct test_child child;
    SPAWN(x11_mouse_loses_focus, &child);
    check_child(&child);
}

#endif
