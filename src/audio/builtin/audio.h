// audio's private header: what its sources share, and the mix the main loop starts and tests render (architecture.md,
// Audio and Testing).

#ifndef COG_AUDIO_H
#define COG_AUDIO_H

#include "core/api.h"
#include "cog.h"

#include <stddef.h>
#include <stdint.h>

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#endif

// ---- Readers (miniaudio.c): a sound's file decoded in order, told apart by its bytes: Ogg Vorbis through stb_vorbis,
// MP3 and WAV through miniaudio's own decoders, all behind miniaudio's decoder.

typedef struct cog_audio_reader cog_audio_reader;

// What a reader gives: frames of 1 or 2 channels, a file of more mixed down to 2, at sample_rate, and how many.
typedef struct cog_audio_format {
    uint32_t channels, sample_rate;
    uint64_t frame_count;
} cog_audio_format;

// Why a file does not open or decode, for the sound's failure.
constexpr size_t cog_audio_why_size = 128;

// A reader of the size bytes at file, which must stay until it is closed, and their format, when format is given, its
// length found then: NULL, with why, if they are none of the three formats, or an Ogg Vorbis file that gives no
// length.
cog_audio_reader *cog_audio_reader_open(const void *file, size_t size, cog_audio_format *format,
                                        char why[cog_audio_why_size]);

// Decodes the next frames, up to frames of them, into out, interleaved: how many, fewer only at the file's end. False,
// with why, if the file stops decoding.
bool cog_audio_reader_read(cog_audio_reader *reader, float *out, uint64_t frames, uint64_t *read,
                           char why[cog_audio_why_size]);

// Goes back to the first frame: false if it cannot.
bool cog_audio_reader_rewind(cog_audio_reader *reader);

void cog_audio_reader_close(cog_audio_reader *reader);

// ---- Sounds (sound.c). A sound is a resource like any other: its create copies the file and reads it in a background
// job item, then turns it READY, or FAILED with the reason logged. A decoded sound reads READY once all of it is
// decoded into its frames, a streamed one once its format is read: it keeps its file, which each voice of it decodes
// as it plays (stream.c). On the web the browser decodes a decoded sound, while the item is called again each frame,
// and cog's decoders read only its format, and decode only a file the browser refuses; either way its frames go to
// cog.js (web/sound.c). The rendering thread takes a reference on each sound its voices play, so a sound lives until
// its handle, its read and every voice of it have let it go.

typedef struct cog_audio_sound {
    uint64_t handle;
    uint32_t refs;  // atomic: its handle's, its read's while it runs, and one per voice of it the mix holds
    bool released;  // atomic: its handle let it go, destroyed or failed, so its voices stop
    uint32_t state; // atomic: a cog_resource_state, READY once its format is set, FAILED if it did not read
    bool streamed;  // kept compressed and decoded while playing, rather than decoded once
    // The file's copy: until it is decoded, or for good when streamed.
    void *file;
    size_t file_size;
    // Once READY: its format, and for a decoded sound its interleaved 32-bit float frames, from core_api->alloc; on the web
    // they are cog.js's instead.
    float *frames;
    uint64_t frame_count;
    uint32_t channels, sample_rate;
#if defined(__wasm__)
    // A decoded sound's frames as cog.js's AudioBuffer, which its voices play, by the number cog.js gave: the browser's
    // decode of its file until it settles. 0 for none, as for a sound of no frames.
    uint32_t buffer;
#endif
} cog_audio_sound;

// The sound handle holds, with a reference taken, unless it reads FAILED, when it is NULL: a sound still decoding, and
// NULL while its id loads, reading PENDING. Reading FAILED fails call, naming why, by core_api->resource_object_why; the
// mix's take, with call NULL, adds nothing for a failed sound, logged when it failed.
cog_audio_sound *cog_audio_sound_take(uint64_t handle, const char *call, cog_resource_state *state);

// Gives up a reference; the last frees the sound.
void cog_audio_sound_drop(cog_audio_sound *sound);

