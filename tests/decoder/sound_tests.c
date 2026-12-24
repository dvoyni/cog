// cog's decoders of sounds, Ogg Vorbis's, MP3's and WAV's, through the public calls alone (api.md, decoder;
// architecture.md, Decoders): each format's rate, channels, exact length and samples, whole and in pieces, and again
// after a rewind; the kinds of WAV; files that do not decode or end short; which call a file without its decoder names;
// and reads by jobs at once, and what they allocate, given back. Each test runs in a child that registers the decoders
// itself.
//
// The fixtures are audio's, a second of a 440 Hz sine at 44.1 kHz made by FFmpeg, whose sine peaks at an eighth:
// sine.ogg in stereo, each side at 1/√2 of it, and sine.mp3 in mono by LAME, with no tag, so that the 1105 frames LAME
// and a decoder put before the sound and the 875 after it are played.

#include "audio/sounds.h"
#include "decoder/reads.h"
#include "gfx/images.h"
#include "test.h"

#include <math.h>
#include <string.h>

static const uint8_t sine_ogg[] = {
#embed "../audio/builtin/fixtures/sine.ogg"
};

static const uint8_t sine_mp3[] = {
#embed "../audio/builtin/fixtures/sine.mp3"
};

constexpr uint32_t sine_rate = 44100, sine_frames = 44100, mp3_delay = 1105, mp3_frames = 46080;
constexpr double ogg_peak = 0.08839, mp3_peak = 0.125;

// The MP3 with the tag LAME writes before its frames, a silent frame of the same header that tells their number and
// what to trim at each end: here what is not the sine.
static cog_bytes tag_mp3(void) {
    static uint8_t tagged[208 + sizeof sine_mp3];
    memset(tagged, 0, 208);
    memcpy(tagged, sine_mp3, 4);
    tagged[2] &= (uint8_t)~0x02; // not padded: 208 bytes, 144 × 64000 / 44100
    // After the header and mono's 17 bytes of side information.
    uint8_t *tag = tagged + 4 + 17;
    memcpy(tag, "Info", 4);
    tag[7] = 1; // it holds the number of frames
    tag[11] = mp3_frames / 1152;
    memcpy(tag + 12, "LAME3.100", 9);
    // The encoder's own delay and padding, 12 bits each, a decoder's 529 frames more and fewer.
    constexpr uint32_t delay = mp3_delay - 529, padding = mp3_frames - mp3_delay - sine_frames + 529;
    tag[33] = delay >> 4;
    tag[34] = (uint8_t)(delay << 4 | padding >> 8);
    tag[35] = (uint8_t)padding;
    memcpy(tagged + 208, sine_mp3, sizeof sine_mp3);
    return COG_BYTES(tagged);
}

// ---- Each format's samples

// Checks that channel of sound is the sine of peak in frames 2205 to 42000, its first frame being the sound's at start.
static void check_sine(const cog_decoded_sound *sound, uint32_t channel, uint32_t start, double peak) {
    constexpr double pi = 3.14159265358979323846;
    double worst = 0;
    for (uint32_t i = 2205; i < 42000; i++) {
        double expected = peak * sin(2 * pi * 440 * i / sine_rate);
        worst = fmax(worst, fabs(expected - sound->samples[(size_t)(start + i) * sound->channels + channel]));
    }
    // What the lossy formats lose of it.
    CHECK_EQ_FLOAT(0, worst, 0.01);
}

static void read_whole(cog_bytes file, uint32_t channels, uint32_t frames, cog_decoded_sound *sound) {
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, sound));
    CHECK_EQ_UINT(channels, sound->channels);
    CHECK_EQ_UINT(sine_rate, sound->sample_rate);
    CHECK_EQ_UINT(frames, sound->frame_count);
    CHECK(cog_decoder_take_samples(sound));
    CHECK(sound->samples);
}

TEST_CHILD(reads_vorbis) {
    compose_core();
    cog_decoder_register_vorbis();
    cog_decoded_sound sound = {};
    read_whole(COG_BYTES(sine_ogg), 2, sine_frames, &sound);
    CHECK(sound.samples);
    check_sine(&sound, 0, 0, ogg_peak);
    check_sine(&sound, 1, 0, ogg_peak);
    cog_decoder_release_sound(&sound);
}

