// What Linux's X11 files in platform/linux/ offer each other and cog's tests: libX11's, libXcursor's, libXrandr's and
// libXi's functions, loaded at run time into tables compiled against the vendored headers, so a game links no X11
// library (architecture.md, Platform code), the window's connection, its cursor, its display, its keyboard and its
// mouse. All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_X11_H
#define COG_PLATFORM_LINUX_X11_H

#include "platform/builtin/platform.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xrandr.h>

#include <stdint.h>

// libX11's functions cog calls, each loaded by its name: a ticket that calls another adds it here.
#define COG_XLIB_FUNCTIONS(X)                                                                                          \
    X(XChangeProperty)                                                                                                 \
    X(XCloseDisplay)                                                                                                   \
    X(XCreateWindow)                                                                                                   \
    X(XDeleteProperty)                                                                                                 \
    X(XExtendedMaxRequestSize)                                                                                         \
    X(XFlush)                                                                                                          \
    X(XFree)                                                                                                           \
    X(XGetWindowAttributes)                                                                                            \
    X(XGetWindowProperty)                                                                                              \
    X(XIconifyWindow)                                                                                                  \
    X(XInitThreads)                                                                                                    \
    X(XInternAtom)                                                                                                     \
    X(XMapWindow)                                                                                                      \
    X(XMaxRequestSize)                                                                                                 \
    X(XNextEvent)                                                                                                      \
    X(XOpenDisplay)                                                                                                    \
    X(XPending)                                                                                                        \
    X(XResetScreenSaver)                                                                                               \
    X(XResizeWindow)                                                                                                   \
    X(XSelectInput)                                                                                                    \
    X(XSendEvent)                                                                                                      \
    X(XSetClassHint)                                                                                                   \
    X(XSetInputFocus)                                                                                                  \
    X(XSetWMProtocols)                                                                                                 \
    X(XSync)                                                                                                           \
    X(XUnmapWindow)                                                                                                    \
    X(XEventsQueued)                                                                                                   \
    X(XPeekEvent)                                                                                                      \
    X(XkbQueryExtension)                                                                                               \
    X(XkbSelectEventDetails)                                                                                           \
    X(XkbSelectEvents)                                                                                                 \
    X(XkbSetDetectableAutoRepeat)                                                                                      \
    X(XSetWMNormalHints)                                                                                               \
    X(XTranslateCoordinates)                                                                                           \
    X(XCreateFontCursor)                                                                                               \
    X(XCreateBitmapFromData)                                                                                           \
    X(XCreatePixmapCursor)                                                                                             \
    X(XFreePixmap)                                                                                                     \
    X(XDefineCursor)                                                                                                   \
    X(XGrabPointer)                                                                                                    \
    X(XUngrabPointer)                                                                                                  \
    X(XQueryExtension)                                                                                                 \
    X(XGetEventData)                                                                                                   \
    X(XFreeEventData)

#define COG_XLIB_FIELD(name) typeof(name) *name;
typedef struct cog_xlib_functions {
    COG_XLIB_FUNCTIONS(COG_XLIB_FIELD)
} cog_xlib_functions;
#undef COG_XLIB_FIELD

// The table, filled by cog_xlib_load.
extern cog_xlib_functions cog_xlib;

// The library cog_xlib_load opens: libX11.so.6, unless a test names another.
extern const char *cog_xlib_library;

// Loads libX11 into cog_xlib, once: NULL, or why it could not, the same each time it is called again.
const char *cog_xlib_load(void);

// libXcursor's functions, for the cursor theme's cursors, loaded from libXcursor.so.1 where it is installed.
#define COG_XCURSOR_FUNCTIONS(X) X(XcursorLibraryLoadCursor)

#define COG_XCURSOR_FIELD(name) typeof(name) *name;
typedef struct cog_xcursor_functions {
    COG_XCURSOR_FUNCTIONS(COG_XCURSOR_FIELD)
} cog_xcursor_functions;
#undef COG_XCURSOR_FIELD

// The table, filled by cog_xcursor_load.
extern cog_xcursor_functions cog_xcursor;

// Loads libXcursor.so.1 into cog_xcursor, once, after libX11: NULL, or why it could not, the same each time.
const char *cog_xcursor_load(void);

// libXrandr's functions, for the monitors, loaded from libXrandr.so.2 where it is installed.
#define COG_XRANDR_FUNCTIONS(X)                                                                                        \
    X(XRRQueryExtension)                                                                                               \
    X(XRRSelectInput)                                                                                                  \
    X(XRRUpdateConfiguration)                                                                                          \
    X(XRRGetScreenResourcesCurrent)                                                                                    \
    X(XRRFreeScreenResources)                                                                                          \
    X(XRRGetCrtcInfo)                                                                                                  \
    X(XRRFreeCrtcInfo)                                                                                                 \
    X(XRRGetOutputPrimary)                                                                                             \
    X(XRRGetOutputInfo)                                                                                                \
    X(XRRFreeOutputInfo)

#define COG_XRANDR_FIELD(name) typeof(name) *name;
typedef struct cog_xrandr_functions {
    COG_XRANDR_FUNCTIONS(COG_XRANDR_FIELD)
} cog_xrandr_functions;
#undef COG_XRANDR_FIELD

// The table, filled by cog_xrandr_load.
extern cog_xrandr_functions cog_xrandr;

// Loads libXrandr.so.2 into cog_xrandr, once, after libX11: NULL, or why it could not, the same each time.
const char *cog_xrandr_load(void);

