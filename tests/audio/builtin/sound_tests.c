// Sounds and voices checked in the rendered mix: a WAV decoded and played sample for sample from the step after its
// play, then silence; voices ending, their handles reading false; sounds decoded from a job, failing to, destroyed
// while they play, played while pending, created by a loader, and played once their id failed; the calls refused; and
// the decoders allocating through a core wrapped first (api.md, audio and Tests; architecture.md, Audio, Resources,
// Errors and Testing). Every engine test runs without an audio device, in a child each, since cog_test_run runs once
// per process, and on a fake surface, making no GPU device.

#include "audio/builtin/audio.h"
#include "core/builtin/core.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "allocations.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// The sound the tests play: 1000 frames of 48 kHz stereo, each sample its own value, in a WAV file of 32-bit floats,
// so the mix gives them back exactly.

constexpr uint32_t sound_frames = 1000;
static float waveform[sound_frames * 2];

static cog_bytes make_wav(void) {
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = waveform_at(i);
    return wav_of(waveform, sound_frames, 2);
}

static const char not_a_wav[] = "certainly not a RIFF WAVE file";

// Calls refused, and handle 0, in this process.

TEST(playing_handle_0_returns_0_silently_and_voice_0_is_not_playing) {
    CHECK_EQ_UINT(0, audio_api->sound_play((cog_sound){}, nullptr).id);
    CHECK(!audio_api->voice_is_playing((cog_voice){}));
    CHECK_EQ_UINT(0, audio_api->sound_create((cog_resource){}, make_wav(), false).id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, audio_api->sound_get_state((cog_sound){}));
    audio_api->sound_destroy((cog_sound){});
}

TEST(a_create_into_a_handle_neither_a_loading_ids_nor_from_cog_new_resource_id_returns_0_and_is_logged) {
    EXPECT_ERROR("audio_api->sound_create: \"audio/not loading.wav\" is an id's handle, which only its loader "
                 "creates into");
    CHECK_EQ_UINT(0, audio_api->sound_create(core_api->resource_id("audio/not loading.wav"), make_wav(), false).id);
    CHECK_EQ_STR("audio_api->sound_create: \"audio/not loading.wav\" is an id's handle, which only its loader "
                 "creates into",
                 core_api->get_last_error());
}

TEST(data_with_no_bytes_is_refused_with_why_decoded_or_streamed) {
    EXPECT_ERROR("audio_api->sound_create: data.ptr is NULL with a size of 4");
    CHECK_EQ_UINT(0, audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){nullptr, 4}, false).id);
    CHECK_EQ_STR("audio_api->sound_create: data.ptr is NULL with a size of 4", core_api->get_last_error());
    CHECK_EQ_UINT(0, audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){nullptr, 4}, true).id);
    CHECK_EQ_STR("audio_api->sound_create: data.ptr is NULL with a size of 4", core_api->get_last_error());
}

TEST(rendering_the_mix_outside_cog_test_run_fails) {
    EXPECT_ERROR("audio_api->test_render: valid only in cog_test_run's body");
    float samples[4];
    CHECK_EQ_UINT(0, audio_api->test_render(samples, 2));
}

static cog_sound decoded(void) {
    return decoded_from(make_wav());
}

// The first index of count samples rendered from at that differs from the waveform's from its frame `from`, or count.
static uint32_t first_unlike(uint32_t at, uint32_t from, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (fabsf(rendered[at + i] - waveform[from * 2 + i]) > 1e-6f) return i;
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
    played = audio_api->sound_play(to_play, nullptr);
}

static void check_playing_to_the_end(void) {
    to_play = decoded();
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(to_play));
    render(256);
    CHECK_EQ_UINT(512, first_sound(0, 512));
    play_now = true;
    CHECK(platform_api->test_step());
    CHECK(played.id);
    CHECK(audio_api->voice_is_playing(played));
    render(600);
    CHECK_EQ_UINT(1200, first_unlike(0, 0, 1200));
    CHECK(audio_api->voice_is_playing(played));
    render(900);
    CHECK_EQ_UINT(800, first_unlike(0, 600, 800));
    CHECK_EQ_UINT(1000, first_sound(800, 1000));
    CHECK(!audio_api->voice_is_playing(played));
    render(256);
    CHECK_EQ_UINT(512, first_sound(0, 512));
}

