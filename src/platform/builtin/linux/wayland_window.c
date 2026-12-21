// Linux's Wayland window: one xdg-shell toplevel on the connection cog_wayland_connect made, given the changes the
// setters asked, its events read at each frame's start (architecture.md, Window, Window events and lifecycle and
// Platform code).
//
// Its app_id is the executable's file name, which a bundle names its .desktop entry after. The toplevel's first
// configure is acknowledged before the window counts as open, so before the surface's first present; xdg_wm_base's
// pings are answered as events are read (wayland.c). The window reports its state at each configure, so the shared
// code records the resize and focus events: a configure's size, where it gives one; fullscreen while it holds
// `fullscreen`; focus while it holds `activated`; minimised while it holds `suspended`, which xdg-shell 6 adds. Its
// close is the close event, and the window stays open. The toplevel's calls all sit here; the seat's keyboard is
// wayland_keys.c's, taken as the window opens, its repeats and IBus's answers read after each frame's events.
//
// Decorations: the compositor's, asked through xdg-decoration where it offers it; otherwise a libdecor frame, which
// takes the toplevel's role, so every xdg-shell call goes through it, its configure acknowledged at once and
// libdecor_dispatch reading the events; otherwise none, where the window is Wayland's as the last resort. Decorations
// lie outside the window's size, and fullscreen has none.
//
// Sizes: the window has a logical size, the content's in the compositor's units, which configures give and the
// limits are sent in, and a size in pixels, the logical size times the scale, rounded, which the getters read and the
// surface's buffers have. The floating size is the size asked last, or a configure's while the window floats; one that
// demands a size, fullscreen, maximised or tiled, leaves it kept, and leaving fullscreen gives it back whatever the
// configure suggests, as the Go engine's host did, since a size asked meanwhile is one the compositor never learned. A
// window that is not resizable keeps its own size, sending it as both its minimum and its maximum, and fullscreen sends
// neither, since a compositor may refuse fullscreen to a window of fixed size.
//
// Scale: the compositor's fractional scale, the surface shown at its logical size through a viewport, where it offers
// fractional-scale and the viewporter; else the surface's preferred buffer scale, where wl_surface 6 tells it; else
// the largest integer scale of the outputs the surface is on (wayland.c). A change of scale keeps the logical size, so
// it gives a resize.
//
// Keep-awake: while it holds, an idle inhibitor on the surface, where the compositor offers idle-inhibit, made as the
// window opens or as keep-awake is taken, whichever is later, and destroyed as it is let go.
//
// The pointer is wayland_mouse.c's, taken as the window opens, and the cursor wayland_cursor.c's, given the cursor's
// changes as the window's are, its lock held or let go after each frame's events.

// readlink and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <limits.h>
#include <math.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct wl_surface *surface;
static struct xdg_surface *shell_surface; // the toplevel's own, NULL under a libdecor frame
static struct xdg_toplevel *toplevel;     // the toplevel's own, or the libdecor frame's
static struct zxdg_toplevel_decoration_v1 *toplevel_decoration;
static struct libdecor *libdecor_context;
static struct libdecor_frame *libdecor_frame;
static struct wp_viewport *viewport;                 // where the scale is fractional
static struct wp_fractional_scale_v1 *fractional_scale; // likewise
static struct zwp_idle_inhibitor_v1 *idle_inhibitor;    // while kept awake, where the compositor offers idle-inhibit

// Keep-awake as device.c last set it.
static bool kept_awake;

// Whether the first configure has been acknowledged, and whether the window has opened, reporting its state since.
static bool acknowledged, opened;

// While the events of one frame are read, the state is reported once they all are, so configures that come together,
// as mutter's fullscreen and then its size do, give one resize at most.
static bool reading_events, report_held;

// The toplevel's last configure, taken at the xdg_surface's configure that follows.
static struct {
    cog_size size; // logical, 0 by 0 where the window picks it
    bool activated, suspended, fullscreen;
    bool demanding; // fullscreen, maximised or tiled: the size is the compositor's demand, not a suggestion
} pending_configure;

