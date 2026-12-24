// Sounds through the decoders a game registers (architecture.md, Audio and Decoders; api.md, decoder), checked in
// builtin's rendered mix: a decoder of the test's own, decoded and streamed, still working as it opens, reads and goes
// back for a loop, the voice silent and holding its place meanwhile; one that fails midway, or ends short; what it opened
// let go of; and, on builtin and headless alike, a sound no registered decoder takes, one of more than 2 channels and one
// of no rate, each failing with the reason. Each runs in a child that registers its own.

#include "cog.h"
#include "gated.h"
#include "run.h"
#include "sounds.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t sound_frames = 100;

static float heard[1000 * 2];

// Renders frames of the mix, and checks that the first of them are the sound's from its frame `from`, round its loop,
// and that the rest are silent.
static void check_heard(uint32_t frames, uint32_t from, uint32_t sounding) {
    CHECK_EQ_UINT(frames, audio_api->test_render(heard, frames));
    for (uint32_t i = 0; i < frames * 2; i++)
        CHECK_EQ_FLOAT(i < sounding * 2 ? waveform_at((from * 2 + i) % (sound_frames * 2)) : 0, heard[i], 1e-6);
}

static void run_gated_on(void (*register_audio)(void), void (*check)(void)) {
    register_gated(sound_frames);
    run_with_audio(register_audio, &(cog_test_desc){.no_audio = true}, nullptr, check);
    CHECK_EQ_INT(gated.opened, gated.closed);
}

static void run_gated(void (*check)(void)) {
    run_gated_on(cog_audio_builtin_register, check);
}

// ---- Decoded: PENDING while its decoder works, opening and reading, then READY, its voice playing all of it.