TEST_CHILD(plays_to_the_end) {
    cog_plugin_register_builtins();
    test_get_apis();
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
    cog_voice a = audio_api->sound_play(sound, nullptr), b = audio_api->sound_play(sound, nullptr);
    CHECK(a.id && b.id && a.id != b.id);
    render(100);
    for (uint32_t i = 0; i < 200; i++) CHECK_EQ_FLOAT(2 * waveform[i], rendered[i], 1e-6);
}

TEST_CHILD(plays_twice) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_playing_twice);
}

TEST(a_sound_played_twice_gives_two_voices_whose_mix_is_their_sum) {
    struct test_child child;
    SPAWN(plays_twice, &child);
    check_child(&child);
}

// Created from a job: PENDING, then READY; bytes of no format read FAILED, with the reason logged.

typedef struct from_a_job {
    cog_bytes data;
    cog_sound sound;
} from_a_job;

static bool create_in_a_job(void *payload, uint32_t) {
    from_a_job *f = payload;
    f->sound = audio_api->sound_create(core_api->new_resource_id(), f->data, false);
    return true;
}

// Runs a job creating a sound from data, waited for: on a worker, or where there are none, inline, leaving its decode
// to the next step's background work.
static cog_sound create_from_a_job(cog_bytes data) {
    from_a_job f = {.data = data};
    cog_job job = core_api->job_run(create_in_a_job, &f, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    return f.sound;
}

static cog_sound failed;

static void check_creating_from_a_job(void) {
    cog_sound sound = create_from_a_job(make_wav());
    CHECK(sound.id);
    // Workers may have decoded it already; the steps decode it otherwise.
    if (!core_api->job_get_worker_count()) CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    failed = create_from_a_job((cog_bytes){not_a_wav, sizeof not_a_wav});
    CHECK(failed.id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(failed));
    wait_for_errors(1);
}

TEST_CHILD(creates_from_a_job) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_errors();
    run_without_device(nullptr, check_creating_from_a_job);
    printf("failed: 0x%016" PRIx64 "\n", failed.id);
}

TEST(a_sound_created_from_a_job_reads_pending_then_ready_and_bytes_of_no_format_read_failed_with_the_reason_logged) {
    struct test_child child;
    SPAWN(creates_from_a_job, &child);
    CHECK_EQ_INT(0, child.exit_code);
    uint64_t handle = 0;
    const char *line = strstr(child.output, "failed: 0x");
    CHECK(line && sscanf(line, "failed: 0x%" SCNx64, &handle) == 1);
    char expected[160];
    snprintf(expected, sizeof expected, "ERROR: sound 0x%016" PRIx64 ": not Ogg Vorbis, MP3 or WAV\nfailed: 0x%016" PRIx64 "\n",
             handle, handle);
    CHECK_EQ_STR(expected, after_version(&child));
}

// A failed sound: its failure is logged once with its id, setting no last error, and playing it returns 0 with the
// reason in the last error.

static char play_error[160];

static void check_playing_a_failed_sound(void) {
    cog_sound sound =
        audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){not_a_wav, sizeof not_a_wav}, false);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    wait_for_errors(1);
    CHECK_EQ_STR("", core_api->get_last_error());
    CHECK_EQ_UINT(0, audio_api->sound_play(sound, nullptr).id);
    snprintf(play_error, sizeof play_error, "%s", core_api->get_last_error());
    char expected[160];
    snprintf(expected, sizeof expected, "audio_api->sound_play: sound 0x%016" PRIx64 " failed", sound.id);
    CHECK_EQ_STR(expected, play_error);
}

TEST_CHILD(plays_a_failed_sound) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_errors();
    run_without_device(nullptr, check_playing_a_failed_sound);
}

