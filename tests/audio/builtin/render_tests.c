// The mix as audio_api->test_render pulls it with no_audio: a stereo voice played before the first render renders its
// own samples from its first frame, needing no input, each render returning the frames written; and consecutive
// renders continue the mix with no gap or overlap, two of 480 frames giving what one of 960 gives, a fade going on
// across them (api.md, Tests; architecture.md, Testing). On the web each render is an OfflineAudioContext of its own,
// so these check that one picks up where the last left off. Every engine test runs in a child each, since
// cog_test_run runs once per process, and on a fake surface, making no GPU device.

#include "cog.h"
#include "mix.h"
#include "platform_calls.h"
#include "run.h"
#include "test.h"

#include <string.h>


// The sound the tests play: 1000 frames of 48 kHz stereo, each sample its own value.

constexpr uint32_t sound_frames = 1000;
static float waveform[sound_frames * 2];

static cog_sound decoded(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = waveform_at(i);
    return decoded_from(wav_of(waveform, sound_frames, 2));
}

// A stereo voice at full volume, played before the first render: the first frame rendered is its first, and its
// samples come back exactly, then silence once it ends. A render of no frames writes none.

static void check_rendering_from_the_first_frame(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK_EQ_UINT(0, audio_api->test_render(rendered, 0));
    render(sound_frames + 24);
    CHECK(memcmp(waveform, rendered, sizeof waveform) == 0);
    CHECK_EQ_UINT(48, first_sound(sound_frames * 2, 48));
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(render_from_the_first_frame) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_rendering_from_the_first_frame);
}

TEST(a_stereo_voice_played_before_the_first_render_renders_its_own_samples_from_its_first_frame) {
    struct test_child child;
    SPAWN(render_from_the_first_frame, &child);
    check_child(&child);
}

// The mix's start asks whether the test wants a device, and a render checks that it runs in the body, through the
// registry's platform, as a plugin in audio's place would.

static void check_rendering_through_platform(void) {
    CHECK_EQ_UINT(0, audio_api->test_render(rendered, 0));
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(test_body_ok));
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(is_test_without_audio));
}

TEST_CHILD(render_through_a_counting_platform) {
    test_compose_counting_platform();
    run_without_device(nullptr, check_rendering_through_platform);
}

TEST(the_mix_asks_for_no_audio_and_a_render_checks_its_place_in_the_body_through_the_registry_s_platform) {
    struct test_child child;
    SPAWN(render_through_a_counting_platform, &child);
    check_child(&child);
}

// Two renders of 480 frames give what one of 960 gives: a voice fading to half over half a second, 24000 frames,
// rendered once in one piece and once, played anew, in two.

constexpr uint32_t whole_frames = 960;
static float whole[whole_frames * 2];

// Plays the voice anew, its fade begun, to be rendered from its first frame.
static cog_voice play_fading(cog_sound sound) {
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    audio_api->voice_set_volume(voice, 0.5f, 0.5f);
    return voice;
}

static void check_rendering_in_pieces(void) {
    cog_sound sound = decoded();
    cog_voice voice = play_fading(sound);
    render(whole_frames);
    memcpy(whole, rendered, sizeof whole);
    for (uint32_t i = 0; i < whole_frames * 2; i++)
        CHECK_EQ_FLOAT(waveform[i] * (1 - 0.5 * (i / 2 + 1) / 24000), whole[i], 1e-6);
    audio_api->voice_stop(voice, 0);
    render(1);
    CHECK(!audio_api->voice_is_playing(voice));

    play_fading(sound);
    render(whole_frames / 2);
    for (uint32_t i = 0; i < whole_frames; i++) CHECK_EQ_FLOAT(whole[i], rendered[i], 1e-6);
    render(whole_frames / 2);
    for (uint32_t i = 0; i < whole_frames; i++) CHECK_EQ_FLOAT(whole[whole_frames + i], rendered[i], 1e-6);
}

TEST_CHILD(render_in_pieces) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_rendering_in_pieces);
}

TEST(two_renders_of_480_frames_give_what_one_of_960_gives) {
    struct test_child child;
    SPAWN(render_in_pieces, &child);
    check_child(&child);
}

