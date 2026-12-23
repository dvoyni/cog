// The input snapshot: keys and mouse buttons down, pressed, released and repeated, the mouse's position, delta and
// wheel, typed text, and touches with the first finger driving the mouse, injected with cog/test.h's calls and read by
// each update and the high-priority jobs it waits for, with everything down released when focus is lost; and the
// ordered events beside them, the pointer's, the keys' and typed text with the modifiers in force, a focus loss
// cancelling what it holds (api.md, Input, Tests; architecture.md, Input, Testing).
// cog_test_run runs once per process, so each engine test runs its body in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#include <stdio.h>
#include <string.h>

// Keys and buttons out of their enums' range, in a child, whose main thread starts with no last error.

TEST_CHILD(reads_keys_and_buttons_out_of_range) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(!platform_api->is_key_down(COG_KEY_COUNT));
    CHECK_EQ_STR("platform_api->is_key_down: key 106 is not a cog_key", core_api->get_last_error());
    CHECK(!platform_api->is_key_pressed((cog_key)-1));
    CHECK_EQ_STR("platform_api->is_key_pressed: key -1 is not a cog_key", core_api->get_last_error());
    CHECK(!platform_api->is_key_released(COG_KEY_COUNT));
    CHECK_EQ_STR("platform_api->is_key_released: key 106 is not a cog_key", core_api->get_last_error());
    CHECK(!platform_api->is_key_repeated(COG_KEY_COUNT));
    CHECK_EQ_STR("platform_api->is_key_repeated: key 106 is not a cog_key", core_api->get_last_error());
    CHECK(!platform_api->is_mouse_button_down(COG_MOUSE_BUTTON_COUNT));
    CHECK_EQ_STR("platform_api->is_mouse_button_down: button 5 is not a cog_mouse_button", core_api->get_last_error());
    CHECK(!platform_api->is_mouse_button_pressed((cog_mouse_button)-1));
    CHECK_EQ_STR("platform_api->is_mouse_button_pressed: button -1 is not a cog_mouse_button", core_api->get_last_error());
    CHECK(!platform_api->is_mouse_button_released(COG_MOUSE_BUTTON_COUNT));
    CHECK_EQ_STR("platform_api->is_mouse_button_released: button 5 is not a cog_mouse_button", core_api->get_last_error());
}

TEST(keys_and_buttons_out_of_their_enums_range_read_false_and_set_the_last_error) {
    static_assert(COG_KEY_COUNT == 106 && COG_MOUSE_BUTTON_COUNT == 5, "the messages below name the counts");
    struct test_child child;
    SPAWN(reads_keys_and_buttons_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->is_key_down: key 106 is not a cog_key\n"
                 "ERROR: platform_api->is_key_pressed: key -1 is not a cog_key\n"
                 "ERROR: platform_api->is_key_released: key 106 is not a cog_key\n"
                 "ERROR: platform_api->is_key_repeated: key 106 is not a cog_key\n"
                 "ERROR: platform_api->is_mouse_button_down: button 5 is not a cog_mouse_button\n"
                 "ERROR: platform_api->is_mouse_button_pressed: button -1 is not a cog_mouse_button\n"
                 "ERROR: platform_api->is_mouse_button_released: button 5 is not a cog_mouse_button\n",
                 child.output);
}

TEST_CHILD(reads_touches_into_null) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(!platform_api->get_touches(nullptr));
    CHECK_EQ_STR("platform_api->get_touches: count is NULL", core_api->get_last_error());
    uint32_t count = 1;
    CHECK(!platform_api->get_touches(&count));
    CHECK_EQ_UINT(0, count);
}

