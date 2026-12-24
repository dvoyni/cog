// cog's decoders of sounds, Ogg Opus's, Ogg Vorbis's, MP3's and WAV's, through the public calls, and on the web cog.js's count
// of what it keeps (api.md, decoder; architecture.md, Decoders): each format's rate, channels, exact length and samples, whole and in pieces, and again
// after a rewind; the kinds of WAV; files that do not decode or end short; which call a file without its decoder names;
// and reads by jobs at once, and what they allocate, given back; and on the web, what the browser is handed, keeps,
// refuses and gives. Each test runs in a child that registers the decoders itself. files.h tells what the files hold.

#include "audio/sounds.h"
#include "decoder/files.h"
#include "decoder/reads.h"
#include "gfx/images.h"
#include "test.h"
#if defined(__wasm__)
#include "decoder/web/web.h"
#endif

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__wasm__)
constexpr bool is_web = true;
#else
constexpr bool is_web = false;
#endif

static void check_starts(const char *start, const char *text) {
    if (strncmp(text, start, strlen(start)) != 0) CHECK_EQ_STR(start, text);
}

// ---- Each format's samples

// Checks that channel of sound is the sine of peak from its 0.05 to its 0.95 s, start frames of the file into it, but for
// what a lossy format loses of it.
static void check_sine_within(const cog_decoded_sound *sound, uint32_t channel, uint32_t start, double peak, double loss) {
    constexpr double pi = 3.14159265358979323846;
    const double began = (double)start / sine_rate;
    double worst = 0;
    for (uint32_t i = (uint32_t)((began + 0.05) * sound->sample_rate); i < (began + 0.95) * sound->sample_rate; i++) {
        double expected = peak * sin(2 * pi * 440 * ((double)i / sound->sample_rate - began));
        worst = fmax(worst, fabs(expected - sound->samples[(size_t)i * sound->channels + channel]));
    }
    CHECK_EQ_FLOAT(0, worst, loss);
}

static void check_sine(const cog_decoded_sound *sound, uint32_t channel, uint32_t start, double peak) {
    check_sine_within(sound, channel, start, peak, 0.01);
}

// Has sound's samples taken: on the web from the browser, which kept them, and gives them at its own rate.
static void take_samples(cog_decoded_sound *sound) {
#if defined(__wasm__)
    const double seconds = (double)sound->frame_count / sound->sample_rate;
    CHECK(sound->browser_sound != 0);
    CHECK(!sound->samples);
    CHECK(cog_decoder_take_samples(sound));
    CHECK_EQ_UINT(48000, sound->sample_rate);
    CHECK_EQ_FLOAT(seconds * 48000, sound->frame_count, 1);
#else
    CHECK(sound->samples);
    CHECK(cog_decoder_take_samples(sound));
#endif
    CHECK(sound->samples);
    CHECK(!sound->browser_sound && !sound->state);
}

// Reads file whole, which tells channels, sample_rate and frames, whatever the browser gives, and takes its samples.
static void read_whole_at(cog_bytes file, uint32_t channels, uint32_t sample_rate, uint32_t frames,
                          cog_decoded_sound *sound) {
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, sound));
    CHECK_EQ_UINT(channels, sound->channels);
    CHECK_EQ_UINT(sample_rate, sound->sample_rate);
    CHECK_EQ_UINT(frames, sound->frame_count);
    if (frames) take_samples(sound);
    CHECK_EQ_UINT(channels, sound->channels);
    CHECK(sound->samples);
}

static void read_whole(cog_bytes file, uint32_t channels, uint32_t frames, cog_decoded_sound *sound) {
    read_whole_at(file, channels, sine_rate, frames, sound);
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

// Sets the checksum of the Ogg page of size bytes, a CRC of 0x04c11db7 over it with none.
static void put_checksum(uint8_t *page, size_t size) {
    memset(page + 22, 0, 4);
    uint32_t checksum = 0;
    for (size_t i = 0; i < size; i++) {
        checksum ^= (uint32_t)page[i] << 24;
        for (int bit = 0; bit < 8; bit++) checksum = checksum << 1 ^ (checksum >> 31 ? 0x04c11db7 : 0);
    }
    for (int i = 0; i < 4; i++) page[22 + i] = (uint8_t)(checksum >> 8 * i);
}

// An Ogg Opus's clicks, each on the frame the original has it, which tells the start is cut where its header says.
static void check_clicks(const float *samples) {
    for (uint32_t click = 2500; click < clicks_frames; click += 5000) {
        uint32_t loudest = click - 1000;
        for (uint32_t i = click - 1000; i < click + 1000; i++)
            if (fabsf(samples[2 * i]) > fabsf(samples[2 * loudest])) loudest = i;
        CHECK_EQ_UINT(click, loudest);
    }
}

TEST_CHILD(reads_opus) {
    compose_core();
    cog_decoder_register_opus();
    cog_decoded_sound sound = {};
    read_whole_at(COG_BYTES(sine_opus), 2, 48000, 48000, &sound);
    // FFmpeg's decode is 0.0194 off it.
    check_sine_within(&sound, 0, 0, ogg_peak, 0.02);
    check_sine_within(&sound, 1, 0, ogg_peak, 0.02);
    cog_decoder_release_sound(&sound);
    read_whole_at(COG_BYTES(clicks_opus), 2, 48000, clicks_frames, &sound);
    CHECK_EQ_UINT(clicks_frames, sound.frame_count);
    check_clicks(sound.samples);
    cog_decoder_release_sound(&sound);
    // Speech's half of the codec, in mono: 440 waves a second, but for its first and last 50 ms.
    read_whole_at(COG_BYTES(voice_opus), 1, 48000, voice_frames, &sound);
    int waves = 0;
    float peak = 0;
    for (uint32_t i = 2400; i < voice_frames - 2400; i++) {
        waves += sound.samples[i - 1] < 0 && sound.samples[i] >= 0;
        peak = fmaxf(peak, fabsf(sound.samples[i]));
    }
    CHECK_EQ_FLOAT(440 * 0.4, waves, 1);
    CHECK_EQ_FLOAT(0.25, peak, 0.05);
    cog_decoder_release_sound(&sound);
}

TEST(an_ogg_opus_reads_whole_at_48_khz_as_its_samples_from_its_first_to_its_last) {
    SPAWN_SILENT(reads_opus);
}

// Copies clicks.opus to out, its header telling a gain in 1/256 dB.
static cog_bytes change_gain(uint8_t out[sizeof clicks_opus], int16_t gain) {
    memcpy(out, clicks_opus, sizeof clicks_opus);
    out[44] = (uint8_t)gain;
    out[45] = (uint8_t)(gain >> 8);
    put_checksum(out, 47);
    return (cog_bytes){out, sizeof clicks_opus};
}

// Reads all of a stream of file, of so many frames, into out.
static void stream_to_end(cog_bytes file, float *out, uint32_t frames) {
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(frames, stream.frame_count);
    // Read twice, since going back starts it anew.
    for (int round = 0; round < 2; round++) {
        uint32_t at = 0, more;
        do {
            // Once it has given them all, it gives none.
            float past[2];
            const bool is_whole = at == frames;
            CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, is_whole ? past : out + at * stream.channels,
                                                                      is_whole ? 1 : frames - at, &more));
            at += more;
            CHECK(at <= frames);
        } while (more);
        CHECK_EQ_UINT(frames, at);
        CHECK(cog_decoder_rewind_stream(&stream));
    }
    cog_decoder_close_stream(&stream);
}

