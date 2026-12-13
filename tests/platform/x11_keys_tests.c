// Linux's keys on X11: evdev codes read as cog_keys, and under an X server, XTest's key events for every key read by
// their place, a tap between two steps, a held key's repeats with detectable autorepeat and without it, the labels of
// the layouts setxkbmap loads, the US labels without xkbcommon, and a focus loss releasing what is down (api.md, Input;
// architecture.md, Input and Testing). cog_test_run runs once per process, so each engine test runs its body in a
// child.
//
// XTest's events and setxkbmap act on the X server as the user's own keyboard would, so those tests run only on CI's
// disposable runner, where GITHUB_ACTIONS is "true", under its own Xvfb. The test's connection and cog's are two
// clients of the server: XTest's events have been delivered once the test's XSync returns, and cog_x11_sync then reads
// them, for the next step to take.
//
// Each child unsets WAYLAND_DISPLAY, so its window is X11's under a Wayland compositor too.

// unsetenv and usleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "platform/linux/keyboard.h"
#include "platform/linux/x11.h"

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
            snprintf(without_code + length, sizeof without_code - length, "%s ", cog_key_get_label((cog_key)key));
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

// Whether this runs on GitHub Actions, whose disposable runner the test may post keys on.
static bool on_github_actions(void) {
    const char *actions = getenv("GITHUB_ACTIONS");
    return actions && strcmp(actions, "true") == 0;
}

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
    focused_in_update = cog_has_window_focus();
}

static int run_window(cog_test_fn body) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_on_update(update_reading_focus, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

// Steps, the test's requests synced first, until done reads true, giving the server time between steps where it acts
// on its own, as it repeats a key: false if the engine quits first.
static bool step_until(bool (*done)(void)) {
    while (true) {
        sync_both();
        if (!cog_test_step()) return false;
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
    snprintf(words, size, "%s%s%s%s", cog_is_key_down(key) ? "down " : "", cog_is_key_pressed(key) ? "pressed " : "",
             cog_is_key_released(key) ? "released " : "", cog_is_key_repeated(key) ? "repeated " : "");
    size_t length = strlen(words);
    if (length) words[length - 1] = 0;
}

// Every key's evdev code plus 8 down, then up: the key down at the next step, then released and up.

static char misread[1024];

static void note_misread(cog_key key, const char *when) {
    char words[64];
    describe(words, sizeof words, key);
    size_t length = strlen(misread);
    snprintf(misread + length, sizeof misread - length, "%s %s: %s; ", cog_key_get_label(key), when, words);
}

static int body_posting_every_key(void *) {
    if (!focus_cogs_window()) return 1;
    for (uint32_t code = 0; code < cog_linux_evdev_code_count; code++) {
        cog_key key = cog_linux_key_of_evdev_code(code);
        if (key == COG_KEY_UNKNOWN) continue;
        post_key(code, true);
        cog_test_step();
        if (!cog_is_key_down(key) || !cog_is_key_pressed(key) || cog_is_key_released(key))
            note_misread(key, "after its press");
        post_key(code, false);
        cog_test_step();
        if (cog_is_key_down(key) || !cog_is_key_released(key)) note_misread(key, "after its release");
        // A lock key toggled back, as it was.
        if (key == COG_KEY_CAPS_LOCK || key == COG_KEY_NUM_LOCK || key == COG_KEY_SCROLL_LOCK) {
            post_key(code, true);
            post_key(code, false);
            cog_test_step();
        }
    }
    return 0;
}

TEST_CHILD(x11_keys_posts_every_key) {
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
    cog_test_step();
    describe(read_tapped, sizeof read_tapped, COG_KEY_SPACE);
    return 0;
}

TEST_CHILD(x11_keys_taps) {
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
    presses_while_held += cog_is_key_pressed(COG_KEY_A);
    releases_while_held += cog_is_key_released(COG_KEY_A);
    steps_not_down += !cog_is_key_down(COG_KEY_A);
    return cog_is_key_repeated(COG_KEY_A) || presses_while_held > 1 || releases_while_held || steps_not_down;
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
    cog_test_step();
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
    return strcmp(cog_key_get_label(COG_KEY_Q), "A") == 0;
}

static bool is_labelled_us(void) {
    return strcmp(cog_key_get_label(COG_KEY_Q), "Q") == 0;
}

static char french_labels[32], us_labels[32], read_q_on_french[64];

static void read_labels(char *labels, size_t size) {
    snprintf(labels, size, "%s %s %s", cog_key_get_label(COG_KEY_Q), cog_key_get_label(COG_KEY_W),
             cog_key_get_label(COG_KEY_SEMICOLON));
}

static int body_switching_layouts(void *) {
    if (!focus_cogs_window()) return 1;
    if (!load_layout("fr")) return 2;
    if (!step_until(is_labelled_french)) return 3;
    read_labels(french_labels, sizeof french_labels);
    post_key(KEY_Q, true);
    cog_test_step();
    describe(read_q_on_french, sizeof read_q_on_french, COG_KEY_Q);
    post_key(KEY_Q, false);
    if (!load_layout("us")) return 4;
    if (!step_until(is_labelled_us)) return 5;
    read_labels(us_labels, sizeof us_labels);
    return 0;
}

TEST_CHILD(x11_keys_switches_layouts) {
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
    for (int i = 0; i < 3; i++) cog_test_step();
    read_labels(labels_without_xkbcommon, sizeof labels_without_xkbcommon);
    return 0;
}

TEST_CHILD(x11_keys_labels_without_xkbcommon) {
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

// The focus moved away while a key is down: the key released at the update the loss shows at.

static char read_on_focus_loss[64];

static int body_losing_focus(void *) {
    if (!focus_cogs_window()) return 1;
    post_key(KEY_D, true);
    cog_test_step();
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 2;
    describe(read_on_focus_loss, sizeof read_on_focus_loss, COG_KEY_D);
    post_key(KEY_D, false);
    return 0;
}

TEST_CHILD(x11_keys_loses_focus) {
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

#endif
