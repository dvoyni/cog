// Linux's X11 keyboard: keys read by their place from the window's key events, their labels from the server's keymap
// through xkbcommon-x11, and typed text through the locale's Compose sequences (architecture.md, Input and Platform
// code; x11.h).
//
// A key event's keycode is its evdev code plus 8, read through keyboard.c's table, which Wayland's keys share; a code
// with no cog_key is dropped. XKB's detectable autorepeat is set as the keyboard opens, so a held key comes as presses
// alone, the first one the press and each after it the system's repeat. Where the server refuses it, a release followed
// by a press of the same key at the same time is its repeat, and the release is dropped, as the Go engine's host did.
//
// The labels come from the server's keymap and state, taken through xkbcommon-x11, libxkbcommon-x11.so.0, on the
// connection libX11-xcb.so.1 gives, both loaded at run time beside libxkbcommon.so.0: so keyboard.c reads them from a
// keymap as Wayland's compositor gives one. They are read again once after the events of a frame where XKB told of a
// new keyboard or keymap, which setxkbmap sends several of, and after one where it told of a new group. Without those
// libraries, or XKB, keys show their US labels, which is logged once.
//
// While text input is on, each key going down and up goes to IBus (ibus.c), which reads it once it answers, and while
// IBus counts as gone, each key is read at once and each going down, a held key's repeats included, is typed through
// keyboard.c's Compose state, both with the modifiers and group in force, which XKB's state events keep in the
// server's state as they change, as Qt's xcb code keeps it. Without the server's keymap, no text is typed. Turning
// text input on looks IBus up again; turning it off lets IBus go and drops a sequence in progress, as x11_window.c
// drops it when the focus goes. IBus places its candidates at the candidate area's caret, in the root window's pixels,
// sent again as the window moves.

#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/linux/x11.h"
#include "platform/builtin/platform.h"

#include <dlfcn.h>
#include <math.h>
#include <stdio.h>

// libX11-xcb's and libxkbcommon-x11's functions cog calls, as Xlib-xcb.h and xkbcommon-x11.h 1.13.3 declare them,
// whose headers would bring xcb's, which cog does not vendor.
typedef struct xcb_connection_t xcb_connection_t;
xcb_connection_t *XGetXCBConnection(Display *display);
int xkb_x11_setup_xkb_extension(xcb_connection_t *connection, uint16_t major_xkb_version, uint16_t minor_xkb_version,
                                int flags, uint16_t *major_xkb_version_out, uint16_t *minor_xkb_version_out,
                                uint8_t *base_event_out, uint8_t *base_error_out);
int32_t xkb_x11_get_core_keyboard_device_id(xcb_connection_t *connection);
struct xkb_keymap *xkb_x11_keymap_new_from_device(struct xkb_context *context, xcb_connection_t *connection,
                                                  int32_t device_id, enum xkb_keymap_compile_flags flags);
struct xkb_state *xkb_x11_state_new_from_device(struct xkb_keymap *keymap, xcb_connection_t *connection,
                                                int32_t device_id);

#define COG_XKBCOMMON_X11_FUNCTIONS(X)                                                                                 \
    X(xkb_x11_get_core_keyboard_device_id)                                                                             \
    X(xkb_x11_keymap_new_from_device)                                                                                  \
    X(xkb_x11_setup_xkb_extension)                                                                                     \
    X(xkb_x11_state_new_from_device)

#define COG_XKBCOMMON_X11_FIELD(name) typeof(name) *name;
static struct {
    COG_XKBCOMMON_X11_FUNCTIONS(COG_XKBCOMMON_X11_FIELD)
} xkbcommon_x11;
#undef COG_XKBCOMMON_X11_FIELD

static typeof(XGetXCBConnection) *get_xcb_connection;

static const char xkbcommon_x11_library[] = "libxkbcommon-x11.so.0", x11_xcb_library[] = "libX11-xcb.so.1";

static struct {
    int xkb_event_base;      // XKB's first event code; -1 where the server has no XKB
    bool detectable;         // whether the server took detectable autorepeat
    bool keymap_stale;       // whether XKB told of a new keyboard or keymap since the keymap was read
    bool labels_stale;       // whether XKB told of a new group since the labels were read
    cog_text_input kind;     // text input's, COG_TEXT_INPUT_OFF while it is off
    xcb_connection_t *xcb;   // the window's connection, as xcb's; NULL until xkbcommon-x11 set XKB up on it
    int32_t device;          // the core keyboard's XInput device
    struct xkb_state *state; // the server's, with its keymap, as last read; kept as XKB tells of a new state
    bool area_set;           // the candidate area is known
    cog_rect area;           // the candidate area, in window pixels, and its caret in from its left
    float caret_x;
} keyboard = {.xkb_event_base = -1};

