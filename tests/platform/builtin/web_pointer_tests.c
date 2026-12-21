// The web's mouse, wheel and touch, from the canvas's pointer and wheel events: the position the offset in the canvas
// times the device pixel ratio, the delta the events' movement, also while the pointer is locked, the five buttons with
// no context menu and no leaving the page, wheel notches by delta mode, precise in pixels, and touch pointers as
// fingers with ids of their own, the first driving the mouse, each listed in the ordered events, a cancelled touch as a
// cancel (api.md, Input; architecture.md, Input). The events are dispatched by the body's scripts, so they carry no
// user activation. cog_test_run runs once per page, so each test runs its body in a child, on a fake surface, so no
// GPU device is made.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// What the last update read.
static struct {
    cog_vec2 position, delta, wheel;
    bool down[COG_MOUSE_BUTTON_COUNT], pressed[COG_MOUSE_BUTTON_COUNT], released[COG_MOUSE_BUTTON_COUNT];
    cog_touch touches[8];
    uint32_t touch_count;
    char events[512];
} read_in_update;

static void update_reading(void *) {
    read_in_update.position = platform_api->get_mouse_position();
    read_in_update.delta = platform_api->get_mouse_delta();
    read_in_update.wheel = platform_api->get_mouse_wheel();
    for (int button = 0; button < COG_MOUSE_BUTTON_COUNT; button++) {
        read_in_update.down[button] = platform_api->is_mouse_button_down((cog_mouse_button)button);
        read_in_update.pressed[button] = platform_api->is_mouse_button_pressed((cog_mouse_button)button);
        read_in_update.released[button] = platform_api->is_mouse_button_released((cog_mouse_button)button);
    }
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    read_in_update.touch_count = count;
    for (uint32_t i = 0; i < count && i < 8; i++) read_in_update.touches[i] = touches[i];
    describe_input_events(read_in_update.events, sizeof read_in_update.events);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Calls the checks a body makes, its payload; the checks return early as one fails.
static int body_checking(void *payload) {
    ((void (*)(void))payload)();
    return 0;
}

// A fake surface and the update reading, then checks called from the body, on a 320 by 240 canvas, open before it.
static int run_windowed(void (*checks)(void)) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_reading, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_checking, (void *)checks);
}

#define SKIP_WITHOUT_WEBGPU()                                                                                          \
    do {                                                                                                               \
        if (!test_web_run_script("return navigator.gpu !== undefined"))                                                \
            SKIP("the browser has no WebGPU, which the canvas needs");                                                 \
    } while (0)

// Dispatches a pointer event of type on the canvas, its fields fields, a JavaScript object's, where clientX and
// clientY are given as x and y from the canvas's top left in CSS pixels; gives whether its default was let be.
static bool dispatch_pointer(const char *type, const char *fields) {
    char script[512];
    snprintf(script, sizeof script,
             "const canvas = document.querySelector('canvas');"
             "const box = canvas.getBoundingClientRect();"
             "const fields = {x: 0, y: 0, ...%s};"
             "return canvas.dispatchEvent(new PointerEvent('%s', {bubbles: true, cancelable: true,"
             " ...fields, clientX: box.left + fields.x, clientY: box.top + fields.y}));",
             fields, type);
    return test_web_run_script(script);
}

// Dispatches an event of the constructor and type on the canvas, its fields fields; gives whether its default was let
// be.
static bool dispatch(const char *constructor, const char *type, const char *fields) {
    char script[256];
    snprintf(script, sizeof script,
             "return document.querySelector('canvas').dispatchEvent(new %s('%s', {bubbles: true, cancelable: true,"
             " ...%s}));",
             constructor, type, fields);
    return test_web_run_script(script);
}

static void set_device_pixel_ratio(int ratio) {
    char script[128];
    snprintf(script, sizeof script,
             "Object.defineProperty(window, 'devicePixelRatio', {get: () => %d, configurable: true});", ratio);
    test_web_run_script(script);
}

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
}

// The position: a move at CSS offset (10, 20) at a device pixel ratio of 2 reads (20, 40).

static void check_the_position(void) {
    platform_api->test_step();
    set_device_pixel_ratio(2);
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, x: 10, y: 20}");
    platform_api->test_step();
    check_vec2((cog_vec2){20, 40}, read_in_update.position);
}

TEST_CHILD(web_pointer_position) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_position));
}

