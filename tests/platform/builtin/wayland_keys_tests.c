// Linux's Wayland keyboard, as wayland_keys.c reads it: the labels of a keymap delivered as the compositor delivers
// one, keys by evdev code with a tap between two updates and the keyboard's leave releasing what is down, a held key
// repeated at repeat_info's delay and rate in the loop's time, listed in order with its text, and the text typed while
// text input is on: through IBus where it answers, text-input-v3 kept disabled meanwhile, else text-input-v3's commit
// and preedit at its done, with the candidate area's caret as its cursor rectangle, else the locale's Compose; then,
// under a compositor, text input turned on and off with no protocol error (api.md, Input; architecture.md, Input and
// Testing).
//
// No client can make another's keys on Wayland, so the tests hand the keyboard's and text-input-v3's events on
// through the listeners' own calls in wayland.h, with a text input of the test's own whose requests it records, and
// the loop's clock replaced by the test's. Real typing is left to the checklist. Each test runs in a child, since the
// keyboard's state, IBus's and the input's are the process's: under dbus-run-session where IBus's stand-in
// (ibus_standin.h) is served, else with no session bus, so that IBus counts as gone at once.

// setenv, unsetenv and memfd_create, which glibc declares under -std=c23 only when asked, before the first header.
#define _GNU_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "ibus_standin.h"
#include "input_events.h"
#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/linux/wayland.h"

#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// xkbcommon's calls the tests make that cog does not, from the library cog loads.
static struct {
    typeof(xkb_keymap_new_from_names) *xkb_keymap_new_from_names;
    typeof(xkb_keymap_get_as_string) *xkb_keymap_get_as_string;
} test_xkbcommon;