// Loads xkbcommon-x11 and libX11-xcb, once: NULL, or why they could not, the same each time.
static const char *load_xkbcommon_x11(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    void *library = dlopen(xkbcommon_x11_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", xkbcommon_x11_library, dlerror());
        return why_not;
    }
#define COG_XKBCOMMON_X11_LOAD(name)                                                                                   \
    xkbcommon_x11.name = (typeof(name) *)dlsym(library, #name);                                                        \
    if (!xkbcommon_x11.name) {                                                                                         \
        snprintf(why_not, sizeof why_not, "%s lacks %s", xkbcommon_x11_library, #name);                                \
        return why_not;                                                                                                \
    }
    COG_XKBCOMMON_X11_FUNCTIONS(COG_XKBCOMMON_X11_LOAD)
#undef COG_XKBCOMMON_X11_LOAD
    library = dlopen(x11_xcb_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", x11_xcb_library, dlerror());
        return why_not;
    }
    get_xcb_connection = (typeof(XGetXCBConnection) *)dlsym(library, "XGetXCBConnection");
    if (!get_xcb_connection) snprintf(why_not, sizeof why_not, "%s lacks XGetXCBConnection", x11_xcb_library);
    return why_not[0] ? why_not : nullptr;
}

// Sets XKB up for xkbcommon-x11 on the window's connection, once: NULL, or why it could not, the same each time.
static const char *set_up_xkbcommon_x11(void) {
    static const char *why_not;
    static bool tried;
    if (tried) return why_not;
    tried = true;
    why_not = cog_xkbcommon_load();
    if (!why_not) why_not = load_xkbcommon_x11();
    if (why_not) return why_not;
    xcb_connection_t *xcb = get_xcb_connection(cog_x11_connection());
    if (!xkbcommon_x11.xkb_x11_setup_xkb_extension(xcb, XkbMajorVersion, XkbMinorVersion, 0, nullptr, nullptr,
                                                   nullptr, nullptr))
        return why_not = "xkbcommon-x11 could not set XKB up";
    keyboard.device = xkbcommon_x11.xkb_x11_get_core_keyboard_device_id(xcb);
    if (keyboard.device < 0) return why_not = "xkbcommon-x11 found no core keyboard";
    keyboard.xcb = xcb;
    return nullptr;
}

// Reads the server's keymap and state, and the labels from them: the US labels where they cannot be read.
static void read_keymap(void) {
    keyboard.keymap_stale = keyboard.labels_stale = false;
    const char *why_not = set_up_xkbcommon_x11();
    if (why_not) {
        cog_linux_use_us_labels(why_not);
        return;
    }
    struct xkb_keymap *keymap = xkbcommon_x11.xkb_x11_keymap_new_from_device(
        cog_xkbcommon_context(), keyboard.xcb, keyboard.device, XKB_KEYMAP_COMPILE_NO_FLAGS);
    struct xkb_state *state =
        keymap ? xkbcommon_x11.xkb_x11_state_new_from_device(keymap, keyboard.xcb, keyboard.device) : nullptr;
    // The state holds the keymap.
    if (keymap) cog_xkbcommon.xkb_keymap_unref(keymap);
    if (!state) {
        cog_linux_use_us_labels("xkbcommon-x11 could not read the X server's keymap");
        return;
    }
    if (keyboard.state) cog_xkbcommon.xkb_state_unref(keyboard.state);
    keyboard.state = state;
    cog_linux_read_labels(state);
}

void cog_x11_open_keyboard(void) {
    Display *connection = cog_x11_connection();
    int opcode, error_base, major = XkbMajorVersion, minor = XkbMinorVersion;
    // Xlib's XKB, which this sets up on the connection, reads XKB's events.
    if (!cog_xlib.XkbQueryExtension(connection, &opcode, &keyboard.xkb_event_base, &error_base, &major, &minor)) {
        keyboard.xkb_event_base = -1;
        cog_linux_use_us_labels("the X server has no XKB");
        return;
    }
    Bool supported = False;
    keyboard.detectable = cog_xlib.XkbSetDetectableAutoRepeat(connection, True, &supported) && supported;
    unsigned long keymap_events = XkbNewKeyboardNotifyMask | XkbMapNotifyMask;
    cog_xlib.XkbSelectEvents(connection, XkbUseCoreKbd, keymap_events, keymap_events);
    unsigned long state_changes = XkbModifierStateMask | XkbGroupStateMask;
    cog_xlib.XkbSelectEventDetails(connection, XkbUseCoreKbd, XkbStateNotify, state_changes, state_changes);
    read_keymap();
}

// Whether released, a key going up, is the first half of the release and press a server without detectable autorepeat
// makes of a repeat: the event queued next is a press of the same key in the same window at the same time.
static bool is_repeat_release(const XKeyEvent *released) {
    Display *connection = cog_x11_connection();
    if (!cog_xlib.XEventsQueued(connection, QueuedAfterReading)) return false;
    XEvent next;
    cog_xlib.XPeekEvent(connection, &next);
    return next.type == KeyPress && next.xkey.keycode == released->keycode && next.xkey.time == released->time &&
           next.xkey.window == released->window;
}

static void read_key(const XKeyEvent *event) {
    bool down = event->type == KeyPress;
    if (!down && !keyboard.detectable && is_repeat_release(event)) return;
    // IBus, where it holds the key, reads it as it answers; else the key is read, and, while text input is on, a key
    // cog names no key for too, typed through Compose after it, so the ordered events list its text after its press.
    if (keyboard.state && cog_ibus_hold_key(keyboard.state, event->keycode, down)) return;
    bool typing = keyboard.kind != COG_TEXT_INPUT_OFF && keyboard.state;
    cog_input_key(cog_linux_key_of_xkb_keycode(event->keycode), down);
    if (typing && down) cog_linux_type_key(keyboard.state, event->keycode);
}

void cog_x11_read_keyboard_event(const XEvent *event) {
    if (event->type == KeyPress || event->type == KeyRelease) {
        read_key(&event->xkey);
        return;
    }
    if (event->type != keyboard.xkb_event_base) return;
    const XkbEvent *xkb = (const XkbEvent *)event;
    switch (xkb->any.xkb_type) {
    case XkbNewKeyboardNotify:
    case XkbMapNotify: keyboard.keymap_stale = true; break;
    case XkbStateNotify:
        if (!keyboard.state) break;
        cog_xkbcommon.xkb_state_update_mask(keyboard.state, xkb->state.base_mods, xkb->state.latched_mods,
                                            xkb->state.locked_mods, (xkb_layout_index_t)xkb->state.base_group,
                                            (xkb_layout_index_t)xkb->state.latched_group,
                                            (xkb_layout_index_t)xkb->state.locked_group);
        if (xkb->state.changed & XkbGroupStateMask) keyboard.labels_stale = true;
        break;
    default: break;
    }
}

void cog_x11_follow_keyboard_changes(void) {
    if (keyboard.keymap_stale)
        read_keymap();
    else if (keyboard.labels_stale) {
        keyboard.labels_stale = false;
        cog_linux_read_labels(keyboard.state);
    }
}

void cog_x11_place_candidates(void) {
    if (!keyboard.area_set || keyboard.kind == COG_TEXT_INPUT_OFF) return;
    Display *connection = cog_x11_connection();
    int x = 0, y = 0;
    Window child;
    if (!cog_xlib.XTranslateCoordinates(connection, cog_x11_window(), DefaultRootWindow(connection),
                                        (int)lroundf(keyboard.area.x + keyboard.caret_x), (int)lroundf(keyboard.area.y),
                                        &x, &y, &child))
        return;
    cog_ibus_place_candidates(x, y, 1, (int32_t)lroundf(keyboard.area.h), false);
}

void cog_x11_apply_text_input(const cog_window_changes *changes) {
    if (changes->text_input_area_set) {
        keyboard.area_set = true;
        keyboard.area = changes->text_input_area;
        keyboard.caret_x = changes->text_input_caret_x;
        cog_x11_place_candidates();
    }
    if (!changes->text_input_set || changes->text_input == keyboard.kind) return;
    keyboard.kind = changes->text_input;
    if (keyboard.kind != COG_TEXT_INPUT_OFF) {
        cog_ibus_turn_on(keyboard.kind);
        // Where the window moved while text input was off.
        cog_x11_place_candidates();
        return;
    }
    cog_ibus_turn_off();
    cog_linux_drop_composition();
}