// What the window has, and what the setters asked of it.
static struct {
    cog_size logical;  // the content's size, in logical units
    cog_size floating; // likewise, the size it has, or comes back to, while it floats
    bool demanding;    // the last configure demanded its size
    cog_size min_size; // in pixels, as asked; {0, 0} for none
    bool resizable;
    bool fullscreen_asked;
    float scale;
    uint32_t preferred_fractional_scale; // in 120ths, as fractional-scale tells it; 0 until it does
    int32_t preferred_buffer_scale; // the preferred buffer scale; 0 until told
    cog_size min_sent, max_sent; // the limits sent last, in logical units
    cog_size viewport_sent;      // the viewport's destination sent last
} window;

// The window's state as last reported.
static cog_window_state state;

static int32_t scale_to_pixels(int32_t logical) {
    return (int32_t)floor(logical * (double)window.scale + 0.5);
}

// pixels in logical units at the window's scale: rounded, or rounded up, as a minimum must be; at least 1.
static cog_size scale_to_logical(cog_size pixels, bool up) {
    double w = pixels.w / (double)window.scale, h = pixels.h / (double)window.scale;
    cog_size size = up ? (cog_size){(int32_t)ceil(w), (int32_t)ceil(h)}
                       : (cog_size){(int32_t)floor(w + 0.5), (int32_t)floor(h + 0.5)};
    return (cog_size){size.w > 1 ? size.w : 1, size.h > 1 ? size.h : 1};
}

static cog_size raise_to_minimum(cog_size logical) {
    if (!window.min_size.w) return logical;
    cog_size min = scale_to_logical(window.min_size, true);
    return (cog_size){logical.w > min.w ? logical.w : min.w, logical.h > min.h ? logical.h : min.h};
}

// Reports the state, its size the logical size in pixels.
static void report(void) {
    state.size = (cog_size){scale_to_pixels(window.logical.w), scale_to_pixels(window.logical.h)};
    state.scale = window.scale;
    state.safe_area = (cog_rect){0, 0, (float)state.size.w, (float)state.size.h};
    if (reading_events)
        report_held = true;
    else if (opened)
        cog_window_report(&state);
}

static bool sizes_differ(cog_size a, cog_size b) {
    return a.w != b.w || a.h != b.h;
}

// Sends the minimum and maximum sizes the window has now, where they changed: none in fullscreen, asked or had; else
// its own size as both where it is not resizable, else the minimum asked. Whether it sent any.
static bool send_limits(void) {
    cog_size min = {}, max = {};
    if (!window.fullscreen_asked && !state.fullscreen) {
        if (!window.resizable)
            min = max = window.logical;
        else if (window.min_size.w)
            min = scale_to_logical(window.min_size, true);
    }
    if (!sizes_differ(min, window.min_sent) && !sizes_differ(max, window.max_sent)) return false;
    if (libdecor_frame) {
        cog_libdecor.libdecor_frame_set_min_content_size(libdecor_frame, min.w, min.h);
        cog_libdecor.libdecor_frame_set_max_content_size(libdecor_frame, max.w, max.h);
    } else {
        xdg_toplevel_set_min_size(toplevel, min.w, min.h);
        xdg_toplevel_set_max_size(toplevel, max.w, max.h);
    }
    window.min_sent = min;
    window.max_sent = max;
    return true;
}

// Makes logical the content's size, with the limits it gives, and reports it. The surface takes the logical size from
// its next commit: through the viewport where the scale is fractional, the buffer scale being set as the scale changes
// otherwise. Under a libdecor frame, a change, or a configuration to acknowledge, unless NULL, is committed through
// the frame, which sizes its decorations to it.
static void resize_to(cog_size logical, struct libdecor_configuration *configuration) {
    bool resized = sizes_differ(logical, window.logical);
    window.logical = logical;
    bool limited = send_limits();
    if (viewport && sizes_differ(logical, window.viewport_sent)) {
        wp_viewport_set_destination(viewport, logical.w, logical.h);
        window.viewport_sent = logical;
    }
    if (libdecor_frame && (configuration || resized || limited)) {
        struct libdecor_state *content = cog_libdecor.libdecor_state_new(logical.w, logical.h);
        cog_libdecor.libdecor_frame_commit(libdecor_frame, content, configuration);
        cog_libdecor.libdecor_state_free(content);
    }
    report();
}

