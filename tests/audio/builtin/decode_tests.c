// The web's decoded sounds, decoded by the browser's decodeAudioData at the mix's rate and by nothing else: a sine in WAV,
// Ogg Vorbis and MP3 pending, then ready with the file's own duration, its frames never in the game's memory, and playing
// in the mix, which renders the same each time; a file the browser refuses, failed and logged with its reason; a small Ogg
// Vorbis id loaded by its built-in loader; and a sound's buffer let go of with it (api.md, audio; architecture.md, Audio
// and Decoders). Every engine test runs without an audio device, in a child each, a page of its own, and on a fake
// surface, making no GPU device.

#include "audio/builtin/audio.h"
#include "cog.h"
#include "gfx/served.h"
#include "mix.h"
#include "run.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

static const unsigned char sine_ogg[] = {
#embed "fixtures/sine.ogg"
};

static const unsigned char sine_mp3[] = {
#embed "fixtures/sine.mp3"
};

// Counts the browser's decodes, in browserDecodeCount, and keeps the rate of the last one's AudioBuffer, in
// lastDecodeRate.
static void count_the_browsers_decodes(void) {
    test_web_run_script("window.browserDecodeCount = 0;"
                        "window.lastDecodeRate = 0;"
                        "const decode = BaseAudioContext.prototype.decodeAudioData;"
                        "BaseAudioContext.prototype.decodeAudioData = function (file) {"
                        "  return decode.call(this, file).then((buffer) => {"
                        "    browserDecodeCount++;"
                        "    lastDecodeRate = buffer.sampleRate;"
                        "    return buffer;"
                        "  });"
                        "};");
}

static int browser_decode_count(void) {
    return test_web_run_script("return browserDecodeCount;");
}

static int last_decode_rate(void) {
    return test_web_run_script("return lastDecodeRate;");
}

// Renders a second of a voice of sound, which plays the sine at its frequency on both channels, from 0.1 s to 0.9 s,
// past any encoder's delay.
static void check_playing_the_sine(cog_sound sound) {
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    CHECK(voice.id);
    render(rate);
    CHECK_EQ_FLOAT(sine_hz, frequency_of(0, rate / 10, rate * 9 / 10), 0.01);
    CHECK_EQ_FLOAT(sine_hz, frequency_of(1, rate / 10, rate * 9 / 10), 0.01);
    audio_api->voice_stop(voice, 0);
}

// ---- A second of a 44.1 kHz sine in WAV, Ogg Vorbis and MP3: each reads PENDING, then READY, decoded by the browser
// at the mix's rate, its duration the file's own, its frames over its rate, as natively, and plays in the mix. The MP3
// is 46080 frames long, padded by LAME, as stream_tests.c says, which the browser's 48 kHz decode cannot be: 50155.1.

static void check_decoding(cog_bytes data, double duration) {
    const int decode_count_before = browser_decode_count();
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), data, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_FLOAT(0, audio_api->sound_get_duration(sound), 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(decode_count_before + 1, browser_decode_count());
    CHECK_EQ_INT(rate, last_decode_rate());
    CHECK_EQ_FLOAT(duration, audio_api->sound_get_duration(sound), 1e-6);
    CHECK(!sound_of(sound)->frames && !sound_of(sound)->file);
    check_playing_the_sine(sound);
    static float first[sizeof rendered / sizeof *rendered];
    memcpy(first, rendered, sizeof first);
    check_playing_the_sine(sound);
    CHECK(memcmp(first, rendered, sizeof first) == 0);
    audio_api->sound_destroy(sound);
}

static void check_decoding_each_format(void) {
    count_the_browsers_decodes();
    check_decoding(mono_sine_wav(), 1);
    check_decoding((cog_bytes){sine_ogg, sizeof sine_ogg}, 1);
    check_decoding((cog_bytes){sine_mp3, sizeof sine_mp3}, 46080.0 / mono_wav_rate);
}

TEST_CHILD(decode_each_format) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_decoding_each_format);
}

TEST(a_sine_in_wav_ogg_vorbis_or_mp3_reads_pending_then_ready_decoded_by_the_browser_with_its_duration_and_plays) {
    struct test_child child;
    SPAWN(decode_each_format, &child);
    check_child(&child);
}

// ---- A file the browser refuses fails, logged with its id and the browser's reason, and one of 6 channels fails without
// the browser being asked. The first streamed is still read, by no
// decoder of the browser's.

