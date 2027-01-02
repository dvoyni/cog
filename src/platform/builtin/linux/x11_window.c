// Linux's X11 window: one window on the root of the display DISPLAY names, given the changes the setters asked, its
// events read at each frame's start (architecture.md, Window, Window events and lifecycle and Platform code).
//
// Its title is _NET_WM_NAME in UTF-8, and WM_NAME in UTF-8 too for window managers that read only that; WM_CLASS is
// the executable's file name, which a bundle names its .desktop entry after, and _NET_WM_ICON the icons beside it, all
// the sizes that fit in one request (bundle.h). A close request, WM_DELETE_WINDOW, is the
// close event, and the window stays open; _NET_WM_PING is answered to the root, as the window manager asks. The window
// reports its state whenever an event may change it, so the shared code records the resize and focus events:
// ConfigureNotify's size; FocusIn and FocusOut, but those of a grab, those to or from a child, NotifyInferior, and
// those following the pointer under PointerRoot, NotifyPointer, as SDL ignores them; minimised while _NET_WM_STATE
// holds _NET_WM_STATE_HIDDEN, which only a window manager sets; and the scale, Xft.dpi over 96 from the root's
// RESOURCE_MANAGER, else GDK_SCALE, else 1, read again whenever the root's resources change. The keyboard's events,
// keys and XKB's, go to x11_keys.c, and text input's changes too; IBus's input context follows the focus, and what IBus
// sent is read after each frame's events; a focus loss drops a Compose sequence in progress. The mouse's events,
// XInput 2's, go to x11_mouse.c.
//
// The minimum size and resizability are WM_NORMAL_HINTS: a window that isn't resizable has the size last given it as
// both its minimum and its maximum, but while fullscreen is asked, so that the window manager can size it to the
// screen. A size below the minimum is raised to it, and a window below a new minimum grows to it. Fullscreen is
// _NET_WM_STATE_FULLSCREEN, asked of the window manager, which applies it: the window reads as fullscreen while
// _NET_WM_STATE holds it, and a size asked meanwhile is given once it no longer does. Bare X has no window manager, so
// there fullscreen is never entered. The cursor is x11_cursor.c's and the display x11_display.c's, which a move of the
// window or RandR's events report anew. While keep-awake holds, the server's screensaver is reset as the events are
// read, every cog_x11_screensaver_reset_interval in the loop's time.

// getpid, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/api.h"
#include "platform/builtin/linux/bundle.h"
#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/linux/x11.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <math.h>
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
    Atom wm_protocols, wm_delete_window, net_wm_ping, net_wm_pid, net_wm_name, net_wm_icon, utf8_string, net_wm_state,
        net_wm_state_hidden, net_wm_state_fullscreen;
} atoms;

// The window's state as last reported.
static cog_window_state state;

// Keep-awake as device.c last set it, and the loop's time from which the screensaver is next reset.
static bool kept_awake;
static double next_screensaver_reset;

// What the game asked that the window manager may not show yet.
static struct {
    cog_size size;     // the size last given the window
    cog_size min_size; // {0, 0} for none
    bool resizable;
    bool fullscreen; // as last asked, or as the window manager last entered or left it
    cog_size kept;   // a size asked in fullscreen, given once the window leaves it; {0, 0} for none
} asked;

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

// Minimised and fullscreen, as _NET_WM_STATE holds them.
static void read_wm_state(void) {
    unsigned long count;
    // Xlib gives a 32-bit property's items as longs.
    Atom *held = (Atom *)read_property(window, atoms.net_wm_state, XA_ATOM, &count);
    state.minimized = state.fullscreen = false;
    if (!held) return;
    for (unsigned long i = 0; i < count; i++) {
        state.minimized |= held[i] == atoms.net_wm_state_hidden;
        state.fullscreen |= held[i] == atoms.net_wm_state_fullscreen;
    }
    cog_xlib.XFree(held);
}

