// Linux's keys on X11: evdev codes read as cog_keys, and under an X server, XTest's key events for every key read by
// their place, a tap between two steps, a held key's repeats with detectable autorepeat and without it, the labels of
// the layouts setxkbmap loads, the US labels without xkbcommon, a focus loss releasing what is down, and the text keys
// type while text input is on, through the locale's Compose sequences (api.md, Input; architecture.md, Input and
// Testing). cog_test_run runs once per process, so each engine test runs its body in a child.
//
// XTest's events and setxkbmap act on the X server as the user's own keyboard would, so those tests run only on CI's
// disposable runner, where GITHUB_ACTIONS is "true", under its own Xvfb. The test's connection and cog's are two
// clients of the server: XTest's events have been delivered once the test's XSync returns, and cog_x11_sync then reads
// them, for the next step to take.
//
// Each child unsets WAYLAND_DISPLAY, so its window is X11's under a Wayland compositor too.

// usleep, setenv and unsetenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "ibus_standin.h"
#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/linux/x11.h"

#include <X11/extensions/XTest.h>
#include <dlfcn.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

TEST(evdev_codes_read_as_the_keys_at_their_places_and_a_code_with_no_cog_key_as_unknown_on_x11_and_wayland) {
    CHECK_EQ_INT(COG_KEY_Q, cog_linux_key_of_evdev_code(KEY_Q));
    CHECK_EQ_INT(COG_KEY_W, cog_linux_key_of_evdev_code(KEY_W));
    CHECK_EQ_INT(COG_KEY_SEMICOLON, cog_linux_key_of_evdev_code(KEY_SEMICOLON));
    CHECK_EQ_INT(COG_KEY_INTL_BACKSLASH, cog_linux_key_of_evdev_code(KEY_102ND));
    CHECK_EQ_INT(COG_KEY_MENU, cog_linux_key_of_evdev_code(KEY_COMPOSE));
    CHECK_EQ_INT(COG_KEY_KP_ENTER, cog_linux_key_of_evdev_code(KEY_KPENTER));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_linux_key_of_evdev_code(KEY_RESERVED));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_linux_key_of_evdev_code(KEY_KPEQUAL));
    CHECK_EQ_INT(COG_KEY_UNKNOWN, cog_linux_key_of_evdev_code(cog_linux_evdev_code_count));
}

TEST(every_cog_key_but_unknown_has_an_evdev_code_for_x11_and_wayland) {
    bool has_code[COG_KEY_COUNT] = {};
    for (uint32_t code = 0; code < cog_linux_evdev_code_count; code++) has_code[cog_linux_key_of_evdev_code(code)] = true;
    char without_code[256] = "";
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        size_t length = strlen(without_code);
        if (!has_code[key])
            snprintf(without_code + length, sizeof without_code - length, "%s ", platform_api->key_get_label((cog_key)key));
    }
    CHECK_EQ_STR("", without_code);
}

// Under an X server: the test's own connection, and libXtst's and libX11's XKB calls the tests make.

static Display *test_connection;

static struct {
    typeof(XTestQueryExtension) *XTestQueryExtension;
    typeof(XTestFakeKeyEvent) *XTestFakeKeyEvent;
    typeof(XkbGetAutoRepeatRate) *XkbGetAutoRepeatRate;
    typeof(XkbSetAutoRepeatRate) *XkbSetAutoRepeatRate;
} test_x11;

// Whether setxkbmap can be run.
static bool has_setxkbmap(void) {
    return system("command -v setxkbmap >/dev/null 2>&1") == 0;
}

// Why XTest's keys cannot be posted here, NULL when they can; otherwise the test's connection is open, and stays open
// until the program ends, since an X server resets as its last client leaves.
static const char *why_no_x11_keys(void) {
    if (!on_github_actions()) return "posting keys acts on the X server as the user's keyboard, so it is left to CI";
    const char *why = cog_xlib_load();
    if (why) return why;
    const char *name = getenv("DISPLAY");
    if (!name || !*name) return "DISPLAY is not set, so no X11 window can open";
    if (!test_connection) test_connection = cog_xlib.XOpenDisplay(nullptr);
    if (!test_connection) return "the X11 display does not open, so no X11 window can";
    void *xtst = dlopen("libXtst.so.6", RTLD_NOW | RTLD_LOCAL), *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!xtst || !x11) return "libXtst.so.6 could not be loaded, so no key can be posted";
    test_x11.XTestQueryExtension = (typeof(XTestQueryExtension) *)dlsym(xtst, "XTestQueryExtension");
    test_x11.XTestFakeKeyEvent = (typeof(XTestFakeKeyEvent) *)dlsym(xtst, "XTestFakeKeyEvent");
    test_x11.XkbGetAutoRepeatRate = (typeof(XkbGetAutoRepeatRate) *)dlsym(x11, "XkbGetAutoRepeatRate");
    test_x11.XkbSetAutoRepeatRate = (typeof(XkbSetAutoRepeatRate) *)dlsym(x11, "XkbSetAutoRepeatRate");
    if (!test_x11.XTestQueryExtension || !test_x11.XTestFakeKeyEvent || !test_x11.XkbGetAutoRepeatRate ||
        !test_x11.XkbSetAutoRepeatRate)
        return "libXtst.so.6 or libX11.so.6 lacks a call the tests make";
    int event_base, error_base, major, minor;
    if (!test_x11.XTestQueryExtension(test_connection, &event_base, &error_base, &major, &minor))
        return "the X server has no XTest, so no key can be posted";
    return nullptr;
}