TEST(cog_get_touches_with_a_null_count_returns_null_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(reads_touches_into_null, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->get_touches: count is NULL\n", child.output);
}

TEST(an_input_injection_with_no_loop_running_fails) {
    EXPECT_ERROR("platform_api->test_key_down: valid only on the main thread while the loop runs");
    platform_api->test_key_down(COG_KEY_W);
}

// What each update read, and what the high-priority job it waited for read: W's and the left button's flags as words,
// the mouse and the text.

typedef struct reading {
    char w[48], left[48];
    cog_vec2 position, delta, wheel;
    char text[32];
} reading;

constexpr uint32_t most_readings = 8;
static reading readings[most_readings], job_readings[most_readings];
static uint32_t updates_read;

static void describe(char *words, size_t size, bool down, bool pressed, bool released, bool repeated) {
    snprintf(words, size, "%s%s%s%s", down ? "down " : "", pressed ? "pressed " : "", released ? "released " : "",
             repeated ? "repeated " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

static void read_now(reading *read) {
    describe(read->w, sizeof read->w, platform_api->is_key_down(COG_KEY_W), platform_api->is_key_pressed(COG_KEY_W),
             platform_api->is_key_released(COG_KEY_W), platform_api->is_key_repeated(COG_KEY_W));
    describe(read->left, sizeof read->left, platform_api->is_mouse_button_down(COG_MOUSE_LEFT),
             platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT), platform_api->is_mouse_button_released(COG_MOUSE_LEFT), false);
    read->position = platform_api->get_mouse_position();
    read->delta = platform_api->get_mouse_delta();
    read->wheel = platform_api->get_mouse_wheel();
    snprintf(read->text, sizeof read->text, "%s", text_input_api->get_text_input());
}

static void read_in_update(void *) {
    if (updates_read < most_readings) read_now(&readings[updates_read]);
    updates_read++;
}

static bool read_in_job(void *read, uint32_t) {
    read_now(read);
    return true;
}

static void read_in_update_and_job(void *) {
    if (updates_read < most_readings) {
        cog_job job = core_api->job_run(read_in_job, &job_readings[updates_read], 1, COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
    }
    read_in_update(nullptr);
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Runs body offscreen on the fake surface, each update reading with update, checking body returned 0.
#define RUN_OFFSCREEN(update, body)                                                                                    \
    do {                                                                                                               \
        cog_hooks.acquire = acquire_fake;                                                                              \
        cog_hooks.present = present_nothing;                                                                           \
        platform_api->on_update((update), nullptr);                                                                    \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
}

// A tap within one step: pressed and released but not down, then none of the three.

static int body_tapping(void *) {
    platform_api->test_step();
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_key_up(COG_KEY_W);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(taps_w) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_tapping);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("", readings[0].w);
    CHECK_EQ_STR("pressed released", readings[1].w);
    CHECK_EQ_STR("", readings[2].w);
}

TEST(a_key_down_and_up_within_one_step_reads_pressed_and_released_but_not_down_then_none_of_the_three) {
    struct test_child child;
    SPAWN(taps_w, &child);
    check_child(&child);
}

// A key held across steps: down in each, pressed in the first, released in the update after it goes up.

static int body_holding(void *) {
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_key_up(COG_KEY_W);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(holds_w) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_holding);
    CHECK_EQ_UINT(5, updates_read);
    CHECK_EQ_STR("down pressed", readings[0].w);
    CHECK_EQ_STR("down", readings[1].w);
    CHECK_EQ_STR("down", readings[2].w);
    CHECK_EQ_STR("released", readings[3].w);
    CHECK_EQ_STR("", readings[4].w);
}

TEST(a_key_held_across_steps_reads_down_in_each_pressed_only_in_the_first_and_released_only_after_it_goes_up) {
    struct test_child child;
    SPAWN(holds_w, &child);
    check_child(&child);
}

// The system's repeat, as a second down of a held key: repeated in the update after it, never pressed again.

static int body_repeating(void *) {
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_step();
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(repeats_w) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_repeating);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("down pressed", readings[0].w);
    CHECK_EQ_STR("down repeated", readings[1].w);
    CHECK_EQ_STR("down", readings[2].w);
}

TEST(a_second_key_down_of_a_held_key_reads_repeated_in_the_update_after_it_and_never_pressed_again) {
    struct test_child child;
    SPAWN(repeats_w, &child);
    check_child(&child);
}

// Moves within one step: the last position, and their delta added up, then no delta.

static int body_moving(void *) {
    platform_api->test_mouse_move((cog_vec2){10, 0});
    platform_api->test_mouse_move((cog_vec2){15, 5});
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(moves_twice) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_moving);
    CHECK_EQ_UINT(2, updates_read);
    check_vec2((cog_vec2){15, 5}, readings[0].position);
    check_vec2((cog_vec2){15, 5}, readings[0].delta);
    check_vec2((cog_vec2){15, 5}, readings[1].position);
    check_vec2((cog_vec2){0, 0}, readings[1].delta);
}

TEST(moves_to_10_0_then_15_5_in_one_step_read_position_and_delta_15_5_and_the_next_updates_delta_is_0_0) {
    struct test_child child;
    SPAWN(moves_twice, &child);
    check_child(&child);
}

// Wheel notches and text within one step add up, then are gone; control characters are never text.