// The keymap of layout and variant, NULL for none, as xkbcommon compiles it from its names: NULL where it cannot.
static struct xkb_keymap *make_keymap(const char *layout, const char *variant) {
    if (cog_xkbcommon_load()) return nullptr;
    if (!test_xkbcommon.xkb_keymap_new_from_names) {
        void *library = dlopen(cog_xkbcommon_library, RTLD_NOW | RTLD_LOCAL);
        if (!library) return nullptr;
        test_xkbcommon.xkb_keymap_new_from_names =
            (typeof(xkb_keymap_new_from_names) *)dlsym(library, "xkb_keymap_new_from_names");
        test_xkbcommon.xkb_keymap_get_as_string =
            (typeof(xkb_keymap_get_as_string) *)dlsym(library, "xkb_keymap_get_as_string");
        if (!test_xkbcommon.xkb_keymap_new_from_names || !test_xkbcommon.xkb_keymap_get_as_string) return nullptr;
    }
    struct xkb_rule_names names = {.rules = "evdev", .model = "pc105", .layout = layout, .variant = variant};
    return test_xkbcommon.xkb_keymap_new_from_names(cog_xkbcommon_context(), &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
}

// Why the tests cannot read keymaps here, NULL when they can: xkbcommon, the layouts' data and en_US.UTF-8's Compose
// table are needed.
static const char *why_no_keymaps(void) {
    const char *why = cog_xkbcommon_load();
    if (why) return why;
    struct xkb_keymap *keymap = make_keymap("fr", nullptr);
    if (!keymap) return "xkbcommon could not make the French keymap: is xkeyboard-config installed?";
    cog_xkbcommon.xkb_keymap_unref(keymap);
    struct xkb_compose_table *table = cog_xkbcommon.xkb_compose_table_new_from_locale(
        cog_xkbcommon_context(), "en_US.UTF-8", XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (!table) return "xkbcommon has no Compose table for en_US.UTF-8: is libX11's locale data installed?";
    cog_xkbcommon.xkb_compose_table_unref(table);
    return nullptr;
}

#define SKIP_WITHOUT_KEYMAPS()                                                                                         \
    do {                                                                                                               \
        const char *no_keymaps_ = why_no_keymaps();                                                                    \
        if (no_keymaps_) SKIP("%s", no_keymaps_);                                                                      \
    } while (0)

// Delivers the keymap of layout and variant as a compositor does: its text, with its NUL, in a file whose descriptor
// the keyboard is handed and closes. Whether it could.
static bool deliver_keymap(const char *layout, const char *variant) {
    struct xkb_keymap *keymap = make_keymap(layout, variant);
    if (!keymap) return false;
    char *text = test_xkbcommon.xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    cog_xkbcommon.xkb_keymap_unref(keymap);
    if (!text) return false;
    size_t size = strlen(text) + 1;
    int fd = memfd_create("cog-test-keymap", MFD_CLOEXEC);
    bool written = fd >= 0 && write(fd, text, size) == (ssize_t)size;
    free(text);
    if (!written) {
        if (fd >= 0) close(fd);
        return false;
    }
    cog_wayland_hear_keymap(WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, (uint32_t)size);
    return true;
}

// In a child: the loop's time, which the test moves.
static double now;

static double test_clock(void) {
    return now;
}

// Typing as a game would: en_US.UTF-8's Compose, no ~/.XCompose and no IBus address file, the folders read for them
// naming nothing, with no session bus unless keep_session_bus, and the loop's time the test's.
static void start_typing(bool keep_session_bus) {
    setenv("LC_ALL", "en_US.UTF-8", 1);
    unsetenv("XCOMPOSEFILE");
    unsetenv("IBUS_ADDRESS");
    setenv("HOME", "/nonexistent/cog-test-home", 1);
    setenv("XDG_CONFIG_HOME", "/nonexistent/cog-test-home/.config", 1);
    if (!keep_session_bus) {
        unsetenv("DBUS_SESSION_BUS_ADDRESS");
        unsetenv("XDG_RUNTIME_DIR");
    }
    cog_hooks.clock = test_clock;
}

static void turn_text_input(cog_text_input kind) {
    cog_wayland_apply_text_input(&(cog_window_changes){.text_input_set = true, .text_input = kind});
}

static void press(uint32_t code) {
    cog_wayland_hear_key(code, WL_KEYBOARD_KEY_STATE_PRESSED);
}

static void release(uint32_t code) {
    cog_wayland_hear_key(code, WL_KEYBOARD_KEY_STATE_RELEASED);
}

static void tap(uint32_t code) {
    press(code);
    release(code);
}

// What was typed since the last call, as the next update reads it.
static void read_typed(char *typed, size_t size) {
    cog_input_snapshot();
    snprintf(typed, size, "%s", text_input_api->get_text_input());
}

// A child that exited with 0 having written nothing: no failed check and no log, error or other.
static void check_quiet(const struct test_child *child) {
    CHECK_EQ_STR("", child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

// The text input of the test's own, whose requests are heard in order.

static int fake_text_input;
static char heard[256];

static void hear(const char *what) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s ", what);
}

static void hear_request(struct zwp_text_input_v3 *text_input, const char *request) {
    hear(text_input == (void *)&fake_text_input ? request : "another");
}

static void hear_enable(struct zwp_text_input_v3 *text_input) {
    hear_request(text_input, "enable");
}

static void hear_disable(struct zwp_text_input_v3 *text_input) {
    hear_request(text_input, "disable");
}

static void hear_set_content_type(struct zwp_text_input_v3 *text_input, uint32_t hint, uint32_t purpose) {
    char request[64];
    snprintf(request, sizeof request, "content_type %x %x", hint, purpose);
    hear_request(text_input, request);
}

static void hear_set_cursor_rectangle(struct zwp_text_input_v3 *text_input, int32_t x, int32_t y, int32_t width,
                                      int32_t height) {
    char request[64];
    snprintf(request, sizeof request, "cursor_rectangle %d %d %d %d", x, y, width, height);
    hear_request(text_input, request);
}

static void hear_commit(struct zwp_text_input_v3 *text_input) {
    hear_request(text_input, "commit");
}

static void use_fake_text_input(void) {
    cog_wayland_text_input = (struct zwp_text_input_v3 *)&fake_text_input;
    cog_wayland_text_input_requests = (cog_wayland_text_input_calls){.enable = hear_enable,
                                                                     .disable = hear_disable,
                                                                     .set_content_type = hear_set_content_type,
                                                                     .set_cursor_rectangle = hear_set_cursor_rectangle,
                                                                     .commit = hear_commit};
}

// Labels: a French keymap's, then a US one's.

static char label_in_french[16], label_in_us[16];

TEST_CHILD(wayland_keys_labels) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    CHECK(deliver_keymap("fr", nullptr));
    cog_input_snapshot();
    snprintf(label_in_french, sizeof label_in_french, "%s", platform_api->key_get_label(COG_KEY_Q));
    CHECK(deliver_keymap("us", nullptr));
    cog_input_snapshot();
    snprintf(label_in_us, sizeof label_in_us, "%s", platform_api->key_get_label(COG_KEY_Q));
    CHECK_EQ_STR("A", label_in_french);
    CHECK_EQ_STR("Q", label_in_us);
}

TEST(a_wayland_keymap_compiled_from_fr_gives_cog_key_q_the_label_a_and_a_new_us_keymap_gives_q) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_labels, &child);
    check_quiet(&child);
}

