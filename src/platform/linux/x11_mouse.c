// Linux's X11 mouse, read through XInput 2 from the window's events into the input snapshot (api.md, Input;
// architecture.md, Input: Mouse; x11.h), as SDL's X11 code reads it:
//
// - XI2's motion, selected on the window with its buttons, which stops the core events of the same kinds, gives the
//   position in window pixels, and its change from the last position adds up into the delta; the first move after the
//   window opens or the lock goes places the mouse with none. While the lock holds the cursor, the position stays and
//   the delta is XI2's raw motion, selected on the root only then: the device's own counts, unaccelerated and not
//   stopped at the window's edge. The server sends the client holding the lock's grab each raw event twice, so one with
//   the time, device and counts of the one before is dropped, as SDL drops it.
// - Buttons 1, 2 and 3 are left, middle and right; 8 and 9 are back and forward.
// - Buttons 4 and 5 are a notch each on Y, 4 away from the user, cog's +Y; 6 and 7 a notch each on X, 7 to the right. A
//   device with scroll valuators, as a touchpad, scrolls by a valuator's change over its increment, and the buttons the
//   server emulates from them, marked XIPointerEmulated, are dropped, so no notch counts twice; so is the valuators'
//   motion the server emulates from a wheel's buttons, which count themselves. A valuator's first value, and its first
//   after the pointer enters the window, sets where its changes count from; a device's valuators are asked of the
//   server at its first motion, and again after the devices change. X11 does not tell a precise device, so a turn of
//   a fraction of a notch is listed precise.
//
// libXi.so.6 is loaded as the window opens; without it, or the server's XI2, the window reads no mouse, which is
// logged. A focus loss releases the buttons through the shared code, which hears it from the window's report.

#include "core/core.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

// The XI2 version asked: 2.1 has scroll valuators, and raw motion while a grab, as the lock's, is held.
constexpr int xi_major = 2, xi_minor = 1;

// The most scroll valuators kept for a device, and the most devices kept, all forgotten when another comes.
constexpr int most_scroll_valuators = 4, most_devices = 16;

typedef struct scroll_valuator {
    int number; // among the device's valuators
    bool horizontal;
    double increment; // the change of one notch, down or to the right
    double last_value;
    bool last_known; // last_value counts: set since the pointer entered the window
} scroll_valuator;

// A device's scroll valuators, none for most.
typedef struct scroll_device {
    int id; // XI2's, the source of the events
    int valuator_count;
    scroll_valuator valuators[most_scroll_valuators];
} scroll_device;

static struct {
    int xi_opcode;       // XInputExtension's major opcode; -1 while the window reads no mouse
    bool locked;         // the lock is held, raw motion selected
    bool position_known; // a move placed the mouse since the window opened or the lock went
    struct {
        Time time;
        int device;
        cog_vec2 moved;
    } last_raw_motion; // the last raw motion read, to drop its copy
    int device_count;
    scroll_device devices[most_devices];
} mouse = {.xi_opcode = -1};

// Selects on window, for device, the XI2 events of types, replacing what was selected: none for a count of 0.
static void select_xi2_events(Window window, int device, const int *types, int count) {
    unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};
    for (int i = 0; i < count; i++) XISetMask(bits, types[i]);
    cog_xi.XISelectEvents(cog_x11_connection(), window, &(XIEventMask){device, sizeof bits, bits}, 1);
}

void cog_x11_open_mouse(void) {
    Display *connection = cog_x11_connection();
    const char *why_not = cog_xi_load();
    int event_base, error_base, major = xi_major, minor = xi_minor;
    if (!why_not &&
        !cog_xlib.XQueryExtension(connection, "XInputExtension", &mouse.xi_opcode, &event_base, &error_base))
        why_not = "the X server has no XInput";
    else if (!why_not && cog_xi.XIQueryVersion(connection, &major, &minor) != Success)
        why_not = "the X server has no XInput 2";
    if (why_not) {
        mouse.xi_opcode = -1;
        core_api->log(COG_LOG_WARN, "mouse: the X11 window reads no mouse, since %s", why_not);
        return;
    }
    select_xi2_events(cog_x11_window(), XIAllMasterDevices,
                      (const int[]){XI_Motion, XI_ButtonPress, XI_ButtonRelease, XI_Enter, XI_DeviceChanged}, 5);
    // The devices plugged and unplugged, which XI2 tells only for every device.
    select_xi2_events(DefaultRootWindow(connection), XIAllDevices, (const int[]){XI_HierarchyChanged}, 1);
}

void cog_x11_set_mouse_locked(bool locked) {
    mouse.locked = locked;
    mouse.position_known = false;
    if (mouse.xi_opcode < 0) return;
    select_xi2_events(DefaultRootWindow(cog_x11_connection()), XIAllMasterDevices, (const int[]){XI_RawMotion},
                      locked ? 1 : 0);
}

// The device of id, its scroll valuators asked of the server where it is not kept.
static scroll_device *find_device(int id) {
    for (int i = 0; i < mouse.device_count; i++)
        if (mouse.devices[i].id == id) return &mouse.devices[i];
    if (mouse.device_count == most_devices) mouse.device_count = 0;
    scroll_device *device = &mouse.devices[mouse.device_count++];
    *device = (scroll_device){.id = id};
    int count = 0;
    XIDeviceInfo *info = cog_xi.XIQueryDevice(cog_x11_connection(), id, &count);
    for (int i = 0; info && count > 0 && i < info->num_classes; i++) {
        const XIScrollClassInfo *scroll = (const XIScrollClassInfo *)info->classes[i];
        if (scroll->type != XIScrollClass || scroll->increment == 0 || device->valuator_count == most_scroll_valuators)
            continue;
        device->valuators[device->valuator_count++] = (scroll_valuator){
            .number = scroll->number,
            .horizontal = scroll->scroll_type == XIScrollTypeHorizontal,
            .increment = scroll->increment,
        };
    }
    if (info) cog_xi.XIFreeDeviceInfo(info);
    return device;
}

