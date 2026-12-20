// How the other modules' sources reach ecs: through the registry's ecs api, as every plugin does (architecture.md,
// Plugins).
//
// `ecs_api` reads as the pointer the docs name ecs's functions by, `ecs_api->query_chunks`: each source file gets the
// registered ecs when it first calls it and keeps it, so a wrapper composed after the builtins is the one its calls go
// through. Without ecs registered it ends the process with a fatal log, since what reaches it does not work without it.
// ecs's own sources call its functions directly; and a test names its own `ecs_api`, which the harness fills.

#ifndef COG_ECS_API_H
#define COG_ECS_API_H

#include "cog.h"
#include "core/api.h"

static const cog_ecs_api *ecs_api_kept;

// The ecs this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_ecs_api *ecs_api_reach(void) {
    const cog_ecs_api *api = __atomic_load_n(&ecs_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_ecs_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_ECS_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&ecs_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define ecs_api (ecs_api_reach())

#endif
