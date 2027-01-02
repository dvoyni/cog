// What Linux's Wayland files in platform/linux/ offer each other and cog's tests: libwayland-client's and libdecor's
// functions, loaded at run time from libwayland-client.so.0 and libdecor-0.so.0 into tables compiled against the
// vendored headers, so a game links no Wayland library (architecture.md, Platform code); the protocols' code, compiled
// into cog by wayland_protocols.c; the choice between Wayland and X11; the window's connection, its outputs, its seat
// and its toplevel; and the seat's keyboard and text input. All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_WAYLAND_H
#define COG_PLATFORM_LINUX_WAYLAND_H

#include "platform/builtin/platform.h"

#include <wayland-client-core.h>

#include <stddef.h>
#include <stdint.h>

// libwayland-client's functions cog calls, each loaded by its name: a ticket that calls another adds it here. The
// protocols' inline requests call the wl_proxy_ ones; wl_proxy_marshal_flags came with libwayland 1.20, so an older
// library lacks it and counts as none.
#define COG_WAYLAND_FUNCTIONS(X)                                                                                       \
    X(wl_display_cancel_read)                                                                                          \
    X(wl_display_connect)                                                                                              \
    X(wl_display_disconnect)                                                                                           \
    X(wl_display_dispatch)                                                                                             \
    X(wl_display_dispatch_pending)                                                                                     \
    X(wl_display_flush)                                                                                                \
    X(wl_display_get_fd)                                                                                               \
    X(wl_display_prepare_read)                                                                                         \
    X(wl_display_read_events)                                                                                          \
    X(wl_display_roundtrip)                                                                                            \
    X(wl_proxy_add_listener)                                                                                           \
    X(wl_proxy_destroy)                                                                                                \
    X(wl_proxy_get_user_data)                                                                                          \
    X(wl_proxy_get_version)                                                                                            \
    X(wl_proxy_marshal_flags)                                                                                          \
    X(wl_proxy_set_user_data)

#define COG_WAYLAND_FIELD(name) typeof(name) *name;
typedef struct cog_wayland_functions {
    COG_WAYLAND_FUNCTIONS(COG_WAYLAND_FIELD)
} cog_wayland_functions;
#undef COG_WAYLAND_FIELD

// The table, filled by cog_wayland_load.
extern cog_wayland_functions cog_wayland;

// The protocols' inline requests call the table's functions.
#define wl_proxy_add_listener (*cog_wayland.wl_proxy_add_listener)
#define wl_proxy_destroy (*cog_wayland.wl_proxy_destroy)
#define wl_proxy_get_user_data (*cog_wayland.wl_proxy_get_user_data)
#define wl_proxy_get_version (*cog_wayland.wl_proxy_get_version)
#define wl_proxy_marshal_flags (*cog_wayland.wl_proxy_marshal_flags)
#define wl_proxy_set_user_data (*cog_wayland.wl_proxy_set_user_data)

