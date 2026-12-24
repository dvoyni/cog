// Decoders of sounds of a game's own (api.md, decoder; architecture.md, Decoders), read whole and on in pieces: the
// order they are asked in, each answer of an open and of a read and what follows it, the channels cog refuses, the
// lengths files tell and do not keep, and what a decoder keeps from its open to its close. The formats are the tests'
// own, told by a letter, so that nothing decodes, and each test runs in a child that registers its decoders itself.

#include "audio/sounds.h"
#include "decoder/reads.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// ---- Refused

static cog_decoder_answer open_nothing(void *, cog_bytes, cog_sound_stream *) {
    return COG_DECODER_NOT_MINE;
}

static cog_decoder_answer read_nothing(void *, cog_sound_stream *, float *, uint32_t, uint32_t *) {
    return COG_DECODER_DONE;
}

static bool rewind_nothing(void *, cog_sound_stream *) {
    return true;
}

TEST(a_sound_decoder_with_no_name_open_read_or_rewind_is_refused_at_the_call) {
    EXPECT_ERROR("cog_decoder_register_sound: decoder is NULL");
    EXPECT_ERROR("cog_decoder_register_sound: decoder->name is NULL");
    EXPECT_ERROR("cog_decoder_register_sound: decoder->open is NULL");
    EXPECT_ERROR("cog_decoder_register_sound: decoder->read is NULL");
    EXPECT_ERROR("cog_decoder_register_sound: decoder->rewind is NULL");
    cog_sound_decoder decoder = {};
    cog_decoder_register_sound(nullptr);
    CHECK_EQ_STR("cog_decoder_register_sound: decoder is NULL", core_api->get_last_error());
    cog_decoder_register_sound(&decoder);
    decoder.name = "A";
    cog_decoder_register_sound(&decoder);
    decoder.open = open_nothing;
    cog_decoder_register_sound(&decoder);
    decoder.read = read_nothing;
    cog_decoder_register_sound(&decoder);
}

// ---- A decoder of the tests' own

// Takes a file starting with letter: a sound whose sample n is first + n, given up to piece frames at a time. Its opens
// and its reads each answer working as many times as told, then as they end. Counts what it is called for.
typedef struct letter_decoder {
    char letter;
    uint32_t channels;
    uint64_t told, given; // the frames its open tells, and those its reads give
    uint32_t piece;
    float first;
    int open_working, read_working, rewind_working;
    // How its open ends, and its reads once given frames have gone, DONE being the end. DONE where left out, unless it
    // disowns, as NOT_MINE is 0.
    cog_decoder_answer open_end, read_end;
    bool disowns;
    const char *why;
    bool fails_rewind;
    int opens, closes, states;
} letter_decoder;

typedef struct letter_state {
    int working;
    uint64_t place;
} letter_state;

static cog_decoder_answer end_letter(const letter_decoder *decoder, cog_decoder_answer answer, cog_sound_stream *stream) {
    if (decoder->why && answer != COG_DECODER_DONE) snprintf(stream->why, sizeof stream->why, "%s", decoder->why);
    return answer;
}

static cog_decoder_answer open_letter(void *payload, cog_bytes file, cog_sound_stream *stream) {
    letter_decoder *decoder = payload;
    decoder->opens++;
    if (*(const char *)file.ptr != decoder->letter) return COG_DECODER_NOT_MINE;
    letter_state *state = stream->state;
    if (!state) {
        decoder->states++;
        stream->state = state = core_api->alloc(sizeof *state);
        *state = (letter_state){.working = decoder->open_working};
    }
    if (state->working > 0) {
        state->working--;
        return COG_DECODER_WORKING;
    }
    state->working = decoder->read_working;
    stream->channels = decoder->channels;
    stream->sample_rate = 8000;
    if (!stream->frame_count) stream->frame_count = decoder->told;
    return end_letter(decoder, decoder->open_end, stream);
}

