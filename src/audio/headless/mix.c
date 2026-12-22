// Headless audio's mix: base's voices and buses with no samples and no output (architecture.md, Headless audio;
// headless.h).
//
// The main thread moves it on, from the loop's work queue: each frame whose loop time has passed a mix frame or more,
// the calls queued are applied, then every voice moves on by the mix frames passed, on which it ends where builtin's
// would. The mix frames are counted from the start, not added up frame by frame, so what is left of one is carried over
// and nothing drifts. While the app is suspended the loop's time stands still, so the voices hold and the calls wait, as
// builtin's do.

#include "audio/headless/headless.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

constexpr uint32_t mix_rate = 48000;

// How far below a whole mix frame the loop's time may fall and still reach it, so steps of 1/60 s are 800 mix frames
// each despite rounding.
constexpr double frame_tolerance = 1e-6;

static struct {
    cog_mutex lock;                 // guards queued_voices, which any thread hands the mix
    cog_audio_voice *queued_voices; // the last queued first
    // The main thread's.
    uint32_t generation;        // counts the starts and stops: a frame queued before the last does nothing
    double started_at;          // by platform_api->loop_time
    uint64_t moved_frame_count; // the mix frames moved on since
    cog_audio_voice *voices;    // started, or waiting for their sound
} mix;

void cog_audio_headless_add_voice(cog_audio_voice *voice) {
    core_api->mutex_lock(&mix.lock);
    voice->next = mix.queued_voices;
    mix.queued_voices = voice;
    core_api->mutex_unlock(&mix.lock);
}

// Moves the voices queued to the mix's, each finding its bus: one destroyed by then ends it.
static void take_queued(void) {
    core_api->mutex_lock(&mix.lock);
    cog_audio_voice *queued = mix.queued_voices;
    mix.queued_voices = nullptr;
    core_api->mutex_unlock(&mix.lock);
    while (queued) {
        cog_audio_voice *next = queued->next;
        queued->bus = cog_audio_bus_of(queued->bus_handle);
        queued->gone |= !queued->bus;
        queued->next = mix.voices;
        mix.voices = queued;
        queued = next;
    }
}

// A voice's run and a bus need no node: each is its own, which tells base it is made.
static bool start_run(cog_audio_voice *voice) {
    voice->playing = voice;
    return true;
}

static void release_run(cog_audio_voice *) {}

static const cog_audio_runs runs = {start_run, release_run};

void cog_audio_headless_make_bus(cog_audio_bus *bus) {
    bus->node = bus;
}

void cog_audio_headless_unmake_bus(cog_audio_bus *bus) {
    bus->node = nullptr;
}

void cog_audio_headless_end_voices_on(const cog_audio_bus *bus) {
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->gone |= voice->bus == bus;
}

static bool is_ending_before_move(cog_audio_voice *voice) {
    return cog_audio_voice_ends_before_render(voice, &runs);
}

static bool has_ended(cog_audio_voice *voice) {
    return voice->ended || voice->gone;
}

static void end_where(bool (*ends)(cog_audio_voice *voice)) {
    cog_audio_voices_end_where(&mix.voices, ends, &runs);
}

// Moves the voices on by frames: those queued joined, the buses' and the voices' calls applied, the voices brought up to
// date, those playing moved on, and the runs stopped or played to their end ended.
static void move_voices(uint64_t frames) {
    take_queued();
    cog_audio_buses_apply(mix_rate);
    cog_audio_voices_apply(mix_rate);
    end_where(is_ending_before_move);
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next)
        if (voice->playing && !cog_audio_bus_paused(voice->bus)) cog_audio_voice_advance(voice, frames, mix_rate);
    end_where(has_ended);
}

// The frame's work, queued anew each frame until the mix stops or starts again.
static void run_frame(void *data) {
    uint32_t generation = *(const uint32_t *)data;
    if (generation != mix.generation) return;
    platform_api->loop_queue(run_frame, &generation, sizeof generation);
    double passed = (platform_api->loop_time() - mix.started_at) * mix_rate;
    uint64_t due_frame_count = (uint64_t)(passed + frame_tolerance);
    if (due_frame_count <= mix.moved_frame_count) return;
    move_voices(due_frame_count - mix.moved_frame_count);
    mix.moved_frame_count = due_frame_count;
}

void cog_audio_headless_start(bool) {
    mix.generation++;
    mix.started_at = platform_api->loop_time();
    mix.moved_frame_count = 0;
    platform_api->loop_queue(run_frame, &mix.generation, sizeof mix.generation);
}

void cog_audio_headless_stop(void) {
    mix.generation++;
    take_queued();
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->gone = true;
    end_where(has_ended);
    cog_audio_buses_stop();
}
