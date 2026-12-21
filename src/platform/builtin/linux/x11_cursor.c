// Linux's X11 cursor over the window: its shape, hiding and the lock, as the setters asked them (api.md, Window:
// Cursor; architecture.md, Window: Cursor).
//
// The window's own cursor shows the cursor, so hiding covers the window only: the shape's, or a blank one while hidden
// or locked, since XFixes' hide covers the whole screen on X.org. The shapes are the cursor theme's, loaded through
// libXcursor.so.1 by their CSS names, else the core cursor font's; each is made at its first use, and a hidden cursor
// keeps its shape for when it shows again.
//
// A lock is held while it is asked and the window has focus as last reported: a pointer grab confining the pointer to
// the window, with the blank cursor, as the Go engine's host held it. A grab the server refuses, as while another
// client holds one, is asked again at each frame. Losing focus lets it go and forgets the ask, as the shared code's
// focus loss does; the window unmapped ends the server's grab, which is asked again once the window is back.

#include "core/api.h"
#include "platform/builtin/linux/x11.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <X11/cursorfont.h>

// Each shape's CSS name in a cursor theme, and its core cursor font glyph where no theme has it.
static const struct {
    const char *name;
    unsigned int glyph;
} cursor_sources[] = {
    [COG_CURSOR_ARROW] = {"default", XC_left_ptr},
    [COG_CURSOR_TEXT] = {"text", XC_xterm},
    [COG_CURSOR_HAND] = {"pointer", XC_hand2},
    [COG_CURSOR_CROSSHAIR] = {"crosshair", XC_crosshair},
    [COG_CURSOR_RESIZE_H] = {"ew-resize", XC_sb_h_double_arrow},
    [COG_CURSOR_RESIZE_V] = {"ns-resize", XC_sb_v_double_arrow},
    [COG_CURSOR_NOT_ALLOWED] = {"not-allowed", XC_X_cursor},
    [COG_CURSOR_WAIT] = {"wait", XC_watch},
    [COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST] = {"nwse-resize", XC_top_left_corner},
    [COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST] = {"nesw-resize", XC_top_right_corner},
    [COG_CURSOR_MOVE] = {"move", XC_fleur},
};

static struct {
    Cursor shapes[COG_CURSOR_MOVE + 1]; // each made at its first use
    Cursor blank;                       // made at its first use
    Cursor shown;                       // the window's, None until one is set on it
    cog_cursor shape;
    bool hidden;     // as asked
    bool lock_asked; // asked, and not let go by a focus loss since
    bool locked;     // held: the pointer grabbed to the window
} cursor;

static Cursor shape_cursor(cog_cursor shape) {
    if (cursor.shapes[shape]) return cursor.shapes[shape];
    Display *connection = cog_x11_connection();
    Cursor made = None;
    if (!cog_xcursor_load()) made = cog_xcursor.XcursorLibraryLoadCursor(connection, cursor_sources[shape].name);
    if (!made) made = cog_xlib.XCreateFontCursor(connection, cursor_sources[shape].glyph);
    return cursor.shapes[shape] = made;
}

// A cursor of one transparent pixel.
static Cursor blank_cursor(void) {
    if (cursor.blank) return cursor.blank;
    Display *connection = cog_x11_connection();
    static const char no_bits[1];
    Pixmap bitmap = cog_xlib.XCreateBitmapFromData(connection, cog_x11_window(), no_bits, 1, 1);
    XColor black = {};
    cursor.blank = cog_xlib.XCreatePixmapCursor(connection, bitmap, bitmap, &black, &black, 0, 0);
    cog_xlib.XFreePixmap(connection, bitmap);
    return cursor.blank;
}

// Sets the cursor the window shows where it changed: the shape's, or the blank one while hidden or locked.
static void show(void) {
    Cursor wanted = cursor.hidden || cursor.locked ? blank_cursor() : shape_cursor(cursor.shape);
    if (wanted == cursor.shown) return;
    cursor.shown = wanted;
    cog_xlib.XDefineCursor(cog_x11_connection(), cog_x11_window(), wanted);
}

void cog_x11_apply_cursor(const cog_window_changes *changes) {
    if (changes->cursor_set) cursor.shape = changes->cursor;
    if (changes->cursor_visible_set) cursor.hidden = !changes->cursor_visible;
    if (changes->cursor_locked_set) cursor.lock_asked = changes->cursor_locked;
    show();
}

// The lock held or let go: reported, shown, and the mouse's delta taken from raw motion while it is held.
static void set_locked(bool locked) {
    cursor.locked = locked;
    cog_window_report_cursor_locked(locked);
    cog_x11_set_mouse_locked(locked);
    show();
}

void cog_x11_hold_cursor(void) {
    bool wanted = cursor.lock_asked && cog_window_reported()->focused;
    if (wanted == cursor.locked) return;
    Display *connection = cog_x11_connection();
    if (wanted) {
        Window window = cog_x11_window();
        if (cog_xlib.XGrabPointer(connection, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                                  GrabModeAsync, GrabModeAsync, window, blank_cursor(), CurrentTime) != GrabSuccess)
            return;
    } else {
        cog_xlib.XUngrabPointer(connection, CurrentTime);
    }
    set_locked(wanted);
}

void cog_x11_cursor_focus_lost(void) {
    cursor.lock_asked = false;
    cog_x11_hold_cursor();
}

void cog_x11_cursor_unmapped(void) {
    if (cursor.locked) set_locked(false);
}
