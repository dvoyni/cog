// audio's private header: what its sources share, and the mix the main loop starts and tests render (architecture.md,
// Audio and Testing).

#ifndef COG_AUDIO_H
#define COG_AUDIO_H

#include "core/core.h"
#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// ---- Sounds (sound.c). A sound is a resource like any other: its create copies the file and decodes it in a
// background job item, then turns it READY, or FAILED with the reason logged. The rendering thread takes a reference
// on each sound its voices play, so a sound lives until its handle, its decode and every voice of it have let it go.

typedef struct cog_audio_sound {
    uint64_t handle;
    uint32_t refs;  // atomic: its handle's, its decode's while it runs, and one per voice of it the mix holds
    bool released;  // atomic: its handle let it go, destroyed or failed, so its voices stop
    uint32_t state; // atomic: a cog_resource_state, READY once frames are set, FAILED if it did not decode
    // The file's copy, until it is decoded.
    void *file;
    size_t file_size;
    // Once READY: interleaved 32-bit float frames, from cog_alloc.
    float *frames;
    uint64_t frame_count;
    uint32_t channels, sample_rate;
} cog_audio_sound;

// The sound handle holds, with a reference taken, unless it reads FAILED, when it is NULL: a sound still decoding, and
// NULL while its id loads, reading PENDING. Reading FAILED fails call, naming why, by cog_resource_object_why; the
// mix's take, with call NULL, adds nothing for a failed sound, logged when it failed.
cog_audio_sound *cog_audio_sound_take(uint64_t handle, const char *call, cog_resource_state *state);

// Gives up a reference; the last frees the sound.
void cog_audio_sound_drop(cog_audio_sound *sound);

// Decodes sound's file into its frames, miniaudio.c's: false, with why, if it is no WAV file.
constexpr size_t cog_audio_why_size = 128;
bool cog_audio_decode(cog_audio_sound *sound, char why[cog_audio_why_size]);

// ---- Fades (voice.c): a gain that voices and buses change linearly in amplitude, counted in the mix's frames.

typedef struct cog_audio_fade {
    float volume;          // where it ends, and stays
    float gain, from;      // the gain now, and where the fade began
    uint64_t frames, done; // its length in the mix's frames, and how many of them have rendered
} cog_audio_fade;

// Fades from the gain now to volume over seconds at rate; at once for 0.
void cog_audio_fade_to(cog_audio_fade *fade, float volume, float seconds, uint32_t rate);

// The gain of the next frame, the fade moved on by it.
float cog_audio_fade_next(cog_audio_fade *fade);

// Whether the fade has reached its volume.
static inline bool cog_audio_fade_over(const cog_audio_fade *fade) {
    return fade->done == fade->frames;
}

// Fails call, naming the value, unless value is finite and at least 0: a volume or a fade's seconds.
bool cog_audio_at_least_0(float value, const char *name, const char *call);

// ---- Buses (bus.c). A bus's handle is made as it is created and retired as it is destroyed. The rendering thread
// alone reads and changes a bus once its create is queued: its calls are queued, and applied before each render by
// cog_audio_buses_apply, in the order they were made, so a destroy comes after every call that named the bus. The
// master is a bus that is never destroyed, which bus 0 names.

typedef struct cog_audio_bus {
    uint64_t handle;              // 0 for the master
    struct cog_audio_bus *parent; // NULL for the master
    struct cog_audio_bus *next;   // the next bus whose create is applied
    void *node;                   // the mix's own, once its create is applied
    cog_audio_fade fade;
    bool paused;
} cog_audio_bus;

// Fails call for the bus handle unless it is 0, the master, or a bus not destroyed.
bool cog_audio_bus_check(uint64_t handle, const char *call);

// The bus handle names, logging nothing: the master for 0, NULL for a bus destroyed. A bus it gives stays until the
// rendering thread applies its destroy, which is queued after every call that found it.
cog_audio_bus *cog_audio_bus_of(uint64_t handle);

// Whether bus, or a bus above it, is paused.
bool cog_audio_bus_paused(const cog_audio_bus *bus);

