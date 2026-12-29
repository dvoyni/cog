// How the other modules' sources reach terrain: through the registry's terrain api, as every plugin does
// (architecture.md, Plugins).
//
// `terrain_api` reads as the pointer the docs name terrain's functions by, `terrain_api->get_points`: each source file
// gets the registered terrain when it first calls it and keeps it, so a wrapper composed after it is the one its calls
// go through. Without terrain registered it ends the process with a fatal log, since what reaches it does not work
// without it. terrain's own sources call its functions directly; and a test names its own `terrain_api`, which the
// harness fills.

#ifndef COG_TERRAIN_API_H
#define COG_TERRAIN_API_H

#include "cog.h"
#include "core/api.h"

static const cog_terrain_api *terrain_api_kept;

// The terrain this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_terrain_api *terrain_api_get(void) {
    const cog_terrain_api *api = __atomic_load_n(&terrain_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_terrain_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_TERRAIN_API ", which is not registered: compose first, "
                                     "with cog_terrain_builtin_register()");
    __atomic_store_n(&terrain_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define terrain_api (terrain_api_get())

#endif
