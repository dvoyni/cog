// Windows' keyboard: scancodes read as cog_keys by their place, the key messages Windows sends read into the input
// snapshot with SDL's corrections, Alt kept from opening the window menu, each key's label in the window's layout, the
// text WM_CHAR carries while text input is on, with the window's IME context only then, and the IME's composition,
// commits and candidates through IMM32, its input context's calls replaced (api.md, Input; architecture.md, Input and
// Testing). cog_test_run runs once per process, so each engine test runs its body in a child.
//
// Most tests send the window the messages Windows sends, through its window procedure, with the thread's own keyboard
// state set where the code reads it, which no other thread sees. SendInput acts on the whole desktop session as the
// user's own keys would, and a layout loaded for a test may show in the user's language bar, so those tests run only
// on CI's disposable runner, where GITHUB_ACTIONS is "true", and skip where Windows refuses the test the foreground.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#if defined(_WIN32)

#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <imm.h>

#include "win32_real_input.h"

// The scancodes a key message carries, as lParam's bits 16 to 23, and its extended flag, bit 24.
constexpr uint32_t scancode_count = 0x80;

static bool is_extended(uint32_t packed_scancode) {
    return packed_scancode >= scancode_count;
}

// Scancodes by place.

TEST(each_cog_key_but_unknown_has_a_scancode_by_its_place_and_only_pause_and_print_screen_have_two) {
    uint32_t scancode_counts[COG_KEY_COUNT] = {};
    for (uint32_t packed_scancode = 0; packed_scancode < 2 * scancode_count; packed_scancode++)
        scancode_counts[cog_windows_key_of_scancode(packed_scancode % scancode_count, is_extended(packed_scancode))]++;
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++)
        CHECK_EQ_UINT(key == COG_KEY_PAUSE || key == COG_KEY_PRINT_SCREEN ? 2 : 1, scancode_counts[key]);
    CHECK_EQ_INT(COG_KEY_A, cog_windows_key_of_scancode(0x1E, false));
    CHECK_EQ_INT(COG_KEY_Q, cog_windows_key_of_scancode(0x10, false));
    CHECK_EQ_INT(COG_KEY_W, cog_windows_key_of_scancode(0x11, false));
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_windows_key_of_scancode(0x56, false));
    CHECK_EQ_INT(COG_KEY_LEFT_CTRL, cog_windows_key_of_scancode(0x1D, false));
    CHECK_EQ_INT(COG_KEY_RIGHT_CTRL, cog_windows_key_of_scancode(0x1D, true));
    CHECK_EQ_INT(COG_KEY_LEFT_ALT, cog_windows_key_of_scancode(0x38, false));
    CHECK_EQ_INT(COG_KEY_RIGHT_ALT, cog_windows_key_of_scancode(0x38, true));
    CHECK_EQ_INT(COG_KEY_ENTER, cog_windows_key_of_scancode(0x1C, false));
    CHECK_EQ_INT(COG_KEY_KP_ENTER, cog_windows_key_of_scancode(0x1C, true));
    CHECK_EQ_INT(COG_KEY_SLASH, cog_windows_key_of_scancode(0x35, false));
    CHECK_EQ_INT(COG_KEY_KP_DIVIDE, cog_windows_key_of_scancode(0x35, true));
    CHECK_EQ_INT(COG_KEY_KP_8, cog_windows_key_of_scancode(0x48, false));
    CHECK_EQ_INT(COG_KEY_UP, cog_windows_key_of_scancode(0x48, true));
    CHECK_EQ_INT(COG_KEY_INSERT, cog_windows_key_of_scancode(0x52, true));
    CHECK_EQ_INT(COG_KEY_PAGE_DOWN, cog_windows_key_of_scancode(0x51, true));
    CHECK_EQ_INT(COG_KEY_PAUSE, cog_windows_key_of_scancode(0x45, false));
    CHECK_EQ_INT(COG_KEY_NUM_LOCK, cog_windows_key_of_scancode(0x45, true));
    CHECK_EQ_INT(COG_KEY_PAUSE, cog_windows_key_of_scancode(0x46, true));
    CHECK_EQ_INT(COG_KEY_PRINT_SCREEN, cog_windows_key_of_scancode(0x37, true));
    CHECK_EQ_INT(COG_KEY_PRINT_SCREEN, cog_windows_key_of_scancode(0x54, false));
    CHECK_EQ_INT(COG_KEY_KP_MULTIPLY, cog_windows_key_of_scancode(0x37, false));
    CHECK_EQ_INT(COG_KEY_RIGHT_SUPER, cog_windows_key_of_scancode(0x5C, true));
    CHECK_EQ_INT(COG_KEY_MENU, cog_windows_key_of_scancode(0x5D, true));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_windows_key_of_scancode(0x00, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_windows_key_of_scancode(0x64, false)); // F13
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_windows_key_of_scancode(0x80, false));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_windows_key_of_scancode(0xFFFF, true));
}

// The labels of a layout the system has loaded already, read without switching to it: French's AZERTY and US's, each
// checked where it is loaded.

// The HKLs of French (France) and US English, each with its own layout.
static const uintptr_t french_layout = 0x040C040C, us_layout = 0x04090409;

static bool layout_loaded(uintptr_t layout) {
    HKL loaded[64];
    int count = GetKeyboardLayoutList(sizeof loaded / sizeof *loaded, loaded);
    for (int i = 0; i < count; i++)
        if ((uintptr_t)loaded[i] == layout) return true;
    return false;
}

TEST(a_loaded_layouts_labels_are_its_unshifted_characters_upper_cased_and_keys_typing_nothing_get_none) {
    bool french = layout_loaded(french_layout), us = layout_loaded(us_layout);
    if (!french && !us) SKIP("neither the French nor the US layout is loaded on this machine");
    if (french) {
        cog_key_label labels[COG_KEY_COUNT] = {};
        cog_windows_read_layout_labels((void *)french_layout, labels);
        CHECK_EQ_STR("A", labels[COG_KEY_Q]);
        CHECK_EQ_STR("Z", labels[COG_KEY_W]);
        CHECK_EQ_STR("Q", labels[COG_KEY_A]);
        CHECK_EQ_STR("É", labels[COG_KEY_2]);
        CHECK_EQ_STR("^", labels[COG_KEY_LEFT_BRACKET]); // a dead key: its own character
        CHECK_EQ_STR("", labels[COG_KEY_F1]);
    }
    if (us) {
        cog_key_label labels[COG_KEY_COUNT] = {};
        cog_windows_read_layout_labels((void *)us_layout, labels);
        CHECK_EQ_STR("Q", labels[COG_KEY_Q]);
        CHECK_EQ_STR("1", labels[COG_KEY_1]);
        CHECK_EQ_STR("/", labels[COG_KEY_SLASH]);
        CHECK_EQ_STR(" ", labels[COG_KEY_SPACE]);
        CHECK_EQ_STR("", labels[COG_KEY_F1]);
        CHECK_EQ_STR("", labels[COG_KEY_UP]);
    }
}

// Engine tests.

