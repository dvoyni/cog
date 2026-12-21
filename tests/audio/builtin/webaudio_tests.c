// The web's voices and buses on WebAudio, as the AudioContext plays them in its own time: a voice ending by itself, a
// loop stopped, a voice paused, a bus paused and destroyed, a sound destroyed, a failed sound played, and streamed
// voices, through their worklets, ending by themselves, stopped, paused and pitched (api.md, audio; architecture.md,
// Audio). Each engine test runs in a child, a page of its own, offscreen; the levels and fades are checked in the mix
// rendered offline, by the tests shared with native. The context's time runs on whatever the test's steps do, so each
// check waits for it with no time limit, and a voice's end is checked against the least time it can take, one render
// quantum early at most, since that is how far the context's time moves at once.

#include "audio/builtin/audio.h"
#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

constexpr double render_quantum = 128.0 / rate;

static float samples[rate];

// Whether the checks play streamed sounds, each through its worklet, rather than decoded ones: their children's.
static bool streamed;

// A sound of the test waveform, mono at the mix's rate, seconds long, settled: decoded, or streamed where streamed
// holds.
static cog_sound create_waveform_sound(double seconds) {
    uint32_t frames = (uint32_t)(seconds * rate);
    for (uint32_t i = 0; i < frames; i++) samples[i] = waveform_at(i);
    return created_from(wav_of(samples, frames, 1), streamed);
}

// Opens the AudioContext with a voice of sound, stopped at once, so that its time runs from then on.
static void open_audio(cog_sound sound) {
    audio_api->voice_stop(audio_api->sound_play(sound, nullptr), 0);
    platform_api->test_step();
}

// Steps until the context's time reaches time.
static void step_until(double time) {
    while (cog_audio_web_time() < time) platform_api->test_step();
}

static void step_until_ended(cog_voice voice) {
    while (audio_api->voice_is_playing(voice)) platform_api->test_step();
}

// Runs check as the body of an offscreen run, with the audio of a page whose autoplay rule is relaxed.
static void run_checking(void (*check)(void)) {
    checks = check;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking, nullptr));
}

// A one-second voice plays for a second at least, then ends, its handle stale: calls on it do nothing and log nothing.

static void check_playing_to_the_end(void) {
    cog_sound sound = create_waveform_sound(1);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    CHECK(platform_api->test_step());
    CHECK(audio_api->voice_is_playing(voice));
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 1 - render_quantum);
    audio_api->voice_set_volume(voice, 0.5f, 0);
    audio_api->voice_stop(voice, 0);
    CHECK(platform_api->test_step());
}

TEST_CHILD(webaudio_plays_to_the_end) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_playing_to_the_end);
}

TEST(a_one_second_voice_plays_for_a_second_then_ends_its_handle_going_stale) {
    struct test_child child;
    SPAWN(webaudio_plays_to_the_end, &child);
    check_child(&child);
}

// A looping voice plays on past its sound's end, until its stop's fade has passed.

static void check_looping_until_stopped(void) {
    cog_sound sound = create_waveform_sound(0.1);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    step_until(before + 0.5);
    CHECK(audio_api->voice_is_playing(voice));
    double stopped = cog_audio_web_time();
    audio_api->voice_stop(voice, 0.25f);
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - stopped >= 0.25 - render_quantum);
}

TEST_CHILD(webaudio_loops_until_stopped) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_looping_until_stopped);
}

TEST(a_looping_voice_plays_until_stopped_and_ends_once_the_stops_fade_has_passed) {
    struct test_child child;
    SPAWN(webaudio_loops_until_stopped, &child);
    check_child(&child);
}

// A one-second voice paused for half a second ends half a second later, going on from where it was.

static void check_pausing(void) {
    cog_sound sound = create_waveform_sound(1);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    step_until(before + 0.25);
    audio_api->voice_set_paused(voice, true);
    CHECK(platform_api->test_step());
    double paused = cog_audio_web_time();
    step_until(paused + 0.5);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_set_paused(voice, false);
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 1.5 - render_quantum);
}

TEST_CHILD(webaudio_pauses) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_pausing);
}

TEST(a_voice_paused_for_half_a_second_ends_half_a_second_later) {
    struct test_child child;
    SPAWN(webaudio_pauses, &child);
    check_child(&child);
}

// A paused bus holds the voices on it and on the buses under it, which finish once it is unpaused.

static void check_pausing_a_bus(void) {
    cog_sound sound = create_waveform_sound(0.1);
    open_audio(sound);
    cog_bus bus = audio_api->bus_create((cog_bus){}), child = audio_api->bus_create(bus);
    cog_voice on_bus = audio_api->sound_play(sound, &(cog_voice_desc){.bus = bus});
    cog_voice on_child = audio_api->sound_play(sound, &(cog_voice_desc){.bus = child});
    audio_api->bus_set_paused(bus, true);
    double before = cog_audio_web_time();
    step_until(before + 0.5);
    CHECK(audio_api->voice_is_playing(on_bus));
    CHECK(audio_api->voice_is_playing(on_child));
    audio_api->bus_set_paused(bus, false);
    step_until_ended(on_bus);
    step_until_ended(on_child);
}

