// Sounds and voices checked in the rendered mix: a WAV decoded and played sample for sample from the step after its
// play, then silence; voices ending, their handles reading false; sounds decoded from a job, failing to, destroyed
// while they play, played while pending, created by a loader, and played once their id failed; the calls refused
// (api.md, audio and Tests; architecture.md, Audio, Resources, Errors and Testing). Every engine test runs without an
// audio device, in a child each, since cog_test_run runs once per process, and on a fake surface, making no GPU device.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// The sound the tests play: 1000 frames of 48 kHz stereo, each sample its own value, in a WAV file of 32-bit floats,
// so the mix gives them back exactly.

constexpr uint32_t sound_frames = 1000, rate = 48000;
static float waveform[sound_frames * 2];
static unsigned char wav[44 + sizeof waveform];

static void put_u16(unsigned char *at, uint16_t value) {
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
}

static void put_u32(unsigned char *at, uint32_t value) {
    put_u16(at, (uint16_t)value);
    put_u16(at + 2, (uint16_t)(value >> 16));
}

static cog_bytes make_wav(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = (float)((i * 37 + i % 2 * 11) % 200) / 200 - 0.5f;
    memcpy(wav, "RIFF", 4);
    put_u32(wav + 4, sizeof wav - 8);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put_u32(wav + 16, 16);
    put_u16(wav + 20, 3); // IEEE float
    put_u16(wav + 22, 2);
    put_u32(wav + 24, rate);
    put_u32(wav + 28, rate * 2 * sizeof(float));
    put_u16(wav + 32, 2 * sizeof(float));
    put_u16(wav + 34, 32);
    memcpy(wav + 36, "data", 4);
    put_u32(wav + 40, sizeof waveform);
    memcpy(wav + 44, waveform, sizeof waveform);
    return COG_BYTES(wav);
}

static const char not_a_wav[] = "certainly not a RIFF WAVE file";

// Calls refused, and handle 0, in this process.

TEST(playing_handle_0_returns_0_silently_and_voice_0_is_not_playing) {
    CHECK_EQ_UINT(0, cog_sound_play((cog_sound){}, nullptr).id);
    CHECK(!cog_voice_is_playing((cog_voice){}));
    CHECK_EQ_UINT(0, cog_sound_create((cog_resource){}, make_wav(), false).id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_sound_get_state((cog_sound){}));
    cog_sound_destroy((cog_sound){});
}

TEST(a_create_into_a_handle_neither_a_loading_ids_nor_from_cog_new_resource_id_returns_0_and_is_logged) {
    EXPECT_ERROR("cog_sound_create: \"audio/not loading.wav\" is an id's handle, which only its loader creates into");
    CHECK_EQ_UINT(0, cog_sound_create(cog_resource_id("audio/not loading.wav"), make_wav(), false).id);
    CHECK_EQ_STR("cog_sound_create: \"audio/not loading.wav\" is an id's handle, which only its loader creates into",
                 cog_get_last_error());
}

TEST(a_streamed_sound_or_data_with_no_bytes_is_refused_with_why) {
    EXPECT_ERROR("cog_sound_create: streaming is not supported yet");
    EXPECT_ERROR("cog_sound_create: data.ptr is NULL with a size of 4");
    CHECK_EQ_UINT(0, cog_sound_create(cog_new_resource_id(), make_wav(), true).id);
    CHECK_EQ_STR("cog_sound_create: streaming is not supported yet", cog_get_last_error());
    CHECK_EQ_UINT(0, cog_sound_create(cog_new_resource_id(), (cog_bytes){nullptr, 4}, false).id);
    CHECK_EQ_STR("cog_sound_create: data.ptr is NULL with a size of 4", cog_get_last_error());
}

TEST(rendering_the_mix_outside_cog_test_run_fails) {
    EXPECT_ERROR("cog_test_audio_render: valid only in cog_test_run's body");
    float samples[4];
    CHECK_EQ_UINT(0, cog_test_audio_render(samples, 2));
}

#if TARGET_OS_OSX

// What the engine tests share: the run, a sound created and decoded, and the mix rendered and compared.

static cog_gfx_texture acquire_none(void) {
    return (cog_gfx_texture){};
}

static void (*checks)(void);

static int body_checking(void *) {
    checks();
    return 0;
}

