// Headless audio's mix: voices moved on by the loop's time, a step of 1/60 s being 800 mix frames and what is left of a
// mix frame carried over; the calls applied once a frame; the voices held while the app is suspended, their calls with
// them; no output opened, asked for or not, and none missed; and audio_api->test_render refused (architecture.md,
// Headless audio).

#include "../sounds.h"
#include "cog.h"
#include "run.h"
#include "test.h"

static cog_sound create_silence(uint32_t frames) {
    static float samples[2000];
    return decoded_from(wav_of(samples, frames, 1));
}

// Runs check as the body on headless audio, a device asked for, as a game's loop asks.
static void run_headless(float frame_time, cog_update_fn update, void (*check)(void)) {
    run_with_audio(cog_audio_headless_register, &(cog_test_desc){.frame_time = frame_time}, update, check);
}

static void step(uint32_t times) {
    for (uint32_t i = 0; i < times; i++) CHECK(platform_api->test_step());
}

// ---- A step of 1/60 s, 800 mix frames.

static void check_steps(void) {
    cog_sound whole = create_silence(1600), longer = create_silence(1601);
    // Some steps in, so rounding has had room to add up.
    step(100);
    cog_voice two_steps = audio_api->sound_play(whole, nullptr), three_steps = audio_api->sound_play(longer, nullptr);
    step(1);
    CHECK(audio_api->voice_is_playing(two_steps));
    step(1);
    CHECK(!audio_api->voice_is_playing(two_steps));
    CHECK(audio_api->voice_is_playing(three_steps));
    step(1);
    CHECK(!audio_api->voice_is_playing(three_steps));
}

TEST_CHILD(steps_headless_voices) {
    run_headless(0, nullptr, check_steps);
}

TEST(a_headless_voice_moves_on_by_800_mix_frames_a_step_with_no_output_and_no_warning_of_none) {
    struct test_child child;
    SPAWN(steps_headless_voices, &child);
    check_child(&child);
}

// ---- A step of 1/72000 s, two thirds of a mix frame.

static void check_carrying_over(void) {
    cog_sound sound = create_silence(100);
    // From a whole mix frame, which every third step reaches.
    while (platform_api->loop_frames() % 3) step(1);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    step(149);
    CHECK(audio_api->voice_is_playing(voice));
    step(1);
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(carries_over_part_of_a_mix_frame) {
    run_headless(1.0f / 72000, nullptr, check_carrying_over);
}

TEST(what_is_left_of_a_mix_frame_after_a_step_is_carried_over_to_the_next) {
    struct test_child child;
    SPAWN(carries_over_part_of_a_mix_frame, &child);
    check_child(&child);
}

// ---- The calls, once a frame.

static cog_voice to_stop;

static void update_stopping(void *) {
    audio_api->voice_stop(to_stop, 0);
}

static void check_calls_from_an_update(void) {
    cog_voice voice = audio_api->sound_play(create_silence(2000), &(cog_voice_desc){.loop = true});
    step(1);
    to_stop = voice;
    step(1);
    CHECK(audio_api->voice_is_playing(voice));
    step(1);
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(applies_headless_calls) {
    run_headless(0, update_stopping, check_calls_from_an_update);
}

TEST(a_call_from_an_update_is_applied_by_headless_audio_at_the_next_frame) {
    struct test_child child;
    SPAWN(applies_headless_calls, &child);
    check_child(&child);
}

// ---- Suspended: the voices hold, and so do the calls made meanwhile.

static void check_suspending(void) {
    cog_sound sound = create_silence(1600);
    cog_voice held = audio_api->sound_play(sound, nullptr),
              stopped = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    step(1);
    platform_api->test_app_suspend();
    // The step that suspends applies the calls and moves the voices on by its time first.
    audio_api->voice_set_paused(held, true);
    step(1);
    audio_api->voice_set_paused(held, false);
    audio_api->voice_stop(stopped, 0);
    step(10);
    CHECK(audio_api->voice_is_playing(held));
    CHECK(audio_api->voice_is_playing(stopped));
    platform_api->test_app_resume();
    CHECK(audio_api->voice_is_playing(held));
    step(1);
    CHECK(!audio_api->voice_is_playing(held));
    CHECK(!audio_api->voice_is_playing(stopped));
}

TEST_CHILD(suspends_headless_voices) {
    run_headless(0, nullptr, check_suspending);
}

TEST(headless_voices_hold_their_places_while_the_app_is_suspended) {
    struct test_child child;
    SPAWN(suspends_headless_voices, &child);
    check_child(&child);
}

// ---- Rendering.

static void check_rendering(void) {
    float samples[2] = {1, 1};
    CHECK_EQ_UINT(0, audio_api->test_render(samples, 1));
    CHECK_EQ_FLOAT(1, samples[0], 0);
}

TEST_CHILD(renders_headless) {
    run_headless(0, nullptr, check_rendering);
}

TEST(rendering_headless_audio_fails_and_writes_nothing) {
    struct test_child child;
    SPAWN(renders_headless, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: audio_api->test_render: headless audio mixes nothing\n", after_version(&child));
}
