// The mix on the web: WebAudio's, on one AudioContext, which cog.js opens once the first voice is played, starts at the
// first input under the browser's autoplay rule, and suspends with the app, as in a hidden tab, driven from the main
// thread, which applies audio's queued calls each frame from the loop's work queue (architecture.md, Audio and
// Threads on web; audio.h). Without a device, as a test with no_audio asks, cog.js renders it offline instead, one
// OfflineAudioContext per cog_audio_render, which applies the calls first, as natively, and ends the voices that ended
// in its frames (architecture.md, Testing). The master bus is a gain node into the context's output, and every other
// bus a gain node into its parent's; a voice of a decoded sound is a buffer source of its frames into a gain node, then
// a channel splitter with a gain node per side and a merger, into its bus's, and a voice of a streamed sound an
// AudioWorkletNode fed from here into the same: no panner nodes, since cog computes each voice's side gains itself, as
// natively (cog_audio_voice_side_gains), and sets only their results.
//
// WebAudio renders, so nothing renders here: the calls' bookkeeping is native's (voice.c, bus.c), and after it is
// applied each frame, what it changed is handed to cog.js's nodes: each new fade as a linear ramp of a gain, a pitch as
// a playback rate, side gains as they change, a spatial voice's with the listener applied, and a pause, a voice's own
// or a bus's above it, as a hold, which keeps a gain where it is with the rest of its fade, and a voice's place, since
// a buffer source cannot pause: it stops, and a new one starts where it stopped. A stopping voice's source stops as its
// fade to silence ends. A voice whose source has ended, played to its end or stopped, ends at the next frame, or
// offline as the render that played its last frame returns, its handle going stale.
//
// A streamed voice's stream decodes on the main thread as its frames are needed (stream.c), and cog resamples them to
// the context's rate at the voice's pitch, as natively, and hands them to its node: live, each frame, keeping about
// half a second queued in its worklet; offline, exactly the frames each render plays, so what a test renders never
// depends on the browser's pace. A pitch changed live applies at once to the frames queued, which the worklet plays at
// the new pitch over the one they were resampled at. A held voice is fed nothing, its worklet holding what it was fed,
// and its node ends once its worklet has played the last frame of a sound that does not loop.

#include "audio/audio.h"
#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <string.h>

// cog.js's nodes, by the number each make gives, from 1.

// Opens the AudioContext, and gives its sample rate: 0 in a browser without WebAudio, whose nodes then do nothing and
// whose voices end at once.
[[clang::import_module("cog"), clang::import_name("audio_open")]] double cog_web_audio_open(void);

// Starts the mix offline, rendered only by audio_render, and gives its sample rate: 48 kHz.
[[clang::import_module("cog"), clang::import_name("audio_open_offline")]] double cog_web_audio_open_offline(void);

// Renders the next frames of the offline mix into samples, interleaved stereo, frames more than 0: the game waits for
// the browser through JSPI.
[[clang::import_module("cog"), clang::import_name("audio_render")]] void cog_web_audio_render(float *samples,
                                                                                               uint32_t frames);

// Closes the AudioContext, or the offline mix, its nodes gone.
[[clang::import_module("cog"), clang::import_name("audio_close")]] void cog_web_audio_close(void);

// Suspends the AudioContext with the app, or resumes it with the app, unless it still waits for the first input giving
// user activation, which the browser's autoplay rule asks before it starts.
[[clang::import_module("cog"), clang::import_name("audio_suspend")]] void cog_web_audio_suspend(void);
[[clang::import_module("cog"), clang::import_name("audio_resume")]] void cog_web_audio_resume(void);

// The mix's time, in seconds: the AudioContext's, or the frames rendered offline.
[[clang::import_module("cog"), clang::import_name("audio_time")]] double cog_web_audio_time(void);

// A bus's gain node at volume, connected to parent's, or to the context's output for 0.
[[clang::import_module("cog"), clang::import_name("audio_bus_make")]] uint32_t
cog_web_audio_bus_make(uint32_t parent, float volume);

// Connects the bus's node to parent's instead.
[[clang::import_module("cog"), clang::import_name("audio_bus_move")]] void
cog_web_audio_bus_move(uint32_t bus, uint32_t parent);

