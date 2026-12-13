// Linux's X11 window: one window on the root of the display DISPLAY names, given the changes the setters asked, its
// events read at each frame's start (architecture.md, Window, Window events and lifecycle and Platform code).
//
// Its title is _NET_WM_NAME in UTF-8, and WM_NAME in UTF-8 too for window managers that read only that; WM_CLASS is
// the executable's file name, which a bundle names its .desktop entry after. A close request, WM_DELETE_WINDOW, is the
// close event, and the window stays open; _NET_WM_PING is answered to the root, as the window manager asks. The window
// reports its state whenever an event may change it, so the shared code records the resize and focus events:
// ConfigureNotify's size; FocusIn and FocusOut, but those of a grab, those to or from a child, NotifyInferior, and
// those following the pointer under PointerRoot, NotifyPointer, as SDL ignores them; minimised while _NET_WM_STATE
// holds _NET_WM_STATE_HIDDEN, which only a window manager sets; and the scale, Xft.dpi over 96 from the root's
// RESOURCE_MANAGER, else GDK_SCALE, else 1, read again whenever the root's resources change. The keyboard's events, keys
// and XKB's, go to x11_keys.c, and text input's changes too; a focus loss drops a Compose sequence in progress.

// readlink and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/core.h"
#include "platform/linux/keyboard.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Xft.dpi at a scale of 1, X11's default.
constexpr double unscaled_dpi = 96;

// The window's connection, the window and its root.
static Display *connection;
static Window window, root;

// Whether the server has mapped the window, as its last MapNotify or UnmapNotify told.
static bool mapped;

// The atoms the window uses, interned as it opens.
static struct {
    Atom wm_protocols, wm_delete_window, net_wm_ping, net_wm_pid, net_wm_name, utf8_string, net_wm_state,
        net_wm_state_hidden;
} atoms;

// The window's state as last reported.
static cog_window_state state;

static void report(void) {
    state.safe_area = (cog_rect){0, 0, (float)state.size.w, (float)state.size.h};
    cog_window_report(&state);
}

// of's property, of type and format 32 or 8, from the server: its items' count and the items, which XFree frees;
// NULL for none. Xlib ends the items with a zero byte, so a string's are terminated.
static unsigned char *read_property(Window of, Atom property, Atom type, unsigned long *count) {
    Atom given_type;
    int format;
    unsigned long after;
    unsigned char *items = nullptr;
    // The longest property read, in 32-bit units.
    constexpr long longest = 1L << 22;
    if (cog_xlib.XGetWindowProperty(connection, of, property, 0, longest, False, type, &given_type, &format, count,
                                    &after, &items) != Success)
        return nullptr;
    if (given_type != type && items) {
        cog_xlib.XFree(items);
        return nullptr;
    }
    return items;
}

// Xft.dpi in resources, a resource manager's string of lines "name:\tvalue", NULL for none: 0 where it is not there.
static double resources_dpi(const char *resources) {
    static const char name[] = "Xft.dpi:";
    for (const char *line = resources; line; line = strchr(line, '\n')) {
        if (*line == '\n') line++;
        if (strncmp(line, name, sizeof name - 1) != 0) continue;
        double dpi = strtod(line + sizeof name - 1, nullptr);
        return dpi > 0 ? dpi : 0;
    }
    return 0;
}

static float read_scale(void) {
    unsigned long count;
    char *resources = (char *)read_property(root, XA_RESOURCE_MANAGER, XA_STRING, &count);
    double dpi = resources_dpi(resources);
    if (resources) cog_xlib.XFree(resources);
    if (dpi > 0) return (float)(dpi / unscaled_dpi);
    const char *gdk_scale = getenv("GDK_SCALE");
    int scale = gdk_scale ? atoi(gdk_scale) : 0;
    return scale >= 1 ? (float)scale : 1;
}

static bool read_hidden(void) {
    unsigned long count;
    // Xlib gives a 32-bit property's items as longs.
    Atom *held = (Atom *)read_property(window, atoms.net_wm_state, XA_ATOM, &count);
    if (!held) return false;
    bool hidden = false;
    for (unsigned long i = 0; i < count; i++) hidden |= held[i] == atoms.net_wm_state_hidden;
    cog_xlib.XFree(held);
    return hidden;
}

static void set_title(const char *title) {
    int length = (int)strlen(title);
    const unsigned char *bytes = (const unsigned char *)title;
    Atom properties[] = {atoms.net_wm_name, XA_WM_NAME};
    for (size_t i = 0; i < sizeof properties / sizeof *properties; i++)
        cog_xlib.XChangeProperty(connection, window, properties[i], atoms.utf8_string, 8, PropModeReplace, bytes,
                                 length);
}

// WM_CLASS's name and class, both the executable's file name, from /proc/self/exe; "cog" where it cannot be read.
static void set_class(void) {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
    path[length > 0 ? length : 0] = '\0';
    char *name = strrchr(path, '/');
    name = name && name[1] ? name + 1 : length > 0 ? path : "cog";
    cog_xlib.XSetClassHint(connection, window, &(XClassHint){.res_name = name, .res_class = name});
}

