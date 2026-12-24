// Audio through its api alone, on each implementation in turn, builtin's with its mix rendered and headless's, to check
// that they agree: a voice ends on the same frame of the mix, whatever its pitch, its sound's rate, its loop, its
// pauses, its bus's, a stop's fade, its replays and its destroys; and sounds give the same durations, states and errors
// (api.md, audio; architecture.md, Headless audio and Testing). Each runs in a child, composed without gfx, so it opens
// no window and makes no GPU device.

#include "cog.h"
#include "run.h"
#include "sounds.h"
#include "test.h"

#include <math.h>
#include <string.h>

// Whether the child runs builtin's audio, whose mix the test renders; headless's moves on by the steps alone.
static bool is_rendered;

// Runs check as the body on the audio register_audio registers, each step a frame of the mix long.
static void run_on(void (*register_audio)(void), void (*check)(void)) {
    is_rendered = register_audio == cog_audio_builtin_register;
    run_with_audio(register_audio, &(cog_test_desc){.no_audio = true, .frame_time = 1.0f / rate}, nullptr, check);
}

// Moves the mix on by frames, one at a time.
static void advance(uint32_t frames) {
    for (uint32_t i = 0; i < frames; i++) {
        float samples[2];
        CHECK(platform_api->test_step());
        if (is_rendered) CHECK_EQ_UINT(1, audio_api->test_render(samples, 1));
    }
}

// How many frames of the mix voice plays on for.
static uint32_t count_frames_left(cog_voice voice) {
    uint32_t frames = 0;
    for (; audio_api->voice_is_playing(voice); frames++) advance(1);
    return frames;
}

// ---- Voices end on the frame their sound, calls and buses say.

// Short, since on the web each step waits for the browser's next frame.
constexpr uint32_t sound_frames = 20;

// A sound of the test waveform, mono at sample_rate.
static cog_sound create_waveform(uint32_t sample_rate, bool stream) {
    float samples[sound_frames];
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = waveform_at(i);
    return created_from(wav_at(samples, sound_frames, 1, sample_rate), stream);
}

static void check_ends_of_sounds(void) {
    cog_sound sound = create_waveform(rate, false), streamed = create_waveform(rate, true),
              slow = create_waveform(rate / 2, false);
    CHECK_EQ_UINT(20, count_frames_left(audio_api->sound_play(sound, nullptr)));
    CHECK_EQ_UINT(20, count_frames_left(audio_api->sound_play(streamed, nullptr)));
    CHECK_EQ_UINT(40, count_frames_left(audio_api->sound_play(slow, nullptr)));
    CHECK_EQ_UINT(10, count_frames_left(audio_api->sound_play(sound, &(cog_voice_desc){.pitch = 2})));
    CHECK_EQ_UINT(40, count_frames_left(audio_api->sound_play(streamed, &(cog_voice_desc){.pitch = 0.5f})));
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    advance(8);
    audio_api->voice_set_pitch(voice, 2);
    CHECK_EQ_UINT(6, count_frames_left(voice));
    voice = audio_api->sound_play(sound, nullptr);
    advance(8);
    audio_api->sound_destroy(sound);
    CHECK_EQ_UINT(1, count_frames_left(voice));
}

static void check_pauses_and_stops(void) {
    cog_sound sound = create_waveform(rate, false);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    advance(6);
    audio_api->voice_set_paused(voice, true);
    advance(30);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_set_paused(voice, false);
    CHECK_EQ_UINT(14, count_frames_left(voice));

    // A loop goes on until its stop's fade ends, 12 frames of it, which a pause holds.
    voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    advance(50);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_stop(voice, 0.00025f);
    advance(5);
    audio_api->voice_set_paused(voice, true);
    advance(20);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_set_paused(voice, false);
    CHECK_EQ_UINT(7, count_frames_left(voice));

    // A stop ends at once a voice with no fade, or paused.
    voice = audio_api->sound_play(sound, nullptr);
    advance(1);
    audio_api->voice_stop(voice, 0);
    CHECK_EQ_UINT(1, count_frames_left(voice));
    voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    advance(1);
    audio_api->voice_set_paused(voice, true);
    audio_api->voice_stop(voice, 1);
    CHECK_EQ_UINT(1, count_frames_left(voice));
}