// A key's state and reads, as words.
static void describe_state(char *words, size_t size, bool down, bool pressed, bool released, bool repeated) {
    snprintf(words, size, "%s%s%s%s", down ? "down " : "", pressed ? "pressed " : "", released ? "released " : "",
             repeated ? "repeated " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

// What a key read, as words.
static void describe(char *words, size_t size, cog_key key) {
    describe_state(words, size, platform_api->is_key_down(key), platform_api->is_key_pressed(key), platform_api->is_key_released(key),
                   platform_api->is_key_repeated(key));
}

typedef char key_description[48];

// A fake surface, so these tests make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Updates take the snapshot the body reads after each step, and ask for text input, from their job's thread, where the
// body set ask: -1 for nothing.
static int ask = -1;
static uint32_t asked_on_thread;

static void update(void *) {
    if (ask < 0) return;
    text_input_api->set_text_input(ask ? COG_TEXT_INPUT_TEXT : COG_TEXT_INPUT_OFF);
    asked_on_thread = core_api->job_get_thread_index();
    ask = -1;
}

static int run_windowed(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

static HWND cog_window(void) {
    return (HWND)cog_windows_window();
}

// The thread's keyboard state, as the window procedure reads it for the message it handles: the virtual keys down.
static void set_keys_down(const BYTE *virtual_keys, size_t count) {
    BYTE state[256] = {};
    for (size_t i = 0; i < count; i++) state[virtual_keys[i]] = 0x80;
    SetKeyboardState(state);
}

// A key message's lParam: one repeat, the scancode, extended at 0x80 and above, Alt's context, the key's previous
// state and its transition.
static LPARAM make_key_lparam(uint32_t packed_scancode, bool alt, bool was_down, bool up) {
    LPARAM lparam = 1 | (LPARAM)(packed_scancode % scancode_count) << 16;
    if (is_extended(packed_scancode)) lparam |= 1 << 24;
    if (alt) lparam |= 1 << 29;
    if (was_down) lparam |= 1 << 30;
    if (up) lparam |= (LPARAM)1 << 31;
    return lparam;
}

static WPARAM virtual_key_of(uint32_t packed_scancode) {
    uint32_t scancode = packed_scancode % scancode_count;
    return MapVirtualKeyW(is_extended(packed_scancode) ? 0xE000 | scancode : scancode, MAPVK_VSC_TO_VK_EX);
}

// Sends the window the key of packed_scancode going down, or repeating where was_down, as Windows sends it.
static void send_down(uint32_t packed_scancode, bool was_down) {
    SendMessageW(cog_window(), WM_KEYDOWN, virtual_key_of(packed_scancode),
                 make_key_lparam(packed_scancode, false, was_down, false));
}

static void send_up(uint32_t packed_scancode) {
    SendMessageW(cog_window(), WM_KEYUP, virtual_key_of(packed_scancode),
                 make_key_lparam(packed_scancode, false, true, true));
}

// Scancodes, a key's from the table, packed_scancode: extended ones at 0x80 and above.
enum {
    scancode_a = 0x1E,
    scancode_left_shift = 0x2A,
    scancode_right_shift = 0x36,
    scancode_left_alt = 0x38,
    scancode_f4 = 0x3E,
    scancode_print_screen = 0x80 | 0x37,
    scancode_right_ctrl = 0x80 | 0x1D,
};

// Every scancode with a key, down and up in one step: pressed and released, not down. One with none changes nothing.

static key_description each_key[COG_KEY_COUNT], after_unknown[COG_KEY_COUNT];
static bool sent_key[COG_KEY_COUNT];

static int body_sending_each_key(void *) {
    platform_api->test_step();
    for (uint32_t packed_scancode = 0; packed_scancode < 2 * scancode_count; packed_scancode++) {
        cog_key key = cog_windows_key_of_scancode(packed_scancode % scancode_count, is_extended(packed_scancode));
        if (key == COG_KEY_UNKNOWN || sent_key[key]) continue;
        sent_key[key] = true;
        send_down(packed_scancode, false);
        send_up(packed_scancode);
    }
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(each_key[key], sizeof each_key[key], key);
    send_down(0x64, false); // F13, which cog has no key for
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) describe(after_unknown[key], sizeof after_unknown[key], key);
    return 0;
}

TEST_CHILD(win32_keys_sends_each_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_sending_each_key));
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        CHECK(sent_key[key]);
        if (strcmp("pressed released", each_key[key]) != 0)
            printf("%s: %s\n", platform_api->key_get_label(key), each_key[key]);
        CHECK_EQ_STR("pressed released", each_key[key]);
    }
    for (int key = 0; key < COG_KEY_COUNT; key++) CHECK_EQ_STR("", after_unknown[key]);
}

TEST(a_down_and_up_of_each_scancode_between_two_steps_reads_its_key_pressed_and_released_and_an_unknown_one_nothing) {
    struct test_child child;
    SPAWN(win32_keys_sends_each_key, &child);
    check_child(&child);
}

// Down at the next step, repeats never pressed again, and up; a message with no scancode, as some injected input has,
// read by its virtual key's.

static key_description held_read[4], extended_read[2], without_scancode[2];

static int body_holding_and_repeating(void *) {
    platform_api->test_step();
    send_down(scancode_a, false);
    platform_api->test_step();
    describe(held_read[0], sizeof held_read[0], COG_KEY_A);
    send_down(scancode_a, true);
    send_down(scancode_a, true);
    platform_api->test_step();
    describe(held_read[1], sizeof held_read[1], COG_KEY_A);
    platform_api->test_step();
    describe(held_read[2], sizeof held_read[2], COG_KEY_A);
    send_up(scancode_a);
    platform_api->test_step();
    describe(held_read[3], sizeof held_read[3], COG_KEY_A);

    send_down(scancode_right_ctrl, false);
    platform_api->test_step();
    describe(extended_read[0], sizeof extended_read[0], COG_KEY_RIGHT_CTRL);
    describe(extended_read[1], sizeof extended_read[1], COG_KEY_LEFT_CTRL);
    send_up(scancode_right_ctrl);

    SendMessageW(cog_window(), WM_KEYDOWN, VK_F1, 1);
    SendMessageW(cog_window(), WM_KEYDOWN, VK_PAUSE, 1);
    platform_api->test_step();
    describe(without_scancode[0], sizeof without_scancode[0], COG_KEY_F1);
    describe(without_scancode[1], sizeof without_scancode[1], COG_KEY_PAUSE);
    return 0;
}

TEST_CHILD(win32_keys_holds_and_repeats) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_holding_and_repeating));
    CHECK_EQ_STR("down pressed", held_read[0]);
    CHECK_EQ_STR("down repeated", held_read[1]);
    CHECK_EQ_STR("down", held_read[2]);
    CHECK_EQ_STR("released", held_read[3]);
    CHECK_EQ_STR("down pressed", extended_read[0]);
    CHECK_EQ_STR("", extended_read[1]);
    CHECK_EQ_STR("down pressed", without_scancode[0]);
    CHECK_EQ_STR("down pressed", without_scancode[1]);
}

TEST(a_key_down_reads_down_at_the_next_step_its_repeats_never_press_it_again_and_a_message_without_scancode_reads_its_virtual_keys) {
    struct test_child child;
    SPAWN(win32_keys_holds_and_repeats, &child);
    check_child(&child);
}

// Downs Windows combined into one message, counting them, as it does with those the window has not read yet: the
// first a press and the rest its repeats, and all of them repeats of a key already down.

static key_description combined_read[2];

// Sends the window the key of packed_scancode going down count times in one message, never down before.
static void send_combined_downs(uint32_t packed_scancode, uint16_t count) {
    SendMessageW(cog_window(), WM_KEYDOWN, virtual_key_of(packed_scancode),
                 (make_key_lparam(packed_scancode, false, false, false) & ~(LPARAM)0xFFFF) | count);
}

static int body_reading_combined_downs(void *) {
    platform_api->test_step();
    send_combined_downs(scancode_a, 3);
    platform_api->test_step();
    describe(combined_read[0], sizeof combined_read[0], COG_KEY_A);
    send_combined_downs(scancode_a, 2);
    platform_api->test_step();
    describe(combined_read[1], sizeof combined_read[1], COG_KEY_A);
    send_up(scancode_a);
    return 0;
}

TEST_CHILD(win32_keys_reads_combined_downs) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_combined_downs));
    CHECK_EQ_STR("down pressed repeated", combined_read[0]);
    CHECK_EQ_STR("down repeated", combined_read[1]);
}

TEST(downs_combined_into_one_message_read_a_press_and_its_repeats_and_of_a_key_down_only_repeats) {
    struct test_child child;
    SPAWN(win32_keys_reads_combined_downs, &child);
    check_child(&child);
}

// SDL's corrections.

// AltGr: the left Ctrl Windows sends just before a right Alt, at the same time, is dropped with its repeats and its
// release; one at another time is a left Ctrl.

static cog_windows_key_message make_key_message(uint32_t message, uint32_t packed_scancode, bool was_down,
                                               int32_t time) {
    bool up = message == WM_KEYUP || message == WM_SYSKEYUP;
    return (cog_windows_key_message){message, virtual_key_of(packed_scancode),
                                     make_key_lparam(packed_scancode, false, was_down, up), time};
}

static key_description altgr_read[2][2], real_ctrl_read[2];

static int body_reading_altgr(void *) {
    constexpr uint32_t left_ctrl = 0x1D, right_alt = 0x80 | 0x38;
    platform_api->test_step();
    cog_windows_key_message alt_down = make_key_message(WM_KEYDOWN, right_alt, false, 100);
    cog_windows_key_message control_down = make_key_message(WM_KEYDOWN, left_ctrl, false, 100);
    cog_windows_read_key(&control_down, &alt_down);
    cog_windows_read_key(&alt_down, nullptr);
    cog_windows_key_message alt_repeat = make_key_message(WM_KEYDOWN, right_alt, true, 130);
    cog_windows_key_message control_repeat = make_key_message(WM_KEYDOWN, left_ctrl, true, 130);
    cog_windows_read_key(&control_repeat, &alt_repeat);
    cog_windows_read_key(&alt_repeat, nullptr);
    platform_api->test_step();
    describe(altgr_read[0][0], sizeof altgr_read[0][0], COG_KEY_RIGHT_ALT);
    describe(altgr_read[0][1], sizeof altgr_read[0][1], COG_KEY_LEFT_CTRL);
    cog_windows_key_message control_up = make_key_message(WM_KEYUP, left_ctrl, true, 160);
    cog_windows_key_message alt_up = make_key_message(WM_KEYUP, right_alt, true, 160);
    cog_windows_read_key(&control_up, &alt_up);
    cog_windows_read_key(&alt_up, nullptr);
    platform_api->test_step();
    describe(altgr_read[1][0], sizeof altgr_read[1][0], COG_KEY_RIGHT_ALT);
    describe(altgr_read[1][1], sizeof altgr_read[1][1], COG_KEY_LEFT_CTRL);

    cog_windows_key_message later_alt = make_key_message(WM_KEYDOWN, right_alt, false, 201);
    control_down.time = 200;
    cog_windows_read_key(&control_down, &later_alt);
    cog_windows_read_key(&later_alt, nullptr);
    platform_api->test_step();
    describe(real_ctrl_read[0], sizeof real_ctrl_read[0], COG_KEY_LEFT_CTRL);
    describe(real_ctrl_read[1], sizeof real_ctrl_read[1], COG_KEY_RIGHT_ALT);
    return 0;
}

