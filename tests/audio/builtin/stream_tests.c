// Sounds of every format, decoded and streamed, checked in the rendered mix: a WAV of known samples given back the same
// either way, sines in WAV, Ogg Vorbis and MP3 at their frequency, durations, a streamed loop's seam, a WAV's, an Ogg
// Opus's, an Ogg Vorbis's and an MP3's, each Ogg torn midway, streamed voices apart, 300 ms rendered between two steps, a
// streamed voice's stop with a fade, streamed voices panned and spatial, bytes of no format, a streamed sound destroyed
// while it plays, and audio's loaders choosing to stream by length, telling a file's format by its bytes whatever its id's
// extension, failing one that does not decode, registered by audio's plugin alone and reaching audio through the registry
// (api.md, audio and Resources; architecture.md, Audio, Resources, Plugins and Testing). Every engine test runs without an
// audio device, in a child each, since cog_test_run runs once per process, and on a fake surface, making no GPU device.
//
// The fixtures are a second of a 440 Hz sine at 44.1 kHz, made by FFmpeg's sine source: fixtures/sine.ogg in stereo
// with its own Vorbis encoder, fixtures/sine.mp3 in mono with LAME at 64 kb/s, which pads it to 46080 frames.
// fixtures/clicks.opus is libopus's, fixtures/clicks.ogg libvorbis's and fixtures/clicks.mp3 LAME's, as
// tests/decoder/files.h tells, 15001 frames at 48 kHz each. fixtures/long.ogg and fixtures/long.mp3 are 10.5 seconds of
// silence made so, the MP3 at 8 kHz, padded to 10.656, and fixtures/long.opus as many by libopus.

#include "audio/builtin/audio.h"
#include "core/builtin/core.h"
#include "../gated.h"
#include "audio_calls.h"
#include "cog.h"
#include "mix.h"
#include "run.h"
#include "test.h"
#if defined(__wasm__)
#include "decoder/web/web.h"
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>

static const unsigned char sine_ogg[] = {
#embed "fixtures/sine.ogg"
};

static const unsigned char sine_mp3[] = {
#embed "fixtures/sine.mp3"
};

// ---- What the tests share.

// The test waveform, stereo, longer than a streamed voice's ring at the mix's rate, so its reads wrap around it.
constexpr uint32_t long_frames = 40000;
static float waveform[long_frames * 2];

static cog_bytes long_wav(void) {
    for (uint32_t i = 0; i < long_frames * 2; i++) waveform[i] = waveform_at(i);
    return wav_of(waveform, long_frames, 2);
}

// The first index of count samples rendered from at that differs from the waveform's from its frame `from`, its frames
// repeating after `frames` of them, or count.
static uint32_t first_unlike(uint32_t at, uint32_t from, uint32_t frames, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (fabsf(rendered[at + i] - waveform[(from * 2 + i) % (frames * 2)]) > 1e-6f) return i;
    return count;
}

// A game file system mounted at the root in the default's place, serving files from memory.

typedef struct served_file {
    const char *path;
    cog_bytes bytes;
} served_file;

static served_file served[13];

static void serve_read(void *, cog_fs_request request, const char *path) {
    for (size_t i = 0; i < sizeof served / sizeof *served; i++) {
        if (served[i].path && strcmp(served[i].path, path) == 0) {
            fs_api->complete_read(request, COG_FS_OK, served[i].bytes);
            return;
        }
    }
    fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static void serve_stat(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void serve_list(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void serve_release(void *, cog_fs_request) {}

static const cog_fs_reader serving = {serve_read, serve_stat, serve_list, serve_release, nullptr};

static void serve(void) {
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(fs_api->create(&serving, nullptr), "", 0);
}

// ---- A WAV of known samples, streamed, gives them back as decoded: across its ring's wrap, to its end, then silence.

static void check_streaming_a_wav(void) {
    cog_sound streamed = created_from(long_wav(), true), decoded = created_from(long_wav(), false);
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(streamed));
    CHECK(sound_of(streamed)->streamed);
    CHECK(!sound_of(decoded)->streamed);
    CHECK(audio_api->sound_play(streamed, nullptr).id);
    for (uint32_t done = 0; done < long_frames; done += 10000) {
        render(10000);
        CHECK_EQ_UINT(20000, first_unlike(0, done, long_frames, 20000));
    }
    render(1000);
    CHECK_EQ_UINT(2000, first_sound(0, 2000));
}

TEST_CHILD(streams_a_wav) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_streaming_a_wav);
}

