// Decoded sounds on the web: each cog.js's AudioBuffer, which every voice of the sound plays: the one the browser decoded
// its file into, at the mix's rate, with no copy in the game's memory, or for a file a decoder of the game's own read,
// one cog.js makes of its samples (architecture.md, Audio and Decoders; audio.h).

#include "audio/builtin/audio.h"

// cog.js's AudioBuffers of sounds, by the number each keep or make gives, from 1.

// Keeps the AudioBuffer of a sound the browser decoded, by its cog_decoded_sound's browser_sound.
[[clang::import_module("cog"), clang::import_name("audio_buffer_keep")]] uint32_t
cog_web_audio_buffer_keep(uint32_t browser_sound);

// An AudioBuffer of frame_count frames, more than 0, of channels at sample_rate, from frames, interleaved.
[[clang::import_module("cog"), clang::import_name("audio_buffer_make")]] uint32_t
cog_web_audio_buffer_make(const float *frames, uint32_t frame_count, uint32_t channels, uint32_t sample_rate);

// Lets the buffer go.
[[clang::import_module("cog"), clang::import_name("audio_buffer_unmake")]] void
cog_web_audio_buffer_unmake(uint32_t buffer);

[[clang::import_module("cog"), clang::import_name("audio_buffer_count")]] uint32_t cog_web_audio_buffer_count(void);

void cog_audio_web_take_samples(cog_audio_sound *sound, const cog_decoded_sound *decoded) {
    if (decoded->browser_sound) sound->buffer = cog_web_audio_buffer_keep(decoded->browser_sound);
    else if (decoded->frame_count)
        sound->buffer = cog_web_audio_buffer_make(decoded->samples, (uint32_t)decoded->frame_count, decoded->channels,
                                                  decoded->sample_rate);
}

void cog_audio_web_free_buffer(cog_audio_sound *sound) {
    if (sound->buffer) cog_web_audio_buffer_unmake(sound->buffer);
}

uint32_t cog_audio_web_sound_buffer_count(void) {
    return cog_web_audio_buffer_count();
}