TEST_CHILD(webaudio_pauses_a_bus) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_pausing_a_bus);
}

TEST(a_paused_bus_holds_every_voice_under_it_and_unpausing_lets_them_finish) {
    struct test_child child;
    SPAWN(webaudio_pauses_a_bus, &child);
    check_child(&child);
}

// Destroying a bus stops its own voices, while its child bus's play on under its parent; destroying a sound stops its
// voices.

static void check_destroying(void) {
    cog_sound sound = create_waveform_sound(0.1), other = create_waveform_sound(0.1);
    cog_bus bus = audio_api->bus_create((cog_bus){}), child = audio_api->bus_create(bus);
    cog_voice on_bus = audio_api->sound_play(sound, &(cog_voice_desc){.bus = bus, .loop = true});
    cog_voice on_child = audio_api->sound_play(sound, &(cog_voice_desc){.bus = child, .loop = true});
    cog_voice of_other = audio_api->sound_play(other, &(cog_voice_desc){.loop = true});
    CHECK(platform_api->test_step());
    audio_api->bus_destroy(bus);
    CHECK(platform_api->test_step());
    CHECK(!audio_api->voice_is_playing(on_bus));
    CHECK(audio_api->voice_is_playing(on_child));
    CHECK(audio_api->voice_is_playing(of_other));
    audio_api->sound_destroy(other);
    CHECK(platform_api->test_step());
    CHECK(!audio_api->voice_is_playing(of_other));
    CHECK(audio_api->voice_is_playing(on_child));
    audio_api->voice_stop(on_child, 0);
    CHECK(platform_api->test_step());
    CHECK(!audio_api->voice_is_playing(on_child));
}

TEST_CHILD(webaudio_destroys) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_destroying);
}

TEST(destroying_a_bus_stops_its_voices_but_not_its_child_buses_and_destroying_a_sound_stops_its_voices) {
    struct test_child child;
    SPAWN(webaudio_destroys, &child);
    check_child(&child);
}

// A failed sound plays no voice: playing it returns 0 and sets the last error.

static const char not_a_wav[] = "certainly not a RIFF WAVE file";
static char play_error[160];

static void check_playing_a_failed_sound(void) {
    cog_sound sound =
        audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){not_a_wav, sizeof not_a_wav}, false);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    CHECK_EQ_UINT(0, audio_api->sound_play(sound, nullptr).id);
    snprintf(play_error, sizeof play_error, "%s", core_api->get_last_error());
    char expected[160];
    snprintf(expected, sizeof expected, "audio_api->sound_play: sound 0x%016" PRIx64 " failed", sound.id);
    CHECK_EQ_STR(expected, play_error);
}

TEST_CHILD(webaudio_plays_a_failed_sound) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_checking(check_playing_a_failed_sound);
}

TEST(playing_a_failed_sound_on_the_web_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(webaudio_plays_a_failed_sound, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(after_version(&child), ": not Ogg Vorbis, MP3 or WAV\nERROR: audio_api->sound_play: sound 0x"));
}

// ---- Streamed voices, each an AudioWorkletNode fed half a second ahead: the same checks, its queue refilled as the
// one-second sounds play.

static void run_streaming(void (*check)(void)) {
    streamed = true;
    run_checking(check);
}

TEST_CHILD(webaudio_streams_to_the_end) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_streaming(check_playing_to_the_end);
}

TEST(a_one_second_streamed_voice_plays_for_a_second_then_ends_its_handle_going_stale) {
    struct test_child child;
    SPAWN(webaudio_streams_to_the_end, &child);
    check_child(&child);
}

TEST_CHILD(webaudio_streams_a_loop_until_stopped) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_streaming(check_looping_until_stopped);
}

TEST(a_looping_streamed_voice_plays_until_stopped_and_ends_once_the_stops_fade_has_passed) {
    struct test_child child;
    SPAWN(webaudio_streams_a_loop_until_stopped, &child);
    check_child(&child);
}

TEST_CHILD(webaudio_pauses_a_stream) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_streaming(check_pausing);
}

TEST(a_streamed_voice_paused_for_half_a_second_ends_half_a_second_later) {
    struct test_child child;
    SPAWN(webaudio_pauses_a_stream, &child);
    check_child(&child);
}

// A one-second streamed voice set to pitch 2 a quarter of a second in plays the rest in half the time, its queue at
// the new pitch at once: it ends after 0.625 s at least.

static void check_pitching_a_stream(void) {
    cog_sound sound = create_waveform_sound(1);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    step_until(before + 0.25);
    audio_api->voice_set_pitch(voice, 2);
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 0.625 - render_quantum);
}

TEST_CHILD(webaudio_pitches_a_stream) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_streaming(check_pitching_a_stream);
}

TEST(a_streamed_voice_set_to_pitch_2_plays_the_rest_of_its_sound_in_half_the_time) {
    struct test_child child;
    SPAWN(webaudio_pitches_a_stream, &child);
    check_child(&child);
}

#endif
