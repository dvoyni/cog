// Audio's loaders, which create sounds from files, each reaching audio through the registry (api.md, audio;
// architecture.md, Plugins and Resources; base.h).
//
// They have a file of their own since it keeps the core registered as it registers them, which a game may wrap after:
// sound.c gets core later, so the samples a decoder allocates and sound.c frees go through one core.

#include "audio/api.h"
#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

// Sounds: a sound as the file's traits say, streamed when it is long without.
static void load_sound(void *, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool) {
    cog_sound_desc desc = {};
    if (audio_api->sound_read_traits(res, id, traits, &desc)) audio_api->sound_create(res, file, &desc);
}

void cog_audio_register_loaders(void) {
    static const char *const patterns[] = {"*.opus", "*.ogg", "*.mp3", "*.wav"};
    for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
        core_api->loader_register(patterns[i], COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_sound, nullptr);
}
