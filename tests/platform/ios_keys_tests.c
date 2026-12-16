// iOS's keys and typed text, handed to the platform's private header as the window's view and the text view hand
// UIKit's presses and the keyboard's edits: each HID usage read as its cog_key by its place, an unmapped usage as
// nothing, each key's label learnt as it goes down, and the keyboard's newline and deletion read as Enter and Backspace
// pressed and released, once even where a hardware key typed them (api.md, Input; architecture.md, Input). These are
// macOS's posted-key and text checks, in keys_tests.c and text_tests.c, for iOS.
//
// A real UIPress, and the keyboard's own edits, need an app and the Simulator's window, so the views' methods, the first
// responder and the keyboard's showing and hiding are checked by hand there and on the iPhone. The input state is the
// process's, and cog_test_run runs once per process, so each engine test runs in a child.

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#if TARGET_OS_IOS

#include <stdio.h>
#include <string.h>

// HID usages of the keyboard page, by their names in the HID usage tables.
enum {
    usage_a = 0x04,
    usage_q = 0x14,
    usage_w = 0x1A,
    usage_z = 0x1D,
    usage_1 = 0x1E,
    usage_2 = 0x1F,
    usage_return = 0x28,
    usage_backspace = 0x2A,
    usage_tab = 0x2B,
    usage_space = 0x2C,
    usage_minus = 0x2D,
    usage_backslash = 0x31,
    usage_non_us_hash = 0x32,
    usage_f1 = 0x3A,
    usage_keypad_enter = 0x58,
    usage_non_us_backslash = 0x64,
    usage_application = 0x65,
    usage_keypad_equal = 0x67,
    usage_f13 = 0x68,
    usage_international_1 = 0x87,
    usage_left_control = 0xE0,
    usage_right_gui = 0xE7,
};

TEST(on_ios_each_cog_key_but_unknown_has_a_hid_usage_by_its_place_and_backslash_has_iso_s_too) {
    uint32_t usages_of[COG_KEY_COUNT] = {};
    for (uint32_t usage = 0; usage < cog_ios_usage_count; usage++) usages_of[cog_ios_key_of_usage(usage)]++;
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++)
        CHECK_EQ_UINT(key == COG_KEY_BACKSLASH ? 2 : 1, usages_of[key]);
    CHECK_EQ_INT(COG_KEY_A, cog_ios_key_of_usage(usage_a));
    CHECK_EQ_INT(COG_KEY_Z, cog_ios_key_of_usage(usage_z));
    CHECK_EQ_INT(COG_KEY_1, cog_ios_key_of_usage(usage_1));
    CHECK_EQ_INT(COG_KEY_0, cog_ios_key_of_usage(0x27));
    CHECK_EQ_INT(COG_KEY_ENTER, cog_ios_key_of_usage(usage_return));
    CHECK_EQ_INT(COG_KEY_BACKSPACE, cog_ios_key_of_usage(usage_backspace));
    CHECK_EQ_INT(COG_KEY_BACKSLASH, cog_ios_key_of_usage(usage_backslash));
    CHECK_EQ_INT(COG_KEY_BACKSLASH, cog_ios_key_of_usage(usage_non_us_hash));
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_ios_key_of_usage(usage_non_us_backslash));
    CHECK_EQ_INT(COG_KEY_MENU, cog_ios_key_of_usage(usage_application));
    CHECK_EQ_INT(COG_KEY_KP_ENTER, cog_ios_key_of_usage(usage_keypad_enter));
    CHECK_EQ_INT(COG_KEY_KP_0, cog_ios_key_of_usage(0x62));
    CHECK_EQ_INT(COG_KEY_LEFT_CTRL, cog_ios_key_of_usage(usage_left_control));
    CHECK_EQ_INT(COG_KEY_RIGHT_SUPER, cog_ios_key_of_usage(usage_right_gui));
    // Usages cog names no key for: none, the keypad's =, F13 and the Japanese Ro key, and past Right GUI.
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(0));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(usage_keypad_equal));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(usage_f13));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(usage_international_1));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(cog_ios_usage_count));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_ios_key_of_usage(UINT32_MAX));
}

// What a key read, as words.
static void describe(char out[48], cog_key key) {
    snprintf(out, 48, "%s%s%s%s", cog_is_key_down(key) ? "down " : "", cog_is_key_pressed(key) ? "pressed " : "",
             cog_is_key_released(key) ? "released " : "", cog_is_key_repeated(key) ? "repeated " : "");
    size_t length = strlen(out);
    if (length) out[length - 1] = 0;
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Updates take the snapshot the body reads after each step.
static void update_nothing(void *) {}

static int run_offscreen(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_on_update(update_nothing, nullptr);
    return cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr);
}

// Each usage with a key, down and up in one step: pressed and released, not down; then down in one step and up in the
// next, but for ISO's Backslash, whose key a keyboard has in US's place. A usage with no key changes nothing.

static char each_key[COG_KEY_COUNT][48], held[2][COG_KEY_COUNT][48], after_unknown[COG_KEY_COUNT][48];

