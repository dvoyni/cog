// Linux's Wayland mouse, read from the seat's wl_pointer into the input snapshot (api.md, Input; architecture.md,
// Input: Mouse; wayland.h), as SDL's Wayland code reads it:
//
// - The pointer's events count while it is over the window's surface, from its enter to its leave, not over a libdecor
//   frame's decorations. Positions are the surface's logical units times the window's scale, so window pixels, and
//   their change from the last position adds up into the delta; the enter, and the first motion after the lock goes,
//   place the mouse with none. While the lock holds the cursor, pointer motion is dropped, the position staying, and
//   the delta is relative-pointer's unaccelerated motion: the device's own counts, not stopped at the window's edge.
// - BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE and BTN_EXTRA are left, right, middle, back and forward. A leave releases
//   the buttons still down, whose releases the compositor sends to no one, and so does losing the pointer.
// - The wheel's axes add up until the frame that closes them: each axis gives its value120 over 120, else its discrete
//   steps, else its continuous value over 10, as SDL counts them. The vertical axis is positive toward the user, so it
//   is turned for cog's +Y; the horizontal one is already +X to the right. An axis whose relative direction is
//   inverted, as natural scrolling inverts it, is turned back to the device's own direction. A frame whose axis
//   source is a finger or a continuous device, as a trackpad, is listed precise; a pointer older than version 5 tells
//   no source, and sends no frames, so each of its axis events counts at once, precise where it turns a fraction of a
//   notch.
//
// The seat's pointer is taken as the window opens, and followed as the seat's capabilities change; the cursor is
// wayland_cursor.c's, set at each enter with its serial. A focus loss releases the buttons through the shared code,
// which hears it from the window's report.

#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/platform.h"
#include "cog.h"

#include <linux/input-event-codes.h>

struct wl_pointer *cog_wayland_pointer;

static struct zwp_relative_pointer_v1 *relative_pointer;

// An axis's events since the last frame.
typedef struct axis_events {
    bool continuous_heard, discrete_heard, value120_heard;
    double continuous;
    int32_t discrete, value120;
    bool inverted; // its relative direction is inverted, as by natural scrolling
} axis_events;

static struct {
    bool inside;         // over the window's surface, from its enter to its leave
    uint32_t enter_serial;
    bool locked;         // the lock holds the cursor
    bool position_known; // the enter, or a motion since the lock went, placed the mouse
    bool unframed;       // the pointer sends no frames, being older than version 5
    uint32_t buttons_down; // each bit a cog_mouse_button
    axis_events axes[2];   // by WL_POINTER_AXIS_
    bool source_heard;     // since the last frame
    uint32_t source;       // WL_POINTER_AXIS_SOURCE_, where heard
} mouse;

static cog_vec2 scale_to_pixels(double x, double y) {
    float scale = cog_wayland_scale();
    return (cog_vec2){(float)(x * scale), (float)(y * scale)};
}

static void release_buttons(void) {
    for (int button = 0; mouse.buttons_down; button++) {
        if (!(mouse.buttons_down & 1u << button)) continue;
        mouse.buttons_down &= ~(1u << button);
        cog_input_mouse_button((cog_mouse_button)button, false);
    }
}

void cog_wayland_hear_pointer_enter(uint32_t serial, double x, double y) {
    mouse.inside = true;
    mouse.enter_serial = serial;
    if (!mouse.locked) {
        cog_input_mouse_motion(scale_to_pixels(x, y), (cog_vec2){});
        mouse.position_known = true;
    }
    cog_wayland_show_cursor();
}

void cog_wayland_hear_pointer_leave(void) {
    mouse.inside = false;
    release_buttons();
}

void cog_wayland_hear_pointer_motion(double x, double y) {
    if (!mouse.inside || mouse.locked) return;
    cog_vec2 position = scale_to_pixels(x, y);
    if (mouse.position_known)
        cog_input_mouse_move(position);
    else
        cog_input_mouse_motion(position, (cog_vec2){});
    mouse.position_known = true;
}

