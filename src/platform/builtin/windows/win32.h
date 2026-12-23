// What Windows' files in platform/windows/ offer each other. All of it is the main thread's.

#ifndef COG_PLATFORM_WIN32_H
#define COG_PLATFORM_WIN32_H

// The system's wide-character calls, UTF-16, and their resources, such as IDC_ARROW.
#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/builtin/platform.h"

// Makes the window class and the window, per-monitor v2 DPI aware, with changes applied, and shows it: NULL, or why it
// could not. A test run's window is shown without being activated, so the keyboard stays with the window in front.
const char *cog_windows_open_window(const cog_window_changes *changes, bool for_test);

// Applies the changes asked since, to the open window.
void cog_windows_apply_window_changes(const cog_window_changes *changes);

// Hands the window procedure every message waiting in the thread's queue, never waiting for one.
void cog_windows_pump_messages(void);

// Hides the window for good, as the loop ends, its state reported no more; and closes it, once hidden and the GPU's
// surface is done with it.
void cog_windows_hide_window(void);
void cog_windows_close_window_now(void);

// Reports the display: the monitor holding the window, or the primary monitor without a window.
void cog_windows_report_display(void);

// The cursor, from cursor.c: the changes asked applied, focus as activation gives it, a held lock clipped again as the
// window moves or resizes, and the cursor to set over the client area, NULL for none.
void cog_windows_apply_cursor(const cog_window_changes *changes);
void cog_windows_cursor_focus(bool focused);
void cog_windows_recentre_cursor_lock(void);
HCURSOR cog_windows_cursor_shown(void);

// The keyboard, from keys.c.
void cog_windows_receive_key(UINT message, WPARAM wparam, LPARAM lparam); // a key message, in the window procedure
void cog_windows_release_lost_keys(void); // once the messages waiting are handled: a Shift Windows has up goes up
void cog_windows_forget_keys(void);       // the window lost focus: no key is held
void cog_windows_read_labels(void);       // the thread's layout's labels into the input

// DirectInput's pads, from dinput.c, which gamepads.c drives beside XInput's: start loads dinput8.dll; find opens the
// game controllers attached that XInput does not take and a line maps, each left out until it connects; read hands
// the connected pads' changes to their slots, disconnecting a pad whose device keeps failing; connect_left_out
// connects those left out while a slot is free; stop disconnects and closes every pad and frees the DLL.
void cog_windows_dinput_start(void);
void cog_windows_dinput_find(void);
void cog_windows_dinput_read(void);
void cog_windows_dinput_connect_left_out(void);
void cog_windows_dinput_stop(void);

// The mouse, from mouse.c: a mouse message, in the window procedure; and the lock held or let go, raw input registered
// for the window while it is held.
void cog_windows_receive_mouse(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
void cog_windows_set_mouse_locked(bool locked);

// Text input, from text.c: of a kind or off, the window given its IME context and the kind's input scope, or its
// composition completed and no context, as the window opens and as asked; the candidate area, in window pixels, as
// the window opens and as it changes; a WM_CHAR message's UTF-16 code unit, in the window procedure; and a
// WM_IME_COMPOSITION's flags, its result typed and its composition given, in the window procedure.
void cog_windows_set_text_input(cog_text_input kind);
void cog_windows_set_text_input_area(cog_rect area, float caret_x);
void cog_windows_receive_char(WPARAM wparam);
void cog_windows_receive_composition(HWND hwnd, LPARAM flags);
// UTF-16 text of length units as UTF-8, terminated, from core_api->alloc.
char *cog_windows_narrow_text(const wchar_t *text, int length);

// The touch keyboard, from input_pane.c: its InputPane got for the window as it opens, with COM initialised, and let
// go as it closes; and the part of the client area, size pixels at scale, it covers, empty while hidden or without one.
void cog_windows_input_pane_open(HWND hwnd);
void cog_windows_input_pane_close(void);
cog_rect cog_windows_input_pane_area(HWND hwnd, cog_size client, float scale);

#endif // COG_PLATFORM_WIN32_H
