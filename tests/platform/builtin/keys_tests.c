// Keys' labels, the US names every system shares, the layout's from the update after they are recorded and the current
// layout's as a windowed test starts, and a repeat the system marks, never a press; and on macOS, key codes and
// modifier flags read as cog_keys, and real key events posted to the application's queue, with the layout switched
// through the Text Input Sources (api.md, Input; architecture.md, Input and Testing). cog_test_run runs once per
// process, so each engine test runs its body in a child.
//
// Posting keys and switching the layout act on the whole machine as the user's own would, so those tests run only on
// CI's disposable runner, where GITHUB_ACTIONS is "true".

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(a_label_of_a_key_out_of_range_is_empty_and_sets_the_last_error) {
    EXPECT_ERROR("platform_api->key_get_label: key 106 is not a cog_key");
    CHECK_EQ_STR("", platform_api->key_get_label(COG_KEY_COUNT));
    CHECK_EQ_STR("platform_api->key_get_label: key 106 is not a cog_key", core_api->get_last_error());
}

TEST(before_any_layout_every_key_but_unknown_has_its_us_name) {
    CHECK_EQ_STR("", platform_api->key_get_label(COG_KEY_UNKNOWN));
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) CHECK(platform_api->key_get_label((cog_key)key)[0]);
    CHECK_EQ_STR("Q", platform_api->key_get_label(COG_KEY_Q));
    CHECK_EQ_STR("1", platform_api->key_get_label(COG_KEY_1));
    CHECK_EQ_STR("F1", platform_api->key_get_label(COG_KEY_F1));
    CHECK_EQ_STR("Enter", platform_api->key_get_label(COG_KEY_ENTER));
    CHECK_EQ_STR("Space", platform_api->key_get_label(COG_KEY_SPACE));
    CHECK_EQ_STR("\\", platform_api->key_get_label(COG_KEY_BACKSLASH));
    CHECK_EQ_STR("Keypad Enter", platform_api->key_get_label(COG_KEY_KP_ENTER));
}

// What a key read, as words.
static void describe(char *words, size_t size, cog_key key) {
    snprintf(words, size, "%s%s%s%s", platform_api->is_key_down(key) ? "down " : "", platform_api->is_key_pressed(key) ? "pressed " : "",
             platform_api->is_key_released(key) ? "released " : "", platform_api->is_key_repeated(key) ? "repeated " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Updates take the snapshot the body reads after each step.
static void update_nothing(void *) {}

static int run_with(cog_test_desc desc, cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_nothing, nullptr);
    return cog_test_run(&desc, body, nullptr);
}

static int run_offscreen(cog_test_fn body) {
    return run_with((cog_test_desc){.offscreen = true}, body);
}

static int run_windowed(cog_test_fn body) {
    return run_with((cog_test_desc){.size = {320, 240}}, body);
}

// A key's label now, kept.
static void copy_label(char out[16], cog_key key) {
    snprintf(out, 16, "%s", platform_api->key_get_label(key));
}

// The layout's labels, recorded between updates: the snapshot keeps the labels it has until the next update, and a
// key given "" has its US name.

static char before[3][16], after[7][16];

static int body_recording_labels(void *) {
    platform_api->test_step();
    const char *q = platform_api->key_get_label(COG_KEY_Q);
    cog_key_label labels[COG_KEY_COUNT] = {};
    strcpy(labels[COG_KEY_Q], "A");
    strcpy(labels[COG_KEY_2], "É");
    strcpy(labels[COG_KEY_SPACE], " ");
    strcpy(labels[COG_KEY_ENTER], "\r");
    strcpy(labels[COG_KEY_F1], "X");
    strcpy(labels[COG_KEY_MINUS], "\u00A0");
    cog_input_labels(labels);
    copy_label(before[0], COG_KEY_Q);
    copy_label(before[1], COG_KEY_2);
    snprintf(before[2], sizeof before[2], "%s", q);
    platform_api->test_step();
    copy_label(after[0], COG_KEY_Q);
    copy_label(after[1], COG_KEY_2);
    copy_label(after[2], COG_KEY_W);
    copy_label(after[3], COG_KEY_SPACE);
    copy_label(after[4], COG_KEY_ENTER);
    copy_label(after[5], COG_KEY_F1);
    copy_label(after[6], COG_KEY_MINUS);
    return 0;
}

TEST_CHILD(records_labels) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_offscreen(body_recording_labels));
    CHECK_EQ_STR("Q", before[0]);
    CHECK_EQ_STR("2", before[1]);
    CHECK_EQ_STR("Q", before[2]);
    CHECK_EQ_STR("A", after[0]);
    CHECK_EQ_STR("É", after[1]);
    CHECK_EQ_STR("W", after[2]);
    CHECK_EQ_STR("Space", after[3]);
    CHECK_EQ_STR("Enter", after[4]);
    CHECK_EQ_STR("F1", after[5]);
    CHECK_EQ_STR("-", after[6]);
}