TEST_CHILD(reads_opus_gains) {
    compose_core();
    cog_decoder_register_opus();
    static uint8_t changed[sizeof clicks_opus];
    static float plain[2 * clicks_frames], gained[2 * clicks_frames];
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_opus), 2, 48000, clicks_frames, &whole);
    stream_to_end(COG_BYTES(clicks_opus), plain, clicks_frames);
    // 12 dB up, past 1 at the clicks, and 6 down.
    static const int16_t gains[] = {12 * 256, -6 * 256};
    for (int i = 0; i < 2; i++) {
        const cog_bytes file = change_gain(changed, gains[i]);
        const double factor = pow(10, gains[i] / 256.0 / 20);
        stream_to_end(file, gained, clicks_frames);
        for (uint32_t at = 0; at < 2 * clicks_frames; at++) CHECK_EQ_FLOAT(factor * plain[at], gained[at], 2e-4);
        cog_decoded_sound sound = {};
        read_whole_at(file, 2, 48000, clicks_frames, &sound);
        for (uint32_t at = 0; at < 2 * clicks_frames; at++)
            CHECK_EQ_FLOAT(factor * whole.samples[at], sound.samples[at], 2e-4);
        cog_decoder_release_sound(&sound);
    }
    cog_decoder_release_sound(&whole);
}

TEST(an_ogg_opus_has_its_headers_gain_once_whole_and_streamed_and_after_a_rewind) {
    SPAWN_SILENT(reads_opus_gains);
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
#if !defined(__wasm__)
    CHECK(memcmp(untagged.samples + mp3_delay, tagged.samples, sine_frames * sizeof(float)) == 0);
#endif
    cog_decoder_release_sound(&untagged);
    cog_decoder_release_sound(&tagged);
}

TEST(an_mp3_reads_whole_as_its_samples_trimmed_at_both_ends_where_a_tag_tells_them) {
    SPAWN_SILENT(reads_mp3);
}

// ---- The kinds of WAV: 0, a half, -1 and a quarter in each

// ---- The kinds of WAV, whole and streamed

static void check_4_samples(const float expected[4], const float samples[4], double error) {
    CHECK(samples);
    for (int i = 0; i < 4; i++) CHECK_EQ_FLOAT(expected[i], samples[i], error);
}

// How far a browser's samples may be from cog's: it may count a kind's largest number as 1, where cog counts the one
// after it.
constexpr double web_error_16 = 1.0 / 32767, web_error_8 = 1.0 / 127;
// Of a kind not every browser reads: one may refuse it, or misread it, as Chromium does a RIFX.
constexpr double web_unread = -1;

static void check_samples(cog_bytes file, const float expected[4], double web_error) {
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(1, stream.channels);
    CHECK_EQ_UINT(wav_rate, stream.sample_rate);
    CHECK_EQ_UINT(4, stream.frame_count);
    float out[4];
    uint32_t frames;
    CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, 4, &frames));
    CHECK_EQ_UINT(4, frames);
    check_4_samples(expected, out, 0);
    cog_decoder_close_stream(&stream);

    cog_decoded_sound sound = {};
#if defined(__wasm__)
    if (web_error == web_unread && read_sound_until_answered(file, &sound) == COG_DECODER_BROKEN) {
        check_starts("the WAV does not decode: ", sound.why);
        return;
    }
    cog_decoder_release_sound(&sound);
#endif
    read_whole_at(file, 1, wav_rate, 4, &sound);
    if (!is_web || web_error != web_unread) check_4_samples(expected, sound.samples, is_web ? web_error : 0);
    cog_decoder_release_sound(&sound);
}

static void check_quarters(cog_bytes file, double web_error) {
    check_samples(file, (float[]){0, 0.5f, -1, 0.25f}, web_error);
}

TEST_CHILD(reads_wavs) {
    compose_core();
    cog_decoder_register_wav();
    file_writer writer;
    for (int bits = 16; bits <= 32; bits += 8) check_quarters(write_riff(&writer, "RIFF", false, bits), web_error_16);
    check_quarters(write_riff(&writer, "RIFX", true, 16), web_unread);
    check_quarters(write_rf64(&writer), web_unread);
    check_quarters(write_wave64(&writer), web_unread);
    check_quarters(write_aiff(&writer, false), web_unread);
    check_quarters(write_aiff(&writer, true), web_unread);

    // 64-bit floats; 8 bits, unsigned; and G.711's A-law and µ-law, whose values are of 16 bits.
    check_quarters(write_encoded(&writer, 3, 64, (double[]){0, 0.5, -1, 0.25}, 32), web_unread);
    check_samples(write_encoded(&writer, 1, 8, (uint8_t[]){0, 255, 128, 192}, 4), (float[]){-1, 127 / 128.0f, 0, 0.5f},
                  web_error_8);
    check_samples(write_encoded(&writer, 6, 8, (uint8_t[]){0xd5, 0x55, 0xaa, 0x2a}, 4),
                  (float[]){8 / 32768.0f, -8 / 32768.0f, 32256 / 32768.0f, -32256 / 32768.0f}, web_unread);
    check_samples(write_encoded(&writer, 7, 8, (uint8_t[]){0xff, 0x80, 0x00, 0xff}, 4),
                  (float[]){0, 32124 / 32768.0f, -32124 / 32768.0f, 0}, web_unread);

    // 32-bit floats, in stereo, come back as they are.
    float samples[200];
    for (uint32_t i = 0; i < 200; i++) samples[i] = waveform_at(i);
    cog_decoded_sound sound = {};
    read_whole_at(wav_at(samples, 100, 2, wav_rate), 2, wav_rate, 100, &sound);
    CHECK(memcmp(samples, sound.samples, sizeof samples) == 0);
    cog_decoder_release_sound(&sound);

    // One of no samples is a sound of no frames, which the browser is not asked for.
    read_whole_at(wav_at(samples, 0, 2, wav_rate), 2, wav_rate, 0, &sound);
    CHECK(cog_decoder_take_samples(&sound));
    CHECK_EQ_UINT(0, sound.browser_sound);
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
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(whole.channels, stream.channels);
    CHECK_EQ_UINT(whole.sample_rate, stream.sample_rate);
    CHECK_EQ_UINT(whole.frame_count, stream.frame_count);
#if defined(__wasm__)
    // The browser's samples are at its own rate, so the stream's frames are checked against its first round's.
    whole.samples = core_api->alloc(whole.frame_count * whole.channels * sizeof(float));
    for (uint64_t at = 0; at < whole.frame_count;) {
        uint32_t frames;
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, whole.samples + at * whole.channels,
                                                                  (uint32_t)(whole.frame_count - at), &frames));
        CHECK(frames);
        at += frames;
    }
    CHECK(cog_decoder_rewind_stream(&stream));
