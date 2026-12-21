// The web's decoded sounds, decoded by the browser's decodeAudioData at the mix's rate, and by cog's own decoders where
// the browser refuses a file: a sine in WAV, Ogg Vorbis and MP3 pending, then ready with the file's own duration, and
// playing in the mix; a WAV of known samples played as cog's decoders give it with the browser's decoder refusing; a
// small Ogg Vorbis id loaded by its built-in loader; and a sound destroyed while it decodes (api.md, audio;
// architecture.md, Audio and External libraries). Every engine test runs without an audio device, in a child each, a
// page of its own, and on a fake surface, making no GPU device.

#include "audio/builtin/audio.h"
#include "cog.h"
#include "gfx/served.h"
#include "mix.h"
#include "run.h"
#include "test.h"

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
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), data, false);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_FLOAT(0, audio_api->sound_get_duration(sound), 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(decode_count_before + 1, browser_decode_count());
    CHECK_EQ_INT(rate, last_decode_rate());
    CHECK_EQ_FLOAT(duration, audio_api->sound_get_duration(sound), 1e-6);
    check_playing_the_sine(sound);
    audio_api->sound_destroy(sound);
}

static void check_decoding_each_format(void) {
    count_the_browsers_decodes();
    check_decoding(mono_sine_wav(), 1);
    check_decoding((cog_bytes){sine_ogg, sizeof sine_ogg}, 1);
    check_decoding((cog_bytes){sine_mp3, sizeof sine_mp3}, 46080.0 / mono_wav_rate);
}

TEST_CHILD(decode_each_format) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_decoding_each_format);
}

TEST(a_sine_in_wav_ogg_vorbis_or_mp3_reads_pending_then_ready_decoded_by_the_browser_with_its_duration_and_plays) {
    struct test_child child;
    SPAWN(decode_each_format, &child);
    check_child(&child);
}

// ---- With the browser's decoder refusing every file, a 48 kHz WAV still reads READY, decoded by cog's decoders, and
// plays their samples exactly, as natively, then silence.

constexpr uint32_t sound_frames = 1000;
static float waveform[sound_frames * 2];

static void check_refused(void) {
    test_web_run_script("window.decodesRefused = 0;"
                        "BaseAudioContext.prototype.decodeAudioData = function () {"
                        "  decodesRefused++;"
                        "  return Promise.reject(new DOMException('refused by the test', 'EncodingError'));"
                        "};");
    for (uint32_t i = 0; i < sound_frames * 2; i++) waveform[i] = waveform_at(i);
    cog_sound sound = audio_api->sound_create(core_api->new_resource_id(), wav_of(waveform, sound_frames, 2), false);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_INT(1, test_web_run_script("return decodesRefused;"));
    CHECK_EQ_FLOAT((double)sound_frames / rate, audio_api->sound_get_duration(sound), 1e-6);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    render(sound_frames + 24);
    CHECK(memcmp(waveform, rendered, sizeof waveform) == 0);
    CHECK_EQ_UINT(48, first_sound(sound_frames * 2, 48));
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(decode_refused) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_refused);
}

TEST(with_the_browsers_decoder_refusing_a_48_khz_wav_reads_ready_through_cogs_decoders_and_plays_their_samples) {
    struct test_child child;
    SPAWN(decode_refused, &child);
    check_child(&child);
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
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->fs_unmount(platform_api->fs_get_default());
    serve(FILES(BINARY("music/small.ogg", sine_ogg)), false);
    run_without_device(nullptr, check_loading);
}

TEST(cog_sound_get_of_a_small_ogg_id_decodes_it_and_its_handle_reads_ready_after_steps_and_plays) {
    struct test_child child;
    SPAWN(decode_loads, &child);
    check_child(&child);
}

// ---- A sound destroyed while the browser decodes it: cog.js lets the decode go, keeping no buffer of it, and nothing
// is logged, before or after the decode would have settled, which a sound decoded after it waits past.

static void check_destroying_while_decoding(void) {
    cog_sound sound =
        audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){sine_ogg, sizeof sine_ogg}, false);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_UINT(1, cog_audio_web_sound_buffer_count());
    audio_api->sound_destroy(sound);
    while (cog_audio_web_sound_buffer_count()) platform_api->test_step();
    cog_sound after =
        audio_api->sound_create(core_api->new_resource_id(), (cog_bytes){sine_ogg, sizeof sine_ogg}, false);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(after));
    CHECK_EQ_UINT(1, cog_audio_web_sound_buffer_count());
    audio_api->sound_destroy(after);
    CHECK_EQ_UINT(0, cog_audio_web_sound_buffer_count());
}

TEST_CHILD(decode_destroyed) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_without_device(nullptr, check_destroying_while_decoding);
}

TEST(a_sound_destroyed_while_the_browser_decodes_it_leaves_no_buffer_and_logs_nothing) {
    struct test_child child;
    SPAWN(decode_destroyed, &child);
    check_child(&child);
}

#endif
