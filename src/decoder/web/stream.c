// Sounds' streams on the web, decoded by the browser (web.h; architecture.md, Decoders and Audio): the file is split into
// packets here and handed to WebCodecs' AudioDecoder through cog.js's stream.js, which decodes them off the main thread and
// keeps what they gave until it is read. The browser gives a packet's frames as soon as it has decoded it, and may give
// more at the sound's end than it has: those are left out by the length its header told, and at its start by what the
// packets told.
//
// A rewind closes the stream, which sound.c opens anew at the next read, as it did at the first: a decoder reset gives the
// same frames, and is no faster.

#include "core/api.h"
#include "decoder/web/web.h"

// Starts a decoder of codec, with size bytes of description: its number, decode.js's. Its size is the frames that wait to
// be read, and the packets not decoded yet; and it is DONE while frames wait and once none will. It leaves out the first
// skipped_frames of the sound's, and takes each packet to decode to packet_frames, where that is not 0.
COG_JS("decoder_stream_start")
uint32_t cog_decoder_js_stream_start(const char *codec, uint32_t channels, uint32_t sample_rate, const void *description,
                                     size_t size, uint32_t skipped_frames, uint32_t packet_frames);

// Hands the decoder a copy of a packet, which tells its channels where packets decode to packet_frames, or 0 where its
// frames are no part of the sound. One of others than the stream's fails it, though some browsers would mix them to it.
COG_JS("decoder_stream_feed")
void cog_decoder_js_stream_feed(uint32_t decode, const void *packet, size_t size, uint32_t packet_channels);

// Tells the decoder that there are no more packets.
COG_JS("decoder_stream_end") void cog_decoder_js_stream_end(uint32_t decode);

// Moves the next frames of those that wait to out, interleaved.
COG_JS("decoder_stream_read") void cog_decoder_js_stream_read(uint32_t decode, float *out, uint32_t frames);

typedef struct packet_stream {
    cog_bytes file;
    cog_decoder_web_packets packets;
    uint32_t decode; // the browser's
    uint64_t given;  // the frames read since the start
    bool has_fed_all;
} packet_stream;

cog_decoder_answer cog_decoder_web_open_packets(void *payload, cog_bytes file, cog_sound_stream *stream) {
    const cog_decoder_web_codec *codec = payload;
    cog_decoder_web_packets packets = {};
    if (!codec->describe(file, &packets)) {
        core_api->free(packets.bytes);
        return COG_DECODER_BROKEN;
    }
    packet_stream *opened = core_api->alloc(sizeof *opened);
    *opened = (packet_stream){.file = file, .packets = packets};
    opened->decode = cog_decoder_js_stream_start(codec->codec, stream->channels, stream->sample_rate, packets.bytes,
                                                 packets.size, packets.skipped_frames, packets.packet_frames);
    stream->state = opened;
    return COG_DECODER_DONE;
}

// Hands the browser more packets. How long a packet is only the browser knows, so they go some at a time, a second or
// more of most sounds.
static void feed(const cog_decoder_web_codec *codec, packet_stream *opened) {
    constexpr int packets_at_once = 64;
    cog_decoder_web_packets *packets = &opened->packets;
    for (int i = 0; i < packets_at_once; i++) {
        packets->size = 0;
        if (!codec->read_packet(opened->file, packets)) {
            opened->has_fed_all = true;
            cog_decoder_js_stream_end(opened->decode);
            return;
        }
        // One of no bytes holds no sound, and some browsers fail at it.
        if (packets->size)
            cog_decoder_js_stream_feed(opened->decode, packets->bytes, packets->size,
                                       packets->is_left_out ? 0 : packets->packet_channels);
    }
}

cog_decoder_answer cog_decoder_web_read_packets(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                                uint32_t *out_frames) {
    const cog_decoder_web_codec *codec = payload;
    packet_stream *opened = stream->state;
    const uint64_t left = stream->frame_count - opened->given;
    if (!left) return COG_DECODER_DONE;
    int32_t size[2];
    cog_decoder_answer answer;
    for (;;) {
        answer = cog_decoder_web_look(opened->decode, codec->name, size, stream->why);
        // It has none to decode still, and less than half a second waits.
        const bool is_low = !size[1] && size[0] < (int32_t)(stream->sample_rate / 2);
        if (answer != COG_DECODER_BROKEN && is_low && !opened->has_fed_all) feed(codec, opened);
        if (answer != COG_DECODER_WORKING || !cog_decoder_js_may_wait()) break;
        cog_decoder_js_wait(opened->decode);
    }
    if (answer != COG_DECODER_DONE) return answer;
    const uint32_t waiting = (uint32_t)size[0];
    if (!waiting) {
        // A whole file may hold less than it tells, as one cut from a longer sound does, and ends there, as natively.
        if (opened->given && !opened->packets.is_torn) return COG_DECODER_DONE;
        snprintf(stream->why, sizeof stream->why, "the %s does not decode: it has fewer frames than its header tells",
                 codec->name);
        return COG_DECODER_BROKEN;
    }
    if (frames > waiting) frames = waiting;
    if (frames > left) frames = (uint32_t)left;
    cog_decoder_js_stream_read(opened->decode, out, frames);
    opened->given += frames;
    *out_frames = frames;
    return COG_DECODER_DONE;
}

void cog_decoder_web_close_packets(void *, cog_sound_stream *stream) {
    packet_stream *opened = stream->state;
    cog_decoder_web_release(opened->decode);
    core_api->free(opened->packets.bytes);
    core_api->free(opened);
}

bool cog_decoder_web_rewind_packets(void *payload, cog_sound_stream *stream) {
    cog_decoder_web_close_packets(payload, stream);
    stream->state = nullptr;
    return true;
}