static cog_decoder_answer read_letter(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                      uint32_t *out_frames) {
    letter_decoder *decoder = payload;
    letter_state *state = stream->state;
    if (state->working > 0) {
        state->working--;
        return COG_DECODER_WORKING;
    }
    state->working = decoder->read_working;
    const uint64_t left = decoder->given - state->place;
    uint32_t count = frames < decoder->piece ? frames : decoder->piece;
    if (count > left) count = (uint32_t)left;
    for (uint32_t i = 0; i < count * stream->channels; i++)
        out[i] = decoder->first + (float)(state->place * stream->channels + i);
    state->place += count;
    *out_frames = count;
    return end_letter(decoder, state->place == decoder->given ? decoder->read_end : COG_DECODER_DONE, stream);
}

static bool rewind_letter(void *payload, cog_sound_stream *stream) {
    letter_decoder *decoder = payload;
    if (decoder->fails_rewind) {
        end_letter(decoder, COG_DECODER_BROKEN, stream);
        return false;
    }
    *(letter_state *)stream->state = (letter_state){.working = decoder->rewind_working};
    return true;
}

static void close_letter(void *payload, cog_sound_stream *stream) {
    letter_decoder *decoder = payload;
    decoder->closes++;
    if (stream->state) decoder->states--;
    core_api->free(stream->state);
}

// decoder with what it leaves out filled: stereo, 10 frames told and given, 4 at a time, done at once.
static void register_letter(letter_decoder *decoder) {
    if (!decoder->channels) decoder->channels = 2;
    if (!decoder->told) decoder->told = 10;
    if (!decoder->given) decoder->given = decoder->told;
    if (!decoder->piece) decoder->piece = 4;
    if (!decoder->open_end && !decoder->disowns) decoder->open_end = COG_DECODER_DONE;
    if (!decoder->read_end && !decoder->disowns) decoder->read_end = COG_DECODER_DONE;
    // Copied, so its own may go.
    cog_sound_decoder given = {.name = "LETTER",
                               .payload = decoder,
                               .open = open_letter,
                               .read = read_letter,
                               .rewind = rewind_letter,
                               .close = close_letter};
    cog_decoder_register_sound(&given);
    memset(&given, 0, sizeof given);
}

static const cog_bytes file_a = {"A", 1}, file_c = {"C", 1};

static bool is_stream_empty(const cog_sound_stream *stream) {
    return !stream->state && !stream->decoder && !stream->channels && !stream->sample_rate && !stream->frame_count;
}

static bool is_sound_empty(const cog_decoded_sound *sound) {
    return !sound->state && !sound->samples && !sound->channels && !sound->sample_rate && !sound->frame_count &&
           !sound->browser_sound;
}

// ---- The order

TEST_CHILD(asks_own_sound_decoders_first) {
    compose_core();
    static letter_decoder other = {.letter = 'B'}, first = {.letter = 'A', .first = 100}, second = {.letter = 'A'};
    // The first byte of a WAV, whose decoder of cog's is registered before it.
    static letter_decoder wav_like = {.letter = 'R', .first = 200};
    cog_decoder_register_builtins();
    register_letter(&other);
    register_letter(&first);
    register_letter(&second);
    register_letter(&wav_like);
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_a, &sound));
    CHECK_EQ_FLOAT(100, sound.samples[0], 0);
    CHECK_EQ_INT(1, other.opens);
    CHECK_EQ_INT(0, second.opens);
    cog_decoder_release_sound(&sound);

    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(wav_of((float[]){0.5f}, 1, 1), &sound));
    CHECK_EQ_FLOAT(200, sound.samples[0], 0);
    cog_decoder_release_sound(&sound);
    CHECK_EQ_INT(0, first.states + wav_like.states);
}

TEST(the_games_own_sound_decoders_are_asked_before_cogs_in_the_order_registered) {
    SPAWN_SILENT(asks_own_sound_decoders_first);
}

// ---- Whole sounds