TEST(an_ogg_vorbis_reads_whole_as_its_samples) {
    SPAWN_SILENT(reads_vorbis);
}

TEST_CHILD(reads_mp3) {
    compose_core();
    cog_decoder_register_mp3();
    cog_decoded_sound untagged = {}, tagged = {};
    read_whole(COG_BYTES(sine_mp3), 1, mp3_frames, &untagged);
    CHECK(untagged.samples);
    check_sine(&untagged, 0, mp3_delay, mp3_peak);
    read_whole(tag_mp3(), 1, sine_frames, &tagged);
    CHECK(tagged.samples);
    check_sine(&tagged, 0, 0, mp3_peak);
    CHECK(memcmp(untagged.samples + mp3_delay, tagged.samples, sine_frames * sizeof(float)) == 0);
    cog_decoder_release_sound(&untagged);
    cog_decoder_release_sound(&tagged);
}

TEST(an_mp3_reads_whole_as_its_samples_trimmed_at_both_ends_where_a_tag_tells_them) {
    SPAWN_SILENT(reads_mp3);
}

// ---- The kinds of WAV: 0, a half, -1 and a quarter in each

typedef struct file_writer {
    uint8_t bytes[256];
    size_t size;
    bool is_big_endian;
} file_writer;

static void put_bytes(file_writer *writer, const void *bytes, size_t size) {
    memcpy(writer->bytes + writer->size, bytes, size);
    writer->size += size;
}

static void put_text(file_writer *writer, const char *text) {
    put_bytes(writer, text, strlen(text));
}

static void put_number(file_writer *writer, uint64_t value, int size) {
    for (int i = 0; i < size; i++)
        writer->bytes[writer->size++] = (uint8_t)(value >> 8 * (writer->is_big_endian ? size - 1 - i : i));
}

// A chunk of samples at bits each, as whole numbers.
static void put_samples(file_writer *writer, int bits) {
    static const int eighths[] = {0, 4, -8, 2};
    for (int i = 0; i < 4; i++) put_number(writer, (uint64_t)((int64_t)eighths[i] * (1LL << (bits - 4))), bits / 8);
}

// What a WAV's "fmt " chunk holds, but for its name and size: mono.
static void put_format(file_writer *writer, int tag, int bits) {
    put_number(writer, (uint64_t)tag, 2);
    put_number(writer, 1, 2);
    put_number(writer, sine_rate, 4);
    put_number(writer, sine_rate * (uint64_t)bits / 8, 4);
    put_number(writer, (uint64_t)bits / 8, 2);
    put_number(writer, (uint64_t)bits, 2);
}

static cog_bytes write_riff(file_writer *writer, const char *name, bool is_big_endian, int bits) {
    *writer = (file_writer){.is_big_endian = is_big_endian};
    const uint32_t size = 4 * (uint32_t)bits / 8;
    put_text(writer, name);
    put_number(writer, 36 + size, 4);
    put_text(writer, "WAVEfmt ");
    put_number(writer, 16, 4);
    put_format(writer, 1, bits);
    put_text(writer, "data");
    put_number(writer, size, 4);
    put_samples(writer, bits);
    return (cog_bytes){writer->bytes, writer->size};
}

// A WAV of size bytes of samples in the encoding tag, at bits each.
static cog_bytes write_encoded(file_writer *writer, int tag, int bits, const void *samples, uint32_t size) {
    *writer = (file_writer){};
    put_text(writer, "RIFF");
    put_number(writer, 36 + size, 4);
    put_text(writer, "WAVEfmt ");
    put_number(writer, 16, 4);
    put_format(writer, tag, bits);
    put_text(writer, "data");
    put_number(writer, size, 4);
    put_bytes(writer, samples, size);
    return (cog_bytes){writer->bytes, writer->size};
}

