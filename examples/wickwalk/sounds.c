// Wickwalk's sounds: its effects, synthesised in code as WAV files of 16-bit mono samples and decoded up front, and its
// music, read from data.pack and streamed.

#include "game.h"

#include <math.h>

enum { SAMPLE_RATE = 48000 };

static const float TAU = 6.2831853f;

// A sound from frames samples, each sample(i) between -1 and 1, decoded once up front.
static cog_sound make_sound(uint32_t frames, float (*sample)(uint32_t i)) {
    struct wav {
        char riff[4]; uint32_t riff_size; char wave_fmt[8]; uint32_t fmt_size;
        uint16_t format, channels; uint32_t rate, byte_rate; uint16_t block_align, bits;
        char data[4]; uint32_t data_size; int16_t samples[];
    } *wav;
    uint32_t size = sizeof *wav + frames * 2;
    wav = core_api->alloc(size);
    *wav = (struct wav){{'R', 'I', 'F', 'F'}, size - 8, {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}, 16,
                        1, 1, SAMPLE_RATE, SAMPLE_RATE * 2, 2, 16, {'d', 'a', 't', 'a'}, frames * 2};   // PCM, mono
    for (uint32_t i = 0; i < frames; i++) wav->samples[i] = (int16_t)lrintf(32767 * cog_clamp(sample(i), -1, 1));
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){wav, size}, false);
    core_api->free(wav);   // copied
    return sound;
}

// Noise from -1 to 1, the same for the same i: an integer hash, so the sounds are the same on every run.
static float noise(uint32_t i) {
    i ^= i >> 16;
    i *= 0x7feb352d;
    i ^= i >> 15;
    i *= 0x846ca68b;
    i ^= i >> 16;
    return (float)i / 2147483648.0f - 1;
}

// A quarter-second thud, a tone falling from 220 to 70 Hz under a burst of noise, dying away.
enum { HIT_FRAMES = SAMPLE_RATE / 4 };
static float hit_sample(uint32_t i) {
    float t = (float)i / SAMPLE_RATE, left = 1 - (float)i / HIT_FRAMES;
    float phase = TAU * (220 * t - 300 * t * t);   // the frequency 220 - 600 t
    return (0.6f * sinf(phase) + 0.35f * noise(i) * expf(-30 * t)) * fminf(1, t / 0.002f) * left * left;
}

// A bright chime as a lantern catches: two bells a fifth apart ringing out over 0.6 seconds.
enum { LIGHT_FRAMES = SAMPLE_RATE * 6 / 10 };
static float light_sample(uint32_t i) {
    float t = (float)i / SAMPLE_RATE, left = 1 - (float)i / LIGHT_FRAMES;
    float bells = sinf(TAU * 1320 * t) + 0.6f * sinf(TAU * 1980 * t) + 0.2f * sinf(TAU * 2640 * t);
    return 0.25f * bells * fminf(1, t / 0.003f) * expf(-6 * t) * left;
}

// A yard cleared: a rising arpeggio of four notes, an eighth of a second apart, ringing on.
enum { CLEAR_FRAMES = SAMPLE_RATE };
static float clear_sample(uint32_t i) {
    static const float notes[] = {523.25f, 659.25f, 783.99f, 1046.5f};   // C, E, G, C
    float t = (float)i / SAMPLE_RATE, left = 1 - (float)i / CLEAR_FRAMES, s = 0;
    for (int n = 0; n < 4; n++) {
        float since = t - 0.125f * (float)n;
        if (since > 0) s += sinf(TAU * notes[n] * since) * fminf(1, since / 0.003f) * expf(-4 * since);
    }
    return 0.2f * s * left;
}

// A spark's crackle: soft hiss with sharp pops, half a second long, looped. Noise has no waveform for the loop to break,
// so it has no seam to hear.
enum { CRACKLE_FRAMES = SAMPLE_RATE / 2, POPS = 12 };
static float crackle_sample(uint32_t i) {
    float s = 0.08f * noise(i);
    // Pops at their own places through the loop, each a few milliseconds of louder noise.
    for (uint32_t p = 0; p < POPS; p++) {
        uint32_t at = (uint32_t)((noise(1000 + p) * 0.5f + 0.5f) * (CRACKLE_FRAMES - 400));
        if (i >= at && i < at + 400) s += 0.5f * noise(i * 7 + p) * (1 - (float)(i - at) / 400);
    }
    return s;
}

cog_sound sound_hit(void) {
    return make_sound(HIT_FRAMES, hit_sample);
}

cog_sound sound_light(void) {
    return make_sound(LIGHT_FRAMES, light_sample);
}

cog_sound sound_clear(void) {
    return make_sound(CLEAR_FRAMES, clear_sample);
}

cog_sound sound_crackle(void) {
    return make_sound(CRACKLE_FRAMES, crackle_sample);
}

// The music's loader: streams its file, small as it is, which the built-in loader would decode up front.
static void load_music(void *, cog_resource res, const char *, cog_bytes file, bool) {
    audio_api->sound_create(res, file, true);
}

cog_sound music_get(void) {
    cog_plugin_register_loader(MUSIC, true, load_music, nullptr);
    return audio_api->sound_get(MUSIC);
}