TEST(labels_recorded_between_updates_read_from_the_next_update_and_keys_given_none_a_space_a_control_or_typing_nothing_keep_their_us_names) {
    struct test_child child;
    SPAWN(records_labels, &child);
    check_child(&child);
}

// A repeat the system marks, of a key the snapshot holds up: repeated, never pressed or down.

static char repeated[2][48];

static int body_repeating_unheld(void *) {
    cog_input_key_repeat(COG_KEY_W);
    platform_api->test_step();
    describe(repeated[0], sizeof repeated[0], COG_KEY_W);
    platform_api->test_step();
    describe(repeated[1], sizeof repeated[1], COG_KEY_W);
    return 0;
}

TEST_CHILD(repeats_unheld) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_offscreen(body_repeating_unheld));
    CHECK_EQ_STR("repeated", repeated[0]);
    CHECK_EQ_STR("", repeated[1]);
}

TEST(a_repeat_the_system_marks_reads_repeated_and_neither_pressed_nor_down) {
    struct test_child child;
    SPAWN(repeats_unheld, &child);
    check_child(&child);
}

// The current layout's labels, read as a windowed test starts.

static char current[COG_KEY_COUNT][16];

static int body_reading_labels(void *) {
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++)
        copy_label(current[key], (cog_key)key);
    return 0;
}

TEST_CHILD(reads_the_current_layout) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_labels));
    for (int key = COG_KEY_A; key <= COG_KEY_9; key++) CHECK(current[key][0]);
    CHECK_EQ_STR("F1", current[COG_KEY_F1]);
    CHECK_EQ_STR("Enter", current[COG_KEY_ENTER]);
    CHECK_EQ_STR("Space", current[COG_KEY_SPACE]);
    CHECK_EQ_STR("Left Shift", current[COG_KEY_LEFT_SHIFT]);
    CHECK_EQ_STR("Keypad 1", current[COG_KEY_KP_1]);
}

TEST(on_the_current_layout_letters_and_digits_have_labels_and_keys_typing_nothing_or_a_space_their_us_names) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_current_layout, &child);
    check_child(&child);
}

// Key codes and modifier flags read as cog_keys, posted key events, and the layout switched through the Text Input
// Sources: macOS's own translation, which Windows' tests check in win32_keys_tests.c and X11's in x11_keys_tests.c.

#if TARGET_OS_OSX

#include <Carbon/Carbon.h>
#include <IOKit/hidsystem/IOLLEvent.h>

// Key codes, by place.