TEST(a_streamed_stereo_wav_renders_the_same_samples_as_decoded_then_silence) {
    struct test_child child;
    SPAWN(streams_a_wav, &child);
    check_child(&child);
}

// ---- Sines: each format at its frequency on both channels, decoded and streamed alike, its duration its length.

static float first_render[most_frames * 2];

// The first of count samples where a and b are further apart than most, or count.
static uint32_t first_apart(const float *a, const float *b, uint32_t count, float most) {
    for (uint32_t i = 0; i < count; i++)
        if (!(fabsf(a[i] - b[i]) <= most)) return i;
    return count;
}

// Checks that a sine's streamed render is its decoded one. Natively one resampler renders both, so they match whole,
// sample for sample.
//
// On the web the browser's decodeAudioData resamples a decoded sound to the mix's rate with its sinc resampler, close
// to exact on a 440 Hz sine, and cog resamples a streamed one by linear interpolation, as natively. Between samples h
// apart, linear interpolation is off a curve by at most h²/8 times its second derivative: off a sine of peak a at f Hz
// sampled at r Hz, by a·(2πf/r)²/8, about 2e-4 for the mono WAV at 0.35 a side. The renders may differ by that, and
// by 2e-5 more for the browser's decoders of Vorbis and MP3, whose whole and streamed samples may be rounded apart. They
// are compared from 0.1 s to 0.9 s, where they hold the sine alone: the error grows with the square of the frequency, so
// an encoder's delay and onset before then hold more, and at the sound's ends the sinc's kernel reaches the silence around
// it. An offset between the two of even a tenth of a frame shows, 2e-3 at the sine's slope.
static void check_streamed_as_decoded(const float *decoded, const float *streamed) {
#if defined(__wasm__)
    constexpr double pi = 3.14159265358979323846, decoder_difference = 2e-5;
    const uint32_t from = rate / 10 * 2, to = rate * 9 / 10 * 2;
    float peak = 0;
    for (uint32_t i = from; i < to; i++) peak = fmaxf(peak, fabsf(decoded[i]));
    const double radians_a_frame = 2 * pi * sine_hz / mono_wav_rate;
    const float tolerance = (float)(peak * radians_a_frame * radians_a_frame / 8 + decoder_difference);
#else
    const uint32_t from = 0, to = rate * 2;
    const float tolerance = 0;
#endif
    CHECK_EQ_UINT(to - from, first_apart(decoded + from, streamed + from, to - from, tolerance));
}

// Plays data decoded, then streamed: each renders the sine at its frequency on both channels, from 0.1 s to 0.9 s,
// past any encoder's delay, both alike, and each reads duration.
static void check_sine(cog_bytes data, double duration, bool mono) {
    for (int stream = 0; stream < 2; stream++) {
        cog_sound sound = created_from(data, stream);
        CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(sound));
        CHECK_EQ_FLOAT(duration, audio_api->sound_get_duration(sound), 1e-6);
        cog_voice voice = audio_api->sound_play(sound, nullptr);
        render(rate);
        CHECK_EQ_FLOAT(sine_hz, frequency_of(0, rate / 10, rate * 9 / 10), 0.01);
        CHECK_EQ_FLOAT(sine_hz, frequency_of(1, rate / 10, rate * 9 / 10), 0.01);
        if (mono)
            for (uint32_t i = 0; i < rate; i++) CHECK_EQ_FLOAT(rendered[i * 2], rendered[i * 2 + 1], 0);
        if (!stream) memcpy(first_render, rendered, rate * 2 * sizeof *rendered);
        else check_streamed_as_decoded(first_render, rendered);
        audio_api->voice_stop(voice, 0);
        audio_api->sound_destroy(sound);
    }
}

