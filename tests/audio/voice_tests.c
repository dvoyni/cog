// Voices under the game's control, checked in the rendered mix: the pan law through audio's private header, then pan,
// volume and its fades, stops, pitch, loops and pauses as the mix renders them, counted in its frames; the values
// refused, and the calls on voice 0 and on an ended voice, which do nothing and log nothing (api.md, audio and Tests;
// architecture.md, Audio, Errors and Testing). Every engine test runs without an audio device, in a child each, since
// cog_test_run runs once per process, and on a fake surface, making no GPU device.

#include "audio/audio.h"
#include "cog.h"
#include "cog_test.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

// The pan law, as the mix and spatial voices apply it.

TEST(a_mono_sound_pans_with_equal_power_and_a_stereo_one_balances_keeping_the_near_side) {
    float gains[2];
    cog_audio_pan_gains(1, 0, gains);
    CHECK_EQ_FLOAT(0.7071, gains[0], 1e-4);
    CHECK_EQ_FLOAT(0.7071, gains[1], 1e-4);
    cog_audio_pan_gains(1, -1, gains);
    CHECK_EQ_FLOAT(1, gains[0], 0);
    CHECK_EQ_FLOAT(0, gains[1], 0);
    cog_audio_pan_gains(1, 1, gains);
    CHECK_EQ_FLOAT(0, gains[0], 0);
    CHECK_EQ_FLOAT(1, gains[1], 0);
    cog_audio_pan_gains(2, 0.5f, gains);
    CHECK_EQ_FLOAT(0.5, gains[0], 0);
    CHECK_EQ_FLOAT(1, gains[1], 0);
    cog_audio_pan_gains(2, -0.25f, gains);
    CHECK_EQ_FLOAT(1, gains[0], 0);
    CHECK_EQ_FLOAT(0.75, gains[1], 0);
    cog_audio_pan_gains(2, 0, gains);
    CHECK_EQ_FLOAT(1, gains[0], 0);
    CHECK_EQ_FLOAT(1, gains[1], 0);
}

// Calls refused, and voice 0, in this process: a voice's handle that is not 0 is enough, since values are checked
// before the voice.

TEST(every_voice_call_ignores_voice_0_silently_whatever_its_values) {
    cog_voice none = {};
    cog_voice_stop(none, -1);
    cog_voice_set_volume(none, -1, -1);
    cog_voice_set_pitch(none, 0);
    cog_voice_set_pan(none, 2);
    cog_voice_set_paused(none, true);
    CHECK(!cog_voice_is_playing(none));
}