static int body_scrolling_and_typing(void *) {
    platform_api->test_mouse_wheel((cog_vec2){0, 1});
    platform_api->test_mouse_wheel((cog_vec2){0, 2});
    platform_api->test_text("é");
    platform_api->test_text("\r\t\x7f\xc2\x85漢\b");
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(scrolls_and_types) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_scrolling_and_typing);
    CHECK_EQ_UINT(2, updates_read);
    check_vec2((cog_vec2){0, 3}, readings[0].wheel);
    CHECK_EQ_STR("é漢", readings[0].text);
    check_vec2((cog_vec2){0, 0}, readings[1].wheel);
    CHECK_EQ_STR("", readings[1].text);
}

TEST(wheel_notches_of_0_1_and_0_2_in_one_step_read_0_3_and_text_typed_in_it_reads_joined_without_its_controls) {
    struct test_child child;
    SPAWN(scrolls_and_types, &child);
    check_child(&child);
}

// A focus loss while W and the left button are down releases both.

static int body_losing_focus(void *) {
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_step();
    platform_api->test_window_focus(false);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(input_loses_focus_while_holding) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update, body_losing_focus);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("down pressed", readings[0].w);
    CHECK_EQ_STR("down pressed", readings[0].left);
    CHECK_EQ_STR("released", readings[1].w);
    CHECK_EQ_STR("released", readings[1].left);
    CHECK_EQ_STR("", readings[2].w);
    CHECK_EQ_STR("", readings[2].left);
}

TEST(a_focus_loss_while_w_and_the_left_button_are_down_reads_both_released_and_not_down_in_the_next_update) {
    struct test_child child;
    SPAWN(input_loses_focus_while_holding, &child);
    check_child(&child);
}

// A high-priority job the update waits for reads what the update reads.

static int body_for_the_job(void *) {
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_move((cog_vec2){3, 4});
    platform_api->test_mouse_wheel((cog_vec2){0, -1});
    platform_api->test_text("a");
    platform_api->test_step();
    platform_api->test_key_up(COG_KEY_W);
    platform_api->test_step();
    return 0;
}

static void check_same(const reading *expected, const reading *actual) {
    CHECK_EQ_STR(expected->w, actual->w);
    CHECK_EQ_STR(expected->left, actual->left);
    check_vec2(expected->position, actual->position);
    check_vec2(expected->delta, actual->delta);
    check_vec2(expected->wheel, actual->wheel);
    CHECK_EQ_STR(expected->text, actual->text);
}

TEST_CHILD(reads_in_a_job) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_in_update_and_job, body_for_the_job);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("down pressed", readings[0].w);
    CHECK_EQ_STR("a", readings[0].text);
    check_same(&readings[0], &job_readings[0]);
    CHECK_EQ_STR("released", readings[1].w);
    check_same(&readings[1], &job_readings[1]);
}

TEST(a_high_priority_job_the_update_waits_for_reads_the_same_input_as_the_update) {
    struct test_child child;
    SPAWN(reads_in_a_job, &child);
    check_child(&child);
}

// Touches, as each update listed them: each finger named by a letter in the order its id was first seen, so ids that
// stay the same keep their letter and distinct ids read distinct, with its position and flags, joined by " | "; and
// the left button and the mouse beside them.

typedef struct touch_reading {
    char touches[128];
    char left[48];
    cog_vec2 position, delta;
} touch_reading;

static touch_reading touch_readings[most_readings];
static uint64_t ids_seen[8];
static uint32_t ids_seen_count;

static char letter(uint64_t id) {
    for (uint32_t i = 0; i < ids_seen_count; i++)
        if (ids_seen[i] == id) return (char)('a' + i);
    if (ids_seen_count == sizeof ids_seen / sizeof *ids_seen) return '?';
    ids_seen[ids_seen_count] = id;
    return (char)('a' + ids_seen_count++);
}

static void read_touches(void *) {
    if (updates_read < most_readings) {
        touch_reading *read = &touch_readings[updates_read];
        uint32_t count = 0;
        const cog_touch *touches = platform_api->get_touches(&count);
        size_t length = 0;
        for (uint32_t i = 0; i < count; i++)
            length += (size_t)snprintf(read->touches + length, sizeof read->touches - length, "%s%c %g,%g%s%s",
                                       i ? " | " : "", letter(touches[i].id), (double)touches[i].position.x,
                                       (double)touches[i].position.y, touches[i].pressed ? " pressed" : "",
                                       touches[i].released ? " released" : "");
        describe(read->left, sizeof read->left, platform_api->is_mouse_button_down(COG_MOUSE_LEFT),
                 platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT), platform_api->is_mouse_button_released(COG_MOUSE_LEFT), false);
        read->position = platform_api->get_mouse_position();
        read->delta = platform_api->get_mouse_delta();
    }
    updates_read++;
}