TEST(a_failed_sound_is_logged_once_with_its_id_and_playing_it_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(plays_a_failed_sound, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    uint64_t handle = 0;
    CHECK(sscanf(output, "ERROR: sound 0x%" SCNx64, &handle) == 1);
    char expected[200];
    snprintf(expected, sizeof expected,
             "ERROR: sound 0x%016" PRIx64 ": not Ogg Vorbis, MP3 or WAV\nERROR: audio_api->sound_play: sound "
             "0x%016" PRIx64 " failed\n",
             handle, handle);
    CHECK_EQ_STR(expected, output);
}

// A sound whose id failed, since its loader's bytes are of no format: playing it returns 0 with the id in the last error.

static void load_no_wav(void *, cog_resource res, const char *, cog_bytes, bool) {
    audio_api->sound_create(res, (cog_bytes){not_a_wav, sizeof not_a_wav}, false);
}

static void check_playing_a_failed_id(void) {
    cog_sound sound = audio_api->sound_get("audio/no wav.wav");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(sound));
    wait_for_errors(1);
    CHECK_EQ_UINT(0, audio_api->sound_play(sound, nullptr).id);
    CHECK_EQ_STR("audio_api->sound_play: \"audio/no wav.wav\" failed", core_api->get_last_error());
}

TEST_CHILD(plays_a_failed_id) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_errors();
    cog_plugin_register_loader("audio/*.wav", false, load_no_wav, nullptr);
    run_without_device(nullptr, check_playing_a_failed_id);
}

TEST(playing_a_sound_whose_id_failed_returns_0_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(plays_a_failed_id, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: \"audio/no wav.wav\": sound: not Ogg Vorbis, MP3 or WAV\n"
                 "ERROR: audio_api->sound_play: \"audio/no wav.wav\" failed\n",
                 after_version(&child));
}

// Destroyed while its voice plays: the mix is silent from the next step on, and the voice ends.

static bool destroy_now;

static void update_destroying(void *) {
    if (!destroy_now) return;
    destroy_now = false;
    audio_api->sound_destroy(to_play);
}

static void check_destroying_while_playing(void) {
    to_play = decoded();
    cog_voice voice = audio_api->sound_play(to_play, nullptr);
    render(100);
    CHECK_EQ_UINT(200, first_unlike(0, 0, 200));
    destroy_now = true;
    CHECK(platform_api->test_step());
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(destroys_while_playing) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(update_destroying, check_destroying_while_playing);
}

TEST(a_sound_destroyed_while_its_voice_plays_leaves_the_mix_silent_from_the_next_step_on) {
    struct test_child child;
    SPAWN(destroys_while_playing, &child);
    check_child(&child);
}

// Pending: an id whose loader waits for the test plays at once, logging nothing, and its voice starts in the mix
// rendered after the sound reads READY. The loader creates into its id's handle, which audio_api->sound_get gave.

static uint32_t loader_gate;

static void load_when_let(void *, cog_resource res, const char *, cog_bytes, bool) {
    // Where there are workers it waits on one; the steps run it only once the test lets it.
    while (!__atomic_load_n(&loader_gate, __ATOMIC_ACQUIRE)) cog_wait(&loader_gate, 0);
    audio_api->sound_create(res, make_wav(), false);
}

static void check_playing_while_pending(void) {
    cog_sound sound = audio_api->sound_get("audio/pending.wav");
    CHECK_EQ_UINT(core_api->resource_id("audio/pending.wav").id, sound.id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    CHECK(voice.id);
    CHECK(audio_api->voice_is_playing(voice));
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(audio_api->voice_is_playing(voice));
    __atomic_store_n(&loader_gate, 1, __ATOMIC_RELEASE);
    cog_wake_all(&loader_gate);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("audio/pending.wav"));
    render(500);
    CHECK_EQ_UINT(1000, first_unlike(0, 0, 1000));
}

TEST_CHILD(plays_while_pending) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_loader("audio/*.wav", false, load_when_let, nullptr);
    run_without_device(nullptr, check_playing_while_pending);
}

TEST(a_sound_still_loading_plays_at_once_logging_nothing_and_starts_in_the_mix_rendered_once_it_reads_ready) {
    struct test_child child;
    SPAWN(plays_while_pending, &child);
    check_child(&child);
}

