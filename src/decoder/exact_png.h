// What cog_decoder_read_exact_png does alike on every system, for native/exact_png.c and web/exact_png.c, which each unpack
// the compressed bytes their own way (architecture.md, Decoders: The formats): the reading and checking of an 8-bit RGB
// or RGBA PNG's chunks, by their checksums too, and the undoing of its rows' filters. It trusts nothing it reads.

#pragma once

#include "core/api.h"
#include "decoder/decoder.h"

#include <stdlib.h>

// A PNG that open_exact_png has checked, as its header tells.
typedef struct exact_png {
    uint32_t width, height;
    uint32_t channels;    // 3 or 4
    size_t unpacked_size; // of its rows, each after the byte of its filter
    size_t packed_size;   // of its IDAT chunks' data together
} exact_png;

// The bytes of the pixels, 4 each, as many as stb_image takes too.
constexpr uint32_t max_exact_png_size = 1 << 30;

constexpr size_t png_signature_size = 8;

// A chunk's length and kind before its data, and its checksum after.
constexpr size_t png_chunk_frame_size = 12;

// The CRC-32 of size bytes, a half byte at a time.
static uint32_t compute_png_checksum(const uint8_t *bytes, size_t size) {
    static const uint32_t table[] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
                                     0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
                                     0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    uint32_t checksum = UINT32_MAX;
    for (size_t i = 0; i < size; i++) {
        checksum ^= bytes[i];
        checksum = checksum >> 4 ^ table[checksum & 15];
        checksum = checksum >> 4 ^ table[checksum & 15];
    }
    return ~checksum;
}

static cog_decoder_answer refuse_exact_png(const char *reason, char why[COG_DECODER_WHY_SIZE]) {
    snprintf(why, COG_DECODER_WHY_SIZE, "the PNG does not decode: %s", reason);
    return COG_DECODER_BROKEN;
}

// Reads the header of a PNG whose chunks are whole.
static cog_decoder_answer read_exact_png_header(cog_bytes file, exact_png *png, char why[COG_DECODER_WHY_SIZE]) {
    const uint32_t width = (uint32_t)cog_decoder_read_number(file, 16, 4, true);
    const uint32_t height = (uint32_t)cog_decoder_read_number(file, 20, 4, true);
    const uint32_t depth = cog_decoder_read_byte(file, 24), colour_type = cog_decoder_read_byte(file, 25);
    constexpr uint32_t rgb = 2, rgba = 6;
    if (depth != 8 || (colour_type != rgb && colour_type != rgba)) {
        const char *kind = colour_type == 3 ? "a palette" : colour_type & rgb ? "RGB" : "grey";
        snprintf(why, COG_DECODER_WHY_SIZE, "the PNG is %s of %u bits: only one of 8-bit RGB or RGBA is read exactly", kind,
                 (unsigned)depth);
        return COG_DECODER_BROKEN;
    }
    if (cog_decoder_read_byte(file, 28)) {
        snprintf(why, COG_DECODER_WHY_SIZE, "the PNG is interlaced: only one that is not is read exactly");
        return COG_DECODER_BROKEN;
    }
    // Its methods of compression and of filtering, of which there is one each.
    if (cog_decoder_read_number(file, 26, 2, true)) return refuse_exact_png("its header is wrong", why);
    if (!width || !height) return refuse_exact_png("its width or its height is 0", why);
    if (height > max_exact_png_size / 4 / width) return refuse_exact_png("it is too large", why);
    png->width = width;
    png->height = height;
    png->channels = colour_type == rgba ? 4 : 3;
    png->unpacked_size = ((size_t)width * png->channels + 1) * height;
    return COG_DECODER_DONE;
}

