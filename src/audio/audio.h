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

// ---- Spatial voices (spatial.c): their gain and pan, from the listener and their position, the same on every
// platform (architecture.md, Audio). The listener faces -Z with +Y up, as a camera does.

typedef struct cog_audio_listener {
    cog_vec3 position;
    cog_quat orientation; // need not be unit
} cog_audio_listener;

// The gain at distance of a voice whose minimum is more than 0 and not more than its maximum: inverse and clamped,
// min_distance / d with d clamped to the two, so 1 up to the minimum and min_distance / max_distance beyond the
// maximum.
float cog_audio_falloff(float distance, float min_distance, float max_distance);

// The gain and pan of a voice at position heard by listener: the falloff at its distance, and the sideways part of its
// direction in the listener's frame, from -1 on its left to 1 on its right, 0 ahead, behind, above, below or at the
// listener.
void cog_audio_spatialize(const cog_audio_listener *listener, cog_vec3 position, float min_distance,
                          float max_distance, float *gain, float *pan);

// ---- Voices (voice.c). A voice's handle is made as it is played, and lives until the mix ends it. The rendering
// thread alone reads and changes a voice once it is queued to the mix: its calls are queued, and applied before each
// render by cog_audio_voices_apply.

typedef struct cog_audio_voice {
    uint64_t handle;
    uint64_t sound_handle;   // what it plays
    cog_audio_sound *sound;  // with a reference taken; NULL until its id has created it
    struct cog_audio_voice *next;
    void *playing;           // the mix's own, once it has started
    // How it plays, from its desc and its calls. A fade runs volume_from to volume over fade_frames of the mix,
    // fade_done of them rendered; a stop's ends at 0 and ends the voice.
    float volume, gain, volume_from;
    uint64_t fade_frames, fade_done;
    float pitch, pan;
    bool loop, paused, stopping;
    bool ended; // stopped, or played to its end: the mix ends it after its render
    // A spatial voice's place and distances; its pan is ignored.
    bool spatial;
    cog_vec3 position;
    float min_distance, max_distance;
    // Where it reads its sound: a frame, and how far on towards the next, from 0 to 1.
    uint64_t frame;
    double between;
} cog_audio_voice;

// The gain of each side, left then right, of a sound of channels at pan, from -1 to 1 (architecture.md, Audio): a mono
// sound pans with equal power, each side sin((1 ± pan)·π/4), so 0.7071 at the centre; a stereo one balances, the far
// side fading to 0 and the near side staying at 1.
void cog_audio_pan_gains(uint32_t channels, float pan, float gains[2]);

// Applies the voices' queued calls, in the order they were made, the mix running at rate. A stop ends a voice at its
// fade's end, and at once one that renders nothing, unstarted or paused.
void cog_audio_voices_apply(uint32_t rate);

// Renders up to frames of voice into out, interleaved stereo at the mix's rate: its sound resampled by linear
// interpolation at its pitch times its rate over rate, then its gain and pan applied. A spatial voice's sound is mixed
// to mono, the average of its sides, then given the gain and pan from the listener as applied and its position. Fewer frames once it ends, which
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

// Renders the next frames of a mix started without a device into samples, on the thread that started it: the frames
// written.
uint32_t cog_audio_render(float *samples, uint32_t frames);

#endif // COG_AUDIO_H
