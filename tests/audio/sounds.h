// What audio's tests share, through the apis alone: WAV files of 32-bit floats, which the mix gives back exactly, sounds
// created from them and decoded, and the engine run with one audio and no gfx.

#pragma once

#include "cog.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

// The rate of the WAV files, the mix's without a device, and the most frames of stereo one holds.
constexpr uint32_t rate = 48000, most_wav_frames = 2 * rate;

static unsigned char wav[44 + most_wav_frames * 2 * sizeof(float)];

static inline void put_u16(unsigned char *at, uint16_t value) {
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
}

static inline void put_u32(unsigned char *at, uint32_t value) {
    put_u16(at, (uint16_t)value);
    put_u16(at + 2, (uint16_t)(value >> 16));
}

// The test waveform's sample: each its own value, from -0.5 to 0.5, so the mix gives it back exactly.
static inline float waveform_at(uint32_t sample) {
    return (float)((sample * 37 + sample % 2 * 11) % 200) / 200 - 0.5f;
}

// A WAV file at sample_rate of frames of channels from samples, interleaved, in wav until the next.
static inline cog_bytes wav_at(const float *samples, uint32_t frames, uint32_t channels, uint32_t sample_rate) {
    uint32_t size = frames * channels * sizeof(float);
    memcpy(wav, "RIFF", 4);
    put_u32(wav + 4, 36 + size);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put_u32(wav + 16, 16);
    put_u16(wav + 20, 3); // IEEE float
    put_u16(wav + 22, (uint16_t)channels);
    put_u32(wav + 24, sample_rate);
    put_u32(wav + 28, sample_rate * channels * sizeof(float));
    put_u16(wav + 32, (uint16_t)(channels * sizeof(float)));
    put_u16(wav + 34, 32);
    memcpy(wav + 36, "data", 4);
    put_u32(wav + 40, size);
    memcpy(wav + 44, samples, size);
    return (cog_bytes){wav, 44 + size};
}

// A WAV file at rate, the mix's.
static inline cog_bytes wav_of(const float *samples, uint32_t frames, uint32_t channels) {
    return wav_at(samples, frames, channels, rate);
}

// Steps until sound is no longer pending, however long its decode takes, and gives its state.
static inline cog_resource_state settle(cog_sound sound) {
    while (audio_api->sound_get_state(sound) == COG_RESOURCE_PENDING) platform_api->test_step();
    return audio_api->sound_get_state(sound);
}

// A sound decoded from data, or streamed, settled.
static inline cog_sound created_from(cog_bytes data, bool stream) {
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), data, stream);
    settle(sound);
    return sound;
}

static inline cog_sound decoded_from(cog_bytes data) {
    return created_from(data, false);
}

static void (*checks)(void);

static inline int body_checking(void *) {
    checks();
    return 0;
}

// Composes core, platform and the audio constructor makes, without gfx, so that the engine opens no window and makes no
// GPU device, and runs check as the body by desc, each update calling update.
static inline void run_with_audio(cog_plugin_constructor constructor, const cog_test_desc *desc, cog_update_fn update,
                                  void (*check)(void)) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_plugin_register(COG_AUDIO_API, constructor);
    test_get_apis();
    checks = check;
    platform_api->on_update(update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(desc, body_checking, nullptr));
}