static void check_sines(void) {
    check_sine(mono_sine_wav(), 1, true);
    check_sine((cog_bytes){sine_ogg, sizeof sine_ogg}, 1, false);
    check_sine((cog_bytes){sine_mp3, sizeof sine_mp3}, 46080.0 / 44100, true);
}

TEST_CHILD(plays_sines) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_sines);
}

TEST(a_sine_in_wav_ogg_vorbis_or_mp3_at_44_1_khz_renders_at_its_frequency_on_both_channels_streamed_as_decoded) {
    struct test_child child;
    SPAWN(plays_sines, &child);
    check_child(&child);
}

// ---- A streamed loop: its sound again from its first frame right after its last, sample for sample.

static void check_streaming_a_loop(void) {
    long_wav();
    cog_sound sound = created_from(wav_of(waveform, 1000, 2), true);
    CHECK(audio_api->sound_play(sound, &(cog_voice_desc){.loop = true}).id);
    render(3500);
    CHECK_EQ_UINT(7000, first_unlike(0, 0, 1000, 7000));
}

TEST_CHILD(streams_a_loop) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_streaming_a_loop);
}

TEST(a_streamed_sound_played_with_loop_repeats_with_no_gap_at_the_seam) {
    struct test_child child;
    SPAWN(streams_a_loop, &child);
    check_child(&child);
}

// ---- An Ogg Opus, an Ogg Vorbis and an MP3 with a tag, whose last packets hold more than their sound, and Opus's and the
// MP3's first too, streamed on a loop: their frames round after round, with no gap at a seam and none lost; a second voice
// at its own place beside it; and the same again in a second run. On the web each voice has a decoder of the browser's,
// let go of with its voice.

static const unsigned char clicks_opus[] = {
#embed "fixtures/clicks.opus"
};

static const unsigned char clicks_ogg[] = {
#embed "fixtures/clicks.ogg"
};
static const unsigned char clicks_mp3[] = {
#embed "fixtures/clicks.mp3"
};
constexpr uint32_t clicks_frames = 15001;

// Reads the clicks of file, at the mix's rate, into waveform: through a stream, since a browser may drop some of a whole
// read's. The decoders' own tests check the one against the other.
static void read_clicks(cog_bytes file) {
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(rate, stream.sample_rate);
    uint32_t at = 0, frames;
    do {
        CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, waveform + at * 2, long_frames - at, &frames));
        at += frames;
    } while (frames);
    CHECK_EQ_UINT(clicks_frames, at);
    cog_decoder_close_stream(&stream);
}

static void check_browser_decoders(uint32_t count) {
#if defined(__wasm__)
    CHECK_EQ_UINT(count, cog_decoder_web_count());
#else
    (void)count;
#endif
}

static void check_looping(cog_bytes file) {
    read_clicks(file);
    cog_sound sound = created_from(file, true);
    for (int run = 0; run < 2; run++) {
        check_browser_decoders(0);
        cog_voice first = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
        render(40000);
        CHECK_EQ_UINT(80000, first_unlike(0, 0, clicks_frames, 80000));
        if (!run) memcpy(first_render, rendered, 80000 * sizeof *rendered);
        else CHECK(memcmp(first_render, rendered, 80000 * sizeof *rendered) == 0);
        cog_voice second = audio_api->sound_play(sound, nullptr);
        render(10000);
        for (uint32_t i = 0; i < 20000; i++)
            CHECK_EQ_FLOAT(waveform[(80000 + i) % (clicks_frames * 2)] + waveform[i], rendered[i], 1e-6);
        check_browser_decoders(2);
        audio_api->voice_stop(first, 0);
        // The second alone, the first's decoder let go of, to its end.
        render(1000);
        for (uint32_t i = 0; i < 2000; i++) CHECK_EQ_FLOAT(waveform[20000 + i], rendered[i], 1e-6);
        check_browser_decoders(1);
        render(5000);
        for (uint32_t i = 0; i < 10000; i++)
            CHECK_EQ_FLOAT(22000 + i < clicks_frames * 2 ? waveform[22000 + i] : 0, rendered[i], 1e-6);
        CHECK(!audio_api->voice_is_playing(second));
    }
    check_browser_decoders(0);
}

