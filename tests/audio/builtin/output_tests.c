// The mix's outputs and the app's lifecycle, checked in the rendered mix: with no output, one warning, sounds loading
// and voices played silently to their end, on a fake stand-in and on miniaudio's null backend; an output appearing
// later, and a changed default, taking the mix on from where it was; iOS's audio session, Ambient, and its
// interruptions; a suspend that holds the mix silent and a resume that goes on from the same sample, the game's own
// pauses of voices and buses kept; and focus loss pausing nothing (architecture.md, Audio, Window events and
// lifecycle, and Testing; audio.h, The mix and Outputs). The system's outputs are a fake, through audio's private
// header, whose output the test pulls the mix for as an output's thread would, so no test opens a real output but on
// GitHub Actions; iOS's notices are the system's own, posted as it posts them. Every engine test runs in a child each,
// since cog_test_run runs once per process, and on a fake surface, making no GPU device.

#include "audio/builtin/audio.h"
#include "../gated.h"
#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// The sound the tests play: 1000 frames of 48 kHz stereo, each sample its own value.

constexpr uint32_t sound_frames = 1000;
static float waveform[sound_frames * 2];

static cog_sound decoded(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = waveform_at(i);
    return decoded_from(wav_of(waveform, sound_frames, 2));
}

// Pulls the mix's next frames into rendered, as an output's thread does.
static void pull(uint32_t frames) {
    memset(rendered, 0xff, (size_t)frames * 2 * sizeof *rendered);
    CHECK_EQ_UINT(frames, cog_audio_render(rendered, frames));
}

// The first of the samples rendered that differs from the waveform's from its frame `from` times scale, or frames * 2
// if none does.
static uint32_t first_unlike(uint32_t frames, uint32_t from, float scale) {
    for (uint32_t i = 0; i < frames * 2; i++)
        if (fabsf(rendered[i] - scale * waveform[from * 2 + i]) > 1e-6f) return i;
    return frames * 2;
}

// The audio warnings logged, counted and kept; the rest of the log goes to mix.h's count_errors.
static uint32_t warnings;
static char last_warning[256];

static void hear_log(void *payload, cog_log_level level, const char *message) {
    if (level != COG_LOG_WARN || strncmp(message, "audio: ", 7) != 0) {
        count_errors(payload, level, message);
        return;
    }
    warnings++;
    snprintf(last_warning, sizeof last_warning, "%s", message);
}

// The system's outputs, faked: its default output's name, or NULL while it has none, and what the mix opened and
// closed, in order. The silent stand-in is a fake too, unless real_silent asks for miniaudio's null backend. The
// system's notices are none, unless watch gives its own.
static struct {
    const char *default_output;
    void (*watch)(bool watching);
    bool real_silent, real_open;
    bool notice_at_close; // the fake's close gives a notice, as AAudio's stream may as it closes
    char heard[256];
} fake;

static cog_audio_outputs real;

static void heard(const char *what) {
    size_t length = strlen(fake.heard);
    snprintf(fake.heard + length, sizeof fake.heard - length, "%s ", what);
}

static bool fake_open(bool silent, char why[cog_audio_why_size]) {
    heard(silent ? "silent" : fake.default_output ? fake.default_output : "none");
    if (!silent && !fake.default_output) {
        snprintf(why, cog_audio_why_size, "the fake has none");
        return false;
    }
    if (silent && fake.real_silent) return fake.real_open = real.open(true, why);
    return true;
}

static void fake_close(void) {
    heard("closed");
    if (fake.notice_at_close) cog_audio_output_changed();
    if (fake.real_open) real.close();
    fake.real_open = false;
}

// Runs check as the body, offscreen with the fake's outputs as the system's, and with no_audio none asked for,
// rendering nothing. The web has no outputs of cog's, so its tests of them skip.
static void run_with_the_fake(const char *default_output, bool no_audio, void (*check)(void)) {
#if defined(__wasm__)
    (void)default_output, (void)no_audio, (void)check;
#else
    real = cog_audio_output;
    fake.default_output = default_output;
    cog_audio_output = (cog_audio_outputs){fake_open, fake_close, fake.watch};
    core_api->on_log(hear_log, nullptr);
    checks = check;
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = no_audio}, body_checking, nullptr));
    CHECK_EQ_UINT(0, errors_logged);