// The protocols' interface tables, compiled into cog by wayland_protocols.c under names of cog's own, so that they
// clash with no other copy a game links, as the vendored libraries' internal linkage keeps them from clashing
// (architecture.md, Libraries).
#define wl_buffer_interface cog_wl_buffer_interface
#define wl_callback_interface cog_wl_callback_interface
#define wl_compositor_interface cog_wl_compositor_interface
#define wl_data_device_interface cog_wl_data_device_interface
#define wl_data_device_manager_interface cog_wl_data_device_manager_interface
#define wl_data_offer_interface cog_wl_data_offer_interface
#define wl_data_source_interface cog_wl_data_source_interface
#define wl_display_interface cog_wl_display_interface
#define wl_fixes_interface cog_wl_fixes_interface
#define wl_keyboard_interface cog_wl_keyboard_interface
#define wl_output_interface cog_wl_output_interface
#define wl_pointer_interface cog_wl_pointer_interface
#define wl_region_interface cog_wl_region_interface
#define wl_registry_interface cog_wl_registry_interface
#define wl_seat_interface cog_wl_seat_interface
#define wl_shell_interface cog_wl_shell_interface
#define wl_shell_surface_interface cog_wl_shell_surface_interface
#define wl_shm_interface cog_wl_shm_interface
#define wl_shm_pool_interface cog_wl_shm_pool_interface
#define wl_subcompositor_interface cog_wl_subcompositor_interface
#define wl_subsurface_interface cog_wl_subsurface_interface
#define wl_surface_interface cog_wl_surface_interface
#define wl_touch_interface cog_wl_touch_interface
#define wp_cursor_shape_device_v1_interface cog_wp_cursor_shape_device_v1_interface
#define wp_cursor_shape_manager_v1_interface cog_wp_cursor_shape_manager_v1_interface
#define wp_fifo_manager_v1_interface cog_wp_fifo_manager_v1_interface
#define wp_fifo_v1_interface cog_wp_fifo_v1_interface
#define wp_fractional_scale_manager_v1_interface cog_wp_fractional_scale_manager_v1_interface
#define wp_fractional_scale_v1_interface cog_wp_fractional_scale_v1_interface
#define wp_viewport_interface cog_wp_viewport_interface
#define wp_viewporter_interface cog_wp_viewporter_interface
#define xdg_popup_interface cog_xdg_popup_interface
#define xdg_positioner_interface cog_xdg_positioner_interface
#define xdg_surface_interface cog_xdg_surface_interface
#define xdg_toplevel_icon_manager_v1_interface cog_xdg_toplevel_icon_manager_v1_interface
#define xdg_toplevel_icon_v1_interface cog_xdg_toplevel_icon_v1_interface
#define xdg_toplevel_interface cog_xdg_toplevel_interface
#define xdg_wm_base_interface cog_xdg_wm_base_interface
#define zwp_confined_pointer_v1_interface cog_zwp_confined_pointer_v1_interface
#define zwp_idle_inhibit_manager_v1_interface cog_zwp_idle_inhibit_manager_v1_interface
#define zwp_idle_inhibitor_v1_interface cog_zwp_idle_inhibitor_v1_interface
#define zwp_locked_pointer_v1_interface cog_zwp_locked_pointer_v1_interface
#define zwp_pointer_constraints_v1_interface cog_zwp_pointer_constraints_v1_interface
#define zwp_relative_pointer_manager_v1_interface cog_zwp_relative_pointer_manager_v1_interface
#define zwp_relative_pointer_v1_interface cog_zwp_relative_pointer_v1_interface
#define zwp_tablet_manager_v2_interface cog_zwp_tablet_manager_v2_interface
#define zwp_tablet_pad_dial_v2_interface cog_zwp_tablet_pad_dial_v2_interface
#define zwp_tablet_pad_group_v2_interface cog_zwp_tablet_pad_group_v2_interface
#define zwp_tablet_pad_ring_v2_interface cog_zwp_tablet_pad_ring_v2_interface
#define zwp_tablet_pad_strip_v2_interface cog_zwp_tablet_pad_strip_v2_interface
#define zwp_tablet_pad_v2_interface cog_zwp_tablet_pad_v2_interface
#define zwp_tablet_seat_v2_interface cog_zwp_tablet_seat_v2_interface
#define zwp_tablet_tool_v2_interface cog_zwp_tablet_tool_v2_interface
#define zwp_tablet_v2_interface cog_zwp_tablet_v2_interface
#define zwp_text_input_manager_v3_interface cog_zwp_text_input_manager_v3_interface
#define zwp_text_input_v3_interface cog_zwp_text_input_v3_interface
#define zxdg_decoration_manager_v1_interface cog_zxdg_decoration_manager_v1_interface
#define zxdg_toplevel_decoration_v1_interface cog_zxdg_toplevel_decoration_v1_interface

#include <cursor-shape-v1-client-protocol.h>
#include <fractional-scale-v1-client-protocol.h>
#include <idle-inhibit-unstable-v1-client-protocol.h>
#include <pointer-constraints-unstable-v1-client-protocol.h>
#include <relative-pointer-unstable-v1-client-protocol.h>
#include <text-input-unstable-v3-client-protocol.h>
#include <viewporter-client-protocol.h>
#include <wayland-client-protocol.h>
#include <wayland-cursor.h>
#include <xdg-decoration-unstable-v1-client-protocol.h>
#include <xdg-shell-client-protocol.h>
#include <xdg-toplevel-icon-v1-client-protocol.h>

#include <libdecor.h>