// A voice of frame_count frames of channels at sample_rate from frames, interleaved, playing into bus's node from its
// first frame at volume and rate, with left_gain and right_gain its side gains, looping where loop holds, held from the
// start where held does. Its sound is mixed to mono before its side gains where mixed_to_mono holds, as a spatial
// voice's.
[[clang::import_module("cog"), clang::import_name("audio_voice_make")]] uint32_t
cog_web_audio_voice_make(uint32_t bus, const float *frames, uint32_t frame_count, uint32_t channels,
                         uint32_t sample_rate, float volume, float rate, float left_gain, float right_gain,
                         bool mixed_to_mono, bool loop, bool held);

// Sets the voice's side gains from now on.
[[clang::import_module("cog"), clang::import_name("audio_voice_set_side_gains")]] void
cog_web_audio_voice_set_side_gains(uint32_t voice, float left_gain, float right_gain);

// Sets the voice's playback rate from now on.
[[clang::import_module("cog"), clang::import_name("audio_voice_set_rate")]] void
cog_web_audio_voice_set_rate(uint32_t voice, float rate);

// Stops the voice's source as its fade, to silence, ends.
[[clang::import_module("cog"), clang::import_name("audio_voice_stop")]] void cog_web_audio_voice_stop(uint32_t voice);

// Whether the voice's source has ended: played to its end, or stopped.
[[clang::import_module("cog"), clang::import_name("audio_voice_ended")]] bool cog_web_audio_voice_ended(uint32_t voice);

// Fades the bus's or voice's gain from where it is to volume, linearly over the mix's frames; at once for 0.
[[clang::import_module("cog"), clang::import_name("audio_node_fade")]] void
cog_web_audio_node_fade(uint32_t node, float volume, double frames);

// Holds the bus or voice where it is, with the rest of its fade, or lets it go on.
[[clang::import_module("cog"), clang::import_name("audio_node_hold")]] void
cog_web_audio_node_hold(uint32_t node, bool held);

// A voice of a streamed sound of channels, playing into bus's node at volume and pitch as it is fed, with left_gain and
// right_gain its side gains, mixed to mono before them where mixed_to_mono holds, held from the start where held holds.
// cog_web_audio_voice_set_rate sets its pitch, and cog_web_audio_voice_set_side_gains its side gains.
[[clang::import_module("cog"), clang::import_name("audio_stream_make")]] uint32_t
cog_web_audio_stream_make(uint32_t bus, uint32_t channels, float volume, float pitch, float left_gain, float right_gain,
                          bool mixed_to_mono, bool held);

// Feeds the streamed voice frames from samples, interleaved at the context's rate, resampled at pitch: the last of
// its sound where last holds, after which, live, it ends once its worklet has played them.
[[clang::import_module("cog"), clang::import_name("audio_stream_feed")]] void
cog_web_audio_stream_feed(uint32_t voice, const float *samples, uint32_t frames, float pitch, bool last);

// The frames fed to the streamed voice, live, that its worklet has not played yet.
[[clang::import_module("cog"), clang::import_name("audio_stream_queued")]] uint32_t
cog_web_audio_stream_queued(uint32_t voice);

// Disconnects the bus or voice and lets its node go.
[[clang::import_module("cog"), clang::import_name("audio_node_unmake")]] void cog_web_audio_node_unmake(uint32_t node);

// A bus in the mix, its node.
typedef struct mixed_bus {
    cog_audio_bus *bus;
    uint32_t node;
    uint32_t fades_begun; // of the bus's fade, handed to its node
    bool held;            // by its own pause or a bus's above it
    struct mixed_bus *next;
} mixed_bus;

// A voice in the mix, its node.
typedef struct mixed_voice {
    uint32_t node;
    uint32_t fades_begun; // of the voice's fade, handed to its node
    float pitch;
    float side_gains[2]; // left then right, handed to its node
    bool held;           // by its own pause or a bus's above it
    bool stopping;       // its stop handed to its node
    bool fed_all;        // a streamed voice's last frame handed to its node
} mixed_voice;