// Two fingers down in one step, with the system's ids 7 and 3, then moved: listed pressed with distinct ids, then with
// the same ids at their new positions.

static int body_touching_twice(void *) {
    platform_api->test_touch_down(7, (cog_vec2){10, 20});
    platform_api->test_touch_down(3, (cog_vec2){30, 40});
    platform_api->test_step();
    platform_api->test_touch_move(7, (cog_vec2){11, 21});
    platform_api->test_touch_move(3, (cog_vec2){31, 41});
    platform_api->test_step();
    return 0;
}

TEST_CHILD(touches_twice) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_touches, body_touching_twice);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("a 10,20 pressed | b 30,40 pressed", touch_readings[0].touches);
    CHECK_EQ_STR("a 11,21 | b 31,41", touch_readings[1].touches);
}

TEST(two_fingers_down_in_one_step_are_listed_pressed_with_distinct_ids_which_they_keep_when_moved) {
    struct test_child child;
    SPAWN(touches_twice, &child);
    check_child(&child);
}

// A finger lifted is listed once more, released, then no longer; a tap within one step is listed once, pressed and
// released; and a finger put down with a lifted one's system id is another touch, with another id.

static int body_lifting(void *) {
    platform_api->test_touch_down(1, (cog_vec2){5, 5});
    platform_api->test_step();
    platform_api->test_touch_up(1);
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_touch_down(1, (cog_vec2){6, 6});
    platform_api->test_touch_up(1);
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_touch_down(1, (cog_vec2){7, 7});
    platform_api->test_step();
    return 0;
}

TEST_CHILD(lifts_and_taps) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_touches, body_lifting);
    CHECK_EQ_UINT(6, updates_read);
    CHECK_EQ_STR("a 5,5 pressed", touch_readings[0].touches);
    CHECK_EQ_STR("a 5,5 released", touch_readings[1].touches);
    CHECK_EQ_STR("", touch_readings[2].touches);
    CHECK_EQ_STR("b 6,6 pressed released", touch_readings[3].touches);
    CHECK_EQ_STR("", touch_readings[4].touches);
    CHECK_EQ_STR("c 7,7 pressed", touch_readings[5].touches);
}

TEST(a_finger_lifted_is_listed_released_once_then_no_longer_a_tap_once_and_a_reused_system_id_gets_a_new_id) {
    struct test_child child;
    SPAWN(lifts_and_taps, &child);
    check_child(&child);
}

// The first finger moves the mouse and holds the left button until it lifts; a second finger down beside it, and moved
// after it lifts, leaves the mouse alone; with touch driving the mouse off, a finger leaves it alone too.

static int body_driving_the_mouse(void *) {
    platform_api->test_touch_down(1, (cog_vec2){10, 20});
    platform_api->test_step();
    platform_api->test_touch_down(2, (cog_vec2){50, 60});
    platform_api->test_touch_move(1, (cog_vec2){12, 25});
    platform_api->test_step();
    platform_api->test_touch_up(1);
    platform_api->test_touch_move(2, (cog_vec2){70, 80});
    platform_api->test_step();
    platform_api->test_touch_up(2);
    platform_api->test_step();
    platform_api->set_touch_drives_mouse(false);
    platform_api->test_touch_down(3, (cog_vec2){100, 100});
    platform_api->test_step();
    return 0;
}

TEST_CHILD(drives_the_mouse) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_touches, body_driving_the_mouse);
    CHECK_EQ_UINT(5, updates_read);
    CHECK_EQ_STR("down pressed", touch_readings[0].left);
    check_vec2((cog_vec2){10, 20}, touch_readings[0].position);
    check_vec2((cog_vec2){10, 20}, touch_readings[0].delta);
    CHECK_EQ_STR("down", touch_readings[1].left);
    check_vec2((cog_vec2){12, 25}, touch_readings[1].position);
    check_vec2((cog_vec2){2, 5}, touch_readings[1].delta);
    CHECK_EQ_STR("released", touch_readings[2].left);
    check_vec2((cog_vec2){12, 25}, touch_readings[2].position);
    check_vec2((cog_vec2){0, 0}, touch_readings[2].delta);
    CHECK_EQ_STR("", touch_readings[3].left);
    CHECK_EQ_STR("c 100,100 pressed", touch_readings[4].touches);
    CHECK_EQ_STR("", touch_readings[4].left);
    check_vec2((cog_vec2){12, 25}, touch_readings[4].position);
    check_vec2((cog_vec2){0, 0}, touch_readings[4].delta);
}