TEST_CHILD(win32_keys_reads_altgr) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_altgr));
    CHECK_EQ_STR("down pressed repeated", altgr_read[0][0]);
    CHECK_EQ_STR("", altgr_read[0][1]);
    CHECK_EQ_STR("released", altgr_read[1][0]);
    CHECK_EQ_STR("", altgr_read[1][1]);
    CHECK_EQ_STR("down pressed", real_ctrl_read[0]);
    CHECK_EQ_STR("down pressed", real_ctrl_read[1]);
}

TEST(altgrs_left_ctrl_sent_with_a_right_alt_at_the_same_time_is_dropped_with_its_repeat_and_release_and_one_at_another_time_reads) {
    struct test_child child;
    SPAWN(win32_keys_reads_altgr, &child);
    check_child(&child);
}

// Print Screen, whose release Windows sends alone: pressed and released. One sent down and up is pressed once.

static key_description print_screen_read[2];

static int body_reading_print_screen(void *) {
    platform_api->test_step();
    send_up(scancode_print_screen);
    platform_api->test_step();
    describe(print_screen_read[0], sizeof print_screen_read[0], COG_KEY_PRINT_SCREEN);
    send_down(scancode_print_screen, false);
    platform_api->test_step();
    send_up(scancode_print_screen);
    platform_api->test_step();
    describe(print_screen_read[1], sizeof print_screen_read[1], COG_KEY_PRINT_SCREEN);
    return 0;
}

TEST_CHILD(win32_keys_reads_print_screen) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_print_screen));
    CHECK_EQ_STR("pressed released", print_screen_read[0]);
    CHECK_EQ_STR("released", print_screen_read[1]);
}

TEST(print_screens_release_sent_alone_reads_pressed_and_released) {
    struct test_child child;
    SPAWN(win32_keys_reads_print_screen, &child);
    check_child(&child);
}

// Both Shifts held, the right one's down marked as down before, as Windows marks it, since both are VK_SHIFT: both
// pressed. Then the left one up with no message, as Windows loses it: released once the thread's keyboard state says
// it is up, the right one still down until its own release.

static key_description shifts_read[3][2];

static int body_losing_a_shift(void *) {
    platform_api->test_step();
    set_keys_down((const BYTE[]){VK_SHIFT, VK_LSHIFT, VK_RSHIFT}, 3);
    send_down(scancode_left_shift, false);
    send_down(scancode_right_shift, true); // marked as down before: VK_SHIFT, both Shifts' virtual key, was
    platform_api->test_step();
    describe(shifts_read[0][0], sizeof shifts_read[0][0], COG_KEY_LEFT_SHIFT);
    describe(shifts_read[0][1], sizeof shifts_read[0][1], COG_KEY_RIGHT_SHIFT);
    set_keys_down((const BYTE[]){VK_SHIFT, VK_RSHIFT}, 2);
    platform_api->test_step();
    describe(shifts_read[1][0], sizeof shifts_read[1][0], COG_KEY_LEFT_SHIFT);
    describe(shifts_read[1][1], sizeof shifts_read[1][1], COG_KEY_RIGHT_SHIFT);
    set_keys_down(nullptr, 0);
    send_up(scancode_right_shift);
    platform_api->test_step();
    describe(shifts_read[2][0], sizeof shifts_read[2][0], COG_KEY_LEFT_SHIFT);
    describe(shifts_read[2][1], sizeof shifts_read[2][1], COG_KEY_RIGHT_SHIFT);
    return 0;
}

TEST_CHILD(win32_keys_loses_a_shift) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_losing_a_shift));
    CHECK_EQ_STR("down pressed", shifts_read[0][0]);
    CHECK_EQ_STR("down pressed", shifts_read[0][1]);
    CHECK_EQ_STR("released", shifts_read[1][0]);
    CHECK_EQ_STR("down", shifts_read[1][1]);
    CHECK_EQ_STR("", shifts_read[2][0]);
    CHECK_EQ_STR("released", shifts_read[2][1]);
}

TEST(a_shift_whose_release_windows_lost_while_both_were_held_reads_released_once_the_keyboard_state_has_it_up) {
    struct test_child child;
    SPAWN(win32_keys_loses_a_shift, &child);
    check_child(&child);
}

// Alt pressed and released alone, then a letter, as Windows sends them to the window: both keys read. Windows opens the
// window menu, and makes Alt+F4 the close command, only for the active window, so the SendInput test below checks
// those.

static key_description alt_read[2];

// Sends the window a key's WM_SYSKEYDOWN or WM_SYSKEYUP, with Alt held in the thread's keyboard state where alt.
static void send_system_key(uint32_t packed_scancode, bool alt, bool up) {
    set_keys_down((const BYTE[]){VK_MENU, VK_LMENU}, alt ? 2 : 0);
    SendMessageW(cog_window(), up ? WM_SYSKEYUP : WM_SYSKEYDOWN, virtual_key_of(packed_scancode),
                 make_key_lparam(packed_scancode, alt, up, up));
}

static int body_pressing_alt_alone(void *) {
    platform_api->test_step();
    send_system_key(scancode_left_alt, true, false);
    send_system_key(scancode_left_alt, false, true);
    send_down(scancode_a, false);
    send_up(scancode_a);
    platform_api->test_step();
    describe(alt_read[0], sizeof alt_read[0], COG_KEY_LEFT_ALT);
    describe(alt_read[1], sizeof alt_read[1], COG_KEY_A);
    return 0;
}

TEST_CHILD(win32_keys_presses_alt_alone) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_pressing_alt_alone));
    CHECK_EQ_STR("pressed released", alt_read[0]);
    CHECK_EQ_STR("pressed released", alt_read[1]);
}

TEST(alt_pressed_and_released_alone_then_a_letter_reads_both_keys) {
    struct test_child child;
    SPAWN(win32_keys_presses_alt_alone, &child);
    check_child(&child);
}

// A focus loss, as WM_ACTIVATE tells it after a gain, releases every key still down.

static key_description before_blur[2], after_blur[2];

static int body_blurring(void *) {
    SendMessageW(cog_window(), WM_ACTIVATE, WA_ACTIVE, 0);
    platform_api->test_step();
    send_down(scancode_a, false);
    send_down(scancode_right_ctrl, false);
    platform_api->test_step();
    describe(before_blur[0], sizeof before_blur[0], COG_KEY_A);
    describe(before_blur[1], sizeof before_blur[1], COG_KEY_RIGHT_CTRL);
    SendMessageW(cog_window(), WM_ACTIVATE, WA_INACTIVE, 0);
    platform_api->test_step();
    describe(after_blur[0], sizeof after_blur[0], COG_KEY_A);
    describe(after_blur[1], sizeof after_blur[1], COG_KEY_RIGHT_CTRL);
    return 0;
}

TEST_CHILD(win32_keys_blurs) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_blurring));
    CHECK_EQ_STR("down pressed", before_blur[0]);
    CHECK_EQ_STR("down pressed", before_blur[1]);
    CHECK_EQ_STR("released", after_blur[0]);
    CHECK_EQ_STR("released", after_blur[1]);
}

TEST(a_focus_loss_releases_every_key_still_down) {
    struct test_child child;
    SPAWN(win32_keys_blurs, &child);
    check_child(&child);
}

// The window's layout's labels, read as the window opens and again at WM_INPUTLANGCHANGE.

// A key's label now, kept.
static void copy_label(char out[16], cog_key key) {
    snprintf(out, 16, "%s", platform_api->key_get_label(key));
}

static char current[COG_KEY_COUNT][16], recorded_q[16], reread_q[16];
static cog_key_label layout_labels[COG_KEY_COUNT];

static int body_reading_labels(void *) {
    platform_api->test_step();
    for (int key = 0; key < COG_KEY_COUNT; key++) copy_label(current[key], (cog_key)key);
    cog_windows_read_layout_labels(GetKeyboardLayout(0), layout_labels);
    cog_key_label labels[COG_KEY_COUNT] = {};
    strcpy(labels[COG_KEY_Q], "Ж");
    cog_input_labels(labels);
    platform_api->test_step();
    copy_label(recorded_q, COG_KEY_Q);
    SendMessageW(cog_window(), WM_INPUTLANGCHANGE, 0, (LPARAM)GetKeyboardLayout(0));
    platform_api->test_step();
    copy_label(reread_q, COG_KEY_Q);
    return 0;
}

TEST_CHILD(win32_keys_reads_labels) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_labels));
    for (int key = COG_KEY_A; key <= COG_KEY_9; key++) {
        CHECK(current[key][0]);
        if (layout_labels[key][0]) CHECK_EQ_STR(layout_labels[key], current[key]);
    }
    CHECK_EQ_STR("F1", current[COG_KEY_F1]);
    CHECK_EQ_STR("Enter", current[COG_KEY_ENTER]);
    CHECK_EQ_STR("Space", current[COG_KEY_SPACE]);
    CHECK_EQ_STR("Left Shift", current[COG_KEY_LEFT_SHIFT]);
    CHECK_EQ_STR("Keypad 1", current[COG_KEY_KP_1]);
    CHECK_EQ_STR("Ж", recorded_q);
    CHECK_EQ_STR(current[COG_KEY_Q], reread_q);
}