TEST(a_negative_or_unbounded_volume_or_fade_fails_the_setter) {
    static const char *const errors[] = {
        "cog_voice_set_volume: volume is -1, not 0 or more",
        "cog_voice_set_volume: volume is inf, not 0 or more",
        "cog_voice_set_volume: fade_seconds is -0.5, not 0 or more",
        "cog_voice_set_volume: volume is nan, not 0 or more",
        "cog_voice_stop: fade_seconds is -1, not 0 or more",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    cog_voice voice = {1};
    cog_voice_set_volume(voice, -1, 0);
    CHECK_EQ_STR(errors[0], cog_get_last_error());
    cog_voice_set_volume(voice, INFINITY, 0);
    CHECK_EQ_STR(errors[1], cog_get_last_error());
    cog_voice_set_volume(voice, 1, -0.5f);
    CHECK_EQ_STR(errors[2], cog_get_last_error());
    cog_voice_set_volume(voice, NAN, 0);
    CHECK_EQ_STR(errors[3], cog_get_last_error());
    cog_voice_stop(voice, -1);
    CHECK_EQ_STR(errors[4], cog_get_last_error());
}

TEST(a_pitch_not_above_0_or_a_pan_beyond_1_fails_the_setter) {
    static const char *const errors[] = {
        "cog_voice_set_pitch: pitch is 0, not more than 0",
        "cog_voice_set_pitch: pitch is -2, not more than 0",
        "cog_voice_set_pitch: pitch is inf, not more than 0",
        "cog_voice_set_pan: pan is 1.5, not from -1 to 1",
        "cog_voice_set_pan: pan is -1.01, not from -1 to 1",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    cog_voice voice = {1};
    cog_voice_set_pitch(voice, 0);
    CHECK_EQ_STR(errors[0], cog_get_last_error());
    cog_voice_set_pitch(voice, -2);
    CHECK_EQ_STR(errors[1], cog_get_last_error());
    cog_voice_set_pitch(voice, INFINITY);
    CHECK_EQ_STR(errors[2], cog_get_last_error());
    cog_voice_set_pan(voice, 1.5f);
    CHECK_EQ_STR(errors[3], cog_get_last_error());
    cog_voice_set_pan(voice, -1.01f);
    CHECK_EQ_STR(errors[4], cog_get_last_error());
}

TEST(a_desc_with_a_negative_volume_or_pitch_or_a_pan_beyond_1_makes_playing_return_0_with_why) {
    static const char *const errors[] = {
        "cog_sound_play: desc->volume is -1, not 0 or more",
        "cog_sound_play: desc->pitch is -1, not 0 or more",
        "cog_sound_play: desc->pan is 2, not from -1 to 1",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    cog_sound sound = {1};
    CHECK_EQ_UINT(0, cog_sound_play(sound, &(cog_voice_desc){.volume = -1}).id);
    CHECK_EQ_STR(errors[0], cog_get_last_error());
    CHECK_EQ_UINT(0, cog_sound_play(sound, &(cog_voice_desc){.pitch = -1}).id);
    CHECK_EQ_STR(errors[1], cog_get_last_error());
    CHECK_EQ_UINT(0, cog_sound_play(sound, &(cog_voice_desc){.pan = 2}).id);
    CHECK_EQ_STR(errors[2], cog_get_last_error());
}

#if TARGET_OS_OSX || defined(__wasm__)

// The sounds the engine tests play, each from 0 at 48 kHz: a constant, a sine of 480 Hz, a period of 100 frames, and
// a stereo waveform whose samples are each their own value.

constexpr uint32_t sound_frames = 1000, sine_period = 100;
constexpr float level = 0.5f;
static float samples[sound_frames * 2];

static cog_sound constant(uint32_t channels) {
    for (uint32_t i = 0; i < sound_frames * channels; i++) samples[i] = level;
    return decoded_from(wav_of(samples, sound_frames, channels));
}

static float sine_at(double frame) {
    return (float)sin(2 * 3.14159265358979323846 * frame / sine_period);
}

static cog_sound sine(void) {
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = sine_at(i);
    return decoded_from(wav_of(samples, sound_frames, 1));
}

static cog_sound waveform(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) samples[i] = waveform_at(i);
    return decoded_from(wav_of(samples, sound_frames, 2));
}

// The first frame of count rendered from frame at whose sides are not left and right, or count.
static uint32_t first_frame_unlike(uint32_t at, uint32_t count, float left, float right) {
    for (uint32_t i = at; i < at + count; i++)
        if (fabsf(rendered[i * 2] - left) > 1e-6f || fabsf(rendered[i * 2 + 1] - right) > 1e-6f) return i - at;
    return count;
}

// Checks count frames rendered from the first against a fade of the constant, linear from gain from to gain to over
// frames frames, on both sides: frame i at from + (to - from)·(i + 1)/frames.
static void check_fade(uint32_t count, double from, double to, uint32_t frames) {
    for (uint32_t i = 0; i < count; i++) {
        double expected = level * (from + (to - from) * (i + 1) / frames);
        CHECK_EQ_FLOAT(expected, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(expected, rendered[i * 2 + 1], 1e-6);
    }
}

// The first frame of count rendered whose samples are not the waveform's, looped, from its sample from, or count.
static uint32_t first_unlike_waveform(uint32_t count, uint32_t from) {
    for (uint32_t i = 0; i < count * 2; i++)
        if (rendered[i] != waveform_at((from + i) % (sound_frames * 2))) return i / 2;
    return count;
}

// Pan in the mix: a mono sound at the centre gives each side 0.7071 of it, and at -1 the left alone; a stereo one at
// 0.5 keeps its right and halves its left, and at 1 keeps its right and silences its left.

static void check_panning(void) {
    cog_voice mono = cog_sound_play(constant(1), &(cog_voice_desc){.loop = true});
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level * 0.70710678f, level * 0.70710678f));
    cog_voice_set_pan(mono, -1);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level, 0));
    cog_voice_stop(mono, 0);
    cog_voice stereo = cog_sound_play(constant(2), &(cog_voice_desc){.pan = 0.5f, .loop = true});
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level / 2, level));
    cog_voice_set_pan(stereo, 1);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, 0, level));
}