static void take_configure(struct libdecor_configuration *configuration) {
    bool leaving_fullscreen = state.fullscreen && !pending_configure.fullscreen;
    state.fullscreen = pending_configure.fullscreen;
    state.focused = pending_configure.activated;
    state.minimized = pending_configure.suspended;
    window.demanding = pending_configure.demanding;
    // A demand is taken; a suggestion only by a resizable window, and not as it leaves fullscreen.
    cog_size size = window.floating;
    if (pending_configure.size.w && (pending_configure.demanding || (window.resizable && !leaving_fullscreen)))
        size = pending_configure.size;
    if (!pending_configure.demanding) size = window.floating = raise_to_minimum(size);
    resize_to(size, configuration);
}

void cog_wayland_hear_toplevel_configure(int32_t width, int32_t height, const uint32_t *states, size_t state_count) {
    pending_configure = (typeof(pending_configure)){
        .size = width > 0 && height > 0 ? (cog_size){width, height} : (cog_size){0, 0},
    };
    for (size_t i = 0; i < state_count; i++) {
        switch (states[i]) {
        case XDG_TOPLEVEL_STATE_ACTIVATED: pending_configure.activated = true; break;
        case XDG_TOPLEVEL_STATE_SUSPENDED: pending_configure.suspended = true; break;
        case XDG_TOPLEVEL_STATE_FULLSCREEN: pending_configure.fullscreen = pending_configure.demanding = true; break;
        case XDG_TOPLEVEL_STATE_MAXIMIZED:
        case XDG_TOPLEVEL_STATE_TILED_LEFT:
        case XDG_TOPLEVEL_STATE_TILED_RIGHT:
        case XDG_TOPLEVEL_STATE_TILED_TOP:
        case XDG_TOPLEVEL_STATE_TILED_BOTTOM: pending_configure.demanding = true; break;
        default: break;
        }
    }
}

void cog_wayland_take_configure(void) {
    take_configure(nullptr);
}

void cog_wayland_hear_toplevel_close(void) {
    cog_event_record((cog_event){COG_EVENT_CLOSE});
}

// ---- The toplevel's own events, where the window has no libdecor frame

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
    take_configure(nullptr);
}

static const struct xdg_surface_listener shell_surface_listener = {.configure = acknowledge_configure};

cog_wayland_decoration_calls cog_wayland_decoration_requests = {
    .get = zxdg_decoration_manager_v1_get_toplevel_decoration,
    .set_mode = zxdg_toplevel_decoration_v1_set_mode,
    .destroy = zxdg_toplevel_decoration_v1_destroy,
};

// ---- The libdecor frame's events

static void hear_frame_configure(struct libdecor_frame *configured, struct libdecor_configuration *configuration,
                                 void *) {
    int width, height;
    if (!cog_libdecor.libdecor_configuration_get_content_size(configuration, configured, &width, &height))
        width = height = 0;
    enum libdecor_window_state window_state;
    if (!cog_libdecor.libdecor_configuration_get_window_state(configuration, &window_state))
        window_state = LIBDECOR_WINDOW_STATE_NONE;
    constexpr enum libdecor_window_state demanding =
        LIBDECOR_WINDOW_STATE_FULLSCREEN | LIBDECOR_WINDOW_STATE_MAXIMIZED | LIBDECOR_WINDOW_STATE_TILED_LEFT |
        LIBDECOR_WINDOW_STATE_TILED_RIGHT | LIBDECOR_WINDOW_STATE_TILED_TOP | LIBDECOR_WINDOW_STATE_TILED_BOTTOM;
    pending_configure = (typeof(pending_configure)){
        .size = width > 0 && height > 0 ? (cog_size){width, height} : (cog_size){0, 0},
        .activated = window_state & LIBDECOR_WINDOW_STATE_ACTIVE,
        .suspended = window_state & LIBDECOR_WINDOW_STATE_SUSPENDED,
        .fullscreen = window_state & LIBDECOR_WINDOW_STATE_FULLSCREEN,
        .demanding = window_state & demanding,
    };
    acknowledged = true;
    take_configure(configuration);
}