TEST(each_cog_key_but_unknown_has_one_key_code_by_its_place) {
    for (int iso = 0; iso < 2; iso++) {
        uint32_t codes_of[COG_KEY_COUNT] = {};
        for (uint16_t code = 0; code < 128; code++) codes_of[cog_macos_key_of_code(code, iso)]++;
        for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) CHECK_EQ_UINT(1, codes_of[key]);
    }
    CHECK_EQ_INT(COG_KEY_A, cog_macos_key_of_code(kVK_ANSI_A, false));
    CHECK_EQ_INT(COG_KEY_W, cog_macos_key_of_code(kVK_ANSI_W, false));
    CHECK_EQ_INT(COG_KEY_ENTER, cog_macos_key_of_code(kVK_Return, false));
    CHECK_EQ_INT(COG_KEY_INSERT, cog_macos_key_of_code(kVK_Help, false));
    CHECK_EQ_INT(COG_KEY_PRINT_SCREEN, cog_macos_key_of_code(kVK_F13, false));
    CHECK_EQ_INT(COG_KEY_NUM_LOCK, cog_macos_key_of_code(kVK_ANSI_KeypadClear, false));
    CHECK_EQ_INT(COG_KEY_RIGHT_SUPER, cog_macos_key_of_code(kVK_RightCommand, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_macos_key_of_code(kVK_Function, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_macos_key_of_code(kVK_JIS_Eisu, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_macos_key_of_code(128, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_macos_key_of_code(0xFFFF, true));
}

TEST(an_iso_keyboard_swaps_back_the_codes_of_the_key_left_of_1_and_the_key_right_of_left_shift) {
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_macos_key_of_code(kVK_ISO_Section, false));
    CHECK_EQ_INT(COG_KEY_GRAVE, cog_macos_key_of_code(kVK_ANSI_Grave, false));
    CHECK_EQ_INT(COG_KEY_GRAVE, cog_macos_key_of_code(kVK_ISO_Section, true));
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_macos_key_of_code(kVK_ANSI_Grave, true));
    CHECK_EQ_INT(COG_KEY_Z, cog_macos_key_of_code(kVK_ANSI_Z, true));
}

TEST(a_modifier_reads_down_by_its_own_sides_device_flag_unless_the_shared_flag_disagrees_with_both_sides) {
    uint64_t left_shift = NX_SHIFTMASK | NX_DEVICELSHIFTKEYMASK;
    CHECK(cog_macos_modifier_down(COG_KEY_LEFT_SHIFT, left_shift));
    CHECK(!cog_macos_modifier_down(COG_KEY_RIGHT_SHIFT, left_shift));
    uint64_t both = NX_SHIFTMASK | NX_DEVICELSHIFTKEYMASK | NX_DEVICERSHIFTKEYMASK;
    CHECK(cog_macos_modifier_down(COG_KEY_LEFT_SHIFT, both));
    CHECK(cog_macos_modifier_down(COG_KEY_RIGHT_SHIFT, both));
    CHECK(cog_macos_modifier_down(COG_KEY_RIGHT_CTRL, NX_CONTROLMASK | NX_DEVICERCTLKEYMASK));
    CHECK(!cog_macos_modifier_down(COG_KEY_LEFT_CTRL, NX_CONTROLMASK | NX_DEVICERCTLKEYMASK));
    CHECK(cog_macos_modifier_down(COG_KEY_LEFT_ALT, NX_ALTERNATEMASK | NX_DEVICELALTKEYMASK));
    CHECK(cog_macos_modifier_down(COG_KEY_RIGHT_SUPER, NX_COMMANDMASK | NX_DEVICERCMDKEYMASK));
    // The shared flag alone: both sides down; a device flag without it: neither.
    CHECK(cog_macos_modifier_down(COG_KEY_LEFT_ALT, NX_ALTERNATEMASK));
    CHECK(cog_macos_modifier_down(COG_KEY_RIGHT_ALT, NX_ALTERNATEMASK));
    CHECK(!cog_macos_modifier_down(COG_KEY_LEFT_SUPER, NX_DEVICELCMDKEYMASK));
    CHECK(!cog_macos_modifier_down(COG_KEY_LEFT_SHIFT, 0));
    CHECK(!cog_macos_modifier_down(COG_KEY_CAPS_LOCK, NX_ALPHASHIFTMASK));
    CHECK(!cog_macos_modifier_down(COG_KEY_A, left_shift));
}

// Posted events.

// For what acts on the whole machine as the user's own keys would: only on CI's disposable runner.
#define SKIP_UNLESS_ON_CI(what)                                                                                        \
    do {                                                                                                               \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
        if (!on_github_actions()) SKIP("%s, which only CI's disposable runner may", (what));                         \
    } while (0)

#define SKIP_UNLESS_POSTING() SKIP_UNLESS_ON_CI("posts key events")

// Each key but the modifiers, posted down and up in one step: pressed and released, not down. A code with no key
// changes nothing.

static char each_key[COG_KEY_COUNT][48], after_unknown[COG_KEY_COUNT][48];
static bool posted_key[COG_KEY_COUNT];

static bool is_modifier(cog_key key) {
    return key >= COG_KEY_LEFT_SHIFT && key <= COG_KEY_RIGHT_SUPER;
}

static int body_posting_each_key(void *) {
    platform_api->test_step();
    bool iso = cog_macos_iso_keyboard();
    for (uint16_t code = 0; code < 128; code++) {
        cog_key key = cog_macos_key_of_code(code, iso);
        if (key == COG_KEY_UNKNOWN || is_modifier(key) || key == COG_KEY_CAPS_LOCK) continue;
        posted_key[key] = true;
        cog_macos_post_key(COG_MACOS_KEY_DOWN, code, 0, false, nullptr);
        cog_macos_post_key(COG_MACOS_KEY_UP, code, 0, false, nullptr);
    }
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(each_key[key], sizeof each_key[key], key);
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_JIS_Eisu, 0, false, nullptr);
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(after_unknown[key], sizeof after_unknown[key], key);
    return 0;
}