TEST(the_windows_layout_labels_its_letters_and_digits_as_it_opens_and_again_from_the_update_after_wm_inputlangchange) {
    struct test_child child;
    SPAWN(win32_keys_reads_labels, &child);
    check_child(&child);
}

// Text: WM_CHAR's characters while text input is on, and the window's IME context only then.

// Text input asked through the update, then the step that applies it.
static void turn_text_input(bool enabled) {
    ask = enabled;
    platform_api->test_step();
    platform_api->test_step();
}

// The text the last update read.
static void copy_text(char out[64]) {
    snprintf(out, 64, "%s", text_input_api->get_text_input());
}

// Whether the window has an IME context.
static bool has_ime_context(void) {
    HIMC context = ImmGetContext(cog_window());
    if (context) ImmReleaseContext(cog_window(), context);
    return context;
}

// Sends the window each UTF-16 code unit of text as a message of its own, as TranslateMessage posts them.
static void send_characters(UINT message, const wchar_t *text) {
    for (; *text; text++) SendMessageW(cog_window(), message, *text, 1);
}

// Asked from the update, applied at the next frame: no context before, one while on, none once off.

static bool contexts[6];

static int body_asking_for_text_input(void *) {
    platform_api->test_step();
    contexts[0] = has_ime_context();
    ask = true;
    platform_api->test_step();
    contexts[1] = has_ime_context();
    platform_api->test_step();
    contexts[2] = has_ime_context();
    ask = false;
    platform_api->test_step();
    contexts[3] = has_ime_context();
    platform_api->test_step();
    contexts[4] = has_ime_context();
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    platform_api->test_step();
    contexts[5] = has_ime_context();
    return 0;
}

TEST_CHILD(win32_text_asks_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_asking_for_text_input));
    if (core_api->job_get_worker_count()) CHECK(asked_on_thread != 0);
    CHECK(!contexts[0]);
    CHECK(!contexts[1]);
    CHECK(contexts[2]);
    CHECK(contexts[3]);
    CHECK(!contexts[4]);
    CHECK(!contexts[5]);
}

TEST(text_input_asked_from_the_update_applies_at_the_next_frame_the_window_having_an_ime_context_only_while_it_is_on) {
    if (!GetSystemMetrics(SM_IMMENABLED)) SKIP("IMM32 is not enabled on this system, so no window has an IME context");
    struct test_child child;
    SPAWN(win32_text_asks_from_the_update, &child);
    check_child(&child);
}

// WM_CHAR's characters, a pair of surrogates joined, in order across messages and gone at the update after; controls, a
// surrogate alone, WM_SYSCHAR and WM_DEADCHAR typing nothing; the IME's WM_IME_CHAR typing through WM_CHAR; and nothing
// while text input is off.

static char typed[7][64];

static int body_typing(void *) {
    platform_api->test_step();
    send_characters(WM_CHAR, L"off");
    platform_api->test_step();
    copy_text(typed[0]);
    turn_text_input(true);
    send_characters(WM_CHAR, L"héllo 日本 \xD83D\xDE00");
    platform_api->test_step();
    copy_text(typed[1]);
    send_characters(WM_CHAR, L"a");
    send_characters(WM_DEADCHAR, L"'");
    send_characters(WM_CHAR, L"é");
    send_characters(WM_SYSCHAR, L"x");
    send_characters(WM_CHAR, L"\r\b\t\x1B\x01\x7F");      // Enter, Backspace, Tab, Escape, Ctrl+A, Ctrl+Backspace
    send_characters(WM_CHAR, L"\xDE00" L"b" L"\xD83D" L"c"); // a low surrogate alone, a high one followed by no low one
    platform_api->test_step();
    copy_text(typed[2]);
    platform_api->test_step();
    copy_text(typed[3]);
    send_characters(WM_CHAR, L"\xD83D");
    platform_api->test_step();
    copy_text(typed[4]);
    // The kind it has, asked again, changes nothing: the surrogate still waits for its other half.
    turn_text_input(true);
    send_characters(WM_CHAR, L"\xDE00");
    send_characters(WM_IME_CHAR, L"漢");
    platform_api->test_step();
    copy_text(typed[5]);
    turn_text_input(false);
    send_characters(WM_CHAR, L"off");
    send_characters(WM_IME_CHAR, L"漢");
    platform_api->test_step();
    copy_text(typed[6]);
    return 0;
}

TEST_CHILD(win32_text_types) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_typing));
    CHECK_EQ_STR("", typed[0]);
    CHECK_EQ_STR("héllo 日本 😀", typed[1]);
    CHECK_EQ_STR("aébc", typed[2]);
    CHECK_EQ_STR("", typed[3]);
    CHECK_EQ_STR("", typed[4]);
    CHECK_EQ_STR("😀漢", typed[5]);
    CHECK_EQ_STR("", typed[6]);
}

TEST(wm_char_types_its_characters_surrogates_joined_and_controls_dropped_only_while_text_input_is_on) {
    struct test_child child;
    SPAWN(win32_text_types, &child);
    check_child(&child);
}

// Keys while text input is on: a key the IME takes, VK_PROCESSKEY, withheld, so the Enter that commits a composition
// is neither pressed nor listed, nor is its release, the key never having gone down; a control key and Ctrl+A read as
// keys, their characters typing nothing; and a character SendInput sends as Unicode, VK_PACKET, its scancode bits the
// character's, read as no key.

enum {
    scancode_enter = 0x1C,
    scancode_backspace = 0x0E,
    scancode_tab = 0x0F,
    scancode_escape = 0x01,
    scancode_left_ctrl = 0x1D,
};

static const struct {
    cog_key key;
    uint32_t packed_scancode;
    wchar_t typed;
} control_keys[] = {
    {COG_KEY_ENTER, scancode_enter, L'\r'},  {COG_KEY_BACKSPACE, scancode_backspace, L'\b'},
    {COG_KEY_TAB, scancode_tab, L'\t'},      {COG_KEY_ESCAPE, scancode_escape, 0x1B},
};

constexpr size_t control_key_count = sizeof control_keys / sizeof *control_keys;

static key_description processed_key, controls_read[control_key_count], ctrl_a_read[2], packet_key;
static uint32_t processed_key_events;
static char typed_with_keys[3][64];

// The key events the last update listed.
static uint32_t count_key_events(void) {
    uint32_t count, keys = 0;
    const cog_input_event *events = platform_api->get_input_events(&count);
    for (uint32_t i = 0; i < count; i++)
        keys += events[i].kind == COG_INPUT_KEY_PRESS || events[i].kind == COG_INPUT_KEY_REPEAT ||
                events[i].kind == COG_INPUT_KEY_RELEASE || events[i].kind == COG_INPUT_KEY_CANCEL;
    return keys;
}

static int body_reading_keys_with_text_input(void *) {
    turn_text_input(true);
    SendMessageW(cog_window(), WM_KEYDOWN, VK_PROCESSKEY, make_key_lparam(scancode_enter, false, false, false));
    SendMessageW(cog_window(), WM_KEYDOWN, VK_PROCESSKEY, make_key_lparam(scancode_enter, false, true, false));
    send_characters(WM_CHAR, L"a");
    send_up(scancode_enter);
    platform_api->test_step();
    describe(processed_key, sizeof processed_key, COG_KEY_ENTER);
    processed_key_events = count_key_events();
    copy_text(typed_with_keys[0]);
    for (size_t i = 0; i < control_key_count; i++) {
        send_down(control_keys[i].packed_scancode, false);
        SendMessageW(cog_window(), WM_CHAR, control_keys[i].typed, 1);
        send_up(control_keys[i].packed_scancode);
    }
    send_down(scancode_left_ctrl, false);
    send_down(scancode_a, false);
    send_characters(WM_CHAR, L"\x01");
    send_up(scancode_a);
    send_up(scancode_left_ctrl);
    platform_api->test_step();
    for (size_t i = 0; i < control_key_count; i++)
        describe(controls_read[i], sizeof controls_read[i], control_keys[i].key);
    describe(ctrl_a_read[0], sizeof ctrl_a_read[0], COG_KEY_LEFT_CTRL);
    describe(ctrl_a_read[1], sizeof ctrl_a_read[1], COG_KEY_A);
    copy_text(typed_with_keys[1]);
    // A space sent as Unicode: its scancode bits, 0x20, are D's.
    SendMessageW(cog_window(), WM_KEYDOWN, VK_PACKET, make_key_lparam(0x20, false, false, false));
    send_characters(WM_CHAR, L" ");
    SendMessageW(cog_window(), WM_KEYUP, VK_PACKET, make_key_lparam(0x20, false, true, true));
    platform_api->test_step();
    describe(packet_key, sizeof packet_key, COG_KEY_D);
    copy_text(typed_with_keys[2]);
    return 0;
}

TEST_CHILD(win32_text_reads_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(body_reading_keys_with_text_input));
    CHECK_EQ_STR("", processed_key);
    CHECK_EQ_INT(0, processed_key_events);
    CHECK_EQ_STR("a", typed_with_keys[0]);
    for (size_t i = 0; i < control_key_count; i++) CHECK_EQ_STR("pressed released", controls_read[i]);
    CHECK_EQ_STR("pressed released", ctrl_a_read[0]);
    CHECK_EQ_STR("pressed released", ctrl_a_read[1]);
    CHECK_EQ_STR("", typed_with_keys[1]);
    CHECK_EQ_STR("", packet_key);
    CHECK_EQ_STR(" ", typed_with_keys[2]);
}

