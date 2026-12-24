// A decoder of sounds of the tests' own, as a game registers one, whose opens and reads are still working until the test
// lets them go on: a stereo sound of the test waveform at the mix's rate, whatever follows the first letter of its file,
// which it knows it by.

#pragma once

#include "sounds.h"

#include <stdio.h>

static struct {
    char letter; // its files' first
    uint32_t sample_rate;
    uint64_t told, given;   // the frames its opens tell, and those its reads give before they end
    bool breaks, sticks; // its reads end broken; its rewinds fail
    // Atomic, since jobs decode.
    bool opens_let;        // else its opens are still working
    uint64_t frames_let;   // of all a stream has given, its rewound rounds counted on, before its reads are still working
    int opened, closed;    // the states begun, and let go of
    int broken;            // the reads that broke
} gated = {.letter = 'G', .sample_rate = rate, .opens_let = true, .frames_let = UINT64_MAX};

typedef struct gated_state {
    uint64_t place, count; // the next frame it gives, and those it has given
} gated_state;

static const char gated_file[] = "G";

static cog_decoder_answer open_gated(void *, cog_bytes file, cog_sound_stream *stream) {
    if (*(const char *)file.ptr != gated.letter) return COG_DECODER_NOT_MINE;
    if (!stream->state) {
        stream->state = core_api->alloc(sizeof(gated_state));
        *(gated_state *)stream->state = (gated_state){};
        __atomic_add_fetch(&gated.opened, 1, __ATOMIC_ACQ_REL);
    }
    if (!__atomic_load_n(&gated.opens_let, __ATOMIC_ACQUIRE)) return COG_DECODER_WORKING;
    stream->channels = 2;
    stream->sample_rate = gated.sample_rate;
    if (!stream->frame_count) stream->frame_count = gated.told;
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_gated(void *, cog_sound_stream *stream, float *out, uint32_t frames,
                                     uint32_t *out_frames) {
    gated_state *state = stream->state;
    const uint64_t left = gated.given - state->place;
    const uint64_t let = __atomic_load_n(&gated.frames_let, __ATOMIC_ACQUIRE) - state->count;
    if (left && !let) return COG_DECODER_WORKING;
    if (frames > left) frames = (uint32_t)left;
    if (frames > let) frames = (uint32_t)let;
    for (uint32_t i = 0; i < frames * 2; i++) out[i] = waveform_at((uint32_t)state->place * 2 + i);
    state->place += frames;
    state->count += frames;
    *out_frames = frames;
    if (!gated.breaks || state->place < gated.given) return COG_DECODER_DONE;
    // Counted, so that the log's limiter takes none for another's repeat.
    const int time = __atomic_add_fetch(&gated.broken, 1, __ATOMIC_ACQ_REL);
    snprintf(stream->why, sizeof stream->why, "broken by the test, time %d", time);
    return COG_DECODER_BROKEN;
}

static bool rewind_gated(void *, cog_sound_stream *stream) {
    ((gated_state *)stream->state)->place = 0;
    return !gated.sticks;
}

static void close_gated(void *, cog_sound_stream *stream) {
    core_api->free(stream->state);
    __atomic_add_fetch(&gated.closed, 1, __ATOMIC_ACQ_REL);
}

// Registers it, for sounds that tell frames and give as many.
static inline void register_gated(uint64_t frames) {
    gated.told = gated.given = frames;
    cog_decoder_register_sound(&(cog_sound_decoder){
        .name = "GATED", .open = open_gated, .read = read_gated, .rewind = rewind_gated, .close = close_gated});
}

static inline void let_gated_read(uint64_t frames) {
    __atomic_store_n(&gated.frames_let, frames, __ATOMIC_RELEASE);
}

// Steps until all it opened is closed: a job lets go of what it reads, or of a stream it was filling, once it runs.
static inline void wait_for_gated_closed(void) {
    while (__atomic_load_n(&gated.closed, __ATOMIC_ACQUIRE) < __atomic_load_n(&gated.opened, __ATOMIC_ACQUIRE))
        CHECK(platform_api->test_step());
}

static inline void let_gated_open(bool let) {
    __atomic_store_n(&gated.opens_let, let, __ATOMIC_RELEASE);
}

// Steps until it has begun count states.
static inline void wait_for_gated_opened(int count) {
    while (__atomic_load_n(&gated.opened, __ATOMIC_ACQUIRE) < count) CHECK(platform_api->test_step());
}

// A sound of its file, not settled.
static inline cog_sound create_gated(bool stream) {
    return audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){gated_file, 1}, stream);
}
