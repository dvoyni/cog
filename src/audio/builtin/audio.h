// audio's private header: the mix its lifetime starts and tests render, over base's sounds, voices and buses, and its
// outputs (architecture.md, Audio and Testing; base/base.h).

#ifndef COG_AUDIO_H
#define COG_AUDIO_H

#include "audio/builtin/base/base.h"
#include "cog.h"

#include <stddef.h>
#include <stdint.h>

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#endif

// ---- The mix (miniaudio.c natively, web/mix.c on the web). Calls queue what they change, and the thread that renders
// the mix applies it before each render: its output's, or a test's with cog_audio_render; on the web, where WebAudio
// renders, the main thread, each frame, or a test's with cog_audio_render, rendered offline. Nothing waits on it.
// Natively, and offline on the web, it runs at 48 kHz; natively an output at another rate converts it.

// Starts the mix, as the loop starts: to the system's default output, opened once the first voice is played, or with
// device false, as a test with no_audio asks, without one, rendered only by cog_audio_render. Its frames are
// interleaved stereo floats.
void cog_audio_start(bool device);

// Stops the mix as the loop stops, closing its output and ending its voices.
void cog_audio_stop(void);

// The mix's hooks, which api.c puts in base's (base.h, Hooks). A node not made is logged where miniaudio could not.
void cog_audio_mix_add(cog_audio_voice *voice);
void cog_audio_mix_bus_make(cog_audio_bus *bus);
void cog_audio_mix_bus_move(cog_audio_bus *bus);
void cog_audio_mix_bus_pause(cog_audio_bus *bus);
void cog_audio_mix_bus_unmake(cog_audio_bus *bus);
void cog_audio_mix_end_voices_on(const cog_audio_bus *bus);

// Whether the mix was started without a device, as a test with no_audio asks, and not stopped since: the mix
// audio_api->test_render renders.
bool cog_audio_is_without_device(void);

// audio_api->has_output: whether the mix has a device to play on, as far as it knows, since the first voice opens it.
bool cog_audio_has_output(void);

// Renders the mix's next frames into samples, on the one thread rendering it: its output's, or without one the
// thread that started it. Silence while the app is suspended, or the loop paused, the voices holding their places. The
// frames written.
uint32_t cog_audio_render(float *samples, uint32_t frames);

// The main thread's, as the loop suspends and resumes: the mix holds while suspended, its output closed, and goes on
// at the resume, on the default output opened anew. Pauses the game set stay as they were.
void cog_audio_suspend(void);
void cog_audio_resume(void);

// ---- The hold (hold.c): while the loop is paused and no step runs, the mix fades to silence and then moves nothing
// on, so every voice and bus holds its place and its fade, the calls queued meanwhile waiting as at a suspend; as the
// loop goes on, or steps, it fades in again from there. The rendering thread's.

// How long each fade lasts: too short to hear as one, and long enough to leave no click.
constexpr float cog_audio_hold_fade_seconds = 0.005f;

// Asks platform whether the loop holds the sound now, once a render, or on the web's live mix once a frame. It does not
// for the render after a step's last update either, by the loop's time having moved since the call before, so stepping
// one update at a time is heard, and what each update played starts.
bool cog_audio_update_hold(void);

// Begins the fade as held changes, in a mix at rate, and gives how many of a render's frames the mix plays: all of
// them, or, held, those left of the fade to silence.
uint32_t cog_audio_begin_hold_fade(bool held, uint32_t frames, uint32_t rate);

// Applies the fade to the played frames of samples, interleaved stereo, and makes the rest of its frames silence.
void cog_audio_apply_hold_fade(float *samples, uint32_t played, uint32_t frames);

#if defined(__wasm__)
// The frame's work, the main thread's: the calls applied, and each streamed voice's queue kept at about half a second,
// unless the loop holds the sound. Nothing opens the AudioContext before the first voice is played, and offline it does
// nothing.
void cog_audio_web_run_frame(void);

// base's hook: how far voice has played into its sound, which cog.js knows: a streamed one's live as its worklet last
// told, up to 0.1 s ago.
float cog_audio_web_get_place(const cog_audio_voice *voice);

// The web's AudioContext's time in seconds, which its voices play by: 0 before the first voice is played opens it.
double cog_audio_web_time(void);

// ---- Decoded sounds on the web (web/sound.c): decoded by the browser's decodeAudioData, off the main thread, into
// cog.js's AudioBuffer at the mix's rate, from a copy of the file, since the browser cannot decode a view of the game's
// memory; a file the browser refuses, or one a decoder of the game's own opened, is left to the registered decoders, and
// cog.js takes the frames they give. api.c puts the first three in base's hooks.

// Starts the browser decoding sound's file, open in stream, at the first call, or sees how far it has got: false while
// it decodes. Once it is done, true, with sound holding the AudioBuffer, or no buffer if the file is left to the
// registered decoders. sound's format stays the file's, as stream gave it.
bool cog_audio_web_decode_by_browser(cog_audio_sound *sound, const cog_sound_stream *stream);

// Hands the frames of sound, a decoded sound the registered decoders read, to cog.js as its AudioBuffer, and frees them.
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

// Why an output does not open.
constexpr size_t cog_audio_why_size = 128;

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
