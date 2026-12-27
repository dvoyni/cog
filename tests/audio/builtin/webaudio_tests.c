// The web's voices and buses on WebAudio, as the AudioContext plays them in its own time: a voice ending by itself, a
// loop stopped, a voice paused, a bus paused and destroyed, a sound destroyed, a failed sound played, and streamed
// voices, through their worklets, ending by themselves, stopped, paused, pitched and waiting for their decoder; and the
// context held while the loop is paused, with no click in what it plays (api.md, audio; architecture.md, Audio). Each
// engine test runs in a child, a page of its own, offscreen; the levels and fades are checked in the mix rendered
// offline, by the tests shared with native. The context's time runs on whatever the test's steps do, so each check
// waits for it with no time limit, and a voice's end is checked against the least time it can take, one render quantum
// early at most, since that is how far the context's time moves at once.

#include "audio/builtin/audio.h"
#include "../gated.h"
#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <math.h>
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

// A voice of a fifth of a second plays for that long at least, then ends, its handle stale: calls on it do nothing and log nothing.

static void check_playing_to_the_end(void) {
    cog_sound sound = create_waveform_sound(0.2);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    CHECK(platform_api->test_step());
    CHECK(audio_api->voice_is_playing(voice));
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 0.2 - render_quantum);
    audio_api->voice_set_volume(voice, 0.5f, 0);
    audio_api->voice_stop(voice, 0);
    CHECK(platform_api->test_step());
}

TEST_CHILD(webaudio_plays_to_the_end) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_playing_to_the_end);
}

TEST(a_voice_plays_for_as_long_as_its_sound_then_ends_its_handle_going_stale) {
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
    step_until(before + 0.25);
    CHECK(audio_api->voice_is_playing(voice));
    double stopped = cog_audio_web_time();
    audio_api->voice_stop(voice, 0.15f);
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - stopped >= 0.15 - render_quantum);
}

TEST_CHILD(webaudio_loops_until_stopped) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_looping_until_stopped);
}

TEST(a_looping_voice_plays_until_stopped_and_ends_once_the_stops_fade_has_passed) {
    struct test_child child;
    SPAWN(webaudio_loops_until_stopped, &child);
    check_child(&child);
}

// A voice paused for a fifth of a second ends a fifth of a second later, going on from where it was.

static void check_pausing(void) {
    cog_sound sound = create_waveform_sound(0.3);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    step_until(before + 0.1);
    audio_api->voice_set_paused(voice, true);
    CHECK(platform_api->test_step());
    double paused = cog_audio_web_time();
    step_until(paused + 0.2);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_set_paused(voice, false);
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 0.5 - render_quantum);
}

TEST_CHILD(webaudio_pauses) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_pausing);
}

TEST(a_voice_paused_for_a_time_ends_that_much_later) {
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
    test_register_builtins();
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
    test_register_builtins();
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
        audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){not_a_wav, sizeof not_a_wav}, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    CHECK_EQ_UINT(0, audio_api->sound_play(sound, nullptr).id);
    snprintf(play_error, sizeof play_error, "%s", core_api->get_last_error());
    char expected[160];
    snprintf(expected, sizeof expected, "audio_api->sound_play: sound 0x%016" PRIx64 " failed", sound.id);
    CHECK_EQ_STR(expected, play_error);
}

TEST_CHILD(webaudio_plays_a_failed_sound) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_playing_a_failed_sound);
}

TEST(playing_a_failed_sound_on_the_web_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(webaudio_plays_a_failed_sound, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(after_version(&child), ": no registered decoder takes the file\nERROR: audio_api->sound_play: sound 0x"));
}

// ---- Streamed voices, each an AudioWorkletNode fed half a second ahead: the same checks, its queue refilled as the
// one-second sounds play.

static void run_streaming(void (*check)(void)) {
    streamed = true;
    run_checking(check);
}

TEST_CHILD(webaudio_streams_to_the_end) {
    test_register_builtins();
    test_get_apis();
    run_streaming(check_playing_to_the_end);
}

TEST(a_streamed_voice_plays_for_as_long_as_its_sound_then_ends_its_handle_going_stale) {
    struct test_child child;
    SPAWN(webaudio_streams_to_the_end, &child);
    check_child(&child);
}

