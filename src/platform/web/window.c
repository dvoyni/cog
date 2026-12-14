// The canvas as the window on the web (architecture.md, Window, Window events and lifecycle): its pixels are its box
// times the device pixel ratio, measured as each frame begins, which keeps the canvas's own size at them, so a change
// of the page's layout or of the ratio is a resize; the window's size sizes the box; the scale is the ratio; the title
// is the page's; focus is the page's, as its focus and blur events tell. The minimum size, resizability and
// orientation are ignored, and the safe area is the whole canvas.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <string.h>

#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// cog.js's: whether the browser offers WebGPU, which the canvas needs, and whether the page has focus now.
COG_JS("has_webgpu") bool cog_web_has_webgpu(void);
COG_JS("page_has_focus") bool cog_web_page_has_focus(void);

// cog.js's: the canvas's box times the device pixel ratio now, rounded, written into *pixels, the canvas's own width
// and height set to it; gives the ratio.
COG_JS("measure_canvas") double cog_web_measure_canvas(cog_size *pixels);

// cog.js's: sizes the canvas's box to w by h pixels at the device pixel ratio now.
COG_JS("size_canvas") void cog_web_size_canvas(int32_t w, int32_t h);

// cog.js's: the page's title, length bytes of UTF-8.
COG_JS("set_page_title") void cog_web_set_page_title(const char *title, size_t length);

// Reports the canvas as measured now, focused as given.
static void report_canvas(bool focused) {
    cog_size pixels;
    float scale = (float)cog_web_measure_canvas(&pixels);
    cog_window_report(&(cog_window_state){
        .size = pixels,
        .focused = focused,
        .scale = scale,
        .safe_area = {0, 0, (float)pixels.w, (float)pixels.h},
    });
}

static void apply_window_changes(const cog_window_changes *changes) {
    if (changes->size.w) cog_web_size_canvas(changes->size.w, changes->size.h);
    if (changes->title) cog_web_set_page_title(changes->title, strlen(changes->title));
    if (changes->text_input_set) cog_web_set_text_input(changes->text_input);
}

// Without WebGPU the canvas cannot be drawn to. Once open, gfx asks for its device, unless a test put its own frames
// in place.
static const char *open_window(const cog_window_changes *changes) {
    if (!cog_web_has_webgpu()) return "the browser has no WebGPU";
    apply_window_changes(changes);
    report_canvas(cog_web_page_has_focus());
    if (cog_hooks.acquire == cog_gfx_acquire_window) cog_gfx_open_window(&(cog_gfx_window){});
    return nullptr;
}

void cog_web_window_begin_frame(void) {
    cog_window_begin_frame(open_window, apply_window_changes);
    if (cog_window_is_open()) report_canvas(cog_window_reported()->focused);
}

// cog.js's, at the page's focus and blur events: reported at once, so a blur between two frames still releases what
// is held.
[[clang::export_name("cog_web_focus_changed")]] void cog_web_focus_changed(bool focused) {
    if (!cog_window_is_open()) return;
    cog_window_state state = *cog_window_reported();
    state.focused = focused;
    cog_window_report(&state);
}