#define SKIP_WITHOUT_X11_KEYS()                                                                                        \
    do {                                                                                                               \
        const char *no_keys_ = why_no_x11_keys();                                                                      \
        if (no_keys_) SKIP("%s", no_keys_);                                                                            \
    } while (0)

#define SKIP_WITHOUT_SETXKBMAP()                                                                                       \
    do {                                                                                                               \
        SKIP_WITHOUT_X11_KEYS();                                                                                       \
        if (!has_setxkbmap()) SKIP("setxkbmap is not installed, so no layout can be loaded");                          \
    } while (0)

// The test's requests done, and every event they gave cog's connection read, for the next step to take.
static void sync_both(void) {
    cog_xlib.XSync(test_connection, False);
    cog_x11_sync();
}

// XTest's key of evdev code going down or up, read at the next step.
static void post_key(uint32_t code, bool down) {
    test_x11.XTestFakeKeyEvent(test_connection, code + cog_linux_xkb_keycode_offset, down, CurrentTime);
    sync_both();
}

// Loads layout into the server with setxkbmap: whether it did.
static bool load_layout(const char *layout) {
    char command[64];
    snprintf(command, sizeof command, "setxkbmap %s", layout);
    return system(command) == 0;
}

static void load_us_layout(void) {
    load_layout("us");
}

// A fake surface, so these tests make no GPU device, and updates, which take the snapshot the body reads after each
// step, and the focus each read.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static bool focused_in_update;

static void update_reading_focus(void *) {
    focused_in_update = platform_api->has_window_focus();
}

static int run_window(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_reading_focus, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

// Steps, the test's requests synced first, until done reads true, giving the server time between steps where it acts
// on its own, as it repeats a key: false if the engine quits first.
static bool step_until(bool (*done)(void)) {
    while (true) {
        sync_both();
        if (!platform_api->test_step()) return false;
        if (done()) return true;
        usleep(1000);
    }
}

static bool is_focused(void) {
    return focused_in_update;
}

static bool is_unfocused(void) {
    return !focused_in_update;
}

// In the child: its own connection, opened as its body starts, and the keyboard's focus put on cog's window, where
// XTest's keys then go: false where either fails.
static bool focus_cogs_window(void) {
    if (why_no_x11_keys()) return false;
    cog_xlib.XSetInputFocus(test_connection, cog_x11_window(), RevertToNone, CurrentTime);
    return step_until(is_focused);
}

// What a key read at the last step, as words.
static void describe(char *words, size_t size, cog_key key) {
    snprintf(words, size, "%s%s%s%s", platform_api->is_key_down(key) ? "down " : "", platform_api->is_key_pressed(key) ? "pressed " : "",
             platform_api->is_key_released(key) ? "released " : "", platform_api->is_key_repeated(key) ? "repeated " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

// Every key's evdev code plus 8 down, then up: the key down at the next step, then released and up.

static char misread[1024];

static void note_misread(cog_key key, const char *when) {
    char words[64];
    describe(words, sizeof words, key);
    size_t length = strlen(misread);
    snprintf(misread + length, sizeof misread - length, "%s %s: %s; ", platform_api->key_get_label(key), when, words);
}

static int body_posting_every_key(void *) {
    if (!focus_cogs_window()) return 1;
    for (uint32_t code = 0; code < cog_linux_evdev_code_count; code++) {
        cog_key key = cog_linux_key_of_evdev_code(code);
        if (key == COG_KEY_UNKNOWN) continue;
        post_key(code, true);
        platform_api->test_step();
        if (!platform_api->is_key_down(key) || !platform_api->is_key_pressed(key) || platform_api->is_key_released(key))
            note_misread(key, "after its press");
        post_key(code, false);
        platform_api->test_step();
        if (platform_api->is_key_down(key) || !platform_api->is_key_released(key)) note_misread(key, "after its release");
        // A lock key toggled back, as it was.
        if (key == COG_KEY_CAPS_LOCK || key == COG_KEY_NUM_LOCK || key == COG_KEY_SCROLL_LOCK) {
            post_key(code, true);
            post_key(code, false);
            platform_api->test_step();
        }
    }
    return 0;
}

TEST_CHILD(x11_keys_posts_every_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_posting_every_key));
    CHECK_EQ_STR("", misread);
}

// Whether a window manager runs: the root names its check window, as EWMH's managers do.
static bool has_window_manager(void) {
    Atom check = cog_xlib.XInternAtom(test_connection, "_NET_SUPPORTING_WM_CHECK", False), type;
    int format;
    unsigned long count, after;
    unsigned char *items = nullptr;
    cog_xlib.XGetWindowProperty(test_connection, DefaultRootWindow(test_connection), check, 0, 1, False, XA_WINDOW,
                                &type, &format, &count, &after, &items);
    bool has_manager = items && type == XA_WINDOW && count == 1;
    if (items) cog_xlib.XFree(items);
    return has_manager;
}

TEST(an_x11_xtest_key_of_every_keys_evdev_code_plus_8_reads_down_at_the_next_update_and_released_after_its_release) {
    SKIP_WITHOUT_X11_KEYS();
    if (has_window_manager()) SKIP("a window manager takes the keys it binds for itself, as openbox takes Print");
    struct test_child child;
    SPAWN(x11_keys_posts_every_key, &child);
    check_child(&child);
}

// A press and a release between two steps: pressed and released, not down.

static char read_tapped[64];

static int body_tapping(void *) {
    if (!focus_cogs_window()) return 1;
    post_key(KEY_SPACE, true);
    post_key(KEY_SPACE, false);
    platform_api->test_step();
    describe(read_tapped, sizeof read_tapped, COG_KEY_SPACE);
    return 0;
}

TEST_CHILD(x11_keys_taps) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_tapping));
    CHECK_EQ_STR("pressed released", read_tapped);
}