#endif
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
    check_stream(COG_BYTES(sine_opus));
    check_stream(COG_BYTES(voice_opus));
    check_stream(COG_BYTES(sine_ogg));
    check_stream(COG_BYTES(sine_mp3));
    check_stream(tag_mp3());
    check_stream(make_long_wav());
}

TEST(a_stream_gives_the_whole_reads_frames_piece_by_piece_and_again_after_a_rewind) {
    SPAWN_SILENT(streams_each_format);
}

// Writes the Ogg file again with its headers in pages of at most segments_a_page segments, so that they go on from one
// page to the next, as a large comment's do, which stb_vorbis refuses. Its sound's pages stay as they are, since where
// each packet ends only a decoder knows, unless splits_sound: then the last part of one alone tells an end.
static void split_pages(cog_bytes file, uint32_t segments_a_page, bool splits_sound, cog_bytes *out) {
    static uint8_t split[4 * sizeof clicks_ogg];
    const uint8_t *bytes = file.ptr;
    size_t size = 0;
    for (size_t page = 0; page < file.size;) {
        const uint32_t count = bytes[page + 26];
        const uint8_t *table = bytes + page + 27, *body = table + count;
        // Where a page of headers ends is 0.
        const uint32_t most = !splits_sound && memcmp(bytes + page + 6, (uint8_t[8]){}, 8) ? count : segments_a_page;
        for (uint32_t at = 0; at < count;) {
            const uint32_t some = count - at < most ? count - at : most;
            uint8_t *written = split + size;
            uint32_t body_size = 0;
            bool ends_packet = false;
            for (uint32_t i = 0; i < some; i++) {
                body_size += table[at + i];
                ends_packet |= table[at + i] < 255;
            }
            CHECK(size + 27 + some + body_size <= sizeof split);
            memcpy(written, bytes + page, 27);
            // It goes on from the page before, or begins the sound.
            written[5] = (uint8_t)((at && table[at - 1] == 255 ? 1 : 0) | (at ? 0 : bytes[page + 5] & 2));
            if (at + some == count) written[5] |= bytes[page + 5] & 4;
            if (!ends_packet || (splits_sound && at + some < count)) memset(written + 6, 0xff, 8);
            written[26] = (uint8_t)some;
            memcpy(written + 27, table + at, some);
            memcpy(written + 27 + some, body, body_size);
            put_checksum(written, 27 + some + body_size);
            size += 27 + some + body_size;
            body += body_size;
            at += some;
        }
        page = (size_t)(body - bytes);
    }
    *out = (cog_bytes){split, size};
}

// Checks that a stream of file gives whole's samples and then ends.
static void check_whole_stream(cog_bytes file, const cog_decoded_sound *whole) {
    static float out[2 * clicks_frames];
    stream_to_end(file, out, clicks_frames);
    for (uint32_t i = 0; i < 2 * clicks_frames; i++) CHECK_EQ_FLOAT(whole->samples[i], out[i], 1e-6);
}

TEST_CHILD(streams_vorbis_as_whole) {
    compose_core();
    cog_decoder_register_vorbis();
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_ogg), 2, 48000, clicks_frames, &whole);
    check_whole_stream(COG_BYTES(clicks_ogg), &whole);
    cog_decoder_release_sound(&whole);
}

TEST(an_ogg_vorbis_of_long_and_short_blocks_streams_exactly_its_whole_reads_frames) {
    SPAWN_SILENT(streams_vorbis_as_whole);
}

TEST_CHILD(streams_mp3_as_whole) {
    compose_core();
    cog_decoder_register_mp3();
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_mp3), 2, 48000, clicks_frames, &whole);
    check_whole_stream(COG_BYTES(clicks_mp3), &whole);
    cog_decoder_release_sound(&whole);
}

TEST(an_mp3_of_a_variable_bitrate_with_a_tag_streams_exactly_its_whole_reads_frames) {
    SPAWN_SILENT(streams_mp3_as_whole);
}

// How far samples are from the sine at most.
static double find_worst(const float *samples) {
    constexpr double pi = 3.14159265358979323846;
    double worst = 0;
    // Past where it begins, which is no sine yet.
    for (uint32_t i = 2000; i < sine_frames - 2000; i++)
        worst = fmax(worst, fabs(mp3_peak * sin(2 * pi * 440 * i / sine_rate) - samples[i]));
    return worst;
}

TEST_CHILD(streams_mp3_with_and_without_a_tag) {
    compose_core();
    cog_decoder_register_mp3();
    static float untagged[mp3_frames], tagged[sine_frames];
    stream_to_end(COG_BYTES(sine_mp3), untagged, mp3_frames);
    stream_to_end(tag_mp3(), tagged, sine_frames);
    // One frame early or late the sine is further off.
    const double worst = find_worst(untagged + mp3_delay);
    CHECK(worst < 0.01);
    CHECK(worst < find_worst(untagged + mp3_delay - 1));
    CHECK(worst < find_worst(untagged + mp3_delay + 1));
    for (uint32_t i = 0; i < sine_frames; i++) CHECK_EQ_FLOAT(untagged[mp3_delay + i], tagged[i], 1e-6);
}

TEST(an_mp3_streams_all_its_frames_padding_included_and_with_a_tag_those_between_what_it_trims_at_each_end) {
    SPAWN_SILENT(streams_mp3_with_and_without_a_tag);
}

// clicks.mp3 without the first 2 of its sound's 15 frames of 1152, as one cut from a longer sound: the next 3 are missing
// bits of those before, and no tag trims it.
static cog_bytes begin_mp3_midway(void) {
    constexpr size_t second = 1392;
    return (cog_bytes){clicks_mp3 + second, sizeof clicks_mp3 - second};
}
constexpr uint32_t begun_frames = (15 - 2 - 3) * 1152;

TEST_CHILD(streams_mp3_begun_midway) {
    compose_core();
    cog_decoder_register_mp3();
    static float whole[2 * clicks_frames], begun[2 * begun_frames];
    stream_to_end(COG_BYTES(clicks_mp3), whole, clicks_frames);
    stream_to_end(begin_mp3_midway(), begun, begun_frames);
    // Past its first frame, which overlaps with the one before. Firefox's samples are of 16 bits, and round either way.
    constexpr uint32_t skipped = (2 + 3) * 1152 - mp3_delay;
    for (uint32_t i = 2 * 1152; i < 2 * (clicks_frames - skipped); i++)
        CHECK_EQ_FLOAT(whole[2 * skipped + i], begun[i], 1e-4);
}

