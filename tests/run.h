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

// Whether the line at `line` is one the system logged, not cog or the child: Apple's frameworks log through NSLog and
// CFLog to stderr where no terminal reads it, as macOS's Text Services Manager does while the layout switches or Caps
// Lock toggles, each line starting with the time and the process, such as "2026-12-13 09:32:32.200
// test-platform[10292:28752] TSM ...". cog's lines start with their level and a failed check's with its file, never so.
static inline bool is_system_log_line(const char *line) {
    for (const char *shape = "0000-00-00 00:00:00.000 "; *shape; shape++, line++)
        if (*shape == '0' ? *line < '0' || *line > '9' : *line != *shape) return false;
    line += strcspn(line, "[ \n");
    if (*line++ != '[') return false;
    size_t pid = strspn(line, "0123456789");
    if (!pid || line[pid] != ':') return false;
    line += pid + 1;
    size_t thread = strspn(line, "0123456789abcdefABCDEF");
    return thread && line[thread] == ']' && line[thread + 1] == ' ';
}

// The child's output after the version's line, which its failures write, with the lines the system logged dropped
// from it.
static inline const char *after_version(struct test_child *child) {
    char *rest = strchr(child->output, '\n');
    rest = rest ? rest + 1 : child->output;
    char *kept = rest;
    for (const char *line = rest; *line;) {
        size_t length = strcspn(line, "\n");
        if (line[length] == '\n') length++;
        if (!is_system_log_line(line)) {
            memmove(kept, line, length);
            kept += length;
        }
        line += length;
    }
    *kept = '\0';
    return rest;
}

// A child that wrote nothing but the version's line and what the system logged, and exited with 0.
static inline void check_child(struct test_child *child) {
    CHECK_EQ_STR("", after_version(child));
    CHECK_EQ_INT(0, child->exit_code);
}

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
// nor X11's; Windows' tests run in a desktop session, which shows every window. The other systems' tests open none.
static inline const char *why_no_window_is_shown(void) {
#if defined(_WIN32)
    return nullptr;
#elif defined(__linux__) && !defined(__ANDROID__)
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
// failing, and SPAWN_DRAWN skips the test; on GitHub Actions the test's checks of the child's output fail on it. On
// macOS a windowed test's window floats above other applications' windows, so only another floating window covers it,
// such as another test's, which opens at the same place where test programs run side by side.
static const char never_drawn[] = "the window is occluded, so it was never drawn";

#define SPAWN_DRAWN(name, child)                                                                                       \
    do {                                                                                                               \
        const char *why_not_shown = why_no_window_is_shown();                                                          \
        if (why_not_shown) SKIP("%s", why_not_shown);                                                                  \
        SPAWN(name, child);                                                                                            \
        if ((child)->exit_code == 0 && strstr((child)->output, never_drawn) && !on_github_actions())                   \
            SKIP("%s", never_drawn);                                                                                   \
    } while (0)

// What the web lacks until each of its tickets lands, named by the guards and skips it lifts, so a ticket's builder
// finds them by its number: the instance, adapter and device with #1615, the canvas's surface with #1616, buffers,
// textures, samplers and their copies with #1617, shaders, bind group layouts and pipelines with #1618, passes, draws
// and readbacks with #1619, images decoded into textures with #1620, device loss with #1621, and with #1637 what no
// single ticket brings and wgpu-native's own internals. WEB_LACKS(ticket) is 1 on the web while it lacks them, for a
// guard leaving out of its build what cannot compile there; SKIP_IF_WEB_LACKS(ticket) skips a test there, naming what
// it lacks and the ticket.
#if defined(__wasm__)
#define WEB_LACKS(ticket) 1
#define WEB_LACKS_1615 "the instance, adapter and device"
#define WEB_LACKS_1616 "the canvas's surface"
#define WEB_LACKS_1617 "GPU buffers, textures, samplers and their copies"
#define WEB_LACKS_1618 "shaders, bind group layouts and pipelines"
#define WEB_LACKS_1619 "passes, draws and readbacks"
#define WEB_LACKS_1620 "images decoded into textures"
#define WEB_LACKS_1621 "device loss"
#define WEB_LACKS_1637 "what more than one ticket brings: the GPU with audio, or decoded images with shaders"
#define SKIP_IF_WEB_LACKS(ticket) SKIP("the web lacks %s until #%s", WEB_LACKS_##ticket, #ticket)
#else
#define WEB_LACKS(ticket) 0
#define SKIP_IF_WEB_LACKS(ticket) ((void)0)
#endif
