// iOS's touches, handed to the platform's private header as the CAMetalLayer view's touch methods hand each UITouch: by
// its phase, its address and its location in the view's points, which the view's scale makes window pixels; each gets a
// touch id of cog's own while it is down, never given again, a cancelled one lifts as an ended one does but is listed
// as a cancel, and the first finger drives the mouse (api.md, Input; architecture.md, Input and Platform code).
//
// A real UITouch needs an app and the Simulator's window, so the view's methods are checked by hand there and on the
// iPhone. The input state is the process's, and cog_test_run runs once per process, so each test runs in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#if TARGET_OS_IOS

#include <stdio.h>
#include <string.h>

// UITouch addresses, as UIKit gives them: the same object's while it is down, and given again to a later touch.
constexpr uint64_t first_address = 0x600000a1c000, second_address = 0x600000a1c0f0;

// The touches the next update lists, as "<id> x,y [pressed] [released]" joined by " | ".
static void list_touches(char *listed, size_t size) {
    cog_input_snapshot();
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    listed[0] = 0;
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(listed);
        snprintf(listed + length, size - length, "%s%llu %g,%g%s%s", i ? " | " : "",
                 (unsigned long long)touches[i].id, (double)touches[i].position.x, (double)touches[i].position.y,
                 touches[i].pressed ? " pressed" : "", touches[i].released ? " released" : "");
    }
}

TEST_CHILD(ios_reads_touches) {
    cog_plugin_register_builtins();
    test_get_apis();
    char listed[256];
    // A touch beginning, moving twice and ending, its points at scale 3: one touch with one id, pressed, moved, then
    // released at the end's location, in pixels.
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){10, 20}, 3);
    list_touches(listed, sizeof listed);
    CHECK_EQ_STR("1 30,60 pressed", listed);
    cog_ios_read_touch(COG_IOS_TOUCH_MOVED, first_address, (cog_vec2){11, 21}, 3);
    cog_ios_read_touch(COG_IOS_TOUCH_MOVED, first_address, (cog_vec2){12.5f, 22.25f}, 3);
    list_touches(listed, sizeof listed);
    CHECK_EQ_STR("1 37.5,66.75", listed);
    cog_ios_read_touch(COG_IOS_TOUCH_ENDED, first_address, (cog_vec2){13, 23}, 3);
    list_touches(listed, sizeof listed);
    CHECK_EQ_STR("1 39,69 released", listed);

    // A second finger beside a first gets another id, at scale 2.
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){10, 20}, 2);
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, second_address, (cog_vec2){30, 40}, 2);
    list_touches(listed, sizeof listed);
    CHECK_EQ_STR("2 20,40 pressed | 3 60,80 pressed", listed);

    // A UITouch beginning at the address of one that ended is another touch: no id comes back once its finger lifts.
    cog_ios_read_touch(COG_IOS_TOUCH_ENDED, first_address, (cog_vec2){10, 20}, 2);
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){50, 60}, 2);
    list_touches(listed, sizeof listed);
    CHECK_EQ_STR("2 20,40 released | 3 60,80 | 4 100,120 pressed", listed);
}