TEST(with_text_input_on_keys_the_ime_takes_are_withheld_control_keys_still_read_as_keys_and_a_unicode_packet_as_none) {
    struct test_child child;
    SPAWN(win32_text_reads_keys, &child);
    check_child(&child);
}

// The IME's composition, through the input context's calls replaced: what the test's IME holds is read as
// WM_IME_COMPOSITION names it, its commit told completed, and its candidates placed.

static struct {
    const wchar_t *result, *composition;
    const BYTE *attributes;
    uint32_t attribute_count;
    int32_t caret;               // in UTF-16 units
    uint32_t completions;        // the times it was told to complete
    bool had_context_completing; // the window still had its context as it was told
    uint32_t placements;         // the times its candidates were placed
    CANDIDATEFORM placed;        // where, last
} ime;

static int32_t read_ime(void *, uint32_t index, void *buffer, uint32_t size) {
    const void *data;
    uint32_t bytes;
    switch (index) {
    case GCS_RESULTSTR:
        data = ime.result;
        bytes = ime.result ? (uint32_t)(wcslen(ime.result) * sizeof(wchar_t)) : 0;
        break;
    case GCS_COMPSTR:
        data = ime.composition;
        bytes = ime.composition ? (uint32_t)(wcslen(ime.composition) * sizeof(wchar_t)) : 0;
        break;
    case GCS_COMPATTR:
        data = ime.attributes;
        bytes = ime.attribute_count;
        break;
    case GCS_CURSORPOS:
        return ime.caret;
    default:
        return IMM_ERROR_GENERAL;
    }
    if (!size) return (int32_t)bytes;
    if (size > bytes) size = bytes;
    if (size) memcpy(buffer, data, size);
    return (int32_t)size;
}

// As an IME completing its composition: commits it through WM_IME_COMPOSITION, then ends it.
static void complete_ime(void *hwnd) {
    ime.completions++;
    ime.had_context_completing = has_ime_context();
    ime.result = ime.composition;
    ime.composition = nullptr;
    SendMessageW(hwnd, WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    SendMessageW(hwnd, WM_IME_ENDCOMPOSITION, 0, 0);
    ime.result = nullptr;
}

static void place_ime_candidates(void *, const void *form) {
    ime.placements++;
    ime.placed = *(const CANDIDATEFORM *)form;
}

// The IME's composition, as it has it now, of flags, a WM_IME_COMPOSITION's GCS_ bits.
static void send_composition(const wchar_t *result, const wchar_t *composition, const BYTE *attributes,
                             uint32_t attribute_count, int32_t caret, LPARAM flags) {
    ime.result = result;
    ime.composition = composition;
    ime.attributes = attributes;
    ime.attribute_count = attribute_count;
    ime.caret = caret;
    SendMessageW(cog_window(), WM_IME_COMPOSITION, 0, flags);
}

typedef char text_events[160];

// The last update's typed text and composition events in order, then its composition as read, as words.
static void describe_text_events(text_events words) {
    size_t at = 0;
    words[0] = 0;
    uint32_t count;
    const cog_input_event *events = platform_api->get_input_events(&count);
    for (uint32_t i = 0; i < count && at < sizeof(text_events); i++) {
        const cog_input_event *event = &events[i];
        if (event->kind == COG_INPUT_TEXT)
            at += (size_t)snprintf(words + at, sizeof(text_events) - at, "text %s; ", event->text);
        else if (event->kind == COG_INPUT_COMPOSITION)
            at += (size_t)snprintf(words + at, sizeof(text_events) - at, "composition '%s' %u-%u; ", event->text,
                                   event->selection_start, event->selection_end);
    }
    cog_text_composition composition = text_input_api->get_text_composition();
    if (at < sizeof(text_events))
        snprintf(words + at, sizeof(text_events) - at, "now '%s' %u-%u", composition.text,
                 composition.selection_start, composition.selection_end);
}

// Each composition message gives the composition whole: its caret where no clause is a target, clamped and moved off
// a surrogate pair's second half, else the target clause as its range, in UTF-8 bytes; a result typed first, then the
// composition after it; a message without a composition, and WM_IME_ENDCOMPOSITION, end it. A result is typed once,
// never again through WM_CHAR.

static text_events composed[6];
static char typed_after_result[64];

static int body_composing(void *) {
    constexpr LPARAM composition_flags = GCS_COMPSTR | GCS_COMPATTR | GCS_CURSORPOS;
    turn_text_input(true);
    send_composition(nullptr, L"かんじ", nullptr, 0, 2, composition_flags);
    platform_api->test_step();
    describe_text_events(composed[0]);
    static const BYTE converting[] = {ATTR_CONVERTED, ATTR_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED,
                                      ATTR_CONVERTED};
    send_composition(nullptr, L"漢字\xD83D\xDE00を", converting, 5, 0, composition_flags);
    send_composition(nullptr, L"漢字\xD83D\xDE00", nullptr, 0, 3, composition_flags);
    send_composition(nullptr, L"漢字", nullptr, 0, 99, composition_flags);
    platform_api->test_step();
    describe_text_events(composed[1]);
    send_composition(L"한", L"그", nullptr, 0, 1, GCS_RESULTSTR | composition_flags);
    platform_api->test_step();
    describe_text_events(composed[2]);
    platform_api->test_step();
    copy_text(typed_after_result);
    send_composition(L"漢字", nullptr, nullptr, 0, 0, GCS_RESULTSTR);
    platform_api->test_step();
    describe_text_events(composed[3]);
    send_composition(nullptr, L"あ", nullptr, 0, 1, composition_flags);
    SendMessageW(cog_window(), WM_IME_ENDCOMPOSITION, 0, 0);
    platform_api->test_step();
    describe_text_events(composed[4]);
    send_composition(nullptr, L"あ", nullptr, 0, 1, composition_flags);
    send_composition(nullptr, nullptr, nullptr, 0, 0, 0);
    platform_api->test_step();
    describe_text_events(composed[5]);
    return 0;
}

TEST_CHILD(win32_ime_composes) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_imm.read = read_ime;
    CHECK_EQ_INT(0, run_windowed(body_composing));
    CHECK_EQ_STR("composition 'かんじ' 6-6; now 'かんじ' 6-6", composed[0]);
    CHECK_EQ_STR("composition '漢字😀を' 6-10; composition '漢字😀' 6-6; composition '漢字' 6-6; now '漢字' 6-6",
                 composed[1]);
    CHECK_EQ_STR("text 한; composition '그' 3-3; now '그' 3-3", composed[2]);
    CHECK_EQ_STR("", typed_after_result);
    CHECK_EQ_STR("text 漢字; composition '' 0-0; now '' 0-0", composed[3]);
    CHECK_EQ_STR("composition 'あ' 3-3; composition '' 0-0; now '' 0-0", composed[4]);
    CHECK_EQ_STR("composition 'あ' 3-3; composition '' 0-0; now '' 0-0", composed[5]);
}

TEST(a_composition_message_gives_the_composition_and_its_range_and_one_with_a_result_types_the_result_first_once) {
    struct test_child child;
    SPAWN(win32_ime_composes, &child);
    check_child(&child);
}

// Turning text input off has the IME complete its composition while the window still has its context: its text typed,
// once, and the composition ended. Off already, nothing is completed.

static text_events completed;
static char typed_after_completing[64];
static uint32_t completions_while_off;

static int body_completing(void *) {
    turn_text_input(true);
    send_composition(nullptr, L"한", nullptr, 0, 1, GCS_COMPSTR | GCS_CURSORPOS);
    platform_api->test_step();
    // Applied as the next step begins, before its update.
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    platform_api->test_step();
    describe_text_events(completed);
    platform_api->test_step();
    copy_text(typed_after_completing);
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    platform_api->test_step();
    completions_while_off = ime.completions;
    return 0;
}

TEST_CHILD(win32_ime_completes) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_imm.read = read_ime;
    cog_windows_imm.complete = complete_ime;
    CHECK_EQ_INT(0, run_windowed(body_completing));
    CHECK_EQ_INT(1, ime.completions);
    if (GetSystemMetrics(SM_IMMENABLED)) CHECK(ime.had_context_completing);
    CHECK_EQ_STR("text 한; composition '' 0-0; now '' 0-0", completed);
    CHECK_EQ_STR("", typed_after_completing);
    CHECK_EQ_INT(1, completions_while_off);
}

TEST(turning_text_input_off_has_the_ime_commit_its_composition_typed_once) {
    struct test_child child;
    SPAWN(win32_ime_completes, &child);
    check_child(&child);
}

// The candidate area places the candidates while text input is on, as it changes and as text input turns on: the caret
// their point and the line the area they leave uncovered, in client pixels. Off, nothing is placed.

static uint32_t placements[5];
static CANDIDATEFORM placed[2];