// ---- Streams (stream.c): a streamed sound's frames for one voice of it, decoded ahead into a ring of about half a
// second by a background job item, off the device's thread, which the voice's render starts whenever less than half
// of the ring is left. A mix rendered without a device, a test's, decodes on its rendering thread instead, as its
// voices need the frames, so what it renders never depends on how fast a job ran, and so does the web's, on the main
// thread, as it feeds each voice's worklet (web/mix.c). A looping voice's stream goes back to the file's start after
// its last frame, so the ring holds the loop unrolled, with no gap at the seam.

typedef struct cog_audio_stream cog_audio_stream;

// A stream of sound, READY and streamed, taking a reference on it: decoded on the rendering thread when on_render
// holds, by background job items otherwise.
cog_audio_stream *cog_audio_stream_create(cog_audio_sound *sound, bool loop, bool on_render);

// The voice lets its stream go: the stream goes once no job item decodes into it.
void cog_audio_stream_drop(cog_audio_stream *stream);

// The stream's frame the voice reads now and the one after it, in at and next, with next NULL when last says the
// frame is the sound's last and it does not loop: false while the stream has not decoded them yet, an underrun, which
// the voice renders as silence, holding its place.
bool cog_audio_stream_frames(cog_audio_stream *stream, bool last, const float **at, const float **next);

// Moves the stream on by frames, as its voice's place moves on: what is behind it may be decoded over.
void cog_audio_stream_advance(cog_audio_stream *stream, uint64_t frames);

// ---- Fades (voice.c): a gain that voices and buses change linearly in amplitude, counted in the mix's frames.