static cog_sound refused;

static void check_refused(void) {
    test_web_run_script("window.decodesRefused = 0;"
                        "BaseAudioContext.prototype.decodeAudioData = function () {"
                        "  decodesRefused++;"
                        "  return Promise.reject(new DOMException('refused by the test', 'EncodingError'));"
                        "};");
    refused = created_from((cog_bytes){sine_ogg, sizeof sine_ogg}, false);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, audio_api->sound_get_state(refused));
    wait_for_errors(1);
    CHECK_EQ_INT(1, test_web_run_script("return decodesRefused;"));
    CHECK_EQ_UINT(0, cog_audio_web_sound_buffer_count());
    const float samples[6] = {};
    cog_sound many = created_from(wav_of(samples, 1, 6), false);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, audio_api->sound_get_state(many));
    wait_for_errors(2);
    CHECK_EQ_INT(1, test_web_run_script("return decodesRefused;"));
    cog_sound streamed = created_from((cog_bytes){sine_ogg, sizeof sine_ogg}, true);
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(streamed));
}

TEST_CHILD(decode_refused) {
    test_register_builtins();
    test_get_apis();
    hear_errors();
    run_without_device(nullptr, check_refused);
    printf("refused: 0x%016" PRIx64 "\n", refused.id);
}

TEST(a_file_the_browser_refuses_fails_logged_with_its_reason_and_one_of_6_channels_before_it_is_handed_over) {
    struct test_child child;
    SPAWN(decode_refused, &child);
    CHECK_EQ_INT(0, child.exit_code);
    uint64_t handle = 0;
    const char *line = strstr(child.output, "refused: 0x");
    CHECK(line && sscanf(line, "refused: 0x%" SCNx64, &handle) == 1);
    char expected[160];
    snprintf(expected, sizeof expected, "ERROR: sound 0x%016" PRIx64 ": the Ogg Vorbis does not decode: ", handle);
    const char *output = after_version(&child);
    CHECK(strncmp(output, expected, strlen(expected)) == 0);
    CHECK(strstr(output, "refused by the test\n"));
    CHECK(strstr(output, ": it has 6 channels: a sound has 1 or 2\n"));
}

// ---- audio_api->sound_get of a small Ogg Vorbis id: audio's loader decodes it, through the browser, and the handle it
// gave reads READY after steps and plays.

static void check_loading(void) {
    count_the_browsers_decodes();
    cog_sound sound = audio_api->sound_get("music/small.ogg");
    CHECK(sound.id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_id("music/small.ogg"));
    CHECK(!sound_of(sound)->streamed);
    CHECK_EQ_INT(1, browser_decode_count());
    CHECK_EQ_INT(rate, last_decode_rate());
    CHECK_EQ_FLOAT(1, audio_api->sound_get_duration(sound), 1e-6);
    check_playing_the_sine(sound);
}

TEST_CHILD(decode_loads) {
    test_register_builtins();
    test_get_apis();
    fs_api->unmount(fs_api->get_default());
    serve(FILES(BINARY("music/small.ogg", sine_ogg)), false);
    run_without_device(nullptr, check_loading);
}

TEST(cog_sound_get_of_a_small_ogg_id_decodes_it_and_its_handle_reads_ready_after_steps_and_plays) {
    struct test_child child;
    SPAWN(decode_loads, &child);
    check_child(&child);
}

// ---- A sound's buffer goes with the sound, once its last voice has, and one destroyed before its read leaves none.

static void check_letting_go(void) {
    const cog_bytes file = {sine_ogg, sizeof sine_ogg};
    cog_sound early = audio_api->sound_create(core_api->new_resource_id(), file, nullptr);
    audio_api->sound_destroy(early);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, cog_audio_web_sound_buffer_count());
    cog_sound sound = decoded_from(file);
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(sound));
    CHECK_EQ_UINT(1, cog_audio_web_sound_buffer_count());
    audio_api->sound_play(sound, nullptr);
    render(100);
    audio_api->sound_destroy(sound);
    render(100);
    CHECK_EQ_UINT(0, cog_audio_web_sound_buffer_count());
}

TEST_CHILD(decode_let_go) {
    test_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_letting_go);
}

TEST(a_sounds_buffer_goes_with_it_and_its_voice_and_one_destroyed_before_its_read_leaves_none) {
    struct test_child child;
    SPAWN(decode_let_go, &child);
    check_child(&child);
}

#endif