static int body_placing_candidates(void *) {
    text_input_api->set_text_input_area((cog_rect){10, 20, 200, 30}, 40);
    platform_api->test_step();
    placements[0] = ime.placements;
    turn_text_input(true);
    placements[1] = ime.placements;
    placed[0] = ime.placed;
    text_input_api->set_text_input_area((cog_rect){12.4f, 60, 100, 24}, 7.4f);
    platform_api->test_step();
    placements[2] = ime.placements;
    placed[1] = ime.placed;
    text_input_api->set_text_input_area((cog_rect){12.4f, 60, 100, 24}, 7.4f);
    platform_api->test_step();
    placements[3] = ime.placements;
    turn_text_input(false);
    text_input_api->set_text_input_area((cog_rect){0, 0, 50, 10}, 0);
    platform_api->test_step();
    placements[4] = ime.placements;
    return 0;
}

static void check_placed(const CANDIDATEFORM *form, LONG x, LONG y, RECT area) {
    CHECK_EQ_INT(0, form->dwIndex);
    CHECK_EQ_INT(CFS_EXCLUDE, form->dwStyle);
    CHECK_EQ_INT(x, form->ptCurrentPos.x);
    CHECK_EQ_INT(y, form->ptCurrentPos.y);
    CHECK_EQ_INT(area.left, form->rcArea.left);
    CHECK_EQ_INT(area.top, form->rcArea.top);
    CHECK_EQ_INT(area.right, form->rcArea.right);
    CHECK_EQ_INT(area.bottom, form->rcArea.bottom);
}

TEST_CHILD(win32_ime_places_candidates) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_imm.place_candidates = place_ime_candidates;
    CHECK_EQ_INT(0, run_windowed(body_placing_candidates));
    CHECK_EQ_INT(0, placements[0]);
    CHECK_EQ_INT(1, placements[1]);
    check_placed(&placed[0], 50, 20, (RECT){10, 20, 210, 50});
    CHECK_EQ_INT(2, placements[2]);
    check_placed(&placed[1], 20, 60, (RECT){12, 60, 112, 84});
    CHECK_EQ_INT(2, placements[3]);
    CHECK_EQ_INT(2, placements[4]);
}

TEST(the_candidate_area_places_the_candidates_beside_the_caret_while_text_input_is_on) {
    struct test_child child;
    SPAWN(win32_ime_places_candidates, &child);
    check_child(&child);
}

// SendInput, into the desktop session: only on CI's runner, with the test's window in the foreground.

#define SKIP_UNLESS_ON_CI(what)                                                                                        \
    do {                                                                                                               \
        if (!on_github_actions()) SKIP("%s, which only CI's disposable runner may", (what));                         \
    } while (0)

static const char foreground_refused[] = "Windows refuses the foreground to this process, so SendInput cannot reach it";

// The refusal the child printed and the window it found in the foreground, without the last line's end; NULL where
// the child took the foreground.
static const char *refusal_in(struct test_child *child, int *length) {
    const char *refusal = strstr(child->output, foreground_refused);
    if (!refusal) return nullptr;
    *length = (int)strlen(refusal);
    if (*length && refusal[*length - 1] == '\n') --*length;
    return refusal;
}

// Spawns the child and skips where it could not take the foreground, saying which window has it, or where another
// window took it mid-test, saying which.
#define SPAWN_IN_FOREGROUND(name, child)                                                                               \
    do {                                                                                                               \
        SPAWN(name, child);                                                                                            \
        int refusal_length_;                                                                                           \
        const char *refusal_ = refusal_in(child, &refusal_length_);                                                    \
        if ((child)->exit_code == 0 && refusal_) SKIP("%.*s", refusal_length_, refusal_);                              \
        SKIP_WHERE_STOLEN(child);                                                                                      \
    } while (0)

// Brings the test's window to the foreground, stepping with no limit until its update reads the focus, which the
// activation brings in its own time, for as long as the window keeps the foreground. False, printing why and which
// window has the foreground, where Windows refuses it or another window takes it first.
static bool take_foreground(void) {
    ask_foreground(cog_window());
    while (!platform_api->has_window_focus() && GetForegroundWindow() == cog_window() && platform_api->test_step()) {}
    if (GetForegroundWindow() == cog_window() && platform_api->has_window_focus()) return true;
    printf("%s\n", foreground_refused);
    print_window("  the foreground window", GetForegroundWindow());
    return false;
}

// Whether another window has taken the foreground from the test's window since take_foreground gave it.
static bool stolen;

// Whether the test's window keeps the foreground, which the keys go to: false once another window has taken it,
// printing foreground_stolen and that window the first time, so the test skips saying what took it.
static bool keeps_foreground(void) {
    if (stolen) return false;
    if (GetForegroundWindow() == cog_window()) return true;
    stolen = true;
    print_window(foreground_stolen, GetForegroundWindow());
    return false;
}

// Sends the key of packed_scancode down or up by its scancode, as the keyboard does.
static void input_scancode(uint32_t packed_scancode, bool up) {
    INPUT input = {.type = INPUT_KEYBOARD};
    input.ki.wScan = (WORD)(packed_scancode % scancode_count);
    input.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (is_extended(packed_scancode)) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (up) input.ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(1, &input, sizeof input);
}

// Sends the key of packed_scancode down, then up.
static void tap_scancode(uint32_t packed_scancode) {
    input_scancode(packed_scancode, false);
    input_scancode(packed_scancode, true);
}

// SendInput's keys reach the window's queue in their own time, though in the order sent, so a test does not read them
// at the next step: it steps, with no limit, until the key it waits for has read what it expects, gathering what
// every key read and the text typed over those steps. A read sent before another has arrived once the later one has.

// The reads a key can show at an update besides being down, as describe words them.
enum key_read { key_pressed, key_released, key_repeated, key_read_count };

// Whether key shows read, through platform's api.
static bool read_key(enum key_read read, cog_key key) {
    return read == key_pressed ? platform_api->is_key_pressed(key)
           : read == key_released ? platform_api->is_key_released(key)
                                  : platform_api->is_key_repeated(key);
}

// What the updates since forget_reads read: each key's reads at any of them, and the text typed over them all.
static struct {
    bool seen[COG_KEY_COUNT][key_read_count];
    char text[64];
} reads;

static void forget_reads(void) {
    reads = (typeof(reads)){};
}

// Steps, adding what the update read to reads: false where the engine quit.
static bool step_gathering_reads(void) {
    if (!platform_api->test_step()) return false;
    for (int key = 0; key < COG_KEY_COUNT; key++)
        for (int read = 0; read < key_read_count; read++) reads.seen[key][read] |= read_key((enum key_read)read, key);
    size_t length = strlen(reads.text);
    snprintf(reads.text + length, sizeof reads.text - length, "%s", text_input_api->get_text_input());
    return true;
}

// Steps until key has read read since forget_reads, for as long as the test's window keeps the foreground, which the
// keys go to. False where it left first, or where the engine quit, printing why.
static bool step_until_read(cog_key key, enum key_read read) {
    while (!reads.seen[key][read] && keeps_foreground() && step_gathering_reads()) {}
    if (reads.seen[key][read]) return true;
    if (stolen) return false;
    char lead[128];
    snprintf(lead, sizeof lead, "%s never read %s; the foreground window", platform_api->key_get_label(key),
             read == key_pressed ? "pressed" : read == key_released ? "released" : "repeated");
    print_window(lead, GetForegroundWindow());
    return false;
}

// As describe, over the updates since forget_reads: down where the key is down now, and each read any of them showed.
static void describe_reads(char *words, size_t size, cog_key key) {
    describe_state(words, size, platform_api->is_key_down(key), reads.seen[key][key_pressed], reads.seen[key][key_released],
                   reads.seen[key][key_repeated]);
}

// Sends an unassigned virtual key down and up, which no window reads, so a Windows key released after it opens no
// Start menu.
static void input_unassigned_key(void) {
    INPUT inputs[2] = {{.type = INPUT_KEYBOARD, .ki = {.wVk = 0xE8}},
                       {.type = INPUT_KEYBOARD, .ki = {.wVk = 0xE8, .dwFlags = KEYEVENTF_KEYUP}}};
    SendInput(2, inputs, sizeof *inputs);
}

static bool is_toggle(cog_key key) {
    return key == COG_KEY_CAPS_LOCK || key == COG_KEY_NUM_LOCK || key == COG_KEY_SCROLL_LOCK;
}

// Each key's US-position scancode sent down, then up: pressed and down, then released. Pause, which the keyboard
// sends as E1 1D 45, has no scancode KEYEVENTF_SCANCODE can send. Print Screen is left to the window's messages above:
// sent into the session, it opens Windows' screen capture, a shell surface over every window that takes the foreground
// and keeps it, from a moment later until something dismisses it, so no test after it would reach its window. The
// toggles are sent twice, leaving them as they were.

static key_description input_down[COG_KEY_COUNT], input_up[COG_KEY_COUNT];
static bool input_key[COG_KEY_COUNT];
static bool refused;

static int body_inputting_each_key(void *) {
    platform_api->test_step();
    if (!take_foreground()) {
        refused = true;
        return 0;
    }
    for (uint32_t packed_scancode = 0; packed_scancode < 2 * scancode_count; packed_scancode++) {
        cog_key key = cog_windows_key_of_scancode(packed_scancode % scancode_count, is_extended(packed_scancode));
        if (key == COG_KEY_UNKNOWN || key == COG_KEY_PAUSE || key == COG_KEY_PRINT_SCREEN || input_key[key]) continue;
        input_key[key] = true;
        forget_reads();
        input_scancode(packed_scancode, false);
        if (!step_until_read(key, key_pressed)) return 2;
        describe_reads(input_down[key], sizeof input_down[key], key);
        if (key == COG_KEY_LEFT_SUPER || key == COG_KEY_RIGHT_SUPER) input_unassigned_key();
        forget_reads();
        input_scancode(packed_scancode, true);
        if (!step_until_read(key, key_released)) return 2;
        describe_reads(input_up[key], sizeof input_up[key], key);
        if (is_toggle(key)) {
            forget_reads();
            tap_scancode(packed_scancode);
            if (!step_until_read(key, key_released)) return 2;
        }
    }
    return 0;
}

