// The window's state shared by every system: the setters record the changes asked from any thread, each system's
// begin_frame opens the window with them, its defaults filled in, and applies those asked later on the main thread, and
// the update reads the state the system reported, and the display's, from the snapshot taken as it starts, but the
// cursor's shape, read as last set, a report that changes the size or the focus recording its event, and one losing
// focus releasing the input still down and asking the cursor's lock off (api.md, Window, Window events and lifecycle;
// architecture.md, Window, Window events and lifecycle, Input; base.h).

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

constexpr cog_size open_size = {1280, 720};

static struct {
    cog_mutex lock;             // guards the changes and the snapshot
    bool wanted;                // an atomic: a setter was called
    cog_window_changes changes; // under the lock; its title from core_api->alloc, owned here
    cog_cursor cursor;          // under the lock: the shape last set, which the take leaves
    cog_rect text_input_area;   // under the lock: the candidates' place last set, which the take leaves
    float text_input_caret_x;
    struct {
        bool created;
        cog_window_state state;
        cog_display_state display;
        bool cursor_locked;
    } snapshot; // under the lock
    // The main thread's.
    bool open;
    char *taken_title;      // the title the last take gave, freed at the next
    bool reported;          // the system has reported a state
    cog_window_state state;     // as the system last reported
    cog_display_state display; // likewise
    bool cursor_locked;        // likewise
} window;

const char *cog_window_failure;

// Records a change, which asks for the window too: apply sets its field in window.changes.
#define CHANGE(apply)                                                                                                  \
    do {                                                                                                               \
        RECORD(apply);                                                                                                 \
        __atomic_store_n(&window.wanted, true, __ATOMIC_RELEASE);                                                      \
    } while (0)

// Records a change without asking for the window, as the cursor's setters and text input's do.
#define RECORD(apply)                                                                                                  \
    do {                                                                                                               \
        core_api->mutex_lock(&window.lock);                                                                                  \
        apply;                                                                                                         \
        core_api->mutex_unlock(&window.lock);                                                                                \
    } while (0)

void platform_set_window_title(const char *title) {
    if (!title) {
        core_api->fail_at_call("platform_api->set_window_title", "title is NULL");
        return;
    }
    size_t size = strlen(title) + 1;
    char *copy = core_api->alloc(size);
    memcpy(copy, title, size);
    char *replaced;
    CHANGE((replaced = (char *)window.changes.title, window.changes.title = copy));
    core_api->free(replaced);
}

bool platform_size_ok(const char *call, cog_size size) {
    if (size.w > 0 && size.h > 0) return true;
    core_api->fail_at_call(call, "{%" PRId32 ", %" PRId32 "}: a side is 0 or less", size.w, size.h);
    return false;
}

void platform_set_window_size(cog_size size) {
    if (platform_size_ok("platform_api->set_window_size", size)) CHANGE(window.changes.size = size);
}

void platform_set_window_min_size(cog_size size) {
    if (platform_size_ok("platform_api->set_window_min_size", size)) CHANGE(window.changes.min_size = size);
}

void platform_set_window_resizable(bool resizable) {
    CHANGE((window.changes.resizable_set = true, window.changes.resizable = resizable));
}

void platform_set_window_fullscreen(bool fullscreen) {
    CHANGE((window.changes.fullscreen_set = true, window.changes.fullscreen = fullscreen));
}

// Ignored on desktop and the web, where it still asks for the window.
void platform_set_window_orientation(cog_orientation orientation) {
    if ((unsigned)orientation > COG_ORIENTATION_PORTRAIT) {
        core_api->fail_at_call("platform_api->set_window_orientation", "orientation %d is not a cog_orientation", (int)orientation);
        return;
    }
    CHANGE((window.changes.orientation_set = true, window.changes.orientation = orientation));
}

void platform_set_cursor(cog_cursor cursor) {
    if ((unsigned)cursor > COG_CURSOR_MOVE) {
        core_api->fail_at_call("platform_api->set_cursor", "cursor %d is not a cog_cursor", (int)cursor);
        return;
    }
    RECORD((window.changes.cursor_set = true, window.changes.cursor = window.cursor = cursor));
}

cog_cursor platform_get_cursor(void) {
    core_api->mutex_lock(&window.lock);
    cog_cursor cursor = window.cursor;
    core_api->mutex_unlock(&window.lock);
    return cursor;
}

void platform_set_cursor_visible(bool visible) {
    RECORD((window.changes.cursor_visible_set = true, window.changes.cursor_visible = visible));
}

void platform_set_cursor_locked(bool locked) {
    RECORD((window.changes.cursor_locked_set = true, window.changes.cursor_locked = locked));
}

void platform_set_text_input(cog_text_input kind) {
    if ((unsigned)kind > COG_TEXT_INPUT_PASSWORD) {
        core_api->fail_at_call("platform_api->set_text_input", "kind %d is not a cog_text_input", (int)kind);
        return;
    }
    RECORD((window.changes.text_input_set = true, window.changes.text_input = kind));
}

