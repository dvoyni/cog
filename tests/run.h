// What tests of cog_run share. cog_run runs once per process, so each test runs its body in a child, whose window
// stays brief: the updates it counts, the time it gives up, and its output; and on macOS, whether this process may
// open windows, and whether they are drawn.

#pragma once

#include "cog.h"
#include "test.h"

#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// Each update's number, from 0, and the time cog_run gives up on a test that never quits.
static uint64_t updates;
constexpr double give_up_after = 5;
static bool gave_up;

// Counts the update, and quits once the test has run too long. False then.
static inline bool count_update(void) {
    updates++;
    if (cog_get_time() < give_up_after) return true;
    gave_up = true;
    cog_quit();
    return false;
}

// The child's output after the version's line, which its failures write.
static inline const char *after_version(const struct test_child *child) {
    const char *rest = strchr(child->output, '\n');
    return rest ? rest + 1 : child->output;
}

// A child that wrote nothing but the version's line, and exited with 0.
static inline void check_child(struct test_child *child) {
    CHECK_EQ_STR("", after_version(child));
    CHECK_EQ_INT(0, child->exit_code);
}

#if TARGET_OS_OSX

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>

// Whether this process may open windows: a login session with the window server, which a process started over SSH
// lacks. CoreGraphics' call, looked up since AppKit has loaded it but the tests do not link it.
static inline CFDictionaryRef window_server_session(void) {
    CFDictionaryRef (*session)(void) = (CFDictionaryRef (*)(void))dlsym(RTLD_DEFAULT, "CGSessionCopyCurrentDictionary");
    return session ? session() : nullptr;
}

static inline bool has_window_server(void) {
    CFDictionaryRef session = window_server_session();
    if (session) CFRelease(session);
    return session;
}

// Whether the screen is locked, which occludes every window, so none is given a frame to draw.
static inline bool screen_is_locked(void) {
    CFDictionaryRef session = window_server_session();
    if (!session) return false;
    bool locked = CFDictionaryGetValue(session, CFSTR("CGSSessionScreenIsLocked")) == kCFBooleanTrue;
    CFRelease(session);
    return locked;
}

#define SKIP_WITHOUT_WINDOW_SERVER()                                                                                   \
    do {                                                                                                               \
        if (!has_window_server()) SKIP("no window server session to open a window in");                               \
    } while (0)

#define SKIP_WITHOUT_DRAWN_WINDOW()                                                                                    \
    do {                                                                                                               \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
        if (screen_is_locked()) SKIP("the screen is locked, so the window is never drawn");                            \
    } while (0)

#endif