TEST(an_mp3_begun_midway_streams_from_its_first_frame_whose_bits_are_all_there) {
    SPAWN_SILENT(streams_mp3_begun_midway);
}

TEST_CHILD(streams_opus_as_whole) {
    compose_core();
    cog_decoder_register_opus();
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_opus), 2, 48000, clicks_frames, &whole);
    check_whole_stream(COG_BYTES(clicks_opus), &whole);
    // The same split so that its packets go on from page to page.
    cog_bytes split;
    split_pages(COG_BYTES(clicks_opus), 1, true, &split);
    check_whole_stream(split, &whole);
    cog_decoder_release_sound(&whole);
}

TEST(an_ogg_opus_streams_exactly_its_whole_reads_frames) {
    SPAWN_SILENT(streams_opus_as_whole);
}

// Has each page of the sound of an Ogg file of size bytes tell an end 5000 frames later, as those of a part of a longer
// sound do.
static void put_later(uint8_t *cut, size_t file_size) {
    for (size_t page = 0; page < file_size;) {
        size_t size = 27u + cut[page + 26];
        for (int i = 0; i < cut[page + 26]; i++) size += cut[page + 27 + i];
        const uint32_t end = cut[page + 6] | (uint32_t)cut[page + 7] << 8;
        if (end) {
            cut[page + 6] = (uint8_t)(end + 5000);
            cut[page + 7] = (uint8_t)((end + 5000) >> 8);
            put_checksum(cut + page, size);
        }
        page += size;
    }
}

TEST_CHILD(reads_a_cut_from_a_longer_opus) {
    compose_core();
    cog_decoder_register_opus();
    static uint8_t cut[sizeof clicks_opus];
    memcpy(cut, clicks_opus, sizeof cut);
    put_later(cut, sizeof cut);
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_opus), 2, 48000, clicks_frames, &whole);
    check_whole_stream(COG_BYTES(cut), &whole);
    cog_decoder_release_sound(&whole);
    read_whole_at(COG_BYTES(cut), 2, 48000, clicks_frames, &whole);
    check_clicks(whole.samples);
    cog_decoder_release_sound(&whole);
}

TEST(an_ogg_opus_cut_from_a_longer_sound_has_exactly_its_own_frames) {
    SPAWN_SILENT(reads_a_cut_from_a_longer_opus);
}

// An Ogg Opus whose sound begins with a packet of no bytes, in a page of its own, streams as without it.
TEST_CHILD(streams_an_empty_opus_packet) {
    compose_core();
    cog_decoder_register_opus();
    static uint8_t file[sizeof clicks_opus + 28];
    memcpy(file, clicks_opus, opus_first_page);
    uint8_t *page = file + opus_first_page;
    memcpy(page, clicks_opus + opus_first_page, 27);
    memset(page + 6, 0, 8);
    page[26] = 1; // of one segment, of 0 bytes
    put_checksum(page, 28);
    memcpy(page + 28, clicks_opus + opus_first_page, sizeof clicks_opus - opus_first_page);
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_opus), 2, 48000, clicks_frames, &whole);
    check_whole_stream(COG_BYTES(file), &whole);
    cog_decoder_release_sound(&whole);
}

TEST(an_ogg_opus_packet_of_no_bytes_holds_no_sound) {
    SPAWN_SILENT(streams_an_empty_opus_packet);
}

TEST_CHILD(streams_a_cut_from_a_longer_vorbis) {
    compose_core();
    cog_decoder_register_vorbis();
    static uint8_t cut[sizeof clicks_ogg];
    memcpy(cut, clicks_ogg, sizeof cut);
    put_later(cut, sizeof cut);
    static float out[2 * clicks_frames];
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(COG_BYTES(cut), &stream));
    CHECK_EQ_UINT(clicks_frames + 5000, stream.frame_count);
    for (int round = 0; round < 2; round++) {
        uint32_t at = 0, frames;
        do {
            CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, clicks_frames, &frames));
            at += frames;
        } while (frames);
        // More than its samples, where the browser gives its last packet whole.
        CHECK(at >= clicks_frames && at < clicks_frames + 2048);
        CHECK(cog_decoder_rewind_stream(&stream));
    }
    cog_decoder_close_stream(&stream);
}

TEST(an_ogg_vorbis_of_fewer_frames_than_its_header_tells_ends_after_them_and_streams_again_after_a_rewind) {
    SPAWN_SILENT(streams_a_cut_from_a_longer_vorbis);
}

// ---- Files that do not decode, or not whole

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
    check_broken((cog_bytes){sine_opus, 100}, "the Ogg Opus does not decode");
    check_broken((cog_bytes){sine_opus, 121}, "the Ogg Opus does not decode");
    static uint8_t changed[sizeof sine_opus];
    // A first header of 10 bytes, with the next page right after it, and one of a version to come.
    memcpy(changed, sine_opus, 38);
    changed[27] = 10;
    memcpy(changed + 38, sine_opus + 47, sizeof sine_opus - 47);
    check_broken((cog_bytes){changed, sizeof changed - 9}, "the Ogg Opus does not decode");
    memcpy(changed, sine_opus, sizeof changed);
    changed[28 + 8] = 16;
    check_broken(COG_BYTES(changed), "the Ogg Opus does not decode");
    changed[28 + 8] = 1;
    changed[28 + 18] = 1;
    check_broken(COG_BYTES(changed), "the Ogg Opus maps its channels by family 1: cog plays family 0 alone");
    changed[28 + 9] = 6;
    check_broken(COG_BYTES(changed), "it has 6 channels: a sound has 1 or 2");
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
    // The browser's keeps the length told until its samples are taken.
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(file, &sound));
    CHECK(cog_decoder_take_samples(&sound));
    const double seconds = (double)sound.frame_count / sound.sample_rate;
    CHECK(seconds > 0.3 && seconds < 0.7);
    cog_decoder_release_sound(&sound);

    // A tag damaged to tell terabytes is not believed before the frames come.
    static uint8_t damaged[208 + sizeof sine_mp3];
    memcpy(damaged, tag_mp3().ptr, sizeof damaged);
    damaged[4 + 17 + 8] = 0x80;
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(COG_BYTES(damaged), &sound));
    CHECK(cog_decoder_take_samples(&sound));
#if defined(__wasm__)
    CHECK(sound.frame_count < 2 * sound.sample_rate);
#else
    CHECK_EQ_UINT(mp3_frames - mp3_delay, sound.frame_count);
#endif
    cog_decoder_release_sound(&sound);
}