TEST(on_the_web_the_mouse_position_is_the_offset_in_the_canvas_times_the_device_pixel_ratio) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_position, &child);
    check_child(&child);
}

// The delta: the events' movement adds up between two updates, times the ratio; while the pointer is locked too, the
// position staying.

static void check_the_delta(void) {
    platform_api->test_step();
    set_device_pixel_ratio(2);
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, x: 10, y: 10, movementX: 3, movementY: 4}");
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, x: 15, y: 16, movementX: 5, movementY: 6}");
    platform_api->test_step();
    check_vec2((cog_vec2){16, 20}, read_in_update.delta);
    check_vec2((cog_vec2){30, 32}, read_in_update.position);
    platform_api->test_step();
    check_vec2((cog_vec2){0, 0}, read_in_update.delta);
    // The lock, which dispatched events cannot take, stood in for.
    test_web_run_script("Object.defineProperty(document, 'pointerLockElement',"
                        " {get: () => document.querySelector('canvas'), configurable: true});");
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, x: 0, y: 0, movementX: -7, movementY: 2}");
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, x: 0, y: 0, movementX: -1, movementY: 1}");
    platform_api->test_step();
    check_vec2((cog_vec2){-16, 6}, read_in_update.delta);
    check_vec2((cog_vec2){30, 32}, read_in_update.position);
}

TEST_CHILD(web_pointer_delta) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_delta));
}

TEST(on_the_web_movement_adds_up_in_the_mouse_delta_also_while_the_pointer_is_locked) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_delta, &child);
    check_child(&child);
}

// The buttons: PointerEvent.button 0 to 4 press and release left, middle, right, back and forward, a button going down
// beside another comes as a move, and a press and release between two updates read pressed and released, not down.

static const cog_mouse_button button_of_pointer[] = {
    COG_MOUSE_LEFT, COG_MOUSE_MIDDLE, COG_MOUSE_RIGHT, COG_MOUSE_BACK, COG_MOUSE_FORWARD,
};

static void check_the_buttons(void) {
    platform_api->test_step();
    for (int i = 0; i < 5; i++) {
        cog_mouse_button button = button_of_pointer[i];
        char fields[128];
        snprintf(fields, sizeof fields, "{pointerType: 'mouse', pointerId: 1, button: %d, buttons: %d}", i, 1 << i);
        dispatch_pointer("pointerdown", fields);
        platform_api->test_step();
        CHECK(read_in_update.down[button]);
        CHECK(read_in_update.pressed[button]);
        for (int other = 0; other < COG_MOUSE_BUTTON_COUNT; other++)
            if (other != (int)button) CHECK(!read_in_update.down[other]);
        snprintf(fields, sizeof fields, "{pointerType: 'mouse', pointerId: 1, button: %d, buttons: 0}", i);
        dispatch_pointer("pointerup", fields);
        platform_api->test_step();
        CHECK(!read_in_update.down[button]);
        CHECK(read_in_update.released[button]);
    }
    // Right going down while left is held, then up, as moves.
    dispatch_pointer("pointerdown", "{pointerType: 'mouse', pointerId: 1, button: 0, buttons: 1}");
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, button: 2, buttons: 3}");
    platform_api->test_step();
    CHECK(read_in_update.down[COG_MOUSE_LEFT]);
    CHECK(read_in_update.down[COG_MOUSE_RIGHT]);
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, button: 2, buttons: 1}");
    dispatch_pointer("pointermove", "{pointerType: 'mouse', pointerId: 1, button: -1, buttons: 1}");
    platform_api->test_step();
    CHECK(read_in_update.down[COG_MOUSE_LEFT]);
    CHECK(!read_in_update.down[COG_MOUSE_RIGHT]);
    CHECK(read_in_update.released[COG_MOUSE_RIGHT]);
    dispatch_pointer("pointerup", "{pointerType: 'mouse', pointerId: 1, button: 0, buttons: 0}");
    // A click between two updates.
    dispatch_pointer("pointerdown", "{pointerType: 'mouse', pointerId: 1, button: 2, buttons: 2}");
    dispatch_pointer("pointerup", "{pointerType: 'mouse', pointerId: 1, button: 2, buttons: 0}");
    platform_api->test_step();
    CHECK(!read_in_update.down[COG_MOUSE_RIGHT]);
    CHECK(read_in_update.pressed[COG_MOUSE_RIGHT]);
    CHECK(read_in_update.released[COG_MOUSE_RIGHT]);
    CHECK_EQ_STR("release left 0,0 mouse | press right 0,0 mouse | release right 0,0 mouse", read_in_update.events);
}