#endif
}

static void run_on_the_fake(const char *default_output, void (*check)(void)) {
    run_with_the_fake(default_output, false, check);
}

static const char no_output[] = "audio: no output, so no sound until one appears: the fake has none";

// No output: one warning and no error; the sound reads READY, the voice played gets a handle, and the stand-in plays it
// to its end. A notice while there is still none warns no more.

static void check_playing_with_no_output(void) {
    cog_sound sound = decoded();
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(sound));
    CHECK(audio_api->has_output()); // none is known to be missing yet
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    CHECK(voice.id);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("none silent ", fake.heard);
    CHECK(!audio_api->has_output());
    CHECK_EQ_UINT(1, warnings);
    CHECK_EQ_STR(no_output, last_warning);
    pull(600);
    CHECK_EQ_UINT(1200, first_unlike(600, 0, 1));
    CHECK(audio_api->voice_is_playing(voice));
    pull(600);
    CHECK(!audio_api->voice_is_playing(voice));
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("none silent closed none silent ", fake.heard);
    CHECK_EQ_UINT(1, warnings);
}

TEST_CHILD(plays_with_no_output) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake(nullptr, check_playing_with_no_output);
}

TEST(with_no_output_one_warning_is_logged_and_no_error_and_a_ready_sounds_voice_plays_silently_to_its_end) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(plays_with_no_output, &child);
    check_child(&child);
}

// A streamed voice on an output, whose frames a background job decodes ahead: silent while its decoder is working, and
// on from where it was, without a frame lost, once the job has them. Of 50 given 49 are heard, each once the one after
// it is there.

// Steps and pulls the mix a frame at a time until it is not silent, and checks that frame as the waveform's `from`.
static void pull_until_heard(uint32_t from) {
    do {
        CHECK(platform_api->test_step());
        pull(1);
    } while (!rendered[0]);
    CHECK_EQ_UINT(2, first_unlike(1, from, 1));
}

static void check_streaming_on_an_output(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = waveform_at(i);
    let_gated_read(0);
    cog_sound sound = create_gated(true);
    settle(sound);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(platform_api->test_step());
        pull(100);
        CHECK_EQ_UINT(200, first_sound(0, 200));
    }
    let_gated_read(50);
    pull_until_heard(0);
    pull(48);
    CHECK_EQ_UINT(96, first_unlike(48, 1, 1));
    pull(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    let_gated_read(UINT64_MAX);
    pull_until_heard(49);
    pull(sound_frames - 50);
    CHECK_EQ_UINT((sound_frames - 50) * 2, first_unlike(sound_frames - 50, 50, 1));
    CHECK(!audio_api->voice_is_playing(voice));
    // Given up while the job waits for its decoder.
    let_gated_read(0);
    voice = audio_api->sound_play(sound, nullptr);
    pull(1);
    wait_for_gated_opened(3);
    audio_api->voice_stop(voice, 0);
    pull(1);
    wait_for_gated_closed();
}

TEST_CHILD(streams_on_an_output) {
    register_gated(sound_frames);
    test_register_builtins();
    test_get_apis();
    run_on_the_fake("speakers", check_streaming_on_an_output);
}

TEST(on_an_output_a_streamed_voice_is_silent_while_its_decoder_works_and_goes_on_from_its_place) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(streams_on_an_output, &child);
    check_child(&child);
}

// The same on miniaudio's null backend, which pulls the mix on a thread of its own at the pace of real time: stepped
// until the voice has ended, with no time limit.

static void check_playing_on_the_null_backend(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(voice.id);
    while (audio_api->voice_is_playing(voice)) CHECK(platform_api->test_step());
    CHECK_EQ_STR("none silent ", fake.heard);
    CHECK(fake.real_open);
    CHECK_EQ_UINT(1, warnings);
}

TEST_CHILD(plays_on_the_null_backend) {
    test_register_builtins();
    test_get_apis();
    fake.real_silent = true;
    run_on_the_fake(nullptr, check_playing_on_the_null_backend);
}

TEST(with_no_output_miniaudios_null_backend_plays_a_voice_to_its_end) {
    SKIP_ON_WEB(web_has_no_outputs);
#ifdef COG_SINGLE_THREAD
    SKIP("single-thread mode opens no output, not even a silent one");
#endif
    struct test_child child;
    SPAWN(plays_on_the_null_backend, &child);
    check_child(&child);
}