TEST(a_sound_cut_short_or_of_a_damaged_length_reads_as_the_frames_that_are_there) {
    SPAWN_SILENT(reads_cut_sounds);
}

// Checks that a stream of file, in stereo, gives whole's first frames alone, then breaks telling why.
static void check_torn_stream(cog_bytes file, const float *whole, uint32_t whole_frames, const char *why) {
    static float piece[2 * 1000];
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    CHECK_EQ_UINT(2, stream.channels);
    uint32_t at = 0;
    for (cog_decoder_answer answer = COG_DECODER_DONE; answer == COG_DECODER_DONE;) {
        uint32_t frames;
        answer = read_stream_until_answered(&stream, piece, 1000, &frames);
        CHECK(answer == COG_DECODER_BROKEN || (answer == COG_DECODER_DONE && frames > 0));
        CHECK(at + frames <= whole_frames);
        CHECK(memcmp(whole + (size_t)at * 2, piece, (size_t)frames * 2 * sizeof(float)) == 0);
        at += frames;
    }
    CHECK_EQ_UINT(whole_frames, at);
    check_starts(why, stream.why);
    cog_decoder_close_stream(&stream);
}

TEST_CHILD(streams_torn_opus) {
    compose_counting_core();
    cog_decoder_register_opus();
    static float whole[2 * clicks_frames];
    stream_to_end(COG_BYTES(clicks_opus), whole, clicks_frames);
    static uint8_t torn[sizeof clicks_opus];
    // A page before its last one is none any more, or tells that it goes on with a packet the one before did not leave
    // off: the last still tells the length.
    for (int i = 0; i < 2; i++) {
        memcpy(torn, clicks_opus, sizeof torn);
        if (i) torn[opus_third_page + 5] |= 1;
        else torn[opus_third_page] = 'X';
        check_torn_stream(COG_BYTES(torn), whole, opus_third_page_frame, "the Ogg Opus does not decode: ");
    }
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(an_ogg_opus_torn_midway_gives_the_frames_before_and_the_reason) {
    SPAWN_SILENT(streams_torn_opus);
}

#if !defined(__wasm__)
// However a file is cut or damaged, a read of it ends, and leaves nothing: cut at each of its bytes, and each of them
// changed in turn, those of the headers and of the first page's table, and some of the rest.
static void read_damaged(cog_bytes file) {
    static float out[2 * 4096];
    cog_sound_stream stream = {};
    if (cog_decoder_open_sound(file, &stream) != COG_DECODER_DONE) return;
    uint32_t frames;
    uint64_t at = 0;
    while (cog_decoder_read_stream(&stream, out, 4096, &frames) == COG_DECODER_DONE && frames) {
        at += frames;
        // No packet holds more than 120 ms, and each has a byte of the file's at least.
        CHECK(at <= (uint64_t)file.size * 5760);
    }
    cog_decoder_close_stream(&stream);
}

TEST_CHILD(reads_damaged_opus) {
    compose_counting_core();
    cog_decoder_register_opus();
    const cog_bytes files[] = {COG_BYTES(voice_opus), COG_BYTES(clicks_opus)};
    static const size_t steps[] = {7, 97};
    for (int i = 0; i < 2; i++) {
        for (size_t at = 1; at < files[i].size; at += at < 170 ? 1 : steps[i]) {
            uint8_t *copy = malloc(files[i].size);
            CHECK(copy);
            memcpy(copy, files[i].ptr, files[i].size);
            for (int change = 0; change < 3; change++) {
                const uint8_t was = ((const uint8_t *)files[i].ptr)[at];
                copy[at] = change == 0 ? 0 : change == 1 ? 0xff : was ^ 0x15;
                if (copy[at] == was) continue;
                read_damaged((cog_bytes){copy, files[i].size});
            }
            free(copy);
            copy = malloc(at);
            CHECK(copy);
            memcpy(copy, files[i].ptr, at);
            read_damaged((cog_bytes){copy, at});
            free(copy);
        }
    }
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(an_ogg_opus_cut_or_damaged_anywhere_is_read_or_refused_and_leaves_nothing) {
    SPAWN_SILENT(reads_damaged_opus);
}
#endif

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

static const char opus_missing[] = "no registered decoder takes an Ogg Opus: call cog_decoder_register_opus";
static const char vorbis_missing[] = "no registered decoder takes an Ogg Vorbis: call cog_decoder_register_vorbis";
static const char mp3_missing[] = "no registered decoder takes an MP3: call cog_decoder_register_mp3";
static const char wav_missing[] = "no registered decoder takes a WAV: call cog_decoder_register_wav";
static const char none_takes[] = "no registered decoder takes the file";

TEST_CHILD(reads_with_no_sound_decoder) {
    compose_core();
    file_writer writer;
    check_not_mine(COG_BYTES(sine_opus), opus_missing);
    check_not_mine(COG_BYTES(sine_ogg), vorbis_missing);
    check_not_mine(COG_BYTES(sine_mp3), mp3_missing);
    check_not_mine((cog_bytes){"ID3", 3}, mp3_missing);
    check_not_mine(make_long_wav(), wav_missing);
    check_not_mine(write_wave64(&writer), wav_missing);
    check_not_mine(write_aiff(&writer, true), wav_missing);
}

// Each of the two in an Ogg takes its own alone, told by the first page.
TEST_CHILD(reads_with_opus_alone) {
    compose_core();
    cog_decoder_register_opus();
    check_not_mine(COG_BYTES(sine_ogg), vorbis_missing);
}

TEST_CHILD(reads_with_vorbis_alone) {
    compose_core();
    cog_decoder_register_vorbis();
    check_not_mine(COG_BYTES(sine_opus), opus_missing);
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
    SPAWN_SILENT(reads_with_opus_alone);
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
    static const char container[] = "no registered decoder takes a WebM or an MP4: cog's take Opus in an Ogg file";
    check_not_mine((cog_bytes){"\x1a\x45\xdf\xa3\x9f", 5}, container);
    check_not_mine((cog_bytes){"\0\0\0\x1c" "ftypisom", 12}, container);
    // Opus in a WebM or an MP4, an Ogg of another sound, an MP3 behind other bytes, an AAC, whose layer is 0, and a WebP.
    static uint8_t other[sizeof sine_ogg];
    memcpy(other, sine_ogg, sizeof other);
    memcpy(other + 28, "\x80theora", 7);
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

constexpr uint32_t read_count = 24, format_count = 4;

typedef struct job_reads {
    cog_bytes files[format_count];
    cog_decoded_sound sounds[read_count];
    cog_decoder_answer answers[read_count];
} job_reads;

static bool read_item(void *payload, uint32_t index) {
    job_reads *reads = payload;
    reads->answers[index] = cog_decoder_read_sound(reads->files[index % format_count], &reads->sounds[index]);
    return true;
}

static void check_job_reads(void) {
    static job_reads reads;
    reads.files[0] = COG_BYTES(sine_ogg);
    reads.files[1] = COG_BYTES(sine_mp3);
    reads.files[2] = make_long_wav();
    reads.files[3] = COG_BYTES(sine_opus);
    cog_decoded_sound alone[format_count] = {};
    for (uint32_t i = 0; i < format_count; i++) {
        CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(reads.files[i], &alone[i]));
        CHECK(cog_decoder_take_samples(&alone[i]));
    }
    // Waited on, since no read of cog's is left working here: workers read several at once, and the web one by one.
    core_api->job_wait(core_api->job_run(read_item, &reads, read_count, COG_JOB_HIGH));
    for (uint32_t i = 0; i < read_count; i++) {
        cog_decoded_sound *sound = &reads.sounds[i];
        CHECK_EQ_INT(COG_DECODER_DONE, reads.answers[i]);
        CHECK(cog_decoder_take_samples(sound));
        const cog_decoded_sound *expected = &alone[i % format_count];
        CHECK_EQ_UINT(expected->frame_count, sound->frame_count);
        CHECK(memcmp(expected->samples, sound->samples,
                     sound->frame_count * sound->channels * sizeof(float)) == 0);
        cog_decoder_release_sound(sound);
    }
    for (uint32_t i = 0; i < format_count; i++) cog_decoder_release_sound(&alone[i]);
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
    const cog_bytes files[] = {COG_BYTES(sine_ogg), COG_BYTES(sine_mp3), make_long_wav(), COG_BYTES(sine_opus)};
    for (int i = 0; i < 4; i++) {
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

// ---- On the web, the browser reads a whole sound, and a stream but a WAV's

#if defined(__wasm__)
// An MP3 whose first frame, damaged, tells stereo, and the ones after it mono: the stream is broken rather than read at
// another number of channels.
TEST_CHILD(streams_other_channels) {
    compose_core();
    cog_decoder_register_mp3();
    static uint8_t changed[sizeof sine_mp3];
    memcpy(changed, sine_mp3, sizeof changed);
    changed[3] &= 0x3f;
    changed[4] = 0xff;
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(COG_BYTES(changed), &stream));
    CHECK_EQ_UINT(2, stream.channels);
    float out[64];
    uint32_t frames;
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_stream_until_answered(&stream, out, 32, &frames));
    CHECK_EQ_UINT(0, frames);
    CHECK_EQ_STR("the MP3 does not decode: its samples are not as its header tells", stream.why);
    cog_decoder_close_stream(&stream);
}

TEST(on_the_web_a_stream_whose_samples_have_other_channels_than_its_header_told_is_broken) {
    SPAWN_SILENT(streams_other_channels);
}

// Counts the files decodeAudioData is handed, in handedFiles, and refuses them where refusesFiles is set.
static void watch_the_browser(void) {
    test_web_run_script("window.handedFiles = 0;"
                        "window.refusesFiles = false;"
                        "const decode = BaseAudioContext.prototype.decodeAudioData;"
                        "BaseAudioContext.prototype.decodeAudioData = function (file) {"
                        "  handedFiles++;"
                        "  if (refusesFiles) return Promise.reject(new DOMException('refused by the test', 'EncodingError'));"
                        "  return decode.call(this, file);"
                        "};");
}

static int count_handed_files(void) {
    return test_web_run_script("return handedFiles;");
}

TEST_CHILD(hears_while_the_browser_works) {
    compose_counting_core();
    cog_decoder_register_builtins();
    watch_the_browser();
    // The file is copied at the first call, and the browser answers only once the program gives control back.
    static uint8_t file[sizeof sine_ogg];
    memcpy(file, sine_ogg, sizeof file);
    cog_decoded_sound sound = {};
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_sound(COG_BYTES(file), &sound));
        CHECK(!cog_decoder_take_samples(&sound));
        CHECK_EQ_STR("there is no sound to take samples from", sound.why);
    }
    CHECK_EQ_INT(COG_DECODER_DONE, read_sound_until_answered(COG_BYTES(file), &sound));
    CHECK_EQ_INT(1, count_handed_files());
    CHECK(sound.browser_sound && !sound.samples);
    CHECK_EQ_UINT(sine_frames, sound.frame_count);
    cog_decoder_release_sound(&sound);
    CHECK(!sound.browser_sound && !sound.state && !sound.frame_count);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    CHECK_EQ_INT(0, test_allocations_count_live());

    // Given up while the browser works, and another read after it.
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_sound(COG_BYTES(file), &sound));
    cog_decoder_release_sound(&sound);
    CHECK(!sound.browser_sound && !sound.state);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    CHECK_EQ_INT(0, test_allocations_count_live());
    read_whole(COG_BYTES(file), 2, sine_frames, &sound);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    cog_decoder_release_sound(&sound);
}