// Keys: a tap between two updates, a key of no cog_key dropped, and the leave.

static struct {
    bool q_pressed, q_released, q_down;
    bool w_down, shift_down, w_down_after_leave, w_released_after_leave, shift_down_after_leave;
} keys_read;

TEST_CHILD(wayland_keys_presses_and_leaves) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    tap(KEY_Q);
    tap(KEY_KPEQUAL);
    cog_input_snapshot();
    keys_read.q_pressed = platform_api->is_key_pressed(COG_KEY_Q);
    keys_read.q_released = platform_api->is_key_released(COG_KEY_Q);
    keys_read.q_down = platform_api->is_key_down(COG_KEY_Q);
    press(KEY_W);
    press(KEY_LEFTSHIFT);
    cog_input_snapshot();
    keys_read.w_down = platform_api->is_key_down(COG_KEY_W);
    keys_read.shift_down = platform_api->is_key_down(COG_KEY_LEFT_SHIFT);
    cog_wayland_hear_keyboard_leave();
    cog_input_snapshot();
    keys_read.w_down_after_leave = platform_api->is_key_down(COG_KEY_W);
    keys_read.w_released_after_leave = platform_api->is_key_released(COG_KEY_W);
    keys_read.shift_down_after_leave = platform_api->is_key_down(COG_KEY_LEFT_SHIFT);
    CHECK(keys_read.q_pressed);
    CHECK(keys_read.q_released);
    CHECK(!keys_read.q_down);
    CHECK(keys_read.w_down);
    CHECK(keys_read.shift_down);
    CHECK(!keys_read.w_down_after_leave);
    CHECK(keys_read.w_released_after_leave);
    CHECK(!keys_read.shift_down_after_leave);
}

TEST(wayland_keys_by_evdev_code_read_a_tap_between_updates_as_pressed_and_released_and_the_leave_releases_every_key) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_presses_and_leaves, &child);
    check_quiet(&child);
}

// Repeats: 25 a second after 600 ms, in the loop's time, each listed in the ordered events with the text it types
// after it.

static struct {
    char typed[4][16];
    bool pressed[4], repeated[4], down[4];
    char typed_after_release[16];
    char events[4][128], events_after_release[64];
} repeats_read;

// Moves the loop's time to at, gives the repeats due, and reads the update's input into the reads' index.
static void repeat_until(double at, int index) {
    now = at;
    cog_wayland_repeat_keys();
    read_typed(repeats_read.typed[index], sizeof repeats_read.typed[index]);
    repeats_read.pressed[index] = platform_api->is_key_pressed(COG_KEY_A);
    repeats_read.repeated[index] = platform_api->is_key_repeated(COG_KEY_A);
    repeats_read.down[index] = platform_api->is_key_down(COG_KEY_A);
    describe_input_events(repeats_read.events[index], sizeof repeats_read.events[index]);
}