static int body_pressing_each_key(void *) {
    for (uint32_t usage = 0; usage < cog_ios_usage_count; usage++) {
        cog_ios_read_press(usage, true, nullptr);
        cog_ios_read_press(usage, false, nullptr);
    }
    cog_test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(each_key[key], key);
    for (uint32_t usage = 0; usage < cog_ios_usage_count; usage++)
        if (usage != usage_non_us_hash) cog_ios_read_press(usage, true, nullptr);
    cog_test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(held[0][key], key);
    for (uint32_t usage = 0; usage < cog_ios_usage_count; usage++)
        if (usage != usage_non_us_hash) cog_ios_read_press(usage, false, nullptr);
    cog_test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(held[1][key], key);
    cog_test_step();
    cog_ios_read_press(usage_keypad_equal, true, "=");
    cog_ios_read_press(usage_f13, true, nullptr);
    cog_ios_read_press(UINT32_MAX, true, nullptr);
    cog_test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(after_unknown[key], key);
    return 0;
}

TEST_CHILD(ios_presses_each_key) {
    CHECK_EQ_INT(0, run_offscreen(body_pressing_each_key));
    CHECK_EQ_STR("", each_key[COG_KEY_UNKNOWN]);
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        CHECK_EQ_STR("pressed released", each_key[key]);
        CHECK_EQ_STR("down pressed", held[0][key]);
        CHECK_EQ_STR("released", held[1][key]);
    }
    for (int key = 0; key < COG_KEY_COUNT; key++) CHECK_EQ_STR("", after_unknown[key]);
}

TEST(on_ios_a_press_of_each_usage_with_a_key_reads_its_cog_key_pressed_and_released_and_an_unmapped_one_nothing) {
    struct test_child child;
    SPAWN(ios_presses_each_key, &child);
    check_child(&child);
}

// Labels, learnt as each key goes down with no modifier: on a French layout Q's place types a, W's z and A's q, which
// read as A, Z and Q from the next update, Q's US label until it goes down so; the keys keep their places. A press with
// a modifier, as Shift with 1 on French, teaches nothing; a capital longer than its letter, as German's ß's, keeps the
// letter; and keys typing nothing, a space or a control keep their US names.

static char labels_before[2][16], labels_after[10][16], labels_back[16];
static char w_read[48];

static void copy_label(char out[16], cog_key key) {
    snprintf(out, 16, "%s", cog_key_get_label(key));
}

static int body_learning_labels(void *) {
    cog_test_step();
    copy_label(labels_before[0], COG_KEY_Q);
    cog_ios_read_press(usage_q, true, "a");
    cog_ios_read_press(usage_q, false, nullptr);
    copy_label(labels_before[1], COG_KEY_Q);
    cog_ios_read_press(usage_w, true, "z");
    cog_ios_read_press(usage_a, true, "q");
    cog_ios_read_press(usage_1, true, nullptr);
    cog_ios_read_press(usage_2, true, "é");
    cog_ios_read_press(usage_minus, true, "ß");
    cog_ios_read_press(usage_f1, true, "\xef\x9c\x84"); // a function key's private-use character
    cog_ios_read_press(usage_return, true, "\r");
    cog_ios_read_press(usage_space, true, " ");
    cog_ios_read_press(usage_tab, true, "");
    cog_test_step();
    copy_label(labels_after[0], COG_KEY_Q);
    copy_label(labels_after[1], COG_KEY_W);
    copy_label(labels_after[2], COG_KEY_A);
    copy_label(labels_after[3], COG_KEY_2);
    copy_label(labels_after[4], COG_KEY_MINUS);
    copy_label(labels_after[5], COG_KEY_F1);
    copy_label(labels_after[6], COG_KEY_ENTER);
    copy_label(labels_after[7], COG_KEY_SPACE);
    copy_label(labels_after[8], COG_KEY_TAB);
    copy_label(labels_after[9], COG_KEY_1);
    describe(w_read, COG_KEY_W);
    cog_ios_read_press(usage_q, true, "q");
    cog_test_step();
    copy_label(labels_back, COG_KEY_Q);
    return 0;
}

TEST_CHILD(ios_learns_labels) {
    CHECK_EQ_INT(0, run_offscreen(body_learning_labels));
    CHECK_EQ_STR("Q", labels_before[0]);
    CHECK_EQ_STR("Q", labels_before[1]);
    CHECK_EQ_STR("A", labels_after[0]);
    CHECK_EQ_STR("Z", labels_after[1]);
    CHECK_EQ_STR("Q", labels_after[2]);
    CHECK_EQ_STR("É", labels_after[3]);
    CHECK_EQ_STR("ß", labels_after[4]);
    CHECK_EQ_STR("F1", labels_after[5]);
    CHECK_EQ_STR("Enter", labels_after[6]);
    CHECK_EQ_STR("Space", labels_after[7]);
    CHECK_EQ_STR("Tab", labels_after[8]);
    CHECK_EQ_STR("1", labels_after[9]);
    CHECK_EQ_STR("down pressed", w_read);
    CHECK_EQ_STR("Q", labels_back);
}