TEST(on_the_web_a_whole_sound_is_working_until_the_browser_answers_and_may_be_given_up) {
    SPAWN_SILENT(hears_while_the_browser_works);
}

TEST_CHILD(reads_refused_sounds) {
    compose_counting_core();
    cog_decoder_register_builtins();
    watch_the_browser();
    // Of too many channels, or broken in its header: the browser is not asked.
    cog_decoded_sound sound = {};
    const float samples[6] = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_sound(wav_of(samples, 1, 6), &sound));
    CHECK_EQ_STR("it has 6 channels: a sound has 1 or 2", sound.why);
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_sound((cog_bytes){sine_ogg, 1000}, &sound));
    CHECK_EQ_INT(0, count_handed_files());

    test_web_run_script("refusesFiles = true;");
    const cog_bytes files[] = {COG_BYTES(sine_ogg), COG_BYTES(sine_mp3), wav_of(samples, 1, 2)};
    static const char *const names[] = {"the Ogg Vorbis", "the MP3", "the WAV"};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_DECODER_BROKEN, read_sound_until_answered(files[i], &sound));
        CHECK_EQ_INT(i + 1, count_handed_files());
        check_starts(names[i], sound.why);
        CHECK(strstr(sound.why, " does not decode: "));
        CHECK(strstr(sound.why, "refused by the test"));
        CHECK(!sound.browser_sound && !sound.state && !sound.samples && !sound.frame_count);
        CHECK_EQ_INT(0, test_allocations_count_live());
    }
}

TEST(on_the_web_a_sound_the_browser_refuses_is_broken_with_its_reason_and_one_of_6_channels_is_not_handed_over) {
    SPAWN_SILENT(reads_refused_sounds);
}

// ---- The browser's streams

TEST_CHILD(streams_split_headers) {
    compose_core();
    cog_decoder_register_vorbis();
    cog_decoded_sound whole = {};
    read_whole_at(COG_BYTES(clicks_ogg), 2, 48000, clicks_frames, &whole);
    for (uint32_t segments = 1; segments <= 3; segments += 2) {
        cog_bytes split;
        split_pages(COG_BYTES(clicks_ogg), segments, false, &split);
        check_whole_stream(split, &whole);
    }
    cog_decoder_release_sound(&whole);
}