// Runs check as the body, offscreen without an audio device, rendering nothing, each update calling update.
static void run_without_device(cog_update_fn update, void (*check)(void)) {
    checks = check;
    cog_hooks.acquire = acquire_none;
    cog_on_update(update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body_checking, nullptr));
}

// Steps until sound is no longer pending, however long its decode takes, and gives its state.
static cog_resource_state settle(cog_sound sound) {
    while (cog_sound_get_state(sound) == COG_RESOURCE_PENDING) cog_test_step();
    return cog_sound_get_state(sound);
}

static cog_sound decoded(void) {
    cog_sound sound = cog_sound_create(cog_new_resource_id(), make_wav(), false);
    settle(sound);
    return sound;
}

constexpr uint32_t most_frames = 2048;
static float rendered[most_frames * 2];

// Renders frames, which must all be written.
static void render(uint32_t frames) {
    memset(rendered, 0xff, sizeof rendered);
    CHECK_EQ_UINT(frames, cog_test_audio_render(rendered, frames));
}

// The first index of count samples rendered from at that differs from the waveform's from its frame `from`, or count.
static uint32_t first_unlike(uint32_t at, uint32_t from, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (fabsf(rendered[at + i] - waveform[from * 2 + i]) > 1e-6f) return i;
    return count;
}

// The first index of count samples rendered from at that is not silent, or count.
static uint32_t first_sound(uint32_t at, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (rendered[at + i] != 0) return i;
    return count;
}

// Played from an update: the frames rendered after its step open with the sound, sample for sample, and silence follows
// its end; the voice plays until then, and nothing is logged.

static cog_sound to_play;
static cog_voice played;
static bool play_now;

static void update_playing(void *) {
    if (!play_now) return;
    play_now = false;
    played = cog_sound_play(to_play, nullptr);
}

static void check_playing_to_the_end(void) {
    to_play = decoded();
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_sound_get_state(to_play));
    render(256);
    CHECK_EQ_UINT(512, first_sound(0, 512));
    play_now = true;
    CHECK(cog_test_step());
    CHECK(played.id);
    CHECK(cog_voice_is_playing(played));
    render(600);
    CHECK_EQ_UINT(1200, first_unlike(0, 0, 1200));
    CHECK(cog_voice_is_playing(played));
    render(900);
    CHECK_EQ_UINT(800, first_unlike(0, 600, 800));
    CHECK_EQ_UINT(1000, first_sound(800, 1000));
    CHECK(!cog_voice_is_playing(played));
    render(256);
    CHECK_EQ_UINT(512, first_sound(0, 512));
}

TEST_CHILD(plays_to_the_end) {
    run_without_device(update_playing, check_playing_to_the_end);
}

TEST(a_wav_played_from_an_update_opens_the_mix_after_its_step_sample_for_sample_then_silence_and_its_voice_ends) {
    struct test_child child;
    SPAWN(plays_to_the_end, &child);
    check_child(&child);
}

// Two voices of one sound: the mix sums them.

static void check_playing_twice(void) {
    cog_sound sound = decoded();
    cog_voice a = cog_sound_play(sound, nullptr), b = cog_sound_play(sound, nullptr);
    CHECK(a.id && b.id && a.id != b.id);
    render(100);
    for (uint32_t i = 0; i < 200; i++) CHECK_EQ_FLOAT(2 * waveform[i], rendered[i], 1e-6);
}

TEST_CHILD(plays_twice) {
    run_without_device(nullptr, check_playing_twice);
}

TEST(a_sound_played_twice_gives_two_voices_whose_mix_is_their_sum) {
    struct test_child child;
    SPAWN(plays_twice, &child);
    check_child(&child);
}

// Created from a job: PENDING, then READY; bytes that are no WAV read FAILED, with the reason logged.

typedef struct from_a_job {
    cog_bytes data;
    cog_sound sound;
} from_a_job;

static bool create_in_a_job(void *payload, uint32_t) {
    from_a_job *f = payload;
    f->sound = cog_sound_create(cog_new_resource_id(), f->data, false);
    return true;
}

