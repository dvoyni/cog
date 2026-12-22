// How the other modules' sources reach platform's apis: through the registry, as every plugin does
// (architecture.md, Plugins).
//
// `platform_api` reads as the pointer the docs name platform's functions by, `platform_api->loop_queue`: each source
// file gets the registered platform when it first calls it and keeps it, so a wrapper composed after the builtins is
// the one its calls go through. Without platform registered it ends the process with a fatal log, since none of the
// modules that reach it works without it. `fs_api`, `locale_api`, `browser_api` and `text_input_api` read the same way.
// Platform's own sources call its functions directly, and a test names its own `platform_api` and the rest, which the
// harness fills.

#ifndef COG_PLATFORM_API_H
#define COG_PLATFORM_API_H

#include "cog.h"
#include "core/api.h"

// The api this file keeps in *kept, got from the registry by its name and version on its first call. Two threads
// getting it at once get the same pointer, so either keeping it is the same.
[[gnu::unused]] static inline const void *platform_get_kept_api(const void **kept, const char *name,
                                                                uint32_t version) {
    const void *api = __atomic_load_n(kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_api_get(name, version);
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires %s, which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()",
                      name);
    __atomic_store_n(kept, api, __ATOMIC_RELAXED);
    return api;
}

[[gnu::unused]] static inline const cog_platform_api *platform_api_get(void) {
    static const void *kept;
    return platform_get_kept_api(&kept, COG_PLATFORM_API, COG_PLATFORM_API_VERSION);
}

[[gnu::unused]] static inline const cog_fs_api *fs_api_get(void) {
    static const void *kept;
    return platform_get_kept_api(&kept, COG_FS_API, COG_FS_API_VERSION);
}

[[gnu::unused]] static inline const cog_locale_api *locale_api_get(void) {
    static const void *kept;
    return platform_get_kept_api(&kept, COG_LOCALE_API, COG_LOCALE_API_VERSION);
}

[[gnu::unused]] static inline const cog_browser_api *browser_api_get(void) {
    static const void *kept;
    return platform_get_kept_api(&kept, COG_BROWSER_API, COG_BROWSER_API_VERSION);
}

[[gnu::unused]] static inline const cog_text_input_api *text_input_api_get(void) {
    static const void *kept;
    return platform_get_kept_api(&kept, COG_TEXT_INPUT_API, COG_TEXT_INPUT_API_VERSION);
}

#define platform_api (platform_api_get())
#define fs_api (fs_api_get())
#define locale_api (locale_api_get())
#define browser_api (browser_api_get())
#define text_input_api (text_input_api_get())

#endif