void cog_wayland_hear_pointer_button(uint32_t button, uint32_t state) {
    if (!mouse.inside) return;
    cog_mouse_button pressed;
    switch (button) {
    case BTN_LEFT: pressed = COG_MOUSE_LEFT; break;
    case BTN_RIGHT: pressed = COG_MOUSE_RIGHT; break;
    case BTN_MIDDLE: pressed = COG_MOUSE_MIDDLE; break;
    case BTN_SIDE: pressed = COG_MOUSE_BACK; break;
    case BTN_EXTRA: pressed = COG_MOUSE_FORWARD; break;
    default: return;
    }
    bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
    if (down)
        mouse.buttons_down |= 1u << pressed;
    else
        mouse.buttons_down &= ~(1u << pressed);
    cog_input_mouse_button(pressed, down);
}

// The axis's events, unless the pointer is elsewhere or axis is none cog reads.
static axis_events *events_of_axis(uint32_t axis) {
    return mouse.inside && axis <= WL_POINTER_AXIS_HORIZONTAL_SCROLL ? &mouse.axes[axis] : nullptr;
}

void cog_wayland_hear_pointer_axis(uint32_t axis, double value) {
    axis_events *events = events_of_axis(axis);
    if (!events) return;
    events->continuous += value;
    events->continuous_heard = true;
    if (mouse.unframed) cog_wayland_hear_pointer_frame();
}

void cog_wayland_hear_pointer_axis_discrete(uint32_t axis, int32_t discrete) {
    axis_events *events = events_of_axis(axis);
    if (!events) return;
    events->discrete += discrete;
    events->discrete_heard = true;
}

void cog_wayland_hear_pointer_axis_value120(uint32_t axis, int32_t value120) {
    axis_events *events = events_of_axis(axis);
    if (!events) return;
    events->value120 += value120;
    events->value120_heard = true;
}

void cog_wayland_hear_pointer_axis_relative_direction(uint32_t axis, uint32_t direction) {
    axis_events *events = events_of_axis(axis);
    if (events) events->inverted = direction == WL_POINTER_AXIS_RELATIVE_DIRECTION_INVERTED;
}

void cog_wayland_hear_pointer_axis_source(uint32_t source) {
    if (!mouse.inside) return;
    mouse.source = source;
    mouse.source_heard = true;
}

// The notches an axis's events give, in the axis's own direction.
static float count_notches(const axis_events *events) {
    float notches = events->value120_heard   ? events->value120 / 120.0f
                    : events->discrete_heard ? (float)events->discrete
                                             : (float)(events->continuous / 10);
    return events->inverted ? -notches : notches;
}

void cog_wayland_hear_pointer_frame(void) {
    cog_vec2 notches = {count_notches(&mouse.axes[WL_POINTER_AXIS_HORIZONTAL_SCROLL]),
                        -count_notches(&mouse.axes[WL_POINTER_AXIS_VERTICAL_SCROLL])};
    bool precise = mouse.source_heard ? mouse.source == WL_POINTER_AXIS_SOURCE_FINGER ||
                                            mouse.source == WL_POINTER_AXIS_SOURCE_CONTINUOUS
                                      : cog_input_wheel_turned_a_fraction(notches);
    mouse.axes[0] = mouse.axes[1] = (axis_events){};
    mouse.source_heard = false;
    if (notches.x != 0 || notches.y != 0) cog_input_mouse_wheel(notches, precise);
}

void cog_wayland_hear_relative_motion(double unaccelerated_x, double unaccelerated_y) {
    if (mouse.locked) cog_input_mouse_delta((cog_vec2){(float)unaccelerated_x, (float)unaccelerated_y});
}

void cog_wayland_set_mouse_locked(bool locked) {
    mouse.locked = locked;
    mouse.position_known = false;
}

bool cog_wayland_pointer_inside(void) {
    return mouse.inside;
}

uint32_t cog_wayland_pointer_enter_serial(void) {
    return mouse.enter_serial;
}

// ---- The listeners, handing the events of the window's surface on

