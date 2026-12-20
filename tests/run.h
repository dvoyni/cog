// What tests of cog_run share. cog_run runs once per process, so each test runs its body in a child, whose window
// stays brief: the updates it counts and its output; and whether this process may open windows. A child waits for
// what it counts with no time limit: one that never quits hangs until CI's job times out.

#pragma once

#include "cog.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// The updates run so far, which each update callback counts as it starts: one less is its own number, from 0.
static uint64_t updates;

// The child's output after the version's line, which its failures write.
static inline const char *after_version(struct test_child *child) {
    char *rest = strchr(child->output, '\n');
    return rest ? rest + 1 : child->output;
}

// A child that wrote nothing but the version's line, and exited with 0.
static inline void check_child(struct test_child *child) {
    CHECK_EQ_STR("", after_version(child));
    CHECK_EQ_INT(0, child->exit_code);
}

// Skips a test of quitting on iOS, whose apps never quit themselves: there platform_api->quit does nothing.
#if TARGET_OS_IOS
#define SKIP_QUITTING_ON_IOS()                                                                                         \
    SKIP("platform_api->quit does nothing on iOS, whose apps never quit themselves, so cog_run never returns and platform_api->test_step " \
         "never returns false there")
#else
#define SKIP_QUITTING_ON_IOS()                                                                                         \
    do {                                                                                                               \
    } while (0)
#endif

// Whether this runs on GitHub Actions, whose runners are disposable: a test that would disturb the user's desktop runs
// there alone, and a window never drawn there fails rather than skips, since nothing covers it.
static inline bool on_github_actions(void) {
    const char *actions = getenv("GITHUB_ACTIONS");
    return actions && strcmp(actions, "true") == 0;
}

#if TARGET_OS_OSX

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>

// The window server's session, or NULL without one, as a process started over SSH has. CoreGraphics' call, looked up
// since AppKit has loaded it but the tests do not link it.
static inline CFDictionaryRef window_server_session(void) {
    CFDictionaryRef (*session)(void) = (CFDictionaryRef (*)(void))dlsym(RTLD_DEFAULT, "CGSessionCopyCurrentDictionary");
    return session ? session() : nullptr;
}

// Whether this process may open windows: a login session with the window server.
static inline bool has_window_server(void) {
    CFDictionaryRef session = window_server_session();
    if (session) CFRelease(session);
    return session;
}

// Why a window opened now could not be shown, NULL when it can: no window server, a locked screen, or a sleeping main
// display. A windowed cog_test_run waits until its window is shown, so it would wait for them to come back.
static inline const char *why_no_window_is_shown(void) {
    CFDictionaryRef session = window_server_session();
    if (!session) return "no window server session to open a window in";
    CFTypeRef locked = CFDictionaryGetValue(session, CFSTR("CGSSessionScreenIsLocked"));
    bool is_locked = locked && CFGetTypeID(locked) == CFBooleanGetTypeID() && CFBooleanGetValue(locked);
    CFRelease(session);
    if (is_locked) return "the screen is locked, so no window is shown";
    uint32_t (*main_display)(void) = (uint32_t (*)(void))dlsym(RTLD_DEFAULT, "CGMainDisplayID");
    int (*asleep)(uint32_t) = (int (*)(uint32_t))dlsym(RTLD_DEFAULT, "CGDisplayIsAsleep");
    if (main_display && asleep && asleep(main_display())) return "the display sleeps, so no window is shown";
    return nullptr;
}

#else

// Why a window opened now could not be shown, NULL when it can: on Linux, no display server named, neither Wayland's
// nor X11's; Windows' tests run in a desktop session, which shows every window, and the web's in a page, whose canvas
// is the window; Android's run as plain executables through adb shell, which have no activity to show one in, and
// iOS's in processes the test program spawned in the Simulator, which are no app even where the program runs as one.
// The other systems' tests open none.
static inline const char *why_no_window_is_shown(void) {
#if defined(_WIN32) || defined(__wasm__)
    return nullptr;
#elif defined(__ANDROID__)
    return "a plain executable run through adb shell has no activity, so no window opens: only offscreen tests run";
#elif TARGET_OS_IOS
    return "a test's process spawned in the Simulator is no app, so no window opens: only offscreen tests run";
#elif defined(__linux__)
    const char *wayland = getenv("WAYLAND_DISPLAY"), *x11 = getenv("DISPLAY");
    if ((!wayland || !*wayland) && (!x11 || !*x11))
        return "neither WAYLAND_DISPLAY nor DISPLAY is set, so no window opens";
    return nullptr;
#else
    return "this system's tests open no window, only offscreen targets";
#endif
}

#endif

// Skips a test that opens a window where none can be shown: no window server, a locked screen or a sleeping display. A
// windowed cog_test_run waits until its window is shown, so it would wait for them to come back.
#define SKIP_WITHOUT_WINDOW_SERVER()                                                                                   \
    do {                                                                                                               \
        const char *no_window_ = why_no_window_is_shown();                                                             \
        if (no_window_) SKIP("%s", no_window_);                                                                        \
    } while (0)

// Where the system gave a child's window no frame to draw, since it is occluded, the child prints this instead of
// failing, and SPAWN_DRAWN skips the test, saying so, before any check of the child's output; on GitHub Actions it
// fails the test there, since a windowed test run shows its window before its body, so an occluded window is one
// something covers, such as the user's own floating window, which nothing does on a runner.
static const char never_drawn[] = "the window is occluded, so it was never drawn";

#define SPAWN_DRAWN(name, child)                                                                                       \
    do {                                                                                                               \
        const char *why_not_shown = why_no_window_is_shown();                                                          \
        if (why_not_shown) SKIP("%s", why_not_shown);                                                                  \
        SPAWN(name, child);                                                                                            \
        if ((child)->exit_code == 0 && strstr((child)->output, never_drawn)) {                                         \
            if (!on_github_actions()) SKIP("%s", never_drawn);                                                         \
            test_check(false, __FILE__, __LINE__, never_drawn);                                                        \
            return;                                                                                                    \
        }                                                                                                              \
    } while (0)

