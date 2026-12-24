// The mix on the web: WebAudio's, on one AudioContext, which cog.js opens once the first voice is played, starts at the
// first input under the browser's autoplay rule, and suspends with the app, as in a hidden tab, driven from the main
// thread, which applies audio's queued calls each frame, in audio's lifetime (architecture.md, Audio and Threads on
// web; audio.h). Without a device, as a test with no_audio asks, cog.js renders it offline instead, one
// OfflineAudioContext per cog_audio_render, which applies the calls first, as natively, and ends the voices that ended
// in its frames (architecture.md, Testing). The master bus is a gain node into the mix's output, and every other
// bus a gain node into its parent's; a voice of a decoded sound is a buffer source of its sound's AudioBuffer
// (web/sound.c) into a gain node, then a channel splitter with a gain node per side and a merger, into its bus's,
// and a voice of a streamed sound an AudioWorkletNode fed from here into the same: no panner nodes, since cog
// computes each voice's side gains itself, as natively (cog_audio_voice_side_gains), and sets only their results.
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
//
// While the paused loop holds the sound (hold.c), nothing is applied or fed: live, cog.js fades the context's output to
// silence and stops the context, whose time holds every node where it is; offline, each render plays what is left of
// the fade alone.

#include "audio/builtin/audio.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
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

// Fades the AudioContext's output to silence over the mix's frames and then stops the context, its time and so every
// node standing still, or starts it again and fades in. A fade begins once the one before it ends.
[[clang::import_module("cog"), clang::import_name("audio_hold")]] void cog_web_audio_hold(bool held, double frames);

// The mix's time, in seconds: the AudioContext's, or the frames rendered offline.
[[clang::import_module("cog"), clang::import_name("audio_time")]] double cog_web_audio_time(void);

// A bus's gain node at volume, connected to parent's, or to the mix's output for 0.
[[clang::import_module("cog"), clang::import_name("audio_bus_make")]] uint32_t
cog_web_audio_bus_make(uint32_t parent, float volume);

// Connects the bus's node to parent's instead.
[[clang::import_module("cog"), clang::import_name("audio_bus_move")]] void
cog_web_audio_bus_move(uint32_t bus, uint32_t parent);

// A voice of a sound's AudioBuffer, by its number (web/sound.c), playing into bus's node from its first frame at volume
// and rate, with left_gain and right_gain its side gains, looping where loop holds, held from the start where held
// does. Its sound is mixed to mono before its side gains where mixed_to_mono holds, as a spatial voice's.
[[clang::import_module("cog"), clang::import_name("audio_voice_make")]] uint32_t
cog_web_audio_voice_make(uint32_t bus, uint32_t buffer, float volume, float rate, float left_gain, float right_gain,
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

// How many seconds of its sound the voice has played, those of a loop's earlier rounds perhaps among them. A streamed
// one's is live alone, as its worklet last told.
[[clang::import_module("cog"), clang::import_name("audio_voice_place")]] double cog_web_audio_voice_place(uint32_t voice);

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
    bool offline; // from cog_audio_start without a device to cog_audio_stop
    double rate;  // the context's, once open
    bool open;
    bool lacks_webaudio; // found as it opened
    bool suspended; // with the app: offline, the mix renders silence, nothing moved on
    bool held;      // by the paused loop, handed to the AudioContext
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
        voice->gone |= !voice->bus;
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
    mixed_voice *mixed = core_api->alloc(sizeof *mixed);
    // Its fade is handed on as it starts, begun before or not.
    *mixed = (mixed_voice){.pitch = voice->pitch, .held = held(voice)};
    cog_audio_voice_side_gains(voice, mixed->side_gains);
    if (sound->streamed) {
        voice->stream = cog_audio_stream_create(voice->sound, voice->loop, true);
        mixed->node = cog_web_audio_stream_make(node_of(voice->bus), sound->channels, voice->fade.gain, voice->pitch,
                                                mixed->side_gains[0], mixed->side_gains[1], voice->spatial,
                                                mixed->held);
    } else {
        mixed->node = cog_web_audio_voice_make(node_of(voice->bus), sound->buffer, voice->fade.gain, voice->pitch,
                                               mixed->side_gains[0], mixed->side_gains[1], voice->spatial, voice->loop,
                                               mixed->held);
    }
    voice->playing = mixed;
    return true;
}

// A buffer source cannot start twice, so each run of a voice makes its own node.
static void release(cog_audio_voice *voice) {
    mixed_voice *mixed = voice->playing;
    cog_web_audio_node_unmake(mixed->node);
    core_api->free(mixed);
}

static const cog_audio_runs runs = {start, release};

static bool ends_before_start(cog_audio_voice *voice) {
    return cog_audio_voice_ends_before_render(voice, &runs);
}

static bool ended(cog_audio_voice *voice) {
    return voice->ended || voice->gone;
}

static void end_where(bool (*ends)(cog_audio_voice *voice)) {
    cog_audio_voices_end_where(&mix.voices, ends, &runs);
}