// An output appearing later: the mix moves onto it, the voice going on from where the stand-in left it; and once the
// last output goes, the stand-in takes the mix again, warning anew.

static void check_an_output_appearing(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 0, 1));
    fake.default_output = "headphones";
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("none silent closed headphones ", fake.heard);
    CHECK(audio_api->has_output());
    pull(200);
    CHECK_EQ_UINT(400, first_unlike(200, 100, 1));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_UINT(1, warnings);
    fake.default_output = nullptr;
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("none silent closed headphones closed none silent ", fake.heard);
    CHECK_EQ_UINT(2, warnings);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 300, 1));
}

TEST_CHILD(follows_an_output_appearing) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake(nullptr, check_an_output_appearing);
}

TEST(an_output_appearing_later_starts_the_mix_on_it_with_the_voices_playing_on) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(follows_an_output_appearing, &child);
    check_child(&child);
}

// A changed default: the mix moves to it, the voice going on from the same sample, with no warning. A notice before
// any voice has asked for an output opens none.

static void check_a_changed_default(void) {
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("", fake.heard);
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 0, 1));
    fake.default_output = "headphones";
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed headphones ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_UINT(0, warnings);
}

TEST_CHILD(follows_a_changed_default) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake("speakers", check_a_changed_default);
}

TEST(a_changed_default_output_moves_playback_to_it_without_failing_a_voice) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(follows_a_changed_default, &child);
    check_child(&child);
}

// A notice the output gives as it closes, as AAudio's stream may, opens nothing more: the default it closed for is open.

static void check_a_notice_as_the_output_closes(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    fake.notice_at_close = true;
    fake.default_output = "headphones";
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed headphones ", fake.heard);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed headphones ", fake.heard);
    CHECK(audio_api->voice_is_playing(voice));
}

TEST_CHILD(ignores_a_notice_as_the_output_closes) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake("speakers", check_a_notice_as_the_output_closes);
}

TEST(a_notice_the_output_gives_as_it_closes_opens_nothing_more) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(ignores_a_notice_as_the_output_closes, &child);
    check_child(&child);
}

// Android: AAudio disconnects the output's stream as its route changes, such as headphones unplugged, and tells it
// through the stream's error callback, cog's, which moves the mix to the default output, the voice going on from the
// same sample, with no warning.

#if defined(__ANDROID__)
static void check_a_disconnected_stream(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 0, 1));
    fake.default_output = "speakers";
    cog_audio_android_stream_error(nullptr, nullptr, AAUDIO_ERROR_DISCONNECTED);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("headphones closed speakers ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_UINT(0, warnings);
}

TEST_CHILD(reopens_a_disconnected_stream) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake("headphones", check_a_disconnected_stream);
}
#endif

TEST(on_android_a_disconnected_stream_is_reopened_on_the_default_output_and_the_mix_goes_on_from_where_it_was) {
#if defined(__ANDROID__)
    struct test_child child;
    SPAWN(reopens_a_disconnected_stream, &child);
    check_child(&child);
#else
    SKIP("AAudio's streams are Android's");
#endif
}

// iOS: the audio session's category, another in a new process, SoloAmbient, or Playback in iOS 15.5's Simulator, is
// Ambient once the mix has started. An interruption's beginning closes nothing, since Core Audio stops the output
// itself, and its end opens the default anew, the voice going on from the same sample, with no warning; one whose end
// never comes is covered by the resume. A route change as the old output went, such as headphones unplugged, leaves
// the output as it is and logs nothing.

#if defined(__APPLE__) && TARGET_OS_IPHONE
static char category[64];

static void check_the_category(void) {
    cog_audio_ios_category(category, sizeof category);
    CHECK_EQ_STR("AVAudioSessionCategoryAmbient", category);
}

TEST_CHILD(sets_the_category) {
    test_register_builtins();
    test_get_apis();
    cog_audio_ios_category(category, sizeof category);
    CHECK(strcmp(category, "AVAudioSessionCategoryAmbient") != 0);
    fake.watch = cog_audio_ios_watch;
    run_on_the_fake("speakers", check_the_category);
}