// libdecor's functions cog calls, each loaded by its name, as libwayland-client's are.
#define COG_LIBDECOR_FUNCTIONS(X)                                                                                      \
    X(libdecor_configuration_get_content_size)                                                                         \
    X(libdecor_configuration_get_window_state)                                                                         \
    X(libdecor_decorate)                                                                                               \
    X(libdecor_dispatch)                                                                                               \
    X(libdecor_frame_commit)                                                                                           \
    X(libdecor_frame_get_xdg_toplevel)                                                                                 \
    X(libdecor_frame_map)                                                                                              \
    X(libdecor_frame_set_app_id)                                                                                       \
    X(libdecor_frame_set_fullscreen)                                                                                   \
    X(libdecor_frame_set_max_content_size)                                                                             \
    X(libdecor_frame_set_min_content_size)                                                                             \
    X(libdecor_frame_set_title)                                                                                        \
    X(libdecor_frame_unref)                                                                                            \
    X(libdecor_frame_unset_fullscreen)                                                                                 \
    X(libdecor_new)                                                                                                    \
    X(libdecor_state_free)                                                                                             \
    X(libdecor_state_new)

#define COG_LIBDECOR_FIELD(name) typeof(name) *name;
typedef struct cog_libdecor_functions {
    COG_LIBDECOR_FUNCTIONS(COG_LIBDECOR_FIELD)
} cog_libdecor_functions;
#undef COG_LIBDECOR_FIELD

// The table, filled by cog_libdecor_load.
extern cog_libdecor_functions cog_libdecor;

// The library cog_wayland_load opens: libwayland-client.so.0, unless a test names another.
extern const char *cog_wayland_library;

// Loads libwayland-client into cog_wayland, once: NULL, or why it could not, such as a library too old to have a
// function cog calls, the same each time it is called again.
const char *cog_wayland_load(void);

// The library cog_libdecor_load opens: libdecor-0.so.0, unless a test names another.
extern const char *cog_libdecor_library;

// Loads libdecor into cog_libdecor, once: libdecor decorates a window on the client's side where the compositor offers
// no xdg-decoration. NULL, or why it could not, the same each time it is called again.
const char *cog_libdecor_load(void);

// libwayland-cursor's functions cog calls, each loaded by its name, as libwayland-client's are: the cursor theme's
// images, where the compositor offers no cursor-shape-v1.
#define COG_WAYLAND_CURSOR_FUNCTIONS(X)                                                                                \
    X(wl_cursor_image_get_buffer)                                                                                      \
    X(wl_cursor_theme_destroy)                                                                                         \
    X(wl_cursor_theme_get_cursor)                                                                                      \
    X(wl_cursor_theme_load)

#define COG_WAYLAND_CURSOR_FIELD(name) typeof(name) *name;
typedef struct cog_wayland_cursor_functions {
    COG_WAYLAND_CURSOR_FUNCTIONS(COG_WAYLAND_CURSOR_FIELD)
} cog_wayland_cursor_functions;
#undef COG_WAYLAND_CURSOR_FIELD

// The table, filled by cog_wayland_cursor_load.
extern cog_wayland_cursor_functions cog_wayland_cursor;

// The library cog_wayland_cursor_load opens: libwayland-cursor.so.0, unless a test names another.
extern const char *cog_wayland_cursor_library;

// Loads libwayland-cursor into cog_wayland_cursor, once: NULL, or why it could not, the same each time it is called
// again.
const char *cog_wayland_cursor_load(void);

// ---- The choice between Wayland and X11 (architecture.md, Platform code), made as the window first opens

// What the choice is made from.
typedef struct cog_window_system_facts {
    // Why no Wayland compositor answered, such as WAYLAND_DISPLAY unset or libwayland not loaded; NULL when one did.
    const char *why_no_wayland;
    // The interfaces the compositor announced, by name, when one answered.
    const char *const *globals;
    size_t global_count;
    // Whether libdecor loads, which decorates the window where the compositor offers no xdg-decoration.
    bool libdecor_loads;
    // Whether X11 may still be fallen back to: false once its display failed to open.
    bool may_fall_back_to_x11;
} cog_window_system_facts;