TEST_CHILD(posts_each_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_posting_each_key));
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        if (!posted_key[key]) continue;
        if (strcmp("pressed released", each_key[key]) != 0) printf("%s: %s\n", platform_api->key_get_label(key), each_key[key]);
        CHECK_EQ_STR("pressed released", each_key[key]);
    }
    CHECK(posted_key[COG_KEY_A] && posted_key[COG_KEY_KP_ENTER] && posted_key[COG_KEY_INTL_BACKSLASH]);
    for (int key = 0; key < COG_KEY_COUNT; key++) CHECK_EQ_STR("", after_unknown[key]);
}

TEST(a_posted_down_and_up_of_each_key_reads_its_cog_key_pressed_and_released_and_an_unknown_code_changes_nothing) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_each_key, &child);
    check_child(&child);
}

// The modifiers, each down then up by flagsChanged, read as their own sides; Caps Lock's toggle, pressed and released
// at once.

typedef struct side {
    cog_key key, other;
    uint16_t code;
    uint64_t flags;
} side;

static const side sides[] = {
    {COG_KEY_LEFT_SHIFT, COG_KEY_RIGHT_SHIFT, kVK_Shift, NX_SHIFTMASK | NX_DEVICELSHIFTKEYMASK},
    {COG_KEY_RIGHT_SHIFT, COG_KEY_LEFT_SHIFT, kVK_RightShift, NX_SHIFTMASK | NX_DEVICERSHIFTKEYMASK},
    {COG_KEY_LEFT_CTRL, COG_KEY_RIGHT_CTRL, kVK_Control, NX_CONTROLMASK | NX_DEVICELCTLKEYMASK},
    {COG_KEY_RIGHT_CTRL, COG_KEY_LEFT_CTRL, kVK_RightControl, NX_CONTROLMASK | NX_DEVICERCTLKEYMASK},
    {COG_KEY_LEFT_ALT, COG_KEY_RIGHT_ALT, kVK_Option, NX_ALTERNATEMASK | NX_DEVICELALTKEYMASK},
    {COG_KEY_RIGHT_ALT, COG_KEY_LEFT_ALT, kVK_RightOption, NX_ALTERNATEMASK | NX_DEVICERALTKEYMASK},
    {COG_KEY_LEFT_SUPER, COG_KEY_RIGHT_SUPER, kVK_Command, NX_COMMANDMASK | NX_DEVICELCMDKEYMASK},
    {COG_KEY_RIGHT_SUPER, COG_KEY_LEFT_SUPER, kVK_RightCommand, NX_COMMANDMASK | NX_DEVICERCMDKEYMASK},
};

constexpr size_t side_count = sizeof sides / sizeof *sides;
static char side_down[side_count][48], other_down[side_count][48], side_up[side_count][48], caps[2][48];

static int body_posting_modifiers(void *) {
    platform_api->test_step();
    for (size_t i = 0; i < side_count; i++) {
        cog_macos_post_key(COG_MACOS_FLAGS_CHANGED, sides[i].code, sides[i].flags, false, nullptr);
        platform_api->test_step();
        describe(side_down[i], sizeof side_down[i], sides[i].key);
        describe(other_down[i], sizeof other_down[i], sides[i].other);
        cog_macos_post_key(COG_MACOS_FLAGS_CHANGED, sides[i].code, 0, false, nullptr);
        platform_api->test_step();
        describe(side_up[i], sizeof side_up[i], sides[i].key);
    }
    cog_macos_post_key(COG_MACOS_FLAGS_CHANGED, kVK_CapsLock, NX_ALPHASHIFTMASK, false, nullptr);
    platform_api->test_step();
    describe(caps[0], sizeof caps[0], COG_KEY_CAPS_LOCK);
    cog_macos_post_key(COG_MACOS_FLAGS_CHANGED, kVK_CapsLock, 0, false, nullptr);
    platform_api->test_step();
    describe(caps[1], sizeof caps[1], COG_KEY_CAPS_LOCK);
    return 0;
}

TEST_CHILD(posts_modifiers) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_posting_modifiers));
    for (size_t i = 0; i < side_count; i++) {
        CHECK_EQ_STR("down pressed", side_down[i]);
        CHECK_EQ_STR("", other_down[i]);
        CHECK_EQ_STR("released", side_up[i]);
    }
    CHECK_EQ_STR("pressed released", caps[0]);
    CHECK_EQ_STR("pressed released", caps[1]);
}

