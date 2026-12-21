// Windows' cursor over the window: its shape, hiding and the lock, as the setters asked them (api.md, Window: Cursor;
// architecture.md, Window: Cursor).
//
// The window procedure sets the cursor at WM_SETCURSOR over the client area alone, leaving the frame's resize
// cursors to Windows: the shape's IDC_ cursor, or none while hidden or locked, so hiding covers the window only and
// the shape is kept for when it shows again. A change while the pointer is over the client area shows at once rather
// than at its next move.
//
// A lock is held while it is asked and the window has focus as last reported, its activation or a test's injection:
// the cursor hidden and clipped with ClipCursor to the client area's centre, clipped again as the window moves or
// resizes. Windows drops a clip as focus goes, so losing focus lets the lock go and forgets the ask, as the shared
// code's focus loss does, and the game locks again when it wants. Cog lets go only a clip that is still its own, never
// one the application now in front set.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

static struct {
    HCURSOR shapes[COG_CURSOR_MOVE + 1]; // each loaded at its first use
    cog_cursor shape;
    bool hidden;     // as asked
    bool lock_asked; // asked, and not let go by a focus loss since
    bool locked;     // held
} cursor;

// cog's clip, while it holds one.
static RECT clip_held;

static void clip_cursor_system(const void *rect) {
    if (rect) {
        clip_held = *(const RECT *)rect;
        ClipCursor(&clip_held);
        return;
    }
    RECT clip;
    if (GetClipCursor(&clip) && EqualRect(&clip, &clip_held)) ClipCursor(nullptr);
    clip_held = (RECT){};
}

static void set_cursor_system(void *shown) {
    SetCursor(shown);
}

void (*cog_windows_clip_cursor)(const void *rect) = clip_cursor_system;
void (*cog_windows_set_cursor)(void *cursor) = set_cursor_system;

static HCURSOR shape_cursor(cog_cursor shape) {
    static const LPCWSTR system_cursors[COG_CURSOR_MOVE + 1] = {
        [COG_CURSOR_ARROW] = IDC_ARROW,       [COG_CURSOR_TEXT] = IDC_IBEAM,     [COG_CURSOR_HAND] = IDC_HAND,
        [COG_CURSOR_CROSSHAIR] = IDC_CROSS,   [COG_CURSOR_RESIZE_H] = IDC_SIZEWE, [COG_CURSOR_RESIZE_V] = IDC_SIZENS,
        [COG_CURSOR_NOT_ALLOWED] = IDC_NO,    [COG_CURSOR_WAIT] = IDC_WAIT,
        [COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST] = IDC_SIZENWSE, [COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST] = IDC_SIZENESW,
        [COG_CURSOR_MOVE] = IDC_SIZEALL,
    };
    if (!cursor.shapes[shape]) cursor.shapes[shape] = LoadCursorW(nullptr, system_cursors[shape]);
    return cursor.shapes[shape];
}

HCURSOR cog_windows_cursor_shown(void) {
    return cursor.hidden || cursor.locked ? nullptr : shape_cursor(cursor.shape);
}

// Whether the pointer is over the window's client area.
static bool pointer_over_client(HWND hwnd) {
    POINT at;
    if (!GetCursorPos(&at) || WindowFromPoint(at) != hwnd) return false;
    RECT client;
    GetClientRect(hwnd, &client);
    ScreenToClient(hwnd, &at);
    return PtInRect(&client, at);
}

// Clips the cursor to the one pixel at the client area's centre.
static void clip_to_centre(HWND hwnd) {
    RECT client;
    GetClientRect(hwnd, &client);
    POINT centre = {client.right / 2, client.bottom / 2};
    ClientToScreen(hwnd, &centre);
    cog_windows_clip_cursor(&(RECT){centre.x, centre.y, centre.x + 1, centre.y + 1});
}

// Holds the lock where it is asked and the window has focus, or lets it go, reporting the change; then shows the cursor
// at once if what it shows changed while the pointer is over the client area.
static void hold(HCURSOR was_shown) {
    HWND hwnd = cog_windows_window();
    bool held = cursor.lock_asked && hwnd && cog_window_reported()->focused;
    if (held != cursor.locked) {
        cursor.locked = held;
        if (held)
            clip_to_centre(hwnd);
        else
            cog_windows_clip_cursor(nullptr);
        cog_windows_set_mouse_locked(held);
        cog_window_report_cursor_locked(held);
    }
    HCURSOR shown = cog_windows_cursor_shown();
    if (shown != was_shown && hwnd && pointer_over_client(hwnd)) cog_windows_set_cursor(shown);
}

void cog_windows_apply_cursor(const cog_window_changes *changes) {
    HCURSOR was_shown = cog_windows_cursor_shown();
    if (changes->cursor_set) cursor.shape = changes->cursor;
    if (changes->cursor_visible_set) cursor.hidden = !changes->cursor_visible;
    if (changes->cursor_locked_set) cursor.lock_asked = changes->cursor_locked;
    hold(was_shown);
}

// A focus loss forgets the lock at once, as well as through the shared code's change at the next frame, so that focus
// regained before then holds no lock.
void cog_windows_cursor_focus(bool focused) {
    if (!focused) cursor.lock_asked = false;
    hold(cog_windows_cursor_shown());
}

void cog_windows_recentre_cursor_lock(void) {
    if (cursor.locked) clip_to_centre(cog_windows_window());
}

void cog_windows_read_cursor(cog_windows_cursor_info *info) {
    *info = (cog_windows_cursor_info){
        .shape = cursor.shape, .shown = cog_windows_cursor_shown(), .locked = cursor.locked};
}
