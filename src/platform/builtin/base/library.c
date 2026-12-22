// Libraries loaded at run time (api.md, Libraries; architecture.md, Libraries loaded at run time): the checks of the
// calls' arguments, and the web and iOS, where a library is linked statically and none is loaded. The rest look for it
// in native/library.c, and open it with each system's calls.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

#if defined(__wasm__) || (defined(__APPLE__) && TARGET_OS_IOS)
void *cog_library_find(const char *name) {
    core_api->log(COG_LOG_INFO,
                  "platform_api->library_load: \"%s\": libraries are linked statically on the web and iOS: link it in "
                  "the game's build",
                  name);
    return nullptr;
}

void *cog_library_get_symbol(void *, const char *) {
    return nullptr;
}
#endif

void *platform_library_load(const char *name) {
    const char *wrong = !name                   ? "is NULL"
                        : !*name                ? "is empty"
                        : strpbrk(name, "/\\:") ? "may not contain \"/\", \"\\\" or \":\": it is a file's, not a path"
                                                : nullptr;
    if (wrong) {
        if (name) core_api->fail_at_call("platform_api->library_load", "\"%s\": the name %s", name, wrong);
        else core_api->fail_at_call("platform_api->library_load", "the name %s", wrong);
        return nullptr;
    }
    return cog_library_find(name);
}

void *platform_library_get_symbol(void *library, const char *name) {
    if (!library || !name) {
        core_api->fail_at_call("platform_api->library_get_symbol", "%s is NULL", !library ? "library" : "name");
        return nullptr;
    }
    return cog_library_get_symbol(library, name);
}