static void check_decoding(void) {
    let_gated_open(false);
    let_gated_read(0);
    cog_sound sound = create_gated(false);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    for (uint32_t step = 0; step < 3; step++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    let_gated_open(true);
    let_gated_read(sound_frames / 2);
    for (uint32_t step = 0; step < 3; step++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
    CHECK_EQ_FLOAT(0, audio_api->sound_get_duration(sound), 0);
    check_heard(10, 0, 0);
    let_gated_read(sound_frames);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    CHECK_EQ_FLOAT((double)sound_frames / rate, audio_api->sound_get_duration(sound), 1e-7);
    check_heard(120, 0, 100);
    CHECK(!audio_api->voice_is_playing(voice));
    wait_for_gated_closed();
}

TEST_CHILD(decodes_through_a_games_decoder) {
    run_gated(check_decoding);
}

TEST(a_sound_of_a_games_own_decoder_is_pending_while_it_works_then_plays_all_of_it) {
    struct test_child child;
    SPAWN(decodes_through_a_games_decoder, &child);
    check_child(&child);
}

// ---- Streamed: silent, at its start, until its decoder has opened the file for it and given its first frames; silent
// again where it has given no more, holding its place, and on from there without a frame lost. A frame is heard once the
// one after it is there, which it is interpolated towards, so of 50 given 49 are.

static void check_streaming(void) {
    cog_sound sound = create_gated(true);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
    let_gated_open(false);
    let_gated_read(0);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    check_heard(30, 0, 0);
    let_gated_open(true);
    check_heard(30, 0, 0);
    CHECK_EQ_FLOAT(0, get_place(voice), 0);
    let_gated_read(50);
    check_heard(60, 0, 49);
    check_heard(60, 0, 0);
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_FLOAT(49.0 / rate, get_place(voice), 1e-7);
    let_gated_read(sound_frames);
    check_heard(60, 49, 51);
    CHECK(!audio_api->voice_is_playing(voice));
    wait_for_gated_closed();
}

TEST_CHILD(streams_through_a_games_decoder) {
    run_gated(check_streaming);
}

TEST(a_stream_whose_decoder_is_working_is_silent_holding_its_place_and_starts_and_goes_on_as_its_frames_come) {
    struct test_child child;
    SPAWN(streams_through_a_games_decoder, &child);
    check_child(&child);
}

// ---- A streamed loop whose decoder works after it went back: silent past the seam's first frames, then on from there,
// and with it no longer working no gap at any seam.

static void check_looping(void) {
    cog_sound sound = create_gated(true);
    settle(sound);
    let_gated_read(150);
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    check_heard(200, 0, 149);
    let_gated_read(UINT64_MAX);
    check_heard(400, 149 % sound_frames, 400);
    audio_api->voice_stop(voice, 0);
    check_heard(10, 0, 0);
    wait_for_gated_closed();
}

TEST_CHILD(loops_through_a_games_decoder) {
    run_gated(check_looping);
}

TEST(a_streamed_loop_whose_decoder_works_after_going_back_holds_its_place_there_and_has_no_gap_at_a_seam) {
    struct test_child child;
    SPAWN(loops_through_a_games_decoder, &child);
    check_child(&child);
}

// ---- One that fails midway is silent for the rest of its frames, in each round of a loop too, its failure logged once
// and its file closed; one that only ends short is silent up to its length, and heard again in the next round.

static cog_sound broken_sound;

static void check_breaking(void) {
    gated.given = 60;
    gated.breaks = true;
    broken_sound = create_gated(true);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(broken_sound));
    cog_voice once = audio_api->sound_play(broken_sound, nullptr);
    check_heard(110, 0, 60);
    CHECK(!audio_api->voice_is_playing(once));
    cog_voice loop = audio_api->sound_play(broken_sound, &(cog_voice_desc){.loop = true});
    check_heard(350, 0, 60);
    CHECK(audio_api->voice_is_playing(loop));
    CHECK_EQ_INT(gated.opened, gated.closed);
}

TEST_CHILD(breaks_midway) {
    run_gated(check_breaking);
    printf("sound 0x%016" PRIx64 "\n", broken_sound.id);
}

TEST(a_stream_whose_decoder_fails_midway_is_silent_for_the_rest_of_its_frames_and_loops_logged_once_a_voice) {
    struct test_child child;
    SPAWN(breaks_midway, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child), *sound = strstr(output, "\nsound 0x");
    CHECK(sound);
    char expected[256];
    const int length = (int)strcspn(sound + 1, "\n");
    snprintf(expected, sizeof expected,
             "ERROR: %.*s: broken by the test, time 1\nERROR: %.*s: broken by the test, time 2\n%s", length,
             sound + 1, length, sound + 1, sound + 1);
    CHECK_EQ_STR(expected, output);
}

static void check_ending_short(void) {
    gated.given = 60;
    cog_sound sound = create_gated(true);
    settle(sound);
    CHECK_EQ_FLOAT((double)sound_frames / rate, audio_api->sound_get_duration(sound), 1e-7);
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    for (uint32_t round = 0; round < 3; round++) check_heard(100, 0, 60);
    audio_api->voice_stop(voice, 0);
    check_heard(10, 0, 0);
}

TEST_CHILD(ends_short) {
    run_gated(check_ending_short);
}

TEST(a_stream_that_ends_short_of_its_length_is_silent_up_to_it_in_each_round_of_a_loop) {
    struct test_child child;
    SPAWN(ends_short, &child);
    check_child(&child);
}

// One that cannot go back plays its first round alone.
static void check_sticking(void) {
    gated.sticks = true;
    cog_sound sound = create_gated(true);
    settle(sound);
    audio_api->sound_play(sound, &(cog_voice_desc){.loop = true});
    check_heard(350, 0, 100);
}

TEST_CHILD(sticks_at_its_end) {
    run_gated(check_sticking);
}

TEST(a_streamed_loop_whose_decoder_cannot_go_back_is_silent_after_its_first_round_logged_with_the_reason) {
    struct test_child child;
    SPAWN(sticks_at_its_end, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char reason[] = ": the GATED does not go back to its start\n";
    const char *logged = strstr(after_version(&child), reason);
    CHECK(logged);
    CHECK_EQ_STR(reason, logged);
}

// ---- Given up while its decoder works: a decoded sound, a streamed one opening, and a stream's voice, each let go of.

static void check_giving_up(void) {
    let_gated_open(false);
    for (uint32_t stream = 0; stream < 2; stream++) {
        cog_sound sound = create_gated(stream);
        wait_for_gated_opened((int)stream + 1);
        audio_api->sound_destroy(sound);
        wait_for_gated_closed();
    }
    let_gated_open(true);
    cog_sound sound = create_gated(true);
    settle(sound);
    let_gated_read(0);
    cog_voice reading = audio_api->sound_play(sound, nullptr);
    check_heard(10, 0, 0);
    let_gated_open(false);
    cog_voice opening = audio_api->sound_play(sound, nullptr);
    check_heard(10, 0, 0);
    CHECK_EQ_INT(5, gated.opened);
    audio_api->voice_stop(reading, 0);
    audio_api->sound_destroy(sound);
    check_heard(10, 0, 0);
    CHECK(!audio_api->voice_is_playing(opening));
    wait_for_gated_closed();
}

TEST_CHILD(gives_up_a_working_decoder) {
    run_gated(check_giving_up);
}

TEST(a_sound_destroyed_or_a_voice_stopped_while_its_decoder_works_lets_go_of_what_it_opened) {
    struct test_child child;
    SPAWN(gives_up_a_working_decoder, &child);
    check_child(&child);
}

// ---- Stopped with a fade while its decoder works: a voice with no frame yet ends at once, however long the fade, and
// one that ran dry midway once its fade has passed at the latest; neither is heard as frames come.

static void check_stopping(void) {
    cog_sound sound = create_gated(true);
    settle(sound);
    let_gated_read(0);
    cog_voice voice = audio_api->sound_play(sound, nullptr);
    check_heard(10, 0, 0);
    audio_api->voice_stop(voice, 60);
    check_heard(10, 0, 0);
    CHECK(!audio_api->voice_is_playing(voice));
    let_gated_read(50);
    voice = audio_api->sound_play(sound, nullptr);
    check_heard(60, 0, 49);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_stop(voice, 20.0f / rate);
    check_heard(30, 0, 0);
    let_gated_read(UINT64_MAX);
    check_heard(30, 0, 0);
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(stops_with_a_fade_while_its_decoder_works) {
    run_gated(check_stopping);
}

TEST(a_voice_stopped_with_a_fade_while_its_decoder_works_ends_and_is_not_heard_as_frames_come) {
    struct test_child child;
    SPAWN(stops_with_a_fade_while_its_decoder_works, &child);
    check_child(&child);
}

// ---- A game's own decoder is asked before cog's, and before the browser on the web: a WAV of silence it takes plays
// what it gives.

static void check_taking_a_wav(void) {
    static const float silence[sound_frames * 2];
    for (uint32_t stream = 0; stream < 2; stream++) {
        cog_sound sound = created_from(wav_of(silence, sound_frames, 2), stream);
        audio_api->sound_play(sound, nullptr);
        check_heard(120, 0, 100);
    }
}

TEST_CHILD(takes_a_wav) {
    gated.letter = 'R';
    run_gated(check_taking_a_wav);
}

TEST(a_games_own_decoder_takes_a_wav_before_cogs_decoder_and_the_browser) {
    struct test_child child;
    SPAWN(takes_a_wav, &child);
    check_child(&child);
}

// ---- Sounds that fail alike on builtin and headless, decoded and streamed.

static const unsigned char sine_ogg[] = {
#embed "builtin/fixtures/sine.ogg"
};

static const unsigned char sine_mp3[] = {
#embed "builtin/fixtures/sine.mp3"
};

// Creates a sound from data, decoded and streamed, which must fail.
static void check_failing(cog_bytes data) {
    for (uint32_t stream = 0; stream < 2; stream++) {
        cog_sound sound = created_from(data, stream);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, audio_api->sound_get_state(sound));
        // Its failure is logged after it reads FAILED, within a step.
        CHECK(platform_api->test_step());
    }
}

// Fails unless child ended well and its lines are, for each of the 4 reasons, two of a sound's failure with it.
static void check_reasons(const struct test_child *child, const char *const reasons[4]) {
    CHECK_EQ_INT(0, child->exit_code);
    const char *output = after_version(child);
    const char prefix[] = "ERROR: sound 0x0123456789abcdef: ";
    for (uint32_t i = 0; i < 4 * 2; i++) {
        CHECK(strncmp(output, prefix, strlen("ERROR: sound 0x")) == 0);
        output += strlen(prefix);
        const char *end = strchr(output, '\n');
        CHECK(end);
        char reason[256];
        snprintf(reason, sizeof reason, "%.*s", (int)(end - output), output);
        CHECK_EQ_STR(reasons[i / 2], reason);
        output = end + 1;
    }
    CHECK_EQ_STR("", output);
}

static void check_no_decoder(void) {
    static const float silence[2];
    check_failing(COG_BYTES(sine_ogg));
    check_failing(COG_BYTES(sine_mp3));
    check_failing(wav_of(silence, 1, 2));
    check_failing((cog_bytes){"certainly no sound", 18});
}

TEST_CHILD(has_no_decoder_on_builtin) {
    run_with_no_decoder(cog_audio_builtin_register, &(cog_test_desc){.no_audio = true}, nullptr, check_no_decoder);
}

TEST_CHILD(has_no_decoder_on_headless) {
    run_with_no_decoder(cog_audio_headless_register, &(cog_test_desc){.no_audio = true}, nullptr, check_no_decoder);
}

TEST(a_sound_no_registered_decoder_takes_fails_naming_the_call_to_add_on_builtin_and_on_headless) {
    static const char *const reasons[] = {
        "no registered decoder takes an Ogg Vorbis: call cog_decoder_register_vorbis",
        "no registered decoder takes an MP3: call cog_decoder_register_mp3",
        "no registered decoder takes a WAV: call cog_decoder_register_wav",
        "no registered decoder takes the file",
    };
    struct test_child child;
    SPAWN(has_no_decoder_on_builtin, &child);
    check_reasons(&child, reasons);
    SPAWN(has_no_decoder_on_headless, &child);
    check_reasons(&child, reasons);
}

static void check_refused(void) {
    static const float silence[6];
    check_failing(wav_of(silence, 2, 3));
    check_failing(wav_of(silence, 1, 6));
    check_failing((cog_bytes){gated_file, 1});
    check_failing((cog_bytes){});
}

TEST_CHILD(refuses_on_builtin) {
    gated.sample_rate = 0;
    run_gated_on(cog_audio_builtin_register, check_refused);
}

TEST_CHILD(refuses_on_headless) {
    gated.sample_rate = 0;
    run_gated_on(cog_audio_headless_register, check_refused);
}

TEST(a_sound_of_more_than_2_channels_of_no_rate_or_of_no_bytes_fails_with_the_reason_on_builtin_and_on_headless) {
    static const char *const reasons[] = {
        "it has 3 channels: a sound has 1 or 2",
        "it has 6 channels: a sound has 1 or 2",
        "it has a sample rate of 0",
        "the file is empty",
    };
    struct test_child child;
    SPAWN(refuses_on_builtin, &child);
    check_reasons(&child, reasons);
    SPAWN(refuses_on_headless, &child);
    check_reasons(&child, reasons);
}

// ---- Headless: a sound of a game's own decoder, streamed or not, reads PENDING while its decoder works, then READY with
// its length, and what was opened is closed.

static void check_headless(void) {
    for (uint32_t stream = 0; stream < 2; stream++) {
        let_gated_open(false);
        cog_sound sound = create_gated(stream);
        for (uint32_t step = 0; step < 3; step++) CHECK(platform_api->test_step());
        CHECK_EQ_INT(COG_RESOURCE_PENDING, audio_api->sound_get_state(sound));
        let_gated_open(true);
        CHECK_EQ_INT(COG_RESOURCE_READY, settle(sound));
        CHECK_EQ_FLOAT((double)sound_frames / rate, audio_api->sound_get_duration(sound), 1e-7);
        wait_for_gated_closed();
    }
}

TEST_CHILD(reads_a_games_sounds_on_headless) {
    run_gated_on(cog_audio_headless_register, check_headless);
}

TEST(headless_audio_reads_the_sounds_of_a_games_own_decoder_waiting_while_it_works) {
    struct test_child child;
    SPAWN(reads_a_games_sounds_on_headless, &child);
    check_child(&child);
}