typedef struct cog_window_system_choice {
    bool wayland; // Wayland, else X11
    // Why not Wayland where X11 is chosen; why the window is Wayland's anyway, though the compositor lacks what cog
    // asks, where Wayland is taken as the last resort; NULL where Wayland has everything.
    const char *reason;
} cog_window_system_choice;

// Wayland when a compositor answered offering xdg-shell and fifo-v1, and the window can be decorated: the compositor
// offers xdg-decoration, or libdecor loads. Otherwise X11, unless X11 may not be fallen back to and the compositor
// offers xdg-shell, when Wayland is taken anyway.
cog_window_system_choice cog_choose_window_system(const cog_window_system_facts *facts);

// Connects to the compositor WAYLAND_DISPLAY names and reads the interfaces it announces: NULL, or why no compositor
// answered. Their names are then cog_wayland_globals'.
const char *cog_wayland_connect(void);

// The interfaces' names the compositor announced, count of them, as cog_wayland_connect read them.
const char *const *cog_wayland_globals(size_t *count);

// The compositor's interfaces the window uses, bound by cog_wayland_connect as the compositor announced them: NULL
// where it did not. xdg_wm_base's pings are answered as cog_wayland_read_events takes them. A test may set the
// decoration manager to one of its own before the window opens, with cog_wayland_decoration_requests put in place,
// since no compositor CI runs offers xdg-decoration; connecting keeps a manager already set.
extern struct wl_compositor *cog_wayland_compositor;
extern struct xdg_wm_base *cog_wayland_wm_base;
extern struct zxdg_decoration_manager_v1 *cog_wayland_decoration_manager;
extern struct wp_viewporter *cog_wayland_viewporter;
extern struct wp_fractional_scale_manager_v1 *cog_wayland_fractional_scale_manager;
extern struct zwp_idle_inhibit_manager_v1 *cog_wayland_idle_inhibit_manager;

// xdg-toplevel-icon-v1's manager. A test may set one of its own before the window opens, with cog_wayland_icon_requests
// put in place, since no compositor CI runs offers it; connecting keeps a manager already set.
extern struct xdg_toplevel_icon_manager_v1 *cog_wayland_icon_manager;

// The first seat, bound at version 9 at most: 8 sends the wheel's value120, 9 its relative direction, and 10 would have
// the keyboard send repeats of its own.
extern struct wl_seat *cog_wayland_seat;
// The pointer's: the shared memory the cursor theme's images are in, cursor-shape-v1's manager, relative-pointer's and
// pointer-constraints'. A test may set the cursor-shape and pointer-constraints managers to its own, or to NULL, once
// the window is open, with cog_wayland_cursor_requests put in place, since no compositor can be asked which shape a
// client set or to lock its pointer.
extern struct wl_shm *cog_wayland_shm;
extern struct wp_cursor_shape_manager_v1 *cog_wayland_cursor_shape_manager;
extern struct zwp_relative_pointer_manager_v1 *cog_wayland_relative_pointer_manager;
extern struct zwp_pointer_constraints_v1 *cog_wayland_pointer_constraints;
// text-input-v3's manager.
extern struct zwp_text_input_manager_v3 *cog_wayland_text_input_manager;

// What the seat has, as its capabilities event told it last: WL_SEAT_CAPABILITY_ bits, 0 without a seat. As they
// change once the window is open, its keyboard and its pointer follow (cog_wayland_follow_keyboard_capability and
// cog_wayland_follow_pointer_capability).
uint32_t cog_wayland_seat_capabilities(void);

// The outputs the compositor announced, each bound as it is, with the integer scale it tells. Whether the window's
// surface is on an output, as its enter and leave events tell: output is one cog bound, or the call does nothing.
void cog_wayland_note_output_entered(struct wl_output *output, bool entered);

// The largest scale of the outputs the window's surface is on, or of every output where it is on none, such as before
// it shows: 1 where no output told one.
int32_t cog_wayland_outputs_scale(void);

// The window's, called as an output's scale changes or an output goes, which may change the window's scale.
void cog_wayland_outputs_changed(void);

// Closes the connection cog_wayland_connect made, where the window is X11's.
void cog_wayland_disconnect(void);

// ---- The window, wayland_window.c's, for run.c

