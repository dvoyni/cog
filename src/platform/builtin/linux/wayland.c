// libwayland-client, libdecor and libwayland-cursor loaded at run time into cog_wayland, cog_libdecor and
// cog_wayland_cursor (architecture.md, Platform code; wayland.h): dlopen'd once, as the first window opens or its
// cursor first needs the theme, so a windowless run never loads them; the connection to the compositor with the
// interfaces it announces, its seat and its outputs' scales; and the choice between Wayland and X11.

#include "platform/builtin/linux/wayland.h"
#include "cog.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cog_wayland_functions cog_wayland;
cog_libdecor_functions cog_libdecor;
cog_wayland_cursor_functions cog_wayland_cursor;
const char *cog_wayland_library = "libwayland-client.so.0";
const char *cog_libdecor_library = "libdecor-0.so.0";
const char *cog_wayland_cursor_library = "libwayland-cursor.so.0";

// Opens library and fills a table's count function pointers, fields, each by its name in names, in the table's order:
// NULL, or why it could not, written into why_not.
static const char *load_functions(const char *library, const char *const *names, size_t count, void (**fields)(void),
                                  char *why_not, size_t why_not_size) {
    void *opened = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!opened) {
        snprintf(why_not, why_not_size, "%s could not be loaded: %s", library, dlerror());
        return why_not;
    }
    for (size_t i = 0; i < count; i++) {
        fields[i] = (void (*)(void))dlsym(opened, names[i]);
        if (!fields[i]) {
            snprintf(why_not, why_not_size, "%s lacks %s", library, names[i]);
            return why_not;
        }
    }
    return nullptr;
}

#define COG_FUNCTION_NAME(name) #name,

const char *cog_wayland_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    // wayland.h's macros name the wl_proxy_ functions after the table's fields, so the fields are filled by their
    // place, each a function pointer.
    static const char *const names[] = {COG_WAYLAND_FUNCTIONS(COG_FUNCTION_NAME)};
    static_assert(sizeof names / sizeof *names * sizeof(void (*)(void)) == sizeof cog_wayland);
    return load_functions(cog_wayland_library, names, sizeof names / sizeof *names, (void (**)(void))&cog_wayland,
                          why_not, sizeof why_not);
}

const char *cog_libdecor_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    static const char *const names[] = {COG_LIBDECOR_FUNCTIONS(COG_FUNCTION_NAME)};
    static_assert(sizeof names / sizeof *names * sizeof(void (*)(void)) == sizeof cog_libdecor);
    return load_functions(cog_libdecor_library, names, sizeof names / sizeof *names, (void (**)(void))&cog_libdecor,
                          why_not, sizeof why_not);
}

const char *cog_wayland_cursor_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    static const char *const names[] = {COG_WAYLAND_CURSOR_FUNCTIONS(COG_FUNCTION_NAME)};
    static_assert(sizeof names / sizeof *names * sizeof(void (*)(void)) == sizeof cog_wayland_cursor);
    return load_functions(cog_wayland_cursor_library, names, sizeof names / sizeof *names,
                          (void (**)(void))&cog_wayland_cursor, why_not, sizeof why_not);
}

#undef COG_FUNCTION_NAME

// ---- The choice

static bool announces(const cog_window_system_facts *facts, const char *interface) {
    for (size_t i = 0; i < facts->global_count; i++)
        if (strcmp(facts->globals[i], interface) == 0) return true;
    return false;
}

cog_window_system_choice cog_choose_window_system(const cog_window_system_facts *facts) {
    if (facts->why_no_wayland) return (cog_window_system_choice){.reason = facts->why_no_wayland};
    if (!announces(facts, xdg_wm_base_interface.name))
        return (cog_window_system_choice){.reason = "the Wayland compositor offers no xdg-shell"};
    const char *lacking = nullptr;
    if (!announces(facts, "wp_fifo_manager_v1"))
        lacking = "the Wayland compositor offers no fifo-v1";
    else if (!announces(facts, "zxdg_decoration_manager_v1") && !facts->libdecor_loads)
        lacking = "the Wayland compositor offers no xdg-decoration and libdecor does not load";
    return (cog_window_system_choice){.wayland = !lacking || !facts->may_fall_back_to_x11, .reason = lacking};
}

// ---- The connection

static struct wl_display *connection;
static struct wl_registry *registry;

// The interfaces the compositor announced, by name; past the most kept, the rest are not.
constexpr size_t most_kept_globals = 128;
static char global_names[most_kept_globals][64];
static const char *globals[most_kept_globals];
static size_t global_count;