TEST(an_x11_xtest_press_and_release_between_two_steps_read_as_pressed_and_released_not_down) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_keys_taps, &child);
    check_child(&child);
}

// A key held past the repeat delay, shortened, and the server's repeats, with detectable autorepeat or, where the
// server refuses it, as a release and a press at once: down and pressed once, never released until its release, and
// repeated.

static uint32_t presses_while_held, releases_while_held, steps_not_down;
static char read_after_release[64];

// Counts what the held key read at the step just taken: whether it read repeated, or anything the checks fail on, for
// the steps to go on until either.
static bool count_held_until_repeated_or_misread(void) {
    presses_while_held += platform_api->is_key_pressed(COG_KEY_A);
    releases_while_held += platform_api->is_key_released(COG_KEY_A);
    steps_not_down += !platform_api->is_key_down(COG_KEY_A);
    return platform_api->is_key_repeated(COG_KEY_A) || presses_while_held > 1 || releases_while_held || steps_not_down;
}

static int body_holding(void *) {
    if (!focus_cogs_window()) return 1;
    unsigned delay, interval;
    test_x11.XkbGetAutoRepeatRate(test_connection, XkbUseCoreKbd, &delay, &interval);
    test_x11.XkbSetAutoRepeatRate(test_connection, XkbUseCoreKbd, 50, 20);
    post_key(KEY_A, true);
    bool stepped = step_until(count_held_until_repeated_or_misread);
    // A repeat taken at the next step too: never a press.
    stepped = stepped && step_until(count_held_until_repeated_or_misread);
    post_key(KEY_A, false);
    platform_api->test_step();
    describe(read_after_release, sizeof read_after_release, COG_KEY_A);
    test_x11.XkbSetAutoRepeatRate(test_connection, XkbUseCoreKbd, delay, interval);
    cog_xlib.XSync(test_connection, False);
    return stepped ? 0 : 2;
}

static void check_held(void) {
    CHECK_EQ_INT(0, run_window(body_holding));
    CHECK_EQ_UINT(1, presses_while_held);
    CHECK_EQ_UINT(0, releases_while_held);
    CHECK_EQ_UINT(0, steps_not_down);
    // A repeat may come in the step that takes the release.
    CHECK(strcmp("released", read_after_release) == 0 || strcmp("released repeated", read_after_release) == 0);
}

TEST_CHILD(x11_keys_holds_with_detectable_autorepeat) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    check_held();
}

