// The grounds' images, made in code as files (bench.h), PNG and KTX2, so that nothing is downloaded or committed.
// stb_image_write packs the PNGs. A KTX2's blocks keep two colours each and the steps between them, as fast to draw as
// the best encoder's.

#include "bench.h"

#include <math.h>
#include <string.h>

#define STBIW_MALLOC(size) core_api->alloc(size)
#define STBIW_REALLOC(block, size) core_api->realloc((block), (size))
#define STBIW_FREE(block) core_api->free(block)
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION

// Its functions that are not called.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "stb_image_write.h"
#pragma clang diagnostic pop

enum { SIDE = 1024, MIP_COUNT = 11, PIXEL_COUNT = SIDE * SIDE, BLOCK_BYTES = 16 };

// ---- the images

// How high the ground stands at each pixel of its pattern, -1 to 1 or so.
static float *create_pattern(uint32_t ground) {
    float *pattern = core_api->alloc(PIXEL_COUNT * sizeof *pattern);
    const int period = 6 + (int)(ground % 5) * 2;
    for (int y = 0; y < SIDE; y++)
        for (int x = 0; x < SIDE; x++)
            pattern[y * SIDE + x] = noise_get_sum((float)(x * period) / SIDE, (float)(y * period) / SIDE, 8,
                                                  300 + ground * 16, period);
    return pattern;
}

static uint8_t make_byte(float value) {
    return (uint8_t)(cog_clamp(value, 0, 1) * 255 + .5f);
}

// RGBA8, opaque.
static void draw_map(ground_map map, uint32_t ground, const float *pattern, uint8_t *pixels) {
    for (int y = 0; y < SIDE; y++) {
        for (int x = 0; x < SIDE; x++, pixels += 4) {
            const float height = pattern[y * SIDE + x];
            cog_vec3 value = {1, .7f + .25f * height, 0}; // GROUND_METALLIC_ROUGHNESS
            if (map == GROUND_COLOR) {
                const float *color = ground_colors[ground], light = .9f + .4f * height;
                value = (cog_vec3){sqrtf(color[0] * light), sqrtf(color[1] * light), sqrtf(color[2] * light)};
            } else if (map == GROUND_NORMAL) {
                const float across = (pattern[y * SIDE + (x + 1) % SIDE] - height) * 30;
                const float down = (pattern[(y + 1) % SIDE * SIDE + x] - height) * 30;
                const cog_vec3 normal = cog_vec3_normalize((cog_vec3){-across, down, 1});
                value = (cog_vec3){normal.x / 2 + .5f, normal.y / 2 + .5f, normal.z / 2 + .5f};
            }
            pixels[0] = make_byte(value.x);
            pixels[1] = make_byte(value.y);
            pixels[2] = make_byte(value.z);
            pixels[3] = 255;
        }
    }
}

// ---- PNG

static cog_bytes create_png(const uint8_t *pixels) {
    uint8_t *colors = core_api->alloc(PIXEL_COUNT * 3); // with no alpha, as a ground's file is
    for (int i = 0; i < PIXEL_COUNT; i++) memcpy(&colors[i * 3], &pixels[i * 4], 3);
    int size;
    const uint8_t *file = stbi_write_png_to_mem(colors, SIDE * 3, SIDE, SIDE, 3, &size);
    core_api->free(colors);
    return (cog_bytes){file, (size_t)size};
}

// ---- KTX2

// A block of 4 x 4 pixels as two colours, each channel's least and greatest, and how far each pixel stands from the
// first to the second, in steps.
typedef struct block_steps {
    uint8_t least[4], greatest[4];
    uint32_t steps[16];
} block_steps;

static block_steps find_steps(const uint8_t *const *pixels, uint32_t last_step) {
    block_steps found = {.least = {255, 255, 255, 255}};
    for (int i = 0; i < 16; i++) {
        for (int channel = 0; channel < 4; channel++) {
            const uint8_t value = pixels[i][channel];
            if (value < found.least[channel]) found.least[channel] = value;
            if (value > found.greatest[channel]) found.greatest[channel] = value;
        }
    }
    uint32_t length = 0;
    for (int channel = 0; channel < 4; channel++) {
        const uint32_t range = found.greatest[channel] - found.least[channel];
        length += range * range;
    }
    for (int i = 0; length && i < 16; i++) {
        uint32_t along = 0;
        for (int channel = 0; channel < 4; channel++)
            along += (uint32_t)(pixels[i][channel] - found.least[channel]) *
                     (uint32_t)(found.greatest[channel] - found.least[channel]);
        found.steps[i] = (along * last_step + length / 2) / length;
    }
    return found;
}

// Sets count bits of a block from place on, the lowest first.
static void set_bits(uint8_t block[BLOCK_BYTES], uint32_t place, uint32_t bits, uint32_t count) {
    for (uint32_t i = 0; i < count; i++, place++)
        block[place / 8] |= (uint8_t)((bits >> i & 1) << place % 8);
}

// BC7's mode 6: two colours of 7 bits a channel and one more for all of it, and 16 steps.
static void encode_bc7(const uint8_t *const *pixels, uint8_t block[BLOCK_BYTES]) {
    block_steps found = find_steps(pixels, 15);
    // The first pixel's step has no highest bit, so it must be on the first colour's side.
    const bool is_turned = found.steps[0] > 7;
    const uint8_t *first = is_turned ? found.greatest : found.least, *second = is_turned ? found.least : found.greatest;
    set_bits(block, 0, 1 << 6, 7);
    for (uint32_t channel = 0; channel < 4; channel++) {
        set_bits(block, 7 + channel * 14, first[channel] >> 1, 7);
        set_bits(block, 14 + channel * 14, second[channel] >> 1, 7);
    }
    set_bits(block, 63, is_turned ? 1 : 0, 1);
    set_bits(block, 64, is_turned ? 0 : 1, 1);
    for (uint32_t i = 0, place = 65; i < 16; i++) {
        set_bits(block, place, is_turned ? 15 - found.steps[i] : found.steps[i], i ? 4 : 3);
        place += i ? 4 : 3;
    }
}

