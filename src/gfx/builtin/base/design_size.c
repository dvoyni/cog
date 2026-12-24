// The design size a PNG or JPEG file gives (api.md, Atlases; architecture.md, Graphics, Atlases): its pixels and its
// DPI, read from its header by walking a PNG's chunks up to its pixels, or a JPEG's segments up to its scan.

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
    if (!found.w || !found.h) return (cog_size){};
    return (cog_size){design_side(found.w, found.dpi_x), design_side(found.h, found.dpi_y)};
}