static cog_bytes write_rf64(file_writer *writer) {
    *writer = (file_writer){};
    put_text(writer, "RF64");
    put_number(writer, UINT32_MAX, 4);
    put_text(writer, "WAVEds64");
    put_number(writer, 28, 4);
    put_number(writer, 80, 8); // the file's size but 8, the samples' and their number
    put_number(writer, 8, 8);
    put_number(writer, 4, 8);
    put_number(writer, 0, 4);
    put_text(writer, "fmt ");
    put_number(writer, 16, 4);
    put_format(writer, 1, 16);
    put_text(writer, "data");
    put_number(writer, UINT32_MAX, 4);
    put_samples(writer, 16);
    return (cog_bytes){writer->bytes, writer->size};
}

static void put_guid(file_writer *writer, const char *name) {
    static const uint8_t rest[] = {0xf3, 0xac, 0xd3, 0x11, 0x8c, 0xd1, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a};
    put_text(writer, name);
    put_bytes(writer, rest, sizeof rest);
}

static cog_bytes write_wave64(file_writer *writer) {
    *writer = (file_writer){};
    static const uint8_t riff[] = {'r',  'i',  'f',  'f',  0x2e, 0x91, 0xcf, 0x11,
                                   0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00};
    put_bytes(writer, riff, sizeof riff);
    put_number(writer, 112, 8);
    put_guid(writer, "wave");
    put_guid(writer, "fmt ");
    put_number(writer, 40, 8); // a chunk's size counts its own 24 bytes
    put_format(writer, 1, 16);
    put_guid(writer, "data");
    put_number(writer, 32, 8);
    put_samples(writer, 16);
    return (cog_bytes){writer->bytes, writer->size};
}

static cog_bytes write_aiff(file_writer *writer, bool is_aifc) {
    *writer = (file_writer){.is_big_endian = true};
    put_text(writer, "FORM");
    put_number(writer, is_aifc ? 60 : 54, 4);
    put_text(writer, is_aifc ? "AIFC" : "AIFF");
    put_text(writer, "COMM");
    put_number(writer, is_aifc ? 24 : 18, 4);
    put_number(writer, 1, 2);
    put_number(writer, 4, 4);
    put_number(writer, 16, 2);
    // The rate, an 80-bit float.
    put_number(writer, 0x400e, 2);
    put_number(writer, (uint64_t)sine_rate << 48, 8);
    // Little-endian samples in a big-endian file, with a compression's name of none.
    if (is_aifc) {
        put_text(writer, "sowt");
        put_number(writer, 0, 2);
    }
    put_text(writer, "SSND");
    put_number(writer, 16, 4);
    put_number(writer, 0, 8);
    writer->is_big_endian = !is_aifc;
    put_samples(writer, 16);
    return (cog_bytes){writer->bytes, writer->size};
}

static void check_samples(cog_bytes file, const float expected[4]) {
    cog_decoded_sound sound = {};
    read_whole(file, 1, 4, &sound);
    CHECK(sound.samples);
    for (int i = 0; i < 4; i++) CHECK_EQ_FLOAT(expected[i], sound.samples[i], 0);
    cog_decoder_release_sound(&sound);
}

static void check_quarters(cog_bytes file) {
    check_samples(file, (float[]){0, 0.5f, -1, 0.25f});
}

TEST_CHILD(reads_wavs) {
    compose_core();
    cog_decoder_register_wav();
    file_writer writer;
    for (int bits = 16; bits <= 32; bits += 8) check_quarters(write_riff(&writer, "RIFF", false, bits));
    check_quarters(write_riff(&writer, "RIFX", true, 16));
    check_quarters(write_rf64(&writer));
    check_quarters(write_wave64(&writer));
    check_quarters(write_aiff(&writer, false));
    check_quarters(write_aiff(&writer, true));

    // 64-bit floats; 8 bits, unsigned; and G.711's A-law and µ-law, whose values are of 16 bits.
    check_quarters(write_encoded(&writer, 3, 64, (double[]){0, 0.5, -1, 0.25}, 32));
    check_samples(write_encoded(&writer, 1, 8, (uint8_t[]){0, 255, 128, 192}, 4), (float[]){-1, 127 / 128.0f, 0, 0.5f});
    check_samples(write_encoded(&writer, 6, 8, (uint8_t[]){0xd5, 0x55, 0xaa, 0x2a}, 4),
                  (float[]){8 / 32768.0f, -8 / 32768.0f, 32256 / 32768.0f, -32256 / 32768.0f});
    check_samples(write_encoded(&writer, 7, 8, (uint8_t[]){0xff, 0x80, 0x00, 0xff}, 4),
                  (float[]){0, 32124 / 32768.0f, -32124 / 32768.0f, 0});

    // 32-bit floats, in stereo, come back as they are.
    float samples[200];
    for (uint32_t i = 0; i < 200; i++) samples[i] = waveform_at(i);
    cog_decoded_sound sound = {};
    read_whole(wav_at(samples, 100, 2, sine_rate), 2, 100, &sound);
    CHECK(sound.samples);
    CHECK(memcmp(samples, sound.samples, sizeof samples) == 0);
    cog_decoder_release_sound(&sound);

    // One of no samples is a sound of no frames.
    read_whole(wav_at(samples, 0, 2, sine_rate), 2, 0, &sound);
    cog_decoder_release_sound(&sound);
}