// The interfaces the window binds, as their globals are announced, at the versions cog speaks.
struct wl_compositor *cog_wayland_compositor;
struct xdg_wm_base *cog_wayland_wm_base;
struct zxdg_decoration_manager_v1 *cog_wayland_decoration_manager;
struct wp_viewporter *cog_wayland_viewporter;
struct wp_fractional_scale_manager_v1 *cog_wayland_fractional_scale_manager;
struct zwp_idle_inhibit_manager_v1 *cog_wayland_idle_inhibit_manager;
struct wl_seat *cog_wayland_seat;
struct wl_shm *cog_wayland_shm;
struct wp_cursor_shape_manager_v1 *cog_wayland_cursor_shape_manager;
struct zwp_relative_pointer_manager_v1 *cog_wayland_relative_pointer_manager;
struct zwp_pointer_constraints_v1 *cog_wayland_pointer_constraints;
struct zwp_text_input_manager_v3 *cog_wayland_text_input_manager;
struct xdg_toplevel_icon_manager_v1 *cog_wayland_icon_manager;

static void answer_ping(void *, struct xdg_wm_base *wm_base, uint32_t serial) {
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {.ping = answer_ping};

// ---- The seat

static uint32_t seat_capabilities;

static void hear_seat_capabilities(void *, struct wl_seat *, uint32_t capabilities) {
    seat_capabilities = capabilities;
    // Before the window opens, cog_wayland_open_keyboard and cog_wayland_open_pointer read them.
    if (!cog_wayland_surface()) return;
    cog_wayland_follow_keyboard_capability(capabilities & WL_SEAT_CAPABILITY_KEYBOARD);
    cog_wayland_follow_pointer_capability(capabilities & WL_SEAT_CAPABILITY_POINTER);
}

static void hear_seat_name(void *, struct wl_seat *, const char *) {}

static const struct wl_seat_listener seat_listener = {.capabilities = hear_seat_capabilities, .name = hear_seat_name};

uint32_t cog_wayland_seat_capabilities(void) {
    return seat_capabilities;
}

// ---- The outputs

// The outputs bound, by their globals' names; past the most kept, the rest are not.
constexpr size_t most_outputs = 16;
static struct {
    uint32_t name;
    struct wl_output *output;
    int32_t scale;
    bool entered; // the window's surface is on it
} outputs[most_outputs];
static size_t output_count;

static size_t output_index(const struct wl_output *output) {
    size_t i = 0;
    while (i < output_count && outputs[i].output != output) i++;
    return i;
}

static void hear_output_geometry(void *, struct wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *,
                                 const char *, int32_t) {}
static void hear_output_mode(void *, struct wl_output *, uint32_t, int32_t, int32_t, int32_t) {}
static void hear_output_done(void *, struct wl_output *) {}

static void hear_output_scale(void *, struct wl_output *output, int32_t factor) {
    size_t i = output_index(output);
    if (i == output_count || outputs[i].scale == factor) return;
    outputs[i].scale = factor;
    cog_wayland_outputs_changed();
}

static const struct wl_output_listener output_listener = {
    .geometry = hear_output_geometry,
    .mode = hear_output_mode,
    .done = hear_output_done,
    .scale = hear_output_scale,
};

static void bind_output(uint32_t name, uint32_t version) {
    if (output_count == most_outputs) return;
    // Version 2 tells the scale, 3 adds the release.
    struct wl_output *output = wl_registry_bind(registry, name, &wl_output_interface, version < 3 ? version : 3);
    wl_output_add_listener(output, &output_listener, nullptr);
    outputs[output_count++] = (typeof(outputs[0])){.name = name, .output = output, .scale = 1};
}

static void forget_output(uint32_t name) {
    size_t i = 0;
    while (i < output_count && outputs[i].name != name) i++;
    if (i == output_count) return;
    struct wl_output *output = outputs[i].output;
    outputs[i] = outputs[--output_count];
    if (wl_output_get_version(output) >= WL_OUTPUT_RELEASE_SINCE_VERSION)
        wl_output_release(output);
    else
        wl_output_destroy(output);
    cog_wayland_outputs_changed();
}

void cog_wayland_note_output_entered(struct wl_output *output, bool entered) {
    size_t i = output_index(output);
    if (i < output_count) outputs[i].entered = entered;
}

int32_t cog_wayland_outputs_scale(void) {
    int32_t entered = 0, any = 0;
    for (size_t i = 0; i < output_count; i++) {
        if (outputs[i].scale > any) any = outputs[i].scale;
        if (outputs[i].entered && outputs[i].scale > entered) entered = outputs[i].scale;
    }
    int32_t scale = entered ? entered : any;
    return scale > 1 ? scale : 1;
}

// ---- The registry

static void note_global(void *, struct wl_registry *, uint32_t name, const char *interface, uint32_t version) {
    if (global_count < most_kept_globals) {
        snprintf(global_names[global_count], sizeof global_names[global_count], "%s", interface);
        globals[global_count] = global_names[global_count];
        global_count++;
    }
    if (strcmp(interface, wl_compositor_interface.name) == 0 && !cog_wayland_compositor) {
        // Version 6 tells the surface's preferred buffer scale.
        cog_wayland_compositor = wl_registry_bind(registry, name, &wl_compositor_interface, version < 6 ? version : 6);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0 && !cog_wayland_wm_base) {
        // Version 6 tells a suspended toplevel.
        cog_wayland_wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, version < 6 ? version : 6);
        xdg_wm_base_add_listener(cog_wayland_wm_base, &wm_base_listener, nullptr);
    } else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0 && !cog_wayland_decoration_manager) {
        cog_wayland_decoration_manager = wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0 && !cog_wayland_viewporter) {
        cog_wayland_viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0 &&
               !cog_wayland_fractional_scale_manager) {
        cog_wayland_fractional_scale_manager =
            wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(interface, zwp_idle_inhibit_manager_v1_interface.name) == 0 &&
               !cog_wayland_idle_inhibit_manager) {
        cog_wayland_idle_inhibit_manager = wl_registry_bind(registry, name, &zwp_idle_inhibit_manager_v1_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0 && !cog_wayland_seat) {
        // Version 10 would have the keyboard send its own repeats, which cog makes itself.
        cog_wayland_seat = wl_registry_bind(registry, name, &wl_seat_interface, version < 9 ? version : 9);
        wl_seat_add_listener(cog_wayland_seat, &seat_listener, nullptr);
    } else if (strcmp(interface, zwp_text_input_manager_v3_interface.name) == 0 && !cog_wayland_text_input_manager) {
        cog_wayland_text_input_manager = wl_registry_bind(registry, name, &zwp_text_input_manager_v3_interface, 1);
    } else if (strcmp(interface, wl_shm_interface.name) == 0 && !cog_wayland_shm) {
        cog_wayland_shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wp_cursor_shape_manager_v1_interface.name) == 0 &&
               !cog_wayland_cursor_shape_manager) {
        cog_wayland_cursor_shape_manager = wl_registry_bind(registry, name, &wp_cursor_shape_manager_v1_interface, 1);
    } else if (strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0 &&
               !cog_wayland_relative_pointer_manager) {
        cog_wayland_relative_pointer_manager =
            wl_registry_bind(registry, name, &zwp_relative_pointer_manager_v1_interface, 1);
    } else if (strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0 &&
               !cog_wayland_pointer_constraints) {
        cog_wayland_pointer_constraints = wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1);
    } else if (strcmp(interface, xdg_toplevel_icon_manager_v1_interface.name) == 0 && !cog_wayland_icon_manager) {
        // The sizes it prefers go unheard, since every size there is goes to it.
        cog_wayland_icon_manager = wl_registry_bind(registry, name, &xdg_toplevel_icon_manager_v1_interface, 1);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && version >= 2) {
        bind_output(name, version);
    }
}