TEST_CHILD(reads_whole_through_a_stream) {
    compose_core();
    static letter_decoder other = {.letter = 'B'};
    static letter_decoder slow = {.letter = 'A', .open_working = 2, .read_working = 1};
    register_letter(&other);
    register_letter(&slow);
    cog_decoded_sound sound = {}, beside = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_sound(file_a, &beside));
    // Two waits for the open, then one before each of its pieces, of 4, 4 and 2 frames.
    for (int i = 0; i < 5; i++) {
        CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_sound(file_a, &sound));
        CHECK(!sound.samples && !sound.frame_count);
        CHECK(!cog_decoder_take_samples(&sound));
        CHECK_EQ_STR("there is no sound to take samples from", sound.why);
    }
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_a, &sound));
    CHECK_EQ_UINT(2, sound.channels);
    CHECK_EQ_UINT(8000, sound.sample_rate);
    CHECK_EQ_UINT(10, sound.frame_count);
    for (int i = 0; i < 20; i++) CHECK_EQ_FLOAT(i, sound.samples[i], 0);
    CHECK_EQ_STR("", sound.why);
    CHECK(cog_decoder_take_samples(&sound));
    CHECK_EQ_UINT(0, sound.browser_sound);
    // The decoder asked before it was asked once for each sound, and it has let go of what it kept for this one.
    CHECK_EQ_INT(2, other.opens);
    CHECK_EQ_INT(1, slow.closes);
    cog_decoder_release_sound(&sound);
    CHECK(is_sound_empty(&sound));
    CHECK_EQ_INT(1, slow.closes);

    // Given up while it works, and nothing more to let go after.
    cog_decoder_release_sound(&beside);
    CHECK_EQ_INT(2, slow.closes);
    CHECK_EQ_INT(0, slow.states);
    cog_decoder_release_sound(&beside);
    CHECK_EQ_INT(2, slow.closes);
}

TEST(a_whole_sound_is_waited_for_while_its_decoder_opens_and_reads_it_until_done_or_given_up) {
    SPAWN_SILENT(reads_whole_through_a_stream);
}

TEST_CHILD(reads_lengths_not_kept) {
    compose_core();
    static letter_decoder shorter = {.letter = 'A', .told = 10, .given = 7};
    static letter_decoder longer = {.letter = 'C', .told = 5, .given = 9};
    static letter_decoder huge = {.letter = 'D', .told = UINT64_MAX, .given = 1};
    register_letter(&shorter);
    register_letter(&longer);
    register_letter(&huge);
    static letter_decoder lengthy = {.letter = 'E', .told = 3000000, .piece = 700001};
    register_letter(&lengthy);
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_a, &sound));
    CHECK_EQ_UINT(7, sound.frame_count);
    CHECK_EQ_FLOAT(13, sound.samples[13], 0);
    cog_decoder_release_sound(&sound);
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_c, &sound));
    CHECK_EQ_UINT(5, sound.frame_count);
    CHECK_EQ_FLOAT(9, sound.samples[9], 0);
    cog_decoder_release_sound(&sound);
    // Told more than any memory holds, which is not asked for before the frames come.
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound((cog_bytes){"D", 1}, &sound));
    CHECK_EQ_UINT(1, sound.frame_count);
    CHECK_EQ_FLOAT(1, sound.samples[1], 0);
    cog_decoder_release_sound(&sound);
    // Longer than the room a read starts with.
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound((cog_bytes){"E", 1}, &sound));
    CHECK_EQ_UINT(3000000, sound.frame_count);
    for (uint32_t i = 0; i < 6000000; i += 999983) CHECK_EQ_FLOAT(i, sound.samples[i], 0);
    CHECK_EQ_FLOAT(5999999, sound.samples[5999999], 0);
    cog_decoder_release_sound(&sound);
    CHECK_EQ_INT(0, shorter.states + longer.states + huge.states + lengthy.states);
}

TEST(a_whole_sound_has_the_frames_that_came_and_none_past_the_length_its_file_told) {
    SPAWN_SILENT(reads_lengths_not_kept);
}

