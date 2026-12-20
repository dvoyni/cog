// How cog's sources reach core: through the registry's core api, as every plugin does (architecture.md, Plugins).
//
// `core_api` reads as the pointer the docs name core's functions by, `core_api->alloc`: each source file gets the
// registered core when it first calls it and keeps it, so a wrapper composed first is the one its calls go through.
// Without core registered it ends the process, since nothing of cog's works without it. Only cog's sources include
// this: a test names its own `core_api`, which the harness fills.

#ifndef COG_CORE_API_H
#define COG_CORE_API_H

#include "core/promises.h"

#include "cog.h"

#if !defined(__wasm__)
#include <stdio.h>
#endif
#include <stdlib.h>

static const cog_core_api *core_api_kept;

// The core this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_core_api *core_api_reach(void) {
    const cog_core_api *api = __atomic_load_n(&core_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_core_api_get();
    if (!api) {
        // There is no core to log through: the console, where there is one, says why.
#if !defined(__wasm__)
        fputs("FATAL: cog requires " COG_CORE_API ", which is not registered: compose first, with "
              "cog_plugin_register_builtins()\n",
              stderr);
#endif
        abort();
    }
    __atomic_store_n(&core_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define core_api (core_api_reach())

#endif
