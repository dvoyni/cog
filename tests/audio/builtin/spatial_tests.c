// Spatial voices: the falloff and the pan from direction through audio's private header, then the listener and voices'
// positions as the mix renders them, counted in its frames; and the distances and positions refused (api.md, audio;
// architecture.md, Audio and Errors). Every engine test runs without an audio device, in a child each, since
// cog_test_run runs once per process, and on a fake surface, making no GPU device.

#include "audio/builtin/audio.h"
#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

constexpr float pi = 3.14159265358979323846f;

// The listener as cog starts it, at the origin facing -Z, and turned half round about Y to face +Z.
static const cog_audio_listener at_origin = {.orientation.w = 1};

static cog_audio_listener turned_half_round(void) {
    return (cog_audio_listener){.orientation = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, pi)};
}

// The falloff and the pan, as the mix and the web apply them.

TEST(at_the_default_distances_the_gain_is_1_up_to_1_then_inverse_to_0_01_at_100_and_beyond) {
    CHECK_EQ_FLOAT(1, cog_audio_falloff(0, 1, 100), 0);
    CHECK_EQ_FLOAT(1, cog_audio_falloff(0.5f, 1, 100), 0);
    CHECK_EQ_FLOAT(1, cog_audio_falloff(1, 1, 100), 0);
    CHECK_EQ_FLOAT(0.5, cog_audio_falloff(2, 1, 100), 1e-7);
    CHECK_EQ_FLOAT(0.1, cog_audio_falloff(10, 1, 100), 1e-7);
    CHECK_EQ_FLOAT(0.01, cog_audio_falloff(100, 1, 100), 1e-7);
    CHECK_EQ_FLOAT(0.01, cog_audio_falloff(1000, 1, 100), 1e-7);
    CHECK_EQ_FLOAT(0.01, cog_audio_falloff(INFINITY, 1, 100), 1e-7);
}

TEST(the_falloff_starts_at_the_voices_minimum_and_holds_beyond_its_maximum) {
    CHECK_EQ_FLOAT(1, cog_audio_falloff(4, 5, 20), 0);
    CHECK_EQ_FLOAT(0.5, cog_audio_falloff(10, 5, 20), 1e-7);
    CHECK_EQ_FLOAT(0.25, cog_audio_falloff(50, 5, 20), 1e-7);
    CHECK_EQ_FLOAT(1, cog_audio_falloff(50, 3, 3), 0);
}