TEST(an_x11_key_held_past_the_repeat_delay_reads_down_and_pressed_once_and_repeated_never_released_until_released) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_keys_holds_with_detectable_autorepeat, &child);
    check_child(&child);
}

// XkbSetDetectableAutoRepeat as a server refusing it answers.
static Bool refuse_detectable_autorepeat(Display *, Bool, Bool *supported) {
    if (supported) *supported = False;
    return False;
}

TEST_CHILD(x11_keys_holds_without_detectable_autorepeat) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK(!cog_xlib_load());
    cog_xlib.XkbSetDetectableAutoRepeat = refuse_detectable_autorepeat;
    check_held();
}

TEST(without_x11_detectable_autorepeat_a_held_keys_repeats_releases_and_presses_at_once_fold_into_repeats) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_keys_holds_without_detectable_autorepeat, &child);
    check_child(&child);
}

// The labels of the layout setxkbmap loads, at a later update: French's, then US's again; a key by its place still.

static bool is_labelled_french(void) {
    return strcmp(platform_api->key_get_label(COG_KEY_Q), "A") == 0;
}

static bool is_labelled_us(void) {
    return strcmp(platform_api->key_get_label(COG_KEY_Q), "Q") == 0;
}

static char french_labels[32], us_labels[32], read_q_on_french[64];

static void read_labels(char *labels, size_t size) {
    snprintf(labels, size, "%s %s %s", platform_api->key_get_label(COG_KEY_Q), platform_api->key_get_label(COG_KEY_W),
             platform_api->key_get_label(COG_KEY_SEMICOLON));
}

static int body_switching_layouts(void *) {
    if (!focus_cogs_window()) return 1;
    if (!load_layout("fr")) return 2;
    if (!step_until(is_labelled_french)) return 3;
    read_labels(french_labels, sizeof french_labels);
    post_key(KEY_Q, true);
    platform_api->test_step();
    describe(read_q_on_french, sizeof read_q_on_french, COG_KEY_Q);
    post_key(KEY_Q, false);
    if (!load_layout("us")) return 4;
    if (!step_until(is_labelled_us)) return 5;
    read_labels(us_labels, sizeof us_labels);
    return 0;
}

TEST_CHILD(x11_keys_switches_layouts) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_switching_layouts));
    CHECK_EQ_STR("A Z M", french_labels);
    CHECK_EQ_STR("down pressed", read_q_on_french);
    CHECK_EQ_STR("Q W ;", us_labels);
}

TEST(after_x11_setxkbmap_fr_the_labels_are_frenchs_at_a_later_update_with_the_q_keycode_still_q_and_after_us_uss) {
    SKIP_WITHOUT_SETXKBMAP();
    test_at_end(load_us_layout);
    struct test_child child;
    SPAWN(x11_keys_switches_layouts, &child);
    check_child(&child);
}

// Without xkbcommon, the US labels on the French layout, and one line logged.

static char labels_without_xkbcommon[32];

static int body_reading_labels(void *) {
    for (int i = 0; i < 3; i++) platform_api->test_step();
    read_labels(labels_without_xkbcommon, sizeof labels_without_xkbcommon);
    return 0;
}

TEST_CHILD(x11_keys_labels_without_xkbcommon) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    cog_xkbcommon_library = "libcog-test-no-such-library.so.0";
    CHECK_EQ_INT(0, run_window(body_reading_labels));
    CHECK_EQ_STR("Q W ;", labels_without_xkbcommon);
}

// How many times text is in output.
static int count_in(const char *output, const char *text) {
    int count = 0;
    for (const char *at = strstr(output, text); at; at = strstr(at + 1, text)) count++;
    return count;
}

