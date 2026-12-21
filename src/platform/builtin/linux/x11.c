// libX11, libXcursor, libXrandr and libXi loaded at run time into their tables (architecture.md, Platform code; x11.h):
// each dlopen'd once, libX11 as the first window opens, so a windowless run never loads it.

#include "platform/builtin/linux/x11.h"
#include "cog.h"

#include <dlfcn.h>
#include <stdio.h>

cog_xlib_functions cog_xlib;
const char *cog_xlib_library = "libX11.so.6";
cog_xcursor_functions cog_xcursor;
cog_xrandr_functions cog_xrandr;
cog_xi_functions cog_xi;

// A function body loading library into table, each function FUNCTIONS names, once: NULL, or why it could not, the
// same each time it is called again.
#define LOAD_LIBRARY(library, table, FUNCTIONS)                                                                        \
    static bool tried;                                                                                                 \
    static char why_not[256];                                                                                          \
    if (tried) return why_not[0] ? why_not : nullptr;                                                                  \
    tried = true;                                                                                                      \
    const char *library_name = library;                                                                                \
    void *handle = dlopen(library_name, RTLD_NOW | RTLD_LOCAL);                                                        \
    if (!handle) {                                                                                                     \
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", library_name, dlerror());                      \
        return why_not;                                                                                                \
    }                                                                                                                  \
    typeof(table) *functions = &table;                                                                                 \
    FUNCTIONS(LOAD_FUNCTION)                                                                                           \
    return nullptr;

#define LOAD_FUNCTION(name)                                                                                            \
    functions->name = (typeof(name) *)dlsym(handle, #name);                                                            \
    if (!functions->name) {                                                                                            \
        snprintf(why_not, sizeof why_not, "%s lacks %s", library_name, #name);                                         \
        return why_not;                                                                                                \
    }

const char *cog_xlib_load(void) {
    LOAD_LIBRARY(cog_xlib_library, cog_xlib, COG_XLIB_FUNCTIONS)
}

const char *cog_xcursor_load(void) {
    LOAD_LIBRARY("libXcursor.so.1", cog_xcursor, COG_XCURSOR_FUNCTIONS)
}

const char *cog_xrandr_load(void) {
    LOAD_LIBRARY("libXrandr.so.2", cog_xrandr, COG_XRANDR_FUNCTIONS)
}

const char *cog_xi_load(void) {
    LOAD_LIBRARY("libXi.so.6", cog_xi, COG_XI_FUNCTIONS)
}