// Under cog_run, the default output plays a voice to its end, decoded or streamed, its stream decoded ahead by
// background job items; on a runner with no output, miniaudio's null backend does, silently. Opening an output may make
// sound, so this runs only on GitHub Actions' disposable runner, and not in single-thread mode, which opens none, nor
// on iOS, where the update's platform_api->quit does nothing, so cog_run never returns. With no time limit: it ends
// once the voice has.

static cog_sound on_device;
static cog_voice device_voice;
static bool device_played;

static void update_playing_on_the_device(void *) {
    if (!device_voice.id) {
        if (audio_api->sound_get_state(on_device) == COG_RESOURCE_READY)
            device_voice = audio_api->sound_play(on_device, nullptr);
    } else if (!audio_api->voice_is_playing(device_voice)) {
        device_played = true;
        platform_api->quit();
    }
}

static void play_on_the_device(bool stream) {
    on_device = audio_api->sound_create(core_api->new_resource_id(), make_wav(), stream);
    platform_api->on_update(update_playing_on_the_device, nullptr);
    cog_run();
    CHECK(device_played);
}

TEST_CHILD(plays_on_the_device) {
    cog_plugin_register_builtins();
    test_get_apis();
    play_on_the_device(false);
}

TEST_CHILD(streams_on_the_device) {
    cog_plugin_register_builtins();
    test_get_apis();
    play_on_the_device(true);
}

TEST(under_cog_run_the_default_output_plays_a_voice_to_its_end_decoded_or_streamed) {
#if defined(__wasm__)
    SKIP("the web plays under cog_run on WebAudio, which webaudio_tests.c checks");
#else
    SKIP_QUITTING_ON_IOS();
    if (!on_github_actions()) SKIP("opening an audio output runs only on GitHub Actions");
#endif
#ifdef COG_SINGLE_THREAD
    SKIP("single-thread mode opens no audio output");
#endif
    struct test_child child;
    SPAWN(plays_on_the_device, &child);
    CHECK_EQ_INT(0, child.exit_code);
    SPAWN(streams_on_the_device, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// Rendering needs no_audio.

static void check_rendering_with_a_device(void) {
    float samples[4];
    CHECK_EQ_UINT(0, audio_api->test_render(samples, 2));
}

TEST_CHILD(renders_with_a_device) {
    cog_plugin_register_builtins();
    test_get_apis();
    checks = check_rendering_with_a_device;
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking, nullptr));
}

TEST(rendering_the_mix_without_no_audio_fails) {
    struct test_child child;
    SPAWN(renders_with_a_device, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: audio_api->test_render: valid only with cog_test_desc's no_audio\n", after_version(&child));
}

// ---- the decoders allocating through core

static const unsigned char sine_ogg[] = {
#embed "fixtures/sine.ogg"
};

static const unsigned char sine_mp3[] = {
#embed "fixtures/sine.mp3"
};

// Opens a reader of file, reads its first frames and closes it, checking that the decoder allocated through the
// counting core and freed all it allocated.
static void read_through_the_counting_core(cog_bytes file) {
    int64_t before = test_allocations.allocs;
    char why[cog_audio_why_size];
    cog_audio_format format;
    cog_audio_reader *reader = cog_audio_reader_open(file.ptr, file.size, &format, why);
    CHECK(reader);
    float frames[2 * 256];
    uint64_t read = 0;
    CHECK(cog_audio_reader_read(reader, frames, 256, &read, why));
    CHECK(read > 0);
    cog_audio_reader_close(reader);
    CHECK(test_allocations.allocs > before);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST_CHILD(decodes_through_a_counting_core) {
    test_compose_counting_core();
    read_through_the_counting_core((cog_bytes){sine_ogg, sizeof sine_ogg}); // stb_vorbis
    read_through_the_counting_core((cog_bytes){sine_mp3, sizeof sine_mp3}); // miniaudio's MP3 decoder
    read_through_the_counting_core(make_wav());                             // miniaudio's WAV decoder
}

TEST(a_core_wrapped_first_sees_stb_vorbis_and_miniaudios_decoders_allocate_and_free_through_it) {
    struct test_child child;
    SPAWN(decodes_through_a_counting_core, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
