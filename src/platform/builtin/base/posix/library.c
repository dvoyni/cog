// Loading a library on Linux, Android and macOS (base.h's Libraries), through the dynamic loader.

#include "platform/builtin/base/base.h"

#include <dlfcn.h>
#include <stdio.h>

void *cog_library_open(const char *path, char reason[cog_library_reason_size]) {
    void *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) snprintf(reason, cog_library_reason_size, "%s", dlerror());
    return library;
}

void *cog_library_get_symbol(void *library, const char *name) {
    return dlsym(library, name);
}