static void hear_frame_close(struct libdecor_frame *, void *) {
    cog_wayland_hear_toplevel_close();
}

// The decorations' commit, which the surface's next present makes.
static void hear_frame_commit(struct libdecor_frame *, void *) {}

static void hear_popup_dismissal(struct libdecor_frame *, const char *, void *) {}

static struct libdecor_frame_interface libdecor_frame_callbacks = {
    .configure = hear_frame_configure,
    .close = hear_frame_close,
    .commit = hear_frame_commit,
    .dismiss_popup = hear_popup_dismissal,
};

static void hear_libdecor_error(struct libdecor *, enum libdecor_error, const char *message) {
    core_api->log(COG_LOG_ERROR, "cog_run: libdecor: %s", message);
}

static struct libdecor_interface libdecor_callbacks = {.error = hear_libdecor_error};

// ---- The scale

// The scale by the first way the compositor tells it: fractional-scale, the preferred buffer scale, the outputs.
static void rescale(void) {
    if (!toplevel) return;
    if (fractional_scale && window.preferred_fractional_scale)
        cog_wayland_take_scale(window.preferred_fractional_scale / 120.0f);
    else if (!fractional_scale && window.preferred_buffer_scale > 0)
        cog_wayland_take_scale((float)window.preferred_buffer_scale);
    else
        cog_wayland_take_scale((float)cog_wayland_outputs_scale());
}

// The buffer scale, from the surface's next commit, where the scale is not fractional.
static void set_buffer_scale(void) {
    if (!fractional_scale && wl_surface_get_version(surface) >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION)
        wl_surface_set_buffer_scale(surface, (int32_t)window.scale);
}

void cog_wayland_take_scale(float scale) {
    if (scale == window.scale) return;
    window.scale = scale;
    set_buffer_scale();
    resize_to(window.logical, nullptr);
}

void cog_wayland_outputs_changed(void) {
    rescale();
}

static void hear_enter(void *, struct wl_surface *, struct wl_output *output) {
    cog_wayland_note_output_entered(output, true);
    rescale();
}

static void hear_leave(void *, struct wl_surface *, struct wl_output *output) {
    cog_wayland_note_output_entered(output, false);
    rescale();
}

static void hear_preferred_buffer_scale(void *, struct wl_surface *, int32_t factor) {
    window.preferred_buffer_scale = factor;
    rescale();
}

static void hear_preferred_buffer_transform(void *, struct wl_surface *, uint32_t) {}

static const struct wl_surface_listener surface_listener = {
    .enter = hear_enter,
    .leave = hear_leave,
    .preferred_buffer_scale = hear_preferred_buffer_scale,
    .preferred_buffer_transform = hear_preferred_buffer_transform,
};

static void hear_preferred_scale(void *, struct wp_fractional_scale_v1 *, uint32_t scale) {
    window.preferred_fractional_scale = scale;
    rescale();
}

static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
    .preferred_scale = hear_preferred_scale,
};

// ---- Keep-awake

// Makes the idle inhibitor, or destroys it, as keep-awake, the surface and the compositor have it.
static void follow_keep_awake(void) {
    bool wanted = kept_awake && surface && cog_wayland_idle_inhibit_manager;
    if (wanted == (idle_inhibitor != nullptr)) return;
    if (wanted) {
        idle_inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(cog_wayland_idle_inhibit_manager, surface);
    } else {
        zwp_idle_inhibitor_v1_destroy(idle_inhibitor);
        idle_inhibitor = nullptr;
    }
}

void cog_wayland_keep_awake(bool awake) {
    kept_awake = awake;
    follow_keep_awake();
}

