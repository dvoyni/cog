// How the other modules' sources reach tween: through the registry's tween api, as every plugin does (architecture.md,
// Plugins).
//
// `tween_api` reads as the pointer the docs name tween's functions by, `tween_api->timeline_step`: each source file
// gets the registered tween when it first calls it and keeps it, so a wrapper composed after the builtins is the one
// its calls go through. Without tween registered it ends the process with a fatal log, since what reaches it does not
// work without it. tween's own sources call its functions directly; and a test names its own `tween_api`, which the
// harness fills.

#ifndef COG_TWEEN_API_H
#define COG_TWEEN_API_H

#include "cog.h"
#include "core/api.h"

static const cog_tween_api *tween_api_kept;

// The tween this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_tween_api *tween_api_get(void) {
    const cog_tween_api *api = __atomic_load_n(&tween_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_tween_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_TWEEN_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&tween_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define tween_api (tween_api_get())

#endif
