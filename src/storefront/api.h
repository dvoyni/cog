// How the other modules' sources reach storefront: through the registry's storefront api, as every plugin does
// (architecture.md, Plugins).
//
// `storefront_api` reads as the pointer the docs name storefront's functions by, `storefront_api->set_stat`: each
// source file gets the registered storefront when it first calls it and keeps it, so a wrapper composed after the
// builtins is the one its calls go through. Without storefront registered it ends the process with a fatal log, since
// what reaches it does not work without it. storefront's own sources call its functions directly; and a test names its
// own `storefront_api`, which the harness fills.

#ifndef COG_STOREFRONT_API_H
#define COG_STOREFRONT_API_H

#include "cog.h"
#include "core/api.h"

static const cog_storefront_api *storefront_api_kept;

// The storefront this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_storefront_api *storefront_api_get(void) {
    const cog_storefront_api *api = __atomic_load_n(&storefront_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_storefront_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_STOREFRONT_API ", which is not registered: compose first, "
                                     "with cog_plugin_register_builtins()");
    __atomic_store_n(&storefront_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define storefront_api (storefront_api_get())

#endif