// ---- Streams

TEST_CHILD(reads_a_stream_on) {
    compose_core();
    static letter_decoder decoder = {.letter = 'A', .open_working = 1, .read_working = 1, .rewind_working = 2};
    register_letter(&decoder);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_UINT(2, stream.channels);
    CHECK_EQ_UINT(8000, stream.sample_rate);
    CHECK_EQ_UINT(10, stream.frame_count);
    float out[8];
    uint32_t frames = 9;
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_UINT(0, frames);
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, out, 3, &frames));
    CHECK_EQ_UINT(3, frames);
    CHECK_EQ_FLOAT(5, out[5], 0);

    // Back at the start its first frames may be waited for again.
    CHECK(cog_decoder_rewind_stream(&stream));
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_FLOAT(0, out[0], 0);
    static const uint32_t rest[] = {4, 2, 0, 0};
    for (int i = 0; i < 4; i++) {
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, 4, &frames));
        CHECK_EQ_UINT(rest[i], frames);
    }
    CHECK_EQ_INT(0, decoder.closes);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(1, decoder.closes);
    CHECK(is_stream_empty(&stream));
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(1, decoder.closes);

    // Given up while it opens.
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_open_sound(file_a, &stream));
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(2, decoder.closes);
    CHECK_EQ_INT(0, decoder.states);

    // One not open is neither read nor rewound.
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_STR("the stream is not open", stream.why);
    CHECK_EQ_UINT(0, frames);
    CHECK(!cog_decoder_rewind_stream(&stream));
}

TEST(a_stream_is_read_on_waited_for_and_rewound_until_closed) {
    SPAWN_SILENT(reads_a_stream_on);
}

TEST_CHILD(fails_rewinds) {
    compose_core();
    static letter_decoder told = {.letter = 'A', .fails_rewind = true, .why = "its server has no way back"};
    static letter_decoder silent = {.letter = 'C', .fails_rewind = true};
    register_letter(&told);
    register_letter(&silent);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_a, &stream));
    CHECK(!cog_decoder_rewind_stream(&stream));
    CHECK_EQ_STR("its server has no way back", stream.why);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_c, &stream));
    CHECK(!cog_decoder_rewind_stream(&stream));
    CHECK_EQ_STR("the LETTER does not go back to its start", stream.why);
    cog_decoder_close_stream(&stream);
}

TEST(a_rewind_the_decoder_cannot_make_is_false_with_the_reason) {
    SPAWN_SILENT(fails_rewinds);
}

// ---- Broken

TEST_CHILD(ends_on_a_broken_sound) {
    compose_core();
    static letter_decoder broken = {.letter = 'A', .open_working = 1, .open_end = COG_DECODER_BROKEN, .why = "it is torn"};
    static letter_decoder next = {.letter = 'A'};
    static letter_decoder silent = {.letter = 'C', .open_end = COG_DECODER_BROKEN};
    static letter_decoder fickle = {.letter = 'D', .open_working = 1, .disowns = true};
    register_letter(&broken);
    register_letter(&next);
    register_letter(&silent);
    register_letter(&fickle);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_STR("it is torn", stream.why);
    CHECK(is_stream_empty(&stream));
    CHECK_EQ_INT(0, next.opens);
    CHECK_EQ_INT(1, broken.closes);
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered(file_a, &sound));
    CHECK_EQ_STR("it is torn", sound.why);
    CHECK(is_sound_empty(&sound));
    CHECK_EQ_INT(0, next.opens);

    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_sound(file_c, &sound));
    CHECK_EQ_STR("the LETTER does not decode", sound.why);

    // Disowned once it has worked on it.
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered((cog_bytes){"D", 1}, &sound));
    CHECK_EQ_STR("the LETTER does not decode", sound.why);
    CHECK_EQ_INT(0, broken.states + silent.states + fickle.states);
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(a_broken_sound_ends_the_search_with_the_decoders_reason_its_state_let_go) {
    SPAWN_SILENT(ends_on_a_broken_sound);
}

