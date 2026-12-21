// The cursor over the canvas on the web (architecture.md, Window: Cursor): the shape is the canvas's CSS cursor, set as
// the canvas opens, the arrow's until the game sets another, and hiding sets it to none. The lock is the pointer lock
// on the canvas, asked of the browser at the next input giving user activation and let go at once; whether the canvas
// holds it is read from the browser as each frame begins, so the user's Escape, or a refusal, reads unlocked.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/web/web.h"
#include "cog.h"

// cog.js's: the canvas's CSS cursor, shape's, or none where not visible.
COG_JS("set_canvas_cursor") void cog_web_set_canvas_cursor(cog_cursor shape, bool visible);

// cog.js's: whether the canvas holds the pointer lock now; and asks the browser for it, at the next input giving user
// activation, or lets it go at once, forgetting an ask still waiting.
COG_JS("canvas_holds_pointer_lock") bool cog_web_canvas_holds_pointer_lock(void);
COG_JS("ask_pointer_lock") void cog_web_ask_pointer_lock(bool locked);

// The cursor asked, and whether the canvas shows it yet: from the changes the canvas opens with on.
static struct {
    cog_cursor shape;
    bool visible;
    bool shown;
} cursor = {COG_CURSOR_ARROW, true, false};

void cog_web_apply_cursor(const cog_window_changes *changes) {
    if (changes->cursor_set) cursor.shape = changes->cursor;
    if (changes->cursor_visible_set) cursor.visible = changes->cursor_visible;
    if (changes->cursor_set || changes->cursor_visible_set || !cursor.shown)
        cog_web_set_canvas_cursor(cursor.shape, cursor.visible);
    cursor.shown = true;
    if (changes->cursor_locked_set) cog_web_ask_pointer_lock(changes->cursor_locked);
}

void cog_web_report_cursor_lock(void) {
    cog_window_report_cursor_locked(cog_web_canvas_holds_pointer_lock());
}

// cog.js's, as the browser refuses the pointer lock, the reason length bytes.
[[clang::export_name("cog_web_pointer_lock_refused")]] void cog_web_pointer_lock_refused(size_t length) {
    cog_web_log_refusal("platform_api->set_cursor_locked", "the pointer lock", length);
}
