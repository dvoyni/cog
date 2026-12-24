// Ogg files read for their headers and split into packets (ogg.h). Pages' checksums are not looked at: a damaged packet is
// its decoder's to find.

#include "decoder/ogg.h"
#include "core/api.h"
#include "decoder/decoder.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// Where a file's first packet begins: the first page holds it alone.
constexpr size_t first_packet = 28;

uint32_t cog_decoder_read_opus_skip(cog_bytes file) {
    return (uint32_t)cog_decoder_read_number(file, first_packet + 10, 2, false);
}

int32_t cog_decoder_read_opus_gain(cog_bytes file) {
    return (int16_t)cog_decoder_read_number(file, first_packet + 16, 2, false);
}

// The frames of an Opus's packet of size bytes at offset, by its first bytes (RFC 6716, 3.1): 0 of one of none.
static uint32_t count_opus_frames(cog_bytes file, size_t offset, size_t size) {
    if (!size) return 0;
    const uint32_t head = cog_decoder_read_byte(file, offset), kind = head >> 3, length = kind & 3;
    // Of each of its parts, by its mode: speech's 10, 20, 40 or 60 ms, both's 10 or 20, and music's 2.5, 5, 10 or 20.
    const uint32_t part = kind < 12   ? (length == 3 ? 2880 : 480u << length)
                          : kind < 16 ? 480u << (kind & 1)
                                      : 120u << length;
    const uint32_t packing = head & 3; // one part, two, or as many as the next byte tells
    const uint32_t part_count = packing == 0  ? 1
                                : packing < 3 ? 2
                                : size > 1    ? cog_decoder_read_byte(file, offset + 1) & 63
                                              : 0;
    return part * part_count;
}

// Finds how many frames the sound has, Opus's skipped ones among them, by the last page after its headers' packets: false
// where there is none. An Opus cut from a longer sound starts later than 0: where its first page to tell an end does, less
// the packets up to there. A Vorbis's packets do not tell their frames, so of one so cut it finds too many.
static bool find_length(cog_bytes file, bool is_opus, uint64_t *length) {
    const uint32_t header_count = is_opus ? 2 : 3;
    uint32_t packet_count = 0;
    uint64_t start = 0, first_frames = 0;
    uint32_t packet_frames = 0; // of the packet that goes on
    bool has_sound = false, goes_on = false;
    for (size_t page = 0; page < file.size;) {
        // Past what is damaged, to the next page.
        if (!cog_decoder_holds_at(file, page, "OggS")) {
            page++;
            continue;
        }
        const uint32_t segment_count = cog_decoder_read_byte(file, page + 26);
        const bool is_header = packet_count < header_count;
        size_t size = 27 + segment_count;
        // A packet ends with a segment of fewer than 255 bytes.
        for (uint32_t i = 0; i < segment_count; i++) {
            const uint32_t segment = cog_decoder_read_byte(file, page + 27 + i);
            if (!goes_on) packet_frames = count_opus_frames(file, page + size, segment);
            goes_on = segment == 255;
            size += segment;
            packet_count += !goes_on;
            if (!is_header && !has_sound && !goes_on) first_frames += packet_frames;
        }
        if (size > file.size - page) break;
        const uint64_t place = cog_decoder_read_number(file, page + 6, 8, false);
        // One no packet ends in tells none.
        if (!is_header && place != UINT64_MAX) {
            // One that ends before its packets do is a short sound's last, which is cut there.
            if (is_opus && !has_sound && place > first_frames) start = place - first_frames;
            *length = place > start ? place - start : 0;
            has_sound = true;
        }
        const bool is_last = cog_decoder_read_byte(file, page + 5) & 4;
        if (is_last) break;
        page += size;
    }
    return has_sound;
}

bool cog_decoder_read_ogg_header(cog_bytes file, cog_sound_stream *stream) {
    const bool is_opus = cog_decoder_holds_at(file, first_packet, "OpusHead");
    stream->channels = cog_decoder_read_byte(file, first_packet + (is_opus ? 9 : 11));
    stream->sample_rate = is_opus ? 48000 : (uint32_t)cog_decoder_read_number(file, first_packet + 12, 4, false);
    if (!stream->channels || !stream->sample_rate) return false;
    // An Opus's first packet has 19 bytes or more, in one segment, and of a version this reads the first 4 bits are 0.
    if (is_opus && (cog_decoder_read_byte(file, 26) != 1 || cog_decoder_read_byte(file, 27) < 19 ||
                    cog_decoder_read_byte(file, first_packet + 8) > 15))
        return false;
    if (is_opus && stream->channels <= 2) {
        // Of any other its channels may be packed each as a sound of its own.
        const uint32_t family = cog_decoder_read_byte(file, first_packet + 18);
        if (family) {
            snprintf(stream->why, sizeof stream->why,
                     "the Ogg Opus maps its channels by family %" PRIu32 ": cog plays family 0 alone", family);
            return false;
        }
    }
    if (stream->frame_count) return true;
    uint64_t length;
    if (!find_length(file, is_opus, &length)) return false;
    const uint64_t skipped = is_opus ? cog_decoder_read_opus_skip(file) : 0;
    if (length < skipped) return false;
    stream->frame_count = length - skipped;
    return true;
}

void cog_decoder_add_bytes(cog_decoder_packets *packets, const void *bytes, size_t size) {
    // Of none, there may be nowhere to add them.
    if (!size) return;
    if (size > packets->capacity - packets->size) {
        packets->capacity = 2 * (packets->size + size);
        packets->bytes = core_api->realloc(packets->bytes, packets->capacity);
    }
    memcpy(packets->bytes + packets->size, bytes, size);
    packets->size += size;
}

// Goes past the next packet, adding its bytes where it is kept.
static bool pass_packet(cog_bytes file, cog_decoder_packets *packets, bool is_kept) {
    bool goes_on = false; // whether part of the packet has been read
    for (;;) {
        // On to the next page that has segments.
        while (packets->segment == packets->segment_count) {
            const size_t page = packets->next;
            if (page == file.size || (packets->is_last_page && page < file.size)) return false;
            const uint32_t flags = cog_decoder_read_byte(file, page + 5);
            packets->segment = 0;
            packets->segment_count = cog_decoder_read_byte(file, page + 26);
            // Its first flag tells that it begins inside a packet.
            if (!cog_decoder_holds_at(file, page, "OggS") || (packets->segment_count && (flags & 1) != goes_on)) {
                packets->segment_count = 0;
                packets->is_torn = true;
                return false;
            }
            packets->is_last_page = flags & 4;
            packets->table = page + 27;
            packets->next = packets->table + packets->segment_count;
        }
        // A packet ends with a segment of fewer than 255 bytes, in this page or a later one.
        const uint32_t segment = cog_decoder_read_byte(file, packets->table + packets->segment++);
        if (packets->next > file.size || segment > file.size - packets->next) {
            packets->is_torn = true;
            return false;
        }
        if (is_kept) cog_decoder_add_bytes(packets, (const uint8_t *)file.ptr + packets->next, segment);
        packets->next += segment;
        if (segment < 255) return true;
        goes_on = true;
    }
}

bool cog_decoder_read_ogg_packet(cog_bytes file, cog_decoder_packets *packets) {
    return pass_packet(file, packets, true);
}

bool cog_decoder_skip_ogg_packet(cog_bytes file, cog_decoder_packets *packets) {
    return pass_packet(file, packets, false);
}
