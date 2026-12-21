// Linux's Wayland cursor over the window: its shape, hiding and the lock, as the setters asked them (api.md, Window:
// Cursor; architecture.md, Window: Cursor).
//
// The cursor is set on the pointer over the window's surface, at each enter with its serial, and again with the last
// enter's serial as the setters change it: the shape through cursor-shape-v1 where the compositor offers it, by the
// shape's name in it; else the cursor theme's image, through libwayland-cursor.so.0, by its CSS name, else its older
// X11 name, loaded at XCURSOR_SIZE (24 where unset) times the window's scale, rounded up, since a cursor surface's
// buffer scale is an integer, on a surface of cog's own; and set_cursor with no surface while hidden or locked. A
// hidden cursor keeps its shape for when it shows again. Over a libdecor frame's decorations the cursor is libdecor's.
//
// A lock is held while it is asked, the window has focus as last reported and the compositor offers
// pointer-constraints: a persistent lock of the pointer over the whole surface, whose locked and unlocked events give
// platform_api->is_cursor_locked, the compositor free to activate it again after an unlocked. Losing focus lets it go,
// and the shared code's focus loss forgets the ask. Without pointer-constraints the lock reads false.

#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

// Each shape's name in cursor-shape-v1, and in a cursor theme: its CSS name, and the older X11 one themes still have.
static const struct {
    uint32_t shape;
    const char *names[2];
} cursor_sources[] = {
    [COG_CURSOR_ARROW] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT, {"default", "left_ptr"}},
    [COG_CURSOR_TEXT] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT, {"text", "xterm"}},
    [COG_CURSOR_HAND] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER, {"pointer", "hand2"}},
    [COG_CURSOR_CROSSHAIR] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR, {"crosshair", "cross"}},
    [COG_CURSOR_RESIZE_H] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE, {"ew-resize", "sb_h_double_arrow"}},
    [COG_CURSOR_RESIZE_V] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE, {"ns-resize", "sb_v_double_arrow"}},
    [COG_CURSOR_NOT_ALLOWED] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED, {"not-allowed", "crossed_circle"}},
    [COG_CURSOR_WAIT] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT, {"wait", "watch"}},
    [COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST] =
        {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE, {"nwse-resize", "size_fdiag"}},
    [COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST] =
        {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE, {"nesw-resize", "size_bdiag"}},
    [COG_CURSOR_MOVE] = {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE, {"move", "fleur"}},
};

static struct {
    cog_cursor shape;
    bool hidden;     // as asked
    bool lock_asked; // asked, and not let go by a focus loss since
    struct zwp_locked_pointer_v1 *locked_pointer; // the lock, made while it is wanted
    bool locked;                                  // the compositor activated the lock
    struct wp_cursor_shape_device_v1 *shape_device; // the pointer's, made at its first shape
    struct wl_cursor_theme *theme;                  // loaded at its first image
    int32_t theme_scale;                            // the scale the theme's images are made at
    struct wl_surface *theme_surface;               // showing the theme's image
    bool theme_failure_logged;                      // that the theme could not load
    // The cursor set last, set again only where it changed.
    struct {
        bool sent, hidden;
        cog_cursor shape;
        uint32_t serial;
        int32_t theme_scale; // 0 where no theme's image was set
    } shown;
} cursor;

// ---- The theme's images

// The scale the theme's images are wanted at: the window's, rounded up, where a surface's buffer can be scaled.
static int32_t wanted_theme_scale(void) {
    int32_t scale = (int32_t)ceilf(cog_wayland_scale());
    if (wl_compositor_get_version(cog_wayland_compositor) < WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION) return 1;
    return scale > 1 ? scale : 1;
}

