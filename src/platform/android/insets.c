// The safe area on Android, from what CogActivity's insets listener tells: the window less the deeper of the display
// cutout's and the visible system bars' insets at each edge, in window pixels (architecture.md, Window; platform.h).
//
// The listener tells the insets on the UI thread, with the window's sizes they are for, and the main thread applies
// them once the window's size reported is one of theirs, since Android tells a turn's insets before its size: so a
// turn gives its resize and its safe area in the same update.

#include "platform/platform.h"
#include "cog.h"

#include <math.h>
#include <pthread.h>

// Held while the insets told are written or read. A pthread mutex, since the UI thread runs beside cog's thread in
// single-thread mode too.
static pthread_mutex_t told_lock = PTHREAD_MUTEX_INITIALIZER;
static cog_android_insets told_insets; // under told_lock: all zero, so the whole window, until the listener tells any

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

// Whether insets are for a window of size, not {0, 0}: where they are for none, or for it by either of their sizes.
static bool insets_fit(cog_android_insets insets, cog_size size) {
    return same_size(insets.window_size, (cog_size){}) || same_size(insets.window_size, size) ||
           same_size(insets.laid_out_size, size);
}

void cog_android_report_safe_area(void) {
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
    cog_rect last = state.safe_area;
    if (area.x == last.x && area.y == last.y && area.w == last.w && area.h == last.h) return;
    state.safe_area = area;
    cog_window_report(&state);
}