struct zwp_idle_inhibitor_v1 *cog_wayland_idle_inhibitor(void) {
    return idle_inhibitor;
}

// ---- Opening, applying and reading

// The app_id, the executable's file name, from /proc/self/exe; "cog" where it cannot be read.
static const char *app_id(void) {
    static char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
    path[length > 0 ? length : 0] = '\0';
    char *name = strrchr(path, '/');
    return name && name[1] ? name + 1 : length > 0 ? path : "cog";
}

static void set_title(const char *title) {
    if (libdecor_frame)
        cog_libdecor.libdecor_frame_set_title(libdecor_frame, title);
    else
        xdg_toplevel_set_title(toplevel, title);
}

static void set_fullscreen(bool fullscreen) {
    if (libdecor_frame) {
        if (fullscreen)
            cog_libdecor.libdecor_frame_set_fullscreen(libdecor_frame, nullptr);
        else
            cog_libdecor.libdecor_frame_unset_fullscreen(libdecor_frame);
    } else {
        if (fullscreen)
            xdg_toplevel_set_fullscreen(toplevel, nullptr);
        else
            xdg_toplevel_unset_fullscreen(toplevel);
    }
}

// A connection the compositor closed ends the run, since the window is gone with it.
static void check_connection(int result) {
    if (result >= 0) return;
    core_api->log(COG_LOG_ERROR, "cog_run: the Wayland compositor closed the window's connection");
    exit(1);
}

// Dispatches the compositor's events, waiting for them while wait: through libdecor where the window has a libdecor
// frame, which also dispatches its plugin's own. Below 0 where the connection broke.
static int dispatch(bool wait) {
    struct wl_display *connection = cog_wayland_connection();
    if (!libdecor_context) return cog_wayland.wl_display_dispatch(connection);
    // libdecor's dispatch first dispatches what is queued until the connection can be read, which never ends on a
    // broken connection with events still queued, so those are dispatched first.
    if (cog_wayland.wl_display_dispatch_pending(connection) < 0) return -1;
    return cog_libdecor.libdecor_dispatch(libdecor_context, wait ? -1 : 0);
}

// The toplevel in a libdecor frame: false where libdecor makes none, as where it found the compositor lacking.
static bool decorate_with_libdecor(void) {
    if (cog_libdecor_load()) return false;
    if (!libdecor_context)
        libdecor_context = cog_libdecor.libdecor_new(cog_wayland_connection(), &libdecor_callbacks);
    if (!libdecor_context) return false;
    libdecor_frame = cog_libdecor.libdecor_decorate(libdecor_context, surface, &libdecor_frame_callbacks, nullptr);
    if (!libdecor_frame) return false;
    cog_libdecor.libdecor_frame_set_app_id(libdecor_frame, app_id());
    send_limits();
    // Mapping commits the surface with no buffer, which asks for the first configure.
    cog_libdecor.libdecor_frame_map(libdecor_frame);
    toplevel = cog_libdecor.libdecor_frame_get_xdg_toplevel(libdecor_frame);
    return true;
}