TEST(a_wav_of_each_kind_and_an_aiff_read_as_their_samples) {
    SPAWN_SILENT(reads_wavs);
}

// ---- Streams

// Reads stream on from frame at, up to until, a piece at a time, checking each against whole's samples.
static void check_pieces(cog_sound_stream *stream, const cog_decoded_sound *whole, uint64_t at, uint64_t until,
                         uint32_t piece) {
    static float out[8192];
    while (at < until) {
        uint32_t frames;
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(stream, out, piece, &frames));
        CHECK(frames >= 1 && frames <= piece);
        if (frames > until - at) frames = (uint32_t)(until - at);
        CHECK(memcmp(whole->samples + at * whole->channels, out, frames * whole->channels * sizeof(float)) == 0);
        at += frames;
    }
}

static void check_stream(cog_bytes file) {
    cog_decoded_sound whole = {};
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, &whole));
    CHECK(cog_decoder_take_samples(&whole));
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(whole.channels, stream.channels);
    CHECK_EQ_UINT(whole.sample_rate, stream.sample_rate);
    CHECK_EQ_UINT(whole.frame_count, stream.frame_count);
    // Rewound inside a packet, then at the end, twice.
    check_pieces(&stream, &whole, 0, 997 * 3, 997);
    CHECK(cog_decoder_rewind_stream(&stream));
    for (int i = 0; i < 2; i++) {
        check_pieces(&stream, &whole, 0, whole.frame_count, i ? 4096 : 333);
        float out[2];
        uint32_t frames;
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, 1, &frames));
        CHECK_EQ_UINT(0, frames);
        CHECK(cog_decoder_rewind_stream(&stream));
    }
    // Two streams of one file are each at their own place.
    cog_sound_stream second = {.frame_count = stream.frame_count};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &second));
    CHECK_EQ_UINT(stream.frame_count, second.frame_count);
    check_pieces(&stream, &whole, 0, 1000, 100);
    check_pieces(&second, &whole, 0, whole.frame_count, 4096);
    cog_decoder_close_stream(&second);
    cog_decoder_close_stream(&stream);

    // A length already known is taken as it is.
    stream.frame_count = 123;
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(123, stream.frame_count);
    cog_decoder_close_stream(&stream);
    cog_decoder_release_sound(&whole);
}

static cog_bytes make_long_wav(void) {
    static float samples[2 * 10000];
    for (uint32_t i = 0; i < 2 * 10000; i++) samples[i] = waveform_at(i);
    return wav_of(samples, 10000, 2);
}

TEST_CHILD(streams_each_format) {
    compose_core();
    cog_decoder_register_builtins();
    check_stream(COG_BYTES(sine_ogg));
    check_stream(COG_BYTES(sine_mp3));
    check_stream(tag_mp3());
    check_stream(make_long_wav());
}

TEST(a_stream_gives_the_whole_reads_frames_piece_by_piece_and_again_after_a_rewind) {
    SPAWN_SILENT(streams_each_format);
}

// ---- Files that do not decode, or not whole

static void check_starts(const char *start, const char *text) {
    if (strncmp(text, start, strlen(start)) != 0) CHECK_EQ_STR(start, text);
}

