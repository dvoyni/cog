// libwayland-client loaded at run time into cog_wayland (architecture.md, Platform code; wayland.h): dlopen'd once, as
// the first window opens, so a windowless run never loads it; libdecor's loading, for the choice; the connection to
// the compositor with the interfaces it announces; and the choice between Wayland and X11.

#include "platform/linux/wayland.h"
#include "cog.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cog_wayland_functions cog_wayland;
const char *cog_wayland_library = "libwayland-client.so.0";
const char *cog_libdecor_library = "libdecor-0.so.0";

const char *cog_wayland_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    void *library = dlopen(cog_wayland_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", cog_wayland_library, dlerror());
        return why_not;
    }
    // The table's fields, in its order: wayland.h's macros name the wl_proxy_ functions after the table's fields, so
    // the fields are filled by their place, each a function pointer.
#define COG_WAYLAND_NAME(name) #name,
    static const char *const names[] = {COG_WAYLAND_FUNCTIONS(COG_WAYLAND_NAME)};
#undef COG_WAYLAND_NAME
    static_assert(sizeof names / sizeof *names * sizeof(void (*)(void)) == sizeof cog_wayland);
    void (**fields)(void) = (void (**)(void))&cog_wayland;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        fields[i] = (void (*)(void))dlsym(library, names[i]);
        if (!fields[i]) {
            snprintf(why_not, sizeof why_not, "%s lacks %s", cog_wayland_library, names[i]);
            return why_not;
        }
    }
    return nullptr;
}

const char *cog_libdecor_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    if (!dlopen(cog_libdecor_library, RTLD_NOW | RTLD_LOCAL))
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", cog_libdecor_library, dlerror());
    return why_not[0] ? why_not : nullptr;
}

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

static void answer_ping(void *, struct xdg_wm_base *wm_base, uint32_t serial) {
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {.ping = answer_ping};

static void note_global(void *, struct wl_registry *, uint32_t name, const char *interface, uint32_t version) {
    if (global_count < most_kept_globals) {
        snprintf(global_names[global_count], sizeof global_names[global_count], "%s", interface);
        globals[global_count] = global_names[global_count];
        global_count++;
    }
    if (strcmp(interface, wl_compositor_interface.name) == 0 && !cog_wayland_compositor) {
        cog_wayland_compositor = wl_registry_bind(registry, name, &wl_compositor_interface, version < 4 ? version : 4);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0 && !cog_wayland_wm_base) {
        // Version 6 tells a suspended toplevel.
        cog_wayland_wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, version < 6 ? version : 6);
        xdg_wm_base_add_listener(cog_wayland_wm_base, &wm_base_listener, nullptr);
    }
}

static void forget_global(void *, struct wl_registry *, uint32_t) {}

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
    if (cog_wayland.wl_display_roundtrip(connection) < 0) {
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
}

struct wl_display *cog_wayland_connection(void) {
    return connection;
}