// WM_NORMAL_HINTS: the minimum asked, and the size last given as both minimum and maximum while the window isn't
// resizable and fullscreen isn't asked.
static void set_size_hints(void) {
    XSizeHints hints = {};
    if (asked.min_size.w) {
        hints.flags |= PMinSize;
        hints.min_width = asked.min_size.w;
        hints.min_height = asked.min_size.h;
    }
    if (!asked.resizable && !asked.fullscreen) {
        hints.flags |= PMinSize | PMaxSize;
        hints.min_width = hints.max_width = asked.size.w;
        hints.min_height = hints.max_height = asked.size.h;
    }
    cog_xlib.XSetWMNormalHints(connection, window, &hints);
}

// Raises size to the minimum asked.
static cog_size raise_to_min(cog_size size) {
    if (size.w < asked.min_size.w) size.w = asked.min_size.w;
    if (size.h < asked.min_size.h) size.h = asked.min_size.h;
    return size;
}

// Gives the window size, raised to the minimum, or keeps it for when the window leaves fullscreen.
static void resize(cog_size size) {
    size = raise_to_min(size);
    if (state.fullscreen) {
        asked.kept = size;
        return;
    }
    asked.size = size;
    if (!asked.resizable) set_size_hints();
    cog_xlib.XResizeWindow(connection, window, (unsigned)size.w, (unsigned)size.h);
}

// Asks the window manager for fullscreen, or to leave it, through the root, as EWMH has a mapped window ask.
static void ask_fullscreen(bool fullscreen) {
    asked.fullscreen = fullscreen;
    set_size_hints();
    XEvent event = {.xclient = {
                        .type = ClientMessage,
                        .window = window,
                        .message_type = atoms.net_wm_state,
                        .format = 32,
                        // Remove or add, the state, no second one, and a normal application as the source.
                        .data.l = {fullscreen ? 1 : 0, (long)atoms.net_wm_state_fullscreen, 0, 1},
                    }};
    cog_xlib.XSendEvent(connection, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &event);
}

// _NET_WM_STATE changed: the window manager may have entered fullscreen or left it, giving a size kept for that.
static void follow_wm_state(void) {
    bool was_fullscreen = state.fullscreen;
    read_wm_state();
    report();
    if (state.fullscreen == was_fullscreen) return;
    asked.fullscreen = state.fullscreen;
    set_size_hints();
    if (state.fullscreen || !asked.kept.w) return;
    cog_size kept = asked.kept;
    asked.kept = (cog_size){};
    resize(kept);
}

static void set_title(const char *title) {
    int length = (int)strlen(title);
    const unsigned char *bytes = (const unsigned char *)title;
    Atom properties[] = {atoms.net_wm_name, XA_WM_NAME};
    for (size_t i = 0; i < sizeof properties / sizeof *properties; i++)
        cog_xlib.XChangeProperty(connection, window, properties[i], atoms.utf8_string, 8, PropModeReplace, bytes,
                                 length);
}

// WM_CLASS's name and class, both the executable's file name.
static void set_class(void) {
    char *name = (char *)cog_linux_get_app_name();
    cog_xlib.XSetClassHint(connection, window, &(XClassHint){.res_name = name, .res_class = name});
}

// The items of _NET_WM_ICON a picture takes: its width, its height and its pixels.
static size_t count_icon_items(const cog_decoded_image *icon) {
    return 2 + (size_t)icon->size.w * (size_t)icon->size.h;
}