TEST_CHILD(win32_keys_inputs_each_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    int code = run_windowed(body_inputting_each_key);
    if (refused || stolen) return;
    CHECK_EQ_INT(0, code);
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        if (!input_key[key]) continue;
        if (strcmp("down pressed", input_down[key]) != 0)
            printf("%s down: %s\n", platform_api->key_get_label(key), input_down[key]);
        CHECK_EQ_STR("down pressed", input_down[key]);
        CHECK_EQ_STR("released", input_up[key]);
    }
    CHECK(input_key[COG_KEY_RIGHT_CTRL] && input_key[COG_KEY_RIGHT_ALT] && input_key[COG_KEY_UP]);
    CHECK(input_key[COG_KEY_INSERT] && input_key[COG_KEY_PAGE_DOWN] && input_key[COG_KEY_KP_ENTER]);
    CHECK(input_key[COG_KEY_KP_DIVIDE] && input_key[COG_KEY_NUM_LOCK]);
}

TEST(sendinput_of_each_keys_us_position_scancode_reads_it_pressed_and_down_and_after_its_key_up_released) {
    SKIP_UNLESS_ON_CI("sends key events into the desktop session");
    struct test_child child;
    SPAWN_IN_FOREGROUND(win32_keys_inputs_each_key, &child);
    check_child(&child);
}

// A tap, and repeated downs with no up between them; Alt alone then a letter, with no window menu, and Alt+F4 still the
// close; and a focus moved to another window of the test's own, releasing a key still down.

static key_description tap_read, repeats_read, alt_then_letter[2], key_held_at_blur;
static bool menu_after_alt;
static uint32_t closes;

static void count_close(void *) {
    closes++;
}

static int body_inputting_taps_repeats_alt_and_blur(void *) {
    platform_api->test_step();
    if (!take_foreground()) {
        refused = true;
        return 0;
    }
    forget_reads();
    tap_scancode(scancode_a);
    if (!step_until_read(COG_KEY_A, key_released)) return 2;
    describe_reads(tap_read, sizeof tap_read, COG_KEY_A);
    forget_reads();
    input_scancode(scancode_a, false);
    input_scancode(scancode_a, false);
    input_scancode(scancode_a, false);
    if (!step_until_read(COG_KEY_A, key_repeated)) return 2;
    describe_reads(repeats_read, sizeof repeats_read, COG_KEY_A);
    forget_reads();
    input_scancode(scancode_a, true);
    if (!step_until_read(COG_KEY_A, key_released)) return 2;

    forget_reads();
    tap_scancode(scancode_left_alt);
    if (!step_until_read(COG_KEY_LEFT_ALT, key_released)) return 2;
    describe_reads(alt_then_letter[0], sizeof alt_then_letter[0], COG_KEY_LEFT_ALT);
    forget_reads();
    tap_scancode(scancode_a);
    if (!step_until_read(COG_KEY_A, key_released)) return 2;
    describe_reads(alt_then_letter[1], sizeof alt_then_letter[1], COG_KEY_A);
    GUITHREADINFO thread = {.cbSize = sizeof thread};
    GetGUIThreadInfo(GetCurrentThreadId(), &thread);
    menu_after_alt = thread.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE | GUI_POPUPMENUMODE);
    // Alt+F4 closes whichever window has the foreground, or on the desktop opens the shell's shut-down dialog, so it is
    // sent only while the test's window has it.
    if (!keeps_foreground()) return 2;
    input_scancode(scancode_left_alt, false);
    input_scancode(scancode_f4, false);
    input_scancode(scancode_f4, true);
    input_scancode(scancode_left_alt, true);
    // The close reaches the window in its own time, so this steps with no limit while the window keeps the foreground,
    // which Alt+F4 goes to.
    while (!closes && keeps_foreground() && platform_api->test_step()) {}
    if (stolen) return 2;

    HINSTANCE instance = GetModuleHandleW(nullptr);
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW), .lpfnWndProc = DefWindowProcW,
                                    .hInstance = instance, .lpszClassName = L"cog keys test's own"});
    HWND own = CreateWindowExW(0, L"cog keys test's own", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr,
                               instance, nullptr);
    ShowWindow(own, SW_SHOWNOACTIVATE);
    forget_reads();
    input_scancode(scancode_a, false);
    if (!step_until_read(COG_KEY_A, key_pressed)) return 2;
    // The focus loss reaches the window in its own time, so this steps with no limit while the test's own window has
    // the foreground, which Windows gives it at once or not at all.
    SetForegroundWindow(own);
    while (platform_api->has_window_focus() && GetForegroundWindow() == own && platform_api->test_step()) {}
    if (platform_api->has_window_focus())
        print_window("the focus never left the window; the foreground window", GetForegroundWindow());
    describe(key_held_at_blur, sizeof key_held_at_blur, COG_KEY_A);
    input_scancode(scancode_a, true);
    DestroyWindow(own);
    return 0;
}

TEST_CHILD(win32_keys_inputs_taps_repeats_alt_and_blur) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_window_close(count_close, nullptr);
    int code = run_windowed(body_inputting_taps_repeats_alt_and_blur);
    if (refused || stolen) return;
    CHECK_EQ_INT(0, code);
    CHECK_EQ_STR("pressed released", tap_read);
    CHECK_EQ_STR("down pressed repeated", repeats_read);
    CHECK_EQ_STR("pressed released", alt_then_letter[0]);
    CHECK_EQ_STR("pressed released", alt_then_letter[1]);
    CHECK(!menu_after_alt);
    CHECK_EQ_UINT(1, closes);
    CHECK_EQ_STR("released", key_held_at_blur);
}

TEST(sendinput_taps_read_pressed_and_released_repeats_one_press_alt_alone_opens_no_menu_alt_f4_closes_and_a_focus_loss_releases) {
    SKIP_UNLESS_ON_CI("sends key events into the desktop session and takes the foreground");
    struct test_child child;
    SPAWN_IN_FOREGROUND(win32_keys_inputs_taps_repeats_alt_and_blur, &child);
    check_child(&child);
}

// Layouts, switched on the test's thread as Windows switches a thread's, loaded where the system had none; the window
// is told of the switch as Windows tells a window with the focus.

static struct {
    HKL before, switched;
    bool loaded_here;
} layout_switch;

// Switches the thread to the layout named name, such as "00000407" for German: false where Windows has none.
static bool switch_layout(const wchar_t *name) {
    layout_switch.before = GetKeyboardLayout(0);
    HKL loaded[64];
    int count = GetKeyboardLayoutList(sizeof loaded / sizeof *loaded, loaded);
    HKL layout = LoadKeyboardLayoutW(name, KLF_NOTELLSHELL);
    if (!layout) return false;
    layout_switch.switched = layout;
    layout_switch.loaded_here = true;
    for (int i = 0; i < count; i++)
        if (loaded[i] == layout) layout_switch.loaded_here = false;
    if (!ActivateKeyboardLayout(layout, 0)) return false;
    SendMessageW(cog_window(), WM_INPUTLANGCHANGE, 0, (LPARAM)layout);
    return true;
}

static void restore_layout(void) {
    if (!layout_switch.switched) return;
    ActivateKeyboardLayout(layout_switch.before, 0);
    SendMessageW(cog_window(), WM_INPUTLANGCHANGE, 0, (LPARAM)layout_switch.before);
    if (layout_switch.loaded_here) UnloadKeyboardLayout(layout_switch.switched);
    layout_switch.switched = nullptr;
}

// German: AltGr is the right Alt alone, and both Shifts held and released both read released. Print Screen is left to
// the window's messages, as in the test of each key.

static bool german;
static key_description altgr_input[2][2], shifts_input[2][2];

static int body_inputting_under_german(void *) {
    platform_api->test_step();
    if (!take_foreground()) {
        refused = true;
        return 0;
    }
    german = switch_layout(L"00000407");
    if (!german) return 0;
    constexpr uint32_t right_alt = 0x80 | 0x38;
    forget_reads();
    input_scancode(right_alt, false);
    if (!step_until_read(COG_KEY_RIGHT_ALT, key_pressed)) return 2;
    describe_reads(altgr_input[0][0], sizeof altgr_input[0][0], COG_KEY_RIGHT_ALT);
    describe_reads(altgr_input[0][1], sizeof altgr_input[0][1], COG_KEY_LEFT_CTRL);
    forget_reads();
    input_scancode(right_alt, true);
    if (!step_until_read(COG_KEY_RIGHT_ALT, key_released)) return 2;
    describe_reads(altgr_input[1][0], sizeof altgr_input[1][0], COG_KEY_RIGHT_ALT);
    describe_reads(altgr_input[1][1], sizeof altgr_input[1][1], COG_KEY_LEFT_CTRL);

    forget_reads();
    input_scancode(scancode_left_shift, false);
    input_scancode(scancode_right_shift, false);
    if (!step_until_read(COG_KEY_RIGHT_SHIFT, key_pressed)) return 2;
    describe_reads(shifts_input[0][0], sizeof shifts_input[0][0], COG_KEY_LEFT_SHIFT);
    describe_reads(shifts_input[0][1], sizeof shifts_input[0][1], COG_KEY_RIGHT_SHIFT);
    forget_reads();
    input_scancode(scancode_left_shift, true);
    input_scancode(scancode_right_shift, true);
    if (!step_until_read(COG_KEY_RIGHT_SHIFT, key_released)) return 2;
    describe_reads(shifts_input[1][0], sizeof shifts_input[1][0], COG_KEY_LEFT_SHIFT);
    describe_reads(shifts_input[1][1], sizeof shifts_input[1][1], COG_KEY_RIGHT_SHIFT);
    restore_layout();
    return 0;
}