TEST(without_xkbcommon_an_x11_window_gives_the_us_labels_on_the_french_layout_and_logs_it_once) {
    SKIP_WITHOUT_SETXKBMAP();
    test_at_end(load_us_layout);
    CHECK(load_layout("fr"));
    struct test_child child;
    SPAWN(x11_keys_labels_without_xkbcommon, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_INT(1, count_in(child.output, "WARN: keyboard: keys show their US labels, since "
                                           "libcog-test-no-such-library.so.0 could not be loaded: "));
    CHECK_EQ_INT(1, count_in(child.output, "keyboard:"));
}

// The focus moved away while a key is down: the key released at the update the loss is reported at. A window manager
// may hand the focus straight back, as openbox does when it goes to the root, so the loss is waited for as cog reports
// it, which the updates' focus can miss when the gain comes in the same read.

static bool focus_loss_reported, key_read_at_focus_loss;
static char read_on_focus_loss[64];

static void note_focus_loss(void *, bool focused) {
    if (!focused) focus_loss_reported = true;
}

// The update's focus, and D's state at the first update the loss was reported at.
static void update_reading_key_at_focus_loss(void *) {
    focused_in_update = platform_api->has_window_focus();
    if (!focus_loss_reported || key_read_at_focus_loss) return;
    describe(read_on_focus_loss, sizeof read_on_focus_loss, COG_KEY_D);
    key_read_at_focus_loss = true;
}

static bool has_key_been_read_at_focus_loss(void) {
    return key_read_at_focus_loss;
}

static int body_losing_focus(void *) {
    if (!focus_cogs_window()) return 1;
    post_key(KEY_D, true);
    platform_api->test_step();
    platform_api->on_window_focus(note_focus_loss, nullptr);
    platform_api->on_update(update_reading_key_at_focus_loss, nullptr);
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    if (!step_until(has_key_been_read_at_focus_loss)) return 2;
    post_key(KEY_D, false);
    return 0;
}

TEST_CHILD(x11_keys_loses_focus) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    CHECK_EQ_INT(0, run_window(body_losing_focus));
    CHECK_EQ_STR("released", read_on_focus_loss);
}

TEST(the_x11_windows_focus_moved_away_by_the_test_releases_a_key_still_down) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_keys_loses_focus, &child);
    check_child(&child);
}


// Typed text, while text input is on, through the locale's Compose sequences: XTest's keys typing their characters on
// the US layout, on US international its dead acute and with compose:ralt Right Alt's sequences; control keys and
// typing while it is off giving keys alone; a sequence cut off by text input turning off or the focus going committing
// nothing; and a held key's repeats typing again.

// Text input asked by the next update: -1 for nothing.
static int ask_text_input = -1;

static void update_typing(void *) {
    focused_in_update = platform_api->has_window_focus();
    if (ask_text_input < 0) return;
    text_input_api->set_text_input(ask_text_input ? COG_TEXT_INPUT_TEXT : COG_TEXT_INPUT_OFF);
    ask_text_input = -1;
}

// A window as run_window's, whose updates also ask for text input, typing through en_US.UTF-8's Compose table, and
// with WAYLAND_DISPLAY unset, so that it is X11's. Where keep_session_bus is false, there is no IBus to find: no
// session bus, no IBUS_ADDRESS and no address file, so that Compose types from the first key.
static int run_typing_window_with(cog_test_fn body, bool keep_session_bus) {
    unsetenv("WAYLAND_DISPLAY");
    setenv("LC_ALL", "en_US.UTF-8", 1);
    unsetenv("XCOMPOSEFILE");
    if (!keep_session_bus) {
        unsetenv("DBUS_SESSION_BUS_ADDRESS");
        setenv("XDG_RUNTIME_DIR", "/nonexistent/cog-x11-keys", 1);
    }
    unsetenv("IBUS_ADDRESS");
    setenv("XDG_CONFIG_HOME", "/nonexistent/cog-x11-keys", 1);
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_typing, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

static int run_typing_window(cog_test_fn body) {
    return run_typing_window_with(body, false);
}

// Text input asked through the update, then the step that applies it.
static void turn_text_input(bool enabled) {
    ask_text_input = enabled;
    platform_api->test_step();
    platform_api->test_step();
}

// The key of evdev code tapped, read at the next step.
static void tap_key(uint32_t code) {
    post_key(code, true);
    post_key(code, false);
}

// The keys of the US layout's rows, from the evdev code of each row's first, and with Shift.
static const struct {
    const char *characters, *shifted;
    uint32_t first_code;
} us_rows[] = {
    {"1234567890", "!@#$%^&*()", KEY_1},
    {"qwertyuiop", "QWERTYUIOP", KEY_Q},
    {"asdfghjkl", "ASDFGHJKL", KEY_A},
    {"zxcvbnm,./", "ZXCVBNM<>?", KEY_Z},
    {" ", " ", KEY_SPACE},
};

// Types text, of the characters us_rows holds, with XTest's keys as on the US layout.
static void type_on_us(const char *text) {
    for (; *text; text++)
        for (size_t row = 0; row < sizeof us_rows / sizeof *us_rows; row++) {
            const char *plain = strchr(us_rows[row].characters, *text), *shifted = strchr(us_rows[row].shifted, *text);
            if (!plain && !shifted) continue;
            uint32_t code = us_rows[row].first_code + (uint32_t)(plain ? plain - us_rows[row].characters
                                                                       : shifted - us_rows[row].shifted);
            if (!plain) post_key(KEY_LEFTSHIFT, true);
            tap_key(code);
            if (!plain) post_key(KEY_LEFTSHIFT, false);
            break;
        }
}

static void copy_text(char *text, size_t size) {
    snprintf(text, size, "%s", text_input_api->get_text_input());
}

// The text the last step's update read, appended to text.
static void append_text(char *text, size_t size) {
    size_t length = strlen(text);
    snprintf(text + length, size - length, "%s", text_input_api->get_text_input());
}

// Typed while on, then at the update after, and typed while off, with the keys still read.

static char typed_on[32], typed_after[32], typed_off[32];
static bool h_pressed_while_off;

static int body_typing_hello(void *) {
    if (!focus_cogs_window()) return 1;
    turn_text_input(true);
    type_on_us("Hello, world!");
    platform_api->test_step();
    copy_text(typed_on, sizeof typed_on);
    platform_api->test_step();
    copy_text(typed_after, sizeof typed_after);
    turn_text_input(false);
    type_on_us("Hello, world!");
    platform_api->test_step();
    copy_text(typed_off, sizeof typed_off);
    h_pressed_while_off = platform_api->is_key_pressed(COG_KEY_H);
    return 0;
}

TEST_CHILD(x11_text_types_hello) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window(body_typing_hello));
    CHECK_EQ_STR("Hello, world!", typed_on);
    CHECK_EQ_STR("", typed_after);
    CHECK_EQ_STR("", typed_off);
    CHECK(h_pressed_while_off);
}

