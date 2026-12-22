// Linux's typed text through the locale's Compose sequences, as X11 and Wayland share it in keyboard.c, on a keymap
// xkbcommon builds from names: a key's own character with Shift, AltGr and the group applied, a dead key's and the
// Compose key's sequences finished, cancelled and dropped, control characters typing nothing, the locale read from
// LC_ALL, LC_CTYPE, then LANG, and the user's ~/.XCompose (api.md, Input; architecture.md, Input). The Compose table is built once per
// process, as the first key is typed, so each test types in a child with the environment it sets. Nothing here needs
// an X server: what XTest types on X11 is in x11_keys_tests.c.

// setenv, unsetenv and mkdtemp, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "platform/builtin/linux/keyboard.h"

#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// xkbcommon's calls the tests make that cog does not, from the library cog loads.
static struct {
    typeof(xkb_keymap_new_from_names) *xkb_keymap_new_from_names;
    typeof(xkb_state_new) *xkb_state_new;
    typeof(xkb_state_update_key) *xkb_state_update_key;
} test_xkbcommon;

// The US international layout, with Right Alt its AltGr and the right Super the Compose key, and Russian's as the
// second group: what the tests type on.
static const struct xkb_rule_names us_international = {
    .rules = "evdev", .model = "pc105", .layout = "us,ru", .variant = "intl,", .options = "compose:rwin"};

// The keymap the tests type on, made from us_international; NULL where it cannot be made.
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

// Why the tests cannot type here, NULL when they can: xkbcommon, the layout's data and en_US.UTF-8's Compose table
// are all needed.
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
    return nullptr;
}

#define SKIP_WITHOUT_TYPING()                                                                                          \
    do {                                                                                                               \
        const char *no_typing_ = why_no_typing();                                                                      \
        if (no_typing_) SKIP("%s", no_typing_);                                                                        \
    } while (0)

// In a child: the state keys are typed in, on the keymap, and the temporary home ~/.XCompose is read from, kept from
// the user's own, with no Compose file named elsewhere.

static struct xkb_state *state;
static char home[64];

static bool start_typing(const char *locale_all, const char *locale_ctype, const char *lang) {
    const char *variables[] = {"LC_ALL", "LC_CTYPE", "LANG"}, *values[] = {locale_all, locale_ctype, lang};
    for (size_t i = 0; i < 3; i++)
        if (values[i])
            setenv(variables[i], values[i], 1);
        else
            unsetenv(variables[i]);
    unsetenv("XCOMPOSEFILE");
    unsetenv("XDG_CONFIG_HOME");
    snprintf(home, sizeof home, "/tmp/cog-compose-XXXXXX");
    if (!mkdtemp(home)) return false;
    setenv("HOME", home, 1);
    struct xkb_keymap *keymap = make_keymap();
    if (!keymap) return false;
    state = test_xkbcommon.xkb_state_new(keymap);
    cog_xkbcommon.xkb_keymap_unref(keymap);
    return state != nullptr;
}

// The temporary home's ~/.XCompose, written with text.
static bool write_xcompose(const char *text) {
    char path[96];
    snprintf(path, sizeof path, "%s/.XCompose", home);
    FILE *file = fopen(path, "w");
    if (!file) return false;
    fputs(text, file);
    return fclose(file) == 0;
}

static void remove_home(void) {
    char path[96];
    snprintf(path, sizeof path, "%s/.XCompose", home);
    unlink(path);
    rmdir(home);
}

static void hold(uint32_t code, bool down) {
    test_xkbcommon.xkb_state_update_key(state, code + cog_linux_xkb_keycode_offset, down ? XKB_KEY_DOWN : XKB_KEY_UP);
}

// The key of evdev code going down and up, typed as it goes down.
static void tap(uint32_t code) {
    hold(code, true);
    cog_linux_type_key(state, code + cog_linux_xkb_keycode_offset);
    hold(code, false);
}

// The key of evdev code tapped with the modifier of evdev code held.
static void tap_with(uint32_t modifier, uint32_t code) {
    hold(modifier, true);
    cog_linux_type_key(state, modifier + cog_linux_xkb_keycode_offset);
    tap(code);
    hold(modifier, false);
}

// What was typed since the last call, as the next update reads it.
static void read_typed(char *typed, size_t size) {
    cog_input_snapshot();
    snprintf(typed, size, "%s", text_input_api->get_text_input());
}

// A key's own character, with Shift, AltGr and the second group; dead acute then e, and the Compose key then o and c,
// finished; Enter, Backspace, Tab, Escape and Ctrl+A typing nothing; a sequence cancelled committing nothing, the key
// after it typing its own character; one dropped committing nothing; and a dead key's going on past Shift.

static char typed_own[32], typed_finished[32], typed_controls[32], typed_cancelled[32], typed_dropped[32],
    typed_held[32];

