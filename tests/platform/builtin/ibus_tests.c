// Linux's committed text and composition through IBus over D-Bus, as X11 and Wayland share it in ibus.c, on a keymap
// xkbcommon builds from names and the loop's clock replaced by the test's: IBus looked up on its portal, at
// IBUS_ADDRESS and through its address file, each key handed to ProcessKeyEvent with its keysym, evdev code and
// modifiers, CommitText committed and passed keys read and typed in typing order, the preedit given as the composition
// with its range from its attributes, keys IBus took withheld, held keys going through after the timeout and Compose
// typing until text input next turns on, the focus followed, the kind's content type and the caret's location set, the
// preedit committed as text input turns off, and IBus looked up again as text input turns on again (api.md, Input;
// architecture.md, Input). Nothing here needs an X server: what XTest types on X11 is in x11_keys_tests.c.
//
// Each test runs in a child, since ibus.c's state is the process's: under dbus-run-session, the session bus its
// stand-in (ibus_standin.h) is served on, or with no session bus at all. Everything IBus answers is received before it
// is read, through cog_ibus_sync, so no test depends on how long the bus takes.

// setenv, unsetenv, mkdtemp and readlink, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "ibus_standin.h"
#include "input_events.h"
#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"

#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// xkbcommon's calls the tests make that cog does not, from the library cog loads.
static struct {
    typeof(xkb_keymap_new_from_names) *xkb_keymap_new_from_names;
    typeof(xkb_state_new) *xkb_state_new;
    typeof(xkb_state_update_key) *xkb_state_update_key;
} test_xkbcommon;

// The US international layout, whose apostrophe is a dead acute: what the tests type on, so that Compose typing shows
// as é where IBus would pass the apostrophe over as itself.
static const struct xkb_rule_names us_international = {
    .rules = "evdev", .model = "pc105", .layout = "us", .variant = "intl"};

static struct xkb_keymap *make_keymap(void) {
    if (cog_xkbcommon_load()) return nullptr;
    void *library = dlopen(cog_xkbcommon_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) return nullptr;
    test_xkbcommon.xkb_keymap_new_from_names =
        (typeof(xkb_keymap_new_from_names) *)dlsym(library, "xkb_keymap_new_from_names");
    test_xkbcommon.xkb_state_new = (typeof(xkb_state_new) *)dlsym(library, "xkb_state_new");
    test_xkbcommon.xkb_state_update_key = (typeof(xkb_state_update_key) *)dlsym(library, "xkb_state_update_key");
    if (!test_xkbcommon.xkb_keymap_new_from_names || !test_xkbcommon.xkb_state_new ||
        !test_xkbcommon.xkb_state_update_key)
        return nullptr;
    return test_xkbcommon.xkb_keymap_new_from_names(cog_xkbcommon_context(), &us_international,
                                                    XKB_KEYMAP_COMPILE_NO_FLAGS);
}

// Why the tests cannot type here, NULL when they can: xkbcommon, the layout's data, en_US.UTF-8's Compose table and
// libdbus are all needed.
static const char *why_no_typing(void) {
    const char *why = cog_xkbcommon_load();
    if (why) return why;
    struct xkb_keymap *keymap = make_keymap();
    if (!keymap) return "xkbcommon could not make the US international keymap: is xkeyboard-config installed?";
    cog_xkbcommon.xkb_keymap_unref(keymap);
    struct xkb_compose_table *table = cog_xkbcommon.xkb_compose_table_new_from_locale(
        cog_xkbcommon_context(), "en_US.UTF-8", XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (!table) return "xkbcommon has no Compose table for en_US.UTF-8: is libX11's locale data installed?";
    cog_xkbcommon.xkb_compose_table_unref(table);
    if (!dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL)) return "libdbus-1.so.3 could not be loaded";
    return nullptr;
}

#define SKIP_WITHOUT_TYPING()                                                                                          \
    do {                                                                                                               \
        const char *no_typing_ = why_no_typing();                                                                      \
        if (no_typing_) SKIP("%s", no_typing_);                                                                        \
    } while (0)

// In a child: the loop's time, which the test moves; the state keys are typed in; and the temporary home, its
// configuration folder holding IBus's address files and its runtime folder no session bus, kept from the user's own.

static double now;

static double test_clock(void) {
    return now;
}

static struct xkb_state *state;
static char home[64], config[96], session_bus[512];