// _NET_WM_ICON: the icons beside the executable, one after another, each pixel ARGB with straight alpha: as many, from
// the smallest on, as fit in one request, which may be larger where the server takes large ones.
static void set_icon(void) {
    cog_decoded_image icons[cog_linux_icon_count];
    const size_t count = cog_linux_read_icons(icons);
    long longest = cog_xlib.XExtendedMaxRequestSize(connection);
    if (!longest) longest = cog_xlib.XMaxRequestSize(connection);
    // In the same units of 4 bytes: the request's own fields, its length's second part among them.
    constexpr size_t header = 7;
    size_t fitting = 0, item_count = 0;
    while (fitting < count && header + item_count + count_icon_items(&icons[fitting]) <= (size_t)longest)
        item_count += count_icon_items(&icons[fitting++]);
    if (item_count) {
        // Xlib takes a 32-bit property's items as longs.
        unsigned long *items = core_api->alloc(item_count * sizeof *items), *item = items;
        for (size_t i = 0; i < fitting; i++) {
            *item++ = (unsigned long)icons[i].size.w;
            *item++ = (unsigned long)icons[i].size.h;
            const uint8_t *end = icons[i].data + icons[i].data_size;
            for (const uint8_t *from = icons[i].data; from < end; from += 4)
                *item++ = (unsigned long)from[3] << 24 | (unsigned long)from[0] << 16 | (unsigned long)from[1] << 8 |
                          from[2];
        }
        cog_xlib.XChangeProperty(connection, window, atoms.net_wm_icon, XA_CARDINAL, 32, PropModeReplace,
                                 (unsigned char *)items, (int)item_count);
        core_api->free(items);
    }
    for (size_t i = 0; i < count; i++) cog_decoder_release_image(&icons[i]);
}

static void intern_atoms(void) {
    atoms.wm_protocols = cog_xlib.XInternAtom(connection, "WM_PROTOCOLS", False);
    atoms.wm_delete_window = cog_xlib.XInternAtom(connection, "WM_DELETE_WINDOW", False);
    atoms.net_wm_ping = cog_xlib.XInternAtom(connection, "_NET_WM_PING", False);
    atoms.net_wm_pid = cog_xlib.XInternAtom(connection, "_NET_WM_PID", False);
    atoms.net_wm_name = cog_xlib.XInternAtom(connection, "_NET_WM_NAME", False);
    atoms.net_wm_icon = cog_xlib.XInternAtom(connection, "_NET_WM_ICON", False);
    atoms.utf8_string = cog_xlib.XInternAtom(connection, "UTF8_STRING", False);
    atoms.net_wm_state = cog_xlib.XInternAtom(connection, "_NET_WM_STATE", False);
    atoms.net_wm_state_hidden = cog_xlib.XInternAtom(connection, "_NET_WM_STATE_HIDDEN", False);
    atoms.net_wm_state_fullscreen = cog_xlib.XInternAtom(connection, "_NET_WM_STATE_FULLSCREEN", False);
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
    asked = (typeof(asked)){.min_size = changes->min_size, .resizable = changes->resizable};
    asked.size = raise_to_min(changes->size);
    window = cog_xlib.XCreateWindow(
        connection, root, 0, 0, (unsigned)asked.size.w, (unsigned)asked.size.h, 0, CopyFromParent, InputOutput,
        CopyFromParent, CWEventMask,
        &(XSetWindowAttributes){.event_mask = StructureNotifyMask | FocusChangeMask | PropertyChangeMask | KeyPressMask |
                                              KeyReleaseMask});
    cog_xlib.XSetWMProtocols(connection, window, (Atom[]){atoms.wm_delete_window, atoms.net_wm_ping}, 2);
    // The window manager's ping names the process to end through _NET_WM_PID.
    long pid = getpid();
    cog_xlib.XChangeProperty(connection, window, atoms.net_wm_pid, XA_CARDINAL, 32, PropModeReplace,
                             (unsigned char *)&pid, 1);
    set_class();
    set_icon();
    set_title(changes->title ? changes->title : "");
    // Fullscreen asked before the window maps is its own _NET_WM_STATE, as EWMH has a window not yet mapped ask it.
    asked.fullscreen = changes->fullscreen_set && changes->fullscreen;
    if (asked.fullscreen)
        cog_xlib.XChangeProperty(connection, window, atoms.net_wm_state, XA_ATOM, 32, PropModeReplace,
                                 (unsigned char *)&(long){(long)atoms.net_wm_state_fullscreen}, 1);
    set_size_hints();
    // The root's resources, for the scale.
    cog_xlib.XSelectInput(connection, root, PropertyChangeMask);
    cog_xlib.XMapWindow(connection, window);
    cog_xlib.XFlush(connection);
    cog_x11_open_keyboard();
    cog_x11_apply_text_input(changes);
    cog_x11_open_mouse();
    state = (cog_window_state){.size = asked.size, .scale = read_scale()};
    report();
    cog_x11_apply_cursor(changes);
    cog_x11_follow_display();
    cog_xlib.XFlush(connection);
    return nullptr;
}