// On the real output, which miniaudio opens as a voice plays: its session's category would be PlayAndRecord. Opening
// an output may make sound, so this runs only on GitHub Actions' disposable runner, as sound_tests.c's, playing
// silence with the master bus at 0, and not in single-thread mode, which opens none.

static void check_the_category_on_the_output(void) {
    static float silence[2 * 4800];
    audio_api->bus_set_volume((cog_bus){}, 0, 0);
    audio_api->sound_play(decoded_from(wav_of(silence, 4800, 2)), &(cog_voice_desc){.loop = true});
    CHECK(platform_api->test_step());
    check_the_category();
}

TEST_CHILD(keeps_the_category_on_the_output) {
    test_register_builtins();
    test_get_apis();
    checks = check_the_category_on_the_output;
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking, nullptr));
}

static void check_interruptions(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    pull(100);
    cog_audio_ios_post_interruption(true);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers ", fake.heard);
    cog_audio_ios_post_interruption(false);
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed speakers ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    cog_audio_ios_post_interruption(true);
    platform_api->test_app_suspend();
    CHECK(platform_api->test_step());
    platform_api->test_app_resume();
    CHECK_EQ_STR("speakers closed speakers closed speakers ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 200, 1));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_UINT(0, warnings);
}

TEST_CHILD(follows_interruptions) {
    test_register_builtins();
    test_get_apis();
    fake.watch = cog_audio_ios_watch;
    run_on_the_fake("speakers", check_interruptions);
}

static uint32_t lines_logged;

static void count_lines(void *, cog_log_level, const char *) {
    lines_logged++;
}

static void check_an_old_output_gone(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    pull(100);
    core_api->on_log(count_lines, nullptr);
    cog_audio_ios_post_old_output_gone();
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_UINT(0, lines_logged);
}

TEST_CHILD(keeps_playing_as_the_old_output_goes) {
    test_register_builtins();
    test_get_apis();
    fake.watch = cog_audio_ios_watch;
    run_on_the_fake("speakers", check_an_old_output_gone);
}
#endif

TEST(on_ios_the_audio_sessions_category_once_the_mix_has_started_is_ambient) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    struct test_child child;
    SPAWN(sets_the_category, &child);
    check_child(&child);
#else
    SKIP("the audio session is iOS's");
#endif
}

TEST(on_ios_the_audio_sessions_category_stays_ambient_as_miniaudio_opens_the_output) {
#if !defined(__APPLE__) || !TARGET_OS_IPHONE
    SKIP("the audio session is iOS's");
#else
    if (!on_github_actions()) SKIP("opening an audio output runs only on GitHub Actions");
#ifdef COG_SINGLE_THREAD
    SKIP("single-thread mode opens no audio output");
#endif
    struct test_child child;
    SPAWN(keeps_the_category_on_the_output, &child);
    CHECK_EQ_INT(0, child.exit_code);
#endif
}

TEST(on_ios_an_interruptions_end_opens_the_default_output_anew_as_does_the_resume_after_one_with_no_end) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    struct test_child child;
    SPAWN(follows_interruptions, &child);
    check_child(&child);
#else
    SKIP("the audio session is iOS's");
#endif
}

TEST(on_ios_a_route_change_as_the_old_output_goes_leaves_the_output_playing_and_logs_nothing) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    struct test_child child;
    SPAWN(keeps_playing_as_the_old_output_goes, &child);
    check_child(&child);
#else
    SKIP("the audio session is iOS's");
#endif
}

// The mix's notices start before the body and stop after it, and the output closes as the loop stops. With no_audio
// neither starts, whatever plays and through a suspend and a resume.

static void hear_watching(bool watching) {
    heard(watching ? "watched" : "unwatched");
}

static void check_playing_through_a_suspend(void) {
    CHECK(audio_api->sound_play(decoded(), &(cog_voice_desc){.loop = true}).id);
    CHECK(platform_api->test_step());
    platform_api->test_app_suspend();
    CHECK(platform_api->test_step());
    platform_api->test_app_resume();
    CHECK(platform_api->test_step());
}

TEST_CHILD(starts_and_stops_on_an_output) {
    test_register_builtins();
    test_get_apis();
    fake.watch = hear_watching;
    run_on_the_fake("speakers", check_playing_through_a_suspend);
    CHECK_EQ_STR("watched speakers closed speakers unwatched closed ", fake.heard);
}