// Applies the buses' queued calls, the mix running at rate: a create makes the bus's node in its parent's, a destroy
// ends its voices and moves its child buses into its parent, volumes fade and pauses stop the bus's node. The master's
// node is made first, into the mix's output.
void cog_audio_buses_apply(uint32_t rate);

// Writes frames of in, interleaved stereo, to out with bus's gain, its fade moved on frame by frame.
void cog_audio_bus_read(cog_audio_bus *bus, const float *in, float *out, uint32_t frames);

// Unmakes every bus's node as the mix stops.
void cog_audio_buses_stop(void);

// ---- Voices (voice.c). A voice's handle is made as it is played, and lives until the mix ends it. The rendering
// thread alone reads and changes a voice once it is queued to the mix: its calls are queued, and applied before each
// render by cog_audio_voices_apply.

typedef struct cog_audio_voice {
    uint64_t handle;
    uint64_t sound_handle;   // what it plays
    cog_audio_sound *sound;  // with a reference taken; NULL until its id has created it
    uint64_t bus_handle;     // where it plays
    cog_audio_bus *bus;      // once it joins the mix
    struct cog_audio_voice *next;
    void *playing;           // the mix's own, once it has started
    // How it plays, from its desc and its calls; a stop's fade ends at 0 and ends the voice.
    cog_audio_fade fade;
    float pitch, pan;
    bool loop, paused, stopping;
    bool ended; // stopped, played to its end, or its bus destroyed: the mix ends it after its render
    // Where it reads its sound: a frame, and how far on towards the next, from 0 to 1.
    uint64_t frame;
    double between;
} cog_audio_voice;

// The gain of each side, left then right, of a sound of channels at pan, from -1 to 1 (architecture.md, Audio): a mono
// sound pans with equal power, each side sin((1 ± pan)·π/4), so 0.7071 at the centre; a stereo one balances, the far
// side fading to 0 and the near side staying at 1.
void cog_audio_pan_gains(uint32_t channels, float pan, float gains[2]);

// Applies the voices' queued calls, in the order they were made, the mix running at rate. A stop ends a voice at its
// fade's end, and at once one that renders nothing: unstarted, or paused, itself or by a bus above it.
void cog_audio_voices_apply(uint32_t rate);

// Renders up to frames of voice into out, interleaved stereo at the mix's rate: its sound resampled by linear
// interpolation at its pitch times its rate over rate, then its gain and pan applied. Fewer frames once it ends, which
// sets ended; silence while it is paused, which holds its place and its fade.
uint32_t cog_audio_voice_read(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate);

// Ends voice: its handle goes stale, and its reference to its sound and the voice go.
void cog_audio_voice_end(cog_audio_voice *voice);

// ---- The mix (miniaudio.c). Calls queue what they change, and the thread that renders the mix applies it before
// each render: the output device's, or a test's with cog_audio_render. Nothing waits on it.

// Starts the mix, from cog_loop_start: to the system's default output, opened once the first voice is played, or with
// device false, as a test with no_audio asks, without one, rendered only by cog_audio_render. Its frames are
// interleaved stereo floats, at 48 kHz without a device.
void cog_audio_start(bool device);

// Stops the mix as the loop stops, ending its voices.
void cog_audio_stop(void);

// Queues voice to start in the mix, once its sound is READY: the mix owns it from here.
void cog_audio_mix_add(cog_audio_voice *voice);

// What buses do in the mix, the rendering thread's. Makes bus's node, mixed into its parent's, or into the output for
// the master; logged if miniaudio could not.
void cog_audio_mix_bus_make(cog_audio_bus *bus);

// Moves bus's node into its parent's.
void cog_audio_mix_bus_move(cog_audio_bus *bus);

// Stops or starts bus's node as it is paused or not: a node stopped reads none of the nodes mixed into it.
void cog_audio_mix_bus_pause(cog_audio_bus *bus);

// Unmakes bus's node.
void cog_audio_mix_bus_unmake(cog_audio_bus *bus);

// Ends the voices on bus before they next render, their handles going stale.
void cog_audio_mix_end_voices_on(const cog_audio_bus *bus);

// Renders the next frames of a mix started without a device into samples, on the thread that started it: the frames
// written.
uint32_t cog_audio_render(float *samples, uint32_t frames);

#endif // COG_AUDIO_H