// Checks that each chunk of file is whole and undamaged, and reads the header: DONE, NOT_MINE for what is no PNG, or
// BROKEN, with why.
static cog_decoder_answer open_exact_png(cog_bytes file, exact_png *png, char why[COG_DECODER_WHY_SIZE]) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_PNG) {
        snprintf(why, COG_DECODER_WHY_SIZE, "the file is no PNG");
        return COG_DECODER_NOT_MINE;
    }
    if (!cog_decoder_fits_int(file, "PNG", why)) return COG_DECODER_BROKEN;
    *png = (exact_png){};
    for (size_t at = png_signature_size;;) {
        const size_t left = file.size - at;
        const size_t length = (size_t)cog_decoder_read_number(file, at, 4, true);
        if (left < png_chunk_frame_size || length > left - png_chunk_frame_size)
            return refuse_exact_png("it is cut short", why);
        const uint32_t checksum = (uint32_t)cog_decoder_read_number(file, at + 8 + length, 4, true);
        if (compute_png_checksum((const uint8_t *)file.ptr + at + 4, 4 + length) != checksum)
            return refuse_exact_png("it is damaged: a chunk's checksum is wrong", why);
        if (at == png_signature_size && (length != 13 || !cog_decoder_holds_at(file, at + 4, "IHDR")))
            return refuse_exact_png("it does not start with its header", why);
        if (cog_decoder_holds_at(file, at + 4, "IDAT")) png->packed_size += length;
        if (cog_decoder_holds_at(file, at + 4, "IEND"))
            return png->packed_size ? read_exact_png_header(file, png, why) : refuse_exact_png("it holds no pixels", why);
        at += png_chunk_frame_size + length;
    }
}

// A copy of the compressed bytes in one piece, for the caller to free.
static uint8_t *copy_exact_png_packed(cog_bytes file, const exact_png *png) {
    uint8_t *packed = core_api->alloc(png->packed_size);
    size_t copied = 0;
    for (size_t at = png_signature_size; copied < png->packed_size;) {
        const size_t length = (size_t)cog_decoder_read_number(file, at, 4, true);
        if (cog_decoder_holds_at(file, at + 4, "IDAT")) {
            memcpy(packed + copied, (const uint8_t *)file.ptr + at + 8, length);
            copied += length;
        }
        at += png_chunk_frame_size + length;
    }
    return packed;
}

// Allocates image's data, and gives where in it the rows are to be unpacked: at its end, so that finish_exact_png, which
// goes from the first pixel on, writes each only over bytes it has read.
static uint8_t *allocate_exact_png(const exact_png *png, cog_decoded_image *image) {
    const size_t size = ((size_t)png->width * 4 + 1) * png->height; // as an RGBA one's rows
    image->data = core_api->alloc(size);
    return image->data + (size - png->unpacked_size);
}

// What a filter takes a byte to be near: of those to its left, above it, and above the one to its left, 0 where there is
// none.
static uint8_t predict_png_byte(uint8_t filter, uint8_t left, uint8_t above, uint8_t corner) {
    switch (filter) {
    case 1: return left;
    case 2: return above;
    case 3: return (uint8_t)((left + above) / 2);
    case 4: {
        // Paeth's: the nearest of the three to left + above - corner.
        const int from_left = abs(above - corner), from_above = abs(left - corner);
        const int from_corner = abs(left + above - 2 * corner);
        if (from_left <= from_above && from_left <= from_corner) return left;
        return from_above <= from_corner ? above : corner;
    }
    default: return 0;
    }
}

// Makes image's pixels of the rows unpacked into it.
static cog_decoder_answer finish_exact_png(const exact_png *png, const uint8_t *unpacked, cog_decoded_image *image) {
    const size_t stride = (size_t)png->width * 4;
    uint8_t *pixel = image->data;
    for (uint32_t y = 0; y < png->height; y++) {
        const uint8_t filter = *unpacked++;
        if (filter > 4) return refuse_exact_png("a row's filter is none there is", image->why);
        for (uint32_t x = 0; x < png->width; x++, pixel += 4) {
            for (uint32_t channel = 0; channel < png->channels; channel++) {
                const uint8_t left = x ? (pixel - 4)[channel] : 0;
                const uint8_t above = y ? (pixel - stride)[channel] : 0;
                const uint8_t corner = x && y ? (pixel - stride - 4)[channel] : 0;
                pixel[channel] = (uint8_t)(*unpacked++ + predict_png_byte(filter, left, above, corner));
            }
            if (png->channels == 3) pixel[3] = 0;
        }
    }
    cog_decoder_describe_pixels(image, (int32_t)png->width, (int32_t)png->height);
    return COG_DECODER_DONE;
}