static void check_looping_opus(void) {
    check_looping((cog_bytes){clicks_opus, sizeof clicks_opus});
}

static void check_looping_vorbis(void) {
    check_looping((cog_bytes){clicks_ogg, sizeof clicks_ogg});
}

TEST_CHILD(streams_an_opus_loop) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_looping_opus);
}

TEST(a_streamed_ogg_opus_loops_with_no_gap_beside_another_voice_of_it_and_renders_the_same_each_run) {
    struct test_child child;
    SPAWN(streams_an_opus_loop, &child);
    check_child(&child);
}

TEST_CHILD(streams_a_vorbis_loop) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_looping_vorbis);
}

static void check_looping_mp3(void) {
    check_looping((cog_bytes){clicks_mp3, sizeof clicks_mp3});
}

TEST_CHILD(streams_an_mp3_loop) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_looping_mp3);
}

TEST(a_streamed_ogg_vorbis_loops_with_no_gap_beside_another_voice_of_it_and_renders_the_same_each_run) {
    struct test_child child;
    SPAWN(streams_a_vorbis_loop, &child);
    check_child(&child);
}

TEST(a_streamed_mp3_with_a_tag_loops_with_no_gap_beside_another_voice_of_it_and_renders_the_same_each_run) {
    struct test_child child;
    SPAWN(streams_an_mp3_loop, &child);
    check_child(&child);
}

// One torn midway, at the byte at, plays up to there, and is silent for the rest of its frames and of its loop's rounds,
// logged once.

static void check_torn(cog_bytes file, size_t at, uint32_t frame) {
    read_clicks(file);
    static unsigned char torn[sizeof clicks_ogg + sizeof clicks_opus];
    memcpy(torn, file.ptr, file.size);
    torn[at] = 'X';
    cog_sound sound = created_from((cog_bytes){torn, file.size}, true);
    CHECK_EQ_FLOAT((double)clicks_frames / rate, audio_api->sound_get_duration(sound), 1e-7);
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    render(40000);
    CHECK_EQ_UINT(frame * 2, first_unlike(0, 0, clicks_frames, frame * 2));
    CHECK_EQ_UINT(80000 - frame * 2, first_sound(frame * 2, 80000 - frame * 2));
    CHECK(audio_api->voice_is_playing(voice));
    check_browser_decoders(0);
}

// Each at the third of its sound's pages, by the frame it begins at, Opus's 312 less than its place.
static void check_torn_opus(void) {
    check_torn((cog_bytes){clicks_opus, sizeof clicks_opus}, 3805, 9600 - 312);
}

static void check_torn_vorbis(void) {
    check_torn((cog_bytes){clicks_ogg, sizeof clicks_ogg}, 4606, 5696);
}

TEST_CHILD(streams_a_torn_opus) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_torn_opus);
}

TEST_CHILD(streams_a_torn_vorbis) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_torn_vorbis);
}

// Fails unless child ended well and logged one line, of a sound that does not decode for reason.
static void check_logged_once(const struct test_child *child, const char *reason) {
    CHECK_EQ_INT(0, child->exit_code);
    const char *output = after_version(child), *found = strstr(output, reason);
    CHECK(strncmp(output, "ERROR: sound 0x", 15) == 0);
    CHECK(found);
    CHECK_EQ_STR("\n", strchr(found, '\n'));
}

TEST(a_streamed_ogg_opus_or_vorbis_torn_midway_is_silent_from_there_on_logged_once) {
    struct test_child child;
    SPAWN(streams_a_torn_opus, &child);
    check_logged_once(&child, ": the Ogg Opus does not decode: ");
    SPAWN(streams_a_torn_vorbis, &child);
    check_logged_once(&child, ": the Ogg Vorbis does not decode: ");
}

// ---- An Ogg Opus decoded, on a loop: its frames round after round too, natively the streamed ones.

