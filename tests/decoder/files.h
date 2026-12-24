// The sound files the decoders' tests read: audio's fixtures, a second of a 440 Hz sine at 44.1 kHz made by FFmpeg, whose
// sine peaks at an eighth: sine.ogg in stereo, each side at 1/√2 of it, and sine.mp3 in mono by LAME, with no tag, so that
// the 1105 frames LAME and a decoder put before the sound and the 875 after it are played; the same with a tag; and WAVs
// of each kind.

#pragma once

#include "cog.h"

#include <string.h>

static const uint8_t sine_ogg[] = {
#embed "../audio/builtin/fixtures/sine.ogg"
};

static const uint8_t sine_mp3[] = {
#embed "../audio/builtin/fixtures/sine.mp3"
};

// 15001 frames at 48 kHz in stereo by libvorbis, a tone a side with a click every 5000 frames, so that its blocks are long
// and short; its sound's 5 pages, of 7 packets each but the last, end at 4352, 5696, 9728, 13760 and 15001.
static const uint8_t clicks_ogg[] = {
#embed "../audio/builtin/fixtures/clicks.ogg"
};
constexpr uint32_t clicks_frames = 15001;

// 15001 frames of the same kind at 48 kHz in joint stereo by LAME, of a variable bitrate: a frame of its tag, then 15 of
// 1152 frames, most of whose bits begin in the frames before.
static const uint8_t clicks_mp3[] = {
#embed "../audio/builtin/fixtures/clicks.mp3"
};

// 10.5 s of silence at 44.1 kHz in stereo by FFmpeg, in 454 packets of 1024 frames after its headers.
static const uint8_t long_ogg[] = {
#embed "../audio/builtin/fixtures/long.ogg"
};
constexpr uint32_t long_ogg_frames = 463050;

// Opus, all by FFmpeg's libopus, each with 312 frames before its sound: sine.opus is 1 s of a 440 Hz sine in stereo;
// clicks.opus 15001 frames in stereo, a tone a side, 330 and 495 Hz, with a click on frames 2500, 7500 and 12500, its
// sound's 4 pages, of 5 packets each but the last, ending at 4800, 9600, 14400 and 15313; and voice.opus half a second of
// a 440 Hz sine in mono, encoded as speech, by the codec's other half.
static const uint8_t sine_opus[] = {
#embed "fixtures/sine.opus"
};

static const uint8_t clicks_opus[] = {
#embed "../audio/builtin/fixtures/clicks.opus"
};
constexpr uint32_t opus_skip = 312, opus_first_page = 121, opus_third_page = 3805, opus_third_page_frame = 9600 - opus_skip;

static const uint8_t voice_opus[] = {
#embed "fixtures/voice.opus"
};
constexpr uint32_t voice_frames = 24000;

constexpr uint32_t sine_rate = 44100, sine_frames = 44100, mp3_delay = 1105, mp3_frames = 46080;
constexpr double ogg_peak = 0.08839, mp3_peak = 0.125;

// The MP3 with the tag LAME writes before its frames, a silent frame of the same header that tells their number and
// what to trim at each end: here what is not the sine.
static inline cog_bytes tag_mp3(void) {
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

// ---- The kinds of WAV: 0, a half, -1 and a quarter in each, at the rate the browser decodes at, so that none of them is
// resampled

constexpr uint32_t wav_rate = 48000;

typedef struct file_writer {
    uint8_t bytes[256];
    size_t size;
    bool is_big_endian;
} file_writer;

static inline void put_bytes(file_writer *writer, const void *bytes, size_t size) {
    memcpy(writer->bytes + writer->size, bytes, size);
    writer->size += size;
}

static inline void put_text(file_writer *writer, const char *text) {
    put_bytes(writer, text, strlen(text));
}

static inline void put_number(file_writer *writer, uint64_t value, int size) {
    for (int i = 0; i < size; i++)
        writer->bytes[writer->size++] = (uint8_t)(value >> 8 * (writer->is_big_endian ? size - 1 - i : i));
}

// A chunk of samples at bits each, as whole numbers.
static inline void put_samples(file_writer *writer, int bits) {
    static const int eighths[] = {0, 4, -8, 2};
    for (int i = 0; i < 4; i++) put_number(writer, (uint64_t)((int64_t)eighths[i] * (1LL << (bits - 4))), bits / 8);
}

// What a WAV's "fmt " chunk holds, but for its name and size: mono.
static inline void put_format(file_writer *writer, int tag, int bits) {
    put_number(writer, (uint64_t)tag, 2);
    put_number(writer, 1, 2);
    put_number(writer, wav_rate, 4);
    put_number(writer, wav_rate * (uint64_t)bits / 8, 4);
    put_number(writer, (uint64_t)bits / 8, 2);
    put_number(writer, (uint64_t)bits, 2);
}

static inline cog_bytes write_riff(file_writer *writer, const char *name, bool is_big_endian, int bits) {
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
static inline cog_bytes write_encoded(file_writer *writer, int tag, int bits, const void *samples, uint32_t size) {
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

static inline cog_bytes write_rf64(file_writer *writer) {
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

static inline void put_guid(file_writer *writer, const char *name) {
    static const uint8_t rest[] = {0xf3, 0xac, 0xd3, 0x11, 0x8c, 0xd1, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a};
    put_text(writer, name);
    put_bytes(writer, rest, sizeof rest);
}

static inline cog_bytes write_wave64(file_writer *writer) {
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

static inline cog_bytes write_aiff(file_writer *writer, bool is_aifc) {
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
    put_number(writer, (uint64_t)wav_rate << 48, 8);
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
