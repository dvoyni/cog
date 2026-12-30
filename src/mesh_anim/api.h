// How the other modules' sources reach skeletal_anim: through the registry's skeletal_anim api, as every plugin does
// (architecture.md, Plugins).
//
// `skeletal_anim_api` reads as the pointer the docs name skeletal_anim's functions by,
// `skeletal_anim_api->joint_get_transform`: each source file gets the registered skeletal_anim when it first calls it
// and keeps it, so a wrapper composed after the builtins is the one its calls go through. Without skeletal_anim
// registered it ends the process with a fatal log, since what reaches it does not work without it. skeletal_anim's own
// sources call its functions directly; and a test names its own `skeletal_anim_api`, which the harness fills.

#ifndef COG_SKELETAL_ANIM_API_H
#define COG_SKELETAL_ANIM_API_H

#include "cog.h"
#include "core/api.h"

static const cog_skeletal_anim_api *skeletal_anim_api_kept;

// The skeletal_anim this file keeps, got from the registry on its first call. Two threads getting it at once get the
// same pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_skeletal_anim_api *skeletal_anim_api_get(void) {
    const cog_skeletal_anim_api *api = __atomic_load_n(&skeletal_anim_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_skeletal_anim_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_SKELETAL_ANIM_API ", which is not registered: compose first, "
                                     "with cog_plugin_register_builtins_3d()");
    __atomic_store_n(&skeletal_anim_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define skeletal_anim_api (skeletal_anim_api_get())

#endif