static void check_looping_decoded_opus(void) {
    const cog_bytes file = {clicks_opus, sizeof clicks_opus};
    read_clicks(file);
    cog_sound sound = created_from(file, false);
    CHECK_EQ_FLOAT((double)clicks_frames / rate, audio_api->sound_get_duration(sound), 1e-7);
    audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    render(40000);
    CHECK_EQ_UINT(80000, first_unlike(0, 0, clicks_frames, 80000));
}

TEST_CHILD(loops_a_decoded_opus) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_looping_decoded_opus);
}

TEST(a_decoded_ogg_opus_loops_with_no_gap_as_its_stream_does) {
    struct test_child child;
    SPAWN(loops_a_decoded_opus, &child);
    check_child(&child);
}

// ---- Streamed: READY with nothing decoded, and two voices started apart each at its own place.

static void check_streamed_voices_apart(void) {
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), long_wav(),
                                              &(cog_sound_desc){.streaming = COG_SOUND_STREAM_ALWAYS});
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    const cog_audio_sound *s = sound_of(sound);
    CHECK(!s->frames);
    CHECK_EQ_UINT(long_frames, s->frame_count);
    CHECK(audio_api->sound_play(sound, nullptr).id);
    render(300);
    CHECK_EQ_UINT(600, first_unlike(0, 0, long_frames, 600));
    CHECK(audio_api->sound_play(sound, nullptr).id);
    render(500);
    for (uint32_t i = 0; i < 1000; i++) CHECK_EQ_FLOAT(waveform[600 + i] + waveform[i], rendered[i], 1e-6);
}

TEST_CHILD(streams_voices_apart) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_streamed_voices_apart);
}

TEST(a_streamed_sound_reads_ready_before_it_is_decoded_and_two_voices_started_apart_play_each_its_own_place) {
    struct test_child child;
    SPAWN(streams_voices_apart, &child);
    check_child(&child);
}

// ---- 300 ms rendered between two steps, twice: the streamed voice plays on through each, never silent.

constexpr uint32_t frames_300_ms = rate * 3 / 10;

static void check_rendering_between_steps(void) {
    cog_sound sound = created_from(long_wav(), true);
    CHECK(audio_api->sound_play(sound, nullptr).id);
    for (uint32_t done = 0; done < 2 * frames_300_ms; done += frames_300_ms) {
        CHECK(platform_api->test_step());
        render(frames_300_ms);
        CHECK_EQ_UINT(frames_300_ms * 2, first_unlike(0, done, long_frames, frames_300_ms * 2));
    }
}

TEST_CHILD(streams_between_steps) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_rendering_between_steps);
}

TEST(a_streamed_voice_rendered_300_ms_at_a_time_between_steps_plays_on_without_silence) {
    struct test_child child;
    SPAWN(streams_between_steps, &child);
    check_child(&child);
}

// ---- A streamed voice stopped over 20 ms: it falls linearly to 0 at the fade's last frame, then ends, its handle
// stale.

static void check_stopping_a_stream(void) {
    constexpr uint32_t fade_frames = rate / 50;
    cog_sound sound = created_from(long_wav(), true);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    render(100);
    audio_api->voice_stop(voice, 0.02f);
    render(fade_frames - 1);
    for (uint32_t i = 0; i < (fade_frames - 1) * 2; i++)
        CHECK_EQ_FLOAT(waveform[200 + i] * (1 - (double)(i / 2 + 1) / fade_frames), rendered[i], 1e-6);
    CHECK(audio_api->voice_is_playing(voice));
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(streams_stopped_with_a_fade) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_stopping_a_stream);
}

TEST(a_streamed_voice_stopped_with_a_fade_falls_to_silence_then_ends_its_handle_going_stale) {
    struct test_child child;
    SPAWN(streams_stopped_with_a_fade, &child);
    check_child(&child);
}

// ---- Streamed voices pan and spatialize as decoded ones: a mono voice panned hard left, then hard right, and a stereo
// voice two metres to the listener's right, mixed to mono, at half its level and on the right alone.

