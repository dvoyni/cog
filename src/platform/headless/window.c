// Headless platform's virtual window: base's records of what the setters ask, applied as each frame begins to a state
// no system holds (architecture.md, Headless platform and Window; headless.h).
//
// It takes what a desktop's window would of its size, minimum size and fullscreen, on every system alike; the title,
// resizability, orientation, cursor and text input change nothing in its state. What a test injects, base reports as on
// builtin, over the same state.

#include "platform/headless/headless.h"
#include "cog.h"

constexpr cog_size size_without_window = {1280, 720};
constexpr float refresh_rate = 60;

// The main thread's.
static struct {
    bool resize_waits;   // a size or a minimum asked is not applied yet, as in fullscreen
    cog_size asked_size; // the size that waits; {0, 0} for the window's own
    cog_size min_size;
    bool lock_asked; // held while the window has focus
} window;

// Changes the state as asked. A size and a minimum wait until the window leaves fullscreen, but for the size it opens
// at; nothing else asked touches the size, which a test may have injected below the minimum.
static void change_state(cog_window_state *state, const cog_window_changes *changes) {
    if (changes->size.w) window.asked_size = changes->size;
    if (changes->min_size.w) window.min_size = changes->min_size;
    if (changes->fullscreen_set) state->fullscreen = changes->fullscreen;
    if (changes->cursor_locked_set) window.lock_asked = changes->cursor_locked;
    window.resize_waits |= changes->size.w || changes->min_size.w;
    if (!window.resize_waits || (state->fullscreen && state->size.w)) return;
    cog_size size = window.asked_size.w ? window.asked_size : state->size;
    window.resize_waits = false;
    window.asked_size = (cog_size){};
    if (size.w < window.min_size.w) size.w = window.min_size.w;
    if (size.h < window.min_size.h) size.h = window.min_size.h;
    if (size.w == state->size.w && size.h == state->size.h) return;
    state->size = size;
    state->safe_area = (cog_rect){0, 0, (float)size.w, (float)size.h};
}

static const char *open_window(const cog_window_changes *changes) {
    cog_window_state state = {.focused = true, .scale = 1};
    change_state(&state, changes);
    cog_window_report(&state);
    // Only now, so that nothing renders without a window.
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
    if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
    cog_loop_open_offscreen(platform_window_reported_size);
    return nullptr;
}

static void apply_window_changes(const cog_window_changes *changes) {
    cog_window_state state = *cog_window_reported();
    change_state(&state, changes);
    cog_window_report(&state);
}

void cog_platform_headless_begin_frame(void) {
    cog_window_begin_virtual_frame(open_window, apply_window_changes);
    bool is_open = cog_window_is_open();
    const cog_window_state *state = cog_window_reported();
    cog_display_report(&(cog_display_state){is_open ? state->size : size_without_window, refresh_rate});
    cog_window_report_cursor_locked(is_open && window.lock_asked && state->focused);
}