// Opens the window on the connection cog_wayland_connect made: an xdg-shell toplevel at changes' size, its app_id the
// executable's file name, decorated by the compositor where it offers xdg-decoration, else in a libdecor frame where
// libdecor loads, else not at all; its first configure is acknowledged before this returns, so before the surface's
// first present. NULL, or why it could not.
const char *cog_wayland_open_window(const cog_window_changes *changes);

// Applies the changes asked since, to the open window: its title, size, minimum size, resizability and fullscreen.
void cog_wayland_apply_window_changes(const cog_window_changes *changes);

// Takes the events the compositor has sent, without waiting, recording and reporting what they tell.
void cog_wayland_read_events(void);

// Hides the window for good as the loop ends. The connection stays until the process exits, since the GPU's surface
// may still use it.
void cog_wayland_close_window_now(void);

// The connection, NULL while there is none, and the window's surface and toplevel, its libdecor frame's where it has
// one, NULL until the window opens on Wayland. For gfx's surface and tests.
struct wl_display *cog_wayland_connection(void);
struct wl_surface *cog_wayland_surface(void);
struct xdg_toplevel *cog_wayland_toplevel(void);

// For tests: the window's libdecor frame, NULL where it has none, as where the compositor decorates it.
struct libdecor_frame *cog_wayland_libdecor_frame(void);

// Keep-awake, as device.c follows it: while awake, an idle inhibitor on the window's surface, made as the window opens
// where it is not open yet, where the compositor offers idle-inhibit; destroyed once let go. For tests, the inhibitor,
// NULL while there is none.
void cog_wayland_keep_awake(bool awake);
struct zwp_idle_inhibitor_v1 *cog_wayland_idle_inhibitor(void);

// xdg-decoration's requests the window makes, which a test may put in place of the protocol's own, with a decoration
// manager of its own in cog_wayland_decoration_manager.
typedef struct cog_wayland_decoration_calls {
    struct zxdg_toplevel_decoration_v1 *(*get)(struct zxdg_decoration_manager_v1 *manager,
                                               struct xdg_toplevel *toplevel);
    void (*set_mode)(struct zxdg_toplevel_decoration_v1 *decoration, uint32_t mode);
    void (*destroy)(struct zxdg_toplevel_decoration_v1 *decoration);
} cog_wayland_decoration_calls;
extern cog_wayland_decoration_calls cog_wayland_decoration_requests;

// ---- The window's icon, wayland_icon.c's, for wayland_window.c

// Gives toplevel the icons beside the executable, where there are any and the compositor offers xdg-toplevel-icon-v1,
// from its surface's next commit.
void cog_wayland_set_icon(struct xdg_toplevel *toplevel);

// icon's pixels as shared memory holds them, WL_SHM_FORMAT_ARGB8888, the colours multiplied by alpha, a uint32_t each.
// For tests, since no compositor can be asked what icon a window has.
void cog_wayland_write_icon_pixels(const cog_decoded_image *icon, uint32_t *pixels);

// xdg-toplevel-icon-v1's requests the icon makes, which a test may put in place of the protocol's own, with a manager
// of its own in cog_wayland_icon_manager.
typedef struct cog_wayland_icon_calls {
    struct xdg_toplevel_icon_v1 *(*create)(struct xdg_toplevel_icon_manager_v1 *manager);
    void (*add_buffer)(struct xdg_toplevel_icon_v1 *icon, struct wl_buffer *buffer, int32_t scale);
    void (*set)(struct xdg_toplevel_icon_manager_v1 *manager, struct xdg_toplevel *toplevel,
                struct xdg_toplevel_icon_v1 *icon);
    void (*destroy)(struct xdg_toplevel_icon_v1 *icon);
} cog_wayland_icon_calls;
extern cog_wayland_icon_calls cog_wayland_icon_requests;

// For tests: the window's content size, without decorations, in the compositor's logical units; its size in pixels is
// that times its scale, rounded.
cog_size cog_wayland_logical_size(void);

// The toplevel's events, as its listener, or its libdecor frame's, hands them on, for tests, since no compositor can be
// asked to send them: a configure's content size in logical units, 0 by 0 leaving the size to the window, and its
// states, taken at the configure of the xdg_surface that follows; and the close.
void cog_wayland_hear_toplevel_configure(int32_t width, int32_t height, const uint32_t *states, size_t state_count);
void cog_wayland_hear_toplevel_close(void);