TEST_CHILD(web_pointer_buttons) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_buttons));
}

TEST(on_the_web_pointer_buttons_0_to_4_press_and_release_their_mouse_buttons) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_buttons, &child);
    check_child(&child);
}

// The browser's defaults: the context menu is stopped, and so are the mouse events of every button but the left,
// which would start the middle button's autoscroll or leave the page on back and forward.

static void check_the_defaults_stopped(void) {
    platform_api->test_step();
    CHECK(!dispatch("MouseEvent", "contextmenu", "{button: 2}"));
    for (int button = 1; button < 5; button++) {
        char fields[32];
        snprintf(fields, sizeof fields, "{button: %d}", button);
        CHECK(!dispatch("MouseEvent", "mousedown", fields));
        CHECK(!dispatch("MouseEvent", "mouseup", fields));
        CHECK(!dispatch("MouseEvent", "auxclick", fields));
    }
    CHECK(dispatch("MouseEvent", "mousedown", "{button: 0}"));
    CHECK(dispatch("MouseEvent", "mouseup", "{button: 0}"));
}

TEST_CHILD(web_pointer_stops_the_defaults) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_defaults_stopped));
}

TEST(on_the_web_the_canvas_opens_no_context_menu_and_back_and_forward_leave_not_the_page) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_stops_the_defaults, &child);
    check_child(&child);
}

// The wheel: 100 pixels, or 3 lines, of deltaY are a notch toward the user, -1 on Y; deltaX to the right is +X; a page
// is 80 notches; each is listed at the mouse, precise where its delta is in pixels; and the page does not scroll.

static void check_the_wheel(void) {
    platform_api->test_step();
    CHECK(!dispatch("WheelEvent", "wheel", "{deltaY: 100, deltaMode: 0}"));
    platform_api->test_step();
    check_vec2((cog_vec2){0, -1}, read_in_update.wheel);
    CHECK_EQ_STR("wheel 0,-1 at 0,0 mouse precise", read_in_update.events);
    dispatch("WheelEvent", "wheel", "{deltaY: 3, deltaMode: 1}");
    platform_api->test_step();
    check_vec2((cog_vec2){0, -1}, read_in_update.wheel);
    CHECK_EQ_STR("wheel 0,-1 at 0,0 mouse", read_in_update.events);
    dispatch("WheelEvent", "wheel", "{deltaX: 50, deltaY: -50, deltaMode: 0}");
    dispatch("WheelEvent", "wheel", "{deltaX: 1, deltaY: -1, deltaMode: 1}");
    platform_api->test_step();
    check_vec2((cog_vec2){0.5f + 1.0f / 3, 0.5f + 1.0f / 3}, read_in_update.wheel);
    CHECK_EQ_STR("wheel 0.5,0.5 at 0,0 mouse precise | wheel 0.333333,0.333333 at 0,0 mouse", read_in_update.events);
    dispatch("WheelEvent", "wheel", "{deltaY: -1, deltaMode: 2}");
    platform_api->test_step();
    check_vec2((cog_vec2){0, 80}, read_in_update.wheel);
    CHECK_EQ_STR("wheel 0,80 at 0,0 mouse", read_in_update.events);
    platform_api->test_step();
    check_vec2((cog_vec2){0, 0}, read_in_update.wheel);
}

TEST_CHILD(web_pointer_wheel) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_wheel));
}

TEST(on_the_web_wheel_deltas_become_notches_by_their_delta_mode_with_y_away_from_the_user_precise_in_pixels) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_wheel, &child);
    check_child(&child);
}

// Touch: two pointers are two touches with distinct ids; lifting one lists it once more, released; a cancelled one is
// lifted, listed as a cancel; a pointer id used again after a lift is a new touch; and the canvas takes no panning or
// zooming.

