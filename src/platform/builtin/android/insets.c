// The safe area and the on-screen keyboard's area on Android, from what CogActivity's insets listener tells: the window
// less the deeper of the display cutout's and the visible system bars' insets at each edge, and the strip at its bottom
// the keyboard's inset covers, in window pixels (architecture.md, Window; platform.h).
//
// The listener tells the insets on the UI thread, with the window's sizes they are for, and the main thread applies
// them once the window's size reported is one of theirs, since Android tells a turn's insets before its size: so a
// turn gives its resize, its safe area and its keyboard's area in the same update.

#include "platform/builtin/platform.h"
#include "cog.h"

#include <math.h>
#include <pthread.h>

// Held while the insets told are written or read. A pthread mutex, since the UI thread runs beside cog's thread in
// single-thread mode too.
static pthread_mutex_t told_lock = PTHREAD_MUTEX_INITIALIZER;
// Under told_lock: all zero, so the whole window safe and no keyboard, until the listener tells any.
static cog_android_insets told_insets;

// The main thread's: the insets told last that fitted a size reported.
static cog_android_insets applied_insets;

void cog_android_insets_told(const cog_android_insets *insets) {
    pthread_mutex_lock(&told_lock);
    told_insets = *insets;
    pthread_mutex_unlock(&told_lock);
}

static bool same_size(cog_size a, cog_size b) {
    return a.w == b.w && a.h == b.h;
}

static bool same_rect(cog_rect a, cog_rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

// Whether insets are for a window of size, not {0, 0}: where they are for none, or for it by either of their sizes.
static bool insets_fit(cog_android_insets insets, cog_size size) {
    return same_size(insets.window_size, (cog_size){}) || same_size(insets.window_size, size) ||
           same_size(insets.laid_out_size, size);
}

void cog_android_report_insets(void) {
    pthread_mutex_lock(&told_lock);
    cog_android_insets latest = told_insets;
    pthread_mutex_unlock(&told_lock);
    cog_window_state state = *cog_window_reported();
    // Before the window's first report, this one would be taken for it, and the first one for a resize.
    if (!state.size.w || !state.size.h) return;
    if (insets_fit(latest, state.size)) applied_insets = latest;
    // The deeper inset at each edge.
    float left = fmaxf(applied_insets.cutout.left, applied_insets.bars.left);
    float top = fmaxf(applied_insets.cutout.top, applied_insets.bars.top);
    float right = fmaxf(applied_insets.cutout.right, applied_insets.bars.right);
    float bottom = fmaxf(applied_insets.cutout.bottom, applied_insets.bars.bottom);
    cog_rect area = {left, top, fmaxf((float)state.size.w - left - right, 0),
                     fmaxf((float)state.size.h - top - bottom, 0)};
    float keyboard = applied_insets.keyboard_bottom;
    cog_rect keyboard_area =
        cog_window_cut_rect(state.size, (cog_rect){0, (float)state.size.h - keyboard, (float)state.size.w, keyboard});
    if (same_rect(area, state.safe_area) && same_rect(keyboard_area, state.keyboard_area)) return;
    state.safe_area = area;
    state.keyboard_area = keyboard_area;
    cog_window_report(&state);
}