static scroll_valuator *find_scroll_valuator(scroll_device *device, int number) {
    for (int i = 0; i < device->valuator_count; i++)
        if (device->valuators[i].number == number) return &device->valuators[i];
    return nullptr;
}

// The scroll valuators event moves, each by its change over its increment, down and to the right being positive, unless
// the server emulated the motion from a wheel's buttons.
static void scroll(const XIDeviceEvent *event) {
    scroll_device *device = find_device(event->sourceid);
    if (!device->valuator_count) return;
    const double *value = event->valuators.values;
    cog_vec2 notches = {};
    for (int number = 0; number < event->valuators.mask_len * 8; number++) {
        if (!XIMaskIsSet(event->valuators.mask, number)) continue;
        scroll_valuator *valuator = find_scroll_valuator(device, number);
        double now = *value++;
        if (!valuator) continue;
        if (valuator->last_known && !(event->flags & XIPointerEmulated)) {
            float moved = (float)((now - valuator->last_value) / valuator->increment);
            if (valuator->horizontal)
                notches.x += moved;
            else
                notches.y -= moved;
        }
        valuator->last_value = now;
        valuator->last_known = true;
    }
    if (notches.x != 0 || notches.y != 0)
        cog_input_mouse_wheel(notches, cog_input_wheel_turned_a_fraction(notches));
}

static void move(const XIDeviceEvent *event) {
    scroll(event);
    if (mouse.locked) return;
    cog_vec2 position = {(float)event->event_x, (float)event->event_y};
    if (mouse.position_known)
        cog_input_mouse_move(position);
    else
        cog_input_mouse_motion(position, (cog_vec2){});
    mouse.position_known = true;
}

// Valuators 0 and 1, X and Y, as the device counted them.
static void move_raw(const XIRawEvent *event) {
    if (!mouse.locked) return;
    float moved[2] = {};
    const double *value = event->raw_values;
    for (int number = 0; number < 2 && number < event->valuators.mask_len * 8; number++)
        if (XIMaskIsSet(event->valuators.mask, number)) moved[number] = (float)*value++;
    if (event->time == mouse.last_raw_motion.time && event->sourceid == mouse.last_raw_motion.device &&
        moved[0] == mouse.last_raw_motion.moved.x && moved[1] == mouse.last_raw_motion.moved.y)
        return;
    mouse.last_raw_motion = (typeof(mouse.last_raw_motion)){event->time, event->sourceid, {moved[0], moved[1]}};
    cog_input_mouse_delta(mouse.last_raw_motion.moved);
}

static void press(const XIDeviceEvent *event, bool down) {
    // The wheel's buttons count as they go down, unless the server emulates them from scroll valuators read already.
    bool notch = down && !(event->flags & XIPointerEmulated);
    switch (event->detail) {
    case 1: cog_input_mouse_button(COG_MOUSE_LEFT, down); break;
    case 2: cog_input_mouse_button(COG_MOUSE_MIDDLE, down); break;
    case 3: cog_input_mouse_button(COG_MOUSE_RIGHT, down); break;
    case 4:
        if (notch) cog_input_mouse_wheel((cog_vec2){0, 1}, false);
        break;
    case 5:
        if (notch) cog_input_mouse_wheel((cog_vec2){0, -1}, false);
        break;
    case 6:
        if (notch) cog_input_mouse_wheel((cog_vec2){-1, 0}, false);
        break;
    case 7:
        if (notch) cog_input_mouse_wheel((cog_vec2){1, 0}, false);
        break;
    case 8: cog_input_mouse_button(COG_MOUSE_BACK, down); break;
    case 9: cog_input_mouse_button(COG_MOUSE_FORWARD, down); break;
    default: break;
    }
}

// The pointer entered the window: the scroll valuators may have moved elsewhere, so each change counts from the next.
static void forget_scroll_values(void) {
    for (int i = 0; i < mouse.device_count; i++)
        for (int j = 0; j < mouse.devices[i].valuator_count; j++) mouse.devices[i].valuators[j].last_known = false;
}

void cog_x11_read_xi2_event(const XGenericEventCookie *cookie) {
    switch (cookie->evtype) {
    case XI_Motion: move(cookie->data); break;
    case XI_RawMotion: move_raw(cookie->data); break;
    case XI_ButtonPress: press(cookie->data, true); break;
    case XI_ButtonRelease: press(cookie->data, false); break;
    case XI_Enter: forget_scroll_values(); break;
    case XI_DeviceChanged:
    case XI_HierarchyChanged: mouse.device_count = 0; break;
    default: break;
    }
}

void cog_x11_read_mouse_event(XEvent *event) {
    XGenericEventCookie *cookie = &event->xcookie;
    if (cookie->type != GenericEvent || cookie->extension != mouse.xi_opcode) return;
    Display *connection = cog_x11_connection();
    if (!cog_xlib.XGetEventData(connection, cookie)) return;
    cog_x11_read_xi2_event(cookie);
    cog_xlib.XFreeEventData(connection, cookie);
}
