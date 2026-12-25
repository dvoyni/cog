// Audio's loaders, which create sounds from files, each reaching audio through the registry (api.md, audio;
// architecture.md, Plugins and Resources; base.h).
//
// They have a file of their own since it keeps the core registered as it registers them, which a game may wrap after:
// sound.c gets core later, so the samples a decoder allocates and sound.c frees go through one core.

#include "audio/api.h"
#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

// Whether the sound in file is longer than COG_SOUND_STREAM_SECONDS, or may be, its decoder still working, since a
// loader does not wait for it. One that does not open is not, and its create fails with the reason.
static bool is_long(cog_bytes file) {
    cog_sound_stream stream = {};
    cog_decoder_answer answer = cog_decoder_open_sound(file, &stream);
    bool is_long = answer == COG_DECODER_WORKING ||
                   (answer == COG_DECODER_DONE &&
                    (double)stream.frame_count > (double)COG_SOUND_STREAM_SECONDS * stream.sample_rate);
    cog_decoder_close_stream(&stream);
    return is_long;
}

// Sounds: a sound, streamed when it is long.
static void load_sound(void *, cog_resource res, const char *, cog_bytes file, bool) {
    audio_api->sound_create(res, file, is_long(file));
}

void cog_audio_register_loaders(void) {
    static const char *const patterns[] = {"*.opus", "*.ogg", "*.mp3", "*.wav"};
    for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
        core_api->loader_register(patterns[i], true, load_sound, nullptr);
}