TEST(x11_xtest_typing_with_text_input_on_gives_its_text_joined_at_the_next_update_gone_after_and_with_it_off_nothing) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_text_types_hello, &child);
    check_child(&child);
}

// Enter, Backspace, Tab, Escape and Ctrl+A: their keys, and no text.

static char typed_controls[32], controls_unpressed[64];

static int body_typing_controls(void *) {
    if (!focus_cogs_window()) return 1;
    turn_text_input(true);
    static const uint32_t codes[] = {KEY_ENTER, KEY_BACKSPACE, KEY_TAB, KEY_ESC};
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) tap_key(codes[i]);
    post_key(KEY_LEFTCTRL, true);
    tap_key(KEY_A);
    post_key(KEY_LEFTCTRL, false);
    platform_api->test_step();
    copy_text(typed_controls, sizeof typed_controls);
    static const cog_key keys[] = {COG_KEY_ENTER, COG_KEY_BACKSPACE, COG_KEY_TAB, COG_KEY_ESCAPE, COG_KEY_LEFT_CTRL,
                                   COG_KEY_A};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        size_t length = strlen(controls_unpressed);
        if (!platform_api->is_key_pressed(keys[i]))
            snprintf(controls_unpressed + length, sizeof controls_unpressed - length, "%s ",
                     platform_api->key_get_label(keys[i]));
    }
    return 0;
}

TEST_CHILD(x11_text_types_controls) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window(body_typing_controls));
    CHECK_EQ_STR("", typed_controls);
    CHECK_EQ_STR("", controls_unpressed);
}

TEST(x11_enter_backspace_tab_escape_and_ctrl_a_typed_with_text_input_on_give_their_keys_and_no_text) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_text_types_controls, &child);
    check_child(&child);
}

// A held key's repeats typing again: its text gathered over the steps until it reads repeated twice.

static char typed_held[64];
static uint32_t repeated_steps;

static bool gather_held_until_repeated_twice(void) {
    append_text(typed_held, sizeof typed_held);
    repeated_steps += platform_api->is_key_repeated(COG_KEY_A);
    return repeated_steps >= 2 || strlen(typed_held) >= sizeof typed_held - 8;
}

static int body_holding_a_key(void *) {
    if (!focus_cogs_window()) return 1;
    turn_text_input(true);
    unsigned delay, interval;
    test_x11.XkbGetAutoRepeatRate(test_connection, XkbUseCoreKbd, &delay, &interval);
    test_x11.XkbSetAutoRepeatRate(test_connection, XkbUseCoreKbd, 50, 20);
    post_key(KEY_A, true);
    bool stepped = step_until(gather_held_until_repeated_twice);
    post_key(KEY_A, false);
    test_x11.XkbSetAutoRepeatRate(test_connection, XkbUseCoreKbd, delay, interval);
    cog_xlib.XSync(test_connection, False);
    return stepped ? 0 : 2;
}

// Whether text is two or more of character and nothing else.
static bool is_repeated_character(const char *text, char character) {
    size_t length = strlen(text);
    return length >= 2 && strspn(text, (char[]){character, 0}) == length;
}

TEST_CHILD(x11_text_types_repeats) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window(body_holding_a_key));
    CHECK(is_repeated_character(typed_held, 'a'));
}