TEST(on_ios_a_key_s_label_is_what_it_typed_going_down_from_the_next_update_and_its_us_name_until_then) {
    struct test_child child;
    SPAWN(ios_learns_labels, &child);
    check_child(&child);
}

// The text view's edits: committed text typed without controls; a newline Enter and a deletion Backspace, each pressed
// and released, adding no text. Where a hardware key typed them, the text system's edit after the key was read: the
// key's own, read once, and so are its repeats while it is held, which type nothing more while text does.

typedef struct edit_reading {
    char text[64], enter[48], keypad_enter[48], backspace[48], a[48];
} edit_reading;

constexpr uint32_t edit_readings = 8;
static edit_reading edits[edit_readings];

static void read_edits(edit_reading *read) {
    snprintf(read->text, sizeof read->text, "%s", cog_get_text_input());
    describe(read->enter, COG_KEY_ENTER);
    describe(read->keypad_enter, COG_KEY_KP_ENTER);
    describe(read->backspace, COG_KEY_BACKSPACE);
    describe(read->a, COG_KEY_A);
}

static int body_editing(void *) {
    // The on-screen keyboard's.
    cog_ios_insert_text("a");
    cog_ios_insert_text("é");
    cog_ios_insert_text("漢😀");
    cog_ios_insert_text("\t\x1b\x7f\xc2\x85");
    cog_test_step();
    read_edits(&edits[0]);
    cog_ios_insert_text("x\ny");
    cog_ios_delete_backward();
    cog_test_step();
    read_edits(&edits[1]);
    cog_ios_insert_text("\n");
    cog_ios_insert_text("\n");
    cog_ios_delete_backward();
    cog_ios_delete_backward();
    cog_test_step();
    read_edits(&edits[2]);

    // A hardware keyboard's: Return and Backspace read going down, then the edits they make, and their repeats.
    cog_ios_read_press(usage_return, true, "\r");
    cog_ios_insert_text("\n");
    cog_ios_read_press(usage_backspace, true, "\b");
    cog_ios_delete_backward();
    cog_test_step();
    read_edits(&edits[3]);
    cog_ios_insert_text("\n");
    cog_ios_delete_backward();
    cog_test_step();
    read_edits(&edits[4]);
    cog_ios_read_press(usage_return, false, nullptr);
    cog_ios_read_press(usage_backspace, false, nullptr);
    cog_ios_read_press(usage_keypad_enter, true, "\r");
    cog_ios_insert_text("\n");
    cog_test_step();
    read_edits(&edits[5]);
    cog_ios_read_press(usage_keypad_enter, false, nullptr);
    // A held letter: the text system types it again, a repeat UIKit tells of no other way.
    cog_ios_read_press(usage_a, true, "a");
    cog_ios_insert_text("a");
    cog_test_step();
    read_edits(&edits[6]);
    cog_ios_insert_text("a");
    cog_ios_insert_text("a");
    cog_test_step();
    read_edits(&edits[7]);
    return 0;
}

TEST_CHILD(ios_edits) {
    CHECK_EQ_INT(0, run_offscreen(body_editing));
    CHECK_EQ_STR("aé漢😀", edits[0].text);
    CHECK_EQ_STR("", edits[0].enter);
    CHECK_EQ_STR("", edits[0].backspace);
    CHECK_EQ_STR("xy", edits[1].text);
    CHECK_EQ_STR("pressed released", edits[1].enter);
    CHECK_EQ_STR("pressed released", edits[1].backspace);
    CHECK_EQ_STR("", edits[2].text);
    CHECK_EQ_STR("pressed released", edits[2].enter);
    CHECK_EQ_STR("pressed released", edits[2].backspace);

    CHECK_EQ_STR("", edits[3].text);
    CHECK_EQ_STR("down pressed", edits[3].enter);
    CHECK_EQ_STR("down pressed", edits[3].backspace);
    CHECK_EQ_STR("", edits[4].text);
    CHECK_EQ_STR("down", edits[4].enter);
    CHECK_EQ_STR("down", edits[4].backspace);
    CHECK_EQ_STR("", edits[5].text);
    CHECK_EQ_STR("released", edits[5].enter);
    CHECK_EQ_STR("released", edits[5].backspace);
    CHECK_EQ_STR("down pressed", edits[5].keypad_enter);
    CHECK_EQ_STR("a", edits[6].text);
    CHECK_EQ_STR("down pressed", edits[6].a);
    CHECK_EQ_STR("aa", edits[7].text);
    CHECK_EQ_STR("down", edits[7].a);
}

TEST(on_ios_typed_text_reads_without_controls_a_newline_as_enter_a_deletion_as_backspace_and_a_held_key_s_once) {
    struct test_child child;
    SPAWN(ios_edits, &child);
    check_child(&child);
}

#endif
