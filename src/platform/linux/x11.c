// libX11 loaded at run time into cog_xlib (architecture.md, Platform code; x11.h): dlopen'd once, as the first window
// opens, so a windowless run never loads it.

#include "platform/linux/x11.h"
#include "cog.h"

#include <dlfcn.h>
#include <stdio.h>

cog_xlib_functions cog_xlib;
const char *cog_xlib_library = "libX11.so.6";

const char *cog_xlib_load(void) {
    static bool tried;
    static char why_not[256];
    if (tried) return why_not[0] ? why_not : nullptr;
    tried = true;
    void *library = dlopen(cog_xlib_library, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        snprintf(why_not, sizeof why_not, "%s could not be loaded: %s", cog_xlib_library, dlerror());
        return why_not;
    }
#define COG_XLIB_LOAD(name)                                                                                            \
    cog_xlib.name = (typeof(name) *)dlsym(library, #name);                                                             \
    if (!cog_xlib.name) {                                                                                              \
        snprintf(why_not, sizeof why_not, "%s lacks %s", cog_xlib_library, #name);                                     \
        return why_not;                                                                                                \
    }
    COG_XLIB_FUNCTIONS(COG_XLIB_LOAD)
#undef COG_XLIB_LOAD
    return nullptr;
}
