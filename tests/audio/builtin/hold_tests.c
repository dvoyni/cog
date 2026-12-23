// The sound held while the loop is paused, checked in the rendered mix, native's and the web's offline one: it fades to
// silence and in again with no click at either end, every voice going on from the frame it held; the calls made
// meanwhile wait; it plays while a step runs, and for the render after one; and the game's own pauses stay
// (architecture.md, Audio; audio.h). Every engine test runs in a child, with no audio device and no GPU's.

#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <math.h>

// The frames of each of the hold's fades, 5 ms.
constexpr uint32_t fade_frames = 240;

// A looping stereo sine of 100 Hz, a whole number of its periods, so that the loop has no jump of its own: any held at a
// peak would fall by half of full scale in one frame.
constexpr uint32_t period = rate / 100, sound_frames = period * 10;
constexpr float peak = 0.5f;

static float sine_at(uint32_t frame) {
    return peak * (float)sin(2 * 3.14159265358979323846 * (frame % period) / period);
}

static cog_sound create_sine(bool stream) {
    static float samples[sound_frames * 2];
    for (uint32_t i = 0; i < sound_frames * 2; i++) samples[i] = sine_at(i / 2);
    return created_from(wav_of(samples, sound_frames, 2), stream);
}

// Renders frames, which must jump between no two of them, nor from the render before, by more than the sine does and a
// frame of a fade together.
static void render_without_click(uint32_t frames) {
    static float before[2];
    const float most = sine_at(1) + peak / fade_frames + 1e-6f;
    float largest = 0;
    render(frames);
    for (uint32_t i = 0; i < frames * 2; i++) {
        largest = fmaxf(largest, fabsf(rendered[i] - before[i % 2]));
        before[i % 2] = rendered[i];
    }
    CHECK(largest <= most);
}

// Whether the frames rendered from frame at to frame to are the sine's from its frame place on.
static bool is_sine(uint32_t at, uint32_t to, uint32_t place) {
    for (uint32_t i = at; i < to; i++)
        for (uint32_t side = 0; side < 2; side++)
            if (fabsf(rendered[i * 2 + side] - sine_at(place + i - at)) > 1e-5f) return false;
    return true;
}

static bool is_silent(uint32_t at, uint32_t to) {
    return first_sound(at * 2, (to - at) * 2) == (to - at) * 2;
}

static bool is_streamed;

static void check_holding(void) {
    audio_api->sound_play(create_sine(is_streamed), &(cog_voice_desc){.loop = true});
    // Held at a peak, at a trough and between, by a render longer than the fade and by shorter ones.
    static const uint32_t cases[][2] = {{period / 4, 1000}, {period * 3 / 4, 100}, {1000, 7}};
    uint32_t place = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        uint32_t played = cases[i][0], length = cases[i][1];
        // Past the fade in, to the case's place in the sine's period.
        uint32_t frames = fade_frames + period - (place + fade_frames) % period + played;
        render_without_click(frames);
        CHECK(is_sine(place ? fade_frames : 0, frames, place ? place + fade_frames : 0));
        place += frames;
        platform_api->loop_pause();
        for (uint32_t rendered_frames = 0; rendered_frames < fade_frames; rendered_frames += length)
            render_without_click(length);
        render_without_click(500);
        CHECK(is_silent(0, 500));
        place += fade_frames;
        platform_api->loop_resume();
    }
    render_without_click(1000);
    CHECK(is_sine(fade_frames, 1000, place + fade_frames));
    // Gone on before the fade out has ended, it turns back from where it is.
    platform_api->loop_pause();
    render_without_click(fade_frames / 2);
    platform_api->loop_resume();
    render_without_click(1000);
    CHECK(is_sine(fade_frames, 1000, place + 1000 + fade_frames / 2 + fade_frames));
}

TEST_CHILD(holds_a_decoded_voice) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_holding);
}

TEST_CHILD(holds_a_streamed_voice) {
    cog_plugin_register_builtins();
    test_get_apis();
    is_streamed = true;
    run_without_device(nullptr, check_holding);
}

TEST(a_paused_loop_holds_the_sound_and_a_resume_goes_on_from_its_frame_with_no_click_at_either_end) {
    struct test_child child;
    SPAWN(holds_a_decoded_voice, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "ERROR"));
    SPAWN(holds_a_streamed_voice, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "ERROR"));
}

// ---- Steps, the last update of the first of which plays a voice.

static cog_sound step_sound;

static void update_nothing(void *) {}

static void update_playing(void *) {
    if (!platform_api->loop_get_steps_left()) audio_api->sound_play(step_sound, &(cog_voice_desc){.loop = true});
}

static void check_stepping(void) {
    step_sound = create_sine(false);
    platform_api->loop_pause();
    render(1000);
    platform_api->on_update(update_playing, nullptr);
    // A step of one update is over before the mix next renders, and plays all the same.
    platform_api->loop_step(1);
    CHECK(platform_api->test_step());
    render_without_click(800);
    CHECK(is_sine(fade_frames, 800, fade_frames));
    render_without_click(1000);
    CHECK(is_silent(fade_frames, 1000));
    // Longer, it plays on between its updates too.
    platform_api->on_update(update_nothing, nullptr);
    platform_api->loop_step(3);
    uint32_t place = 800 + fade_frames;
    for (uint32_t i = 0; i < 5; i++) {
        render_without_click(800);
        CHECK(is_sine(i ? 0 : fade_frames, 800, place + (i ? 0 : fade_frames)));
        place += 800;
        if (i % 2) CHECK(platform_api->test_step());
    }
    CHECK_EQ_UINT(1, platform_api->loop_get_steps_left());
    CHECK(platform_api->test_step());
    render_without_click(800);
    CHECK(is_sine(0, 800, place));
    render_without_click(1000);
    CHECK(is_silent(fade_frames, 1000));
}

TEST_CHILD(steps_the_sound) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_stepping);
}

TEST(sound_plays_while_a_step_runs_and_after_its_last_update_and_what_the_update_played_starts) {
    struct test_child child;
    SPAWN(steps_the_sound, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- The game's own pauses, and its calls while held.

static void check_the_games_pauses(void) {
    cog_sound sound = create_sine(false);
    cog_bus bus = audio_api->bus_create((cog_bus){});
    cog_voice paused = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true}),
              under_paused = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true, .bus = bus}),
              stopped = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true, .volume = 0.5f});
    render(100);
    audio_api->voice_set_paused(paused, true);
    audio_api->bus_set_paused(bus, true);
    render(100);
    platform_api->loop_pause();
    render(1000);
    audio_api->voice_stop(stopped, 0);
    render(1000);
    CHECK(audio_api->voice_is_playing(stopped));
    platform_api->loop_resume();
    render(1000);
    CHECK(!audio_api->voice_is_playing(stopped));
    CHECK(is_silent(0, 1000));
    audio_api->voice_set_paused(paused, false);
    render(1000);
    CHECK(is_sine(0, 1000, 100));
    audio_api->voice_set_paused(paused, true);
    audio_api->bus_set_paused(bus, false);
    render(1000);
    CHECK(is_sine(0, 1000, 100));
    CHECK(audio_api->voice_is_playing(under_paused));
}

TEST_CHILD(keeps_the_games_pauses) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_the_games_pauses);
}

TEST(the_games_pauses_of_a_voice_and_a_bus_outlast_the_loops_and_a_call_made_while_held_waits_for_its_end) {
    struct test_child child;
    SPAWN(keeps_the_games_pauses, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
