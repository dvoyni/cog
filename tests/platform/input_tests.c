// The input snapshot: keys and mouse buttons down, pressed, released and repeated, the mouse's position, delta and
// wheel, and typed text, injected with cog_test.h's calls and read by each update and the high-priority jobs it waits
// for, with everything down released when focus is lost (api.md, Input, Tests; architecture.md, Input, Testing).
// cog_test_run runs once per process, so each engine test runs its body in a child.

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Keys and buttons out of their enums' range, in a child, whose main thread starts with no last error.

TEST_CHILD(reads_keys_and_buttons_out_of_range) {
    CHECK(!cog_is_key_down(COG_KEY_COUNT));
    CHECK_EQ_STR("cog_is_key_down: key 106 is not a cog_key", cog_get_last_error());
    CHECK(!cog_is_key_pressed((cog_key)-1));
    CHECK_EQ_STR("cog_is_key_pressed: key -1 is not a cog_key", cog_get_last_error());
    CHECK(!cog_is_key_released(COG_KEY_COUNT));
    CHECK_EQ_STR("cog_is_key_released: key 106 is not a cog_key", cog_get_last_error());
    CHECK(!cog_is_key_repeated(COG_KEY_COUNT));
    CHECK_EQ_STR("cog_is_key_repeated: key 106 is not a cog_key", cog_get_last_error());
    CHECK(!cog_is_mouse_button_down(COG_MOUSE_BUTTON_COUNT));
    CHECK_EQ_STR("cog_is_mouse_button_down: button 5 is not a cog_mouse_button", cog_get_last_error());
    CHECK(!cog_is_mouse_button_pressed((cog_mouse_button)-1));
    CHECK_EQ_STR("cog_is_mouse_button_pressed: button -1 is not a cog_mouse_button", cog_get_last_error());
    CHECK(!cog_is_mouse_button_released(COG_MOUSE_BUTTON_COUNT));
    CHECK_EQ_STR("cog_is_mouse_button_released: button 5 is not a cog_mouse_button", cog_get_last_error());
}

TEST(keys_and_buttons_out_of_their_enums_range_read_false_and_set_the_last_error) {
    static_assert(COG_KEY_COUNT == 106 && COG_MOUSE_BUTTON_COUNT == 5, "the messages below name the counts");
    struct test_child child;
    SPAWN(reads_keys_and_buttons_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_is_key_down: key 106 is not a cog_key\n"
                 "ERROR: cog_is_key_pressed: key -1 is not a cog_key\n"
                 "ERROR: cog_is_key_released: key 106 is not a cog_key\n"
                 "ERROR: cog_is_key_repeated: key 106 is not a cog_key\n"
                 "ERROR: cog_is_mouse_button_down: button 5 is not a cog_mouse_button\n"
                 "ERROR: cog_is_mouse_button_pressed: button -1 is not a cog_mouse_button\n"
                 "ERROR: cog_is_mouse_button_released: button 5 is not a cog_mouse_button\n",
                 child.output);
}

TEST(an_input_injection_outside_cog_test_run_fails) {
    EXPECT_ERROR("cog_test_key_down: valid only in cog_test_run's body");
    cog_test_key_down(COG_KEY_W);
}

#if TARGET_OS_OSX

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
    describe(read->w, sizeof read->w, cog_is_key_down(COG_KEY_W), cog_is_key_pressed(COG_KEY_W),
             cog_is_key_released(COG_KEY_W), cog_is_key_repeated(COG_KEY_W));
    describe(read->left, sizeof read->left, cog_is_mouse_button_down(COG_MOUSE_LEFT),
             cog_is_mouse_button_pressed(COG_MOUSE_LEFT), cog_is_mouse_button_released(COG_MOUSE_LEFT), false);
    read->position = cog_get_mouse_position();
    read->delta = cog_get_mouse_delta();
    read->wheel = cog_get_mouse_wheel();
    snprintf(read->text, sizeof read->text, "%s", cog_get_text_input());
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
        cog_job job = cog_job_run(read_in_job, &job_readings[updates_read], 1, COG_JOB_HIGH);
        cog_job_wait(job);
        cog_job_release(job);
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
        cog_on_update((update), nullptr);                                                                              \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
}

// A tap within one step: pressed and released but not down, then none of the three.

static int body_tapping(void *) {
    cog_test_step();
    cog_test_key_down(COG_KEY_W);
    cog_test_key_up(COG_KEY_W);
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(taps_w) {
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
    cog_test_key_down(COG_KEY_W);
    cog_test_step();
    cog_test_step();
    cog_test_step();
    cog_test_key_up(COG_KEY_W);
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(holds_w) {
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
    cog_test_key_down(COG_KEY_W);
    cog_test_step();
    cog_test_key_down(COG_KEY_W);
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(repeats_w) {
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
    cog_test_mouse_move((cog_vec2){10, 0});
    cog_test_mouse_move((cog_vec2){15, 5});
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(moves_twice) {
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

// Wheel notches and text within one step add up, then are gone.

static int body_scrolling_and_typing(void *) {
    cog_test_mouse_wheel((cog_vec2){0, 1});
    cog_test_mouse_wheel((cog_vec2){0, 2});
    cog_test_text("é");
    cog_test_text("漢");
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(scrolls_and_types) {
    RUN_OFFSCREEN(read_in_update, body_scrolling_and_typing);
    CHECK_EQ_UINT(2, updates_read);
    check_vec2((cog_vec2){0, 3}, readings[0].wheel);
    CHECK_EQ_STR("é漢", readings[0].text);
    check_vec2((cog_vec2){0, 0}, readings[1].wheel);
    CHECK_EQ_STR("", readings[1].text);
}

TEST(wheel_notches_of_0_1_and_0_2_in_one_step_read_0_3_and_text_typed_in_it_reads_joined) {
    struct test_child child;
    SPAWN(scrolls_and_types, &child);
    check_child(&child);
}

// A focus loss while W and the left button are down releases both.

static int body_losing_focus(void *) {
    cog_test_key_down(COG_KEY_W);
    cog_test_mouse_button_down(COG_MOUSE_LEFT);
    cog_test_step();
    cog_test_window_focus(false);
    cog_test_step();
    cog_test_step();
    return 0;
}

TEST_CHILD(loses_focus_while_holding) {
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
    SPAWN(loses_focus_while_holding, &child);
    check_child(&child);
}

// A high-priority job the update waits for reads what the update reads.

static int body_for_the_job(void *) {
    cog_test_key_down(COG_KEY_W);
    cog_test_mouse_button_down(COG_MOUSE_LEFT);
    cog_test_mouse_move((cog_vec2){3, 4});
    cog_test_mouse_wheel((cog_vec2){0, -1});
    cog_test_text("a");
    cog_test_step();
    cog_test_key_up(COG_KEY_W);
    cog_test_step();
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

#endif