TEST_CHILD(breaks_midway) {
    compose_core();
    static letter_decoder broken = {
        .letter = 'A', .given = 6, .read_end = COG_DECODER_BROKEN, .why = "its second half is missing"};
    static letter_decoder disowned = {.letter = 'C', .given = 2, .open_end = COG_DECODER_DONE, .disowns = true};
    register_letter(&broken);
    register_letter(&disowned);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_a, &stream));
    float out[8];
    uint32_t frames;
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_UINT(2, frames);
    CHECK_EQ_FLOAT(11, out[3], 0);
    CHECK_EQ_STR("its second half is missing", stream.why);
    // The caller's to close.
    CHECK_EQ_INT(0, broken.closes);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(1, broken.closes);

    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_c, &stream));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_stream(&stream, out, 4, &frames));
    CHECK_EQ_STR("the LETTER does not decode", stream.why);
    cog_decoder_close_stream(&stream);

    // Read whole, it is broken whole.
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_sound(file_a, &sound));
    CHECK_EQ_STR("its second half is missing", sound.why);
    CHECK(is_sound_empty(&sound));
    CHECK_EQ_INT(0, broken.states + disowned.states);
}

TEST(a_sound_broken_midway_gives_a_stream_the_frames_before_the_fault_and_a_whole_read_none) {
    SPAWN_SILENT(breaks_midway);
}

// ---- Channels

TEST_CHILD(refuses_many_channels) {
    compose_core();
    static letter_decoder many = {.letter = 'A', .channels = 3, .open_working = 1}, mono = {.letter = 'C', .channels = 1};
    register_letter(&many);
    register_letter(&mono);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_open_sound(file_a, &stream));
    CHECK_EQ_STR("it has 3 channels: a sound has 1 or 2", stream.why);
    CHECK(is_stream_empty(&stream));
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered(file_a, &sound));
    CHECK_EQ_STR("it has 3 channels: a sound has 1 or 2", sound.why);
    CHECK_EQ_INT(0, many.states);
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_c, &sound));
    CHECK_EQ_UINT(1, sound.channels);
    CHECK_EQ_FLOAT(9, sound.samples[9], 0);
    cog_decoder_release_sound(&sound);
}

TEST(a_sound_of_more_than_2_channels_is_refused_whichever_decoder_reads_it) {
    SPAWN_SILENT(refuses_many_channels);
}

// ---- What a read allocates, and a decoder that keeps nothing

static cog_decoder_answer open_short(void *, cog_bytes, cog_sound_stream *stream) {
    stream->channels = 1;
    stream->sample_rate = 1;
    stream->frame_count = 1;
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_short(void *, cog_sound_stream *, float *out, uint32_t, uint32_t *out_frames) {
    *out = 0.25f;
    *out_frames = 1;
    return COG_DECODER_DONE;
}

TEST_CHILD(reads_without_a_close) {
    // Before core, as a game may.
    cog_decoder_register_sound(
        &(cog_sound_decoder){.name = "SHORT", .open = open_short, .read = read_short, .rewind = rewind_nothing});
    compose_counting_core();
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_sound(file_a, &sound));
    CHECK_EQ_FLOAT(0.25, sound.samples[0], 0);
    CHECK_EQ_INT(1, test_allocations_count_live());
    // Kept by the caller, who frees it.
    float *kept = sound.samples;
    sound.samples = nullptr;
    cog_decoder_release_sound(&sound);
    CHECK_EQ_INT(1, test_allocations_count_live());
    core_api->free(kept);
    CHECK_EQ_INT(0, test_allocations_count_live());
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file_a, &stream));
    cog_decoder_close_stream(&stream);
    CHECK(is_stream_empty(&stream));
}

TEST(a_sound_decoder_registered_before_core_with_no_close_reads_samples_the_caller_may_keep) {
    SPAWN_SILENT(reads_without_a_close);
}