// libXi's functions, for the mouse through XInput 2, loaded from libXi.so.6 where it is installed.
#define COG_XI_FUNCTIONS(X)                                                                                            \
    X(XIQueryVersion)                                                                                                  \
    X(XISelectEvents)                                                                                                  \
    X(XIQueryDevice)                                                                                                   \
    X(XIFreeDeviceInfo)

#define COG_XI_FIELD(name) typeof(name) *name;
typedef struct cog_xi_functions {
    COG_XI_FUNCTIONS(COG_XI_FIELD)
} cog_xi_functions;
#undef COG_XI_FIELD

// The table, filled by cog_xi_load.
extern cog_xi_functions cog_xi;

// Loads libXi.so.6 into cog_xi, once, after libX11: NULL, or why it could not, the same each time.
const char *cog_xi_load(void);

// The window, x11_window.c's, for run.c. Opens the display, after XInitThreads, since the Vulkan driver's WSI uses the
// connection from its own threads, and the window on it with changes applied, and maps it: NULL, or why it could not,
// such as no DISPLAY or no libX11.so.6.
const char *cog_x11_open_window(const cog_window_changes *changes);

// Applies the changes asked since, to the open window.
void cog_x11_apply_window_changes(const cog_window_changes *changes);

// Takes the events the server has sent, without waiting, recording and reporting what they tell; then asks the
// cursor's grab again where the server refused it.
void cog_x11_read_events(void);

// Takes the server's events, waiting for them, until the window is mapped: for a test's window, drawn only then.
void cog_x11_wait_until_mapped(void);

// Hides the window for good as the loop ends. The connection and the window stay until the process exits, since the
// GPU's surface may still use them.
void cog_x11_close_window_now(void);

// The window's connection and the window; NULL and 0 before it opens. For gfx's surface and tests.
Display *cog_x11_connection(void);
Window cog_x11_window(void);

// The cursor, x11_cursor.c's. Applies the cursor's changes asked to the open window; at open, shows the arrow where no
// shape was asked.
void cog_x11_apply_cursor(const cog_window_changes *changes);

// Holds the lock where it is asked and the window has focus as last reported, grabbing the pointer where it is not
// held yet, or lets it go, reporting the change. Each frame calls it, so a grab the server refused is asked again.
void cog_x11_hold_cursor(void);

// As the window loses focus: lets the lock go and forgets the ask. As it is unmapped, which ends the server's grab: the
// lock no longer held, and asked again once the window is back.
void cog_x11_cursor_focus_lost(void);
void cog_x11_cursor_unmapped(void);

// The display, x11_display.c's. Reads the monitors as the window opens, following their changes on the root, and
// reports the display: the monitor holding the window's centre, or the primary one with no window.
void cog_x11_follow_display(void);

// Reports the display anew, as the window may have moved to another monitor.
void cog_x11_report_display(void);

// Where event is RandR's: reads the monitors anew and reports the display.
void cog_x11_read_display_event(XEvent *event);

// cog_run's as it starts, windowless: reports the primary monitor through a connection of its own, closed after.
// Nothing without DISPLAY, libX11.so.6 or a display that opens: the display getters then read 0.
void cog_x11_report_first_display(void);

// Keep-awake, x11_window.c's, as device.c follows it: while awake, the window's events read reset the server's
// screensaver, at once and then every cog_x11_screensaver_reset_interval seconds in the loop's time, as SDL resets
// it, so that it neither shows nor blanks the display.
constexpr double cog_x11_screensaver_reset_interval = 30;
void cog_x11_keep_awake(bool awake);

// For tests: sends the server what the window's connection buffered and waits for its answer, so the events of every
// request another connection completed before have been read, for the next step to take.
void cog_x11_sync(void);

// The keyboard, x11_keys.c's, for x11_window.c. Opens it on the window's connection as the window opens: detectable
// autorepeat set, the keyboard's changes selected and the labels read.
void cog_x11_open_keyboard(void);

// Reads event if it is the keyboard's: a key going down or up, its release dropped where it is the first half of a
// repeat a server without detectable autorepeat makes, which the events read next, queued, tell, and a key going down
// typed while text input is on; or XKB telling of a new keyboard, keymap, modifiers or group.
void cog_x11_read_keyboard_event(const XEvent *event);

// Reads the labels again where the events read since told of a new keyboard or keymap, once however many did.
void cog_x11_follow_keyboard_changes(void);

// Turns text input on or off as changes ask, off dropping a Compose sequence in progress, and takes the candidate area
// they set.
void cog_x11_apply_text_input(const cog_window_changes *changes);

// Places IBus's candidates at the candidate area's caret, in the root window's pixels, where the area is known and text
// input is on: as either changes, and as the window moves.
void cog_x11_place_candidates(void);

// The mouse, x11_mouse.c's, for x11_window.c and x11_cursor.c. Selects XInput 2's pointer events on the window as it
// opens, which stops the core events of the same kinds: without libXi.so.6 or the server's XI2, the window reads no
// mouse, which is logged.
void cog_x11_open_mouse(void);

// Reads event if it is XI2's, taking its data from the connection.
void cog_x11_read_mouse_event(XEvent *event);

// Reads an XI2 event whose data has been taken: for x11_mouse.c and tests, which feed it events the server cannot
// make, such as a scroll valuator's, with cog_xi's XIQueryDevice and XIFreeDeviceInfo put in place of libXi's own.
void cog_x11_read_xi2_event(const XGenericEventCookie *cookie);

// As the lock is held or let go: while it is held, the position stays and the delta is XI2's raw motion, selected
// only then; the first move after it goes places the mouse with no delta.
void cog_x11_set_mouse_locked(bool locked);

#endif // COG_PLATFORM_LINUX_X11_H
