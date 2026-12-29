// KTX2s of one compressed image, whose blocks and mips are copied out of the file as they are, on every target: nothing
// is decoded, on the web by the browser neither (architecture.md, Decoders). What the file says of sRGB is not told:
// the format given is the linear one, and whoever uses the image says whether it is colour. Its data format descriptor
// and its metadata are not read, an orientation other than rows from the top among them.

#include "core/api.h"
#include "decoder/decoder.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// Where a file holds what is read of it: the header's fields, 4 bytes each, and the level index after them, for each mip,
// the largest first, its offset and its length, 8 bytes each, and a length nothing here needs.
enum {
    VK_FORMAT = 12,
    PIXEL_WIDTH = 20,
    PIXEL_HEIGHT = 24,
    PIXEL_DEPTH = 28,
    LAYER_COUNT = 32,
    FACE_COUNT = 36,
    LEVEL_COUNT = 40,
    SUPERCOMPRESSION_SCHEME = 44,
    LEVEL_INDEX = 80,
    LEVEL_ENTRY_SIZE = 24,
};

// The values of vkFormat taken, from first to last those of one format, and its blocks: BC1's are without alpha and
// with it, each linear and sRGB, both read as WebGPU's one form, with 1 bit of it.
typedef struct block_format {
    uint32_t first, last;
    cog_gfx_format format;
    uint32_t block; // a side, in pixels
    uint32_t block_bytes;
} block_format;

static const block_format block_formats[] = {
    {131, 134, COG_GFX_FORMAT_BC1, 4, 8},       {139, 139, COG_GFX_FORMAT_BC4, 4, 8},
    {141, 141, COG_GFX_FORMAT_BC5, 4, 16},      {145, 146, COG_GFX_FORMAT_BC7, 4, 16},
    {157, 158, COG_GFX_FORMAT_ASTC_4X4, 4, 16}, {165, 166, COG_GFX_FORMAT_ASTC_6X6, 6, 16},
    {171, 172, COG_GFX_FORMAT_ASTC_8X8, 8, 16},
};

static const block_format *find_block_format(uint32_t vk_format) {
    for (size_t i = 0; i < sizeof block_formats / sizeof *block_formats; i++)
        if (vk_format >= block_formats[i].first && vk_format <= block_formats[i].last) return &block_formats[i];
    return nullptr;
}

// The file's numbers are little-endian, as every target is.
static uint32_t read_u32(cog_bytes file, size_t at) {
    uint32_t value;
    memcpy(&value, (const uint8_t *)file.ptr + at, sizeof value);
    return value;
}

static uint64_t read_u64(cog_bytes file, size_t at) {
    uint64_t value;
    memcpy(&value, (const uint8_t *)file.ptr + at, sizeof value);
    return value;
}

// The format of the one 2D image the file's header, whole, is of, with its size: NULL, with why, where cog takes no such
// image.
static const block_format *read_header(cog_bytes file, cog_size *size, char why[COG_DECODER_WHY_SIZE]) {
    static const char *const schemes[] = {"none", "BasisLZ", "zstd", "zlib"};
    const uint32_t scheme = read_u32(file, SUPERCOMPRESSION_SCHEME), vk_format = read_u32(file, VK_FORMAT);
    const uint32_t width = read_u32(file, PIXEL_WIDTH), height = read_u32(file, PIXEL_HEIGHT);
    const uint32_t depth = read_u32(file, PIXEL_DEPTH), layers = read_u32(file, LAYER_COUNT);
    const uint32_t faces = read_u32(file, FACE_COUNT);
    const block_format *format = find_block_format(vk_format);
    if (scheme)
        snprintf(why, COG_DECODER_WHY_SIZE, "its supercompressionScheme is %" PRIu32 ", %s, and cog takes it with none",
                 scheme, scheme < sizeof schemes / sizeof *schemes ? schemes[scheme] : "unknown");
    else if (!format)
        snprintf(why, COG_DECODER_WHY_SIZE,
                 "its vkFormat is %" PRIu32 "%s, and cog takes BC1, BC4, BC5, BC7 and ASTC 4x4, 6x6 and 8x8 alone",
                 vk_format, vk_format ? "" : ", as Basis Universal's is");
    else if (depth)
        snprintf(why, COG_DECODER_WHY_SIZE, "it is 3D, of %" PRIu32 " slices, and cog takes one 2D image", depth);
    else if (layers > 1)
        snprintf(why, COG_DECODER_WHY_SIZE, "it has %" PRIu32 " layers, and cog takes one 2D image", layers);
    else if (faces != 1)
        snprintf(why, COG_DECODER_WHY_SIZE, "it has %" PRIu32 " faces, and cog takes one 2D image", faces);
    else if (!width || !height || width > INT32_MAX || height > INT32_MAX)
        snprintf(why, COG_DECODER_WHY_SIZE, "its size is {%" PRIu32 ", %" PRIu32 "}, a side 0 or too large", width,
                 height);
    else if (width % format->block || height % format->block)
        snprintf(why, COG_DECODER_WHY_SIZE,
                 "its size {%" PRIu32 ", %" PRIu32 "} is not whole %" PRIu32 "x%" PRIu32 " blocks", width, height,
                 format->block, format->block);
    else {
        *size = (cog_size){(int32_t)width, (int32_t)height};
        return format;
    }
    return nullptr;
}