TEST(posted_changes_of_the_modifiers_read_each_side_on_its_own_and_a_caps_lock_toggle_reads_pressed_and_released) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_modifiers, &child);
    check_child(&child);
}

// A posted down marked as the system's repeat: repeated, not pressed; the ISO key: COG_KEY_INTL_BACKSLASH.

static char repeat_read[2][48], iso_read[48];

static int body_posting_a_repeat(void *) {
    platform_api->test_step();
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_W, 0, true, "w");
    platform_api->test_step();
    describe(repeat_read[0], sizeof repeat_read[0], COG_KEY_W);
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_W, 0, false, "w");
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_W, 0, true, "w");
    platform_api->test_step();
    describe(repeat_read[1], sizeof repeat_read[1], COG_KEY_W);
    cog_macos_post_key(COG_MACOS_KEY_UP, kVK_ANSI_W, 0, false, "w");
    uint16_t iso_key = cog_macos_iso_keyboard() ? kVK_ANSI_Grave : kVK_ISO_Section;
    cog_macos_post_key(COG_MACOS_KEY_DOWN, iso_key, 0, false, nullptr);
    platform_api->test_step();
    describe(iso_read, sizeof iso_read, COG_KEY_INTL_BACKSLASH);
    return 0;
}

TEST_CHILD(posts_a_repeat) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_posting_a_repeat));
    CHECK_EQ_STR("repeated", repeat_read[0]);
    CHECK_EQ_STR("down pressed repeated", repeat_read[1]);
    CHECK_EQ_STR("down pressed", iso_read);
}

TEST(a_posted_down_marked_as_a_repeat_reads_repeated_not_pressed_and_the_iso_key_reads_intl_backslash) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_a_repeat, &child);
    check_child(&child);
}

// ⌘Q and ⌘H reach the menu, and their keys read as keys.

static uint32_t closes;
static char q_read[48];
static bool hidden;

static void count_close(void *) {
    closes++;
}

static int body_posting_command_keys(void *) {
    platform_api->test_step();
    uint64_t command = NX_COMMANDMASK | NX_DEVICELCMDKEYMASK;
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_Q, command, false, "q");
    platform_api->test_step();
    describe(q_read, sizeof q_read, COG_KEY_Q);
    cog_macos_post_key(COG_MACOS_KEY_UP, kVK_ANSI_Q, command, false, "q");
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_H, command, false, "h");
    cog_macos_post_key(COG_MACOS_KEY_UP, kVK_ANSI_H, command, false, "h");
    while (!cog_macos_application_hidden()) platform_api->test_step();
    hidden = true;
    cog_macos_unhide();
    return 0;
}

TEST_CHILD(posts_command_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_window_close(count_close, nullptr);
    CHECK_EQ_INT(0, run_windowed(body_posting_command_keys));
    CHECK_EQ_STR("down pressed", q_read);
    CHECK_EQ_UINT(1, closes);
    CHECK(hidden);
}

TEST(posted_command_q_and_command_h_reach_the_menu_closing_and_hiding_and_q_reads_pressed) {
    SKIP_UNLESS_POSTING();
    struct test_child child;
    SPAWN(posts_command_keys, &child);
    check_child(&child);
}

// Switching the layout, as the input menu does, for every application: the system tells every application of a
// source it enabled or selected some time after the call, so each step waits, with no time limit, until this process
// was told, running the main run loop, which delivers the distributed notifications.

static uint64_t enabled_changes;

static void enabled_changed(CFNotificationCenterRef, void *, CFNotificationName, const void *, CFDictionaryRef) {
    enabled_changes++;
}

static uint64_t enabled_count(void) {
    return enabled_changes;
}

static void wait_for_notice(uint64_t (*count)(void), uint64_t before) {
    while (count() == before) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1e9, true);
}

static bool is_current(TISInputSourceRef source) {
    TISInputSourceRef current = TISCopyCurrentKeyboardInputSource();
    bool same = current && CFEqual(current, source);
    if (current) CFRelease(current);
    return same;
}

// Selects source until it is current and cog read its labels: the system selects another meanwhile for a source it
// had not yet told every application it enabled. False where it refuses.
static bool select_told(TISInputSourceRef source) {
    while (!is_current(source)) {
        uint64_t before = cog_macos_layout_changes();
        if (TISSelectInputSource(source) != noErr) return false;
        wait_for_notice(cog_macos_layout_changes, before);
    }
    return true;
}

