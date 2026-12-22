// Android's touches and keys, read through the platform's private header as the input queue's events give them: pointer
// downs, moves, ups and a cancel as touches with fresh ids, never reused, listed in the ordered events, a cancel as
// cancels; keys placed by their scan code through the evdev table, else by their key code at its US place, a repeat
// never a press, and keys cog names none for, such as the volume's, left to the phone (api.md, Input; architecture.md,
// Input and Platform code).
//
// A real queue, the labels and typed text need an app and the VM, so they are checked by hand on a device. The input
// state is the process's, so each reading test runs in a child.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "test.h"
#include "input_events.h"

#if defined(__ANDROID__)

#include <android/input.h>
#include <android/keycodes.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>

TEST(an_android_scan_code_places_a_key_through_the_evdev_table_whatever_its_key_code) {
    CHECK_EQ_INT(COG_KEY_W, cog_android_key_of_event(KEY_W, AKEYCODE_W));
    // AZERTY's A, at the US Q's place.
    CHECK_EQ_INT(COG_KEY_Q, cog_android_key_of_event(KEY_Q, AKEYCODE_A));
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_android_key_of_event(KEY_102ND, AKEYCODE_BACKSLASH));
    CHECK_EQ_INT(COG_KEY_KP_ENTER, cog_android_key_of_event(KEY_KPENTER, AKEYCODE_NUMPAD_ENTER));
}

TEST(an_android_key_with_no_scan_code_goes_by_its_key_code_to_its_us_place) {
    CHECK_EQ_INT(COG_KEY_W, cog_android_key_of_event(0, AKEYCODE_W));
    CHECK_EQ_INT(COG_KEY_BACKSPACE, cog_android_key_of_event(0, AKEYCODE_DEL));
    CHECK_EQ_INT(COG_KEY_DELETE, cog_android_key_of_event(0, AKEYCODE_FORWARD_DEL));
    CHECK_EQ_INT(COG_KEY_UP, cog_android_key_of_event(0, AKEYCODE_DPAD_UP));
    CHECK_EQ_INT(COG_KEY_KP_ENTER, cog_android_key_of_event(0, AKEYCODE_NUMPAD_ENTER));
    // A scan code the table names no key for falls back on the key code too.
    CHECK_EQ_INT(COG_KEY_W, cog_android_key_of_event(KEY_KPEQUAL, AKEYCODE_W));
}

TEST(an_android_key_neither_its_scan_code_nor_its_key_code_names_is_unknown) {
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_android_key_of_event(0, AKEYCODE_VOLUME_UP));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_android_key_of_event(KEY_VOLUMEUP, AKEYCODE_VOLUME_UP));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_android_key_of_event(0, AKEYCODE_UNKNOWN));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_android_key_of_event(-1, -1));
}

// The ISO key alone has no key code of Android's at a US place.
TEST(every_cog_key_but_the_iso_one_is_placed_by_a_key_code_on_android) {
    char without_code[256] = "";
    bool has_code[COG_KEY_COUNT] = {};
    for (int32_t key_code = 1; key_code < 400; key_code++) has_code[cog_android_key_of_event(0, key_code)] = true;
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        size_t length = strlen(without_code);
        if (!has_code[key] && key != COG_KEY_INTL_BACKSLASH)
            snprintf(without_code + length, sizeof without_code - length, "%s ", platform_api->key_get_label((cog_key)key));
    }
    CHECK_EQ_STR("", without_code);
}

// Keys read as the queue gives them.

static bool read_key(int32_t action, int32_t key_code, int32_t scan_code, int32_t repeat_count) {
    return cog_android_read_key(&(cog_android_key_event){
        .action = action, .key_code = key_code, .scan_code = scan_code, .repeat_count = repeat_count});
}

// The flags of key as the next update reads them, as words.
static void read_flags(cog_key key, char *flags, size_t size) {
    snprintf(flags, size, "%s%s%s%s", platform_api->is_key_down(key) ? "down " : "", platform_api->is_key_pressed(key) ? "pressed " : "",
             platform_api->is_key_released(key) ? "released " : "", platform_api->is_key_repeated(key) ? "repeated " : "");
}

