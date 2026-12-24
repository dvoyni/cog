// A PNG file written from pixels, for a test whose image is too large, or too particular, to keep as bytes: RGBA8,
// uncompressed, with no filter.

#pragma once

#include "cog.h"
#include "test.h"

#include <string.h>

// Writes number's 4 bytes at to, the highest first, and gives where the next go.
static inline uint8_t *png_put_number(uint8_t *to, uint32_t number) {
    for (int shift = 24; shift >= 0; shift -= 8) *to++ = (uint8_t)(number >> shift);
    return to;
}

// Ends the chunk whose kind and data run from kind to end with their CRC, its length written before them.
static inline uint8_t *png_end_chunk(uint8_t *kind, uint8_t *end) {
    png_put_number(kind - 4, (uint32_t)(end - kind - 4));
    uint32_t crc = ~0u;
    for (const uint8_t *at = kind; at < end; at++) {
        crc ^= *at;
        for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
    }
    return png_put_number(end, ~crc);
}

// The PNG of rgba, size's pixels from the top, tightly packed, a row at most 65534 bytes: from core_api->alloc, for the
// caller to free.
static inline cog_bytes png_of(const void *rgba, cog_size size) {
    size_t row = (size_t)size.w * 4, rows = (size_t)size.h;
    uint8_t *file = core_api->alloc(64 + rows * (row + 6)), *at = file;
    memcpy(at, "\x89PNG\r\n\x1a\n", 8);
    uint8_t *kind = at + 12;
    at = memcpy(kind, "IHDR", 4);
    at = png_put_number(png_put_number(at + 4, (uint32_t)size.w), (uint32_t)size.h);
    memcpy(at, "\x08\x06\0\0\0", 5);
    at = png_end_chunk(kind, at + 5);
    kind = at + 4;
    at = memcpy(kind, "IDAT", 4);
    memcpy(at + 4, "\x78\x01", 2);
    at += 6;
    // Each row, after its filter's byte, is a stored block of its own.
    uint32_t a = 1, b = 0;
    for (size_t y = 0; y < rows; y++) {
        uint16_t length = (uint16_t)(row + 1);
        *at++ = y + 1 == rows;
        *at++ = (uint8_t)length;
        *at++ = (uint8_t)(length >> 8);
        *at++ = (uint8_t)~length;
        *at++ = (uint8_t)(~length >> 8);
        uint8_t *line = at;
        *at++ = 0;
        memcpy(at, (const uint8_t *)rgba + y * row, row);
        at += row;
        for (; line < at; line++) a = (a + *line) % 65521, b = (b + a) % 65521;
    }
    at = png_end_chunk(kind, png_put_number(at, b << 16 | a));
    kind = at + 4;
    memcpy(kind, "IEND", 4);
    at = png_end_chunk(kind, kind + 4);
    return (cog_bytes){file, (size_t)(at - file)};
}