TEST(on_the_web_an_ogg_vorbis_whose_headers_go_on_from_page_to_page_streams_the_same_frames) {
    SPAWN_SILENT(streams_split_headers);
}

TEST_CHILD(hands_over_no_gain) {
    compose_core();
    cog_decoder_register_opus();
    // Of the OpusHead each is handed: the gain, whose sum stays 0.
    test_web_run_script("window.handedHeads = window.handedGain = 0;"
                        "const hear = (head) => {"
                        "  handedHeads++;"
                        "  handedGain += Math.abs(new DataView(head.buffer, head.byteOffset + 16, 2).getInt16(0, true));"
                        "};"
                        "const { configure } = AudioDecoder.prototype, decode = BaseAudioContext.prototype.decodeAudioData;"
                        "AudioDecoder.prototype.configure = function (config) {"
                        "  hear(config.description);"
                        "  configure.call(this, config);"
                        "};"
                        "BaseAudioContext.prototype.decodeAudioData = function (file) {"
                        "  hear(new Uint8Array(file, 28));"
                        "  return decode.call(this, file);"
                        "};");
    static uint8_t changed[sizeof clicks_opus];
    static float out[2 * clicks_frames];
    const cog_bytes file = change_gain(changed, 12 * 256);
    stream_to_end(file, out, clicks_frames);
    cog_decoded_sound sound = {};
    read_whole_at(file, 2, 48000, clicks_frames, &sound);
    cog_decoder_release_sound(&sound);
    CHECK_EQ_INT(3, test_web_run_script("return handedHeads;"));
    CHECK_EQ_INT(0, test_web_run_script("return handedGain;"));
}

TEST(on_the_web_no_browser_is_told_an_ogg_opuss_gain_which_safari_ignores_and_others_apply) {
    SPAWN_SILENT(hands_over_no_gain);
}

static void open_sine(cog_sound_stream *stream) {
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(COG_BYTES(sine_ogg), stream));
}

TEST_CHILD(streams_while_the_browser_works) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    static float out[2 * sine_frames], again[2 * sine_frames];
    uint32_t frames;
    // Open at once, by its header, and working at the first read, whose frames come once the program gives control back.
    cog_sound_stream stream = {};
    open_sine(&stream);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&stream, out, 100, &frames));
        CHECK_EQ_UINT(0, frames);
        CHECK_EQ_UINT(1, cog_decoder_web_count());
    }
    CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, 100, &frames));
    CHECK_EQ_UINT(100, frames);
    // Back at its start it works again first, and another stream beside it has a decoder of its own.
    CHECK(cog_decoder_rewind_stream(&stream));
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&stream, again, 100, &frames));
    cog_sound_stream second = {};
    open_sine(&second);
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_stream(&second, again, 100, &frames));
    CHECK_EQ_UINT(2, cog_decoder_web_count());
    CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, again, 100, &frames));
    CHECK_EQ_UINT(100, frames);
    CHECK(memcmp(out, again, 100 * 2 * sizeof(float)) == 0);
    // Closed while it works, and with frames read.
    cog_decoder_close_stream(&second);
    CHECK_EQ_UINT(1, cog_decoder_web_count());
    cog_decoder_close_stream(&stream);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(on_the_web_a_vorbis_stream_opens_at_once_works_until_its_first_frames_come_and_lets_its_decoder_go_as_it_closes) {
    SPAWN_SILENT(streams_while_the_browser_works);
}

// The packets are handed over ahead of the reads, half a second or more, and never all of a long sound's. The decoder here
// gives each packet's frames as it is handed over, silent ones, as when a browser does would change how many go.
TEST_CHILD(streams_ahead) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    test_web_run_script("window.handedPackets = 0;"
                        "window.AudioDecoder = class {"
                        "  state = 'unconfigured';"
                        "  decodeQueueSize = 0;"
                        "  constructor({ output }) { this.output = output; }"
                        "  configure(config) { this.state = 'configured'; this.config = config; }"
                        "  decode() {"
                        "    if (!handedPackets++) return;"
                        "    const { sampleRate, numberOfChannels } = this.config;"
                        "    const data = new Float32Array(1024 * numberOfChannels);"
                        "    this.output(new AudioData({ format: 'f32', sampleRate, numberOfFrames: 1024,"
                        "      numberOfChannels, timestamp: 0, data }));"
                        "  }"
                        "  async flush() {}"
                        "  close() { this.state = 'closed'; }"
                        "};");
    static float out[2 * 4096];
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(COG_BYTES(long_ogg), &stream));
    CHECK_EQ_UINT(long_ogg_frames, stream.frame_count);
    uint32_t at = 0, frames;
    do {
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, out, 4096, &frames));
        const uint32_t handed_frames = 1024 * (uint32_t)test_web_run_script("return handedPackets;");
        if (!at) CHECK(handed_frames >= sine_rate / 2);
        CHECK(handed_frames <= at + 2 * sine_rate);
        at += frames;
    } while (frames);
    CHECK_EQ_UINT(long_ogg_frames, at);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(on_the_web_a_vorbis_stream_hands_the_browser_half_a_second_ahead_and_not_a_whole_long_sound) {
    SPAWN_SILENT(streams_ahead);
}

// Puts a class over the browser's AudioDecoder in its place, which does decode with each packet, output with what it
// gives, and flush at the end.
#define REPLACE_AUDIO_DECODER(decode, output, flush)                                                                   \
    test_web_run_script("window.AudioDecoder = class extends window.AudioDecoder {"                                    \
                        "  packets = 0;"                                                                               \
                        "  constructor({ output, error }) {"                                                           \
                        "    super({ output: (audio) => { " output " }, error });"                                     \
                        "    this.error = error;"                                                                      \
                        "  }"                                                                                          \
                        "  decode(packet) { " decode " }"                                                              \
                        "  flush() { " flush " }"                                                                      \
                        "};")

// Reads a stream of the sine on until it is broken, for a reason that begins with why and holds detail, after frames.
static void check_breaking(uint32_t frames, const char *detail) {
    static float out[2 * sine_frames];
    cog_sound_stream stream = {};
    open_sine(&stream);
    cog_decoder_answer answer;
    uint32_t at = 0, more;
    while ((answer = read_stream_until_answered(&stream, out, sine_frames, &more)) == COG_DECODER_DONE) {
        CHECK(more);
        at += more;
    }
    CHECK_EQ_INT(COG_DECODER_BROKEN, answer);
    CHECK_EQ_UINT(frames, at + more);
    check_starts("the Ogg Vorbis does not decode: ", stream.why);
    if (!strstr(stream.why, detail)) CHECK_EQ_STR(detail, stream.why);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST_CHILD(streams_with_no_audio_decoder) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    test_web_run_script("delete window.AudioDecoder;");
    check_breaking(0, "AudioDecoder");
}

