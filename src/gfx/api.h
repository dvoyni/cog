// How the other modules' sources reach gfx: through the registry's gfx api, as every plugin does (architecture.md,
// Plugins).
//
// `gfx_api` reads as the pointer the docs name gfx's functions by, `gfx_api->texture_create`: each source file gets the
// registered gfx when it first calls it and keeps it, so a wrapper composed after the builtins is the one its calls go
// through. Without gfx registered it ends the process with a fatal log, since what reaches it does not work without it.
// gfx's own sources call its functions directly, but for its loaders, which reach it here so that a gfx a game
// replaced is the one whose creates they call; and a test names its own `gfx_api`, which the harness fills.

#ifndef COG_GFX_API_H
#define COG_GFX_API_H

#include "cog.h"
#include "core/api.h"

static const cog_gfx_api *gfx_api_kept;

// The gfx this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_gfx_api *gfx_api_get(void) {
    const cog_gfx_api *api = __atomic_load_n(&gfx_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_gfx_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_GFX_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&gfx_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define gfx_api (gfx_api_get())

static const cog_resource_type *gfx_types_kept[COG_GFX_RESOURCE_PIPELINE + 1];

// gfx's resource type, got from this file's gfx on its first ask and kept, for core_api->resource_object and the
// inline readers of cog/plugins/gfx.h, so a handle's per-entity read crosses no gfx call.
[[gnu::unused]] static inline const cog_resource_type *gfx_resource_type_get(cog_gfx_resource resource) {
    const cog_resource_type *type = __atomic_load_n(&gfx_types_kept[resource], __ATOMIC_RELAXED);
    if (type) return type;
    type = gfx_api->resource_type(resource);
    __atomic_store_n(&gfx_types_kept[resource], type, __ATOMIC_RELAXED);
    return type;
}

// The state of the resource in handle as one of gfx's, FAILED for one of another type, as a file that no loader is
// registered for is, loaded as plain data, which has_another_type tells: the one state that has no reason.
[[gnu::unused]] static inline cog_resource_state gfx_resource_get_state(uint64_t handle, cog_gfx_resource resource,
                                                                        bool *has_another_type) {
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(handle, gfx_resource_type_get(resource), nullptr, &state, why);
    *has_another_type = state == COG_RESOURCE_FAILED && !why[0];
    return state;
}

#endif