static void check_buses(void) {
    cog_sound sound = create_waveform(rate, false);
    cog_bus outer = audio_api->bus_create((cog_bus){}), inner = audio_api->bus_create(outer);
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.bus = inner});
    advance(6);
    audio_api->bus_set_paused(outer, true);
    advance(30);
    CHECK(audio_api->voice_is_playing(voice));
    // The inner bus moves to the master, which is not paused.
    audio_api->bus_destroy(outer);
    CHECK_EQ_UINT(14, count_frames_left(voice));
    voice = audio_api->sound_play(sound, &(cog_voice_desc){.bus = inner});
    advance(6);
    audio_api->bus_destroy(inner);
    CHECK_EQ_UINT(1, count_frames_left(voice));
}

static void check_a_kept_voice(void) {
    cog_voice voice = audio_api->voice_create(create_waveform(rate, false), nullptr);
    advance(30);
    CHECK(!audio_api->voice_is_playing(voice));
    for (uint32_t play = 0; play < 2; play++) {
        audio_api->voice_play(voice);
        CHECK_EQ_UINT(20, count_frames_left(voice));
    }
    // Played anew while it plays, from its start.
    audio_api->voice_play(voice);
    advance(12);
    audio_api->voice_play(voice);
    CHECK_EQ_UINT(20, count_frames_left(voice));
    audio_api->voice_play(voice);
    advance(12);
    audio_api->voice_destroy(voice);
    CHECK(!audio_api->voice_is_playing(voice));
}

static void check_voices(void) {
    check_ends_of_sounds();
    check_pauses_and_stops();
    check_buses();
    check_a_kept_voice();
}

TEST_CHILD(voices_on_builtin) {
    run_on(cog_audio_builtin_register, check_voices);
}

TEST_CHILD(voices_on_headless) {
    run_on(cog_audio_headless_register, check_voices);
}

TEST(voices_end_on_the_same_frame_of_the_mix_on_builtin_and_on_headless) {
    struct test_child child;
    SPAWN(voices_on_builtin, &child);
    check_child(&child);
    SPAWN(voices_on_headless, &child);
    check_child(&child);
}

// ---- What there is to hear.

static cog_voice_info get_info(cog_voice voice) {
    cog_voice_info info = {.place = -1}; // no voice's
    audio_api->voice_get_info(voice, &info);
    return info;
}

// Fails unless the voices there are are count of expected, in order.
static void check_listed(const cog_voice *expected, uint32_t count) {
    cog_voice listed[8] = {};
    CHECK_EQ_UINT(count, audio_api->get_voices(listed, 8));
    for (uint32_t i = 0; i < count; i++) CHECK(listed[i].id == expected[i].id);
}