TEST(the_first_finger_drives_the_mouse_and_holds_the_left_button_a_second_finger_or_touch_driving_off_leaves_it) {
    struct test_child child;
    SPAWN(drives_the_mouse, &child);
    check_child(&child);
}

// Turning touch driving the mouse off while a finger drives it lets go of the left button and stops the mouse
// following; turning it back on gives the mouse to no finger already down.

static int body_turning_driving_off(void *) {
    platform_api->test_touch_down(1, (cog_vec2){5, 5});
    platform_api->test_step();
    platform_api->set_touch_drives_mouse(false);
    platform_api->test_touch_move(1, (cog_vec2){9, 9});
    platform_api->test_step();
    platform_api->set_touch_drives_mouse(true);
    platform_api->test_touch_move(1, (cog_vec2){7, 7});
    platform_api->test_step();
    return 0;
}

TEST_CHILD(turns_driving_off) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_touches, body_turning_driving_off);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("down pressed", touch_readings[0].left);
    CHECK_EQ_STR("released", touch_readings[1].left);
    check_vec2((cog_vec2){5, 5}, touch_readings[1].position);
    CHECK_EQ_STR("", touch_readings[2].left);
    check_vec2((cog_vec2){5, 5}, touch_readings[2].position);
    CHECK_EQ_STR("a 7,7", touch_readings[2].touches);
}

TEST(turning_touch_driving_the_mouse_off_while_a_finger_drives_it_releases_the_left_button_and_leaves_the_mouse) {
    struct test_child child;
    SPAWN(turns_driving_off, &child);
    check_child(&child);
}

// A focus loss while two fingers are down lists both released and the left button released; their moves and ups
// after it do nothing.

static int body_losing_focus_while_touching(void *) {
    platform_api->test_touch_down(1, (cog_vec2){5, 5});
    platform_api->test_touch_down(2, (cog_vec2){8, 8});
    platform_api->test_step();
    platform_api->test_window_focus(false);
    platform_api->test_step();
    platform_api->test_touch_move(1, (cog_vec2){6, 6});
    platform_api->test_touch_up(2);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(loses_focus_while_touching) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_touches, body_losing_focus_while_touching);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("a 5,5 pressed | b 8,8 pressed", touch_readings[0].touches);
    CHECK_EQ_STR("down pressed", touch_readings[0].left);
    CHECK_EQ_STR("a 5,5 released | b 8,8 released", touch_readings[1].touches);
    CHECK_EQ_STR("released", touch_readings[1].left);
    CHECK_EQ_STR("", touch_readings[2].touches);
    CHECK_EQ_STR("", touch_readings[2].left);
    check_vec2((cog_vec2){5, 5}, touch_readings[2].position);
}

TEST(a_focus_loss_while_two_fingers_are_down_lists_both_released_and_reads_the_left_button_released) {
    struct test_child child;
    SPAWN(loses_focus_while_touching, &child);
    check_child(&child);
}

// The ordered events, as each update listed them.

static char event_readings[most_readings][512];

static void read_events(void *) {
    if (updates_read < most_readings) describe_input_events(event_readings[updates_read], sizeof *event_readings);
    updates_read++;
}

TEST_CHILD(reads_events_into_null) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(!platform_api->get_input_events(nullptr));
    CHECK_EQ_STR("platform_api->get_input_events: count is NULL", core_api->get_last_error());
    uint32_t count = 1;
    CHECK(!platform_api->get_input_events(&count));
    CHECK_EQ_UINT(0, count);
}

TEST(cog_get_input_events_with_a_null_count_returns_null_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(reads_events_into_null, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->get_input_events: count is NULL\n", child.output);
}

// Two clicks within one step are two press and release pairs, in order, at their positions, while the snapshot reads
// the left button pressed and released once; the next update lists nothing.

static int body_clicking_twice(void *) {
    platform_api->test_mouse_move((cog_vec2){10, 20});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    platform_api->test_mouse_move((cog_vec2){30, 40});
    platform_api->test_mouse_move((cog_vec2){30, 40});
    platform_api->test_mouse_button_down(COG_MOUSE_RIGHT);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    platform_api->test_mouse_button_up(COG_MOUSE_RIGHT);
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(clicks_twice) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_clicking_twice);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("move left 10,20 mouse | press left 10,20 mouse | release left 10,20 mouse | move left 30,40 mouse | "
                 "press right 30,40 mouse | press left 30,40 mouse | release left 30,40 mouse | "
                 "release right 30,40 mouse",
                 event_readings[0]);
    CHECK_EQ_STR("", event_readings[1]);
}

