// Linux's Wayland window: one xdg-shell toplevel on the connection cog_wayland_connect made, given the changes the
// setters asked, its events read at each frame's start (architecture.md, Window, Window events and lifecycle and
// Platform code).
//
// Its app_id is the executable's file name, which a bundle names its .desktop entry after. The toplevel's first
// configure is acknowledged before the window counts as open, so before the surface's first present; xdg_wm_base's
// pings are answered as events are read (wayland.c). The window reports its state at each configure, so the shared
// code records the resize and focus events: a configure's size, where it gives one; focus while it holds `activated`;
// minimised while it holds `suspended`, which xdg-shell 6 adds. Its close is the close event, and the window stays
// open. The toplevel's calls all sit here.

// readlink and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/linux/wayland.h"
#include "platform/platform.h"
#include "cog.h"

#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct wl_surface *surface;
static struct xdg_surface *shell_surface;
static struct xdg_toplevel *toplevel;

// Whether the first configure has been acknowledged, and whether the window has opened, reporting its state since.
static bool acknowledged, opened;

// The toplevel's last configure, taken at the xdg_surface's configure that follows.
static struct {
    cog_size size; // 0 by 0 where the window picks it
    bool activated, suspended;
} pending_configure;

// The window's state as last reported.
static cog_window_state state;

static void report(void) {
    state.safe_area = (cog_rect){0, 0, (float)state.size.w, (float)state.size.h};
    cog_window_report(&state);
}

void cog_wayland_hear_toplevel_configure(int32_t width, int32_t height, const uint32_t *states, size_t state_count) {
    pending_configure.size = width > 0 && height > 0 ? (cog_size){width, height} : (cog_size){0, 0};
    pending_configure.activated = pending_configure.suspended = false;
    for (size_t i = 0; i < state_count; i++) {
        pending_configure.activated |= states[i] == XDG_TOPLEVEL_STATE_ACTIVATED;
        pending_configure.suspended |= states[i] == XDG_TOPLEVEL_STATE_SUSPENDED;
    }
}

void cog_wayland_take_configure(void) {
    if (pending_configure.size.w) state.size = pending_configure.size;
    state.focused = pending_configure.activated;
    state.minimized = pending_configure.suspended;
    if (opened) report();
}

void cog_wayland_hear_toplevel_close(void) {
    cog_event_record((cog_event){COG_EVENT_CLOSE});
}

static void hear_toplevel_configure(void *, struct xdg_toplevel *, int32_t width, int32_t height,
                                    struct wl_array *states) {
    cog_wayland_hear_toplevel_configure(width, height, states->data, states->size / sizeof(uint32_t));
}

static void hear_toplevel_close(void *, struct xdg_toplevel *) {
    cog_wayland_hear_toplevel_close();
}

static void hear_configure_bounds(void *, struct xdg_toplevel *, int32_t, int32_t) {}

static void hear_wm_capabilities(void *, struct xdg_toplevel *, struct wl_array *) {}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = hear_toplevel_configure,
    .close = hear_toplevel_close,
    .configure_bounds = hear_configure_bounds,
    .wm_capabilities = hear_wm_capabilities,
};

static void acknowledge_configure(void *, struct xdg_surface *configured_surface, uint32_t serial) {
    xdg_surface_ack_configure(configured_surface, serial);
    acknowledged = true;
    cog_wayland_take_configure();
}

static const struct xdg_surface_listener surface_listener = {.configure = acknowledge_configure};

// The app_id, the executable's file name, from /proc/self/exe; "cog" where it cannot be read.
static void set_app_id(void) {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
    path[length > 0 ? length : 0] = '\0';
    char *name = strrchr(path, '/');
    name = name && name[1] ? name + 1 : length > 0 ? path : "cog";
    xdg_toplevel_set_app_id(toplevel, name);
}

// A connection the compositor closed ends the run, since the window is gone with it.
static void check_connection(int result) {
    if (result >= 0) return;
    cog_log(COG_LOG_ERROR, "cog_run: the Wayland compositor closed the window's connection");
    exit(1);
}

const char *cog_wayland_open_window(const cog_window_changes *changes) {
    surface = wl_compositor_create_surface(cog_wayland_compositor);
    shell_surface = xdg_wm_base_get_xdg_surface(cog_wayland_wm_base, surface);
    xdg_surface_add_listener(shell_surface, &surface_listener, nullptr);
    toplevel = xdg_surface_get_toplevel(shell_surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, nullptr);
    set_app_id();
    state = (cog_window_state){.size = changes->size, .scale = 1};
    // The first commit, with no buffer, asks for the first configure, which acknowledge_configure acknowledges.
    wl_surface_commit(surface);
    while (!acknowledged)
        if (cog_wayland.wl_display_dispatch(cog_wayland_connection()) < 0)
            return "the Wayland compositor closed the connection before configuring the window";
    opened = true;
    report();
    return nullptr;
}

void cog_wayland_apply_window_changes(const cog_window_changes *) {}

void cog_wayland_read_events(void) {
    struct wl_display *connection = cog_wayland_connection();
    // Events another thread read, such as the GPU's, are dispatched before this thread reads its own.
    while (cog_wayland.wl_display_prepare_read(connection) != 0)
        check_connection(cog_wayland.wl_display_dispatch_pending(connection));
    cog_wayland.wl_display_flush(connection);
    struct pollfd ready = {.fd = cog_wayland.wl_display_get_fd(connection), .events = POLLIN};
    if (poll(&ready, 1, 0) > 0)
        check_connection(cog_wayland.wl_display_read_events(connection));
    else
        cog_wayland.wl_display_cancel_read(connection);
    check_connection(cog_wayland.wl_display_dispatch_pending(connection));
}

void cog_wayland_close_window_now(void) {
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(shell_surface);
    toplevel = nullptr;
    shell_surface = nullptr;
    cog_wayland.wl_display_roundtrip(cog_wayland_connection());
}

struct wl_surface *cog_wayland_surface(void) {
    return surface;
}

struct xdg_toplevel *cog_wayland_toplevel(void) {
    return toplevel;
}
