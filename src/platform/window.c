// The window's state shared by every system: the setters ask for the window from any thread, each system's
// begin_frame opens it on the main thread, and the update reads it from the snapshot taken as it starts (api.md,
// Window; architecture.md, Window; platform.h). Applying the setters' values comes with each system's window code.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <stdlib.h>

static struct {
    // Atomics.
    bool wanted;  // a setter was called
    bool created; // the snapshot's
    // The main thread's.
    bool open;
} window;

const char *cog_window_failure;

// Every setter asks for the window, which the first opens.
static void want(void) {
    __atomic_store_n(&window.wanted, true, __ATOMIC_RELEASE);
}

void cog_set_window_title(const char *) {
    want();
}

void cog_set_window_size(cog_size) {
    want();
}

void cog_set_window_min_size(cog_size) {
    want();
}

void cog_set_window_resizable(bool) {
    want();
}

void cog_set_window_fullscreen(bool) {
    want();
}

void cog_set_window_orientation(cog_orientation) {
    want();
}

bool cog_is_window_created(void) {
    return __atomic_load_n(&window.created, __ATOMIC_ACQUIRE);
}

void cog_window_open_if_wanted(const char *(*open)(void)) {
    if (window.open || !__atomic_load_n(&window.wanted, __ATOMIC_ACQUIRE)) return;
    const char *reason = cog_window_failure ? cog_window_failure : open();
    if (reason) {
        cog_log(COG_LOG_ERROR, "cog_run: the window cannot be made: %s", reason);
        exit(1);
    }
    window.open = true;
}

bool cog_window_is_open(void) {
    return window.open;
}

void cog_window_snapshot(void) {
    __atomic_store_n(&window.created, window.open, __ATOMIC_RELEASE);
}
