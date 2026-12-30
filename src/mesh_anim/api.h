// How the other modules' sources reach mesh_anim: through the registry's mesh_anim api, as every plugin does
// (architecture.md, Plugins).
//
// `mesh_anim_api` reads as the pointer the docs name mesh_anim's functions by,
// `mesh_anim_api->joint_get_transform`: each source file gets the registered mesh_anim when it first calls it
// and keeps it, so a wrapper composed after the builtins is the one its calls go through. Without mesh_anim
// registered it ends the process with a fatal log, since what reaches it does not work without it. mesh_anim's own
// sources call its functions directly; and a test names its own `mesh_anim_api`, which the harness fills.

#ifndef COG_MESH_ANIM_API_H
#define COG_MESH_ANIM_API_H

#include "cog.h"
#include "core/api.h"

static const cog_mesh_anim_api *mesh_anim_api_kept;

// The mesh_anim this file keeps, got from the registry on its first call. Two threads getting it at once get the
// same pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_mesh_anim_api *mesh_anim_api_get(void) {
    const cog_mesh_anim_api *api = __atomic_load_n(&mesh_anim_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_mesh_anim_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_MESH_ANIM_API ", which is not registered: compose first, "
                                     "with cog_plugin_register_builtins_3d()");
    __atomic_store_n(&mesh_anim_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define mesh_anim_api (mesh_anim_api_get())

#endif