static void hear_enter(void *, struct wl_pointer *, uint32_t serial, struct wl_surface *entered, wl_fixed_t x,
                       wl_fixed_t y) {
    if (entered == cog_wayland_surface())
        cog_wayland_hear_pointer_enter(serial, wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void hear_leave(void *, struct wl_pointer *, uint32_t, struct wl_surface *left) {
    if (left == cog_wayland_surface()) cog_wayland_hear_pointer_leave();
}

static void hear_motion(void *, struct wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    cog_wayland_hear_pointer_motion(wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void hear_button(void *, struct wl_pointer *, uint32_t, uint32_t, uint32_t button, uint32_t state) {
    cog_wayland_hear_pointer_button(button, state);
}

static void hear_axis(void *, struct wl_pointer *, uint32_t, uint32_t axis, wl_fixed_t value) {
    cog_wayland_hear_pointer_axis(axis, wl_fixed_to_double(value));
}

static void hear_frame(void *, struct wl_pointer *) {
    cog_wayland_hear_pointer_frame();
}

static void hear_axis_source(void *, struct wl_pointer *, uint32_t source) {
    cog_wayland_hear_pointer_axis_source(source);
}

static void hear_axis_stop(void *, struct wl_pointer *, uint32_t, uint32_t) {}

static void hear_axis_discrete(void *, struct wl_pointer *, uint32_t axis, int32_t discrete) {
    cog_wayland_hear_pointer_axis_discrete(axis, discrete);
}

static void hear_axis_value120(void *, struct wl_pointer *, uint32_t axis, int32_t value120) {
    cog_wayland_hear_pointer_axis_value120(axis, value120);
}

static void hear_axis_relative_direction(void *, struct wl_pointer *, uint32_t axis, uint32_t direction) {
    cog_wayland_hear_pointer_axis_relative_direction(axis, direction);
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = hear_enter,
    .leave = hear_leave,
    .motion = hear_motion,
    .button = hear_button,
    .axis = hear_axis,
    .frame = hear_frame,
    .axis_source = hear_axis_source,
    .axis_stop = hear_axis_stop,
    .axis_discrete = hear_axis_discrete,
    .axis_value120 = hear_axis_value120,
    .axis_relative_direction = hear_axis_relative_direction,
};

static void hear_relative_pointer_motion(void *, struct zwp_relative_pointer_v1 *, uint32_t, uint32_t, wl_fixed_t,
                                         wl_fixed_t, wl_fixed_t unaccelerated_x, wl_fixed_t unaccelerated_y) {
    cog_wayland_hear_relative_motion(wl_fixed_to_double(unaccelerated_x), wl_fixed_to_double(unaccelerated_y));
}

static const struct zwp_relative_pointer_v1_listener relative_pointer_listener = {
    .relative_motion = hear_relative_pointer_motion,
};

// ---- Taking the pointer and letting it go

void cog_wayland_follow_pointer_capability(bool has_pointer) {
    if (has_pointer == (cog_wayland_pointer != nullptr)) return;
    if (has_pointer) {
        cog_wayland_pointer = wl_seat_get_pointer(cog_wayland_seat);
        wl_pointer_add_listener(cog_wayland_pointer, &pointer_listener, nullptr);
        mouse.unframed = wl_pointer_get_version(cog_wayland_pointer) < WL_POINTER_FRAME_SINCE_VERSION;
        if (cog_wayland_relative_pointer_manager) {
            relative_pointer = zwp_relative_pointer_manager_v1_get_relative_pointer(
                cog_wayland_relative_pointer_manager, cog_wayland_pointer);
            zwp_relative_pointer_v1_add_listener(relative_pointer, &relative_pointer_listener, nullptr);
        }
        return;
    }
    cog_wayland_cursor_pointer_lost();
    if (relative_pointer) zwp_relative_pointer_v1_destroy(relative_pointer);
    relative_pointer = nullptr;
    if (wl_pointer_get_version(cog_wayland_pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
        wl_pointer_release(cog_wayland_pointer);
    else
        wl_pointer_destroy(cog_wayland_pointer);
    cog_wayland_pointer = nullptr;
    mouse.inside = false;
    mouse.axes[0] = mouse.axes[1] = (axis_events){};
    mouse.source_heard = false;
    release_buttons();
}

void cog_wayland_open_pointer(void) {
    cog_wayland_follow_pointer_capability(cog_wayland_seat_capabilities() & WL_SEAT_CAPABILITY_POINTER);
}