static struct {
    bool started;        // from cog_audio_start with a device to cog_audio_stop
    bool offline;        // from cog_audio_start without one to cog_audio_stop
    uint32_t generation; // of the start whose frames are queued
    double rate;         // the context's, once open
    bool open;
    bool suspended; // with the app: offline, the mix renders silence, nothing moved on
    cog_audio_voice *queued; // the last queued first
    cog_audio_voice *voices; // started, or waiting for their sound
    mixed_bus *buses;           // made
    float *feed_samples;        // a streamed voice's frames being fed, room for feed_capacity samples
    size_t feed_capacity;
} mix;

// Moves the voices queued to the mix's, each finding its bus: one destroyed by then ends it.
static void take_queued(void) {
    while (mix.queued) {
        cog_audio_voice *voice = mix.queued;
        mix.queued = voice->next;
        voice->bus = cog_audio_bus_of(voice->bus_handle);
        voice->ended |= !voice->bus;
        voice->next = mix.voices;
        mix.voices = voice;
    }
}

static uint32_t node_of(const cog_audio_bus *bus) {
    return bus ? ((const mixed_bus *)bus->node)->node : 0;
}

static bool held(const cog_audio_voice *voice) {
    return voice->paused || cog_audio_bus_paused(voice->bus);
}

// Starts voice in its bus's node, a decoded sound's source or a streamed sound's worklet, fed from its stream: false
// for a sound of no frames, which cannot play.
static bool start(cog_audio_voice *voice) {
    const cog_audio_sound *sound = voice->sound;
    if (!sound->frame_count) return false;
    mixed_voice *mixed = cog_alloc(sizeof *mixed);
    *mixed = (mixed_voice){.pitch = voice->pitch, .held = held(voice)};
    cog_audio_voice_side_gains(voice, mixed->side_gains);
    if (sound->streamed) {
        voice->stream = cog_audio_stream_create(voice->sound, voice->loop, true);
        mixed->node = cog_web_audio_stream_make(node_of(voice->bus), sound->channels, voice->fade.gain, voice->pitch,
                                                mixed->side_gains[0], mixed->side_gains[1], voice->spatial,
                                                mixed->held);
    } else {
        mixed->node = cog_web_audio_voice_make(node_of(voice->bus), sound->frames, (uint32_t)sound->frame_count,
                                               sound->channels, sound->sample_rate, voice->fade.gain, voice->pitch,
                                               mixed->side_gains[0], mixed->side_gains[1], voice->spatial,
                                               voice->loop, mixed->held);
    }
    voice->playing = mixed;
    return true;
}

// Brings voice up to date: its sound taken once its id has created it, and started once READY. Whether it ends
// instead: ended already, as by its bus's destroy, or its sound failed, or went.
static bool ends_before_start(cog_audio_voice *voice) {
    if (voice->ended) return true;
    if (!voice->sound) {
        cog_resource_state state;
        voice->sound = cog_audio_sound_take(voice->sound_handle, nullptr, &state);
        if (!voice->sound) return state != COG_RESOURCE_PENDING;
    }
    if (__atomic_load_n(&voice->sound->released, __ATOMIC_ACQUIRE)) return true;
    uint32_t state = __atomic_load_n(&voice->sound->state, __ATOMIC_ACQUIRE);
    if (state == COG_RESOURCE_FAILED) return true;
    return !(voice->playing || state == COG_RESOURCE_PENDING || start(voice));
}

static void end(cog_audio_voice *voice) {
    mixed_voice *mixed = voice->playing;
    if (mixed) {
        cog_web_audio_node_unmake(mixed->node);
        cog_free(mixed);
    }
    cog_audio_voice_end(voice);
}

static bool ended(cog_audio_voice *voice) {
    return voice->ended;
}

static bool always(cog_audio_voice *) {
    return true;
}

// Ends the mix's voices for which ends holds.
static void end_where(bool (*ends)(cog_audio_voice *voice)) {
    for (cog_audio_voice **at = &mix.voices; *at;) {
        cog_audio_voice *voice = *at;
        if (ends(voice)) {
            *at = voice->next;
            end(voice);
        } else {
            at = &voice->next;
        }
    }
}

void cog_audio_mix_end_voices_on(const cog_audio_bus *bus) {
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->ended |= voice->bus == bus;
}