// The bytes of mip in format's blocks, of an image of size: no more than 2^62, for sides up to INT32_MAX.
static uint64_t count_mip_bytes(const block_format *format, cog_size size, uint32_t mip) {
    const uint32_t w = (uint32_t)size.w >> mip, h = (uint32_t)size.h >> mip;
    const uint64_t across = ((w ? w : 1) + format->block - 1) / format->block;
    const uint64_t down = ((h ? h : 1) + format->block - 1) / format->block;
    return across * down * format->block_bytes;
}

// Whether each of the image's mips is whole, in the file and as large as its size makes it, with why if not; and the
// bytes of them all.
static bool finds_mips(cog_bytes file, const block_format *format, const cog_decoded_image *image, uint64_t *total,
                       char why[COG_DECODER_WHY_SIZE]) {
    *total = 0;
    for (uint32_t mip = 0; mip < image->mip_count; mip++) {
        const size_t entry = LEVEL_INDEX + mip * LEVEL_ENTRY_SIZE;
        const uint64_t offset = read_u64(file, entry), length = read_u64(file, entry + 8);
        const uint64_t expected = count_mip_bytes(format, image->size, mip);
        if (length != expected) {
            snprintf(why, COG_DECODER_WHY_SIZE, "its mip %" PRIu32 " is %" PRIu64 " bytes, not the %" PRIu64 " of its size",
                     mip, length, expected);
            return false;
        }
        if (offset > file.size || length > file.size - offset) {
            snprintf(why, COG_DECODER_WHY_SIZE,
                     "its mip %" PRIu32 ", %" PRIu64 " bytes at %" PRIu64 ", leaves the file's %zu", mip, length, offset,
                     file.size);
            return false;
        }
        *total += length;
    }
    // Apart from each other, all fit in the file at once, so their sum fits a size_t.
    if (*total <= file.size) return true;
    snprintf(why, COG_DECODER_WHY_SIZE, "its mips overlap: they are %" PRIu64 " bytes of the file's %zu", *total,
             file.size);
    return false;
}

static cog_decoder_answer read_ktx2(void *, cog_bytes file, cog_decoded_image *image) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_KTX2) return COG_DECODER_NOT_MINE;
    if (file.size < LEVEL_INDEX) {
        snprintf(image->why, sizeof image->why, "it is cut short in its header, at %zu bytes", file.size);
        return COG_DECODER_BROKEN;
    }
    cog_size size;
    const block_format *format = read_header(file, &size, image->why);
    if (!format) return COG_DECODER_BROKEN;
    // 0 asks a loader to make the mips, and cog makes none in these formats.
    const uint32_t levels = read_u32(file, LEVEL_COUNT), mips = levels ? levels : 1;
    const uint32_t longest = (uint32_t)(size.w > size.h ? size.w : size.h);
    if (mips > 31 || !(longest >> (mips - 1))) {
        snprintf(image->why, sizeof image->why,
                 "it has %" PRIu32 " mips, more than a full chain of its size {%" PRId32 ", %" PRId32 "}", mips, size.w,
                 size.h);
        return COG_DECODER_BROKEN;
    }
    if (file.size < LEVEL_INDEX + mips * LEVEL_ENTRY_SIZE) {
        snprintf(image->why, sizeof image->why, "it is cut short in the index of its mips, at %zu bytes", file.size);
        return COG_DECODER_BROKEN;
    }
    image->size = size;
    image->format = format->format;
    image->mip_count = mips;
    uint64_t total;
    if (!finds_mips(file, format, image, &total, image->why)) return COG_DECODER_BROKEN;
    image->data_size = (size_t)total;
    image->data = core_api->alloc(image->data_size);
    uint8_t *to = image->data;
    for (uint32_t mip = 0; mip < mips; mip++) {
        const size_t entry = LEVEL_INDEX + mip * LEVEL_ENTRY_SIZE, length = (size_t)read_u64(file, entry + 8);
        memcpy(to, (const uint8_t *)file.ptr + (size_t)read_u64(file, entry), length);
        to += length;
    }
    return COG_DECODER_DONE;
}

static bool read_ktx2_header(cog_bytes file, cog_decoder_image_header *header) {
    if (cog_decoder_find_image_format(file) != COG_DECODER_IMAGE_KTX2 || file.size < LEVEL_INDEX) return false;
    cog_size size;
    char why[COG_DECODER_WHY_SIZE];
    const block_format *format = read_header(file, &size, why);
    if (!format) return false;
    const uint32_t levels = read_u32(file, LEVEL_COUNT), mips = levels ? levels : 1;
    uint64_t bytes = 0;
    // Its blocks are copied out of the file, so they are no more than it holds, whatever it tells.
    for (uint32_t mip = 0; mip < mips && mip < 31 && bytes < file.size; mip++)
        bytes += count_mip_bytes(format, size, mip);
    *header = (cog_decoder_image_header){.size = size,
                                         .format = format->format,
                                         .mip_count = mips,
                                         .bytes = bytes < file.size ? bytes : file.size};
    return true;
}

static cog_registered_image_decoder ktx2_decoder = {.decoder = {.name = "KTX2", .read = read_ktx2},
                                                    .read_header = read_ktx2_header};

void cog_decoder_register_ktx2(void) {
    cog_decoder_register_builtin_image(&ktx2_decoder);
}