TEST_CHILD(streams_through_a_decoder_that_fails) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    // At its tenth packet, the first giving no frames and the others 1024 each.
    REPLACE_AUDIO_DECODER("if (++this.packets < 10) super.decode(packet);"
                          "else if (this.packets === 10) super.flush().then(() => {"
                          "  this.close();"
                          "  this.error(new DOMException('refused by the test', 'EncodingError'));"
                          "});",
                          "output(audio);", "return new Promise(() => {});");
    check_breaking(8 * 1024, "refused by the test");
}

TEST_CHILD(streams_through_a_decoder_that_gives_nothing) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    REPLACE_AUDIO_DECODER("", "output(audio);", "return Promise.resolve();");
    check_breaking(0, "fewer frames than its header tells");
}

TEST_CHILD(streams_through_a_decoder_of_one_channel) {
    compose_counting_core();
    cog_decoder_register_vorbis();
    REPLACE_AUDIO_DECODER("super.decode(packet);",
                          "output(new AudioData({ format: 'f32', sampleRate: 44100, numberOfFrames: 4,"
                          "  numberOfChannels: 1, timestamp: 0, data: new Float32Array(4) }));",
                          "return super.flush();");
    check_breaking(0, "its samples are not as its header tells");
}

// Puts one over the browser's in its place that drops the first trimmed frames of its first output, gives the rest anew in
// pieces of size after it, and as much silence more at the end as it dropped: as Safari does, 529 frames of an MP3.
static void trim_audio_decoder(uint32_t trimmed, uint32_t size) {
    char script[2048];
    snprintf(script, sizeof script,
             "window.AudioDecoder = class extends window.AudioDecoder {"
             "  constructor({ output, error }) {"
             "    super({ output: (audio) => this.take(audio), error });"
             "    this.give = output;"
             "    this.held = null;"
             "  }"
             "  take(audio) {"
             "    const { numberOfFrames, numberOfChannels, sampleRate } = audio;"
             "    const samples = new Float32Array(numberOfFrames * numberOfChannels);"
             "    audio.copyTo(samples, { planeIndex: 0, format: 'f32' });"
             "    audio.close();"
             "    if (this.held) this.held.push(...samples);"
             "    else {"
             "      this.format = { format: 'f32', numberOfChannels, sampleRate, timestamp: 0 };"
             "      this.held = [];"
             "      this.put(samples.slice(%u * numberOfChannels));"
             "    }"
             "    while (this.held.length >= %u * numberOfChannels) this.put(this.held.splice(0, %u * numberOfChannels));"
             "  }"
             "  put(samples) {"
             "    this.give(new AudioData({"
             "      ...this.format, numberOfFrames: samples.length / this.format.numberOfChannels,"
             "      data: new Float32Array(samples) }));"
             "  }"
             "  async flush() {"
             "    await super.flush();"
             "    const { numberOfChannels } = this.format;"
             "    this.put([...this.held, ...new Array(%u * numberOfChannels).fill(0)]);"
             "  }"
             "};",
             (unsigned)trimmed, (unsigned)size, (unsigned)size, (unsigned)trimmed);
    test_web_run_script(script);
}

// What clicks.mp3 streams, whole and begun midway, through the browser's own decoder and then through one that trims.
static void check_trimming(uint32_t trimmed, uint32_t size) {
    compose_counting_core();
    cog_decoder_register_mp3();
    static float whole[2 * clicks_frames], begun[2 * begun_frames], trimmed_out[2 * clicks_frames];
    stream_to_end(COG_BYTES(clicks_mp3), whole, clicks_frames);
    stream_to_end(begin_mp3_midway(), begun, begun_frames);
    trim_audio_decoder(trimmed, size);
    stream_to_end(COG_BYTES(clicks_mp3), trimmed_out, clicks_frames);
    CHECK(memcmp(whole, trimmed_out, 2 * clicks_frames * sizeof(float)) == 0);
    stream_to_end(begin_mp3_midway(), trimmed_out, begun_frames);
    CHECK(memcmp(begun, trimmed_out, 2 * begun_frames * sizeof(float)) == 0);
    // Cut short of the frames its tag tells, it ends after those that are there, and not after the browser's silence.
    cog_sound_stream stream = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound((cog_bytes){clicks_mp3, 2208}, &stream));
    uint32_t at = 0, frames;
    do {
        CHECK_EQ_INT(COG_DECODER_DONE, read_stream_until_answered(&stream, trimmed_out, clicks_frames, &frames));
        at += frames;
    } while (frames);
    CHECK_EQ_UINT(5 * 1152 - mp3_delay, at);
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST_CHILD(streams_through_a_decoder_that_trims_529) {
    check_trimming(529, 1152);
}

TEST_CHILD(streams_through_a_decoder_that_trims_600_and_splits) {
    check_trimming(600, 700);
}

TEST_CHILD(streams_through_a_decoder_that_joins) {
    check_trimming(0, 3000);
}

TEST(on_the_web_an_mp3_streams_the_same_frames_whatever_the_browser_trims_and_however_it_splits_them) {
    SPAWN_SILENT(streams_through_a_decoder_that_trims_529);
    SPAWN_SILENT(streams_through_a_decoder_that_trims_600_and_splits);
    SPAWN_SILENT(streams_through_a_decoder_that_joins);
}

TEST_CHILD(streams_a_wav_with_no_audio_decoder) {
    compose_counting_core();
    cog_decoder_register_wav();
    test_web_run_script("delete window.AudioDecoder;");
    cog_sound_stream stream = {};
    const cog_bytes file = make_long_wav();
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_open_sound(file, &stream));
    float out[2 * 100];
    uint32_t frames;
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_stream(&stream, out, 100, &frames));
    CHECK_EQ_UINT(100, frames);
    for (uint32_t i = 0; i < 2 * 100; i++) CHECK_EQ_FLOAT(waveform_at(i), out[i], 0);
    CHECK_EQ_UINT(0, cog_decoder_web_count());
    cog_decoder_close_stream(&stream);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(on_the_web_a_wavs_stream_gives_its_frames_at_once_and_asks_the_browser_for_nothing) {
    SPAWN_SILENT(streams_a_wav_with_no_audio_decoder);
}

TEST(on_the_web_a_vorbis_stream_the_browser_fails_gives_the_frames_before_and_then_the_reason) {
    SPAWN_SILENT(streams_with_no_audio_decoder);
    SPAWN_SILENT(streams_through_a_decoder_that_fails);
    SPAWN_SILENT(streams_through_a_decoder_that_gives_nothing);
    SPAWN_SILENT(streams_through_a_decoder_of_one_channel);
}
#endif
