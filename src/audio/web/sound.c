// Decoded sounds on the web: decoded by the browser's decodeAudioData, off the main thread, into cog.js's AudioBuffer
// at the mix's rate, which every voice of the sound plays; a file the browser refuses, or one of more than 2 channels,
// is decoded by cog's own decoders, which mix it down to 2 as natively, and cog.js takes their frames (architecture.md,
// Audio and External libraries; audio.h).

#include "audio/audio.h"

// The rate the browser decodes at: the mix's, its AudioContext's or offline.
constexpr uint32_t decode_rate = 48000;

// cog.js's AudioBuffers of sounds, by the number each decode or make gives, from 1.

// Starts the browser decoding a copy of the size bytes at file into an AudioBuffer at sample_rate, and gives its
// number: 0 in a browser without WebAudio.
[[clang::import_module("cog"), clang::import_name("audio_decode")]] uint32_t
cog_web_audio_decode(const void *file, size_t size, uint32_t sample_rate);

// How far the browser's decode into buffer has got: 0 while it decodes, 1 once it has, its frames and their channels
// written to frame_count and channels, and -1 once it has left the file to cog's decoders, buffer let go.
[[clang::import_module("cog"), clang::import_name("audio_decoded")]] int32_t
cog_web_audio_decoded(uint32_t buffer, uint32_t *frame_count, uint32_t *channels);

// An AudioBuffer of frame_count frames, more than 0, of channels at sample_rate, from frames, interleaved.
[[clang::import_module("cog"), clang::import_name("audio_buffer_make")]] uint32_t
cog_web_audio_buffer_make(const float *frames, uint32_t frame_count, uint32_t channels, uint32_t sample_rate);

// Lets the buffer go, or its decode, whose end then keeps nothing.
[[clang::import_module("cog"), clang::import_name("audio_buffer_unmake")]] void
cog_web_audio_buffer_unmake(uint32_t buffer);

[[clang::import_module("cog"), clang::import_name("audio_buffer_count")]] uint32_t cog_web_audio_buffer_count(void);

bool cog_audio_web_decode_by_browser(cog_audio_sound *sound) {
    if (!sound->buffer) {
        sound->buffer = cog_web_audio_decode(sound->file, sound->file_size, decode_rate);
        return !sound->buffer;
    }
    uint32_t frame_count, channels;
    int32_t decoded = cog_web_audio_decoded(sound->buffer, &frame_count, &channels);
    if (!decoded) return false;
    if (decoded < 0) {
        sound->buffer = 0;
        return true;
    }
    sound->frame_count = frame_count;
    sound->channels = channels;
    sound->sample_rate = decode_rate;
    return true;
}

void cog_audio_web_frames_to_buffer(cog_audio_sound *sound) {
    if (sound->frame_count)
        sound->buffer = cog_web_audio_buffer_make(sound->frames, (uint32_t)sound->frame_count, sound->channels,
                                                  sound->sample_rate);
    cog_free(sound->frames);
    sound->frames = nullptr;
}

void cog_audio_web_free_buffer(cog_audio_sound *sound) {
    if (sound->buffer) cog_web_audio_buffer_unmake(sound->buffer);
}

uint32_t cog_audio_web_sound_buffer_count(void) {
    return cog_web_audio_buffer_count();
}
