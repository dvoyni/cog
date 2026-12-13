// Voices: a sound played from any thread, its voice's handle returned at once and the voice queued to the mix, which
// ends it, its handle going stale (api.md, audio; architecture.md, Audio, Resources and Errors; audio.h). The voice
// desc's fields come with #1543.

#include "audio/audio.h"
#include "core/core.h"
#include "cog.h"

// Voices end by themselves, so a stale one is no mistake.
static cog_handles voices = {.name = "voice", .silent = true};

cog_voice cog_sound_play(cog_sound sound, const cog_voice_desc *) {
    if (!sound.id) return (cog_voice){};
    cog_resource_state state;
    cog_audio_sound *taken = cog_audio_sound_take(sound.id, __func__, &state);
    if (state == COG_RESOURCE_FAILED) return (cog_voice){};
    cog_audio_voice *voice = cog_alloc(sizeof *voice);
    *voice = (cog_audio_voice){.sound_handle = sound.id, .sound = taken};
    uint64_t handle = voice->handle = cog_handle_make(&voices, voice);
    cog_audio_mix_add(voice);
    return (cog_voice){handle};
}

bool cog_voice_is_playing(cog_voice voice) {
    return cog_handle_get(&voices, voice.id, __func__, nullptr);
}

void cog_audio_voice_end(cog_audio_voice *voice) {
    cog_handle_retire(&voices, voice->handle, nullptr);
    if (voice->sound) cog_audio_sound_drop(voice->sound);
    cog_free(voice);
}
