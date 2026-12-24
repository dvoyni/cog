// The design size a PNG, JPEG or WebP file gives (api.md, Atlases; architecture.md, Graphics, Atlases): its pixels and
// its DPI, read with no decoding by walking a PNG's chunks up to its pixels, a JPEG's segments up to its scan, or all of
// a WebP's chunks, since its EXIF comes after its image.

#include "gfx/builtin/base/base.h"
#include "cog.h"

#include <math.h>
#include <string.h>

constexpr double metres_an_inch = 0.0254, centimetres_an_inch = 2.54;
// The DPI at which a file's pixels are its design pixels, and what a file that gives none counts as.
constexpr double design_dpi = 72;

// What a file's header gives: its size in pixels, 0 until found, and its DPI along each axis, 0 for none.
typedef struct header {
    uint32_t w, h;
    double dpi_x, dpi_y;
} header;

// The DPI of pixels a metre as a PNG stores them, rounded to whole ones: the whole DPI that rounds to them, where one
// does, else as they are.
static double dpi_of_metre(uint32_t pixels) {
    double dpi = pixels * metres_an_inch, whole = round(dpi);
    return round(whole / metres_an_inch) == pixels ? whole : dpi;
}

static header read_png(cog_bytes file) {
    const uint8_t *bytes = file.ptr;
    header found = {};
    // Past the signature, each chunk is its data's length, its type, its data and a checksum.
    for (size_t at = 8; file.size - at >= 12;) {
        const uint8_t *type = bytes + at + 4, *data = bytes + at + 8;
        size_t length = cog_gfx_be32(bytes + at);
        if (length > file.size - at - 12 || !memcmp(type, "IDAT", 4)) break;
        if (!memcmp(type, "IHDR", 4) && length >= 8) {
            found.w = cog_gfx_be32(data);
            found.h = cog_gfx_be32(data + 4);
        } else if (!memcmp(type, "pHYs", 4) && length >= 9 && data[8] == 1) {
            // A unit of 0 gives the pixels' aspect alone.
            found.dpi_x = dpi_of_metre(cog_gfx_be32(data));
            found.dpi_y = dpi_of_metre(cog_gfx_be32(data + 4));
        }
        at += length + 12;
    }
    return found;
}

static header read_jpeg(cog_bytes file) {
    const uint8_t *bytes = file.ptr;
    header found = {};
    // Past the start marker, each segment is 0xff, any number of times, its marker, its length, which counts itself,
    // and its data.
    for (size_t at = 2; file.size - at >= 4 && bytes[at] == 0xff;) {
        uint8_t marker = bytes[at + 1];
        if (marker == 0xff) {
            at++;
            continue;
        }
        size_t length = cog_gfx_be16(bytes + at + 2);
        const uint8_t *data = bytes + at + 4;
        if (length < 2 || length > file.size - at - 2) break;
        // A frame's header is any of 0xc0 to 0xcf but the tables' 0xc4 and 0xcc and the reserved 0xc8.
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) {
            if (length < 7) break;
            found.h = cog_gfx_be16(data + 1);
            found.w = cog_gfx_be16(data + 3);
            break;
        }
        if (marker == 0xe0 && length >= 14 && !memcmp(data, "JFIF", 5)) {
            // Dots an inch, or a centimetre; a unit of 0 gives the pixels' aspect alone.
            double scale = data[7] == 1 ? 1 : data[7] == 2 ? centimetres_an_inch : 0;
            found.dpi_x = cog_gfx_be16(data + 8) * scale;
            found.dpi_y = cog_gfx_be16(data + 10) * scale;
        }
        at += length + 2;
    }
    return found;
}

// The integers of a WebP, always little-endian, and of its EXIF, of the byte order its own header names.
static uint32_t read_integer(const uint8_t *at, int size, bool is_big_endian) {
    uint32_t value = 0;
    for (int i = 0; i < size; i++) value |= (uint32_t)at[i] << (8 * (is_big_endian ? size - 1 - i : i));
    return value;
}