static void check_panning_streams(void) {
    long_wav();
    cog_sound mono = created_from(wav_of(waveform, 20000, 1), true);
    cog_voice voice = audio_api->sound_play(mono, &(cog_voice_desc){.pan = -1});
    render(1000);
    for (uint32_t i = 0; i < 1000; i++) {
        CHECK_EQ_FLOAT(waveform[i], rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(0, rendered[i * 2 + 1], 1e-6);
    }
    audio_api->voice_set_pan(voice, 1);
    render(1000);
    for (uint32_t i = 0; i < 1000; i++) {
        CHECK_EQ_FLOAT(0, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT(waveform[1000 + i], rendered[i * 2 + 1], 1e-6);
    }
    audio_api->voice_stop(voice, 0);
    cog_sound stereo = created_from(long_wav(), true);
    CHECK(audio_api->sound_play(stereo, &(cog_voice_desc){.spatial = true, .position = {2, 0, 0}}).id);
    render(1000);
    for (uint32_t i = 0; i < 1000; i++) {
        CHECK_EQ_FLOAT(0, rendered[i * 2], 1e-6);
        CHECK_EQ_FLOAT((waveform[i * 2] + waveform[i * 2 + 1]) / 2 * 0.5, rendered[i * 2 + 1], 1e-6);
    }
}

TEST_CHILD(streams_panned) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_panning_streams);
}

TEST(a_streamed_voice_pans_and_spatializes_as_a_decoded_one) {
    struct test_child child;
    SPAWN(streams_panned, &child);
    check_child(&child);
}

// ---- Bytes of none of the formats: the id fails, logged with it.

static void check_no_format(void) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(audio_api->sound_get("music.ogg")));
    wait_for_errors(1);
}

TEST_CHILD(loads_no_format) {
    test_register_builtins();
    test_get_apis();
    static const char not_audio[] = "neither a page of Ogg, an MP3 frame nor a RIFF WAVE header";
    hear_errors();
    serve();
    served[0].path = "music.ogg";
    served[0].bytes = (cog_bytes){not_audio, sizeof not_audio};
    run_without_device(nullptr, check_no_format);
}

TEST(bytes_that_are_no_ogg_vorbis_mp3_or_wav_read_failed_and_are_logged_with_the_id) {
    struct test_child child;
    SPAWN(loads_no_format, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: \"music.ogg\": sound: no registered decoder takes the file\n", after_version(&child));
}

// ---- A streamed sound destroyed while its voices play: silent from the next step on, the voices' handles stale.

static cog_sound to_destroy;
static bool destroy_now;

static void update_destroying(void *) {
    if (!destroy_now) return;
    destroy_now = false;
    audio_api->sound_destroy(to_destroy);
}

static void check_destroying_while_streaming(void) {
    to_destroy = created_from(long_wav(), true);
    cog_voice a = audio_api->sound_play(to_destroy, nullptr);
    cog_voice b = audio_api->sound_play(to_destroy, &(cog_voice_desc){.loop = true});
    render(100);
    for (uint32_t i = 0; i < 200; i++) CHECK_EQ_FLOAT(2 * waveform[i], rendered[i], 1e-6);
    destroy_now = true;
    CHECK(platform_api->test_step());
    render(100);
    CHECK_EQ_UINT(200, first_sound(0, 200));
    CHECK(!audio_api->voice_is_playing(a));
    CHECK(!audio_api->voice_is_playing(b));
    audio_api->voice_set_volume(a, 0.5f, 0);
    audio_api->voice_stop(b, 0);
}

TEST_CHILD(destroys_while_streaming) {
    test_register_builtins();
    test_get_apis();
    run_without_device(update_destroying, check_destroying_while_streaming);
}

TEST(destroying_a_streamed_sound_silences_its_voices_and_makes_their_handles_stale) {
    struct test_child child;
    SPAWN(destroys_while_streaming, &child);
    check_child(&child);
}