TEST_CHILD(wayland_keys_repeats) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_repeat_info(25, 600);
    cog_wayland_hear_keyboard_enter();
    turn_text_input(COG_TEXT_INPUT_TEXT);
    now = 1;
    press(KEY_A);
    repeat_until(1, 0);    // the press
    repeat_until(1.59, 1); // before the delay ends
    repeat_until(1.61, 2); // the first repeat, at 1.6
    repeat_until(1.70, 3); // the second and third, at 1.64 and 1.68
    release(KEY_A);
    now = 3;
    cog_wayland_repeat_keys();
    read_typed(repeats_read.typed_after_release, sizeof repeats_read.typed_after_release);
    describe_input_events(repeats_read.events_after_release, sizeof repeats_read.events_after_release);
    static const char *const typed[] = {"a", "", "a", "aa"};
    static const char *const events[] = {"key-press A | text \"a\"", "", "key-repeat A | text \"a\"",
                                         "key-repeat A | text \"a\" | key-repeat A | text \"a\""};
    static const bool pressed[] = {true, false, false, false}, repeated[] = {false, false, true, true};
    for (int i = 0; i < 4; i++) {
        CHECK_EQ_STR(typed[i], repeats_read.typed[i]);
        CHECK_EQ_INT(pressed[i], repeats_read.pressed[i]);
        CHECK_EQ_INT(repeated[i], repeats_read.repeated[i]);
        CHECK(repeats_read.down[i]);
        CHECK_EQ_STR(events[i], repeats_read.events[i]);
    }
    CHECK_EQ_STR("", repeats_read.typed_after_release);
    CHECK_EQ_STR("key-release A", repeats_read.events_after_release);
}

TEST(a_wayland_key_held_with_repeat_info_of_25_after_600_ms_types_again_at_those_times_and_reads_pressed_once) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_repeats, &child);
    check_quiet(&child);
}

// text-input-v3, where IBus counts as gone: its commit typed at its done, and nothing with text input off.

static struct {
    char heard_on[64], heard_off[64];
    char typed_before_done[32], typed_at_done[32], typed_off[32];
} text_input_read;

TEST_CHILD(wayland_keys_text_input_v3) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    use_fake_text_input();
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    turn_text_input(COG_TEXT_INPUT_TEXT);
    snprintf(text_input_read.heard_on, sizeof text_input_read.heard_on, "%s", heard);
    heard[0] = '\0';
    cog_wayland_hear_commit_string("日本");
    read_typed(text_input_read.typed_before_done, sizeof text_input_read.typed_before_done);
    cog_wayland_hear_text_input_done();
    read_typed(text_input_read.typed_at_done, sizeof text_input_read.typed_at_done);
    turn_text_input(COG_TEXT_INPUT_OFF);
    snprintf(text_input_read.heard_off, sizeof text_input_read.heard_off, "%s", heard);
    cog_wayland_hear_commit_string("日本");
    cog_wayland_hear_text_input_done();
    read_typed(text_input_read.typed_off, sizeof text_input_read.typed_off);
    CHECK_EQ_STR("enable content_type 0 0 commit ", text_input_read.heard_on);
    CHECK_EQ_STR("", text_input_read.typed_before_done);
    CHECK_EQ_STR("日本", text_input_read.typed_at_done);
    CHECK_EQ_STR("disable commit ", text_input_read.heard_off);
    CHECK_EQ_STR("", text_input_read.typed_off);
}

TEST(with_wayland_text_input_on_and_no_ibus_text_input_v3s_commit_gives_its_text_at_done_and_off_it_is_disabled) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_text_input_v3, &child);
    check_quiet(&child);
}

// text-input-v3's content type: the kind's, after its enable, which resets it, and again as the kind changes while
// enabled; a password's text hidden and sensitive; nothing sent for the same kind again.

static char content_types_heard[256];

TEST_CHILD(wayland_keys_text_input_v3_content_types) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    use_fake_text_input();
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    turn_text_input(COG_TEXT_INPUT_NUMBER);
    turn_text_input(COG_TEXT_INPUT_PASSWORD);
    turn_text_input(COG_TEXT_INPUT_PASSWORD);
    cog_wayland_hear_text_input_leave();
    cog_wayland_hear_text_input_enter();
    turn_text_input(COG_TEXT_INPUT_OFF);
    snprintf(content_types_heard, sizeof content_types_heard, "%s", heard);
    // ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_DIGITS, then _PASSWORD with HIDDEN_TEXT and SENSITIVE_DATA, enabled again with
    // it as the text input enters again.
    CHECK_EQ_STR("enable content_type 0 2 commit content_type c0 8 commit enable content_type c0 8 commit "
                 "disable commit ",
                 content_types_heard);
}

