// audio's plugin constructor, the hooks of base's it fills, the api it registers and audio's loaders (architecture.md,
// Headless and Plugins; api.md, audio).

#include "audio/api.h"
#include "audio/builtin/audio.h"
#include "cog.h"
#include "platform/api.h"

#include <inttypes.h>

// ---- loaders, registered by the plugin constructor, each reaching audio through the registry, so an audio a game
// composed in cog's place is the one whose creates it calls

// Sounds: a sound, streamed when its file is larger than COG_SOUND_STREAM_SIZE.
static void load_sound(void *, cog_resource res, const char *, cog_bytes file, bool) {
    audio_api->sound_create(res, file, file.size > COG_SOUND_STREAM_SIZE);
}

static const char *const sound_patterns[] = {"*.ogg", "*.mp3", "*.wav"};

// ---- tests

// audio_api->test_render: the mix a test with no_audio renders, from cog_test_run's body.
static uint32_t test_render(float *samples, uint32_t frames) {
    static const char call[] = "audio_api->test_render";
    if (!platform_api->test_body_ok(call)) return 0;
    if (!cog_audio_is_without_device()) {
        core_api->fail_at_call(call, "valid only with cog_test_desc's no_audio");
        return 0;
    }
    if (!samples && frames) {
        core_api->fail_at_call(call, "samples is NULL with %" PRIu32 " frames", frames);
        return 0;
    }
    return cog_audio_render(samples, frames);
}

// ---- the api

static const cog_audio_api api = {
    .sound_create = audio_sound_create,
    .sound_get_duration = audio_sound_get_duration,
    .sound_get_state = audio_sound_get_state,
    .sound_get = audio_sound_get,
    .sound_destroy = audio_sound_destroy,
    .sound_play = audio_sound_play,
    .voice_create = audio_voice_create,
    .voice_play = audio_voice_play,
    .voice_destroy = audio_voice_destroy,
    .voice_stop = audio_voice_stop,
    .voice_set_volume = audio_voice_set_volume,
    .voice_set_pitch = audio_voice_set_pitch,
    .voice_set_pan = audio_voice_set_pan,
    .voice_set_position = audio_voice_set_position,
    .voice_set_paused = audio_voice_set_paused,
    .voice_is_playing = audio_voice_is_playing,
    .bus_create = audio_bus_create,
    .bus_destroy = audio_bus_destroy,
    .bus_set_volume = audio_bus_set_volume,
    .bus_set_paused = audio_bus_set_paused,
    .set_listener = audio_set_listener,
    .start = cog_audio_start,
    .stop = cog_audio_stop,
    .suspend = cog_audio_suspend,
    .resume = cog_audio_resume,
    .test_render = test_render,
};

void *cog_audio_builtin_plugin(const void *current, uint32_t *out_version) {
    (void)current; // cog's audio replaces whatever is there
    cog_audio_hooks = (cog_audio_base_hooks){
        .add_voice = cog_audio_mix_add,
        .make_bus = cog_audio_mix_bus_make,
        .move_bus = cog_audio_mix_bus_move,
        .pause_bus = cog_audio_mix_bus_pause,
        .unmake_bus = cog_audio_mix_bus_unmake,
        .end_voices_on = cog_audio_mix_end_voices_on,
#if defined(__wasm__)
        .decode_sound = cog_audio_web_decode_by_browser,
        .take_frames = cog_audio_web_frames_to_buffer,
        .free_buffer = cog_audio_web_free_buffer,
#endif
    };
    for (size_t i = 0; i < sizeof sound_patterns / sizeof *sound_patterns; i++)
        cog_plugin_register_loader(sound_patterns[i], true, load_sound, nullptr);
    *out_version = COG_AUDIO_API_VERSION;
    return (void *)&api;
}