TEST(x11_a_key_held_with_text_input_on_types_again_at_each_repeat) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    SPAWN(x11_text_types_repeats, &child);
    check_child(&child);
}

// On US international, its dead acute then e; with compose:ralt, Right Alt then o and c; a sequence cut off by text
// input turning off, and one cut off by the focus going, committing nothing, the e after typing its own.

// Loads options, setxkbmap's arguments, and takes the keymap at the next step: the server has sent its events once
// setxkbmap has exited, and cog's connection has them once it syncs.
static bool load_keymap(const char *options) {
    if (!load_layout(options)) return false;
    sync_both();
    return platform_api->test_step();
}

// The US layout, its variant and options cleared.
static void load_plain_us_layout(void) {
    load_layout("-layout us -variant '' -option ''");
}

static char typed_dead_acute[32], typed_compose[32], typed_cut_by_off[32], typed_cut_by_focus[32];

static int body_composing(void *) {
    if (!focus_cogs_window()) return 1;
    turn_text_input(true);
    if (!load_keymap("-layout us -variant intl")) return 2;
    tap_key(KEY_APOSTROPHE);
    tap_key(KEY_E);
    platform_api->test_step();
    copy_text(typed_dead_acute, sizeof typed_dead_acute);
    tap_key(KEY_APOSTROPHE);
    platform_api->test_step();
    turn_text_input(false);
    turn_text_input(true);
    tap_key(KEY_E);
    platform_api->test_step();
    copy_text(typed_cut_by_off, sizeof typed_cut_by_off);
    tap_key(KEY_APOSTROPHE);
    platform_api->test_step();
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 3;
    if (!focus_cogs_window()) return 4;
    tap_key(KEY_E);
    platform_api->test_step();
    copy_text(typed_cut_by_focus, sizeof typed_cut_by_focus);
    if (!load_keymap("-layout us -variant intl -option compose:ralt")) return 5;
    tap_key(KEY_RIGHTALT);
    tap_key(KEY_O);
    tap_key(KEY_C);
    platform_api->test_step();
    copy_text(typed_compose, sizeof typed_compose);
    return 0;
}

TEST_CHILD(x11_text_composes) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window(body_composing));
    CHECK_EQ_STR("é", typed_dead_acute);
    CHECK_EQ_STR("e", typed_cut_by_off);
    CHECK_EQ_STR("e", typed_cut_by_focus);
    CHECK_EQ_STR("©", typed_compose);
}

TEST(x11_on_us_intl_dead_acute_then_e_types_e_acute_with_compose_ralt_right_alt_o_c_types_copyright_and_a_cut_off_one_nothing) {
    SKIP_WITHOUT_SETXKBMAP();
    test_at_end(load_plain_us_layout);
    struct test_child child;
    SPAWN(x11_text_composes, &child);
    check_child(&child);
}

// IBus, served by the stand-in on the session bus dbus-run-session gives: XTest's keys handed to ProcessKeyEvent with
// their keysyms, evdev codes and modifiers while text input is on, and the passed ones read as keys once IBus answers,
// typing their characters; none handed on once it is off; and the input context's focus following the window's.

// Steps, IBus's answers received first, until nothing is awaited of it.
static void settle_ibus(void) {
    do {
        cog_ibus_sync();
        platform_api->test_step();
    } while (cog_ibus_awaiting());
}

// From the last step on, steps, IBus's answers received first, until nothing is awaited of it, the text each update
// read gathered into text, and whether key read pressed in any of them into pressed: IBus may answer a key during the
// very step that read it, which reads it and types its text there.
static void gather_until_ibus_settles(char *text, size_t size, cog_key key, bool *pressed) {
    append_text(text, size);
    *pressed = platform_api->is_key_pressed(key);
    while (cog_ibus_awaiting()) {
        cog_ibus_sync();
        platform_api->test_step();
        append_text(text, size);
        *pressed = *pressed || platform_api->is_key_pressed(key);
    }
}

static char keys_handed_by_x11[256], typed_through_ibus[32], keys_after_off[256];
static bool h_pressed_once_passed, j_pressed_while_off;

static int body_handing_keys_to_ibus(void *) {
    if (!standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES)) return 3;
    if (!focus_cogs_window()) return 1;
    turn_text_input(true);
    settle_ibus();
    post_key(KEY_LEFTSHIFT, true);
    tap_key(KEY_H);
    post_key(KEY_LEFTSHIFT, false);
    platform_api->test_step();
    gather_until_ibus_settles(typed_through_ibus, sizeof typed_through_ibus, COG_KEY_H, &h_pressed_once_passed);
    standin_read(standin.keys, keys_handed_by_x11, sizeof keys_handed_by_x11);
    turn_text_input(false);
    // The FocusOut that turning text input off sends, with the window focused, answered.
    settle_ibus();
    tap_key(KEY_J);
    platform_api->test_step();
    j_pressed_while_off = platform_api->is_key_pressed(COG_KEY_J);
    standin_read(standin.keys, keys_after_off, sizeof keys_after_off);
    return 0;
}

