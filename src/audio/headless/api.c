// Headless audio's register function, the hooks of base's it fills, and the api and the lifetime it registers:
// builtin's sounds, voices and buses, playing nothing (architecture.md, Headless audio and Plugins; api.md, audio;
// headless.h).

#include "audio/headless/headless.h"
#include "cog.h"
#include "core/api.h"

// ---- hooks: a sound is read for its length, state and failure, and what its voices would play is freed

static void free_frames(cog_audio_sound *sound) {
    core_api->free(sound->frames);
    sound->frames = nullptr;
}

static void free_file(cog_audio_sound *sound) {
    core_api->free(sound->file);
    sound->file = nullptr;
}

// A bus has no node to move or stop: its voices look for its pause, and its parents', as they move on.
static void ignore_bus(cog_audio_bus *) {}

// ---- the api

static bool has_output(void) {
    return false;
}

static uint32_t test_render(float *, uint32_t) {
    core_api->fail_at_call("audio_api->test_render", "headless audio mixes nothing");
    return 0;
}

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
    .test_render = test_render,
    .get_voices = audio_get_voices,
    .voice_get_info = audio_voice_get_info,
    .has_output = has_output,
};

// cog's headless audio, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    // The registered decoders decode every sound, on the web too.
    cog_audio_hooks = (cog_audio_base_hooks){
        .add_voice = cog_audio_headless_add_voice,
        .make_bus = cog_audio_headless_make_bus,
        .move_bus = ignore_bus,
        .pause_bus = ignore_bus,
        .unmake_bus = cog_audio_headless_unmake_bus,
        .end_voices_on = cog_audio_headless_end_voices_on,
        .take_frames = free_frames,
        .take_file = free_file,
    };
    *out_version = COG_AUDIO_API_VERSION;
    return (void *)&api;
}

// ---- the lifetime

static void start(void *) {
    cog_audio_headless_start();
}

static void run_frame(void *) {
    cog_audio_headless_run_frame();
}

static void stop(void *) {
    cog_audio_headless_stop();
}

// Nothing at a suspend or a resume: the loop's time stands still while the app is suspended, and the voices with it.
static const cog_plugin_lifetime lifetime = {.init = start, .frame = run_frame, .shutdown = stop};

void cog_audio_headless_register(void) {
    cog_api_register(COG_AUDIO_API, construct_api, nullptr);
    cog_plugin_register_lifetime(&lifetime, nullptr);
    cog_audio_register_loaders();
}