static void forget_global(void *, struct wl_registry *, uint32_t name) {
    forget_output(name);
}

static const struct wl_registry_listener registry_listener = {.global = note_global, .global_remove = forget_global};

const char *cog_wayland_connect(void) {
    static char why_not[256];
    const char *name = getenv("WAYLAND_DISPLAY");
    if (!name || !*name) return "WAYLAND_DISPLAY is not set";
    const char *reason = cog_wayland_load();
    if (reason) return reason;
    global_count = 0;
    connection = cog_wayland.wl_display_connect(name);
    if (!connection) {
        snprintf(why_not, sizeof why_not, "the Wayland display \"%s\" did not answer", name);
        return why_not;
    }
    registry = wl_display_get_registry(connection);
    wl_registry_add_listener(registry, &registry_listener, nullptr);
    // A second round trip takes what the outputs bound at the first tell of themselves.
    if (cog_wayland.wl_display_roundtrip(connection) < 0 ||
        (output_count && cog_wayland.wl_display_roundtrip(connection) < 0)) {
        cog_wayland_disconnect();
        snprintf(why_not, sizeof why_not, "the Wayland display \"%s\" did not answer", name);
        return why_not;
    }
    return nullptr;
}

const char *const *cog_wayland_globals(size_t *count) {
    *count = global_count;
    return globals;
}

void cog_wayland_disconnect(void) {
    cog_wayland.wl_display_disconnect(connection);
    connection = nullptr;
    registry = nullptr;
    cog_wayland_compositor = nullptr;
    cog_wayland_wm_base = nullptr;
    cog_wayland_decoration_manager = nullptr;
    cog_wayland_viewporter = nullptr;
    cog_wayland_fractional_scale_manager = nullptr;
    cog_wayland_idle_inhibit_manager = nullptr;
    cog_wayland_seat = nullptr;
    cog_wayland_shm = nullptr;
    cog_wayland_cursor_shape_manager = nullptr;
    cog_wayland_relative_pointer_manager = nullptr;
    cog_wayland_pointer_constraints = nullptr;
    cog_wayland_text_input_manager = nullptr;
    cog_wayland_icon_manager = nullptr;
    seat_capabilities = 0;
    output_count = 0;
}

struct wl_display *cog_wayland_connection(void) {
    return connection;
}