static void check_touches(void) {
    platform_api->test_step();
    CHECK(test_web_run_script("return getComputedStyle(document.querySelector('canvas')).touchAction === 'none';"));
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 11, x: 10, y: 20}");
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 12, x: 30, y: 40}");
    platform_api->test_step();
    CHECK_EQ_UINT(2, read_in_update.touch_count);
    cog_touch first = read_in_update.touches[0], second = read_in_update.touches[1];
    CHECK(first.id != second.id);
    CHECK(first.pressed && second.pressed);
    check_vec2((cog_vec2){10, 20}, first.position);
    check_vec2((cog_vec2){30, 40}, second.position);
    dispatch_pointer("pointermove", "{pointerType: 'touch', pointerId: 12, x: 35, y: 45}");
    dispatch_pointer("pointerup", "{pointerType: 'touch', pointerId: 11, x: 10, y: 20}");
    platform_api->test_step();
    CHECK_EQ_UINT(2, read_in_update.touch_count);
    for (uint32_t i = 0; i < read_in_update.touch_count; i++) {
        cog_touch touch = read_in_update.touches[i];
        CHECK(!touch.pressed);
        if (touch.id == first.id) CHECK(touch.released);
        else {
            CHECK_EQ_UINT(second.id, touch.id);
            CHECK(!touch.released);
            check_vec2((cog_vec2){35, 45}, touch.position);
        }
    }
    platform_api->test_step();
    CHECK_EQ_UINT(1, read_in_update.touch_count);
    CHECK_EQ_UINT(second.id, read_in_update.touches[0].id);
    // The browser's pointer id 11 again: a new finger.
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 11, x: 5, y: 5}");
    platform_api->test_step();
    CHECK_EQ_UINT(2, read_in_update.touch_count);
    for (uint32_t i = 0; i < read_in_update.touch_count; i++) {
        cog_touch touch = read_in_update.touches[i];
        CHECK(touch.id != first.id);
        if (touch.id != second.id) CHECK(touch.pressed);
    }
    dispatch_pointer("pointercancel", "{pointerType: 'touch', pointerId: 12}");
    platform_api->test_step();
    for (uint32_t i = 0; i < read_in_update.touch_count; i++)
        if (read_in_update.touches[i].id == second.id) CHECK(read_in_update.touches[i].released);
    CHECK_EQ_STR("cancel #2 35,45", read_in_update.events);
}

TEST_CHILD(web_pointer_touches) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_touches));
}

TEST(on_the_web_touch_pointers_are_touches_with_ids_of_their_own_listed_once_more_when_lifted) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_touches, &child);
    check_child(&child);
}

// The first finger moves the mouse and holds its left button, a second beside it does not; with
// platform_api->set_touch_drives_mouse(false), no finger does.

static void check_the_first_finger_driving_the_mouse(void) {
    platform_api->test_step();
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 21, x: 10, y: 20}");
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 22, x: 100, y: 100}");
    platform_api->test_step();
    check_vec2((cog_vec2){10, 20}, read_in_update.position);
    CHECK(read_in_update.down[COG_MOUSE_LEFT]);
    CHECK_EQ_STR("press #1 10,20 mouse | press #2 100,100", read_in_update.events);
    dispatch_pointer("pointermove", "{pointerType: 'touch', pointerId: 21, x: 15, y: 25}");
    dispatch_pointer("pointermove", "{pointerType: 'touch', pointerId: 22, x: 110, y: 110}");
    platform_api->test_step();
    check_vec2((cog_vec2){15, 25}, read_in_update.position);
    dispatch_pointer("pointerup", "{pointerType: 'touch', pointerId: 21, x: 15, y: 25}");
    dispatch_pointer("pointerup", "{pointerType: 'touch', pointerId: 22, x: 110, y: 110}");
    platform_api->test_step();
    CHECK(!read_in_update.down[COG_MOUSE_LEFT]);
    CHECK(read_in_update.released[COG_MOUSE_LEFT]);
    platform_api->set_touch_drives_mouse(false);
    dispatch_pointer("pointerdown", "{pointerType: 'touch', pointerId: 23, x: 50, y: 60}");
    platform_api->test_step();
    CHECK_EQ_UINT(1, read_in_update.touch_count);
    CHECK(!read_in_update.down[COG_MOUSE_LEFT]);
    check_vec2((cog_vec2){15, 25}, read_in_update.position);
}

TEST_CHILD(web_pointer_first_finger_drives_the_mouse) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_first_finger_driving_the_mouse));
}

TEST(on_the_web_the_first_finger_drives_the_mouse_until_touch_drives_mouse_is_off) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_pointer_first_finger_drives_the_mouse, &child);
    check_child(&child);
}

#endif