TEST_CHILD(pans) {
    run_without_device(nullptr, check_panning);
}

TEST(a_mono_voice_pans_with_equal_power_and_a_stereo_one_balances_in_the_mix) {
    struct test_child child;
    SPAWN(pans, &child);
    check_child(&child);
}

// Volume: the desc's at once, then a change over one second falling linearly in amplitude, frame by frame, to stay at
// its end.

static void check_fading_the_volume(void) {
    cog_voice voice = cog_sound_play(constant(2), &(cog_voice_desc){.volume = 0.5f, .loop = true});
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level / 2, level / 2));
    cog_voice_set_volume(voice, 1, 0);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level, level));
    cog_voice_set_volume(voice, 0.5f, 1);
    render(rate);
    check_fade(rate, 1, 0.5, rate);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(0, 100, level / 2, level / 2));
    CHECK(cog_voice_is_playing(voice));
}

TEST_CHILD(fades_the_volume) {
    run_without_device(nullptr, check_fading_the_volume);
}

TEST(a_volume_set_to_half_over_one_second_falls_linearly_in_amplitude_over_its_frames_and_stays) {
    struct test_child child;
    SPAWN(fades_the_volume, &child);
    check_child(&child);
}

// A stop over one second: the voice falls linearly to 0 at the fade's last frame, plays until then, and ends there.