static void check_infos(void) {
    cog_sound sound = create_waveform(rate, false), streamed = create_waveform(rate, true),
              slow = create_waveform(rate / 2, false);
    cog_bus outer = audio_api->bus_create((cog_bus){}), inner = audio_api->bus_create(outer);
    cog_voice voices[] = {
        audio_api->sound_play(sound, &(cog_voice_desc){.volume = 0.5f}),
        audio_api->voice_create(sound, nullptr),
        audio_api->sound_play(streamed, &(cog_voice_desc){.pitch = 2, .loop = true, .bus = inner}),
        audio_api->sound_play(slow, nullptr),
    };
    check_listed(voices, 4);
    CHECK_EQ_UINT(4, audio_api->get_voices(nullptr, 0));
    cog_voice first[2] = {};
    CHECK_EQ_UINT(4, audio_api->get_voices(first, 1));
    CHECK(first[0].id == voices[0].id && !first[1].id);
    CHECK(!audio_api->has_output());

    // Playing from its play, at its start until the mix has it.
    cog_voice_info info = get_info(voices[0]);
    CHECK(info.is_playing && !info.is_looping && !info.is_paused && info.sound.id == sound.id && !info.bus.id);
    CHECK_EQ_FLOAT(0, info.place, 0);
    CHECK_EQ_FLOAT(0.5, info.volume, 0);
    advance(6);
    CHECK_EQ_FLOAT(6.0 / rate, get_info(voices[0]).place, 1e-7);
    CHECK_EQ_FLOAT(6.0 / rate, get_info(voices[3]).place, 1e-7);
    info = get_info(voices[1]);
    CHECK(!info.is_playing);
    CHECK_EQ_FLOAT(0, info.place, 0);
    advance(6);
    info = get_info(voices[2]);
    CHECK(info.is_looping && info.bus.id == inner.id);
    CHECK_EQ_FLOAT(4.0 / rate, info.place, 1e-7); // 24 frames in, round its sound's 20

    // Its own volume, whatever fades; paused by itself, or by a bus above it.
    audio_api->voice_set_volume(voices[0], 0.25f, 1);
    audio_api->voice_set_paused(voices[0], true);
    audio_api->bus_set_paused(outer, true);
    advance(2);
    info = get_info(voices[0]);
    CHECK(info.is_playing && info.is_paused);
    CHECK_EQ_FLOAT(0.25, info.volume, 0);
    CHECK_EQ_FLOAT(12.0 / rate, info.place, 1e-7);
    info = get_info(voices[2]);
    CHECK(info.is_paused);
    CHECK_EQ_FLOAT(4.0 / rate, info.place, 1e-7);
    CHECK(!get_info(voices[3]).is_paused);

    // A created voice is at its start again once it has ended, and again where it is played anew.
    audio_api->voice_play(voices[1]);
    advance(8);
    CHECK_EQ_FLOAT(8.0 / rate, get_info(voices[1]).place, 1e-7);
    audio_api->voice_play(voices[1]);
    advance(2);
    CHECK_EQ_FLOAT(2.0 / rate, get_info(voices[1]).place, 1e-7);
    advance(20);
    CHECK_EQ_FLOAT(0, get_info(voices[1]).place, 0);

    // Gone as it is destroyed, or its bus, or its sound, the voice of slow having ended by itself.
    advance(20);
    check_listed(voices, 3);
    audio_api->bus_destroy(inner);
    check_listed(voices, 2);
    audio_api->voice_destroy(voices[1]);
    check_listed(voices, 1);
    audio_api->sound_destroy(sound);
    check_listed(voices, 0);
    CHECK(!audio_api->voice_get_info(voices[0], &info));
    advance(1);
    check_listed(voices, 0);
}

TEST_CHILD(infos_on_builtin) {
    run_on(cog_audio_builtin_register, check_infos);
}

TEST_CHILD(infos_on_headless) {
    run_on(cog_audio_headless_register, check_infos);
}

TEST(the_voices_there_are_and_where_each_is_are_told_alike_on_builtin_and_on_headless) {
    struct test_child child;
    SPAWN(infos_on_builtin, &child);
    check_child(&child);
    SPAWN(infos_on_headless, &child);
    check_child(&child);
}

// ---- The loop paused, which logs its lines.

static void update_nothing(void *) {}

// Moves a paused loop on by a few steps, then the mix by frames at once: headless's stands still however many the steps.
static void advance_held(uint32_t frames) {
    float samples[2 * 1000];
    advance(3);
    if (is_rendered) CHECK_EQ_UINT(frames, audio_api->test_render(samples, frames));
}

// A paused loop holds a voice, and each update of a step, here a mix frame long, moves it on by a frame. Builtin's fade
// moves it on too, 240 frames after each hold's beginning.
static void check_paused_loop(void) {
    static float silence[1000];
    const uint32_t fade_frames = is_rendered ? 240 : 0, voice_frames = 30 + 50 + 2 * fade_frames + 20;
    platform_api->on_update(update_nothing, nullptr);
    platform_api->set_update_rate(rate, 0);
    cog_voice voice = audio_api->sound_play(decoded_from(wav_of(silence, voice_frames, 1)), nullptr);
    advance(30);
    platform_api->loop_pause();
    advance_held(1000);
    CHECK_EQ_FLOAT((30.0 + fade_frames) / rate, get_info(voice).place, 1e-7);
    // Played while held, it plays, and waits at its start.
    cog_voice waiting = audio_api->voice_create(get_info(voice).sound, nullptr);
    audio_api->voice_play(waiting);
    advance_held(100);
    CHECK(get_info(waiting).is_playing);
    CHECK_EQ_FLOAT(0, get_info(waiting).place, 0);
    platform_api->loop_step(50);
    advance(50);
    advance_held(1000);
    CHECK_EQ_FLOAT((30.0 + 50 + 2 * fade_frames) / rate, get_info(voice).place, 1e-7);
    CHECK_EQ_FLOAT((50.0 + fade_frames) / rate, get_info(waiting).place, 1e-7);
    platform_api->loop_resume();
    CHECK_EQ_UINT(20, count_frames_left(voice));
}