// Typing as X11 types: en_US.UTF-8's Compose, the temporary home, no IBus named but on the session bus
// dbus-run-session gives, if any, which is kept in session_bus and left set unless keep_session_bus is false.
static bool start_typing(bool keep_session_bus) {
    setenv("LC_ALL", "en_US.UTF-8", 1);
    unsetenv("XCOMPOSEFILE");
    unsetenv("IBUS_ADDRESS");
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("DISPLAY");
    const char *bus = getenv("DBUS_SESSION_BUS_ADDRESS");
    snprintf(session_bus, sizeof session_bus, "%s", bus ? bus : "");
    if (!keep_session_bus) unsetenv("DBUS_SESSION_BUS_ADDRESS");
    snprintf(home, sizeof home, "/tmp/cog-ibus-XXXXXX");
    if (!mkdtemp(home)) return false;
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", home, 1);
    snprintf(config, sizeof config, "%s/config", home);
    setenv("XDG_CONFIG_HOME", config, 1);
    cog_hooks.clock = test_clock;
    struct xkb_keymap *keymap = make_keymap();
    if (!keymap) return false;
    state = test_xkbcommon.xkb_state_new(keymap);
    cog_xkbcommon.xkb_keymap_unref(keymap);
    return state != nullptr;
}

// IBus's address file at the folder and name given under the temporary configuration folder, naming address.
static bool write_address_file(const char *name, const char *address) {
    char path[256];
    snprintf(path, sizeof path, "%s/ibus", config);
    mkdir(config, 0700);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/ibus/bus", config);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/ibus/bus/%s", config, name);
    FILE *file = fopen(path, "w");
    if (!file) return false;
    fprintf(file, "# This file is created by ibus-daemon, please do not modify it.\n"
                  "IBUS_ADDRESS=%s\nIBUS_DAEMON_PID=1\n",
            address);
    return fclose(file) == 0;
}

static void remove_home(void) {
    char command[160];
    snprintf(command, sizeof command, "rm -rf '%s'", home);
    system(command);
}

// The key of evdev code going down or up, as X11's keys hand it on: to IBus, else read and typed through Compose going
// down; then in the state, which XKB's state events change after the key.
static void key(uint32_t code, bool down) {
    xkb_keycode_t keycode = code + cog_linux_xkb_keycode_offset;
    if (!cog_ibus_hold_key(state, keycode, down)) {
        cog_input_key(cog_linux_key_of_evdev_code(code), down);
        if (down) cog_linux_type_key(state, keycode);
    }
    test_xkbcommon.xkb_state_update_key(state, keycode, down ? XKB_KEY_DOWN : XKB_KEY_UP);
}

static void tap(uint32_t code) {
    key(code, true);
    key(code, false);
}

// Everything IBus is to answer received and read, as a frame reads it.
static void settle(void) {
    do {
        cog_ibus_sync();
        cog_ibus_read();
    } while (cog_ibus_awaiting());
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

// With no session bus, IBus counts as gone as text input turns on, and Compose types at once.

static char typed_without_bus[32];
static bool awaited_without_bus;

TEST_CHILD(ibus_without_session_bus) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(false);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        awaited_without_bus = cog_ibus_awaiting();
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        tap(KEY_H);
        read_typed(typed_without_bus, sizeof typed_without_bus);
    }
    remove_home();
    CHECK(!awaited_without_bus);
    CHECK_EQ_STR("éh", typed_without_bus);
}

TEST(linux_ibus_with_no_session_bus_lets_compose_type_from_the_first_key_and_logs_nothing) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(ibus_without_session_bus, &child);
    check_quiet(&child);
}

// With a session bus where nothing answers for IBus, it counts as gone once the bus says so, and Compose types.

static char typed_unanswered[32];

TEST_CHILD(ibus_with_nothing_answering) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true);
    CHECK(started);
    CHECK(session_bus[0] != '\0');
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        read_typed(typed_unanswered, sizeof typed_unanswered);
    }
    remove_home();
    CHECK_EQ_STR("é", typed_unanswered);
}

TEST(linux_ibus_with_nothing_answering_on_the_session_bus_lets_compose_type_and_logs_nothing) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_with_nothing_answering, &child);
    check_quiet(&child);
}

// The keys going to ProcessKeyEvent while text input is on, with their keysyms, evdev codes and modifiers, a release
// with IBus's release mask, and the passed ones typing their own characters; none once it is off.

static char keys_handed[256], typed_passed[32];
static bool held_while_off;

