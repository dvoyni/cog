// How the other modules' sources reach localization: through the registry's localization api, as every plugin does
// (architecture.md, Plugins).
//
// `localization_api` reads as the pointer the docs name localization's functions by, `localization_api->get`: each
// source file gets the registered localization when it first calls it and keeps it, so a wrapper composed after the
// builtins is the one its calls go through. Without localization registered it ends the process with a fatal log, since
// what reaches it does not work without it. localization's own sources call its functions directly; and a test names
// its own `localization_api`, which the harness fills.

#ifndef COG_LOCALIZATION_API_H
#define COG_LOCALIZATION_API_H

#include "cog.h"
#include "core/api.h"

static const cog_localization_api *localization_api_kept;

// The localization this file keeps, got from the registry on its first call. Two threads getting it at once get the
// same pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_localization_api *localization_api_get(void) {
    const cog_localization_api *api = __atomic_load_n(&localization_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_localization_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_LOCALIZATION_API ", which is not registered: compose first, "
                                     "with cog_plugin_register_builtins()");
    __atomic_store_n(&localization_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define localization_api (localization_api_get())

#endif
