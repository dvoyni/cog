// The canvas as the window on the web (architecture.md, Window, Window events and lifecycle): its pixels are its box
// times the device pixel ratio, measured as each frame begins, which keeps the canvas's own size at them, so a change
// of the page's layout or of the ratio is a resize; the window's size sizes the box; the scale is the ratio; the title
// is the page's; focus is the page's, as its focus and blur events tell. The minimum size, resizability and
// orientation are ignored, and the safe area is the whole canvas. The on-screen keyboard's area is measured with the
// canvas. Fullscreen is the canvas's, asked of the browser at
// the next input giving user activation and left at once, and read from the browser as each frame begins, so the
// user's Escape reads windowed. The cursor and the display are reported as each frame begins too.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "platform/web/web.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// cog.js's: whether the browser offers WebGPU, which the canvas needs, and whether the page has focus now.
COG_JS("has_webgpu") bool cog_web_has_webgpu(void);
COG_JS("page_has_focus") bool cog_web_page_has_focus(void);

// cog.js's: the canvas's box times the device pixel ratio now, rounded, written into *pixels, the canvas's own width
// and height set to it; gives the ratio.
COG_JS("measure_canvas") double cog_web_measure_canvas(cog_size *pixels);

// cog.js's: the on-screen keyboard's area over the canvas now, in its pixels, empty where none shows.
COG_JS("measure_keyboard") void cog_web_measure_keyboard(cog_rect *area);

// cog.js's: sizes the canvas's box to w by h pixels at the device pixel ratio now.
COG_JS("size_canvas") void cog_web_size_canvas(int32_t w, int32_t h);

// cog.js's: the page's title, length bytes of UTF-8.
COG_JS("set_page_title") void cog_web_set_page_title(const char *title, size_t length);

// cog.js's: whether the canvas is fullscreen now; and asks the browser for fullscreen, at the next input giving user
// activation, or out of it at once, forgetting an ask still waiting.
COG_JS("canvas_is_fullscreen") bool cog_web_canvas_is_fullscreen(void);
COG_JS("ask_fullscreen") void cog_web_ask_fullscreen(bool fullscreen);

// Reports the canvas as measured now, focused as given.
static void report_canvas(bool focused) {
    cog_size pixels;
    float scale = (float)cog_web_measure_canvas(&pixels);
    cog_rect keyboard_area;
    cog_web_measure_keyboard(&keyboard_area);
    cog_window_report(&(cog_window_state){
        .size = pixels,
        .fullscreen = cog_web_canvas_is_fullscreen(),
        .focused = focused,
        .scale = scale,
        .safe_area = {0, 0, (float)pixels.w, (float)pixels.h},
        .keyboard_area = keyboard_area,
    });
}

static void apply_window_changes(const cog_window_changes *changes) {
    if (changes->size.w) cog_web_size_canvas(changes->size.w, changes->size.h);
    if (changes->title) cog_web_set_page_title(changes->title, strlen(changes->title));
    if (changes->fullscreen_set) cog_web_ask_fullscreen(changes->fullscreen);
    cog_web_apply_cursor(changes);
    if (changes->text_input_set) cog_web_set_text_input(changes->text_input);
    if (changes->text_input_area_set) {
        cog_rect area = changes->text_input_area;
        cog_web_place_text_input(area.x, area.y, area.w, area.h, changes->text_input_caret_x);
    }
}

// Without WebGPU the canvas cannot be drawn to. Once open, gfx asks for its device, unless a test put its own frames
// in place.
static const char *open_window(const cog_window_changes *changes) {
    if (!cog_web_has_webgpu()) return "the browser has no WebGPU";
    apply_window_changes(changes);
    report_canvas(cog_web_page_has_focus());
    cog_web_watch_pointer();
    if (cog_hooks.acquire == cog_gfx_acquire_window) cog_gfx_open_window(&(cog_gfx_window){});
    return nullptr;
}

void cog_web_window_begin_frame(void) {
    cog_web_report_display();
    cog_window_begin_frame(open_window, apply_window_changes);
    if (!cog_window_is_open()) return;
    report_canvas(cog_window_reported()->focused);
    cog_web_report_cursor_lock();
}

// cog.js's, at the page's focus and blur events: reported at once, so a blur between two frames still releases what
// is held.
[[clang::export_name("cog_web_focus_changed")]] void cog_web_focus_changed(bool focused) {
    if (!cog_window_is_open()) return;
    cog_window_state state = *cog_window_reported();
    state.focused = focused;
    cog_window_report(&state);
}

// cog.js's: copies the reason of the refusal being told, all its bytes, to destination.
COG_JS("refusal_reason") void cog_web_refusal_reason(char *destination);

void cog_web_log_refusal(const char *call, const char *what, size_t length) {
    char *reason = core_api->alloc(length + 1);
    cog_web_refusal_reason(reason);
    reason[length] = 0;
    cog_fail_later("%s: the browser refused %s: %s", call, what, reason);
    core_api->free(reason);
}

// cog.js's, as the browser refuses fullscreen, the reason length bytes: the canvas stays as it is.
[[clang::export_name("cog_web_fullscreen_refused")]] void cog_web_fullscreen_refused(size_t length) {
    cog_web_log_refusal("cog_set_window_fullscreen", "fullscreen", length);
}