// Takes the toplevel's configure, as the xdg_surface's configure does once it is acknowledged: records and reports
// what changed. For tests, after cog_wayland_hear_toplevel_configure.
void cog_wayland_take_configure(void);

// Takes scale as the window's, as the compositor's fractional scale, preferred buffer scale or outputs tell it: the
// window keeps its logical size, so its size in pixels changes with it. For tests, since no compositor can be asked to
// change it.
void cog_wayland_take_scale(float scale);

// The window's scale: pixels per logical unit, 0 until the window opens.
float cog_wayland_scale(void);

// ---- The mouse, wayland_mouse.c's, for wayland.c, wayland_window.c and wayland_cursor.c

// As the window opens: takes the seat's pointer where it has one.
void cog_wayland_open_pointer(void);

// Takes the seat's pointer as it gains one, with its relative pointer where the compositor offers relative-pointer,
// and lets it go, releasing its buttons, as it loses it.
void cog_wayland_follow_pointer_capability(bool has_pointer);

// The seat's pointer, NULL while it has none; a test may set one of its own once the window is open, with
// cog_wayland_cursor_requests put in place, since a compositor without a seat, as headless weston is, gives none.
extern struct wl_pointer *cog_wayland_pointer;

// Whether the pointer is over the window's surface, and the serial of its last enter into it, which the cursor is set
// with.
bool cog_wayland_pointer_inside(void);
uint32_t cog_wayland_pointer_enter_serial(void);

// As the lock is held or let go: while it is held, the position stays and the delta is relative-pointer's
// unaccelerated motion; the first motion after it goes places the mouse with no delta.
void cog_wayland_set_mouse_locked(bool locked);

// The pointer's events, as its listener hands them on for the window's surface, and its relative pointer's, for tests,
// since no client can move another's pointer on Wayland: positions in the surface's logical units; a button by its
// evdev code, going down or up as WL_POINTER_BUTTON_STATE_ says; an axis, WL_POINTER_AXIS_VERTICAL_SCROLL or
// _HORIZONTAL_SCROLL, by its continuous value, its discrete steps, its value120 and its relative direction, and the
// axes' source, WL_POINTER_AXIS_SOURCE_, each applied at the frame that follows; and the relative motion's
// unaccelerated counts.
void cog_wayland_hear_pointer_enter(uint32_t serial, double x, double y);
void cog_wayland_hear_pointer_leave(void);
void cog_wayland_hear_pointer_motion(double x, double y);
void cog_wayland_hear_pointer_button(uint32_t button, uint32_t state);
void cog_wayland_hear_pointer_axis(uint32_t axis, double value);
void cog_wayland_hear_pointer_axis_discrete(uint32_t axis, int32_t discrete);
void cog_wayland_hear_pointer_axis_value120(uint32_t axis, int32_t value120);
void cog_wayland_hear_pointer_axis_relative_direction(uint32_t axis, uint32_t direction);
void cog_wayland_hear_pointer_axis_source(uint32_t source);
void cog_wayland_hear_pointer_frame(void);
void cog_wayland_hear_relative_motion(double unaccelerated_x, double unaccelerated_y);

// ---- The cursor, wayland_cursor.c's, for wayland_window.c and wayland_mouse.c

// Applies the cursor's changes asked to the open window.
void cog_wayland_apply_cursor(const cog_window_changes *changes);

// Each frame, after its events: holds the lock where it is asked, the window has focus as last reported, and the
// compositor offers pointer-constraints, or lets it go; and sets the cursor anew where it, or the scale its theme's
// images are made at, changed.
void cog_wayland_hold_cursor(void);

// Sets the cursor wanted on the pointer over the window's surface: at each enter, with its serial.
void cog_wayland_show_cursor(void);

// As the pointer goes: forgets what was made for it, the lock let go.
void cog_wayland_cursor_pointer_lost(void);

// pointer-constraints' events of the lock, as its listener hands them on, for tests: the lock activated, and
// deactivated, the lock kept for the compositor to activate again, as a persistent one is.
void cog_wayland_hear_locked(void);
void cog_wayland_hear_unlocked(void);

