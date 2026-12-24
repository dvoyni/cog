// Ogg Opus, read by cog's reader of Ogg files (ogg.h) and decoded by libopus's decoder, which build.zig compiles under
// names of cog's own (opus_config.h; architecture.md, Decoders).

#include "decoder/native/opus_config.h"
#include "opus.h"
// core's api has a free of its own.
#undef malloc
#undef free

#include "core/api.h"
#include "decoder/decoder.h"
#include "decoder/ogg.h"

#include <stdio.h>
#include <string.h>

void *cog_opus_malloc(size_t size) {
    return core_api->alloc(size);
}

void cog_opus_free(void *ptr) {
    core_api->free(ptr);
}

// The most a packet holds: 120 ms.
constexpr int most_packet_frames = 5760;

typedef struct opus_stream {
    cog_bytes file;
    cog_decoder_packets packets;
    OpusDecoder *decoder;
    uint64_t given;      // the frames read since the start
    uint32_t skip;       // the frames still to drop, of the sound's start
    uint32_t at, waiting; // of the last packet's frames: the first not read yet, and how many wait
    float samples[2 * most_packet_frames];
} opus_stream;

// Goes to the sound's start, past its two headers.
static bool find_start(opus_stream *opus) {
    opus->packets = (cog_decoder_packets){.bytes = opus->packets.bytes, .capacity = opus->packets.capacity};
    opus->given = 0;
    opus->waiting = 0;
    opus->skip = cog_decoder_read_opus_skip(opus->file);
    return cog_decoder_skip_ogg_packet(opus->file, &opus->packets) &&
           cog_decoder_skip_ogg_packet(opus->file, &opus->packets);
}

static cog_decoder_answer open_opus(void *, cog_bytes file, cog_sound_stream *stream) {
    if (cog_decoder_find_sound_format(file) != COG_DECODER_SOUND_OPUS) return COG_DECODER_NOT_MINE;
    if (!cog_decoder_read_ogg_header(file, stream)) return COG_DECODER_BROKEN;
    // Refused by decoder.c.
    if (stream->channels > 2) return COG_DECODER_DONE;
    opus_stream *opus = core_api->alloc_zero(sizeof *opus);
    stream->state = opus;
    opus->file = file;
    // It fails only for a rate or channels it does not take.
    opus->decoder = opus_decoder_create((opus_int32)stream->sample_rate, (int)stream->channels, nullptr);
    opus_decoder_ctl(opus->decoder, OPUS_SET_GAIN(cog_decoder_read_opus_gain(file)));
    return find_start(opus) ? COG_DECODER_DONE : COG_DECODER_BROKEN;
}

static cog_decoder_answer explain_broken(const char *reason, cog_sound_stream *stream) {
    snprintf(stream->why, sizeof stream->why, "the Ogg Opus does not decode: %s", reason);
    return COG_DECODER_BROKEN;
}

// Decodes packets until one's frames wait: BROKEN with why, or DONE, with none waiting at the sound's end.
static cog_decoder_answer decode_packets(opus_stream *opus, cog_sound_stream *stream) {
    while (!opus->waiting) {
        opus->packets.size = 0;
        if (!cog_decoder_read_ogg_packet(opus->file, &opus->packets)) {
            // A whole file may hold less than it tells, as one cut from a longer sound does, and ends there.
            if (opus->given && !opus->packets.is_torn) return COG_DECODER_DONE;
            return explain_broken("it has fewer frames than its header tells", stream);
        }
        // One of no bytes holds no sound: libopus would take it for a lost one, and make one up.
        if (!opus->packets.size) continue;
        const int frames = opus_decode_float(opus->decoder, opus->packets.bytes, (opus_int32)opus->packets.size,
                                             opus->samples, most_packet_frames, 0);
        if (frames < 0) return explain_broken(opus_strerror(frames), stream);
        opus->at = opus->skip < (uint32_t)frames ? opus->skip : (uint32_t)frames;
        opus->waiting = (uint32_t)frames - opus->at;
        opus->skip -= opus->at;
    }
    return COG_DECODER_DONE;
}

static cog_decoder_answer read_opus(void *, cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames) {
    opus_stream *opus = stream->state;
    const uint64_t left = stream->frame_count - opus->given;
    if (frames > left) frames = (uint32_t)left;
    while (*out_frames < frames) {
        cog_decoder_answer answer = decode_packets(opus, stream);
        if (answer != COG_DECODER_DONE || !opus->waiting) return answer;
        uint32_t count = frames - *out_frames;
        if (count > opus->waiting) count = opus->waiting;
        memcpy(out + (size_t)*out_frames * stream->channels, opus->samples + (size_t)opus->at * stream->channels,
               count * stream->channels * sizeof(float));
        opus->at += count;
        opus->waiting -= count;
        opus->given += count;
        *out_frames += count;
    }
    return COG_DECODER_DONE;
}

static bool rewind_opus(void *, cog_sound_stream *stream) {
    opus_stream *opus = stream->state;
    // It keeps the gain.
    opus_decoder_ctl(opus->decoder, OPUS_RESET_STATE);
    return find_start(opus);
}

static void close_opus(void *, cog_sound_stream *stream) {
    opus_stream *opus = stream->state;
    if (!opus) return;
    opus_decoder_destroy(opus->decoder);
    core_api->free(opus->packets.bytes);
    core_api->free(opus);
}

static cog_registered_sound_decoder opus_decoder = {
    .decoder = {.name = "Ogg Opus", .open = open_opus, .read = read_opus, .rewind = rewind_opus, .close = close_opus}};

void cog_decoder_register_opus(void) {
    cog_decoder_register_builtin_sound(&opus_decoder);
}
