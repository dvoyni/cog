// The headers of PNGs, JPEGs and WebPs, read for the size of their images, with nothing decoded: each format's native
// decoder and its web one share its reader here, inline, so that no decoder links another's (decoder.h's read_header;
// architecture.md, Decoders). A KTX2's is in ktx2.c. Each gives false for another format's file, or one whose header is
// broken or cut short, and trusts nothing it reads.

#pragma once

#include "decoder/decoder.h"

// Sets header's size to width by height, each of up to 32 bits: false where it has no pixels.
static inline bool cog_decoder_set_header_size(cog_decoder_image_header *header, uint64_t width, uint64_t height) {
    header->size = (cog_size){(int32_t)width, (int32_t)height};
    return width && height;
}

static inline bool cog_decoder_read_png_header(cog_bytes file, cog_decoder_image_header *header) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_PNG) return false;
    if (!cog_decoder_holds_at(file, 12, "IHDR")) return false;
    return cog_decoder_set_header_size(header, cog_decoder_read_number(file, 16, 4, true),
                                       cog_decoder_read_number(file, 20, 4, true));
}

// Its size is in its frame header, after segments that may hold anything, a thumbnail's own header among them.
static inline bool cog_decoder_read_jpeg_header(cog_bytes file, cog_decoder_image_header *header) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_JPEG) return false;
    for (size_t at = 2; at < file.size;) {
        // Bytes between segments, and those that fill a marker out, are skipped, as decoders do.
        if (cog_decoder_read_byte(file, at) != 0xff || cog_decoder_read_byte(file, at + 1) == 0xff) {
            at++;
            continue;
        }
        const uint32_t marker = cog_decoder_read_byte(file, at + 1);
        // SOF0 to SOF15, but for DHT, JPG and DAC, which are between them.
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
            return cog_decoder_set_header_size(header, cog_decoder_read_number(file, at + 7, 2, true),
                                               cog_decoder_read_number(file, at + 5, 2, true));
        // The scan or the end, with no frame header before it.
        if (marker == 0xda || marker == 0xd9) return false;
        // A marker alone, with no segment: a stuffed 0, TEM, or RST0 to SOI.
        const bool is_alone = marker <= 0x01 || (marker >= 0xd0 && marker <= 0xd8);
        at += 2 + (is_alone ? 0 : (size_t)cog_decoder_read_number(file, at + 2, 2, true));
    }
    return false;
}

static inline bool cog_decoder_read_webp_header(cog_bytes file, cog_decoder_image_header *header) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_WEBP) return false;
    // An extended file's canvas, each side less 1.
    if (cog_decoder_holds_at(file, 12, "VP8X")) {
        if (file.size < 30) return false;
        return cog_decoder_set_header_size(header, cog_decoder_read_number(file, 24, 3, false) + 1,
                                           cog_decoder_read_number(file, 27, 3, false) + 1);
    }
    // A lossless image's, 14 bits a side, less 1, after its signature.
    if (cog_decoder_holds_at(file, 12, "VP8L")) {
        const uint32_t sides = (uint32_t)cog_decoder_read_number(file, 21, 4, false);
        if (file.size < 25 || cog_decoder_read_byte(file, 20) != 0x2f) return false;
        return cog_decoder_set_header_size(header, (sides & 0x3fff) + 1, (sides >> 14 & 0x3fff) + 1);
    }
    // A lossy one's, 14 bits a side, each below 2 of its scale, after its key frame's start code.
    if (!cog_decoder_holds_at(file, 12, "VP8 ") || !cog_decoder_holds_at(file, 23, "\x9d\x01\x2a")) return false;
    return cog_decoder_set_header_size(header, cog_decoder_read_number(file, 26, 2, false) & 0x3fff,
                                       cog_decoder_read_number(file, 28, 2, false) & 0x3fff);
}