TEST(with_wayland_text_input_v3_enabled_the_kinds_content_type_follows_it_after_each_enable_and_each_change) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_text_input_v3_content_types, &child);
    check_quiet(&child);
}

// text-input-v3's preedit, given as the composition at the done that applies it, after the text committed with it, its
// begin and end already bytes, and ended by a done with none; typed out, ending the composition, as text input turns
// off, before the text input is disabled.

static char preedit_events[512], preedit_events_off[256], heard_preedit_off[64];

TEST_CHILD(wayland_keys_text_input_v3_preedit) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    use_fake_text_input();
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    turn_text_input(COG_TEXT_INPUT_TEXT);
    cog_wayland_hear_preedit_string("にほ", 3, 3);
    cog_wayland_hear_text_input_done();
    cog_wayland_hear_commit_string("日");
    cog_wayland_hear_preedit_string("ほん", 0, 6);
    cog_wayland_hear_text_input_done();
    cog_wayland_hear_commit_string("本");
    cog_wayland_hear_text_input_done();
    cog_wayland_hear_preedit_string("ご", -1, -1);
    cog_wayland_hear_text_input_done();
    cog_input_snapshot();
    describe_input_events(preedit_events, sizeof preedit_events);
    heard[0] = '\0';
    turn_text_input(COG_TEXT_INPUT_OFF);
    snprintf(heard_preedit_off, sizeof heard_preedit_off, "%s", heard);
    cog_input_snapshot();
    describe_input_events(preedit_events_off, sizeof preedit_events_off);
    CHECK_EQ_STR("composition \"にほ\" 3-3 | text \"日\" | composition \"ほん\" 0-6 | text \"本\" | "
                 "composition \"\" 0-0 | composition \"ご\" 3-3",
                 preedit_events);
    CHECK_EQ_STR("text \"ご\" | composition \"\" 0-0", preedit_events_off);
    CHECK_EQ_STR("disable commit ", heard_preedit_off);
}

TEST(wayland_text_input_v3s_preedit_is_the_composition_at_done_and_typed_out_as_text_input_turns_off) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_text_input_v3_preedit, &child);
    check_quiet(&child);
}

// The candidate area's caret as text-input-v3's cursor rectangle, a pixel wide, in surface-local units, at a scale of
// 1 before the window opens: sent after the enable, again as the area changes while enabled, with a commit, and not
// while disabled.

static char rectangles_heard[512];

TEST_CHILD(wayland_keys_text_input_v3_cursor_rectangle) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    use_fake_text_input();
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    cog_wayland_apply_text_input(&(cog_window_changes){
        .text_input_area_set = true, .text_input_area = {100, 40, 200, 24}, .text_input_caret_x = 30});
    turn_text_input(COG_TEXT_INPUT_TEXT);
    cog_wayland_apply_text_input(&(cog_window_changes){
        .text_input_area_set = true, .text_input_area = {100, 40, 200, 24}, .text_input_caret_x = 45.5f});
    turn_text_input(COG_TEXT_INPUT_OFF);
    cog_wayland_apply_text_input(&(cog_window_changes){
        .text_input_area_set = true, .text_input_area = {0, 0, 200, 24}, .text_input_caret_x = 0});
    snprintf(rectangles_heard, sizeof rectangles_heard, "%s", heard);
    CHECK_EQ_STR("enable content_type 0 0 cursor_rectangle 130 40 1 24 commit cursor_rectangle 145 40 1 24 commit "
                 "disable commit ",
                 rectangles_heard);
}

TEST(wayland_text_input_v3_gets_the_candidate_areas_caret_as_its_cursor_rectangle_after_enable_and_as_it_changes) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_text_input_v3_cursor_rectangle, &child);
    check_quiet(&child);
}

// Compose, with neither IBus nor text-input-v3.

static char composed[32];