TEST(on_ios_a_uitouch_is_one_touch_in_pixels_from_beginning_to_end_and_a_new_one_never_gets_an_old_id) {
    struct test_child child;
    SPAWN(ios_reads_touches, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// What each update read: its touches, each named by a letter in the order its id was first seen, with its position and
// flags, joined by " | "; the left button's flags and the mouse beside them; and the ordered events.

typedef struct touch_reading {
    char touches[128];
    char events[256];
    char left[48];
    cog_vec2 position, delta;
} touch_reading;

constexpr uint32_t most_readings = 10;
static touch_reading readings[most_readings];
static uint32_t updates_read;
static uint64_t ids_seen[8];
static uint32_t ids_seen_count;

static char letter(uint64_t id) {
    for (uint32_t i = 0; i < ids_seen_count; i++)
        if (ids_seen[i] == id) return (char)('a' + i);
    if (ids_seen_count == sizeof ids_seen / sizeof *ids_seen) return '?';
    ids_seen[ids_seen_count] = id;
    return (char)('a' + ids_seen_count++);
}

// The left button's flags as words.
static void describe_left(char *words, size_t size) {
    snprintf(words, size, "%s%s%s", platform_api->is_mouse_button_down(COG_MOUSE_LEFT) ? "down " : "",
             platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) ? "pressed " : "",
             platform_api->is_mouse_button_released(COG_MOUSE_LEFT) ? "released " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

static void read_touches(void *) {
    if (updates_read < most_readings) {
        touch_reading *read = &readings[updates_read];
        uint32_t count = 0;
        const cog_touch *touches = platform_api->get_touches(&count);
        size_t length = 0;
        for (uint32_t i = 0; i < count; i++)
            length += (size_t)snprintf(read->touches + length, sizeof read->touches - length, "%s%c %g,%g%s%s",
                                       i ? " | " : "", letter(touches[i].id), (double)touches[i].position.x,
                                       (double)touches[i].position.y, touches[i].pressed ? " pressed" : "",
                                       touches[i].released ? " released" : "");
        describe_left(read->left, sizeof read->left);
        describe_input_events(read->events, sizeof read->events);
        read->position = platform_api->get_mouse_position();
        read->delta = platform_api->get_mouse_delta();
    }
    updates_read++;
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Runs body offscreen on the fake surface, each update reading touches, checking body returned 0.
static void run_reading_touches(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(read_touches, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
}

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
}

// A finger a system gesture takes, cancelled, is listed released once at the next update, then gone, and lets go of the
// left button, its event a cancel; of two fingers down, the mouse follows only the first, until both are cancelled at
// once. Then a click in the Simulator, a touch beginning and ending at one point between two updates, is one touch
// pressed and released at that point in pixels, and a left click there; with touch driving the mouse off, a click
// leaves the mouse alone.

static int body_cancelling_and_clicking(void *) {
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){10, 20}, 2);
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_CANCELLED, first_address, (cog_vec2){11, 21}, 2);
    platform_api->test_step();
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){30, 40}, 2);
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, second_address, (cog_vec2){50, 60}, 2);
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_MOVED, second_address, (cog_vec2){70, 80}, 2);
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_MOVED, first_address, (cog_vec2){35, 45}, 2);
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_CANCELLED, first_address, (cog_vec2){35, 45}, 2);
    cog_ios_read_touch(COG_IOS_TOUCH_CANCELLED, second_address, (cog_vec2){70, 80}, 2);
    platform_api->test_step();
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){100, 200}, 3);
    cog_ios_read_touch(COG_IOS_TOUCH_ENDED, first_address, (cog_vec2){100, 200}, 3);
    platform_api->test_step();
    platform_api->set_touch_drives_mouse(false);
    cog_ios_read_touch(COG_IOS_TOUCH_BEGAN, first_address, (cog_vec2){150, 250}, 3);
    cog_ios_read_touch(COG_IOS_TOUCH_ENDED, first_address, (cog_vec2){150, 250}, 3);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(ios_cancels_and_clicks) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_reading_touches(body_cancelling_and_clicking);
    CHECK_EQ_UINT(9, updates_read);
    CHECK_EQ_STR("a 20,40 pressed", readings[0].touches);
    CHECK_EQ_STR("down pressed", readings[0].left);
    CHECK_EQ_STR("press #1 20,40 mouse", readings[0].events);
    CHECK_EQ_STR("a 22,42 released", readings[1].touches);
    CHECK_EQ_STR("move #1 22,42 mouse | cancel #1 22,42 mouse", readings[1].events);
    CHECK_EQ_STR("released", readings[1].left);
    check_vec2((cog_vec2){22, 42}, readings[1].position);
    CHECK_EQ_STR("", readings[2].touches);
    CHECK_EQ_STR("", readings[2].left);

    CHECK_EQ_STR("b 60,80 pressed | c 100,120 pressed", readings[3].touches);
    CHECK_EQ_STR("down pressed", readings[3].left);
    check_vec2((cog_vec2){60, 80}, readings[3].position);
    // The second finger moving leaves the mouse where it is.
    CHECK_EQ_STR("b 60,80 | c 140,160", readings[4].touches);
    check_vec2((cog_vec2){60, 80}, readings[4].position);
    check_vec2((cog_vec2){0, 0}, readings[4].delta);
    // The first moving moves it.
    CHECK_EQ_STR("b 70,90 | c 140,160", readings[5].touches);
    CHECK_EQ_STR("down", readings[5].left);
    check_vec2((cog_vec2){70, 90}, readings[5].position);
    check_vec2((cog_vec2){10, 10}, readings[5].delta);
    CHECK_EQ_STR("b 70,90 released | c 140,160 released", readings[6].touches);
    CHECK_EQ_STR("released", readings[6].left);
    CHECK_EQ_STR("cancel #2 70,90 mouse | cancel #3 140,160", readings[6].events);

    CHECK_EQ_STR("d 300,600 pressed released", readings[7].touches);
    CHECK_EQ_STR("pressed released", readings[7].left);
    CHECK_EQ_STR("press #4 300,600 mouse | release #4 300,600 mouse", readings[7].events);
    check_vec2((cog_vec2){300, 600}, readings[7].position);
    CHECK_EQ_STR("e 450,750 pressed released", readings[8].touches);
    CHECK_EQ_STR("", readings[8].left);
    check_vec2((cog_vec2){300, 600}, readings[8].position);
    check_vec2((cog_vec2){0, 0}, readings[8].delta);
}

TEST(on_ios_a_cancelled_touch_lifts_once_the_first_finger_drives_the_mouse_and_a_click_is_a_left_click_unless_off) {
    struct test_child child;
    SPAWN(ios_cancels_and_clicks, &child);
    check_child(&child);
}

#endif
