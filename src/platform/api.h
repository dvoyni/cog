// How the other modules' sources reach platform's apis: through the registry, as every plugin does
// (architecture.md, Plugins).
//
// `platform_api` reads as the pointer the docs name platform's functions by, `platform_api->loop_queue`: each source
// file gets the registered platform when it first calls it and keeps it, so a wrapper composed after the builtins is
// the one its calls go through. Without platform registered it ends the process with a fatal log, since none of the
// modules that reach it works without it. Platform's own sources call its functions directly, and a test names its
// own `platform_api`, which the harness fills.

#ifndef COG_PLATFORM_API_H
#define COG_PLATFORM_API_H

#include "cog.h"
#include "core/api.h"

static const cog_platform_api *platform_api_kept;

// The platform this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_platform_api *platform_api_get(void) {
    const cog_platform_api *api = __atomic_load_n(&platform_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_platform_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_PLATFORM_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&platform_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define platform_api (platform_api_get())

// Files, the same way: `fs_api->read`.
static const cog_fs_api *fs_api_kept;

[[gnu::unused]] static inline const cog_fs_api *fs_api_get(void) {
    const cog_fs_api *api = __atomic_load_n(&fs_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_fs_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_FS_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&fs_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define fs_api (fs_api_get())

#endif
