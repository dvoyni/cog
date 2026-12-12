// What tests of cog_run share. cog_run runs once per process, so each test runs its body in a child, whose window
// stays brief: the updates it counts, the time it gives up on a hang, and its output; and on macOS, whether this
// process may open windows.

#pragma once

#include "cog.h"
#include "test.h"

#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// Each update's number, from 0, and the time cog_run gives up on a test that never quits, a guard against a hang.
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

#include <dlfcn.h>

// Whether this process may open windows: a login session with the window server, which a process started over SSH
// lacks. CoreGraphics' call, looked up since AppKit has loaded it but the tests do not link it.
static inline bool has_window_server(void) {
    const void *(*session)(void) = (const void *(*)(void))dlsym(RTLD_DEFAULT, "CGSessionCopyCurrentDictionary");
    return session && session();
}

#define SKIP_WITHOUT_WINDOW_SERVER()                                                                                   \
    do {                                                                                                               \
        if (!has_window_server()) SKIP("no window server session to open a window in");                               \
    } while (0)

// Where macOS gave a child's window no frame to draw, since it is occluded, as behind other windows or on a locked
// screen, the child prints this instead of failing, and SPAWN_DRAWN skips the test.
static const char never_drawn[] = "the window is occluded, so it was never drawn";

#define SPAWN_DRAWN(name, child)                                                                                       \
    do {                                                                                                               \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
        SPAWN(name, child);                                                                                            \
        if ((child)->exit_code == 0 && strstr((child)->output, never_drawn)) SKIP("%s", never_drawn);                  \
    } while (0)

#endif