TEST(a_voice_pans_by_the_sideways_part_of_its_direction_from_the_listener) {
    float gain, pan;
    cog_audio_spatialize(&at_origin, (cog_vec3){10, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.1, gain, 1e-7);
    CHECK_EQ_FLOAT(1, pan, 0);
    cog_audio_spatialize(&at_origin, (cog_vec3){-2, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.5, gain, 1e-7);
    CHECK_EQ_FLOAT(-1, pan, 0);
    cog_audio_spatialize(&at_origin, (cog_vec3){3, 0, -3}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.70710678, pan, 1e-6);
    cog_audio_spatialize(&at_origin, (cog_vec3){0, 0, -5}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0, pan, 0);
    cog_audio_spatialize(&at_origin, (cog_vec3){0, 0, 5}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0, pan, 0);
    cog_audio_spatialize(&at_origin, (cog_vec3){0, 7, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0, pan, 0);
    // At the listener: full volume, centred.
    cog_audio_spatialize(&at_origin, (cog_vec3){0, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(1, gain, 0);
    CHECK_EQ_FLOAT(0, pan, 0);
}

TEST(the_listeners_place_and_orientation_set_the_direction) {
    float gain, pan;
    cog_audio_listener turned = turned_half_round();
    cog_audio_spatialize(&turned, (cog_vec3){10, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.1, gain, 1e-7);
    CHECK_EQ_FLOAT(-1, pan, 1e-6);
    cog_audio_listener moved = {.position = {20, 0, 0}, .orientation.w = 1};
    cog_audio_spatialize(&moved, (cog_vec3){10, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.1, gain, 1e-7);
    CHECK_EQ_FLOAT(-1, pan, 0);
    // An orientation need not be unit: only its direction counts.
    cog_audio_listener scaled = {.orientation.w = 3};
    cog_audio_spatialize(&scaled, (cog_vec3){4, 0, 0}, 1, 100, &gain, &pan);
    CHECK_EQ_FLOAT(0.25, gain, 1e-7);
    CHECK_EQ_FLOAT(1, pan, 0);
}

// Values refused, in this process: a sound's or voice's handle that is not 0 is enough, since values are checked
// before the sound and the voice.

TEST(a_negative_distance_or_a_minimum_above_the_maximum_makes_playing_return_0_with_why) {
    static const char *const errors[] = {
        "audio_api->sound_play: desc->min_distance is -1, not 0 or more",
        "audio_api->sound_play: desc->max_distance is -2, not 0 or more",
        "audio_api->sound_play: desc->min_distance 10 is more than desc->max_distance 5",
        "audio_api->sound_play: desc->min_distance 200 is more than desc->max_distance 100",
        "audio_api->sound_play: desc->min_distance 1 is more than desc->max_distance 0.5",
        "audio_api->sound_play: desc->position is (nan, 0, 0), not finite",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    cog_sound sound = {1};
    const cog_voice_desc descs[] = {
        {.spatial = true, .min_distance = -1},
        {.spatial = true, .max_distance = -2},
        {.spatial = true, .min_distance = 10, .max_distance = 5},
        {.spatial = true, .min_distance = 200},
        {.spatial = true, .max_distance = 0.5f},
        {.spatial = true, .position = {NAN, 0, 0}},
    };
    for (size_t i = 0; i < sizeof descs / sizeof *descs; i++) {
        CHECK_EQ_UINT(0, audio_api->sound_play(sound, &descs[i]).id);
        CHECK_EQ_STR(errors[i], core_api->get_last_error());
    }
}

TEST(a_position_or_orientation_not_finite_fails_the_setter) {
    static const char *const errors[] = {
        "audio_api->voice_set_position: position is (inf, 0, 0), not finite",
        "audio_api->set_listener: position is (0, nan, 0), not finite",
        "audio_api->set_listener: orientation is (0, 0, -inf, 1), not finite",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    audio_api->voice_set_position((cog_voice){1}, (cog_vec3){INFINITY, 0, 0});
    CHECK_EQ_STR(errors[0], core_api->get_last_error());
    audio_api->set_listener((cog_vec3){0, NAN, 0}, cog_quat_identity());
    CHECK_EQ_STR(errors[1], core_api->get_last_error());
    audio_api->set_listener((cog_vec3){}, (cog_quat){0, 0, -INFINITY, 1});
    CHECK_EQ_STR(errors[2], core_api->get_last_error());
}

TEST(setting_the_position_of_voice_0_does_nothing_silently) {
    audio_api->voice_set_position((cog_voice){}, (cog_vec3){NAN, 0, 0});
}

// The sounds the engine tests play, each looping from 0 at 48 kHz: a constant, a sine with a period of 100 frames,
// and a stereo waveform whose samples are each their own value.

constexpr uint32_t sound_frames = 1000, sine_period = 100;
constexpr float level = 0.5f;
static float samples[sound_frames * 2];

static cog_sound constant(void) {
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = level;
    return decoded_from(wav_of(samples, sound_frames, 1));
}

static float sine_at(uint32_t frame) {
    return sinf(2 * pi * (float)(frame % sine_period) / sine_period);
}

static cog_sound sine(void) {
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = sine_at(i);
    return decoded_from(wav_of(samples, sound_frames, 1));
}

static cog_sound waveform(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) samples[i] = waveform_at(i);
    return decoded_from(wav_of(samples, sound_frames, 2));
}

// Checks count frames rendered against left and right.
static void check_sides(uint32_t count, float left, float right) {
    for (uint32_t i = 0; i < count; i++) {
        CHECK_EQ_FLOAT(left, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(right, rendered[i * 2 + 1], 1e-6);
    }
}

// The right and the left: a voice 2 to the listener's right renders on the right alone at half its level, and turning
// the listener half round moves it to the left.

static void check_sides_turning(void) {
    audio_api->sound_play(constant(), &(cog_voice_desc){.spatial = true, .position = {2, 0, 0}, .loop = true});
    render(100);
    check_sides(100, 0, level / 2);
    audio_api->set_listener((cog_vec3){}, turned_half_round().orientation);
    render(100);
    check_sides(100, level / 2, 0);
}

TEST_CHILD(sides) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_sides_turning);
}

TEST(a_voice_on_the_listeners_right_renders_on_the_right_and_turning_the_listener_moves_it_left) {
    struct test_child child;
    SPAWN(sides, &child);
    check_child(&child);
}

// Ahead and behind: a voice 4 ahead and one 4 behind each render equal on both sides, at a quarter of the level by
// the mono law's centre.

static void check_centred(void) {
    cog_sound sound = constant();
    cog_voice ahead =
        audio_api->sound_play(sound, &(cog_voice_desc){.spatial = true, .position = {0, 0, -4}, .loop = true});
    render(100);
    check_sides(100, level / 4 * 0.70710678f, level / 4 * 0.70710678f);
    audio_api->voice_stop(ahead, 0);
    audio_api->sound_play(sound, &(cog_voice_desc){.spatial = true, .position = {0, 0, 4}, .loop = true});
    render(100);
    check_sides(100, level / 4 * 0.70710678f, level / 4 * 0.70710678f);
}

TEST_CHILD(centred) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_centred);
}

TEST(a_voice_ahead_or_behind_renders_equal_on_both_sides_at_the_mono_laws_centre) {
    struct test_child child;
    SPAWN(centred, &child);
    check_child(&child);
}

// A stereo sound played spatial on the listener's right renders the average of its sides on the right alone, its
// desc's pan ignored.

static void check_mono_mix(void) {
    audio_api->sound_play(waveform(),
                          &(cog_voice_desc){.spatial = true, .position = {1, 0, 0}, .pan = -1, .loop = true});
    render(sound_frames);
    for (uint32_t i = 0; i < sound_frames; i++) {
        CHECK_EQ_FLOAT(0, rendered[i * 2], 0);
        CHECK_EQ_FLOAT((waveform_at(i * 2) + waveform_at(i * 2 + 1)) / 2, rendered[i * 2 + 1], 1e-6);
    }
}

TEST_CHILD(mono_mix) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_mono_mix);
}

TEST(a_stereo_sound_played_spatial_renders_its_mono_mix_panned) {
    struct test_child child;
    SPAWN(mono_mix, &child);
    check_child(&child);
}

// Motion: a sine 1 to the right, moved 10 to the left, then the listener moved to 1 behind it, then the sine moved
// 200 ahead of it, beyond the maximum, where it holds 1/100; each change reaches the frames rendered next, and the
// sine goes on sample for sample throughout, its pitch never changed.

static uint32_t sine_frame;

// Renders count frames and checks them against the sine from where the last left off, at left and right.
static void check_sine(uint32_t count, float left, float right) {
    render(count);
    for (uint32_t i = 0; i < count; i++, sine_frame++) {
        CHECK_EQ_FLOAT(sine_at(sine_frame) * left, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(sine_at(sine_frame) * right, rendered[i * 2 + 1], 1e-6);
    }
}

static void check_motion(void) {
    cog_voice voice =
        audio_api->sound_play(sine(), &(cog_voice_desc){.spatial = true, .position = {1, 0, 0}, .loop = true});
    check_sine(150, 0, 1);
    audio_api->voice_set_position(voice, (cog_vec3){-10, 0, 0});
    check_sine(150, 0.1f, 0);
    audio_api->set_listener((cog_vec3){-10, 0, -1}, cog_quat_identity());
    check_sine(150, 0.70710678f, 0.70710678f);
    audio_api->voice_set_position(voice, (cog_vec3){-10, 0, -201});
    check_sine(150, 0.01f * 0.70710678f, 0.01f * 0.70710678f);
}

TEST_CHILD(motion) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_motion);
}

TEST(moving_the_voice_or_the_listener_changes_the_frames_rendered_next_and_never_the_pitch) {
    struct test_child child;
    SPAWN(motion, &child);
    check_child(&child);
}