TEST(two_clicks_within_one_update_list_two_press_and_release_pairs_in_order_at_their_positions) {
    struct test_child child;
    SPAWN(clicks_twice, &child);
    check_child(&child);
}

// A focus loss while the left button is down lists it cancelled, and its up after that lists nothing.

static int body_losing_focus_while_clicking(void *) {
    platform_api->test_mouse_move((cog_vec2){5, 6});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_step();
    platform_api->test_window_focus(false);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(loses_focus_while_clicking) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_losing_focus_while_clicking);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("move left 5,6 mouse | press left 5,6 mouse", event_readings[0]);
    CHECK_EQ_STR("cancel left 5,6 mouse", event_readings[1]);
}

TEST(a_focus_loss_while_the_left_button_is_down_lists_a_cancel_and_no_release) {
    struct test_child child;
    SPAWN(loses_focus_while_clicking, &child);
    check_child(&child);
}

// Fingers are listed by their touch ids, the first, driving the mouse, as the mouse's too and once; a down with the id
// of a finger down is a move, and a move to where it is lists nothing.

static int body_listing_fingers(void *) {
    platform_api->test_touch_down(7, (cog_vec2){10, 20});
    platform_api->test_touch_down(3, (cog_vec2){30, 40});
    platform_api->test_touch_move(7, (cog_vec2){11, 21});
    platform_api->test_touch_move(3, (cog_vec2){30, 40});
    platform_api->test_touch_down(3, (cog_vec2){31, 41});
    platform_api->test_touch_up(7);
    platform_api->test_touch_up(3);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(lists_fingers) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_listing_fingers);
    CHECK_EQ_UINT(1, updates_read);
    CHECK_EQ_STR("press #1 10,20 mouse | press #2 30,40 | move #1 11,21 mouse | move #2 31,41 | "
                 "release #1 11,21 mouse | release #2 31,41",
                 event_readings[0]);
}

TEST(fingers_are_listed_by_their_touch_ids_in_order_the_first_once_and_as_the_mouses_and_still_moves_list_nothing) {
    struct test_child child;
    SPAWN(lists_fingers, &child);
    check_child(&child);
}

// A focus loss while two fingers are down lists both cancelled, the first as the mouse's too; touch driving the mouse
// turned off while a finger drives it cancels the mouse's left button alone, the finger going on without it.

static int body_cancelling_fingers(void *) {
    platform_api->test_touch_down(1, (cog_vec2){5, 5});
    platform_api->test_touch_down(2, (cog_vec2){8, 8});
    platform_api->test_window_focus(false);
    platform_api->test_step();
    platform_api->test_window_focus(true);
    platform_api->test_touch_down(3, (cog_vec2){9, 9});
    platform_api->set_touch_drives_mouse(false);
    platform_api->test_touch_move(3, (cog_vec2){10, 10});
    platform_api->test_touch_up(3);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(cancels_fingers) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_cancelling_fingers);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("press #1 5,5 mouse | press #2 8,8 | cancel #1 5,5 mouse | cancel #2 8,8", event_readings[0]);
    CHECK_EQ_STR("press #3 9,9 mouse | cancel left 9,9 mouse | move #3 10,10 | release #3 10,10", event_readings[1]);
}

TEST(a_focus_loss_cancels_every_finger_and_touch_driving_off_cancels_the_mouses_left_button_alone) {
    struct test_child child;
    SPAWN(cancels_fingers, &child);
    check_child(&child);
}

// a, Backspace and b typed within one step are listed in that order, each key's text between its press and release,
// while the snapshot's text reads "ab".

static char text_read[16];

static void read_events_and_text(void *payload) {
    read_events(payload);
    snprintf(text_read, sizeof text_read, "%s", text_input_api->get_text_input());
}

static int body_typing_a_backspace_b(void *) {
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_text("a");
    platform_api->test_key_up(COG_KEY_A);
    platform_api->test_key_down(COG_KEY_BACKSPACE);
    platform_api->test_text("\b");
    platform_api->test_key_up(COG_KEY_BACKSPACE);
    platform_api->test_key_down(COG_KEY_B);
    platform_api->test_text("b");
    platform_api->test_key_up(COG_KEY_B);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(types_a_backspace_b) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events_and_text, body_typing_a_backspace_b);
    CHECK_EQ_UINT(1, updates_read);
    CHECK_EQ_STR("key-press A | text \"a\" | key-release A | key-press Backspace | key-release Backspace | "
                 "key-press B | text \"b\" | key-release B",
                 event_readings[0]);
    CHECK_EQ_STR("ab", text_read);
}