TEST_CHILD(ibus_hands_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        key(KEY_LEFTSHIFT, true);
        tap(KEY_H);
        key(KEY_LEFTSHIFT, false);
        tap(KEY_APOSTROPHE);
        settle();
        read_typed(typed_passed, sizeof typed_passed);
        cog_ibus_turn_off();
        held_while_off = cog_ibus_hold_key(state, KEY_J + cog_linux_xkb_keycode_offset, true);
        standin_read(standin.keys, keys_handed, sizeof keys_handed);
    }
    remove_home();
    // Shift_L, H with Shift, the release mask on the releases, and the dead acute the apostrophe types on US
    // international, each with the key's evdev code.
    CHECK_EQ_STR("ffe1 2a 0;48 23 1;48 23 40000001;ffe1 2a 40000001;fe51 28 0;fe51 28 40000000;", keys_handed);
    // A passed key types as the key alone would, with no Compose: the dead key types nothing of its own.
    CHECK_EQ_STR("H", typed_passed);
    CHECK(!held_while_off);
}

TEST(linux_ibus_gets_each_key_press_and_release_with_its_keysym_evdev_code_and_modifiers_while_text_input_is_on) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_hands_keys, &child);
    check_quiet(&child);
}

// The stand-in committing 日本 for N and passing the others: the commit and the passed keys' characters, in typing
// order.

static char typed_with_commit[32];

TEST_CHILD(ibus_commits) {
    cog_plugin_register_builtins();
    test_get_apis();
    standin.commit_keysym = XKB_KEY_n;
    standin.committed_text = "日本";
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_COMMITS);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_A);
        tap(KEY_N);
        tap(KEY_B);
        settle();
        read_typed(typed_with_commit, sizeof typed_with_commit);
    }
    remove_home();
    CHECK_EQ_STR("a日本b", typed_with_commit);
}

TEST(linux_ibus_commit_and_the_passed_keys_characters_reach_the_text_input_in_typing_order) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_commits, &child);
    check_quiet(&child);
}

// The keys typed before IBus is found are held, and handed on once it is.

static char keys_before_found[128], typed_before_found[32];

TEST_CHILD(ibus_holds_keys_until_found) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        tap(KEY_A);
        cog_ibus_read();
        read_typed(typed_before_found, sizeof typed_before_found);
        CHECK_EQ_STR("", typed_before_found);
        settle();
        read_typed(typed_before_found, sizeof typed_before_found);
        standin_read(standin.keys, keys_before_found, sizeof keys_before_found);
    }
    remove_home();
    CHECK_EQ_STR("61 1e 0;61 1e 40000000;", keys_before_found);
    CHECK_EQ_STR("a", typed_before_found);
}

TEST(linux_ibus_holds_the_keys_typed_while_it_is_looked_up_and_hands_them_on_once_found) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_holds_keys_until_found, &child);
    check_quiet(&child);
}

// A stand-in that never answers: the held keys go through in order once the timeout has passed in the loop's time,
// Compose types until text input next turns on, and then IBus is looked up again and handed keys. Every call returns,
// so no step waits on the bus.

static char typed_before_timeout[32], typed_at_timeout[32], typed_after_timeout[32], keys_unanswered[256];
static bool held_after_timeout, held_after_turning_on_again;

TEST_CHILD(ibus_never_answers) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_NEVER_ANSWERS);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_A);
        tap(KEY_B);
        cog_ibus_sync();
        now = cog_ibus_answer_timeout / 2;
        cog_ibus_read();
        read_typed(typed_before_timeout, sizeof typed_before_timeout);
        now = cog_ibus_answer_timeout;
        cog_ibus_read();
        read_typed(typed_at_timeout, sizeof typed_at_timeout);
        held_after_timeout = cog_ibus_hold_key(state, KEY_C + cog_linux_xkb_keycode_offset, true);
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        cog_ibus_read();
        read_typed(typed_after_timeout, sizeof typed_after_timeout);
        cog_ibus_turn_off();
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        held_after_turning_on_again = cog_ibus_hold_key(state, KEY_D + cog_linux_xkb_keycode_offset, true);
        cog_ibus_sync();
        standin_read(standin.keys, keys_unanswered, sizeof keys_unanswered);
    }
    remove_home();
    CHECK_EQ_STR("", typed_before_timeout);
    CHECK_EQ_STR("ab", typed_at_timeout);
    CHECK(!held_after_timeout);
    CHECK_EQ_STR("é", typed_after_timeout);
    CHECK(held_after_turning_on_again);
    CHECK_EQ_STR("61 1e 0;61 1e 40000000;62 30 0;62 30 40000000;64 20 0;", keys_unanswered);
}