TEST_CHILD(android_input_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    char flags[64];
    // adb's input keyevent KEYCODE_W: a down and an up with no scan code.
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_W, 0, 0));
    CHECK(read_key(AKEY_EVENT_ACTION_UP, AKEYCODE_W, 0, 0));
    cog_input_snapshot();
    read_flags(COG_KEY_W, flags, sizeof flags);
    CHECK_EQ_STR("pressed released ", flags);

    // A key held, as a keyboard sends it, by its scan code: its repeats are never presses.
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_A, KEY_Q, 0));
    cog_input_snapshot();
    read_flags(COG_KEY_Q, flags, sizeof flags);
    CHECK_EQ_STR("down pressed ", flags);
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_A, KEY_Q, 1));
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_A, KEY_Q, 2));
    cog_input_snapshot();
    read_flags(COG_KEY_Q, flags, sizeof flags);
    CHECK_EQ_STR("down repeated ", flags);
    CHECK(read_key(AKEY_EVENT_ACTION_UP, AKEYCODE_A, KEY_Q, 0));
    cog_input_snapshot();
    read_flags(COG_KEY_Q, flags, sizeof flags);
    CHECK_EQ_STR("released ", flags);

    // A repeat of a key whose down never came is a repeat alone.
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_S, 0, 3));
    cog_input_snapshot();
    read_flags(COG_KEY_S, flags, sizeof flags);
    CHECK_EQ_STR("repeated ", flags);
    CHECK(read_key(AKEY_EVENT_ACTION_UP, AKEYCODE_S, 0, 0));

    // The volume keys are the phone's: unhandled, and nothing reported.
    CHECK(!read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_VOLUME_UP, KEY_VOLUMEUP, 0));
    CHECK(!read_key(AKEY_EVENT_ACTION_UP, AKEYCODE_VOLUME_UP, KEY_VOLUMEUP, 0));
    // Back is handled, so the activity never finishes by itself, and is no key of cog's.
    CHECK(read_key(AKEY_EVENT_ACTION_DOWN, AKEYCODE_BACK, KEY_BACK, 0));
    CHECK(read_key(AKEY_EVENT_ACTION_UP, AKEYCODE_BACK, KEY_BACK, 0));
    // A key event of several characters at once is not read.
    CHECK(!read_key(AKEY_EVENT_ACTION_MULTIPLE, AKEYCODE_W, 0, 0));
    cog_input_snapshot();
    char any_flags[256] = "";
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        read_flags((cog_key)key, flags, sizeof flags);
        if (flags[0]) snprintf(any_flags + strlen(any_flags), sizeof any_flags - strlen(any_flags), "%s", flags);
    }
    CHECK_EQ_STR("", any_flags);
    CHECK_EQ_STR("", text_input_api->get_text_input());
}