static void intern_atoms(void) {
    atoms.wm_protocols = cog_xlib.XInternAtom(connection, "WM_PROTOCOLS", False);
    atoms.wm_delete_window = cog_xlib.XInternAtom(connection, "WM_DELETE_WINDOW", False);
    atoms.net_wm_ping = cog_xlib.XInternAtom(connection, "_NET_WM_PING", False);
    atoms.net_wm_pid = cog_xlib.XInternAtom(connection, "_NET_WM_PID", False);
    atoms.net_wm_name = cog_xlib.XInternAtom(connection, "_NET_WM_NAME", False);
    atoms.utf8_string = cog_xlib.XInternAtom(connection, "UTF8_STRING", False);
    atoms.net_wm_state = cog_xlib.XInternAtom(connection, "_NET_WM_STATE", False);
    atoms.net_wm_state_hidden = cog_xlib.XInternAtom(connection, "_NET_WM_STATE_HIDDEN", False);
}

const char *cog_x11_open_window(const cog_window_changes *changes) {
    static char why_not[256];
    const char *reason = cog_xlib_load();
    if (reason) return reason;
    const char *name = getenv("DISPLAY");
    if (!name || !*name) return "no X11 display: DISPLAY is not set";
    cog_xlib.XInitThreads();
    connection = cog_xlib.XOpenDisplay(nullptr);
    if (!connection) {
        snprintf(why_not, sizeof why_not, "the X11 display \"%s\" did not open", name);
        return why_not;
    }
    intern_atoms();
    root = DefaultRootWindow(connection);
    window = cog_xlib.XCreateWindow(
        connection, root, 0, 0, (unsigned)changes->size.w, (unsigned)changes->size.h, 0, CopyFromParent, InputOutput,
        CopyFromParent, CWEventMask,
        &(XSetWindowAttributes){.event_mask = StructureNotifyMask | FocusChangeMask | PropertyChangeMask | KeyPressMask |
                                              KeyReleaseMask});
    cog_xlib.XSetWMProtocols(connection, window, (Atom[]){atoms.wm_delete_window, atoms.net_wm_ping}, 2);
    // The window manager's ping names the process to end through _NET_WM_PID.
    long pid = getpid();
    cog_xlib.XChangeProperty(connection, window, atoms.net_wm_pid, XA_CARDINAL, 32, PropModeReplace,
                             (unsigned char *)&pid, 1);
    set_class();
    set_title(changes->title ? changes->title : "");
    // The root's resources, for the scale.
    cog_xlib.XSelectInput(connection, root, PropertyChangeMask);
    cog_xlib.XMapWindow(connection, window);
    cog_xlib.XFlush(connection);
    cog_x11_open_keyboard();
    cog_x11_apply_text_input(changes);
    state = (cog_window_state){.size = changes->size, .scale = read_scale()};
    report();
    return nullptr;
}

void cog_x11_apply_window_changes(const cog_window_changes *changes) {
    if (changes->title) set_title(changes->title);
    if (changes->size.w)
        cog_xlib.XResizeWindow(connection, window, (unsigned)changes->size.w, (unsigned)changes->size.h);
    cog_x11_apply_text_input(changes);
}

// The window manager's ping, answered to the root as it asks.
static void answer_ping(const XClientMessageEvent *ping) {
    XClientMessageEvent answer = *ping;
    answer.window = root;
    cog_xlib.XSendEvent(connection, root, False, SubstructureNotifyMask | SubstructureRedirectMask, (XEvent *)&answer);
}

static void handle(XEvent *event) {
    switch (event->type) {
    case ClientMessage:
        if (event->xclient.message_type != atoms.wm_protocols || event->xclient.format != 32) break;
        if ((Atom)event->xclient.data.l[0] == atoms.wm_delete_window) cog_event_record((cog_event){COG_EVENT_CLOSE});
        if ((Atom)event->xclient.data.l[0] == atoms.net_wm_ping) answer_ping(&event->xclient);
        break;
    case ConfigureNotify:
        if (event->xconfigure.window != window) break;
        if (event->xconfigure.width == state.size.w && event->xconfigure.height == state.size.h) break;
        state.size = (cog_size){event->xconfigure.width, event->xconfigure.height};
        report();
        break;
    case FocusIn:
    case FocusOut:
        if (event->xfocus.mode == NotifyGrab || event->xfocus.mode == NotifyUngrab) break;
        // A child's focus is still the window's, and the pointer's position says nothing of the keyboard's focus.
        if (event->xfocus.detail == NotifyInferior || event->xfocus.detail == NotifyPointer) break;
        state.focused = event->type == FocusIn;
        if (!state.focused) cog_linux_drop_composition();
        report();
        break;
    case PropertyNotify:
        if (event->xproperty.window == window && event->xproperty.atom == atoms.net_wm_state) {
            state.minimized = read_hidden();
            report();
        } else if (event->xproperty.window == root && event->xproperty.atom == XA_RESOURCE_MANAGER) {
            state.scale = read_scale();
            report();
        }
        break;
    case MapNotify:
        if (event->xmap.window == window) mapped = true;
        break;
    case UnmapNotify:
        if (event->xunmap.window == window) mapped = false;
        break;
    default: cog_x11_read_keyboard_event(event); break;
    }
}

void cog_x11_read_events(void) {
    XEvent event;
    while (cog_xlib.XPending(connection)) {
        cog_xlib.XNextEvent(connection, &event);
        handle(&event);
    }
    cog_x11_follow_keyboard_changes();
}

void cog_x11_wait_until_mapped(void) {
    XEvent event;
    while (!mapped) {
        cog_xlib.XNextEvent(connection, &event);
        handle(&event);
    }
}

void cog_x11_close_window_now(void) {
    cog_xlib.XUnmapWindow(connection, window);
    cog_xlib.XSync(connection, False);
}

Display *cog_x11_connection(void) {
    return connection;
}

Window cog_x11_window(void) {
    return window;
}

void cog_x11_sync(void) {
    cog_xlib.XSync(connection, False);
}
