// Buses in a tree under the master, checked in the rendered mix: levels multiplied down the tree, a bus's fade, pauses
// that hold every voice under a bus, and destroys that stop a bus's voices and move its child buses to its parent; then
// the values refused, and calls on a destroyed bus, logged as stale (api.md, audio; architecture.md, Audio, Errors and
// Testing). Every engine test runs without an audio device, in a child each, since cog_test_run runs once per process,
// and on a fake surface, making no GPU device.

#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <math.h>

// Calls refused, in this process: buses are created and destroyed without a mix, their calls queued for none.

TEST(a_negative_or_unbounded_bus_volume_or_fade_fails_the_setter_the_masters_too) {
    static const char *const errors[] = {
        "audio_api->bus_set_volume: volume is -1, not 0 or more",
        "audio_api->bus_set_volume: fade_seconds is -0.5, not 0 or more",
        "audio_api->bus_set_volume: volume is nan, not 0 or more",
    };
    for (size_t i = 0; i < sizeof errors / sizeof *errors; i++) EXPECT_ERROR(errors[i]);
    audio_api->bus_set_volume((cog_bus){}, -1, 0);
    CHECK_EQ_STR(errors[0], core_api->get_last_error());
    cog_bus bus = audio_api->bus_create((cog_bus){});
    CHECK(bus.id != 0);
    audio_api->bus_set_volume(bus, 1, -0.5f);
    CHECK_EQ_STR(errors[1], core_api->get_last_error());
    audio_api->bus_set_volume(bus, NAN, 0);
    CHECK_EQ_STR(errors[2], core_api->get_last_error());
    audio_api->bus_destroy(bus);
}

TEST(destroying_the_master_does_nothing_and_logs_nothing) {
    audio_api->bus_destroy((cog_bus){});
    cog_bus bus = audio_api->bus_create((cog_bus){});
    CHECK(bus.id != 0);
    audio_api->bus_destroy(bus);
}

TEST(calls_on_a_destroyed_bus_do_nothing_and_are_logged_as_stale_and_playing_on_it_or_creating_under_it_returns_0) {
    cog_bus parent = audio_api->bus_create((cog_bus){});
    cog_bus bus = audio_api->bus_create(parent);
    CHECK(bus.id != 0 && bus.id != parent.id);
    audio_api->bus_destroy(bus);
    char stale[128];
    snprintf(stale, sizeof stale, "bus 0x%016llx is stale", (unsigned long long)bus.id);
    const char *const calls[] = {"audio_api->bus_destroy", "audio_api->bus_set_volume", "audio_api->bus_set_paused",
                                 "audio_api->sound_play", "audio_api->bus_create"};
    char errors[5][192];
    for (size_t i = 0; i < 5; i++) {
        snprintf(errors[i], sizeof errors[i], "%s: %s", calls[i], stale);
        EXPECT_ERROR(errors[i]);
    }
    audio_api->bus_destroy(bus);
    CHECK_EQ_STR(errors[0], core_api->get_last_error());
    audio_api->bus_set_volume(bus, 0.5f, 0);
    CHECK_EQ_STR(errors[1], core_api->get_last_error());
    audio_api->bus_set_paused(bus, true);
    CHECK_EQ_STR(errors[2], core_api->get_last_error());
    // The bus is checked before the sound, which this one is no handle of.
    CHECK_EQ_UINT(0, audio_api->sound_play((cog_sound){1}, &(cog_voice_desc){.bus = bus}).id);
    CHECK_EQ_STR(errors[3], core_api->get_last_error());
    CHECK_EQ_UINT(0, audio_api->bus_create(bus).id);
    CHECK_EQ_STR(errors[4], core_api->get_last_error());
    audio_api->bus_destroy(parent);
}

// The sounds the engine tests play, from 0 at 48 kHz: a constant, and a stereo waveform whose samples are each their
// own value.

constexpr uint32_t sound_frames = 1000;
constexpr float level = 0.5f;
static float samples[sound_frames * 2];

static cog_sound constant(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) samples[i] = level;
    return decoded_from(wav_of(samples, sound_frames, 2));
}

static cog_sound waveform(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) samples[i] = waveform_at(i);
    return decoded_from(wav_of(samples, sound_frames, 2));
}

static cog_voice play_looping(cog_sound sound, cog_bus bus) {
    return audio_api->sound_play(sound, &(cog_voice_desc){.bus = bus, .loop = true});
}

// The first frame of count rendered whose sides are not both value, or count.
static uint32_t first_frame_unlike(uint32_t count, float value) {
    for (uint32_t i = 0; i < count; i++)
        if (fabsf(rendered[i * 2] - value) > 1e-6f || fabsf(rendered[i * 2 + 1] - value) > 1e-6f) return i;
    return count;
}

// The first frame of count rendered whose samples are not the waveform's, looped, from its sample from, or count.
static uint32_t first_unlike_waveform(uint32_t count, uint32_t from) {
    for (uint32_t i = 0; i < count * 2; i++)
        if (rendered[i] != waveform_at((from + i) % (sound_frames * 2))) return i / 2;
    return count;
}