// ---- audio's loaders: a sound longer than COG_SOUND_STREAM_SECONDS streamed, in every format, and one of 10 seconds or
// less decoded, however large its file, one whose decoder works on its length for a while among them; the files' traits
// choosing instead of the length; and a file that does not decode, an MP3 cut inside its first frame, failing its id.

static const unsigned char long_opus[] = {
#embed "fixtures/long.opus"
};

static const unsigned char long_ogg[] = {
#embed "fixtures/long.ogg"
};

static const unsigned char long_mp3[] = {
#embed "fixtures/long.mp3"
};

// Silence in 16-bit stereo, 1.3 MB of 10 s, and a sixteenth of a second more.
constexpr uint32_t low_rate = 32000, ten_frames = 10 * low_rate, longer_frames = ten_frames + low_rate / 16;
static unsigned char ten_wav[44 + ten_frames * 4], longer_wav[44 + longer_frames * 4];

static const struct {
    served_file file;
    double duration; // 0 for one that fails
    bool streamed;
} loaded[] = {
    {{"long.opus", {long_opus, sizeof long_opus}}, 10.5, true},
    {{"long.ogg", {long_ogg, sizeof long_ogg}}, 10.5, true},
    {{"long.mp3", {long_mp3, sizeof long_mp3}}, 10.656, true},
    {{"longer.wav", {longer_wav, sizeof longer_wav}}, 10.0625, true},
    {{"ten.wav", {ten_wav, sizeof ten_wav}}, 10, false},
    {{"sine.ogg", {sine_ogg, sizeof sine_ogg}}, 1, false},
    {{"clicks.opus", {clicks_opus, sizeof clicks_opus}}, (double)clicks_frames / rate, false},
    {{"working.wav", {gated_file, 1}}, 0.5, false},
    {{"always.ogg", {sine_ogg, sizeof sine_ogg}}, 1, true},
    {{"never.wav", {longer_wav, sizeof longer_wav}}, 10.0625, false},
    {{"broken.mp3", {sine_mp3, 100}}, 0, false},
};

static const char always[] = "{\"stream\": true}", never[] = "{\"stream\": false}";

static void check_loading(void) {
    // The sounds of the gated decoder open once let.
    let_gated_open(false);
    for (size_t i = 0; i < sizeof loaded / sizeof *loaded; i++) {
        const char *id = loaded[i].file.path;
        cog_sound sound = audio_api->sound_get(id);
        if (loaded[i].file.bytes.ptr == gated_file) {
            wait_for_gated_opened(1);
            let_gated_open(true);
        }
        CHECK_EQ_INT(loaded[i].duration ? COG_RESOURCE_READY : COG_RESOURCE_FAILED, settle_id(id));
        CHECK_EQ_FLOAT(loaded[i].duration, audio_api->sound_get_duration(sound), 1e-6);
        if (loaded[i].duration) CHECK_EQ_INT(loaded[i].streamed, sound_of(sound)->streamed);
    }
    wait_for_errors(1);
    wait_for_gated_closed();
}

TEST_CHILD(loads_sounds) {
    register_gated(rate / 2);
    test_register_builtins();
    test_get_apis();
    hear_errors();
    serve();
    write_silent_wav(ten_wav, ten_frames, low_rate);
    write_silent_wav(longer_wav, longer_frames, low_rate);
    for (size_t i = 0; i < sizeof loaded / sizeof *loaded; i++) served[i] = loaded[i].file;
    served[sizeof loaded / sizeof *loaded] = (served_file){"always.ogg.traits", {always, sizeof always - 1}};
    served[sizeof loaded / sizeof *loaded + 1] = (served_file){"never.wav.traits", {never, sizeof never - 1}};
    run_without_device(nullptr, check_loading);
}

TEST(audios_loaders_stream_what_is_longer_than_10_seconds_or_what_its_traits_say_and_decode_the_rest) {
    struct test_child child;
    SPAWN(loads_sounds, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: \"broken.mp3\": sound: the MP3 does not decode\n", after_version(&child));
}

// ---- An id whose file is of another format than its extension's, as a resource set's version may be: an MP3 through
// .wav, an Ogg Vorbis through .mp3 and a WAV through .ogg, each its own file's sine.