TEST(linux_ibus_never_answering_lets_the_held_keys_through_after_the_timeout_and_compose_type_until_text_input_turns_on) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_never_answers, &child);
    check_quiet(&child);
}

// The input context's focus following the window's: in as it is made where the window has the focus, out as the
// window loses it, in again as it comes back, out as text input turns off; nothing while text input is off.

static char focus_seen[64];

TEST_CHILD(ibus_follows_focus) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        cog_ibus_set_focus(true);
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        cog_ibus_set_focus(false);
        cog_ibus_set_focus(true);
        cog_ibus_sync();
        cog_ibus_turn_off();
        cog_ibus_set_focus(false);
        settle();
        standin_read(standin.focus, focus_seen, sizeof focus_seen);
    }
    remove_home();
    CHECK_EQ_STR("in out in out ", focus_seen);
}

TEST(linux_ibus_input_context_follows_the_windows_focus_in_and_out) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_follows_focus, &child);
    check_quiet(&child);
}

// The kind's content type set as the input context is made, and again as the kind changes while on, a password's
// private; turned on of the same kind, nothing is set again.

static char content_types_seen[64];

TEST_CHILD(ibus_sets_content_types) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_NUMBER);
        settle();
        cog_ibus_turn_on(COG_TEXT_INPUT_PASSWORD);
        cog_ibus_turn_on(COG_TEXT_INPUT_PASSWORD);
        cog_ibus_turn_on(COG_TEXT_INPUT_EMAIL);
        cog_ibus_sync();
        cog_ibus_turn_off();
        standin_read(standin.content_types, content_types_seen, sizeof content_types_seen);
    }
    remove_home();
    // IBUS_INPUT_PURPOSE_DIGITS, then _PASSWORD with IBUS_INPUT_HINT_PRIVATE, then _EMAIL.
    CHECK_EQ_STR("2 0;8 800;6 0;", content_types_seen);
}

TEST(linux_ibus_input_context_gets_the_kinds_content_type_as_it_is_made_and_as_the_kind_changes) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_sets_content_types, &child);
    check_quiet(&child);
}

// The composing stand-in: its preedit gives the composition, its caret at the cursor, in bytes, where no background
// marks a range, and the background's range where one does; a key it took, Return committing the preedit among them,
// is never read, and one it passed is read, in order, with its text.

static char composing_events[512];
static bool letter_pressed, return_pressed;

TEST_CHILD(ibus_composes) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_COMPOSES);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_A);
        tap(KEY_B);
        tap(KEY_ENTER);
        tap(KEY_1);
        settle();
        cog_input_snapshot();
        describe_input_events(composing_events, sizeof composing_events);
        letter_pressed = platform_api->is_key_pressed(COG_KEY_A) || platform_api->is_key_pressed(COG_KEY_B);
        return_pressed = platform_api->is_key_pressed(COG_KEY_ENTER);
    }
    remove_home();
    CHECK_EQ_STR("composition \"あ\" 3-3 | composition \"ああ\" 3-6 | text \"ああ\" | composition \"\" 0-0 | "
                 "key-press 1 | text \"1\" | key-release 1",
                 composing_events);
    CHECK(!letter_pressed);
    CHECK(!return_pressed);
}

TEST(linux_ibus_preedit_and_its_attributes_give_the_composition_and_its_range_and_a_key_ibus_took_is_never_pressed) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_composes, &child);
    check_quiet(&child);
}

// The caret's location placed before the input context is made sent as it is made, and again as it changes, to
// SetCursorLocationRelative or SetCursorLocation; placed the same again, nothing is sent.

static char locations_seen[128];

TEST_CHILD(ibus_places_candidates) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        cog_ibus_place_candidates(130, 40, 1, 24, true);
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        cog_ibus_place_candidates(130, 40, 1, 24, true);
        cog_ibus_place_candidates(150, 40, 1, 24, false);
        cog_ibus_sync();
        standin_read(standin.locations, locations_seen, sizeof locations_seen);
    }
    remove_home();
    CHECK_EQ_STR("relative 130 40 1 24;root 150 40 1 24;", locations_seen);
}

TEST(linux_ibus_input_context_gets_the_carets_location_as_it_is_made_and_as_it_changes) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_places_candidates, &child);
    check_quiet(&child);
}

// Turning text input off with the window focused sends FocusOut, as which the stand-in commits its preedit: that is
// typed, and the composition ends, before a key held meanwhile is read, which is never sent and types nothing.

static char events_at_off[512], keys_at_off[128];

