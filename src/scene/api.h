// How the other modules' sources reach scene: through the registry's scene api, as every plugin does (architecture.md,
// Plugins).
//
// `scene_api` reads as the pointer the docs name scene's functions by, `scene_api->update`: each source file gets the
// registered scene when it first calls it and keeps it, so a wrapper composed after the builtins is the one its calls
// go through. Without scene registered it ends the process with a fatal log, since what reaches it does not work
// without it.
// scene's own sources call its functions directly; and a test names its own `scene_api`, which the harness fills.

#ifndef COG_SCENE_API_H
#define COG_SCENE_API_H

#include "cog.h"
#include "core/api.h"

static const cog_scene_api *scene_api_kept;

// The scene this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_scene_api *scene_api_reach(void) {
    const cog_scene_api *api = __atomic_load_n(&scene_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_scene_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_SCENE_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&scene_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define scene_api (scene_api_reach())

#endif
