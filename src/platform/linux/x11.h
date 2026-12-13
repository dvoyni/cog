// What Linux's X11 files in platform/linux/ offer each other and cog's tests: libX11's functions, loaded at run time
// from libX11.so.6 into a table compiled against the vendored headers, so a game links no X11 library (architecture.md,
// Platform code), and the window's connection. All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_X11_H
#define COG_PLATFORM_LINUX_X11_H

#include "platform/platform.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <stdint.h>

// libX11's functions cog calls, each loaded by its name: a ticket that calls another adds it here.
#define COG_XLIB_FUNCTIONS(X)                                                                                          \
    X(XChangeProperty)                                                                                                 \
    X(XCloseDisplay)                                                                                                   \
    X(XCreateWindow)                                                                                                   \
    X(XDeleteProperty)                                                                                                 \
    X(XFlush)                                                                                                          \
    X(XFree)                                                                                                           \
    X(XGetWindowAttributes)                                                                                            \
    X(XGetWindowProperty)                                                                                              \
    X(XIconifyWindow)                                                                                                  \
    X(XInitThreads)                                                                                                    \
    X(XInternAtom)                                                                                                     \
    X(XMapWindow)                                                                                                      \
    X(XNextEvent)                                                                                                      \
    X(XOpenDisplay)                                                                                                    \
    X(XPending)                                                                                                        \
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
    X(XkbSetDetectableAutoRepeat)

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

// The window, x11_window.c's, for run.c. Opens the display, after XInitThreads, since the Vulkan driver's WSI uses the
// connection from its own threads, and the window on it with changes applied, and maps it: NULL, or why it could not,
// such as no DISPLAY or no libX11.so.6.
const char *cog_x11_open_window(const cog_window_changes *changes);

// Applies the changes asked since, to the open window: its title and size, those this system applies so far.
void cog_x11_apply_window_changes(const cog_window_changes *changes);

// Takes the events the server has sent, without waiting, recording and reporting what they tell.
void cog_x11_read_events(void);

// Takes the server's events, waiting for them, until the window is mapped: for a test's window, drawn only then.
void cog_x11_wait_until_mapped(void);

// Hides the window for good as the loop ends. The connection and the window stay until the process exits, since the
// GPU's surface may still use them.
void cog_x11_close_window_now(void);

// The window's connection and the window; NULL and 0 before it opens. For gfx's surface and tests.
Display *cog_x11_connection(void);
Window cog_x11_window(void);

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

// Turns text input on or off as changes ask, off dropping a Compose sequence in progress.
void cog_x11_apply_text_input(const cog_window_changes *changes);

#endif // COG_PLATFORM_LINUX_X11_H