// The theme at scale, loaded anew where it was loaded at another; the theme it replaces put in *replaced, for the
// caller to destroy once the surface no longer shows its image. NULL where it cannot load, which is logged once.
static struct wl_cursor_theme *load_theme(int32_t scale, struct wl_cursor_theme **replaced) {
    *replaced = nullptr;
    if (cursor.theme && cursor.theme_scale == scale) return cursor.theme;
    const char *why_not = cog_wayland_cursor_load();
    if (!why_not && !cog_wayland_shm) why_not = "the Wayland compositor offers no shared memory";
    struct wl_cursor_theme *theme = nullptr;
    if (!why_not) {
        const char *size_set = getenv("XCURSOR_SIZE");
        int size = size_set ? atoi(size_set) : 0;
        theme = cog_wayland_cursor.wl_cursor_theme_load(getenv("XCURSOR_THEME"), (size > 0 ? size : 24) * scale,
                                                        cog_wayland_shm);
        if (!theme) why_not = "the cursor theme does not load";
    }
    if (!theme) {
        if (!cursor.theme_failure_logged)
            core_api->log(COG_LOG_WARN, "platform_api->set_cursor: the Wayland window shows no cursor shape, since %s", why_not);
        cursor.theme_failure_logged = true;
        return nullptr;
    }
    *replaced = cursor.theme;
    cursor.theme = theme;
    cursor.theme_scale = scale;
    return theme;
}

static struct wl_cursor *find_theme_cursor(struct wl_cursor_theme *theme, cog_cursor shape) {
    for (int i = 0; i < 2; i++) {
        struct wl_cursor *found = cog_wayland_cursor.wl_cursor_theme_get_cursor(theme, cursor_sources[shape].names[i]);
        if (found && found->image_count) return found;
    }
    return nullptr;
}

// Sets the theme's image of the shape asked, made at scale, with serial: shown at that buffer scale, or at 1 where the
// image's size is no multiple of it, as a surface's buffer must be. False where there is no image.
static bool set_theme_cursor(uint32_t serial, int32_t scale) {
    struct wl_cursor_theme *replaced;
    struct wl_cursor_theme *theme = load_theme(scale, &replaced);
    if (!theme) return false;
    struct wl_cursor *found = find_theme_cursor(theme, cursor.shape);
    if (!found) found = find_theme_cursor(theme, COG_CURSOR_ARROW);
    struct wl_cursor_image *image = found ? found->images[0] : nullptr;
    struct wl_buffer *buffer = image ? cog_wayland_cursor.wl_cursor_image_get_buffer(image) : nullptr;
    if (buffer) {
        if (!cursor.theme_surface) cursor.theme_surface = wl_compositor_create_surface(cog_wayland_compositor);
        struct wl_surface *surface = cursor.theme_surface;
        int32_t buffer_scale = image->width % scale || image->height % scale ? 1 : scale;
        if (wl_surface_get_version(surface) >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION)
            wl_surface_set_buffer_scale(surface, buffer_scale);
        wl_surface_attach(surface, buffer, 0, 0);
        wl_surface_damage(surface, 0, 0, INT32_MAX, INT32_MAX);
        wl_surface_commit(surface);
        cog_wayland_cursor_requests.set_cursor(cog_wayland_pointer, serial, surface,
                                               (int32_t)image->hotspot_x / buffer_scale,
                                               (int32_t)image->hotspot_y / buffer_scale);
    }
    if (replaced) cog_wayland_cursor.wl_cursor_theme_destroy(replaced);
    return buffer != nullptr;
}

// ---- Showing

void cog_wayland_show_cursor(void) {
    if (!cog_wayland_pointer || !cog_wayland_pointer_inside()) return;
    uint32_t serial = cog_wayland_pointer_enter_serial();
    bool hidden = cursor.hidden || cursor.locked;
    int32_t theme_scale = hidden || cog_wayland_cursor_shape_manager ? 0 : wanted_theme_scale();
    if (cursor.shown.sent && cursor.shown.serial == serial && cursor.shown.hidden == hidden &&
        (hidden || (cursor.shown.shape == cursor.shape && cursor.shown.theme_scale == theme_scale)))
        return;
    if (hidden) {
        cog_wayland_cursor_requests.set_cursor(cog_wayland_pointer, serial, nullptr, 0, 0);
    } else if (cog_wayland_cursor_shape_manager) {
        if (!cursor.shape_device)
            cursor.shape_device =
                cog_wayland_cursor_requests.get_shape_device(cog_wayland_cursor_shape_manager, cog_wayland_pointer);
        cog_wayland_cursor_requests.set_shape(cursor.shape_device, serial, cursor_sources[cursor.shape].shape);
    } else if (!set_theme_cursor(serial, theme_scale)) {
        return;
    }
    cursor.shown = (typeof(cursor.shown)){
        .sent = true, .hidden = hidden, .shape = cursor.shape, .serial = serial, .theme_scale = theme_scale};
}