TEST_CHILD(paused_loop_on_builtin) {
    run_on(cog_audio_builtin_register, check_paused_loop);
}

TEST_CHILD(paused_loop_on_headless) {
    run_on(cog_audio_headless_register, check_paused_loop);
}

TEST(a_paused_loop_holds_a_voice_and_a_step_moves_it_on_on_builtin_and_on_headless) {
    struct test_child builtin, headless;
    SPAWN(paused_loop_on_builtin, &builtin);
    CHECK_EQ_INT(0, builtin.exit_code);
    SPAWN(paused_loop_on_headless, &headless);
    CHECK_EQ_INT(0, headless.exit_code);
    CHECK_EQ_STR(after_version(&builtin), after_version(&headless));
}

// ---- Sounds: their durations, their states, and the errors of what is refused.

static const unsigned char sine_ogg[] = {
#embed "builtin/fixtures/sine.ogg"
};

static const unsigned char sine_mp3[] = {
#embed "builtin/fixtures/sine.mp3"
};

static void check_sounds(void) {
    for (uint32_t stream = 0; stream < 2; stream++) {
        cog_sound wav_sound = create_waveform(rate, stream),
                  ogg = created_from((cog_bytes){sine_ogg, sizeof sine_ogg}, stream),
                  mp3 = created_from((cog_bytes){sine_mp3, sizeof sine_mp3}, stream);
        CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(wav_sound));
        CHECK_EQ_FLOAT(20.0 / rate, audio_api->sound_get_duration(wav_sound), 1e-6);
        CHECK_EQ_FLOAT(1, audio_api->sound_get_duration(ogg), 1e-6);
        CHECK_EQ_FLOAT(46080.0 / 44100, audio_api->sound_get_duration(mp3), 1e-6);
        cog_sound noise = created_from((cog_bytes){"certainly no sound", 18}, stream);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, audio_api->sound_get_state(noise));
        CHECK_EQ_FLOAT(0, audio_api->sound_get_duration(noise), 0);
        // Its failure is logged after it reads FAILED, within a step.
        advance(1);
    }
    cog_sound sound = create_waveform(rate, false);
    cog_bus bus = audio_api->bus_create((cog_bus){});
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.bus = bus, .loop = true});
    CHECK_EQ_UINT(0, audio_api->sound_play(sound, &(cog_voice_desc){.volume = -1}).id);
    audio_api->voice_set_pan(voice, 2);
    audio_api->voice_set_position(voice, (cog_vec3){INFINITY, 0, 0});
    audio_api->set_listener((cog_vec3){0, INFINITY, 0}, (cog_quat){0, 0, 0, 1});
    audio_api->bus_set_volume(bus, -1, 0);
    advance(30);
    CHECK(audio_api->voice_is_playing(voice));
}

// The errors' lines but for a sound's that did not decode, which names its handle.
static const char errors[] = "ERROR: audio_api->sound_play: desc->volume is -1, not 0 or more\n"
                             "ERROR: audio_api->voice_set_pan: pan is 2, not from -1 to 1\n"
                             "ERROR: audio_api->voice_set_position: position is (inf, 0, 0), not finite\n"
                             "ERROR: audio_api->set_listener: position is (0, inf, 0), not finite\n"
                             "ERROR: audio_api->bus_set_volume: volume is -1, not 0 or more\n";

TEST_CHILD(sounds_on_builtin) {
    run_on(cog_audio_builtin_register, check_sounds);
}

TEST_CHILD(sounds_on_headless) {
    run_on(cog_audio_headless_register, check_sounds);
}

TEST(sounds_give_the_same_durations_states_and_errors_on_builtin_and_on_headless) {
    struct test_child builtin, headless;
    SPAWN(sounds_on_builtin, &builtin);
    CHECK_EQ_INT(0, builtin.exit_code);
    CHECK(strstr(after_version(&builtin), ": no registered decoder takes the file\n"));
    CHECK(strstr(after_version(&builtin), errors));
    SPAWN(sounds_on_headless, &headless);
    CHECK_EQ_INT(0, headless.exit_code);
    CHECK_EQ_STR(after_version(&builtin), after_version(&headless));
}
