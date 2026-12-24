// A WAV's stream on the web, of each of its kinds: its samples read from the file, with no decoder of the browser's and none
// in the library, as cog's native decoder gives them (web.h; architecture.md, Decoders: On the web).

#include "core/api.h"
#include "decoder/web/web.h"

typedef struct wav_stream {
    cog_bytes file;
    cog_decoder_web_wav wav;
    uint64_t given; // the frames read since the start
    size_t next;    // where the next bytes are read
    // Of ADPCM, whose blocks each start with a header, then hold 4 bits a sample:
    size_t block_end;
    int32_t deltas[2], samples[2][2];      // each channel's step, and its last sample and the one before it
    uint32_t predictors[2];                // of Microsoft's, a pair of coefficients; of IMA's, the step's place in its table
    float decoded[16];                     // the frames decoded and not read yet, the last decoded_count of its
    uint32_t decoded_count, decoded_start; // frames, from decoded_start on
} wav_stream;

// ---- Samples of their own

// The sample of size bytes, from -1 up to 1, or 0 for a size its encoding has none of.
static float read_sample(const cog_decoder_web_wav *wav, const uint8_t *bytes, uint32_t size) {
    if (size > 8) return 0;
    // From the top bit down, whatever its size.
    uint64_t bits = 0;
    for (uint32_t i = 0; i < size; i++) bits |= (uint64_t)bytes[wav->is_big_endian ? i : size - 1 - i] << 8 * (7 - i);
    const uint8_t code = (uint8_t)(bits >> 56);
    switch (wav->encoding) {
    case COG_DECODER_WAV_PCM:
        if (size == 1 && wav->is_unsigned) bits ^= 1ULL << 63;
        return (float)((double)(int64_t)bits / 0x1p63);
    case COG_DECODER_WAV_FLOAT:
        if (size == 4) {
            const uint32_t low = (uint32_t)(bits >> 32);
            float sample;
            memcpy(&sample, &low, sizeof sample);
            return sample;
        }
        if (size == 8) {
            double sample;
            memcpy(&sample, &bits, sizeof sample);
            return (float)sample;
        }
        return 0;
    // G.711's: a sign, 3 bits of exponent and 4 of the number, some of them turned over.
    case COG_DECODER_WAV_ALAW: {
        const uint32_t turned = code ^ 0x55, exponent = turned >> 4 & 7;
        int32_t sample = (int32_t)(turned & 15) << 4 | 8;
        if (exponent) sample = (sample + 0x100) << (exponent - 1);
        return (float)(turned & 0x80 ? sample : -sample) / 0x1p15f;
    }
    default: {
        const uint32_t turned = code ^ 0xffu;
        const int32_t sample = (int32_t)(((turned & 15) << 3) + 0x84) << (turned >> 4 & 7);
        return (float)(turned & 0x80 ? 0x84 - sample : sample - 0x84) / 0x1p15f;
    }
    }
}

static uint32_t read_samples(wav_stream *stream, float *out, uint32_t frames) {
    const cog_decoder_web_wav *wav = &stream->wav;
    const uint32_t frame_size = cog_decoder_web_get_wav_frame_size(wav), size = frame_size / wav->channels;
    if (!size || frame_size % wav->channels) return 0;
    const uint64_t left = (wav->data + wav->data_size - stream->next) / frame_size;
    if (frames > left) frames = (uint32_t)left;
    const uint8_t *bytes = (const uint8_t *)stream->file.ptr + stream->next;
    for (uint32_t i = 0; i < frames * wav->channels; i++) out[i] = read_sample(wav, bytes + i * size, size);
    stream->next += (size_t)frames * frame_size;
    return frames;
}

// ---- ADPCM's, each the last ones' prediction and 4 bits of a step

static int32_t clamp(int64_t value, int32_t least, int32_t most) {
    return value < least ? least : value > most ? most : (int32_t)value;
}

static int32_t read_int16(const uint8_t *bytes) {
    return (int16_t)(bytes[0] | bytes[1] << 8);
}

static void keep_sample(wav_stream *stream, uint32_t channel, int32_t sample) {
    stream->samples[channel][1] = stream->samples[channel][0];
    stream->samples[channel][0] = sample;
}

// Microsoft's.
static int32_t decode_microsoft(wav_stream *stream, uint32_t channel, uint32_t code) {
    static const int16_t factors[][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
    static const uint16_t growths[] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};
    const int16_t *factor = factors[stream->predictors[channel]];
    const int32_t *last = stream->samples[channel], delta = stream->deltas[channel];
    const int32_t prediction = (last[0] * factor[0] + last[1] * factor[1]) >> 8;
    const int32_t sample = clamp(prediction + ((int64_t)code - (code & 8 ? 16 : 0)) * delta, INT16_MIN, INT16_MAX);
    stream->deltas[channel] = clamp((int64_t)growths[code] * delta >> 8, 16, INT32_MAX);
    keep_sample(stream, channel, sample);
    return sample;
}

constexpr uint32_t ima_step_count = 89;