void cog_x11_apply_window_changes(const cog_window_changes *changes) {
    if (changes->title) set_title(changes->title);
    if (changes->resizable_set) asked.resizable = changes->resizable;
    if (changes->min_size.w) asked.min_size = changes->min_size;
    if (changes->resizable_set || changes->min_size.w) set_size_hints();
    if (changes->size.w)
        resize(changes->size);
    else if (changes->min_size.w && !state.fullscreen &&
             (state.size.w < asked.min_size.w || state.size.h < asked.min_size.h))
        resize(state.size);
    if (changes->fullscreen_set) ask_fullscreen(changes->fullscreen);
    cog_x11_apply_cursor(changes);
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
        // A move as well as a resize may take the window to another monitor.
        if (event->xconfigure.width != state.size.w || event->xconfigure.height != state.size.h) {
            state.size = (cog_size){event->xconfigure.width, event->xconfigure.height};
            report();
        }
        cog_x11_report_display();
        cog_x11_place_candidates();
        break;
    case FocusIn:
    case FocusOut:
        if (event->xfocus.mode == NotifyGrab || event->xfocus.mode == NotifyUngrab) break;
        // A child's focus is still the window's, and the pointer's position says nothing of the keyboard's focus.
        if (event->xfocus.detail == NotifyInferior || event->xfocus.detail == NotifyPointer) break;
        state.focused = event->type == FocusIn;
        cog_ibus_set_focus(state.focused);
        if (!state.focused) cog_linux_drop_composition();
        report();
        if (!state.focused) cog_x11_cursor_focus_lost();
        break;
    case PropertyNotify:
        if (event->xproperty.window == window && event->xproperty.atom == atoms.net_wm_state)
            follow_wm_state();
        else if (event->xproperty.window == root && event->xproperty.atom == XA_RESOURCE_MANAGER) {
            state.scale = read_scale();
            report();
        }
        break;
    case MapNotify:
        if (event->xmap.window == window) mapped = true;
        break;
    case UnmapNotify:
        if (event->xunmap.window != window) break;
        mapped = false;
        cog_x11_cursor_unmapped();
        break;
    default:
        cog_x11_read_keyboard_event(event);
        cog_x11_read_mouse_event(event);
        cog_x11_read_display_event(event);
        break;
    }
}

void cog_x11_read_events(void) {
    // Sent with the events' read, which flushes the connection.
    if (kept_awake && cog_hooks.clock() >= next_screensaver_reset) {
        cog_xlib.XResetScreenSaver(connection);
        next_screensaver_reset = cog_hooks.clock() + cog_x11_screensaver_reset_interval;
    }
    XEvent event;
    while (cog_xlib.XPending(connection)) {
        cog_xlib.XNextEvent(connection, &event);
        handle(&event);
    }
    cog_x11_follow_keyboard_changes();
    cog_ibus_read();
    cog_x11_hold_cursor();
}

void cog_x11_wait_until_mapped(void) {
    XEvent event;
    while (!mapped) {
        cog_xlib.XNextEvent(connection, &event);
        handle(&event);
    }
}

void cog_x11_close_window_now(void) {
    cog_x11_cursor_focus_lost();
    cog_xlib.XUnmapWindow(connection, window);
    cog_xlib.XSync(connection, False);
}

void cog_x11_keep_awake(bool awake) {
    kept_awake = awake;
    next_screensaver_reset = -INFINITY;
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