void platform_set_text_input_area(cog_rect area, float caret_x) {
    core_api->mutex_lock(&window.lock);
    cog_rect last = window.text_input_area;
    if (area.x != last.x || area.y != last.y || area.w != last.w || area.h != last.h ||
        caret_x != window.text_input_caret_x) {
        window.text_input_area = window.changes.text_input_area = area;
        window.text_input_caret_x = window.changes.text_input_caret_x = caret_x;
        window.changes.text_input_area_set = true;
    }
    core_api->mutex_unlock(&window.lock);
}

// The snapshot, read whole under the lock.
static typeof(window.snapshot) snapshot(void) {
    core_api->mutex_lock(&window.lock);
    typeof(window.snapshot) taken = window.snapshot;
    core_api->mutex_unlock(&window.lock);
    return taken;
}

bool platform_is_window_created(void) {
    return snapshot().created;
}

cog_size platform_get_window_size(void) {
    return snapshot().state.size;
}

bool platform_is_window_fullscreen(void) {
    return snapshot().state.fullscreen;
}

cog_rect platform_get_window_safe_area(void) {
    return snapshot().state.safe_area;
}

cog_rect cog_window_cut_rect(cog_size size, cog_rect rect) {
    float left = fminf(fmaxf(roundf(rect.x), 0), (float)size.w);
    float top = fminf(fmaxf(roundf(rect.y), 0), (float)size.h);
    float right = fminf(fmaxf(roundf(rect.x + rect.w), 0), (float)size.w);
    float bottom = fminf(fmaxf(roundf(rect.y + rect.h), 0), (float)size.h);
    if (right <= left || bottom <= top) return (cog_rect){};
    return (cog_rect){left, top, right - left, bottom - top};
}

cog_rect platform_get_window_keyboard_area(void) {
    return snapshot().state.keyboard_area;
}

bool platform_has_window_focus(void) {
    return snapshot().state.focused;
}

bool platform_is_window_minimized(void) {
    return snapshot().state.minimized;
}

float platform_get_window_scale(void) {
    return snapshot().state.scale;
}

cog_size platform_get_display_size(void) {
    return snapshot().display.size;
}

float platform_get_display_refresh_rate(void) {
    return snapshot().display.refresh_rate;
}

bool platform_is_cursor_locked(void) {
    return snapshot().cursor_locked;
}

// Takes the changes asked since the last take into *changes, leaving none: false when there are none.
static bool take_changes(cog_window_changes *changes) {
    core_api->free(window.taken_title);
    core_api->mutex_lock(&window.lock);
    *changes = window.changes;
    window.changes = (cog_window_changes){};
    core_api->mutex_unlock(&window.lock);
    window.taken_title = (char *)changes->title;
    return changes->title || changes->size.w || changes->min_size.w || changes->resizable_set ||
           changes->fullscreen_set || changes->orientation_set || changes->cursor_set || changes->cursor_visible_set ||
           changes->cursor_locked_set || changes->text_input_set || changes->text_input_area_set;
}

// Opens the window with the changes asked once a setter asked for it, or, once it is open, applies those asked since.
static void open_or_change(const char *(*open)(const cog_window_changes *), void (*apply)(const cog_window_changes *)) {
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
    if (reason) core_api->fail_engine("cog_run: the window cannot be made: %s", reason);
    window.open = true;
}

void cog_window_begin_frame(const char *(*open)(const cog_window_changes *),
                            void (*apply)(const cog_window_changes *)) {
    // Without gfx, nothing could draw into a window, so none opens.
    if (window.open || cog_loop_gfx_get()) open_or_change(open, apply);
}

void cog_window_begin_virtual_frame(const char *(*open)(const cog_window_changes *),
                                    void (*apply)(const cog_window_changes *)) {
    // cog_test_begin may have reported a state for a test with no window: the one it opens in is the first.
    if (!window.open) window.reported = false;
    open_or_change(open, apply);
}

bool cog_window_is_open(void) {
    return window.open;
}

void cog_window_report(const cog_window_state *state) {
    cog_window_state last = window.state;
    window.state = *state;
    if (!window.reported) {
        window.reported = true;
        return;
    }
    if (state->size.w != last.size.w || state->size.h != last.size.h)
        cog_event_record((cog_event){COG_EVENT_RESIZE, .size = state->size});
    if (state->focused == last.focused) return;
    cog_event_record((cog_event){COG_EVENT_FOCUS, .focused = state->focused});
    if (!state->focused) {
        cog_input_release_all();
        platform_set_cursor_locked(false);
    }
}

void cog_display_report(const cog_display_state *display) {
    window.display = *display;
}

void cog_window_report_cursor_locked(bool locked) {
    window.cursor_locked = locked;
}

const cog_window_state *cog_window_reported(void) {
    return &window.state;
}

cog_size platform_window_reported_size(void) {
    return window.state.size;
}

void cog_window_snapshot(void) {
    core_api->mutex_lock(&window.lock);
    window.snapshot.created = window.open;
    window.snapshot.state = window.state;
    window.snapshot.display = window.display;
    window.snapshot.cursor_locked = window.cursor_locked;
    core_api->mutex_unlock(&window.lock);
}