static void check_stopping_with_a_fade(void) {
    cog_voice voice = cog_sound_play(constant(2), &(cog_voice_desc){.loop = true});
    render(100);
    cog_voice_stop(voice, 1);
    // A volume set during the stop leaves its fade as it is.
    cog_voice_set_volume(voice, 1, 0);
    render(rate - 1);
    check_fade(rate - 1, 1, 0, rate);
    CHECK(cog_voice_is_playing(voice));
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(stops_with_a_fade) {
    run_without_device(nullptr, check_stopping_with_a_fade);
}

TEST(a_stop_over_one_second_falls_linearly_to_silence_and_ends_the_voice_at_its_last_frame) {
    struct test_child child;
    SPAWN(stops_with_a_fade, &child);
    check_child(&child);
}

// Pitch: a sine at pitch 2, from its desc or set while it plays, renders at twice its frequency and ends in half the
// time. Each is panned left, where a mono sound keeps its level.

// Checks count frames rendered against the sine from its frame from, every step frames, on the left alone.
static void check_sine(uint32_t count, uint32_t from, uint32_t step) {
    for (uint32_t i = 0; i < count; i++) {
        CHECK_EQ_FLOAT(sine_at(from + (double)i * step), rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(0, rendered[i * 2 + 1], 0);
    }
}

static void check_pitching(void) {
    cog_sound sound = sine();
    cog_voice voice = cog_sound_play(sound, &(cog_voice_desc){.pitch = 2, .pan = -1});
    render(sound_frames / 2);
    check_sine(sound_frames / 2, 0, 2);
    CHECK(!cog_voice_is_playing(voice));
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));

    voice = cog_sound_play(sound, &(cog_voice_desc){.pan = -1});
    render(100);
    check_sine(100, 0, 1);
    cog_voice_set_pitch(voice, 2);
    render((sound_frames - 100) / 2);
    check_sine((sound_frames - 100) / 2, 100, 2);
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(pitches) {
    run_without_device(nullptr, check_pitching);
}

TEST(a_sine_at_pitch_2_renders_at_twice_its_frequency_and_ends_in_half_the_time) {
    struct test_child child;
    SPAWN(pitches, &child);
    check_child(&child);
}

// A loop repeats sample for sample across its seam and never ends by itself, until a stop.

static void check_looping(void) {
    cog_voice voice = cog_sound_play(waveform(), &(cog_voice_desc){.loop = true});
    render(2500);
    CHECK_EQ_UINT(2500, first_unlike_waveform(2500, 0));
    render(rate);
    CHECK_EQ_UINT(rate, first_unlike_waveform(rate, 2500 % sound_frames * 2));
    CHECK(cog_voice_is_playing(voice));
    cog_voice_stop(voice, 0);
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(loops) {
    run_without_device(nullptr, check_looping);
}

TEST(a_looping_voice_repeats_sample_for_sample_at_the_seam_and_never_ends_by_itself) {
    struct test_child child;
    SPAWN(loops, &child);
    check_child(&child);
}

// A pause renders silence while the voice plays on, and an unpause goes on from the sample it held.

static void check_pausing(void) {
    cog_voice voice = cog_sound_play(waveform(), nullptr);
    render(300);
    CHECK_EQ_UINT(300, first_unlike_waveform(300, 0));
    cog_voice_set_paused(voice, true);
    render(500);
    CHECK_EQ_UINT(1000, first_sound(0, 1000));
    CHECK(cog_voice_is_playing(voice));
    cog_voice_set_paused(voice, false);
    render(200);
    CHECK_EQ_UINT(200, first_unlike_waveform(200, 600));
    // A stop while paused ends it at once.
    cog_voice_set_paused(voice, true);
    cog_voice_stop(voice, 1);
    render(100);
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(pauses) {
    run_without_device(nullptr, check_pausing);
}

TEST(a_paused_voice_renders_silence_and_goes_on_from_the_same_sample_when_unpaused) {
    struct test_child child;
    SPAWN(pauses, &child);
    check_child(&child);
}

// Values refused leave the voice as it was, each logged; a desc refused plays nothing.

static void check_refusing(void) {
    cog_sound sound = waveform();
    CHECK_EQ_UINT(0, cog_sound_play(sound, &(cog_voice_desc){.volume = -1}).id);
    cog_voice voice = cog_sound_play(sound, &(cog_voice_desc){.loop = true});
    cog_voice_set_volume(voice, -1, 0);
    cog_voice_set_volume(voice, 0, -1);
    cog_voice_stop(voice, NAN);
    cog_voice_set_pitch(voice, 0);
    cog_voice_set_pan(voice, 1.5f);
    render(sound_frames);
    CHECK_EQ_UINT(sound_frames, first_unlike_waveform(sound_frames, 0));
    CHECK(cog_voice_is_playing(voice));
}

TEST_CHILD(refuses) {
    run_without_device(nullptr, check_refusing);
}

TEST(values_out_of_range_leave_the_voice_as_it_was_and_a_desc_out_of_range_plays_nothing) {
    struct test_child child;
    SPAWN(refuses, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_sound_play: desc->volume is -1, not 0 or more\n"
                 "ERROR: cog_voice_set_volume: volume is -1, not 0 or more\n"
                 "ERROR: cog_voice_set_volume: fade_seconds is -1, not 0 or more\n"
                 "ERROR: cog_voice_stop: fade_seconds is nan, not 0 or more\n"
                 "ERROR: cog_voice_set_pitch: pitch is 0, not more than 0\n"
                 "ERROR: cog_voice_set_pan: pan is 1.5, not from -1 to 1\n",
                 after_version(&child));
}

// An ended voice: every call on it does nothing and logs nothing.

static void check_calling_an_ended_voice(void) {
    cog_voice voice = cog_sound_play(waveform(), nullptr);
    render(sound_frames);
    CHECK(!cog_voice_is_playing(voice));
    cog_voice_set_volume(voice, 1, 0);
    cog_voice_set_pitch(voice, 2);
    cog_voice_set_pan(voice, 1);
    cog_voice_set_paused(voice, true);
    cog_voice_stop(voice, 1);
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(calls_an_ended_voice) {
    run_without_device(nullptr, check_calling_an_ended_voice);
}

TEST(calls_on_a_voice_that_has_ended_do_nothing_and_log_nothing) {
    struct test_child child;
    SPAWN(calls_an_ended_voice, &child);
    check_child(&child);
}

#endif