TEST_CHILD(webaudio_streams_a_loop_until_stopped) {
    test_register_builtins();
    test_get_apis();
    run_streaming(check_looping_until_stopped);
}

TEST(a_looping_streamed_voice_plays_until_stopped_and_ends_once_the_stops_fade_has_passed) {
    struct test_child child;
    SPAWN(webaudio_streams_a_loop_until_stopped, &child);
    check_child(&child);
}

TEST_CHILD(webaudio_pauses_a_stream) {
    test_register_builtins();
    test_get_apis();
    run_streaming(check_pausing);
}

TEST(a_streamed_voice_paused_for_a_time_ends_that_much_later) {
    struct test_child child;
    SPAWN(webaudio_pauses_a_stream, &child);
    check_child(&child);
}

// A streamed voice whose decoder is still working stands at its start while the context's time goes on, and plays its
// sound once its frames come, holding its place again where they stop, a tenth of a second each time.

static void check_waiting_for_frames(void) {
    let_gated_read(0);
    cog_sound sound = create_gated(true);
    settle(sound);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    platform_api->test_step();
    step_until(cog_audio_web_time() + 0.2);
    CHECK_EQ_FLOAT(0, get_place(voice), 0);
    let_gated_read(rate / 10);
    double before = cog_audio_web_time();
    step_until(before + 0.25);
    CHECK(audio_api->voice_is_playing(voice));
    CHECK(get_place(voice) <= 0.1f);
    let_gated_read(UINT64_MAX);
    before = cog_audio_web_time();
    step_until_ended(voice);
    CHECK(cog_audio_web_time() - before >= 0.1 - render_quantum);
    wait_for_gated_closed();
}

TEST_CHILD(webaudio_waits_for_a_decoder) {
    register_gated(rate / 5);
    test_register_builtins();
    test_get_apis();
    run_checking(check_waiting_for_frames);
}

TEST(a_streamed_voice_whose_decoder_is_working_stands_where_it_is_and_plays_on_as_its_frames_come) {
    struct test_child child;
    SPAWN(webaudio_waits_for_a_decoder, &child);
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
    test_register_builtins();
    test_get_apis();
    run_streaming(check_pitching_a_stream);
}

TEST(a_streamed_voice_set_to_pitch_2_plays_the_rest_of_its_sound_in_half_the_time) {
    struct test_child child;
    SPAWN(webaudio_pitches_a_stream, &child);
    check_child(&child);
}

// Where a voice is follows the context's time, live, from its start round its loop, and stands while it is paused. A
// streamed one's is told by its worklet, behind it.

static void check_place(void) {
    CHECK(audio_api->has_output());
    cog_sound sound = create_waveform_sound(0.3);
    open_audio(sound);
    double before = cog_audio_web_time();
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    CHECK_EQ_FLOAT(0, get_place(voice), 0);
    float place;
    while ((place = get_place(voice)) < 0.1f) platform_api->test_step();
    CHECK(place <= cog_audio_web_time() - before + 1e-3);
    audio_api->voice_set_paused(voice, true);
    platform_api->test_step();
    double paused = cog_audio_web_time();
    step_until(paused + 0.1);
    place = get_place(voice);
    step_until(paused + 0.2);
    CHECK_EQ_FLOAT(place, get_place(voice), 0);
    CHECK(place <= paused - before + 1e-3);
    audio_api->voice_set_paused(voice, false);
    while (get_place(voice) >= place) platform_api->test_step();
    CHECK(audio_api->has_output());
}

TEST_CHILD(webaudio_tells_a_place) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_place);
}

TEST_CHILD(webaudio_tells_a_streams_place) {
    test_register_builtins();
    test_get_apis();
    run_streaming(check_place);
}

TEST(a_playing_voices_place_moves_with_the_context_and_stands_while_paused) {
    struct test_child child;
    SPAWN(webaudio_tells_a_place, &child);
    check_child(&child);
}

TEST(a_playing_streamed_voices_place_moves_with_the_context_and_stands_while_paused) {
    struct test_child child;
    SPAWN(webaudio_tells_a_streams_place, &child);
    check_child(&child);
}

