// Linux's D-Bus client (dbus.h): libdbus-1.so.3 dlopen'd once, as the first of IBus and the screensaver needs it, and
// the session bus's address, found as libdbus finds it.

// stat's S_ISSOCK, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/linux/dbus.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

cog_dbus_functions cog_dbus;

bool cog_dbus_load(void) {
    static bool tried, loaded;
    if (tried) return loaded;
    tried = true;
    void *library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!library) return false;
#define COG_DBUS_LOAD(name)                                                                                            \
    cog_dbus.name = (typeof(name) *)dlsym(library, #name);                                                             \
    if (!cog_dbus.name) return false;
    COG_DBUS_FUNCTIONS(COG_DBUS_LOAD)
#undef COG_DBUS_LOAD
    return loaded = true;
}

void cog_dbus_session_bus_address(char *address, size_t size) {
    address[0] = '\0';
    const char *named = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (named && *named) {
        snprintf(address, size, "%s", named);
        return;
    }
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime) return;
    char path[512];
    struct stat status;
    if ((size_t)snprintf(path, sizeof path, "%s/bus", runtime) < sizeof path && stat(path, &status) == 0 &&
        S_ISSOCK(status.st_mode))
        snprintf(address, size, "unix:path=%s", path);
}