static void check_loading_renamed_sounds(void) {
    static const struct {
        const char *id;
        double duration; // its file's own, the MP3's with LAME's padding
    } sounds[] = {{"an_mp3.wav", 46080.0 / mono_wav_rate}, {"an_ogg.mp3", 1}, {"a_wav.ogg", 1}};
    for (size_t i = 0; i < sizeof sounds / sizeof *sounds; i++) {
        cog_sound sound = audio_api->sound_get(sounds[i].id);
        CHECK_EQ_INT(COG_RESOURCE_READY, settle_id(sounds[i].id));
        CHECK_EQ_FLOAT(sounds[i].duration, audio_api->sound_get_duration(sound), 1e-6);
        cog_voice voice = audio_api->sound_play(sound, nullptr);
        CHECK(voice.id);
        render(rate);
        CHECK_EQ_FLOAT(sine_hz, frequency_of(0, rate / 10, rate * 9 / 10), 0.01);
        audio_api->voice_stop(voice, 0);
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST_CHILD(loads_renamed_sounds) {
    test_register_builtins();
    test_get_apis();
    serve();
    served[0].path = "an_mp3.wav";
    served[0].bytes = (cog_bytes){sine_mp3, sizeof sine_mp3};
    served[1].path = "an_ogg.mp3";
    served[1].bytes = (cog_bytes){sine_ogg, sizeof sine_ogg};
    served[2].path = "a_wav.ogg";
    served[2].bytes = mono_sine_wav();
    run_without_device(nullptr, check_loading_renamed_sounds);
}

TEST(a_sound_loads_through_its_id_whatever_format_the_ids_extension_names) {
    struct test_child child;
    SPAWN(loads_renamed_sounds, &child);
    check_child(&child);
}

// ---- registered by audio's plugin

// One id of each of audio's patterns.
static const char *const of_each_pattern[] = {"a.opus", "a.ogg", "a.mp3", "a.wav"};

TEST_CHILD(matches_without_and_with_audio) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_loader loader;
    char tie[256] = "";
    // Without audio, core's "*" takes every one of them: no sound loader.
    for (size_t i = 0; i < sizeof of_each_pattern / sizeof *of_each_pattern; i++) {
        CHECK(cog_match_loader(of_each_pattern[i], &loader, tie, sizeof tie));
        CHECK(loader.fn == cog_data_load);
    }
    // audio registered: its own loader each, reading its file and its traits.
    cog_audio_builtin_register();
    for (size_t i = 0; i < sizeof of_each_pattern / sizeof *of_each_pattern; i++) {
        CHECK(cog_match_loader(of_each_pattern[i], &loader, tie, sizeof tie));
        CHECK(loader.fn != cog_data_load);
        CHECK_EQ_UINT(COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, loader.flags);
    }
    CHECK_EQ_STR("", tie);
}

TEST(a_composition_without_audio_has_no_sound_loader_and_registering_audio_registers_one_for_each_of_its_patterns) {
    struct test_child child;
    SPAWN(matches_without_and_with_audio, &child);
    check_child(&child);
}

// ---- the loaders reaching audio through the registry

static void check_loading_through_a_counting_audio(void) {
    audio_api->sound_get("effects/click.wav");
    audio_api->sound_get("music/theme.ogg");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("effects/click.wav"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("music/theme.ogg"));
    CHECK_EQ_INT(2, TEST_AUDIO_CALLS(sound_create));
}

TEST_CHILD(loads_through_a_counting_audio) {
    test_compose_counting_audio();
    serve();
    served[0].path = "effects/click.wav";
    served[0].bytes = long_wav();
    served[1].path = "music/theme.ogg";
    served[1].bytes = (cog_bytes){sine_ogg, sizeof sine_ogg};
    run_without_device(nullptr, check_loading_through_a_counting_audio);
}

TEST(an_audio_wrapped_after_the_builtins_sees_each_files_create_from_audios_loaders) {
    struct test_child child;
    SPAWN(loads_through_a_counting_audio, &child);
    check_child(&child);
}