// ---- The paused loop holds the context: its output fades to silence, the context stops, and it goes on from there as
// the loop does, with no jump at either end larger than the sound's own and a frame of a fade together. A worklet
// between cog.js's output and the page's hears every frame played.

static const char hear_the_output[] =
    "const processor = `registerProcessor('hear-jumps', class extends AudioWorkletProcessor {"
    "  constructor() { super(); this.largest = 0; this.port.onmessage = () => this.port.postMessage(this.largest); }"
    "  process([input]) {"
    "    for (const sample of input[0] ?? []) {"
    "      if (this.last !== undefined) this.largest = Math.max(this.largest, Math.abs(sample - this.last));"
    "      this.last = sample;"
    "    }"
    "    return true;"
    "  }"
    "});`;"
    "const Made = AudioContext;"
    "window.AudioContext = class extends Made {"
    "  constructor(options) {"
    "    super(options);"
    "    this.tap = this.createGain();"
    "    this.tap.connect(super.destination);"
    "    this.audioWorklet.addModule(URL.createObjectURL(new Blob([processor], {type: 'text/javascript'})))"
    "      .then(() => {"
    "        window.cogEar = new AudioWorkletNode(this, 'hear-jumps', {numberOfOutputs: 0});"
    "        cogEar.port.onmessage = ({data}) => { window.cogLargestJump = data; };"
    "        this.tap.connect(cogEar);"
    "      });"
    "  }"
    "  get destination() { return this.tap; }"
    "  async suspend() { await super.suspend(); window.cogStopped = true; }"
    "};";

static void step_until_true(const char *script) {
    while (!test_web_run_script(script)) platform_api->test_step();
}

static void update_nothing(void *) {}

static void check_holding_the_loop(void) {
    test_web_run_script(hear_the_output);
    platform_api->on_update(update_nothing, nullptr);
    // 100 Hz, looping with no jump of its own.
    constexpr double turn = 2 * 3.14159265358979323846 * 100 / rate;
    for (uint32_t i = 0; i < rate; i++) samples[i] = (float)sin(turn * i);
    cog_voice voice = audio_api->sound_play(created_from(wav_of(samples, rate, 1), streamed),
                                            &(cog_voice_desc){.loop = true});
    platform_api->test_step();
    step_until_true("return !!window.cogEar;");
    for (uint32_t i = 0; i < 4; i++) {
        step_until(cog_audio_web_time() + 0.02 + 0.003 * i);
        // Held at once, after one update more, or after several.
        test_web_run_script("window.cogStopped = false;");
        platform_api->loop_step(i % 4);
        step_until_true("return cogStopped;");
        // Its time, which the page may read a little late, stands still.
        double held_at;
        do {
            held_at = cog_audio_web_time();
            for (uint32_t step = 0; step < 3; step++) CHECK(platform_api->test_step());
        } while (cog_audio_web_time() != held_at);
        CHECK(audio_api->voice_is_playing(voice));
        if (i % 2) platform_api->loop_step(1);
        else platform_api->loop_resume();
        step_until(held_at + 0.005);
        platform_api->loop_resume();
    }
    step_until(cog_audio_web_time() + 0.05);
    test_web_run_script("cogEar.port.postMessage(0);");
    step_until_true("return window.cogLargestJump !== undefined;");
    // A mono voice's gain at the centre is sin(π/4), and the hold's fade is 240 frames.
    const double most = sin(3.14159265358979323846 / 4) * (sin(turn) + 1.0 / 240);
    double largest = test_web_run_script("return Math.ceil(cogLargestJump * 1e6);") / 1e6;
    CHECK(largest > 0 && largest <= most);
}

TEST_CHILD(webaudio_holds_with_the_loop) {
    test_register_builtins();
    test_get_apis();
    run_checking(check_holding_the_loop);
}

TEST_CHILD(webaudio_holds_a_stream_with_the_loop) {
    test_register_builtins();
    test_get_apis();
    run_streaming(check_holding_the_loop);
}

TEST(the_paused_loop_stops_the_context_and_its_end_goes_on_with_no_click_at_either_end) {
    struct test_child child;
    SPAWN(webaudio_holds_with_the_loop, &child);
    CHECK_EQ_INT(0, child.exit_code);
    SPAWN(webaudio_holds_a_stream_with_the_loop, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
