// How the other modules' sources reach audio: through the registry's audio api, as every plugin does (architecture.md,
// Plugins).
//
// `audio_api` reads as the pointer the docs name audio's functions by, `audio_api->sound_play`: each source file gets
// the registered audio when it first calls it and keeps it, so a wrapper composed after the builtins is the one its
// calls go through. Without audio registered it ends the process with a fatal log, since what reaches it does not work
// without it. audio's own sources call its functions directly, but for its loaders, which reach it here so that an
// audio a game replaced is the one whose creates they call; and a test names its own `audio_api`, which the harness
// fills.

#ifndef COG_AUDIO_API_H
#define COG_AUDIO_API_H

#include "cog.h"
#include "core/api.h"

static const cog_audio_api *audio_api_kept;

// The audio this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_audio_api *audio_api_reach(void) {
    const cog_audio_api *api = __atomic_load_n(&audio_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_audio_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "cog requires " COG_AUDIO_API ", which is not registered: compose first, with "
                                     "cog_plugin_register_builtins()");
    __atomic_store_n(&audio_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define audio_api (audio_api_reach())

#endif