void cog_audio_mix_bus_make(cog_audio_bus *bus) {
    mixed_bus *mixed = cog_alloc(sizeof *mixed);
    *mixed = (mixed_bus){.bus = bus, .fades_begun = bus->fade.begun, .next = mix.buses};
    mixed->node = cog_web_audio_bus_make(node_of(bus->parent), bus->fade.volume);
    mix.buses = mixed;
    bus->node = mixed;
}

void cog_audio_mix_bus_move(cog_audio_bus *bus) {
    cog_web_audio_bus_move(node_of(bus), node_of(bus->parent));
}

// Holds are handed on each frame, after every call is applied (hand_on).
void cog_audio_mix_bus_pause(cog_audio_bus *) {}

void cog_audio_mix_bus_unmake(cog_audio_bus *bus) {
    mixed_bus *mixed = bus->node;
    for (mixed_bus **at = &mix.buses; *at; at = &(*at)->next) {
        if (*at != mixed) continue;
        *at = mixed->next;
        break;
    }
    cog_web_audio_node_unmake(mixed->node);
    cog_free(mixed);
    bus->node = nullptr;
}

// Hands fade's newest fade to node, if it has not been, fades_begun counting those handed.
static void hand_fade(uint32_t node, const cog_audio_fade *fade, uint32_t *fades_begun) {
    if (*fades_begun == fade->begun) return;
    *fades_begun = fade->begun;
    cog_web_audio_node_fade(node, fade->volume, (double)fade->frames);
}

// Hands voice's side gains to its node where they changed: by its pan, or a spatial voice's by its position or the
// listener.
static void hand_side_gains(const cog_audio_voice *voice, mixed_voice *mixed) {
    float gains[2];
    cog_audio_voice_side_gains(voice, gains);
    if (gains[0] == mixed->side_gains[0] && gains[1] == mixed->side_gains[1]) return;
    mixed->side_gains[0] = gains[0];
    mixed->side_gains[1] = gains[1];
    cog_web_audio_voice_set_side_gains(mixed->node, gains[0], gains[1]);
}

// Hands what the calls applied changed to cog.js's nodes: the buses' fades and holds, then the voices', with their
// pitches, side gains and stops; and ends the voices whose sources have ended.
static void hand_on(void) {
    for (mixed_bus *mixed = mix.buses; mixed; mixed = mixed->next) {
        hand_fade(mixed->node, &mixed->bus->fade, &mixed->fades_begun);
        bool bus_held = cog_audio_bus_paused(mixed->bus);
        if (bus_held != mixed->held) cog_web_audio_node_hold(mixed->node, mixed->held = bus_held);
    }
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) {
        mixed_voice *mixed = voice->playing;
        if (!mixed || voice->ended) continue;
        hand_fade(mixed->node, &voice->fade, &mixed->fades_begun);
        if (voice->pitch != mixed->pitch) cog_web_audio_voice_set_rate(mixed->node, mixed->pitch = voice->pitch);
        hand_side_gains(voice, mixed);
        bool voice_held = held(voice);
        if (voice_held != mixed->held) cog_web_audio_node_hold(mixed->node, mixed->held = voice_held);
        if (voice->stopping && !mixed->stopping) {
            mixed->stopping = true;
            cog_web_audio_voice_stop(mixed->node);
        }
        voice->ended = cog_web_audio_voice_ended(mixed->node);
    }
}

// Applies the calls: the voices queued joined, the buses' calls applied, the voices brought up to date and their calls
// applied, what changed handed to cog.js, and the voices ended ended.
static void apply_calls(void) {
    take_queued();
    cog_audio_buses_apply((uint32_t)mix.rate);
    end_where(ends_before_start);
    cog_audio_voices_apply((uint32_t)mix.rate);
    hand_on();
    end_where(ended);
}

// Whether voice is a streamed one whose node takes more frames: playing, not held, and short of its sound's last.
static bool wants_frames(const cog_audio_voice *voice) {
    const mixed_voice *mixed = voice->playing;
    return voice->stream && mixed && !voice->ended && !mixed->held && !mixed->fed_all;
}