TEST(android_key_events_read_as_presses_releases_and_repeats_and_keys_cog_names_none_for_are_left_unhandled) {
    struct test_child child;
    SPAWN(android_input_keys, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// Touches read as the queue gives them.

// A motion of action on the pointer at index, of the pointers with ids and positions.
static void read_motion(int32_t action, uint32_t index, uint32_t count, const int32_t *ids, const cog_vec2 *positions) {
    cog_android_motion motion = {
        .action = action | (int32_t)(index << AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT),
        .pointer_count = count,
    };
    memcpy(motion.pointer_ids, ids, count * sizeof *ids);
    memcpy(motion.pointer_positions, positions, count * sizeof *positions);
    cog_android_read_motion(&motion);
}

// The touches the next update lists, as "<id> x,y [pressed] [released]" joined by " | ", and their ids.
static void read_touches(char *listed, size_t size, uint64_t ids[4]) {
    cog_input_snapshot();
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    listed[0] = 0;
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(listed);
        snprintf(listed + length, size - length, "%s%llu %g,%g%s%s", i ? " | " : "",
                 (unsigned long long)touches[i].id, (double)touches[i].position.x, (double)touches[i].position.y,
                 touches[i].pressed ? " pressed" : "", touches[i].released ? " released" : "");
        if (i < 4) ids[i] = touches[i].id;
    }
}

TEST_CHILD(android_input_touches) {
    cog_plugin_register_builtins();
    test_get_apis();
    char listed[256], events[512];
    uint64_t ids[4] = {};
    // adb's input tap 100 200: a down and an up of pointer 0 at one place, a touch pressed and released, and a click.
    read_motion(AMOTION_EVENT_ACTION_DOWN, 0, 1, (int32_t[]){0}, (cog_vec2[]){{100, 200}});
    read_motion(AMOTION_EVENT_ACTION_UP, 0, 1, (int32_t[]){0}, (cog_vec2[]){{100, 200}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("1 100,200 pressed released", listed);
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("press #1 100,200 mouse | release #1 100,200 mouse", events);
    CHECK(platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT));
    CHECK(platform_api->is_mouse_button_released(COG_MOUSE_LEFT));
    CHECK_EQ_FLOAT(100, platform_api->get_mouse_position().x, 0);
    CHECK_EQ_FLOAT(200, platform_api->get_mouse_position().y, 0);
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("", listed);

    // Two fingers, the second a pointer down, moved together: each keeps its id while down.
    read_motion(AMOTION_EVENT_ACTION_DOWN, 0, 1, (int32_t[]){0}, (cog_vec2[]){{10, 20}});
    read_motion(AMOTION_EVENT_ACTION_POINTER_DOWN, 1, 2, (int32_t[]){0, 1}, (cog_vec2[]){{10, 20}, {30, 40}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("2 10,20 pressed | 3 30,40 pressed", listed);
    read_motion(AMOTION_EVENT_ACTION_MOVE, 0, 2, (int32_t[]){0, 1}, (cog_vec2[]){{11, 21}, {31, 41}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("2 11,21 | 3 31,41", listed);
    CHECK_EQ_FLOAT(11, platform_api->get_mouse_position().x, 0);

    // The first lifts by a pointer up, at its last position, and a new finger takes Android's freed pointer id 0: it
    // is a new touch, with a fresh id.
    read_motion(AMOTION_EVENT_ACTION_POINTER_UP, 0, 2, (int32_t[]){0, 1}, (cog_vec2[]){{12, 22}, {31, 41}});
    read_motion(AMOTION_EVENT_ACTION_POINTER_DOWN, 0, 2, (int32_t[]){0, 1}, (cog_vec2[]){{50, 60}, {31, 41}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("2 12,22 released | 3 31,41 | 4 50,60 pressed", listed);

    // A hover and a scroll are dropped.
    read_motion(AMOTION_EVENT_ACTION_HOVER_MOVE, 0, 1, (int32_t[]){5}, (cog_vec2[]){{1, 1}});
    read_motion(AMOTION_EVENT_ACTION_SCROLL, 0, 1, (int32_t[]){5}, (cog_vec2[]){{1, 1}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("3 31,41 | 4 50,60", listed);

    // A cancel lifts every finger down, and the mouse's button with the first, each listed as a cancel, by pointer id.
    read_motion(AMOTION_EVENT_ACTION_CANCEL, 0, 2, (int32_t[]){0, 1}, (cog_vec2[]){{50, 60}, {31, 41}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("3 31,41 released | 4 50,60 released", listed);
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("cancel #4 50,60 | cancel #3 31,41", events);
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("", listed);
    CHECK(!platform_api->is_mouse_button_down(COG_MOUSE_LEFT));

    // A down whose gesture's end never came cancels what is left down first.
    read_motion(AMOTION_EVENT_ACTION_DOWN, 0, 1, (int32_t[]){0}, (cog_vec2[]){{1, 2}});
    read_touches(listed, sizeof listed, ids);
    read_motion(AMOTION_EVENT_ACTION_DOWN, 0, 1, (int32_t[]){0}, (cog_vec2[]){{3, 4}});
    read_touches(listed, sizeof listed, ids);
    CHECK_EQ_STR("5 1,2 released | 6 3,4 pressed", listed);
    describe_input_events(events, sizeof events);
    CHECK_EQ_STR("cancel #5 1,2 mouse | press #6 3,4 mouse", events);
}

TEST(android_pointers_read_as_touches_with_fresh_ids_never_reused_and_a_cancel_lifts_every_one) {
    struct test_child child;
    SPAWN(android_input_touches, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