TEST_CHILD(wayland_keys_compose) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(false);
    CHECK(deliver_keymap("us", "intl"));
    cog_wayland_hear_keyboard_enter();
    turn_text_input(COG_TEXT_INPUT_TEXT);
    tap(KEY_APOSTROPHE);
    tap(KEY_E);
    read_typed(composed, sizeof composed);
    CHECK_EQ_STR("é", composed);
}

TEST(with_neither_ibus_nor_text_input_v3_wayland_keys_on_the_us_intl_keymap_compose_e_acute) {
    SKIP_WITHOUT_KEYMAPS();
    struct test_child child;
    SPAWN(wayland_keys_compose, &child);
    check_quiet(&child);
}

// IBus: with its stand-in answering, keys go to it and text-input-v3 stays disabled; where the lookup finds nothing,
// text-input-v3 is enabled at the frame that finds it.

// Everything IBus is to answer received and read, as frames read it.
static void settle(void) {
    do {
        cog_ibus_sync();
        cog_wayland_read_ime();
    } while (cog_ibus_awaiting());
}

static struct {
    char heard[64], keys[256], typed[32], locations[64];
} ibus_read;

TEST_CHILD(wayland_keys_ibus_answers) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(true);
    bool started = standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (!started) return;
    use_fake_text_input();
    CHECK(deliver_keymap("us", "intl"));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    cog_wayland_apply_text_input(&(cog_window_changes){
        .text_input_area_set = true, .text_input_area = {100, 40, 200, 24}, .text_input_caret_x = 30});
    turn_text_input(COG_TEXT_INPUT_TEXT);
    settle();
    tap(KEY_APOSTROPHE);
    tap(KEY_E);
    settle();
    read_typed(ibus_read.typed, sizeof ibus_read.typed);
    snprintf(ibus_read.heard, sizeof ibus_read.heard, "%s", heard);
    standin_read(standin.keys, ibus_read.keys, sizeof ibus_read.keys);
    standin_read(standin.locations, ibus_read.locations, sizeof ibus_read.locations);
    CHECK_EQ_STR("", ibus_read.heard);
    // The candidate area's caret, in the window's pixels.
    CHECK_EQ_STR("relative 130 40 1 24;", ibus_read.locations);
    // The dead acute and e, each down and up, their evdev codes, the releases with IBus's release mask.
    CHECK_EQ_STR("fe51 28 0;fe51 28 40000000;65 12 0;65 12 40000000;", ibus_read.keys);
    // Passed over, each types its own character, which Compose would have made é.
    CHECK_EQ_STR("e", ibus_read.typed);
}

TEST(with_ibuss_stand_in_wayland_keys_go_to_ibus_with_the_candidate_areas_caret_and_text_input_v3_stays_disabled) {
    SKIP_WITHOUT_KEYMAPS();
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) SKIP("libdbus-1.so.3 could not be loaded");
    struct test_child child;
    RUN_UNDER_DBUS(wayland_keys_ibus_answers, &child);
    check_quiet(&child);
}

static char heard_while_looking[64], heard_once_gone[64];

TEST_CHILD(wayland_keys_ibus_not_found) {
    cog_plugin_register_builtins();
    test_get_apis();
    start_typing(true);
    use_fake_text_input();
    CHECK(deliver_keymap("us", nullptr));
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    turn_text_input(COG_TEXT_INPUT_TEXT);
    snprintf(heard_while_looking, sizeof heard_while_looking, "%s", heard);
    settle();
    snprintf(heard_once_gone, sizeof heard_once_gone, "%s", heard);
    CHECK_EQ_STR("", heard_while_looking);
    CHECK_EQ_STR("enable content_type 0 0 commit ", heard_once_gone);
}

TEST(where_ibus_is_looked_up_on_a_session_bus_without_it_wayland_enables_text_input_v3_once_the_lookup_finds_nothing) {
    SKIP_WITHOUT_KEYMAPS();
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) SKIP("libdbus-1.so.3 could not be loaded");
    struct test_child child;
    RUN_UNDER_DBUS(wayland_keys_ibus_not_found, &child);
    check_quiet(&child);
}

// Under a compositor: text input turned on, to another kind and off gives no protocol error, the seat's text-input-v3
// enabled and disabled each time where the compositor offers it. A headless compositor's seat has no keyboard, so the
// keyboard and the text input entering the window are handed on as a compositor with one would tell them, and the
// requests go to the compositor's own text input.