// Fills found's DPI from the resolution in the first directory of EXIF's data, a TIFF file's header and tags; a damaged
// one gives none.
static void read_exif(const uint8_t *exif, size_t size, header *found) {
    // Some tools keep the prefix a JPEG's has.
    if (size >= 6 && !memcmp(exif, "Exif\0", 6)) exif += 6, size -= 6;
    if (size < 8 || (memcmp(exif, "II*", 4) && memcmp(exif, "MM\0*", 4))) return;
    const bool big = exif[0] == 'M';
    size_t directory = read_integer(exif + 4, 4, big);
    if (directory > size - 2) return;
    size_t count = read_integer(exif + directory, 2, big), room = (size - directory - 2) / 12;
    // Dots an inch where no unit is given; 1 gives the pixels' aspect alone.
    uint32_t unit = 2;
    double resolution[2] = {};
    for (size_t i = 0; i < count && i < room; i++) {
        const uint8_t *entry = exif + directory + 2 + i * 12;
        uint32_t tag = read_integer(entry, 2, big), type = read_integer(entry + 2, 2, big);
        if (tag == 0x128 && type == 3) unit = read_integer(entry + 8, 2, big);
        if ((tag != 0x11a && tag != 0x11b) || type != 5) continue;
        // A fraction, kept apart from its entry.
        size_t value = read_integer(entry + 8, 4, big);
        if (value > size - 8) continue;
        uint32_t over = read_integer(exif + value + 4, 4, big);
        if (over) resolution[tag - 0x11a] = (double)read_integer(exif + value, 4, big) / over;
    }
    double scale = unit == 2 ? 1 : unit == 3 ? centimetres_an_inch : 0;
    found->dpi_x = resolution[0] * scale;
    found->dpi_y = resolution[1] * scale;
}

static header read_webp(cog_bytes file) {
    const uint8_t *bytes = file.ptr;
    // What the file says follows its first 8 bytes: one cut short gives nothing, since its EXIF may be what is gone.
    size_t end = read_integer(bytes + 4, 4, false);
    if (end > file.size - 8) return (header){};
    end += 8;
    header found = {};
    // Each chunk is its type, its data's length and its data, padded to an even length.
    for (size_t at = 12; at < end && end - at >= 8;) {
        const uint8_t *type = bytes + at, *data = bytes + at + 8;
        size_t length = read_integer(bytes + at + 4, 4, false);
        if (length > end - at - 8) break;
        if (!memcmp(type, "VP8X", 4) && length >= 10) {
            found.w = read_integer(data + 4, 3, false) + 1;
            found.h = read_integer(data + 7, 3, false) + 1;
        } else if (!memcmp(type, "VP8 ", 4) && length >= 10) {
            // The top 2 bits of a side are no part of it.
            found.w = read_integer(data + 6, 2, false) & 0x3fff;
            found.h = read_integer(data + 8, 2, false) & 0x3fff;
        } else if (!memcmp(type, "VP8L", 4) && length >= 5) {
            uint32_t sides = read_integer(data + 1, 4, false);
            found.w = (sides & 0x3fff) + 1;
            found.h = (sides >> 14 & 0x3fff) + 1;
        } else if (!memcmp(type, "EXIF", 4)) read_exif(data, length, &found);
        at += 8 + length + (length & 1);
    }
    return found;
}

// The design side of a side of pixels at dpi, 0 for none given.
static int32_t design_side(uint32_t pixels, double dpi) {
    double side = dpi > 0 ? round(pixels * design_dpi / dpi) : pixels;
    return side < 1 ? 1 : side > INT32_MAX ? INT32_MAX : (int32_t)side;
}

cog_size gfx_image_get_design_size(cog_bytes file) {
    static const uint8_t png[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, jpeg[] = {0xff, 0xd8, 0xff};
    if (!file.ptr) return (cog_size){};
    header found = {};
    if (file.size >= sizeof png && !memcmp(file.ptr, png, sizeof png)) found = read_png(file);
    else if (file.size >= sizeof jpeg && !memcmp(file.ptr, jpeg, sizeof jpeg)) found = read_jpeg(file);
    else if (file.size >= 12 && !memcmp(file.ptr, "RIFF", 4) && !memcmp((const char *)file.ptr + 8, "WEBP", 4))
        found = read_webp(file);
    if (!found.w || !found.h) return (cog_size){};
    return (cog_size){design_side(found.w, found.dpi_x), design_side(found.h, found.dpi_y)};
}