static void type_all(void) {
    tap_with(KEY_LEFTSHIFT, KEY_H);
    tap(KEY_I);
    tap_with(KEY_LEFTSHIFT, KEY_1);
    tap_with(KEY_RIGHTALT, KEY_Q);
    // The second group, Russian's, locked.
    cog_xkbcommon.xkb_state_update_mask(state, 0, 0, 0, 0, 0, 1);
    tap(KEY_A);
    cog_xkbcommon.xkb_state_update_mask(state, 0, 0, 0, 0, 0, 0);
    read_typed(typed_own, sizeof typed_own);
    tap(KEY_APOSTROPHE);
    tap(KEY_E);
    tap(KEY_RIGHTMETA);
    tap(KEY_O);
    tap(KEY_C);
    read_typed(typed_finished, sizeof typed_finished);
    tap(KEY_ENTER);
    tap(KEY_BACKSPACE);
    tap(KEY_TAB);
    tap(KEY_ESC);
    tap_with(KEY_LEFTCTRL, KEY_A);
    read_typed(typed_controls, sizeof typed_controls);
    tap(KEY_RIGHTMETA);
    tap(KEY_O);
    tap(KEY_1);
    tap(KEY_X);
    read_typed(typed_cancelled, sizeof typed_cancelled);
    tap(KEY_APOSTROPHE);
    cog_linux_drop_composition();
    tap(KEY_E);
    read_typed(typed_dropped, sizeof typed_dropped);
    // A dead key's sequence goes on past Shift held for the letter it ends with.
    tap(KEY_APOSTROPHE);
    tap_with(KEY_LEFTSHIFT, KEY_E);
    read_typed(typed_held, sizeof typed_held);
}

TEST_CHILD(compose_types_on_us_international) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing("en_US.UTF-8", nullptr, nullptr);
    CHECK(started);
    if (started) type_all();
    remove_home();
    CHECK_EQ_STR("Hi!äф", typed_own);
    CHECK_EQ_STR("é©", typed_finished);
    CHECK_EQ_STR("", typed_controls);
    CHECK_EQ_STR("x", typed_cancelled);
    CHECK_EQ_STR("e", typed_dropped);
    CHECK_EQ_STR("É", typed_held);
}

TEST(linux_compose_types_a_keys_own_character_finishes_dead_keys_and_compose_sequences_and_types_no_control_or_cancelled_one) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(compose_types_on_us_international, &child);
    check_child(&child);
}

// The user's ~/.XCompose: its own sequence, and the locale's through its include.

static char typed_from_xcompose[32];

TEST_CHILD(compose_reads_xcompose) {
    cog_plugin_register_builtins();
    test_get_apis();
    bool started = start_typing("en_US.UTF-8", nullptr, nullptr) &&
                   write_xcompose("include \"%L\"\n<Multi_key> <c> <o> <g> : \"⚙\"\n");
    CHECK(started);
    if (started) {
        tap(KEY_RIGHTMETA);
        tap(KEY_C);
        tap(KEY_O);
        tap(KEY_G);
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        read_typed(typed_from_xcompose, sizeof typed_from_xcompose);
    }
    remove_home();
    CHECK_EQ_STR("⚙é", typed_from_xcompose);
}

TEST(linux_compose_reads_the_users_xcompose_beside_the_locales_sequences_it_includes) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(compose_reads_xcompose, &child);
    check_child(&child);
}

// The locale from LC_ALL, LC_CTYPE, then LANG: one with no Compose table where it counts, so keys type their own
// characters, a dead key nothing, and that is logged once, naming the locale.

static char typed_without_table[32];

static void type_without_table(const char *locale_all, const char *locale_ctype, const char *lang) {
    bool started = start_typing(locale_all, locale_ctype, lang);
    CHECK(started);
    if (started) {
        tap(KEY_APOSTROPHE);
        tap(KEY_E);
        tap(KEY_RIGHTMETA);
        tap(KEY_O);
        tap(KEY_C);
        read_typed(typed_without_table, sizeof typed_without_table);
    }
    remove_home();
    CHECK_EQ_STR("eoc", typed_without_table);
}

TEST_CHILD(compose_locale_from_lc_all) {
    cog_plugin_register_builtins();
    test_get_apis();
    type_without_table("cog-no-such-locale", "en_US.UTF-8", "en_US.UTF-8");
}

TEST_CHILD(compose_locale_from_lc_ctype) {
    cog_plugin_register_builtins();
    test_get_apis();
    type_without_table("", "cog-no-such-locale", "en_US.UTF-8");
}

TEST_CHILD(compose_locale_from_lang) {
    cog_plugin_register_builtins();
    test_get_apis();
    type_without_table(nullptr, nullptr, "cog-no-such-locale");
}

// How many times text is in output.
static int count_in(const char *output, const char *text) {
    int count = 0;
    for (const char *at = strstr(output, text); at; at = strstr(at + 1, text)) count++;
    return count;
}

static void check_typed_without_table(struct test_child *child) {
    CHECK_EQ_INT(0, child->exit_code);
    CHECK_EQ_INT(1, count_in(child->output, "WARN: keyboard: keys type their own characters, since xkbcommon has no "
                                            "Compose table for \"cog-no-such-locale\""));
    CHECK_EQ_INT(1, count_in(child->output, "keyboard:"));
}

TEST(linux_compose_reads_the_locale_from_lc_all_first_and_with_no_table_types_each_keys_own_character_logging_it_once) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(compose_locale_from_lc_all, &child);
    check_typed_without_table(&child);
}

TEST(linux_compose_reads_the_locale_from_lc_ctype_where_lc_all_is_empty) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(compose_locale_from_lc_ctype, &child);
    check_typed_without_table(&child);
}

TEST(linux_compose_reads_the_locale_from_lang_where_neither_lc_all_nor_lc_ctype_is_set) {
    SKIP_WITHOUT_TYPING();
    struct test_child child;
    SPAWN(compose_locale_from_lang, &child);
    check_typed_without_table(&child);
}

#endif