// Levels: a voice on a bus at 0.5 under a bus at 0.5 renders at a quarter of its own, and the master's volume scales
// it with every other voice.

static void check_levels(void) {
    cog_sound sound = constant();
    cog_bus outer = audio_api->bus_create((cog_bus){});
    cog_bus inner = audio_api->bus_create(outer);
    audio_api->bus_set_volume(outer, 0.5f, 0);
    audio_api->bus_set_volume(inner, 0.5f, 0);
    play_looping(sound, inner);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 4));
    audio_api->bus_set_volume((cog_bus){}, 0.5f, 0);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 8));
    play_looping(sound, (cog_bus){});
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 8 + level / 2));
}

TEST_CHILD(levels) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_levels);
}

TEST(a_voice_on_a_bus_at_half_under_a_bus_at_half_renders_at_a_quarter_and_the_master_scales_everything) {
    struct test_child child;
    SPAWN(levels, &child);
    check_child(&child);
}

// A bus's volume over one second falls linearly in amplitude, frame by frame, to stay at its end.

static void check_fading_a_bus(void) {
    cog_bus bus = audio_api->bus_create((cog_bus){});
    play_looping(constant(), bus);
    render(100);
    audio_api->bus_set_volume(bus, 0.5f, 1);
    render(rate);
    for (uint32_t i = 0; i < rate; i++) {
        double expected = level * (1 - 0.5 * (i + 1) / rate);
        CHECK_EQ_FLOAT(expected, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(expected, rendered[i * 2 + 1], 1e-6);
    }
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 2));
}

TEST_CHILD(fades_a_bus) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_fading_a_bus);
}

TEST(a_bus_volume_set_to_half_over_one_second_falls_linearly_in_amplitude_over_its_frames_and_stays) {
    struct test_child child;
    SPAWN(fades_a_bus, &child);
    check_child(&child);
}

// Pauses: a parent bus paused silences its child bus's voices, which go on from the same sample when it is unpaused;
// a voice paused on its own stays paused; and a stop under a paused bus ends its voice at once.

static void check_pausing_a_bus(void) {
    cog_bus parent = audio_api->bus_create((cog_bus){});
    cog_bus child = audio_api->bus_create(parent);
    cog_sound sound = waveform();
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.bus = child});
    cog_voice held = audio_api->sound_play(sound, &(cog_voice_desc){.bus = child});
    audio_api->voice_set_paused(held, true);
    render(300);
    CHECK_EQ_UINT(300, first_unlike_waveform(300, 0));
    audio_api->bus_set_paused(parent, true);
    render(200);
    CHECK_EQ_UINT(400, first_sound(0, 400));
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->bus_set_paused(parent, false);
    render(200);
    CHECK_EQ_UINT(200, first_unlike_waveform(200, 600));
    audio_api->bus_set_paused(parent, true);
    audio_api->voice_stop(voice, 1);
    render(100);
    CHECK(!audio_api->voice_is_playing(voice));
    CHECK(audio_api->voice_is_playing(held));
    audio_api->bus_set_paused(parent, false);
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
}

TEST_CHILD(pauses_a_bus) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_pausing_a_bus);
}

TEST(pausing_a_parent_bus_silences_its_child_buses_voices_which_resume_from_the_same_sample_and_own_pauses_stay) {
    struct test_child child;
    SPAWN(pauses_a_bus, &child);
    check_child(&child);
}

// Destroys: a bus destroyed stops its voices, whose handles go stale, and its child bus plays on under its parent at
// its own volume; the master's destroy does nothing.

static void check_destroying_a_bus(void) {
    cog_sound sound = constant();
    cog_bus top = audio_api->bus_create((cog_bus){});
    cog_bus doomed = audio_api->bus_create(top);
    cog_bus child = audio_api->bus_create(doomed);
    audio_api->bus_set_volume(top, 0.5f, 0);
    audio_api->bus_set_volume(doomed, 0.5f, 0);
    audio_api->bus_set_volume(child, 0.5f, 0);
    cog_voice own = play_looping(sound, doomed);
    cog_voice moved = play_looping(sound, child);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 4 + level / 8));
    audio_api->bus_destroy(doomed);
    audio_api->bus_destroy((cog_bus){});
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 4));
    CHECK(!audio_api->voice_is_playing(own));
    CHECK(audio_api->voice_is_playing(moved));
    // Still a bus of its own, under its parent's parent.
    audio_api->bus_set_volume(child, 1, 0);
    audio_api->bus_set_volume(top, 0.25f, 0);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 4));
    audio_api->bus_set_volume(child, 2, 0);
    render(100);
    CHECK_EQ_UINT(100, first_frame_unlike(100, level / 2));
}

TEST_CHILD(destroys_a_bus) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_destroying_a_bus);
}

TEST(destroying_a_bus_stops_its_voices_and_its_child_buses_play_on_under_its_parent_at_their_own_volumes) {
    struct test_child child;
    SPAWN(destroys_a_bus, &child);
    check_child(&child);
}
