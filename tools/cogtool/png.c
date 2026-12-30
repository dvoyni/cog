// PNGs read and written, for icons (icons.c) and for a landscape's heights, splat maps and colour picture
// (landscape.c), with stb_image, which decodes them, and stb_image_write, which encodes them. Both are compiled into
// cogtool alone, with internal linkage, in this file, where they are called. Neither multiplies colours by alpha.

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#define STBI_MALLOC(size) allocate(size)
#define STBI_REALLOC(block, size) reallocate((block), (size))
#define STBI_FREE(block) free(block)
#define STBI_ONLY_PNG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION

#define STBIW_MALLOC(size) allocate(size)
#define STBIW_REALLOC(block, size) reallocate((block), (size))
#define STBIW_FREE(block) free(block)
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION

// Each library's functions that cogtool does not call.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#include "stb_image_write.h"
#pragma clang diagnostic pop

// The kinds of colour of a PNG's header.
enum : uint8_t { png_grey = 0, png_rgb = 2, png_palette = 3, png_grey_alpha = 4, png_rgba = 6 };

// What a PNG's header says of its numbers.
typedef struct png_format {
    uint8_t bits, color; // of each number, and a kind above
} png_format;

uint8_t *png_decode_rgba(const uint8_t *png, size_t size, int *width, int *height, const char **problem) {
    int channels;
    uint8_t *rgba = stbi_load_from_memory(png, (int)size, width, height, &channels, 4);
    *problem = rgba ? nullptr : stbi_failure_reason();
    return rgba;
}

uint8_t *png_encode_picture(picture pixels, size_t *png_size) {
    int length;
    uint8_t *png = stbi_write_png_to_mem(pixels.samples, (ptrdiff_t)pixels.width * pixels.channels, (int)pixels.width,
                                         (int)pixels.depth, (int)pixels.channels, &length);
    *png_size = png ? (size_t)length : 0;
    return png;
}

// Opens the PNG at path, its header read into *format; fails where it is none, saying what is read, wanted.
static FILE *open_png(const char *path, const char *wanted, png_format *format) {
    FILE *in = system_open(path, "rb");
    if (!in) fail("%s: cannot read it: %s", path, system_error());
    // The signature, then the header: its size, its name, the width, the height, a number's bits, the kind of colour.
    static const uint8_t start[16] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    uint8_t header[26];
    if (fread(header, 1, sizeof header, in) != sizeof header || memcmp(header, start, sizeof start) != 0)
        fail("%s: not a PNG; %s", path, wanted);
    rewind(in);
    *format = (png_format){header[24], header[25]};
    return in;
}

// Fails for a PNG of another format than is read, wanted.
[[noreturn]] static void refuse_format(const char *path, const char *wanted, png_format format) {
    static const char *const names[] = {[png_grey] = "grey", [png_rgb] = "RGB", [png_palette] = "palette",
                                        [png_grey_alpha] = "grey with alpha", [png_rgba] = "RGBA"};
    const char *name = format.color <= png_rgba ? names[format.color] : nullptr;
    fail("%s: a PNG of %d-bit %s; %s", path, format.bits, name ? name : "colour", wanted);
}

uint16_t *png_read_grey_16(const char *path, uint32_t *width, uint32_t *depth) {
    static const char wanted[] = "heights are read from .r16 and from a 16-bit grey PNG";
    png_format format;
    FILE *in = open_png(path, wanted, &format);
    // stb_image would stretch 8 bits to 16, and mix colours into a grey.
    if (format.bits != 16 || format.color != png_grey) refuse_format(path, wanted, format);
    int columns, rows, channels;
    uint16_t *numbers = stbi_load_from_file_16(in, &columns, &rows, &channels, 1);
    if (!numbers) fail("%s: not a PNG it can read: %s", path, stbi_failure_reason());
    fclose(in);
    *width = (uint32_t)columns, *depth = (uint32_t)rows;
    return numbers;
}

// Reads in, opened at path, into as many channels as asked, or its own for 0, and closes it.
static picture read_picture(FILE *in, const char *path, int asked) {
    int width, depth, channels;
    uint8_t *samples = stbi_load_from_file(in, &width, &depth, &channels, asked);
    if (!samples) fail("%s: not a PNG it can read: %s", path, stbi_failure_reason());
    fclose(in);
    return (picture){(uint32_t)width, (uint32_t)depth, (uint32_t)(asked ? asked : channels), samples};
}

picture png_read_weights(const char *path) {
    static const char wanted[] = "a splat map is read from an 8-bit RGB or RGBA one";
    png_format format;
    FILE *in = open_png(path, wanted, &format);
    if (format.bits != 8 || (format.color != png_rgb && format.color != png_rgba)) refuse_format(path, wanted, format);
    // As many as it has, so that a colour an RGB one names as transparent is no fourth weight.
    return read_picture(in, path, format.color == png_rgba ? 4 : 3);
}

picture png_read_colors(const char *path) {
    static const char wanted[] = "a colour picture is read from an 8-bit one";
    png_format format;
    FILE *in = open_png(path, wanted, &format);
    if (format.bits > 8) refuse_format(path, wanted, format); // stb_image would round it
    return read_picture(in, path, 0);
}