// The installed input source of id, retained, or NULL.
static TISInputSourceRef installed_source(CFStringRef id) {
    TISInputSourceRef found = nullptr;
    CFArrayRef installed = TISCreateInputSourceList(nullptr, true);
    for (CFIndex i = 0; installed && i < CFArrayGetCount(installed) && !found; i++) {
        TISInputSourceRef source = (TISInputSourceRef)CFArrayGetValueAtIndex(installed, i);
        CFStringRef source_id = TISGetInputSourceProperty(source, kTISPropertyInputSourceID);
        if (source_id && CFEqual(source_id, id)) found = (TISInputSourceRef)CFRetain(source);
    }
    if (installed) CFRelease(installed);
    return found;
}

// The switch select_layout made, which restore_layout takes back: the source selected before and the one selected,
// both retained, and whether the switch enabled it.
static struct {
    TISInputSourceRef previous, selected;
    bool enabled;
} layout_switch;

static void restore_layout(void) {
    if (!layout_switch.selected) return;
    if (layout_switch.previous) select_told(layout_switch.previous);
    if (layout_switch.enabled) {
        uint64_t before = enabled_changes;
        if (TISDisableInputSource(layout_switch.selected) == noErr) wait_for_notice(enabled_count, before);
    }
    if (layout_switch.previous) CFRelease(layout_switch.previous);
    CFRelease(layout_switch.selected);
    layout_switch = (typeof(layout_switch)){};
}

// Selects the installed layout of id, enabling it first where it is not, once cog read its labels. False where it is
// not installed or the system refuses.
static bool select_layout(CFStringRef id) {
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), &enabled_changes, enabled_changed,
                                    kTISNotifyEnabledKeyboardInputSourcesChanged, nullptr,
                                    CFNotificationSuspensionBehaviorDeliverImmediately);
    TISInputSourceRef found = installed_source(id);
    if (!found) return false;
    layout_switch.previous = TISCopyCurrentKeyboardInputSource();
    layout_switch.selected = found;
    CFBooleanRef enabled = TISGetInputSourceProperty(found, kTISPropertyInputSourceIsEnabled);
    if (!(enabled && CFBooleanGetValue(enabled))) {
        uint64_t before = enabled_changes;
        if (TISEnableInputSource(found) != noErr) {
            restore_layout();
            return false;
        }
        layout_switch.enabled = true;
        wait_for_notice(enabled_count, before);
    }
    if (select_told(found)) return true;
    restore_layout();
    return false;
}

// The French layout, switched to and back: its labels from the update after the switch, the key above S still W, and
// the keys typing nothing keeping their US names.

static char us_q[16], kept_q[16], french[4][16], restored_q[16], french_w[48];
static bool switched;

static int body_switching_to_french(void *) {
    platform_api->test_step();
    copy_label(us_q, COG_KEY_Q);
    switched = select_layout(CFSTR("com.apple.keylayout.French"));
    if (!switched) return 0;
    copy_label(kept_q, COG_KEY_Q);
    cog_macos_post_key(COG_MACOS_KEY_DOWN, kVK_ANSI_W, 0, false, "z");
    platform_api->test_step();
    copy_label(french[0], COG_KEY_Q);
    copy_label(french[1], COG_KEY_W);
    copy_label(french[2], COG_KEY_F1);
    copy_label(french[3], COG_KEY_ENTER);
    describe(french_w, sizeof french_w, COG_KEY_W);
    restore_layout();
    platform_api->test_step();
    copy_label(restored_q, COG_KEY_Q);
    return 0;
}

TEST_CHILD(switches_to_french) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_switching_to_french));
    CHECK(switched);
    CHECK_EQ_STR("Q", us_q);
    CHECK_EQ_STR("Q", kept_q);
    CHECK_EQ_STR("A", french[0]);
    CHECK_EQ_STR("Z", french[1]);
    CHECK_EQ_STR("F1", french[2]);
    CHECK_EQ_STR("Enter", french[3]);
    CHECK_EQ_STR("down pressed", french_w);
    CHECK_EQ_STR("Q", restored_q);
}

TEST(after_a_switch_to_french_q_reads_a_and_w_reads_z_from_the_next_update_and_the_key_above_s_is_still_w) {
    SKIP_UNLESS_ON_CI("switches the keyboard layout for every application");
    struct test_child child;
    SPAWN(switches_to_french, &child);
    check_child(&child);
}

#endif
