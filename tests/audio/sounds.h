// What audio's tests share, through the apis alone: WAV files of 32-bit floats, which the mix gives back exactly, sounds
// created from them and decoded, and the engine run with one audio and no gfx.

#pragma once

#include "cog.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

// The rate of the WAV files, the mix's without a device, and the most samples one holds: 2 seconds of stereo.
constexpr uint32_t rate = 48000, most_wav_samples = 2 * rate * 2;

static unsigned char wav[44 + most_wav_samples * sizeof(float)];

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

// Writes to file the 44 bytes before the samples of a WAV, of encoding, 1 for integers or 3 for floats, of bits each.
static inline void write_wav_header(unsigned char *file, uint16_t encoding, uint16_t bits, uint32_t frames,
                                    uint32_t channels, uint32_t sample_rate) {
    const uint32_t frame_size = channels * bits / 8;
    memcpy(file, "RIFF", 4);
    put_u32(file + 4, 36 + frames * frame_size);
    memcpy(file + 8, "WAVEfmt ", 8);
    put_u32(file + 16, 16);
    put_u16(file + 20, encoding);
    put_u16(file + 22, (uint16_t)channels);
    put_u32(file + 24, sample_rate);
    put_u32(file + 28, sample_rate * frame_size);
    put_u16(file + 32, (uint16_t)frame_size);
    put_u16(file + 34, bits);
    memcpy(file + 36, "data", 4);
    put_u32(file + 40, frames * frame_size);
}

// A WAV file at sample_rate of frames of channels from samples, interleaved, in wav until the next.
static inline cog_bytes wav_at(const float *samples, uint32_t frames, uint32_t channels, uint32_t sample_rate) {
    const uint32_t size = frames * channels * sizeof(float);
    write_wav_header(wav, 3, 32, frames, channels, sample_rate);
    memcpy(wav + 44, samples, size);
    return (cog_bytes){wav, 44 + size};
}

// Writes to file a WAV of silent frames of 16-bit stereo at sample_rate, 44 bytes and 4 a frame.
static inline void write_silent_wav(unsigned char *file, uint32_t frames, uint32_t sample_rate) {
    write_wav_header(file, 1, 16, frames, 2, sample_rate);
    memset(file + 44, 0, (size_t)frames * 4);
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

// How far voice has played into its sound, in seconds.
static inline float get_place(cog_voice voice) {
    cog_voice_info info = {.place = -1}; // no voice's
    audio_api->voice_get_info(voice, &info);
    return info.place;
}

// A sound decoded from data, or streamed, not settled.
static inline cog_sound create_from(cog_bytes data, bool stream) {
    const cog_sound_desc desc = {.streaming = stream ? COG_SOUND_STREAM_ALWAYS : COG_SOUND_STREAM_NEVER};
    return audio_api->sound_create(core_api->new_resource_id(), data, &desc);
}

// create_from, settled.
static inline cog_sound created_from(cog_bytes data, bool stream) {
    cog_sound sound = create_from(data, stream);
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

// Composes core, platform and the audio register_audio registers, without gfx, so that the engine opens no window and
// makes no GPU device, and with no decoder but those registered already, and runs check as the body by desc, each update
// calling update.
static inline void run_with_no_decoder(void (*register_audio)(void), const cog_test_desc *desc, cog_update_fn update,
                                       void (*check)(void)) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    register_audio();
    test_get_apis();
    checks = check;
    platform_api->on_update(update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(desc, body_checking, nullptr));
}

// The same with cog's decoders, asked after those registered already.
static inline void run_with_audio(void (*register_audio)(void), const cog_test_desc *desc, cog_update_fn update,
                                  void (*check)(void)) {
    cog_decoder_register_builtins();
    run_with_no_decoder(register_audio, desc, update, check);
}