static void check_broken(cog_bytes file, const char *why) {
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered(file, &sound));
    check_starts(why, sound.why);
    CHECK(!sound.samples && !sound.state && !sound.browser_sound && !sound.frame_count);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_open_sound(file, &stream));
    check_starts(why, stream.why);
    CHECK(!stream.state && !stream.decoder && !stream.channels);
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST_CHILD(reads_broken_sounds) {
    compose_core();
    cog_decoder_register_builtins();
    // Cut inside its headers, and after them, before any sound, so that no page tells its length.
    check_broken((cog_bytes){sine_ogg, 1000}, "the Ogg Vorbis does not decode");
    check_broken((cog_bytes){sine_ogg, 3391}, "the Ogg Vorbis does not decode");
    check_broken((cog_bytes){sine_mp3, 100}, "the MP3 does not decode");
    check_broken((cog_bytes){"ID3 and then no frames", 22}, "the MP3 does not decode");
    check_broken((cog_bytes){"RIFF1234WAVEand no chunks", 25}, "the WAV does not decode");
    // G.722, which miniaudio opens and reads nothing of.
    file_writer writer;
    check_broken(write_encoded(&writer, 0x028f, 8, "G722", 4),
                 "the WAV does not decode: its samples are encoded as 0x028f");
    const float samples[6] = {};
    check_broken(wav_of(samples, 1, 6), "it has 6 channels: a sound has 1 or 2");
}

TEST(a_sound_cut_short_of_any_frame_or_of_6_channels_is_broken_with_the_reason) {
    SPAWN_SILENT(reads_broken_sounds);
}

TEST_CHILD(reads_cut_sounds) {
    compose_core();
    cog_decoder_register_builtins();
    cog_decoded_sound sound = {};
    // A WAV has the frames that are there.
    cog_bytes file = make_long_wav();
    file.size -= 1000 * 2 * sizeof(float);
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, &sound));
    CHECK_EQ_UINT(9000, sound.frame_count);
    cog_decoder_release_sound(&sound);

    // An Ogg Vorbis without its last page ends with the page before, which tells 44032.
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered((cog_bytes){sine_ogg, 7100}, &sound));
    CHECK_EQ_UINT(44032, sound.frame_count);
    cog_decoder_release_sound(&sound);

    // An MP3's tag tells more than half the file gives.
    file = tag_mp3();
    file.size /= 2;
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(sine_frames, stream.frame_count);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, &sound));
    CHECK(sound.frame_count > sine_frames / 3 && sound.frame_count < sine_frames * 2 / 3);
    cog_decoder_release_sound(&sound);

    // A tag damaged to tell terabytes is not believed before the frames come.
    static uint8_t damaged[208 + sizeof sine_mp3];
    memcpy(damaged, tag_mp3().ptr, sizeof damaged);
    damaged[4 + 17 + 8] = 0x80;
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(COG_BYTES(damaged), &sound));
    CHECK_EQ_UINT(mp3_frames - mp3_delay, sound.frame_count);
    cog_decoder_release_sound(&sound);
}

TEST(a_sound_cut_short_or_of_a_damaged_length_reads_as_the_frames_that_are_there) {
    SPAWN_SILENT(reads_cut_sounds);
}

TEST_CHILD(streams_a_torn_ogg) {
    compose_core();
    cog_decoder_register_vorbis();
    // Its last page is no page any more, though its length is known.
    static uint8_t torn[sizeof sine_ogg];
    memcpy(torn, sine_ogg, sizeof torn);
    torn[7100] = 'X';
    cog_sound_stream stream = {.frame_count = sine_frames};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(COG_BYTES(torn), &stream));
    static float out[sine_frames * 2];
    uint64_t at = 0;
    cog_decoder_answer answer = COG_DECODER_DONE;
    while (answer == COG_DECODER_DONE) {
        uint32_t frames;
        answer = read_stream_until_answered(&stream, out, sine_frames, &frames);
        at += frames;
        CHECK(answer == COG_DECODER_BROKEN || frames > 0);
    }
    CHECK_EQ_INT(COG_DECODER_BROKEN, answer);
    CHECK_EQ_UINT(44032, at);
    check_starts("the Ogg Vorbis does not decode: ", stream.why);
    cog_decoder_close_stream(&stream);

    // What follows the last page, such as a tag, is no fault of the sound's.
    static uint8_t followed[sizeof sine_ogg + 128] = {};
    memcpy(followed, sine_ogg, sizeof sine_ogg);
    memcpy(followed + sizeof sine_ogg, "TAG", 3);
    cog_decoded_sound sound = {};
    read_whole(COG_BYTES(followed), 2, sine_frames, &sound);
    cog_decoder_release_sound(&sound);
}