TEST(a_backspace_and_b_typed_within_one_update_are_listed_in_that_order_with_their_text) {
    struct test_child child;
    SPAWN(types_a_backspace_b, &child);
    check_child(&child);
}

// A held key lists its press, each repeat, the system's downs while down and those it marks, with the text each types,
// and its release in a later update; an up of a key up lists nothing.

static int body_holding_a_key(void *) {
    platform_api->test_key_down(COG_KEY_X);
    platform_api->test_text("x");
    platform_api->test_step();
    platform_api->test_key_down(COG_KEY_X);
    platform_api->test_text("x");
    cog_input_key_repeat(COG_KEY_X);
    platform_api->test_text("x");
    platform_api->test_step();
    platform_api->test_key_up(COG_KEY_X);
    platform_api->test_key_up(COG_KEY_X);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(holds_a_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_holding_a_key);
    CHECK_EQ_UINT(3, updates_read);
    CHECK_EQ_STR("key-press X | text \"x\"", event_readings[0]);
    CHECK_EQ_STR("key-repeat X | text \"x\" | key-repeat X | text \"x\"", event_readings[1]);
    CHECK_EQ_STR("key-release X", event_readings[2]);
}

TEST(a_held_key_lists_its_press_its_repeats_and_its_release) {
    struct test_child child;
    SPAWN(holds_a_key, &child);
    check_child(&child);
}

// Each event carries the modifiers in force as it happened, either side's key, a modifier's own press with it and its
// release without; the pointer's events too. A focus loss cancels the keys held, each listed with those still held.

static int body_typing_with_modifiers(void *) {
    platform_api->test_key_down(COG_KEY_LEFT_SHIFT);
    platform_api->test_key_down(COG_KEY_A);
    platform_api->test_text("A");
    platform_api->test_key_up(COG_KEY_A);
    platform_api->test_key_down(COG_KEY_RIGHT_CTRL);
    platform_api->test_key_down(COG_KEY_LEFT_ALT);
    platform_api->test_key_down(COG_KEY_RIGHT_SUPER);
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_key_up(COG_KEY_LEFT_SHIFT);
    platform_api->test_key_up(COG_KEY_RIGHT_SUPER);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    platform_api->test_step();
    platform_api->test_window_focus(false);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(types_with_modifiers) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_typing_with_modifiers);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("key-press Left Shift +shift | key-press A +shift | text \"A\" +shift | key-release A +shift | "
                 "key-press Right Ctrl +shift +ctrl | key-press Left Alt +shift +ctrl +alt | "
                 "key-press Right Super +shift +ctrl +alt +super | press left 0,0 mouse +shift +ctrl +alt +super | "
                 "key-release Left Shift +ctrl +alt +super | key-release Right Super +ctrl +alt | "
                 "release left 0,0 mouse +ctrl +alt",
                 event_readings[0]);
    CHECK_EQ_STR("key-cancel Right Ctrl +alt | key-cancel Left Alt", event_readings[1]);
}

TEST(each_event_carries_the_modifiers_in_force_and_a_focus_loss_cancels_the_keys_held) {
    struct test_child child;
    SPAWN(types_with_modifiers, &child);
    check_child(&child);
}

// An injected notch lists one turn at the pointer's position, not precise, and a fraction of a notch one precise, each
// in order with the presses around it and with the modifiers in force at its moment.

static int body_scrolling_between_presses(void *) {
    platform_api->test_mouse_move((cog_vec2){10, 20});
    platform_api->test_mouse_button_down(COG_MOUSE_LEFT);
    platform_api->test_mouse_wheel((cog_vec2){0, 1});
    platform_api->test_key_down(COG_KEY_RIGHT_SHIFT);
    platform_api->test_key_down(COG_KEY_LEFT_CTRL);
    platform_api->test_mouse_wheel((cog_vec2){-0.5f, 0});
    platform_api->test_key_up(COG_KEY_RIGHT_SHIFT);
    platform_api->test_mouse_button_up(COG_MOUSE_LEFT);
    platform_api->test_key_up(COG_KEY_LEFT_CTRL);
    platform_api->test_mouse_move((cog_vec2){30, 40});
    platform_api->test_mouse_wheel((cog_vec2){0, -2});
    platform_api->test_step();
    platform_api->test_step();
    return 0;
}