// ASTC's: two colours of 8 bits a channel, and 4 steps, written from the block's end back.
static void encode_astc(const uint8_t *const *pixels, uint8_t block[BLOCK_BYTES]) {
    const block_steps found = find_steps(pixels, 3);
    set_bits(block, 0, 0x42, 11); // a step of 2 bits for each of 4 x 4 pixels
    set_bits(block, 13, 12, 4);   // two colours of RGBA, as they are
    for (uint32_t channel = 0; channel < 4; channel++) {
        set_bits(block, 17 + channel * 16, found.least[channel], 8);
        set_bits(block, 25 + channel * 16, found.greatest[channel], 8);
    }
    for (uint32_t i = 0; i < 16; i++) {
        set_bits(block, 127 - i * 2, found.steps[i] & 1, 1);
        set_bits(block, 126 - i * 2, found.steps[i] >> 1, 1);
    }
}

static uint8_t *encode_blocks(uint8_t *at, const uint8_t *pixels, int side, cog_gfx_format format) {
    for (int y = 0; y < side; y += 4) {
        for (int x = 0; x < side; x += 4, at += BLOCK_BYTES) {
            const uint8_t *block[16];
            for (int i = 0; i < 16; i++) block[i] = &pixels[((y + i / 4) % side * side + (x + i % 4) % side) * 4];
            memset(at, 0, BLOCK_BYTES);
            if (format == COG_GFX_FORMAT_BC7) encode_bc7(block, at);
            else encode_astc(block, at);
        }
    }
    return at;
}

// Each pixel the mean of 4, in the place of those.
static void halve_pixels(uint8_t *pixels, int side) {
    uint8_t *half = pixels;
    for (int y = 0; y < side; y += 2)
        for (int x = 0; x < side; x += 2)
            for (int channel = 0; channel < 4; channel++) {
                const uint8_t *above = &pixels[(y * side + x) * 4 + channel], *below = above + side * 4;
                *half++ = (uint8_t)((above[0] + above[4] + below[0] + below[4] + 2) / 4);
            }
}

static void put_little_endian(uint8_t *at, uint64_t value, int count) {
    for (int i = 0; i < count; i++) at[i] = (uint8_t)(value >> i * 8);
}

// Spoils pixels.
static cog_bytes create_ktx2(uint8_t *pixels, cog_gfx_format format) {
    static const uint8_t identifier[12] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, '\r', '\n', 0x1a, '\n'};
    enum { FORMAT = 12, WIDTH = 20, HEIGHT = 24, FACES = 36, LEVELS = 40, INDEX = 80, ENTRY = 24 };
    const size_t largest = PIXEL_COUNT; // the bytes of mip 0, one a pixel
    uint8_t *file = core_api->alloc_zero(INDEX + ENTRY * MIP_COUNT + largest * 4 / 3 + MIP_COUNT * BLOCK_BYTES);
    uint8_t *at = file + INDEX + ENTRY * MIP_COUNT;
    memcpy(file, identifier, sizeof identifier);
    put_little_endian(file + FORMAT, format == COG_GFX_FORMAT_BC7 ? 145 : 157, 4); // Vulkan's numbers
    put_little_endian(file + FORMAT + 4, 1, 4);
    put_little_endian(file + WIDTH, SIDE, 4);
    put_little_endian(file + HEIGHT, SIDE, 4);
    put_little_endian(file + FACES, 1, 4);
    put_little_endian(file + LEVELS, MIP_COUNT, 4);
    for (int mip = 0; mip < MIP_COUNT; mip++) {
        uint8_t *const entry = file + INDEX + mip * ENTRY, *const end = encode_blocks(at, pixels, SIDE >> mip, format);
        put_little_endian(entry, (uint64_t)(at - file), 8);
        put_little_endian(entry + 8, (uint64_t)(end - at), 8);
        put_little_endian(entry + 16, (uint64_t)(end - at), 8);
        at = end;
        if (mip + 1 < MIP_COUNT) halve_pixels(pixels, SIDE >> mip);
    }
    return (cog_bytes){file, (size_t)(at - file)};
}

// ---- the files

typedef struct file_making {
    ground_files files;
    bool is_png;
    cog_gfx_format format;
} file_making;

static bool make_files_of_ground(void *payload, uint32_t ground) {
    file_making *making = payload;
    float *pattern = create_pattern(ground);
    uint8_t *pixels = core_api->alloc(PIXEL_COUNT * 4);
    for (ground_map map = 0; map < GROUND_MAP_COUNT; map++) {
        draw_map(map, ground, pattern, pixels);
        making->files.images[map][ground] = making->is_png ? create_png(pixels) : create_ktx2(pixels, making->format);
    }
    core_api->free(pixels);
    core_api->free(pattern);
    return true;
}

ground_files create_ground_files(bool is_png, cog_gfx_format format) {
    file_making making = {.is_png = is_png, .format = format};
    run_items(make_files_of_ground, &making, GROUND_COUNT);
    return making.files;
}

void free_ground_files(ground_files *files) {
    for (ground_map map = 0; map < GROUND_MAP_COUNT; map++)
        for (uint32_t ground = 0; ground < GROUND_COUNT; ground++)
            core_api->free((void *)files->images[map][ground].ptr);
    *files = (ground_files){0};
}