// Whether a compositor offering xdg-shell answers WAYLAND_DISPLAY, through a connection of the test's own: NULL, or
// why not.
static const char *why_no_compositor(void) {
    const char *why = cog_wayland_connect();
    if (why) return why;
    size_t count;
    const char *const *globals = cog_wayland_globals(&count);
    bool xdg_shell = false;
    for (size_t i = 0; i < count; i++) xdg_shell = xdg_shell || strcmp(globals[i], "xdg_wm_base") == 0;
    cog_wayland_disconnect();
    return xdg_shell ? nullptr : "the Wayland compositor offers no xdg-shell, so no window opens on it";
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// The text input's requests, heard and sent on to the compositor.
static void enable_heard(struct zwp_text_input_v3 *text_input) {
    hear("enable");
    zwp_text_input_v3_enable(text_input);
}

static void disable_heard(struct zwp_text_input_v3 *text_input) {
    hear("disable");
    zwp_text_input_v3_disable(text_input);
}

static struct {
    bool on_wayland, text_input_offered;
    int round_trip;
} toggles_read = {.round_trip = -2};

static int body_toggling_text_input(void *) {
    platform_api->test_step();
    toggles_read.on_wayland = cog_wayland_toplevel();
    toggles_read.text_input_offered = cog_wayland_text_input;
    cog_wayland_hear_keyboard_enter();
    cog_wayland_hear_text_input_enter();
    static const cog_text_input kinds[] = {COG_TEXT_INPUT_TEXT, COG_TEXT_INPUT_NUMBER, COG_TEXT_INPUT_URL};
    for (int i = 0; i < 3; i++) {
        text_input_api->set_text_input(kinds[i]);
        platform_api->test_step();
        text_input_api->set_text_input(COG_TEXT_INPUT_PASSWORD);
        platform_api->test_step();
        text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
        platform_api->test_step();
    }
    toggles_read.round_trip = cog_wayland.wl_display_roundtrip(cog_wayland_connection());
    return 0;
}

TEST_CHILD(wayland_keys_toggles_text_input) {
    cog_plugin_register_builtins();
    test_get_apis();
    // Wayland's window, its display named by its path, so that the runtime folder can go: with it, and with the
    // session bus, IBus is looked up nowhere, so it counts as gone as text input turns on.
    const char *name = getenv("WAYLAND_DISPLAY"), *runtime = getenv("XDG_RUNTIME_DIR");
    if (name[0] != '/' && runtime) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s", runtime, name);
        setenv("WAYLAND_DISPLAY", path, 1);
    }
    unsetenv("XDG_RUNTIME_DIR");
    unsetenv("DISPLAY");
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    unsetenv("IBUS_ADDRESS");
    setenv("HOME", "/nonexistent/cog-test-home", 1);
    setenv("XDG_CONFIG_HOME", "/nonexistent/cog-test-home/.config", 1);
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_wayland_text_input_requests.enable = enable_heard;
    cog_wayland_text_input_requests.disable = disable_heard;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_toggling_text_input, nullptr));
    CHECK(toggles_read.on_wayland);
    CHECK(toggles_read.round_trip >= 0);
    CHECK_EQ_STR(toggles_read.text_input_offered ? "enable disable enable disable enable disable " : "", heard);
}

TEST(under_a_wayland_compositor_turning_text_input_on_and_off_gives_no_protocol_error) {
    const char *no_compositor = why_no_compositor();
    if (no_compositor) SKIP("no Wayland compositor answers: %s", no_compositor);
    struct test_child child;
    SPAWN(wayland_keys_toggles_text_input, &child);
    // The one line telling that Wayland is taken anyway, where the compositor lacks fifo-v1.
    static const char anyway[] = "WARN: cog_run: the window is Wayland's anyway, paced by frame callbacks: ";
    char *line = strstr(child.output, anyway);
    if (line) {
        char *end = strchr(line, '\n');
        end = end ? end + 1 : line + strlen(line);
        memmove(line, end, strlen(end) + 1);
    }
    check_child(&child);
}

#endif