TEST_CHILD(ibus_commits_as_text_input_turns_off) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_COMPOSES);
    CHECK(started);
    if (started) {
        cog_ibus_set_focus(true);
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_A);
        tap(KEY_B);
        settle();
        cog_input_snapshot();
        cog_ibus_turn_off();
        tap(KEY_1);
        settle();
        cog_input_snapshot();
        describe_input_events(events_at_off, sizeof events_at_off);
        standin_read(standin.keys, keys_at_off, sizeof keys_at_off);
    }
    remove_home();
    CHECK_EQ_STR("text \"ああ\" | composition \"\" 0-0 | key-press 1 | key-release 1", events_at_off);
    CHECK_EQ_STR("61 1e 0;61 1e 40000000;62 30 0;62 30 40000000;", keys_at_off);
}

TEST(linux_ibus_turning_text_input_off_types_the_preedit_ibus_commits_at_focus_out_before_the_keys_held_meanwhile) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_commits_as_text_input_turns_off, &child);
    check_quiet(&child);
}

// Turning text input off and on again looks IBus up again, finding a stand-in started in between.

static char typed_before_start[32], typed_after_start[32], keys_after_start[128];

TEST_CHILD(ibus_found_again) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true);
    CHECK(started);
    if (started) {
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        read_typed(typed_before_start, sizeof typed_before_start);
        cog_ibus_turn_off();
        CHECK(standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES));
        cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
        settle();
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        settle();
        read_typed(typed_after_start, sizeof typed_after_start);
        standin_read(standin.keys, keys_after_start, sizeof keys_after_start);
    }
    remove_home();
    CHECK_EQ_STR("é", typed_before_start);
    // IBus passes the dead key over, so it types the e alone.
    CHECK_EQ_STR("e", typed_after_start);
    CHECK_EQ_STR("fe51 28 0;fe51 28 40000000;65 12 0;65 12 40000000;", keys_after_start);
}

TEST(linux_ibus_turning_text_input_off_and_on_again_looks_ibus_up_again_and_finds_one_started_in_between) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_found_again, &child);
    check_quiet(&child);
}

// With no session bus, IBus found at IBUS_ADDRESS, then through the address file named after DISPLAY, then through the
// one named after WAYLAND_DISPLAY.

static char keys_at_addresses[256];

// The machine's D-Bus id, as IBus reads it.
static void read_machine_id(char *id, size_t size) {
    static const char *const files[] = {"/var/lib/dbus/machine-id", "/etc/machine-id"};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        FILE *file = fopen(files[i], "r");
        if (!file) continue;
        bool read = fgets(id, (int)size, file) != nullptr;
        fclose(file);
        id[strcspn(id, "\r\n")] = '\0';
        if (read && *id) return;
    }
    snprintf(id, size, "machine-id");
}

// Text input on and off, tapping the key of code between, once IBus is found.
static void type_found(uint32_t code) {
    cog_ibus_turn_on(COG_TEXT_INPUT_TEXT);
    settle();
    tap(code);
    cog_ibus_sync();
    cog_ibus_turn_off();
}

TEST_CHILD(ibus_at_addresses) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing(true) && standin_start(COG_IBUS_SERVICE, STANDIN_PASSES);
    CHECK(started);
    if (started) {
        unsetenv("DBUS_SESSION_BUS_ADDRESS");
        setenv("IBUS_ADDRESS", session_bus, 1);
        type_found(KEY_A);
        unsetenv("IBUS_ADDRESS");
        char id[128], name[256];
        read_machine_id(id, sizeof id);
        setenv("DISPLAY", ":7.0", 1);
        snprintf(name, sizeof name, "%s-unix-7", id);
        CHECK(write_address_file(name, session_bus));
        type_found(KEY_B);
        setenv("WAYLAND_DISPLAY", "wayland-7", 1);
        type_found(KEY_C);
        snprintf(name, sizeof name, "%s-unix-wayland-7", id);
        CHECK(write_address_file(name, session_bus));
        type_found(KEY_D);
        standin_read(standin.keys, keys_at_addresses, sizeof keys_at_addresses);
    }
    remove_home();
    // C is typed while WAYLAND_DISPLAY names a file not written yet, so nothing finds IBus.
    CHECK_EQ_STR("61 1e 0;61 1e 40000000;62 30 0;62 30 40000000;64 20 0;64 20 40000000;", keys_at_addresses);
}

TEST(linux_ibus_is_found_at_ibus_address_and_through_its_address_file_named_after_the_machine_and_display) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    RUN_UNDER_DBUS(ibus_at_addresses, &child);
    check_quiet(&child);
}

#endif