TEST(an_ogg_vorbis_torn_midway_gives_the_frames_before_and_the_reason) {
    SPAWN_SILENT(streams_a_torn_ogg);
}

// ---- Which decoders are registered

static void check_not_mine(cog_bytes file, const char *why) {
    cog_decoded_sound sound = {};
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_read_sound(file, &sound));
    CHECK_EQ_STR(why, sound.why);
    CHECK(!sound.samples && !sound.state);
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_STR(why, stream.why);
    CHECK(!stream.state && !stream.decoder);
    CHECK_EQ_STR("", core_api->get_last_error());
}

static const char vorbis_missing[] = "no registered decoder takes an Ogg Vorbis: call cog_decoder_register_vorbis";
static const char mp3_missing[] = "no registered decoder takes an MP3: call cog_decoder_register_mp3";
static const char wav_missing[] = "no registered decoder takes a WAV: call cog_decoder_register_wav";
static const char none_takes[] = "no registered decoder takes the file";

TEST_CHILD(reads_with_no_sound_decoder) {
    compose_core();
    file_writer writer;
    check_not_mine(COG_BYTES(sine_ogg), vorbis_missing);
    check_not_mine(COG_BYTES(sine_mp3), mp3_missing);
    check_not_mine((cog_bytes){"ID3", 3}, mp3_missing);
    check_not_mine(make_long_wav(), wav_missing);
    check_not_mine(write_wave64(&writer), wav_missing);
    check_not_mine(write_aiff(&writer, true), wav_missing);
}

TEST_CHILD(reads_with_vorbis_alone) {
    compose_core();
    cog_decoder_register_vorbis();
    check_not_mine(COG_BYTES(sine_mp3), mp3_missing);
    check_not_mine(make_long_wav(), wav_missing);
}

TEST_CHILD(reads_with_mp3_alone) {
    compose_core();
    cog_decoder_register_mp3();
    check_not_mine(COG_BYTES(sine_ogg), vorbis_missing);
    check_not_mine(make_long_wav(), wav_missing);
}

TEST_CHILD(reads_with_wav_alone) {
    compose_core();
    cog_decoder_register_wav();
    check_not_mine(COG_BYTES(sine_ogg), vorbis_missing);
    check_not_mine(COG_BYTES(sine_mp3), mp3_missing);
}

TEST(a_sound_whose_decoder_is_not_registered_is_not_taken_the_reason_naming_the_call_where_cog_knows_the_format) {
    SPAWN_SILENT(reads_with_no_sound_decoder);
    SPAWN_SILENT(reads_with_vorbis_alone);
    SPAWN_SILENT(reads_with_mp3_alone);
    SPAWN_SILENT(reads_with_wav_alone);
}

TEST_CHILD(reads_other_files) {
    compose_core();
    cog_decoder_register_builtins();
    cog_decoder_register_builtins();
    cog_decoder_register_mp3();
    check_not_mine((cog_bytes){}, "the file is empty");
    check_not_mine((cog_bytes){sine_ogg, 0}, "the file is empty");
    check_not_mine((cog_bytes){"this is no sound", 16}, none_takes);
    // An Ogg of another sound, an MP3 behind other bytes, an AAC, whose layer is 0, and a WebP.
    static uint8_t other[sizeof sine_ogg];
    memcpy(other, sine_ogg, sizeof other);
    memcpy(other + 28, "OpusHead", 8);
    check_not_mine(COG_BYTES(other), none_takes);
    static uint8_t behind[1 + sizeof sine_mp3];
    memcpy(behind + 1, sine_mp3, sizeof sine_mp3);
    check_not_mine(COG_BYTES(behind), none_takes);
    check_not_mine((cog_bytes){"\xff\xf1\x50\x80", 4}, none_takes);
    check_not_mine((cog_bytes){"RIFF1234WEBP", 12}, none_takes);
    // An image is no sound, and a sound no image, whichever decoders are registered.
    check_not_mine(COG_BYTES(dot_png), none_takes);
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_read_image(make_long_wav(), &image));
    CHECK_EQ_STR(none_takes, image.why);
}

