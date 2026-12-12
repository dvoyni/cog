// The window's state shared by every system: the setters record the changes asked from any thread, each system's
// begin_frame opens the window with them, its defaults filled in, and applies those asked later on the main thread, and
// the update reads the state the system reported from the snapshot taken as it starts (api.md, Window; architecture.md, Window; platform.h).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

constexpr cog_size open_size = {1280, 720};

static struct {
    cog_mutex lock;             // guards the changes and the snapshot
    bool wanted;                // an atomic: a setter was called
    cog_window_changes changes; // under the lock; its title from cog_alloc, owned here
    struct {
        bool created;
        cog_window_state state;
    } snapshot; // under the lock
    // The main thread's.
    bool open;
    char *taken_title;      // the title the last take gave, freed at the next
    cog_window_state state; // as the system last reported
} window;

const char *cog_window_failure;

// Records a change, which asks for the window too: apply sets its field in window.changes.
#define CHANGE(apply)                                                                                                  \
    do {                                                                                                               \
        cog_mutex_lock(&window.lock);                                                                                  \
        apply;                                                                                                         \
        cog_mutex_unlock(&window.lock);                                                                                \
        __atomic_store_n(&window.wanted, true, __ATOMIC_RELEASE);                                                      \
    } while (0)

void cog_set_window_title(const char *title) {
    if (!title) {
        cog_fail_at_call(__func__, "title is NULL");
        return;
    }
    size_t size = strlen(title) + 1;
    char *copy = cog_alloc(size);
    memcpy(copy, title, size);
    char *replaced;
    CHANGE((replaced = (char *)window.changes.title, window.changes.title = copy));
    cog_free(replaced);
}

// Whether both of size's sides are more than 0; if not, fails call.
static bool size_ok(const char *call, cog_size size) {
    if (size.w > 0 && size.h > 0) return true;
    cog_fail_at_call(call, "{%" PRId32 ", %" PRId32 "}: a side is 0 or less", size.w, size.h);
    return false;
}

void cog_set_window_size(cog_size size) {
    if (size_ok(__func__, size)) CHANGE(window.changes.size = size);
}

void cog_set_window_min_size(cog_size size) {
    if (size_ok(__func__, size)) CHANGE(window.changes.min_size = size);
}

void cog_set_window_resizable(bool resizable) {
    CHANGE((window.changes.resizable_set = true, window.changes.resizable = resizable));
}

void cog_set_window_fullscreen(bool fullscreen) {
    CHANGE((window.changes.fullscreen_set = true, window.changes.fullscreen = fullscreen));
}

// Ignored on desktop, and until the mobile systems' window code, everywhere; it still asks for the window.
void cog_set_window_orientation(cog_orientation) {
    __atomic_store_n(&window.wanted, true, __ATOMIC_RELEASE);
}

// The snapshot, read whole under the lock.
static typeof(window.snapshot) snapshot(void) {
    cog_mutex_lock(&window.lock);
    typeof(window.snapshot) taken = window.snapshot;
    cog_mutex_unlock(&window.lock);
    return taken;
}

bool cog_is_window_created(void) {
    return snapshot().created;
}

cog_size cog_get_window_size(void) {
    return snapshot().state.size;
}

bool cog_is_window_fullscreen(void) {
    return snapshot().state.fullscreen;
}

// Takes the changes asked since the last take into *changes, leaving none: false when there are none.
static bool take_changes(cog_window_changes *changes) {
    cog_free(window.taken_title);
    cog_mutex_lock(&window.lock);
    *changes = window.changes;
    window.changes = (cog_window_changes){};
    cog_mutex_unlock(&window.lock);
    window.taken_title = (char *)changes->title;
    return changes->title || changes->size.w || changes->min_size.w || changes->resizable_set ||
           changes->fullscreen_set;
}

void cog_window_begin_frame(const char *(*open)(const cog_window_changes *),
                            void (*apply)(const cog_window_changes *)) {
    cog_window_changes changes;
    if (window.open) {
        if (take_changes(&changes)) apply(&changes);
        return;
    }
    if (!__atomic_load_n(&window.wanted, __ATOMIC_ACQUIRE)) return;
    take_changes(&changes);
    if (!changes.size.w) changes.size = open_size;
    if (!changes.resizable_set) changes.resizable_set = changes.resizable = true;
    const char *reason = cog_window_failure ? cog_window_failure : open(&changes);
    if (reason) {
        cog_log(COG_LOG_ERROR, "cog_run: the window cannot be made: %s", reason);
        exit(1);
    }
    window.open = true;
}

bool cog_window_is_open(void) {
    return window.open;
}

void cog_window_report(const cog_window_state *state) {
    window.state = *state;
}

void cog_window_snapshot(void) {
    cog_mutex_lock(&window.lock);
    window.snapshot.created = window.open;
    window.snapshot.state = window.state;
    cog_mutex_unlock(&window.lock);
}