TEST_CHILD(x11_ibus_hands_keys) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window_with(body_handing_keys_to_ibus, true));
    CHECK_EQ_STR("ffe1 2a 0;48 23 1;48 23 40000001;ffe1 2a 40000001;", keys_handed_by_x11);
    CHECK(h_pressed_once_passed);
    CHECK_EQ_STR("H", typed_through_ibus);
    CHECK_EQ_STR(keys_handed_by_x11, keys_after_off);
    CHECK(j_pressed_while_off);
}

TEST(x11_xtest_keys_with_text_input_on_reach_ibus_process_key_event_with_keysym_code_and_modifiers_and_none_while_off) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    RUN_UNDER_DBUS(x11_ibus_hands_keys, &child);
    check_child(&child);
}

// The candidate area's caret, a pixel wide, as IBus's input context gets it: in the root window's pixels, the window's
// place on the root added, as the server translates it.
static char locations_by_x11[64], location_expected[64];

static int body_placing_candidates(void *) {
    if (!standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES)) return 3;
    if (!focus_cogs_window()) return 1;
    text_input_api->set_text_input_area((cog_rect){20, 30, 100, 16}, 5);
    turn_text_input(true);
    settle_ibus();
    cog_ibus_sync();
    standin_read(standin.locations, locations_by_x11, sizeof locations_by_x11);
    int x = 0, y = 0;
    Window child;
    cog_xlib.XTranslateCoordinates(test_connection, cog_x11_window(), DefaultRootWindow(test_connection), 25, 30, &x,
                                   &y, &child);
    snprintf(location_expected, sizeof location_expected, "root %d %d 1 16;", x, y);
    return 0;
}

TEST_CHILD(x11_ibus_places_candidates) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window_with(body_placing_candidates, true));
    CHECK_EQ_STR(location_expected, locations_by_x11);
}

TEST(x11_ibus_input_context_gets_the_candidate_areas_caret_in_the_root_windows_pixels) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    RUN_UNDER_DBUS(x11_ibus_places_candidates, &child);
    check_child(&child);
}

// The window's focus as text input turns on, then each change cog reports, and what IBus's input context heard: its
// FocusIn as it is made while the window has the focus, then each change. A window manager may move the focus more
// often than the test does: openbox, seeing it go to the root, focuses nothing, then hands it back to the window, so
// the window can lose and gain it again around the test's own moves.
static char focus_seen_by_window[64], focus_seen_by_ibus[64];

static void note_window_focus(void *, bool focused) {
    size_t length = strlen(focus_seen_by_window);
    snprintf(focus_seen_by_window + length, sizeof focus_seen_by_window - length, "%s", focused ? "in " : "out ");
}

static bool has_window_lost_focus(void) {
    return strstr(focus_seen_by_window, "out ") != nullptr;
}

static int body_moving_focus_under_ibus(void *) {
    if (!standin_start(COG_IBUS_PORTAL_SERVICE, STANDIN_PASSES)) return 3;
    if (!focus_cogs_window()) return 1;
    note_window_focus(nullptr, platform_api->has_window_focus());
    platform_api->on_window_focus(note_window_focus, nullptr);
    turn_text_input(true);
    settle_ibus();
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    // The loss as cog reports it, which a window manager handing the focus straight back can hide from the updates.
    if (!step_until(has_window_lost_focus)) return 2;
    if (!focus_cogs_window()) return 4;
    cog_ibus_sync();
    standin_read(standin.focus, focus_seen_by_ibus, sizeof focus_seen_by_ibus);
    return 0;
}

TEST_CHILD(x11_ibus_follows_focus) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_typing_window_with(body_moving_focus_under_ibus, true));
    // The window lost the focus the test moved away, then gained it again.
    CHECK(strstr(focus_seen_by_window, "out in ") != nullptr);
    CHECK_EQ_STR(focus_seen_by_window, focus_seen_by_ibus);
}

TEST(x11_ibus_input_context_sees_focus_in_and_out_as_the_window_gains_and_loses_the_focus) {
    SKIP_WITHOUT_X11_KEYS();
    struct test_child child;
    RUN_UNDER_DBUS(x11_ibus_follows_focus, &child);
    check_child(&child);
}

#endif
