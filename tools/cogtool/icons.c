// Icons from PNGs, for every platform cogtool bundles (architecture.md, Shipping: Icons), with stb_image, which
// decodes the PNGs, stb_image_resize2, which scales them, and stb_image_write, which encodes the icons a platform
// writes as PNGs. All three are compiled into cogtool alone, with internal linkage, in this file, where they are
// called, so a landscape's heights are read from a PNG here too. cog's own icon, cog-icon.png beside this file, is
// embedded.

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

#define STBIR_MALLOC(size, user_data) ((void)(user_data), allocate(size))
#define STBIR_FREE(block, user_data) ((void)(user_data), free(block))
#define STB_IMAGE_RESIZE_STATIC
#define STB_IMAGE_RESIZE_IMPLEMENTATION

// Each library's functions that cogtool does not call.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#include "stb_image_resize2.h"
#include "stb_image_write.h"
#pragma clang diagnostic pop

const char cog_icon_name[] = "cog's own icon";

static const uint8_t cog_icon[] = {
#embed "cog-icon.png"
};

// The whole file at path, from allocate, its size in *size; fails naming it.
static uint8_t *read_png(const char *path, size_t *size) {
    FILE *in = system_open(path, "rb");
    uint64_t length;
    if (!in || !system_size(in, &length)) fail("--icon %s: cannot read it: %s", path, system_error());
    if (length > INT32_MAX) fail("--icon %s: too large for a PNG of an icon", path);
    uint8_t *bytes = allocate((size_t)length);
    if (fread(bytes, 1, (size_t)length, in) != length || fgetc(in) != EOF)
        fail("--icon %s: cannot read it: %s", path, ferror(in) ? system_error() : "it changed while it was read");
    fclose(in);
    *size = (size_t)length;
    return bytes;
}

// Adds the PNG png, of size bytes, named name, failing naming it where it is not a square PNG.
static void add(icons *icons, const char *name, const uint8_t *png, size_t size) {
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (size < sizeof signature || memcmp(png, signature, sizeof signature) != 0) fail("--icon %s: not a PNG", name);
    if (size > INT32_MAX) fail("--icon %s: too large for a PNG of an icon", name);
    int width, height, channels;
    uint8_t *rgba = stbi_load_from_memory(png, (int)size, &width, &height, &channels, 4);
    if (!rgba) fail("--icon %s: not a PNG it can read: %s", name, stbi_failure_reason());
    if (width != height) fail("--icon %s: %dx%d px, not square", name, width, height);
    icons->sources = reallocate(icons->sources, (icons->count + 1) * sizeof *icons->sources);
    icons->sources[icons->count++] = (icon_source){name, {width, rgba}};
}

static int by_size(const void *a, const void *b) {
    int x = ((const icon_source *)a)->image.size, y = ((const icon_source *)b)->image.size;
    return (x > y) - (x < y);
}

icons icons_read(const char *const *paths, size_t count) {
    icons icons = {};
    if (count == 0) add(&icons, cog_icon_name, cog_icon, sizeof cog_icon);
    for (size_t i = 0; i < count; i++) {
        size_t size;
        uint8_t *png = read_png(paths[i], &size);
        add(&icons, paths[i], png, size);
        free(png);
    }
    qsort(icons.sources, icons.count, sizeof *icons.sources, by_size);
    for (size_t i = 1; i < icons.count; i++)
        if (icons.sources[i].image.size == icons.sources[i - 1].image.size)
            fail("--icon %s and %s: both %d px; give each size once", icons.sources[i - 1].name, icons.sources[i].name,
                 icons.sources[i].image.size);
    return icons;
}

// Warns that the size px icon is scaled up from source, unless it has been already.
static void warn_scaled_up(icons *icons, int size, const icon_source *source) {
    for (size_t i = 0; i < icons->warned_count; i++)
        if (icons->warned[i] == size) return;
    icons->warned = grow(icons->warned, &icons->warned_capacity, icons->warned_count, sizeof *icons->warned);
    icons->warned[icons->warned_count++] = size;
    fprintf(stderr,
            "cogtool: warning: the %d px icon is scaled up from %s, %d px, the largest --icon gives, and may look "
            "blurred\n",
            size, source->name, source->image.size);
}

image icons_make(icons *icons, int size) {
    const icon_source *source = &icons->sources[icons->count - 1];
    for (size_t i = 0; i < icons->count; i++)
        if (icons->sources[i].image.size >= size) {
            source = &icons->sources[i];
            break;
        }
    if (source->image.size < size) warn_scaled_up(icons, size, source);
    image made = {size, allocate((size_t)size * (size_t)size * 4)};
    if (source->image.size == size) {
        memcpy(made.rgba, source->image.rgba, (size_t)size * (size_t)size * 4);
        return made;
    }
    // In linear light, the colours weighted by their alpha, as stb_image_resize2's sRGB RGBA layout has it.
    int from = source->image.size;
    if (!stbir_resize(source->image.rgba, from, from, 0, made.rgba, size, size, 0, STBIR_RGBA,
                      STBIR_TYPE_UINT8_SRGB, STBIR_EDGE_CLAMP, STBIR_FILTER_CATMULLROM))
        fail("cannot scale %s to %d px", source->name, size);
    return made;
}

uint8_t *png_encode(image image, size_t *png_size) {
    int length;
    uint8_t *png = stbi_write_png_to_mem(image.rgba, image.size * 4, image.size, image.size, 4, &length);
    if (!png) fail("cannot encode the %d px icon as a PNG", image.size);
    *png_size = (size_t)length;
    return png;
}

uint16_t *png_read_grey_16(const char *path, uint32_t *width, uint32_t *height) {
    FILE *in = system_open(path, "rb");
    if (!in) fail("%s: cannot read it: %s", path, system_error());
    // The signature, then the header: its size, its name, the width, the height, a number's bits, the kind of colour.
    static const uint8_t start[16] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    uint8_t header[26];
    if (fread(header, 1, sizeof header, in) != sizeof header || memcmp(header, start, sizeof start) != 0)
        fail("%s: heights are read from .r16 and from a 16-bit grey PNG, and it is neither", path);
    // stb_image would stretch 8 bits to 16, and mix colours into a grey.
    if (header[24] != 16 || header[25] != 0)
        fail("%s: a PNG of %d-bit %s; heights are read from a 16-bit grey one", path, header[24],
             header[25] == 0 ? "grey" : header[25] == 4 ? "grey with alpha" : "colour");
    rewind(in);
    int columns, rows, channels;
    uint16_t *numbers = stbi_load_from_file_16(in, &columns, &rows, &channels, 1);
    if (!numbers) fail("%s: not a PNG it can read: %s", path, stbi_failure_reason());
    fclose(in);
    *width = (uint32_t)columns, *height = (uint32_t)rows;
    return numbers;
}