// Feeds voice's node up to frames more of its stream, resampled to the mix's rate at its pitch.
static void feed(cog_audio_voice *voice, uint32_t frames) {
    mixed_voice *mixed = voice->playing;
    size_t samples = (size_t)frames * voice->sound->channels;
    if (samples > mix.feed_capacity) {
        mix.feed_samples = cog_realloc(mix.feed_samples, samples * sizeof *mix.feed_samples);
        mix.feed_capacity = samples;
    }
    uint32_t written = cog_audio_voice_resample(voice, mix.feed_samples, frames, (uint32_t)mix.rate, &mixed->fed_all);
    cog_web_audio_stream_feed(mixed->node, mix.feed_samples, written, voice->pitch, mixed->fed_all);
}

// The frame's work, queued anew each frame until the mix stops or starts again: the calls applied, and each streamed
// voice's queue kept at about half a second. Nothing opens the context before the first voice is played.
static void apply_frame(void *data) {
    uint32_t generation = *(const uint32_t *)data;
    if (!mix.started || generation != mix.generation) return;
    cog_loop_queue(apply_frame, &generation, sizeof generation);
    if (!mix.open) {
        if (!mix.queued) return;
        mix.rate = cog_web_audio_open();
        mix.open = true;
        if (!mix.rate) {
            cog_log(COG_LOG_WARN, "audio: the browser has no WebAudio, so no sound");
            mix.rate = 48000;
        }
    }
    apply_calls();
    // Fed once less than 0.4 s is left, so each voice's frames go in a few chunks a second, not one a frame.
    const uint32_t queue = (uint32_t)mix.rate / 2, low = (uint32_t)mix.rate * 2 / 5;
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) {
        if (!wants_frames(voice)) continue;
        uint32_t queued = cog_web_audio_stream_queued(((const mixed_voice *)voice->playing)->node);
        if (queued < low) feed(voice, queue - queued);
    }
}

// Without a device, as a test with no_audio asks, the mix is rendered offline, only by cog_audio_render, which applies
// its calls.
void cog_audio_start(bool device) {
    if (!device) {
        mix.offline = true;
        mix.rate = cog_web_audio_open_offline();
        mix.open = true;
        return;
    }
    mix.started = true;
    mix.generation++;
    cog_loop_queue(apply_frame, &mix.generation, sizeof mix.generation);
}

void cog_audio_mix_add(cog_audio_voice *voice) {
    voice->next = mix.queued;
    mix.queued = voice;
}

void cog_audio_stop(void) {
    mix.started = false;
    mix.offline = false;
    take_queued();
    end_where(always);
    cog_audio_buses_stop();
    if (mix.open) cog_web_audio_close();
    mix.open = false;
    mix.suspended = false;
    cog_free(mix.feed_samples);
    mix.feed_samples = nullptr;
    mix.feed_capacity = 0;
}

double cog_audio_web_time(void) {
    return mix.open ? cog_web_audio_time() : 0;
}

// Whether voice has ended, its source's end included: offline, by the frames rendered, which play every frame a
// streamed voice was fed, its last included.
static bool ended_by_now(cog_audio_voice *voice) {
    const mixed_voice *mixed = voice->playing;
    return voice->ended || (mixed && (mixed->fed_all || cog_web_audio_voice_ended(mixed->node)));
}

// Renders the offline mix's next frames, its calls applied first and its streamed voices fed those frames, and ends
// the voices that ended in them; silence while suspended, with nothing moved on. Nothing without no_audio, which
// cog_test_audio_render refuses before.
uint32_t cog_audio_render(float *samples, uint32_t frames) {
    if (!mix.offline) return 0;
    if (mix.suspended) {
        memset(samples, 0, (size_t)frames * 2 * sizeof *samples);
        return frames;
    }
    apply_calls();
    if (frames) {
        for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next)
            if (wants_frames(voice)) feed(voice, frames);
        cog_web_audio_render(samples, frames);
    }
    end_where(ended_by_now);
    return frames;
}

// The app's suspend and resume, which cog.js hands to the AudioContext; offline, the renders hold. The web tells of no
// output changing.
void cog_audio_suspend(void) {
    mix.suspended = true;
    if (!mix.offline) cog_web_audio_suspend();
}

void cog_audio_resume(void) {
    mix.suspended = false;
    if (!mix.offline) cog_web_audio_resume();
}

void cog_audio_output_changed(void) {}