TEST(the_mix_watches_the_outputs_from_the_loops_start_to_its_stop_which_closes_the_output) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(starts_and_stops_on_an_output, &child);
    check_child(&child);
}

TEST_CHILD(starts_and_stops_without_an_output) {
    test_register_builtins();
    test_get_apis();
    fake.watch = hear_watching;
    run_with_the_fake("speakers", true, check_playing_through_a_suspend);
    CHECK_EQ_STR("", fake.heard);
    CHECK_EQ_UINT(0, warnings);
}

TEST(a_test_with_no_audio_opens_and_watches_no_output) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(starts_and_stops_without_an_output, &child);
    check_child(&child);
}

// A suspend closes the output, a notice meanwhile opens none, and the resume opens the default as it is then, the voice
// going on from the same sample.

static void check_suspending_on_an_output(void) {
    cog_voice voice = audio_api->sound_play(decoded(), nullptr);
    CHECK(platform_api->test_step());
    pull(100);
    platform_api->test_app_suspend();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed ", fake.heard);
    fake.default_output = "headphones";
    cog_audio_output_changed();
    CHECK(platform_api->test_step());
    CHECK_EQ_STR("speakers closed ", fake.heard);
    platform_api->test_app_resume();
    CHECK_EQ_STR("speakers closed headphones ", fake.heard);
    pull(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    CHECK(audio_api->voice_is_playing(voice));
}

TEST_CHILD(suspends_on_an_output) {
    test_register_builtins();
    test_get_apis();
    run_on_the_fake("speakers", check_suspending_on_an_output);
}

TEST(a_suspend_closes_the_output_and_the_resume_opens_the_default_as_it_is_then) {
    SKIP_ON_WEB(web_has_no_outputs);
    struct test_child child;
    SPAWN(suspends_on_an_output, &child);
    check_child(&child);
}

// Without a device: suspended, the mix renders silence and its voices hold their places; resumed, each goes on from the
// same sample, and a voice the game paused before the suspend is still paused, as is a bus, its voice silent and
// holding its place, until the game unpauses them.

static void check_suspending(void) {
    cog_sound sound = decoded();
    cog_bus bus = audio_api->bus_create((cog_bus){});
    cog_voice going = audio_api->sound_play(sound, nullptr), paused = audio_api->sound_play(sound, nullptr),
              under_paused = audio_api->sound_play(sound, &(cog_voice_desc){.bus = bus});
    render(100);
    CHECK_EQ_UINT(200, first_unlike(100, 0, 3));
    audio_api->voice_set_paused(paused, true);
    audio_api->bus_set_paused(bus, true);
    render(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
    platform_api->test_app_suspend();
    CHECK(platform_api->test_step());
    render(500);
    CHECK_EQ_UINT(1000, first_sound(0, 1000));
    CHECK(audio_api->voice_is_playing(going));
    CHECK(audio_api->voice_is_playing(paused));
    CHECK(audio_api->voice_is_playing(under_paused));
    platform_api->test_app_resume();
    render(100);
    CHECK_EQ_UINT(200, first_unlike(100, 200, 1));
    audio_api->voice_set_paused(paused, false);
    audio_api->bus_set_paused(bus, false);
    render(100);
    for (uint32_t i = 0; i < 200; i++) CHECK_EQ_FLOAT(waveform[600 + i] + 2 * waveform[200 + i], rendered[i], 1e-6);
}

TEST_CHILD(suspends) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_suspending);
}

TEST(while_suspended_the_mix_is_silent_and_at_the_resume_each_voice_goes_on_from_its_sample_the_games_pauses_kept) {
    struct test_child child;
    SPAWN(suspends, &child);
    check_child(&child);
}

// Focus loss pauses nothing: the game decides, through platform_api->on_window_focus.

static void check_losing_focus(void) {
    audio_api->sound_play(decoded(), nullptr);
    render(100);
    platform_api->test_window_focus(false);
    CHECK(platform_api->test_step());
    CHECK(!platform_api->has_window_focus());
    render(100);
    CHECK_EQ_UINT(200, first_unlike(100, 100, 1));
}

TEST_CHILD(loses_focus) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_losing_focus);
}

TEST(losing_the_windows_focus_leaves_the_mix_playing) {
    struct test_child child;
    SPAWN(loses_focus, &child);
    check_child(&child);
}