TEST_CHILD(win32_keys_inputs_under_german) {
    cog_plugin_register_builtins();
    test_get_apis();
    int code = run_windowed(body_inputting_under_german);
    if (refused || stolen) return;
    CHECK_EQ_INT(0, code);
    CHECK(german);
    CHECK_EQ_STR("down pressed", altgr_input[0][0]);
    CHECK_EQ_STR("", altgr_input[0][1]);
    CHECK_EQ_STR("released", altgr_input[1][0]);
    CHECK_EQ_STR("", altgr_input[1][1]);
    CHECK_EQ_STR("down pressed", shifts_input[0][0]);
    CHECK_EQ_STR("down pressed", shifts_input[0][1]);
    CHECK_EQ_STR("released", shifts_input[1][0]);
    CHECK_EQ_STR("released", shifts_input[1][1]);
}

TEST(under_german_altgr_reads_the_right_alt_alone_and_both_shifts_held_then_released_both_released) {
    SKIP_UNLESS_ON_CI("sends key events into the desktop session and loads a keyboard layout");
    struct test_child child;
    SPAWN_IN_FOREGROUND(win32_keys_inputs_under_german, &child);
    check_child(&child);
}

// French: Q reads A and W reads Z from the update after the switch, the Q-position scancode still COG_KEY_Q, and back
// on US, Q.

static bool french;
static char us_q[16], french_labels[2][16], restored_q[16];
static key_description french_q;

static int body_switching_to_french(void *) {
    platform_api->test_step();
    if (!take_foreground()) {
        refused = true;
        return 0;
    }
    copy_label(us_q, COG_KEY_Q);
    french = switch_layout(L"0000040C");
    if (!french) return 0;
    forget_reads();
    input_scancode(0x10, false);
    if (!step_until_read(COG_KEY_Q, key_pressed)) return 2;
    copy_label(french_labels[0], COG_KEY_Q);
    copy_label(french_labels[1], COG_KEY_W);
    describe_reads(french_q, sizeof french_q, COG_KEY_Q);
    forget_reads();
    input_scancode(0x10, true);
    if (!step_until_read(COG_KEY_Q, key_released)) return 2;
    restore_layout();
    platform_api->test_step();
    copy_label(restored_q, COG_KEY_Q);
    return 0;
}

TEST_CHILD(win32_keys_switches_to_french) {
    cog_plugin_register_builtins();
    test_get_apis();
    int code = run_windowed(body_switching_to_french);
    if (refused || stolen) return;
    CHECK_EQ_INT(0, code);
    CHECK(french);
    CHECK_EQ_STR("Q", us_q);
    CHECK_EQ_STR("A", french_labels[0]);
    CHECK_EQ_STR("Z", french_labels[1]);
    CHECK_EQ_STR("down pressed", french_q);
    CHECK_EQ_STR("Q", restored_q);
}

TEST(after_activatekeyboardlayout_to_french_q_reads_a_and_w_reads_z_the_q_scancode_still_reads_q_and_back_on_us_q) {
    SKIP_UNLESS_ON_CI("sends key events into the desktop session and loads a keyboard layout");
    struct test_child child;
    SPAWN_IN_FOREGROUND(win32_keys_switches_to_french, &child);
    check_child(&child);
}


// Text through SendInput: characters sent as Unicode type exactly that text with text input on, the emoji joined from
// its surrogates, and nothing with it off, the window then without an IME context; control keys and Ctrl+A sent by
// scancode type nothing and read as keys, a letter types and reads as a key; and under US-International the dead key '
// types nothing until e follows it, typing é.

// Sends each UTF-16 code unit of text down and up as Unicode, as an on-screen keyboard or a remote session types it.
static void input_unicode(const wchar_t *text) {
    for (; *text; text++) {
        INPUT inputs[2] = {{.type = INPUT_KEYBOARD, .ki = {.wScan = *text, .dwFlags = KEYEVENTF_UNICODE}},
                           {.type = INPUT_KEYBOARD,
                            .ki = {.wScan = *text, .dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP}}};
        SendInput(2, inputs, sizeof *inputs);
    }
}

// The text typed over the updates since forget_reads, kept.
static void copy_text_read(char out[64]) {
    snprintf(out, 64, "%s", reads.text);
}

// Steps until text sent as Unicode has all been typed: its VK_PACKET downs read as no key, so a right Ctrl tap sent
// after it, which types nothing, says when, its release arriving after every character sent before it.
static bool step_until_typed(void) {
    tap_scancode(scancode_right_ctrl);
    return step_until_read(COG_KEY_RIGHT_CTRL, key_released);
}

static char unicode_typed[2][64], scancodes_typed[2][64], dead_key_typed[2][64];
static bool context_while_off, us_international;
static key_description controls_input[control_key_count], ctrl_a_input[2], letter_input;

static int body_inputting_text(void *) {
    platform_api->test_step();
    if (!take_foreground()) {
        refused = true;
        return 0;
    }
    static const wchar_t text[] = L"héllo 日本 \xD83D\xDE00";
    forget_reads();
    input_unicode(text);
    if (!step_until_typed()) return 2;
    copy_text_read(unicode_typed[0]);
    context_while_off = has_ime_context();
    turn_text_input(true);
    forget_reads();
    input_unicode(text);
    if (!step_until_typed()) return 2;
    copy_text_read(unicode_typed[1]);

    forget_reads();
    for (size_t i = 0; i < control_key_count; i++) tap_scancode(control_keys[i].packed_scancode);
    input_scancode(scancode_left_ctrl, false);
    tap_scancode(scancode_a);
    input_scancode(scancode_left_ctrl, true);
    if (!step_until_read(COG_KEY_LEFT_CTRL, key_released)) return 2;
    copy_text_read(scancodes_typed[0]);
    for (size_t i = 0; i < control_key_count; i++)
        describe_reads(controls_input[i], sizeof controls_input[i], control_keys[i].key);
    describe_reads(ctrl_a_input[0], sizeof ctrl_a_input[0], COG_KEY_LEFT_CTRL);
    describe_reads(ctrl_a_input[1], sizeof ctrl_a_input[1], COG_KEY_A);

    us_international = switch_layout(L"00020409");
    if (!us_international) return 0;
    forget_reads();
    tap_scancode(scancode_a);
    if (!step_until_read(COG_KEY_A, key_released)) return 2;
    copy_text_read(scancodes_typed[1]);
    describe_reads(letter_input, sizeof letter_input, COG_KEY_A);
    constexpr uint32_t scancode_apostrophe = 0x28, scancode_e = 0x12;
    forget_reads();
    tap_scancode(scancode_apostrophe);
    if (!step_until_read(COG_KEY_APOSTROPHE, key_released)) return 2;
    copy_text_read(dead_key_typed[0]);
    forget_reads();
    tap_scancode(scancode_e);
    if (!step_until_read(COG_KEY_E, key_released)) return 2;
    copy_text_read(dead_key_typed[1]);
    restore_layout();
    return 0;
}

TEST_CHILD(win32_text_inputs_text) {
    cog_plugin_register_builtins();
    test_get_apis();
    int code = run_windowed(body_inputting_text);
    if (refused || stolen) return;
    CHECK_EQ_INT(0, code);
    CHECK_EQ_STR("", unicode_typed[0]);
    CHECK(!context_while_off);
    CHECK_EQ_STR("héllo 日本 😀", unicode_typed[1]);
    CHECK_EQ_STR("", scancodes_typed[0]);
    for (size_t i = 0; i < control_key_count; i++) CHECK_EQ_STR("pressed released", controls_input[i]);
    CHECK_EQ_STR("pressed released", ctrl_a_input[0]);
    CHECK_EQ_STR("pressed released", ctrl_a_input[1]);
    CHECK(us_international);
    CHECK_EQ_STR("a", scancodes_typed[1]);
    CHECK_EQ_STR("pressed released", letter_input);
    CHECK_EQ_STR("", dead_key_typed[0]);
    CHECK_EQ_STR("é", dead_key_typed[1]);
}

TEST(sendinput_types_unicode_only_with_text_input_on_control_keys_type_nothing_and_a_us_international_dead_key_composes) {
    SKIP_UNLESS_ON_CI("sends key events into the desktop session and loads a keyboard layout");
    struct test_child child;
    SPAWN_IN_FOREGROUND(win32_text_inputs_text, &child);
    check_child(&child);
}

#endif