// The requests the cursor makes, which a test may put in place of the protocols' own, with a pointer of its own in
// cog_wayland_pointer and managers of its own.
typedef struct cog_wayland_cursor_calls {
    struct wp_cursor_shape_device_v1 *(*get_shape_device)(struct wp_cursor_shape_manager_v1 *manager,
                                                          struct wl_pointer *pointer);
    void (*set_shape)(struct wp_cursor_shape_device_v1 *device, uint32_t serial, uint32_t shape);
    void (*set_cursor)(struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, int32_t hotspot_x,
                       int32_t hotspot_y);
    struct zwp_locked_pointer_v1 *(*lock_pointer)(struct zwp_pointer_constraints_v1 *constraints,
                                                  struct wl_surface *surface, struct wl_pointer *pointer);
    void (*destroy_locked_pointer)(struct zwp_locked_pointer_v1 *locked_pointer);
} cog_wayland_cursor_calls;
extern cog_wayland_cursor_calls cog_wayland_cursor_requests;

// ---- The keyboard and text input, wayland_keys.c's, for wayland_window.c

// As the window opens: makes the seat's text-input-v3 where the compositor offers it, and takes the seat's keyboard
// where it has one.
void cog_wayland_open_keyboard(void);

// Takes the seat's keyboard as it gains one, and lets it go, releasing what is down, as it loses it.
void cog_wayland_follow_keyboard_capability(bool has_keyboard);

// Turns text input on or off as changes ask: IBus looked up again as it turns on, text-input-v3 enabled where IBus
// counts as gone; and takes the candidate area they set, for both.
void cog_wayland_apply_text_input(const cog_window_changes *changes);

// Each frame, after its events: gives a held key's repeats due by cog_hooks.clock, each a down of the key and its text
// typed again.
void cog_wayland_repeat_keys(void);

// Each frame, after the repeats: reads what IBus sent, and enables text-input-v3 where IBus is found gone meanwhile.
void cog_wayland_read_ime(void);

// The seat's text-input-v3, made as the window opens, NULL where the compositor offers none. A test may set one of its
// own, with cog_wayland_text_input_requests put in place, since no compositor can be asked whether a client enabled it.
extern struct zwp_text_input_v3 *cog_wayland_text_input;

// The text input's requests cog makes, which a test may put in place of the protocol's own.
typedef struct cog_wayland_text_input_calls {
    void (*enable)(struct zwp_text_input_v3 *text_input);
    void (*disable)(struct zwp_text_input_v3 *text_input);
    void (*set_content_type)(struct zwp_text_input_v3 *text_input, uint32_t hint, uint32_t purpose);
    void (*set_cursor_rectangle)(struct zwp_text_input_v3 *text_input, int32_t x, int32_t y, int32_t width,
                                 int32_t height);
    void (*commit)(struct zwp_text_input_v3 *text_input);
} cog_wayland_text_input_calls;
extern cog_wayland_text_input_calls cog_wayland_text_input_requests;

// The keyboard's events, as its listener hands them on for the window's surface, for tests, since no client can make
// another's keys on Wayland: a keymap in fd, size bytes long with its NUL, of format, which only XKB's text is, fd
// closed once read; the keyboard entering the window and leaving it; a key of evdev code going down or up, as
// WL_KEYBOARD_KEY_STATE_ says; the modifiers and group in force; and the repeat's rate a second and delay in
// milliseconds.
void cog_wayland_hear_keymap(uint32_t format, int32_t fd, uint32_t size);
void cog_wayland_hear_keyboard_enter(void);
void cog_wayland_hear_keyboard_leave(void);
void cog_wayland_hear_key(uint32_t code, uint32_t state);
void cog_wayland_hear_modifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);
void cog_wayland_hear_repeat_info(int32_t rate, int32_t delay);

// text-input-v3's events, as its listener hands them on, for tests: entering the window and leaving it, the text its
// input method commits, NULL for none, its preedit, NULL for none, with its caret or range in bytes, both -1 for no
// caret, and the done that applies them.
void cog_wayland_hear_text_input_enter(void);
void cog_wayland_hear_text_input_leave(void);
void cog_wayland_hear_commit_string(const char *text);
void cog_wayland_hear_preedit_string(const char *text, int32_t begin, int32_t end);
void cog_wayland_hear_text_input_done(void);

#endif // COG_PLATFORM_LINUX_WAYLAND_H