void cog_audio_mix_end_voices_on(const cog_audio_bus *bus) {
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->gone |= voice->bus == bus;
}

void cog_audio_mix_bus_make(cog_audio_bus *bus) {
    mixed_bus *mixed = core_api->alloc(sizeof *mixed);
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
    core_api->free(mixed);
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

// Applies the calls: the voices queued joined, the buses' and the voices' calls applied, the voices brought up to date,
// what changed handed to cog.js, and the runs ended ended.
static void apply_calls(void) {
    take_queued();
    cog_audio_buses_apply((uint32_t)mix.rate);
    cog_audio_voices_apply((uint32_t)mix.rate);
    end_where(ends_before_start);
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
        mix.feed_samples = core_api->realloc(mix.feed_samples, samples * sizeof *mix.feed_samples);
        mix.feed_capacity = samples;
    }
    uint32_t written = cog_audio_voice_resample(voice, mix.feed_samples, frames, (uint32_t)mix.rate, &mixed->fed_all);
    // None while its decoder is still working.
    if (!written && !mixed->fed_all) return;
    cog_web_audio_stream_feed(mixed->node, mix.feed_samples, written, voice->pitch, mixed->fed_all);
}

void cog_audio_web_run_frame(void) {
    if (mix.offline) return;
    bool loop_held = cog_audio_update_hold();
    if (!mix.open) {
        if (loop_held || !mix.queued) return;
        mix.rate = cog_web_audio_open();
        mix.open = true;
        if (!mix.rate) {
            core_api->log(COG_LOG_WARN, "audio: the browser has no WebAudio, so no sound");
            mix.lacks_webaudio = true;
            mix.rate = 48000;
        }
    }
    if (loop_held != mix.held)
        cog_web_audio_hold(mix.held = loop_held, round((double)cog_audio_hold_fade_seconds * mix.rate));
    if (loop_held) return;
    apply_calls();
    // Fed once less than 0.4 s is left, so each voice's frames go in a few chunks a second, not one a frame.
    const uint32_t queue = (uint32_t)mix.rate / 2, low = (uint32_t)mix.rate * 2 / 5;
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) {
        if (!wants_frames(voice)) continue;
        uint32_t queued = cog_web_audio_stream_queued(((const mixed_voice *)voice->playing)->node);
        if (queued < low) feed(voice, queue - queued);
    }
    cog_audio_voices_show(mix.voices);
}

// Without a device, as a test with no_audio asks, the mix is rendered offline, only by cog_audio_render, which applies
// its calls.
void cog_audio_start(bool device) {
    if (device) return;
    mix.offline = true;
    mix.rate = cog_web_audio_open_offline();
    mix.open = true;
}

void cog_audio_mix_add(cog_audio_voice *voice) {
    voice->next = mix.queued;
    mix.queued = voice;
}

void cog_audio_stop(void) {
    mix.offline = false;
    take_queued();
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->gone = true;
    end_where(ended);
    cog_audio_buses_stop();
    if (mix.open) cog_web_audio_close();
    mix.open = false;
    mix.lacks_webaudio = false;
    mix.suspended = false;
    mix.held = false;
    core_api->free(mix.feed_samples);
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

bool cog_audio_is_without_device(void) {
    return mix.offline;
}

bool cog_audio_has_output(void) {
    return !mix.offline && !mix.lacks_webaudio;
}

float cog_audio_web_get_place(const cog_audio_voice *voice) {
    const mixed_voice *mixed = voice->playing;
    if (!mixed) return 0;
    // Offline, each render plays all it was fed, so the voice is where it was read to.
    if (mix.offline && voice->stream) return voice->seen_place;
    double place = cog_web_audio_voice_place(mixed->node);
    double length = (double)voice->sound->frame_count / voice->sound->sample_rate;
    return (float)(voice->loop ? fmod(place, length) : fmin(place, length));
}

// Renders the offline mix's next frames, its calls applied first and its streamed voices fed those frames, and ends
// the voices that ended in them; silence while suspended, with nothing moved on, and, once faded, while the loop holds
// the sound, the calls waiting from the start of its fade. Nothing without no_audio, which audio_api->test_render
// refuses before.
uint32_t cog_audio_render(float *samples, uint32_t frames) {
    if (!mix.offline) return 0;
    if (mix.suspended) {
        memset(samples, 0, (size_t)frames * 2 * sizeof *samples);
        return frames;
    }
    bool loop_held = cog_audio_update_hold();
    if (!loop_held) apply_calls();
    uint32_t played = cog_audio_begin_hold_fade(loop_held, frames, (uint32_t)mix.rate);
    if (played) {
        for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next)
            if (wants_frames(voice)) feed(voice, played);
        cog_web_audio_render(samples, played);
    }
    cog_audio_apply_hold_fade(samples, played, frames);
    end_where(ended_by_now);
    cog_audio_voices_show(mix.voices);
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