void cog_wayland_apply_cursor(const cog_window_changes *changes) {
    if (changes->cursor_set) cursor.shape = changes->cursor;
    if (changes->cursor_visible_set) cursor.hidden = !changes->cursor_visible;
    if (changes->cursor_locked_set) cursor.lock_asked = changes->cursor_locked;
    cog_wayland_show_cursor();
}

// ---- The lock

// The lock activated or deactivated: reported, shown, and the mouse's delta taken from relative motion while it is.
static void set_locked(bool locked) {
    cursor.locked = locked;
    cog_window_report_cursor_locked(locked);
    cog_wayland_set_mouse_locked(locked);
    cog_wayland_show_cursor();
}

void cog_wayland_hear_locked(void) {
    if (cursor.locked_pointer && !cursor.locked) set_locked(true);
}

void cog_wayland_hear_unlocked(void) {
    if (cursor.locked) set_locked(false);
}

static void hear_lock_locked(void *, struct zwp_locked_pointer_v1 *) {
    cog_wayland_hear_locked();
}

static void hear_lock_unlocked(void *, struct zwp_locked_pointer_v1 *) {
    cog_wayland_hear_unlocked();
}

static const struct zwp_locked_pointer_v1_listener lock_listener = {
    .locked = hear_lock_locked,
    .unlocked = hear_lock_unlocked,
};

static struct zwp_locked_pointer_v1 *lock_persistently(struct zwp_pointer_constraints_v1 *constraints,
                                                       struct wl_surface *surface, struct wl_pointer *pointer) {
    struct zwp_locked_pointer_v1 *lock = zwp_pointer_constraints_v1_lock_pointer(
        constraints, surface, pointer, nullptr, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
    zwp_locked_pointer_v1_add_listener(lock, &lock_listener, nullptr);
    return lock;
}

cog_wayland_cursor_calls cog_wayland_cursor_requests = {
    .get_shape_device = wp_cursor_shape_manager_v1_get_pointer,
    .set_shape = wp_cursor_shape_device_v1_set_shape,
    .set_cursor = wl_pointer_set_cursor,
    .lock_pointer = lock_persistently,
    .destroy_locked_pointer = zwp_locked_pointer_v1_destroy,
};

static void let_lock_go(void) {
    cog_wayland_cursor_requests.destroy_locked_pointer(cursor.locked_pointer);
    cursor.locked_pointer = nullptr;
    if (cursor.locked) set_locked(false);
}

void cog_wayland_hold_cursor(void) {
    bool wanted = cursor.lock_asked && cog_window_reported()->focused && cog_wayland_pointer &&
                  cog_wayland_pointer_constraints;
    if (wanted && !cursor.locked_pointer)
        cursor.locked_pointer = cog_wayland_cursor_requests.lock_pointer(cog_wayland_pointer_constraints,
                                                                         cog_wayland_surface(), cog_wayland_pointer);
    else if (!wanted && cursor.locked_pointer)
        let_lock_go();
    cog_wayland_show_cursor();
}

void cog_wayland_cursor_pointer_lost(void) {
    if (cursor.locked_pointer) let_lock_go();
    if (cursor.shape_device) wp_cursor_shape_device_v1_destroy(cursor.shape_device);
    cursor.shape_device = nullptr;
    cursor.shown.sent = false;
}
