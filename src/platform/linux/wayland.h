// What Linux's Wayland files in platform/linux/ offer each other and cog's tests: libwayland-client's functions,
// loaded at run time from libwayland-client.so.0 into a table compiled against the vendored headers, so a game links no
// Wayland library (architecture.md, Platform code); the protocols' code, compiled into cog by wayland_protocols.c; the
// choice between Wayland and X11; and the window's connection and toplevel. All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_WAYLAND_H
#define COG_PLATFORM_LINUX_WAYLAND_H

#include "platform/platform.h"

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

#include <wayland-client-protocol.h>
#include <xdg-shell-client-protocol.h>

// The library cog_wayland_load opens: libwayland-client.so.0, unless a test names another.
extern const char *cog_wayland_library;

// Loads libwayland-client into cog_wayland, once: NULL, or why it could not, such as a library too old to have a
// function cog calls, the same each time it is called again.
const char *cog_wayland_load(void);

// The library cog_libdecor_load opens: libdecor-0.so.0, unless a test names another.
extern const char *cog_libdecor_library;

// Loads libdecor, which decorates a window on the client's side where the compositor offers no xdg-decoration, once:
// NULL, or why it could not.
const char *cog_libdecor_load(void);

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
// where it did not. Its pings are answered as cog_wayland_read_events takes them.
extern struct wl_compositor *cog_wayland_compositor;
extern struct xdg_wm_base *cog_wayland_wm_base;

// Closes the connection cog_wayland_connect made, where the window is X11's.
void cog_wayland_disconnect(void);

// ---- The window, wayland_window.c's, for run.c

// Opens the window on the connection cog_wayland_connect made: an xdg-shell toplevel at changes' size, its app_id the
// executable's file name, whose first configure is acknowledged before this returns, so before the surface's first
// present. NULL, or why it could not.
const char *cog_wayland_open_window(const cog_window_changes *changes);

// Applies the changes asked since, to the open window: none this system applies so far.
void cog_wayland_apply_window_changes(const cog_window_changes *changes);

// Takes the events the compositor has sent, without waiting, recording and reporting what they tell.
void cog_wayland_read_events(void);

// Hides the window for good as the loop ends. The connection stays until the process exits, since the GPU's surface
// may still use it.
void cog_wayland_close_window_now(void);

// The connection, NULL while there is none, and the window's surface and toplevel, NULL until the window opens on
// Wayland. For gfx's surface and tests.
struct wl_display *cog_wayland_connection(void);
struct wl_surface *cog_wayland_surface(void);
struct xdg_toplevel *cog_wayland_toplevel(void);

// The toplevel's events, as its listener hands them on, for tests, since no compositor can be asked to send them: a
// configure's size, 0 by 0 leaving the size to the window, and its states, taken at the configure of the xdg_surface
// that follows; and the close.
void cog_wayland_hear_toplevel_configure(int32_t width, int32_t height, const uint32_t *states, size_t state_count);
void cog_wayland_hear_toplevel_close(void);

// Takes the toplevel's configure, as the xdg_surface's configure does once it is acknowledged: records and reports
// what changed. For tests, after cog_wayland_hear_toplevel_configure.
void cog_wayland_take_configure(void);

#endif // COG_PLATFORM_LINUX_WAYLAND_H