// The toplevel of its own, decorated by the compositor where it offers xdg-decoration.
static void make_toplevel(void) {
    shell_surface = xdg_wm_base_get_xdg_surface(cog_wayland_wm_base, surface);
    xdg_surface_add_listener(shell_surface, &shell_surface_listener, nullptr);
    toplevel = xdg_surface_get_toplevel(shell_surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, nullptr);
    xdg_toplevel_set_app_id(toplevel, app_id());
    if (cog_wayland_decoration_manager) {
        toplevel_decoration = cog_wayland_decoration_requests.get(cog_wayland_decoration_manager, toplevel);
        cog_wayland_decoration_requests.set_mode(toplevel_decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    send_limits();
    // The first commit, with no buffer, asks for the first configure, which acknowledge_configure acknowledges.
    wl_surface_commit(surface);
}

const char *cog_wayland_open_window(const cog_window_changes *changes) {
    surface = wl_compositor_create_surface(cog_wayland_compositor);
    wl_surface_add_listener(surface, &surface_listener, nullptr);
    follow_keep_awake();
    if (cog_wayland_fractional_scale_manager && cog_wayland_viewporter) {
        viewport = wp_viewporter_get_viewport(cog_wayland_viewporter, surface);
        fractional_scale = wp_fractional_scale_manager_v1_get_fractional_scale(cog_wayland_fractional_scale_manager,
                                                                               surface);
        wp_fractional_scale_v1_add_listener(fractional_scale, &fractional_scale_listener, nullptr);
    }
    // At the outputs' scale until the surface is told its own.
    window.scale = (float)cog_wayland_outputs_scale();
    set_buffer_scale();
    window.resizable = changes->resizable;
    window.min_size = changes->min_size;
    window.logical = window.floating = raise_to_minimum(scale_to_logical(changes->size, false));
    state = (cog_window_state){};
    if (cog_wayland_decoration_manager || !decorate_with_libdecor()) make_toplevel();
    if (changes->title) set_title(changes->title);
    while (!acknowledged)
        if (dispatch(true) < 0) return "the Wayland compositor closed the connection before configuring the window";
    opened = true;
    report();
    cog_wayland_open_keyboard();
    cog_wayland_open_pointer();
    cog_wayland_apply_cursor(changes);
    cog_wayland_apply_text_input(changes);
    // Fullscreen once open, as a libdecor frame takes it only once mapped.
    if (changes->fullscreen_set && changes->fullscreen) {
        window.fullscreen_asked = true;
        set_fullscreen(true);
        resize_to(window.logical, nullptr);
    }
    return nullptr;
}

void cog_wayland_apply_window_changes(const cog_window_changes *changes) {
    cog_wayland_apply_text_input(changes);
    cog_wayland_apply_cursor(changes);
    if (changes->title) set_title(changes->title);
    if (!changes->size.w && !changes->min_size.w && !changes->resizable_set && !changes->fullscreen_set) return;
    if (changes->resizable_set) window.resizable = changes->resizable;
    if (changes->min_size.w) window.min_size = changes->min_size;
    if (changes->size.w) window.floating = scale_to_logical(changes->size, false);
    window.floating = raise_to_minimum(window.floating);
    if (changes->fullscreen_set && changes->fullscreen != window.fullscreen_asked) {
        window.fullscreen_asked = changes->fullscreen;
        set_fullscreen(changes->fullscreen);
    }
    resize_to(window.demanding ? window.logical : window.floating, nullptr);
}

// Reads and dispatches the events the compositor has sent, without waiting.
static void read_events(void) {
    struct wl_display *connection = cog_wayland_connection();
    if (libdecor_context) {
        check_connection(dispatch(false));
        return;
    }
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

void cog_wayland_read_events(void) {
    reading_events = true;
    read_events();
    reading_events = false;
    if (report_held) report();
    report_held = false;
    cog_wayland_hold_cursor();
    cog_wayland_repeat_keys();
    cog_wayland_read_ime();
}

void cog_wayland_close_window_now(void) {
    if (libdecor_frame) {
        cog_libdecor.libdecor_frame_unref(libdecor_frame);
        libdecor_frame = nullptr;
    } else {
        if (toplevel_decoration) cog_wayland_decoration_requests.destroy(toplevel_decoration);
        xdg_toplevel_destroy(toplevel);
        xdg_surface_destroy(shell_surface);
        toplevel_decoration = nullptr;
        shell_surface = nullptr;
    }
    toplevel = nullptr;
    cog_wayland.wl_display_roundtrip(cog_wayland_connection());
}

struct wl_surface *cog_wayland_surface(void) {
    return surface;
}

struct xdg_toplevel *cog_wayland_toplevel(void) {
    return toplevel;
}

struct libdecor_frame *cog_wayland_libdecor_frame(void) {
    return libdecor_frame;
}

cog_size cog_wayland_logical_size(void) {
    return window.logical;
}

float cog_wayland_scale(void) {
    return window.scale;
}