TEST(a_file_of_no_sound_format_of_cogs_is_not_taken_with_every_builtin_registered_once_or_again) {
    SPAWN_SILENT(reads_other_files);
}

// ---- Many at once, and what a read allocates

constexpr uint32_t read_count = 24;

typedef struct job_reads {
    cog_bytes files[3];
    cog_decoded_sound sounds[read_count];
    cog_decoder_answer answers[read_count];
} job_reads;

static bool read_item(void *payload, uint32_t index) {
    job_reads *reads = payload;
    reads->answers[index] = cog_decoder_read_sound(reads->files[index % 3], &reads->sounds[index]);
    return true;
}

static void check_job_reads(void) {
    static job_reads reads;
    reads.files[0] = COG_BYTES(sine_ogg);
    reads.files[1] = COG_BYTES(sine_mp3);
    reads.files[2] = make_long_wav();
    cog_decoded_sound alone[3] = {};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(reads.files[i], &alone[i]));
        CHECK(cog_decoder_take_samples(&alone[i]));
    }
    // Waited on, since no read of cog's is left working here: workers read several at once, and the web one by one.
    core_api->job_wait(core_api->job_run(read_item, &reads, read_count, COG_JOB_HIGH));
    for (uint32_t i = 0; i < read_count; i++) {
        cog_decoded_sound *sound = &reads.sounds[i];
        CHECK_EQ_INT(COG_DECODER_DONE, reads.answers[i]);
        CHECK(cog_decoder_take_samples(sound));
        const cog_decoded_sound *expected = &alone[i % 3];
        CHECK_EQ_UINT(expected->frame_count, sound->frame_count);
        CHECK(memcmp(expected->samples, sound->samples,
                     sound->frame_count * sound->channels * sizeof(float)) == 0);
        cog_decoder_release_sound(sound);
    }
    for (int i = 0; i < 3; i++) cog_decoder_release_sound(&alone[i]);
}

static int run_job_reads(void *) {
    check_job_reads();
    return 0;
}

TEST_CHILD(reads_sounds_by_jobs) {
    compose_headless();
    cog_decoder_register_builtins();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, run_job_reads, nullptr));
}

TEST(a_jobs_items_read_many_sounds_at_once) {
    SPAWN_SILENT(reads_sounds_by_jobs);
}

TEST_CHILD(reads_sounds_through_a_counting_core) {
    compose_counting_core();
    cog_decoder_register_builtins();
    CHECK_EQ_INT(0, test_allocations.allocs);
    const cog_bytes files[] = {COG_BYTES(sine_ogg), COG_BYTES(sine_mp3), make_long_wav()};
    for (int i = 0; i < 3; i++) {
        cog_decoded_sound sound = {};
        CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(files[i], &sound));
        CHECK(cog_decoder_take_samples(&sound));
        CHECK_EQ_INT(1, test_allocations_count_live());
        cog_decoder_release_sound(&sound);
        cog_sound_stream stream = {};
        CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(files[i], &stream));
        CHECK(test_allocations_count_live() > 0);
        cog_decoder_close_stream(&stream);
        CHECK_EQ_INT(0, test_allocations_count_live());
        // Cut inside its headers.
        CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered((cog_bytes){files[i].ptr, 38}, &sound));
        CHECK_EQ_INT(0, test_allocations_count_live());
    }
}

TEST(a_sounds_samples_are_cores_memory_freed_by_its_release_and_a_streams_by_its_close) {
    SPAWN_SILENT(reads_sounds_through_a_counting_core);
}
