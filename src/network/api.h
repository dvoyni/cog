// How the other modules' sources reach network: through the registry's network api, as every plugin does
// (architecture.md, Plugins).
//
// `network_api` reads as the pointer the docs name network's functions by, `network_api->request_send`: each
// source file gets the registered network when it first calls it and keeps it, so a wrapper composed after the
// builtins is the one its calls go through. Without network registered it ends the process with a fatal log, since
// what reaches it does not work without it. network's own sources call its functions directly; and a test names its
// own `network_api`, which the harness fills.

#ifndef COG_NETWORK_API_H
#define COG_NETWORK_API_H

#include "cog.h"
#include "core/api.h"

static const cog_network_api *network_api_kept;

// The network this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_network_api *network_api_get(void) {
    const cog_network_api *api = __atomic_load_n(&network_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_network_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_NETWORK_API ", which is not registered: compose first, "
                                     "with cog_plugin_register_builtins()");
    __atomic_store_n(&network_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define network_api (network_api_get())

#endif