typedef struct cog_audio_fade {
    float volume;          // where it ends, and stays
    float gain, from;      // the gain now, and where the fade began
    uint64_t frames, done; // its length in the mix's frames, and how many of them have rendered
    uint32_t begun;        // how many fades have begun, so a mix whose nodes fade by themselves, the web's, sees each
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

// ---- Spatial voices (spatial.c): their gain and pan, from the listener and their position, and each side's gain at
// a pan, the same on every platform (architecture.md, Audio). The listener faces -Z with +Y up, as a camera does.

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

// The gain of each side, left then right, of a sound of channels at pan, from -1 to 1 (architecture.md, Audio): a mono
// sound pans with equal power, each side sin((1 ± pan)·π/4), so 0.7071 at the centre; a stereo one balances, the far
// side fading to 0 and the near side staying at 1.
void cog_audio_pan_gains(uint32_t channels, float pan, float gains[2]);

// ---- Voices (voice.c). A voice's handle is made as it is played or created, and lives until the mix ends it: a voice
// of audio_api->sound_play's when its run ends, a voice the game keeps, of audio_api->voice_create's, once destroyed or
// its bus or sound gone, its runs ending in between. The rendering thread alone reads and changes a voice once it is
// queued to the mix, but for what the game reads of it from any thread, under the calls' lock: its calls are queued,
// and applied before each render by cog_audio_voices_apply.

typedef struct cog_audio_voice {
    uint64_t handle;
    uint64_t sound_handle;   // what it plays
    cog_audio_sound *sound;  // with a reference taken; NULL until its id has created it
    cog_audio_stream *stream; // a streamed sound's frames for this voice's run, once it has started
    uint64_t bus_handle;      // where it plays
    cog_audio_bus *bus;       // once it joins the mix
    struct cog_audio_voice *next;
    void *playing;           // the mix's own, once its run has started
    bool kept;               // the game's own, from audio_api->voice_create: it stays when a run ends, until destroyed
    // Its run: from its play to its end; a voice of audio_api->sound_play's has one, a kept voice none until played.
    bool running;
    bool replay; // a play applied: the mix ends its run, if any, and starts it again from its start
    bool ended;  // its run stopped or played to its end: the mix ends the run after its render
    bool gone;   // destroyed, or its bus or its sound gone: the mix ends the voice for good after its render
    // How it plays, from its desc and its calls; a stop's fade ends at 0 and ends the run.
    cog_audio_fade fade;
    float volume; // its own, the last set, which each run starts at
    float pitch, pan;
    bool loop, paused, stopping;
    // A spatial voice's place and distances; its pan is ignored.
    bool spatial;
    cog_vec3 position;
    float min_distance, max_distance;
    // Where it reads its sound: a frame, and how far on towards the next, from 0 to 1.
    uint64_t frame;
    double between;
    // Under the calls' lock, as the game reads them from any thread: whether it is sounding, from its play, as it is
    // called, until its run ends with no play queued; the plays queued and not yet applied; and its destroy queued.
    bool sounding, destroying;
    uint32_t plays_queued;
} cog_audio_voice;

// Applies the voices' queued calls, in the order they were made, the mix running at rate. A stop ends a voice's run at
// its fade's end, and at once one that renders nothing: unstarted, paused, itself or by a bus above it, or played
// again since its last render. A play sets replay, which the mix applies after the calls, and a destroy sets gone; a
// voice gone already is left alone. The mix applies them before it brings its voices up to date.
void cog_audio_voices_apply(uint32_t rate);

// The gain of each side of voice, left then right, as the listener was last applied, by cog_audio_pan_gains: its pan's
// for its sound's channels, or for a spatial voice the pan from the listener and its position, as a mono sound's, with
// its falloff folded into each. The voice's sound must be READY.
void cog_audio_voice_side_gains(const cog_audio_voice *voice, float gains[2]);

// Renders up to frames of voice into out, interleaved stereo at the mix's rate: its sound resampled by linear
// interpolation at its pitch times its rate over rate, then its gain and pan applied. A spatial voice's sound is mixed
// to mono, the average of its sides, then given the gain and pan from the listener as applied and its position. Fewer frames once it ends, which
// sets ended; silence while it is paused, which holds its place and its fade.
uint32_t cog_audio_voice_read(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate);

// Resamples up to frames of voice's sound into out at the sound's channels, interleaved, at rate, as
// cog_audio_voice_read does but with no gain or pan, its place moved on, for a mix that applies those itself, such as
// the web's. Fewer frames while its stream has not decoded them, or once it passes its sound's last frame without a
// loop, which sets finished: the voice has played to its end.
uint32_t cog_audio_voice_resample(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate, bool *finished);

// What a mix does with a voice's run, the rest being voice.c's: start it, making its node, its stream's too where its
// sound is streamed, false if it cannot; and release its node.
typedef struct cog_audio_runs {
    bool (*start)(cog_audio_voice *voice);
    void (*release)(cog_audio_voice *voice);
} cog_audio_runs;

// Brings voice up to date before a render: its sound taken once its id has created it, its run made anew where it is
// played again, from its sound's first frame at its volume, and its run started once its sound is READY. Whether it
// ends instead: its run ended already, or the voice gone, as by its bus's destroy, or by its sound failing or going.
bool cog_audio_voice_ends_before_render(cog_audio_voice *voice, const cog_audio_runs *runs);

// Ends the run of each voice in the list from voices for which ends holds, its node and stream let go: a kept voice
// stays, waiting to be played again and no longer sounding unless a play is queued, unless it is gone; the others end
// for good, their handles going stale, their references to their sounds and the voices going.
void cog_audio_voices_end_where(cog_audio_voice **voices, bool (*ends)(cog_audio_voice *voice),
                                const cog_audio_runs *runs);

// ---- The mix (miniaudio.c natively, web/mix.c on the web). Calls queue what they change, and the thread that renders
// the mix applies it before each render: its output's, or a test's with cog_audio_render; on the web, where WebAudio
// renders, the main thread, each frame, or a test's with cog_audio_render, rendered offline. Nothing waits on it.
// Natively, and offline on the web, it runs at 48 kHz; natively an output at another rate converts it.

// Starts the mix, from cog_loop_start: to the system's default output, opened once the first voice is played, or with
// device false, as a test with no_audio asks, without one, rendered only by cog_audio_render. Its frames are
// interleaved stereo floats.
void cog_audio_start(bool device);

// Stops the mix as the loop stops, closing its output and ending its voices.
void cog_audio_stop(void);

// Queues voice to the mix, which starts its run once it is played, at once for a voice of audio_api->sound_play's, and
// its sound is READY: the mix owns it from here.
void cog_audio_mix_add(cog_audio_voice *voice);

// What buses do in the mix, the rendering thread's. Makes bus's node, mixed into its parent's, or into the engine's
// endpoint for the master; logged if miniaudio could not.
void cog_audio_mix_bus_make(cog_audio_bus *bus);

// Moves bus's node into its parent's.
void cog_audio_mix_bus_move(cog_audio_bus *bus);

// Stops or starts bus's node as it is paused or not: a node stopped reads none of the nodes mixed into it.
void cog_audio_mix_bus_pause(cog_audio_bus *bus);

// Unmakes bus's node.
void cog_audio_mix_bus_unmake(cog_audio_bus *bus);

// Ends the voices on bus before they next render, their handles going stale.
void cog_audio_mix_end_voices_on(const cog_audio_bus *bus);

// Whether the mix was started without a device, as a test with no_audio asks, and not stopped since: the mix
// audio_api->test_render renders.
bool cog_audio_is_without_device(void);

// Renders the mix's next frames into samples, on the one thread rendering it: its output's, or without one the
// thread that started it. Silence while the app is suspended, the voices holding their places. The frames written.
uint32_t cog_audio_render(float *samples, uint32_t frames);

// The main thread's, as the loop suspends and resumes: the mix holds while suspended, its output closed, and goes on
// at the resume, on the default output opened anew. Pauses the game set stay as they were.
void cog_audio_suspend(void);
void cog_audio_resume(void);

// ---- The api (api.c): the functions cog_audio_builtin_plugin puts in audio's api, each named audio_ and its field, but for
// the mix's start, stop, suspend and resume above (api.md, audio).

cog_sound audio_sound_create(cog_resource res, cog_bytes data, bool stream);
float audio_sound_get_duration(cog_sound sound);
cog_resource_state audio_sound_get_state(cog_sound sound);
cog_sound audio_sound_get(const char *id);
void audio_sound_destroy(cog_sound sound);
cog_voice audio_sound_play(cog_sound sound, const cog_voice_desc *desc);
cog_voice audio_voice_create(cog_sound sound, const cog_voice_desc *desc);
void audio_voice_play(cog_voice voice);
void audio_voice_destroy(cog_voice voice);
void audio_voice_stop(cog_voice voice, float fade_seconds);
void audio_voice_set_volume(cog_voice voice, float volume, float fade_seconds);
void audio_voice_set_pitch(cog_voice voice, float pitch);
void audio_voice_set_pan(cog_voice voice, float pan);
void audio_voice_set_position(cog_voice voice, cog_vec3 position);
void audio_voice_set_paused(cog_voice voice, bool paused);
bool audio_voice_is_playing(cog_voice voice);
cog_bus audio_bus_create(cog_bus parent);
void audio_bus_destroy(cog_bus bus);
void audio_bus_set_volume(cog_bus bus, float volume, float fade_seconds);
void audio_bus_set_paused(cog_bus bus, bool paused);
void audio_set_listener(cog_vec3 position, cog_quat orientation);

#if defined(__wasm__)
// The web's AudioContext's time in seconds, which its voices play by: 0 before the first voice is played opens it.
double cog_audio_web_time(void);
#endif

#if defined(__wasm__)
// ---- Decoded sounds on the web (web/sound.c): decoded by the browser's decodeAudioData, off the main thread, into
// cog.js's AudioBuffer at the mix's rate, from a copy of the file, since the browser cannot decode a view of the game's
// memory; a file the browser refuses, or one of more than 2 channels, is left to cog's decoders, which mix it down to 2
// as natively, and cog.js takes the frames they give.

// Starts the browser decoding sound's file, at the first call, or sees how far it has got: false while it decodes.
// Once it is done, true, with sound holding the AudioBuffer, or no buffer if the browser left the file to cog's
// decoders. sound's format stays the file's, which cog's decoders read first.
bool cog_audio_web_decode_by_browser(cog_audio_sound *sound);

// Hands the frames of sound, a decoded sound READY from cog's decoders, to cog.js as its AudioBuffer, and frees them.
void cog_audio_web_frames_to_buffer(cog_audio_sound *sound);

// Lets go of sound's AudioBuffer, or the browser's decode of it, as the sound is freed.
void cog_audio_web_free_buffer(cog_audio_sound *sound);

// How many AudioBuffers, or decodes into them, cog.js holds for sounds: for tests.
uint32_t cog_audio_web_sound_buffer_count(void);
#endif

// ---- Outputs (miniaudio.c, with each system's notices in its own directory). The mix plays on the system's default
// output while it has one; otherwise a warning is logged, once until an output opens again, and a silent stand-in
// pulls the mix at the pace of real time, so voices still advance and end (architecture.md, Audio). When the system
// tells that its outputs changed, the main thread closes the output and opens the default anew, which moves the mix to
// a new default, onto an output that appeared, or onto the stand-in when the last went.

typedef struct cog_audio_outputs {
    // Opens and starts the system's default output, or the silent stand-in where silent holds, which then pulls the
    // mix from its own thread through cog_audio_render: false, with why, if it does not open. NULL where nothing may
    // render from another thread, as in native single-thread mode, where the mix opens nothing.
    bool (*open)(bool silent, char why[cog_audio_why_size]);
    // Stops and closes what open opened: its thread renders no more once it returns.
    void (*close)(void);
    // Starts or stops the system's notices that its outputs changed, from the mix's start to its stop: NULL for a
    // system that sends none, whose default output miniaudio follows by itself. iOS's are its interruptions' ends.
    void (*watch)(bool watching);
} cog_audio_outputs;

// miniaudio's devices, on the system's backend and on its null backend; tests put their own.
extern cog_audio_outputs cog_audio_output;

// The system's notice, from any thread, that its outputs changed: one appeared or went, or the default is another; on
// iOS, that an interruption, which stopped the output, ended. The next frame moves the mix to the default output,
// unless no voice has asked for one yet or the app is suspended, whose resume opens the default anew. A notice while
// the output closes is ignored, since the default it closes for opens after it, or at the resume: an output that
// raises one as it closes, as AAudio's stream may, is not reopened again and again.
void cog_audio_output_changed(void);

// macOS's notices (macos/outputs.c): Core Audio's, as its default output changes.
void cog_audio_macos_watch(bool watching);

// iOS's notices (ios/session.m): its audio session's interruptions, whose end, the output having stopped as it began,
// opens the default anew, reactivating the session; its output follows a route change by itself. As the notices start,
// the session's category is set to Ambient, which miniaudio leaves as it is.
void cog_audio_ios_watch(bool watching);

// iOS's notices as the system posts them, on the calling thread, for tests: an interruption beginning or ending, and a
// route change as the old output went, such as headphones unplugged.
void cog_audio_ios_post_interruption(bool began);
void cog_audio_ios_post_old_output_gone(void);

// The audio session's category, such as AVAudioSessionCategoryAmbient, into name of size bytes: for tests.
void cog_audio_ios_category(char *name, size_t size);

#if defined(__ANDROID__)
// Android's notices (android/outputs.c): AAudio's error callback on the output's stream, which miniaudio's AAudio
// streams are given in place of its own, as a route change, such as headphones unplugged, disconnects the stream.
void cog_audio_android_stream_error(AAudioStream *stream, void *payload, aaudio_result_t error);
#endif

#endif // COG_AUDIO_H