// Runs a job creating a sound from data, waited for: on a worker, or where there are none, inline, leaving its decode
// to the next step's background work.
static cog_sound create_from_a_job(cog_bytes data) {
    from_a_job f = {.data = data};
    cog_job job = cog_job_run(create_in_a_job, &f, 1, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    return f.sound;
}

static cog_sound failed;

static void check_creating_from_a_job(void) {
    cog_sound sound = create_from_a_job(make_wav());
    CHECK(sound.id);
    // Workers may have decoded it already; the steps decode it otherwise.
    if (!cog_job_get_worker_count()) CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_sound_get_state(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    failed = create_from_a_job((cog_bytes){not_a_wav, sizeof not_a_wav});
    CHECK(failed.id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(failed));
}

TEST_CHILD(creates_from_a_job) {
    run_without_device(nullptr, check_creating_from_a_job);
    printf("failed: 0x%016" PRIx64 "\n", failed.id);
}

TEST(a_sound_created_from_a_job_reads_pending_then_ready_and_bytes_that_are_no_wav_read_failed_with_the_reason_logged) {
    struct test_child child;
    SPAWN(creates_from_a_job, &child);
    CHECK_EQ_INT(0, child.exit_code);
    uint64_t handle = 0;
    const char *line = strstr(child.output, "failed: 0x");
    CHECK(line && sscanf(line, "failed: 0x%" SCNx64, &handle) == 1);
    char expected[160];
    snprintf(expected, sizeof expected, "ERROR: sound 0x%016" PRIx64 ": not a WAV file\nfailed: 0x%016" PRIx64 "\n",
             handle, handle);
    CHECK_EQ_STR(expected, after_version(&child));
}

// A failed sound: playing it returns 0 with the reason in the last error.

static char play_error[160];

static void check_playing_a_failed_sound(void) {
    cog_sound sound = cog_sound_create(cog_new_resource_id(), (cog_bytes){not_a_wav, sizeof not_a_wav}, false);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    CHECK_EQ_UINT(0, cog_sound_play(sound, nullptr).id);
    snprintf(play_error, sizeof play_error, "%s", cog_get_last_error());
    char expected[160];
    snprintf(expected, sizeof expected, "cog_sound_play: sound 0x%016" PRIx64 " failed", sound.id);
    CHECK_EQ_STR(expected, play_error);
}

TEST_CHILD(plays_a_failed_sound) {
    run_without_device(nullptr, check_playing_a_failed_sound);
}

TEST(playing_a_failed_sound_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(plays_a_failed_sound, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(after_version(&child), ": not a WAV file\nERROR: cog_sound_play: sound 0x"));
}

// A sound whose id failed, since its loader's bytes are no WAV: playing it returns 0 with the id in the last error.

static void load_no_wav(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_sound_create(res, (cog_bytes){not_a_wav, sizeof not_a_wav}, false);
}

static void check_playing_a_failed_id(void) {
    cog_sound sound = cog_sound_get("audio/no wav.wav");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    CHECK_EQ_UINT(0, cog_sound_play(sound, nullptr).id);
    CHECK_EQ_STR("cog_sound_play: \"audio/no wav.wav\" failed", cog_get_last_error());
}

TEST_CHILD(plays_a_failed_id) {
    cog_on_resource_request("audio/*.wav", false, load_no_wav, nullptr);
    run_without_device(nullptr, check_playing_a_failed_id);
}

TEST(playing_a_sound_whose_id_failed_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(plays_a_failed_id, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The id's failure is logged on the thread that decoded it, so either line may come first.
    CHECK(strstr(after_version(&child), "ERROR: \"audio/no wav.wav\": sound: not a WAV file\n"));
    CHECK(strstr(after_version(&child), "ERROR: cog_sound_play: \"audio/no wav.wav\" failed\n"));
}

// Destroyed while its voice plays: the mix is silent from the next step on, and the voice ends.

static bool destroy_now;

static void update_destroying(void *) {
    if (!destroy_now) return;
    destroy_now = false;
    cog_sound_destroy(to_play);
}

static void check_destroying_while_playing(void) {
    to_play = decoded();
    cog_voice voice = cog_sound_play(to_play, nullptr);
    render(100);
    CHECK_EQ_UINT(200, first_unlike(0, 0, 200));
    destroy_now = true;
    CHECK(cog_test_step());
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!cog_voice_is_playing(voice));
}

TEST_CHILD(destroys_while_playing) {
    run_without_device(update_destroying, check_destroying_while_playing);
}

TEST(a_sound_destroyed_while_its_voice_plays_leaves_the_mix_silent_from_the_next_step_on) {
    struct test_child child;
    SPAWN(destroys_while_playing, &child);
    check_child(&child);
}

// Pending: an id whose loader waits for the test plays at once, logging nothing, and its voice starts in the mix
// rendered after the sound reads READY. The loader creates into its id's handle, which cog_sound_get gave.

static uint32_t loader_gate;

static void load_when_let(void *, cog_resource res, const char *, cog_bytes, bool) {
    // Where there are workers it waits on one; the steps run it only once the test lets it.
    while (!__atomic_load_n(&loader_gate, __ATOMIC_ACQUIRE)) cog_wait(&loader_gate, 0);
    cog_sound_create(res, make_wav(), false);
}

static void check_playing_while_pending(void) {
    cog_sound sound = cog_sound_get("audio/pending.wav");
    CHECK_EQ_UINT(cog_resource_id("audio/pending.wav").id, sound.id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_sound_get_state(sound));
    cog_voice voice = cog_sound_play(sound, nullptr);
    CHECK(voice.id);
    CHECK(cog_voice_is_playing(voice));
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(cog_voice_is_playing(voice));
    __atomic_store_n(&loader_gate, 1, __ATOMIC_RELEASE);
    cog_wake_all(&loader_gate);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("audio/pending.wav"));
    render(500);
    CHECK_EQ_UINT(1000, first_unlike(0, 0, 1000));
}

TEST_CHILD(plays_while_pending) {
    cog_on_resource_request("audio/*.wav", false, load_when_let, nullptr);
    run_without_device(nullptr, check_playing_while_pending);
}

TEST(a_sound_still_loading_plays_at_once_logging_nothing_and_starts_in_the_mix_rendered_once_it_reads_ready) {
    struct test_child child;
    SPAWN(plays_while_pending, &child);
    check_child(&child);
}

// Under cog_run, the default output plays a voice to its end. Opening an output may make sound, so this runs only on
// GitHub Actions' disposable runner; a runner with no output skips it, as does single-thread mode, which opens none.
// With no time limit: it ends once the voice has, or once the mix reports it has no output.

static const char no_output[] = "audio: no output, so no sound";

static cog_sound on_device;
static cog_voice device_voice;
static bool device_played, had_no_output;

static void update_playing_on_the_device(void *) {
    if (!device_voice.id) {
        if (cog_sound_get_state(on_device) == COG_RESOURCE_READY) device_voice = cog_sound_play(on_device, nullptr);
    } else if (!cog_voice_is_playing(device_voice)) {
        device_played = true;
        cog_quit();
    }
}

// The console's output, and the end of the run once the mix reports no output.
static void log_hearing_no_output(void *, cog_log_level level, const char *message) {
    fprintf(level >= COG_LOG_WARN ? stderr : stdout, "%s\n", message);
    if (strstr(message, no_output)) {
        __atomic_store_n(&had_no_output, true, __ATOMIC_SEQ_CST);
        cog_quit();
    }
}

TEST_CHILD(plays_on_the_device) {
    cog_on_log(log_hearing_no_output, nullptr);
    on_device = cog_sound_create(cog_new_resource_id(), make_wav(), false);
    cog_on_update(update_playing_on_the_device, nullptr);
    cog_run();
    if (__atomic_load_n(&had_no_output, __ATOMIC_SEQ_CST)) printf("%s\n", no_output);
    else CHECK(device_played);
}

TEST(under_cog_run_the_default_output_plays_a_voice_to_its_end) {
    if (!on_github_actions()) SKIP("opening an audio output runs only on GitHub Actions");
#ifdef COG_SINGLE_THREAD
    SKIP("single-thread mode opens no audio output");
#endif
    struct test_child child;
    SPAWN(plays_on_the_device, &child);
    if (strstr(child.output, no_output)) SKIP("%s", no_output);
    CHECK_EQ_INT(0, child.exit_code);
}

// Rendering needs no_audio.

static void check_rendering_with_a_device(void) {
    float samples[4];
    CHECK_EQ_UINT(0, cog_test_audio_render(samples, 2));
}

TEST_CHILD(renders_with_a_device) {
    checks = check_rendering_with_a_device;
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking, nullptr));
}

TEST(rendering_the_mix_without_no_audio_fails) {
    struct test_child child;
    SPAWN(renders_with_a_device, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_test_audio_render: valid only with cog_test_desc's no_audio\n", after_version(&child));
}

#endif
