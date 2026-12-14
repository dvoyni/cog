// What audio's tests share: WAV files of 32-bit floats, which the mix gives back exactly; and on macOS and the web,
// where cog_test_run runs, the engine run offscreen without an audio device and on a fake surface, making no GPU
// device, sounds created and decoded and looked into, the mix rendered and compared, a sine's frequency read from it,
// and the skips of what the web's mix has not got.

#pragma once

#include "audio/audio.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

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

// Skips a test on the web, saying why: what its mix does not do yet, or has not got.
#if defined(__wasm__)
#define SKIP_ON_WEB(why) SKIP("%s", why)
#else
#define SKIP_ON_WEB(why) ((void)0)
#endif

static const char web_has_no_outputs[] = "the web plays on WebAudio's context, with no outputs of cog's to follow";
static const char web_pans_later[] = "the web pans its voices through side gains with #1634";
static const char web_streams_later[] = "the web plays streamed sounds through an AudioWorklet with #1636";
static const char web_suspends_later[] = "the web's mix holds while suspended with #1629";

#if TARGET_OS_OSX || defined(__wasm__)

static inline cog_gfx_texture acquire_none(void) {
    return (cog_gfx_texture){};
}

static void (*checks)(void);

static inline int body_checking(void *) {
    checks();
    return 0;
}

// Runs check as the body, offscreen without an audio device, rendering nothing, each update calling update.
static inline void run_without_device(cog_update_fn update, void (*check)(void)) {
    checks = check;
    cog_hooks.acquire = acquire_none;
    cog_on_update(update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_checking, nullptr));
}

// Steps until sound is no longer pending, however long its decode takes, and gives its state.
static inline cog_resource_state settle(cog_sound sound) {
    while (cog_sound_get_state(sound) == COG_RESOURCE_PENDING) cog_test_step();
    return cog_sound_get_state(sound);
}

// Steps until the id is no longer pending, however long its loader's work takes, and gives its state. An id's sound
// reads READY before the id does, which waits for its loader to return.
static inline cog_resource_state settle_id(const char *id) {
    while (cog_get_resource_state(id) == COG_RESOURCE_PENDING) cog_test_step();
    return cog_get_resource_state(id);
}

// The errors logged since hear_errors, which writes each message's line as the console does and counts the errors.
// The thread that settles a failure logs it after its state reads FAILED, so a test waits for it with
// wait_for_errors, rather than look for its line right after a settle.
static uint32_t errors_logged;

static inline void count_errors(void *, cog_log_level level, const char *message) {
    static const char *const names[] = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"};
    char line[1024];
    int length = snprintf(line, sizeof line, "%s: %s\n", names[level], message);
    fwrite(line, 1, length < (int)sizeof line ? (size_t)length : sizeof line - 1, stderr);
    if (level >= COG_LOG_ERROR) __atomic_add_fetch(&errors_logged, 1, __ATOMIC_RELEASE);
}

static inline void hear_errors(void) {
    cog_on_log(count_errors, nullptr);
}

// Steps until count errors have been logged since hear_errors, however long the threads logging them take.
static inline void wait_for_errors(uint32_t count) {
    while (__atomic_load_n(&errors_logged, __ATOMIC_ACQUIRE) < count) cog_test_step();
}

// A sound decoded from data, or streamed, settled.
static inline cog_sound created_from(cog_bytes data, bool stream) {
    cog_sound sound = cog_sound_create(cog_new_resource_id(), data, stream);
    settle(sound);
    return sound;
}

static inline cog_sound decoded_from(cog_bytes data) {
    return created_from(data, false);
}

constexpr uint32_t most_frames = rate + 2048;
static float rendered[most_frames * 2];

// Renders frames into rendered, which must all be written.
static inline void render(uint32_t frames) {
    memset(rendered, 0xff, (size_t)frames * 2 * sizeof *rendered);
    CHECK_EQ_UINT(frames, cog_test_audio_render(rendered, frames));
}

// The first index of count samples rendered from at that is not silent, or count.
static inline uint32_t first_sound(uint32_t at, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (rendered[at + i] != 0) return i;
    return count;
}

// The frequency of the fixtures' sine: fixtures/sine.ogg and fixtures/sine.mp3 hold a second of it at 44.1 kHz.
constexpr double sine_hz = 440;

// A WAV file of a second of the sine, mono at 44.1 kHz, at half volume.
constexpr uint32_t mono_wav_rate = 44100;
static float mono_sine[mono_wav_rate];

static inline cog_bytes mono_sine_wav(void) {
    constexpr double pi = 3.14159265358979323846;
    for (uint32_t i = 0; i < mono_wav_rate; i++) mono_sine[i] = 0.5f * (float)sin(2 * pi * sine_hz * i / mono_wav_rate);
    return wav_at(mono_sine, mono_wav_rate, 1, mono_wav_rate);
}

// The frequency of the sine rendered in side's channel from frame `from` to frame `to`, from its rising zero
// crossings, each placed between its two frames.
static inline double frequency_of(uint32_t side, uint32_t from, uint32_t to) {
    double first = -1, last = -1;
    uint32_t crossings = 0;
    for (uint32_t i = from; i + 1 < to; i++) {
        float a = rendered[i * 2 + side], b = rendered[(i + 1) * 2 + side];
        if (a >= 0 || b < 0) continue;
        double at = i + a / (a - b);
        if (first < 0) first = at;
        last = at;
        crossings++;
    }
    return crossings > 1 ? (crossings - 1) * (double)rate / (last - first) : 0;
}

// The sound handle holds, as audio's private header has it, its reference given back: it stays while the test holds
// the sound's handle.
static inline const cog_audio_sound *sound_of(cog_sound sound) {
    cog_resource_state state;
    cog_audio_sound *s = cog_audio_sound_take(sound.id, nullptr, &state);
    if (s) cog_audio_sound_drop(s);
    return s;
}

#endif