static int32_t decode_ima(wav_stream *stream, uint32_t channel, uint32_t code) {
    static const uint16_t steps[ima_step_count] = {
        7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
        31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
        130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
        544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
        2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
        9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    const int32_t step = steps[stream->predictors[channel]];
    const int32_t change = (step >> 3) + (code & 1 ? step >> 2 : 0) + (code & 2 ? step >> 1 : 0) + (code & 4 ? step : 0);
    const int32_t sample =
        clamp((int64_t)stream->samples[channel][0] + (code & 8 ? -change : change), INT16_MIN, INT16_MAX);
    stream->predictors[channel] = (uint32_t)clamp(
        (int64_t)stream->predictors[channel] + (code & 4 ? (int32_t)((code & 3) + 1) * 2 : -1), 0, ima_step_count - 1);
    keep_sample(stream, channel, sample);
    return sample;
}

static void put_decoded(wav_stream *stream, uint32_t frame, uint32_t channel, int32_t sample) {
    stream->decoded[frame * stream->wav.channels + channel] = (float)sample / 0x1p15f;
}

// Reads a block's header, whose own samples are its first frames: false at the file's end, and at a header that is broken.
// As natively, one of Microsoft's ends the sound, and one of IMA's leaves out its block.
static bool read_block_header(wav_stream *stream) {
    const bool is_ima = stream->wav.encoding == COG_DECODER_WAV_IMA_ADPCM;
    const uint32_t channels = stream->wav.channels, size = (is_ima ? 4 : 7) * channels;
    if (stream->wav.block_size < size || stream->file.size - stream->next < size) return false;
    const uint8_t *bytes = (const uint8_t *)stream->file.ptr + stream->next;
    stream->block_end = stream->next + stream->wav.block_size;
    for (uint32_t i = 0; i < channels; i++) {
        if (is_ima) {
            stream->samples[i][0] = read_int16(bytes + 4 * i);
            stream->predictors[i] = bytes[4 * i + 2];
            if (stream->predictors[i] >= ima_step_count) {
                stream->next = stream->block_end;
                return false;
            }
        } else {
            // Each number of every channel, then the next one: the older sample is the first frame.
            stream->predictors[i] = bytes[i];
            stream->deltas[i] = read_int16(bytes + channels + 2 * i);
            stream->samples[i][0] = read_int16(bytes + 3 * channels + 2 * i);
            stream->samples[i][1] = read_int16(bytes + 5 * channels + 2 * i);
            if (stream->predictors[i] >= 7) return false;
            put_decoded(stream, 1, i, stream->samples[i][0]);
        }
        put_decoded(stream, 0, i, stream->samples[i][is_ima ? 0 : 1]);
    }
    stream->next += size;
    stream->decoded_count = is_ima ? 1 : 2;
    return true;
}

// Decodes the next few frames: false at the sound's end.
static bool decode_frames(wav_stream *stream) {
    const bool is_ima = stream->wav.encoding == COG_DECODER_WAV_IMA_ADPCM;
    const uint32_t channels = stream->wav.channels;
    stream->decoded_start = 0;
    // Microsoft's a byte at a time, a channel's two samples or two channels' one, and IMA's 4 bytes of each channel's.
    const uint32_t size = is_ima ? 4 * channels : 1;
    if (stream->block_end < stream->next + size) {
        if (stream->next < stream->block_end) stream->next = stream->block_end;
        while (stream->next < stream->file.size) {
            const size_t block = stream->next;
            if (read_block_header(stream)) return true;
            if (stream->next == block) return false;
        }
        return false;
    }
    if (stream->file.size - stream->next < size) return false;
    const uint8_t *bytes = (const uint8_t *)stream->file.ptr + stream->next;
    stream->next += size;
    stream->decoded_count = 2 * size / channels;
    for (uint32_t i = 0; i < 2 * size; i++) {
        // IMA's lower 4 bits come first, and Microsoft's upper.
        const uint32_t code = bytes[i / 2] >> (i % 2 == is_ima ? 4 : 0) & 15;
        if (is_ima) put_decoded(stream, i % 8, i / 8, decode_ima(stream, i / 8, code));
        else put_decoded(stream, i / channels, i % channels, decode_microsoft(stream, i % channels, code));
    }
    return true;
}

static uint32_t read_adpcm(wav_stream *stream, float *out, uint32_t frames) {
    const uint32_t channels = stream->wav.channels;
    uint32_t count = 0;
    while (count < frames) {
        if (!stream->decoded_count && !decode_frames(stream)) break;
        const uint32_t some = frames - count < stream->decoded_count ? frames - count : stream->decoded_count;
        memcpy(out + count * channels, stream->decoded + stream->decoded_start * channels, some * channels * sizeof *out);
        stream->decoded_start += some;
        stream->decoded_count -= some;
        count += some;
    }
    return count;
}

// ---- The stream

static cog_decoder_answer open_wav(void *, cog_bytes file, cog_sound_stream *stream) {
    cog_decoder_web_wav wav;
    if (!cog_decoder_web_read_wav(file, &wav, stream->why)) return COG_DECODER_BROKEN;
    wav_stream *opened = core_api->alloc(sizeof *opened);
    *opened = (wav_stream){.file = file, .wav = wav, .next = wav.data};
    stream->state = opened;
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_wav(void *, cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames) {
    wav_stream *opened = stream->state;
    const cog_decoder_web_wav *wav = &opened->wav;
    const uint64_t left = wav->frame_count - opened->given;
    if (frames > left) frames = (uint32_t)left;
    *out_frames = (cog_decoder_web_is_wav_adpcm(wav) ? read_adpcm : read_samples)(opened, out, frames);
    opened->given += *out_frames;
    return COG_DECODER_DONE;
}

static bool rewind_wav(void *, cog_sound_stream *stream) {
    wav_stream *opened = stream->state;
    *opened = (wav_stream){.file = opened->file, .wav = opened->wav, .next = opened->wav.data};
    return true;
}

static void close_wav(void *, cog_sound_stream *stream) {
    core_api->free(stream->state);
}

const cog_sound_decoder cog_decoder_web_wav_streams = {
    .open = open_wav, .read = read_wav, .rewind = rewind_wav, .close = close_wav};