TEST_CHILD(scrolls_between_presses) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events, body_scrolling_between_presses);
    CHECK_EQ_UINT(2, updates_read);
    CHECK_EQ_STR("move left 10,20 mouse | press left 10,20 mouse | wheel 0,1 at 10,20 mouse | "
                 "key-press Right Shift +shift | key-press Left Ctrl +shift +ctrl | "
                 "wheel -0.5,0 at 10,20 mouse precise +shift +ctrl | key-release Right Shift +ctrl | "
                 "release left 10,20 mouse +ctrl | key-release Left Ctrl | move left 30,40 mouse | "
                 "wheel 0,-2 at 30,40 mouse",
                 event_readings[0]);
    CHECK_EQ_STR("", event_readings[1]);
}

TEST(an_injected_notch_lists_one_turn_at_the_pointer_not_precise_a_fraction_one_precise_in_order_with_presses) {
    struct test_child child;
    SPAWN(scrolls_between_presses, &child);
    check_child(&child);
}

// A composition is listed at each change, in order with the text committed around it, and read whole from each update
// until it changes: the same again lists nothing, and committing types its text and ends it with "".

static char composition_read[most_readings][64];

static void read_events_and_composition(void *payload) {
    if (updates_read < most_readings) {
        cog_text_composition composition = text_input_api->get_text_composition();
        snprintf(composition_read[updates_read], sizeof *composition_read, "\"%s\" %u-%u", composition.text,
                 composition.selection_start, composition.selection_end);
    }
    read_events(payload);
}

static int body_composing(void *) {
    platform_api->test_text("a");
    platform_api->test_composition("に", 3, 3);
    platform_api->test_composition("にほ", 6, 6);
    platform_api->test_composition("にほ", 6, 6);
    platform_api->test_step();
    platform_api->test_composition("日本", 0, 6);
    platform_api->test_step();
    platform_api->test_step();
    platform_api->test_text("日本");
    platform_api->test_composition("", 0, 0);
    platform_api->test_text("b");
    platform_api->test_step();
    return 0;
}

TEST_CHILD(composes) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events_and_composition, body_composing);
    CHECK_EQ_UINT(4, updates_read);
    CHECK_EQ_STR("text \"a\" | composition \"に\" 3-3 | composition \"にほ\" 6-6", event_readings[0]);
    CHECK_EQ_STR("\"にほ\" 6-6", composition_read[0]);
    CHECK_EQ_STR("composition \"日本\" 0-6", event_readings[1]);
    CHECK_EQ_STR("\"日本\" 0-6", composition_read[1]);
    CHECK_EQ_STR("", event_readings[2]);
    CHECK_EQ_STR("\"日本\" 0-6", composition_read[2]);
    CHECK_EQ_STR("text \"日本\" | composition \"\" 0-0 | text \"b\"", event_readings[3]);
    CHECK_EQ_STR("\"\" 0-0", composition_read[3]);
}

TEST(a_composition_is_listed_at_each_change_in_order_with_committed_text_and_read_whole_until_it_changes) {
    struct test_child child;
    SPAWN(composes, &child);
    check_child(&child);
}

// A composition's offsets are clamped to its text and moved back to the start of the character they fall in, the
// start to the end at most.

static int body_composing_out_of_range(void *) {
    platform_api->test_composition("😀a", 2, 9);
    platform_api->test_composition("ab", 2, 1);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(composes_out_of_range) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events_and_composition, body_composing_out_of_range);
    CHECK_EQ_UINT(1, updates_read);
    CHECK_EQ_STR("composition \"😀a\" 0-5 | composition \"ab\" 1-1", event_readings[0]);
    CHECK_EQ_STR("\"ab\" 1-1", composition_read[0]);
}

TEST(a_compositions_offsets_are_clamped_to_its_text_and_moved_back_to_a_characters_start) {
    struct test_child child;
    SPAWN(composes_out_of_range, &child);
    check_child(&child);
}

// Before any composition, the update reads "" with a caret at 0.

static int body_reading_no_composition(void *) {
    platform_api->test_step();
    return 0;
}

TEST_CHILD(reads_no_composition) {
    cog_plugin_register_builtins();
    test_get_apis();
    RUN_OFFSCREEN(read_events_and_composition, body_reading_no_composition);
    CHECK_EQ_UINT(1, updates_read);
    CHECK_EQ_STR("\"\" 0-0", composition_read[0]);
}

TEST(without_a_composition_the_update_reads_an_empty_one) {
    struct test_child child;
    SPAWN(reads_no_composition, &child);
    check_child(&child);
}
