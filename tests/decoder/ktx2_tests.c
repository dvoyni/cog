// cog's decoder of KTX2s, through the public calls alone (api.md, decoder; architecture.md, Decoders): the blocks and the
// mips of files written here and of a real encoder's, given as they are; what it refuses, with the reason; and files
// whose offsets and sizes lie, or that are cut anywhere, read no further than their end. Each test runs in a child that
// registers the decoder itself.

#include "decoder/reads.h"
#include "gfx/ktx2.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static void compose_ktx2(void) {
    compose_core();
    cog_decoder_register_ktx2();
}

// ---- Read

// Reads file, done at once on every target, checking what its image is.
static void read_blocks(cog_bytes file, cog_gfx_format format, int32_t width, int32_t height, uint32_t mips,
                        cog_decoded_image *image) {
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_image(file, image));
    CHECK_EQ_INT(width, image->size.w);
    CHECK_EQ_INT(height, image->size.h);
    CHECK_EQ_INT(format, image->format);
    CHECK_EQ_UINT(mips, image->mip_count);
    CHECK_EQ_UINT(0, image->browser_image);
    CHECK(cog_decoder_take_pixels(image));
    CHECK_EQ_STR("", image->why);
}

// The format an sRGB form's blocks are of, as the enum lists each after its linear one.
static cog_gfx_format linear_of(const compressed_format *format) {
    return format->plain == COG_GFX_FORMAT_RGBA8_SRGB ? format->format - 1 : format->format;
}

TEST_CHILD(reads_every_format) {
    compose_ktx2();
    for (uint32_t i = 0; i < compressed_format_count; i++) {
        const compressed_format *format = &compressed_formats[i];
        const int32_t side = 2 * format->block;
        // Apart in the file and the smallest first, and one after another in what is read, the largest first.
        uint8_t blocks[6 * 16];
        for (int32_t at = 0; at < 4; at++)
            make_block(format, block_colour_at(0, at % 2, at / 2), blocks + (size_t)at * format->block_bytes);
        for (uint32_t mip = 1; mip < 3; mip++)
            make_block(format, block_colour_at(mip, 0, 0), blocks + (size_t)(3 + mip) * format->block_bytes);
        for (uint32_t mips = 1; mips <= 3; mips++) {
            ktx2_file file = make_ktx2(format, mips);
            cog_decoded_image image = {};
            read_blocks(ktx2_bytes(&file), linear_of(format), side, side, mips, &image);
            CHECK_EQ_UINT((size_t)(3 + mips) * format->block_bytes, image.data_size);
            // Copied: the file may go.
            memset(&file, 0, sizeof file);
            CHECK(!memcmp(image.data, blocks, image.data_size));
            cog_decoder_release_image(&image);
        }
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(a_ktx2_of_each_format_gives_its_blocks_and_its_mips_the_largest_first_never_as_an_srgb_form) {
    SPAWN_SILENT(reads_every_format);
}

// The bytes of a mip of a real encoder's file, from what ktx info says of both: three mips, at 336, 272 and 256.
static void check_real(cog_bytes file, cog_gfx_format format, int32_t side) {
    cog_decoded_image image = {};
    read_blocks(file, format, side, side, 3, &image);
    CHECK_EQ_UINT(256 + 64 + 16, image.data_size);
    const uint8_t *bytes = file.ptr;
    CHECK(!memcmp(image.data, bytes + 336, 256));
    CHECK(!memcmp(image.data + 256, bytes + 272, 64));
    CHECK(!memcmp(image.data + 256 + 64, bytes + 256, 16));
    cog_decoder_release_image(&image);
}

TEST_CHILD(reads_real_files) {
    compose_ktx2();
    check_real(COG_BYTES(quadrants_bc7_ktx2), COG_GFX_FORMAT_BC7, 16);
    check_real(COG_BYTES(quadrants_astc_ktx2), COG_GFX_FORMAT_ASTC_6X6, 24);
}

TEST(a_real_encoders_ktx2s_give_their_blocks_and_mips) {
    SPAWN_SILENT(reads_real_files);
}

TEST_CHILD(reads_other_values) {
    compose_ktx2();
    cog_decoded_image image = {};
    // BC1 without alpha, linear and sRGB.
    for (uint32_t vk_format = 131; vk_format <= 132; vk_format++) {
        ktx2_file file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_BC1), 1);
        put_ktx2(&file, KTX2_VK_FORMAT, 4, vk_format);
        read_blocks(ktx2_bytes(&file), COG_GFX_FORMAT_BC1, 8, 8, 1, &image);
        cog_decoder_release_image(&image);
    }
    // No level, which asks for mips to be made, one layer, and an image wider than tall.
    ktx2_file file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_ASTC_6X6), 1);
    put_ktx2(&file, KTX2_LEVEL_COUNT, 4, 0);
    put_ktx2(&file, KTX2_LAYER_COUNT, 4, 1);
    put_ktx2(&file, KTX2_PIXEL_WIDTH, 4, 24);
    put_ktx2(&file, KTX2_PIXEL_HEIGHT, 4, 6);
    read_blocks(ktx2_bytes(&file), COG_GFX_FORMAT_ASTC_6X6, 24, 6, 1, &image);
    CHECK_EQ_UINT(4 * 16, image.data_size);
    cog_decoder_release_image(&image);
}

TEST(bc1_without_alpha_no_level_count_and_one_layer_read_as_bc1_one_mip_and_one_image) {
    SPAWN_SILENT(reads_other_values);
}

// ---- Refused

static void check_refused(cog_bytes file, const char *why) {
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image(file, &image));
    CHECK_EQ_STR(why, image.why);
    CHECK(!image.data && !image.data_size && !image.mip_count && !image.size.w && !image.decoder);
}

// A field of a file made of two blocks by two of BC7 with 3 mips, set to value, and why the file is then refused.
typedef struct changed_field {
    size_t at, bytes;
    uint64_t value;
    const char *why;
} changed_field;

static void check_changed(const changed_field *fields, size_t count) {
    for (size_t i = 0; i < count; i++) {
        ktx2_file file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_BC7), 3);
        put_ktx2(&file, fields[i].at, fields[i].bytes, fields[i].value);
        check_refused(ktx2_bytes(&file), fields[i].why);
    }
}

#define COUNT(array) (sizeof(array) / sizeof *(array))
#define TAKEN ", and cog takes BC1, BC4, BC5, BC7 and ASTC 4x4, 6x6 and 8x8 alone"

TEST_CHILD(refuses_other_images) {
    compose_ktx2();
    static const changed_field fields[] = {
        {KTX2_VK_FORMAT, 4, 0, "its vkFormat is 0, as Basis Universal's is" TAKEN},
        {KTX2_VK_FORMAT, 4, 37, "its vkFormat is 37" TAKEN},   // RGBA8
        {KTX2_VK_FORMAT, 4, 130, "its vkFormat is 130" TAKEN}, // around each of those taken
        {KTX2_VK_FORMAT, 4, 135, "its vkFormat is 135" TAKEN},
        {KTX2_VK_FORMAT, 4, 137, "its vkFormat is 137" TAKEN}, // BC3
        {KTX2_VK_FORMAT, 4, 140, "its vkFormat is 140" TAKEN}, // BC4, signed
        {KTX2_VK_FORMAT, 4, 142, "its vkFormat is 142" TAKEN}, // BC5, signed
        {KTX2_VK_FORMAT, 4, 144, "its vkFormat is 144" TAKEN}, // BC6H
        {KTX2_VK_FORMAT, 4, 147, "its vkFormat is 147" TAKEN}, // ETC2
        {KTX2_VK_FORMAT, 4, 159, "its vkFormat is 159" TAKEN}, // ASTC 5x4
        {KTX2_VK_FORMAT, 4, 167, "its vkFormat is 167" TAKEN}, // ASTC 8x5
        {KTX2_VK_FORMAT, 4, 173, "its vkFormat is 173" TAKEN}, // ASTC 10x5
        {KTX2_PIXEL_DEPTH, 4, 2, "it is 3D, of 2 slices, and cog takes one 2D image"},
        {KTX2_LAYER_COUNT, 4, 2, "it has 2 layers, and cog takes one 2D image"},
        {KTX2_FACE_COUNT, 4, 6, "it has 6 faces, and cog takes one 2D image"},
        {KTX2_FACE_COUNT, 4, 0, "it has 0 faces, and cog takes one 2D image"},
        {KTX2_PIXEL_WIDTH, 4, 0, "its size is {0, 8}, a side 0 or too large"},
        {KTX2_PIXEL_HEIGHT, 4, 0, "its size is {8, 0}, a side 0 or too large"}, // 1D
        {KTX2_PIXEL_HEIGHT, 4, 0x80000000, "its size is {8, 2147483648}, a side 0 or too large"},
        {KTX2_PIXEL_WIDTH, 4, 10, "its size {10, 8} is not whole 4x4 blocks"},
        {KTX2_PIXEL_HEIGHT, 4, 7, "its size {8, 7} is not whole 4x4 blocks"},
        {KTX2_LEVEL_COUNT, 4, 5, "it has 5 mips, more than a full chain of its size {8, 8}"},
        {KTX2_LEVEL_COUNT, 4, UINT32_MAX, "it has 4294967295 mips, more than a full chain of its size {8, 8}"},
        {KTX2_SUPERCOMPRESSION_SCHEME, 4, 3, "its supercompressionScheme is 3, zlib, and cog takes it with none"},
        {KTX2_SUPERCOMPRESSION_SCHEME, 4, 9, "its supercompressionScheme is 9, unknown, and cog takes it with none"},
    };
    check_changed(fields, COUNT(fields));
    check_refused(COG_BYTES(quadrants_zstd_ktx2), "its supercompressionScheme is 2, zstd, and cog takes it with none");
    check_refused(COG_BYTES(quadrants_basis_ktx2),
                  "its supercompressionScheme is 1, BasisLZ, and cog takes it with none");
    // Whole blocks are the format's own.
    ktx2_file file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_ASTC_6X6), 1);
    put_ktx2(&file, KTX2_PIXEL_WIDTH, 4, 16);
    check_refused(ktx2_bytes(&file), "its size {16, 12} is not whole 6x6 blocks");
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(a_ktx2_of_another_format_of_more_than_one_image_off_whole_blocks_or_supercompressed_is_broken_with_why) {
    SPAWN_SILENT(refuses_other_images);
}

// ---- Offsets and sizes that lie

// A mip's entry in the index, and in it the length after the offset.
#define ENTRY(mip) (KTX2_LEVEL_INDEX + (mip) * KTX2_LEVEL_ENTRY)
#define LENGTH(mip) (ENTRY(mip) + KTX2_LEVEL_LENGTH)

TEST_CHILD(refuses_lies) {
    compose_ktx2();
    // The file is 296 bytes: 152 of header and index, and its mips of 16, 16 and 64, each after 16.
    CHECK_EQ_UINT(296, make_ktx2(find_compressed_format(COG_GFX_FORMAT_BC7), 3).size);
    static const changed_field fields[] = {
        {ENTRY(0), 8, 233, "its mip 0, 64 bytes at 233, leaves the file's 296"}, // by one byte
        {ENTRY(0), 8, 296, "its mip 0, 64 bytes at 296, leaves the file's 296"},
        {ENTRY(2), 8, 1000, "its mip 2, 16 bytes at 1000, leaves the file's 296"},
        // Offsets whose sum with the length wraps in 32 bits, and in 64.
        {ENTRY(1), 8, 0xfffffff8, "its mip 1, 16 bytes at 4294967288, leaves the file's 296"},
        {ENTRY(1), 8, 0x100000000, "its mip 1, 16 bytes at 4294967296, leaves the file's 296"},
        {ENTRY(1), 8, UINT64_MAX - 7, "its mip 1, 16 bytes at 18446744073709551608, leaves the file's 296"},
        {LENGTH(0), 8, 65, "its mip 0 is 65 bytes, not the 64 of its size"},
        {LENGTH(1), 8, 0, "its mip 1 is 0 bytes, not the 16 of its size"},
        {LENGTH(2), 8, UINT64_MAX, "its mip 2 is 18446744073709551615 bytes, not the 16 of its size"},
        {LENGTH(2), 8, 0x100000010, "its mip 2 is 4294967312 bytes, not the 16 of its size"},
    };
    check_changed(fields, COUNT(fields));

    // The largest size there is, whose bytes pass 32 bits, and lengths that agree with it.
    ktx2_file file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_BC7), 1);
    put_ktx2(&file, KTX2_PIXEL_WIDTH, 4, 0x7ffffffc);
    put_ktx2(&file, KTX2_PIXEL_HEIGHT, 4, 0x7ffffffc);
    check_refused(ktx2_bytes(&file), "its mip 0 is 64 bytes, not the 4611686001247518736 of its size");
    put_ktx2(&file, LENGTH(0), 8, 4611686001247518736);
    check_refused(ktx2_bytes(&file), "its mip 0, 4611686001247518736 bytes at 120, leaves the file's 184");
    // 65536 by 65536: exactly 2^32 bytes, 0 in 32 bits.
    put_ktx2(&file, KTX2_PIXEL_WIDTH, 4, 65536);
    put_ktx2(&file, KTX2_PIXEL_HEIGHT, 4, 65536);
    put_ktx2(&file, LENGTH(0), 8, 0);
    check_refused(ktx2_bytes(&file), "its mip 0 is 0 bytes, not the 4294967296 of its size");

    // Every mip in the file, but over each other: more bytes than the file has.
    file = make_ktx2(find_compressed_format(COG_GFX_FORMAT_BC7), 3);
    put_ktx2(&file, KTX2_PIXEL_HEIGHT, 4, 32);
    const uint64_t lengths[] = {256, 64, 32};
    for (uint32_t mip = 0; mip < 3; mip++) {
        put_ktx2(&file, ENTRY(mip), 8, 0);
        put_ktx2(&file, LENGTH(mip), 8, lengths[mip]);
    }
    check_refused(ktx2_bytes(&file), "its mips overlap: they are 352 bytes of the file's 296");
}

TEST(a_ktx2_whose_offsets_or_sizes_leave_the_file_their_sums_overflowing_too_is_broken_with_why) {
    SPAWN_SILENT(refuses_lies);
}

TEST_CHILD(refuses_cut_files) {
    compose_ktx2();
    const cog_bytes whole = COG_BYTES(quadrants_bc7_ktx2);
    for (size_t size = 12; size < whole.size; size++) {
        // Copied to its own size, so that a read past its end is caught.
        uint8_t *cut = memcpy(core_api->alloc(size), whole.ptr, size);
        cog_decoded_image image = {};
        CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image((cog_bytes){cut, size}, &image));
        const char *why = size < 80                ? "it is cut short in its header, at "
                          : size < 80 + 3 * 24     ? "it is cut short in the index of its mips, at "
                                                   : "its mip 0, 256 bytes at 336, leaves the file's ";
        CHECK(!strncmp(why, image.why, strlen(why)));
        core_api->free(cut);
    }
}

TEST(a_ktx2_cut_anywhere_is_broken_with_why) {
    SPAWN_SILENT(refuses_cut_files);
}

// ---- Registered

TEST_CHILD(reads_unregistered) {
    compose_core();
    cog_decoder_register_png();
    cog_decoder_register_jpeg();
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_read_image(COG_BYTES(quadrants_bc7_ktx2), &image));
    CHECK_EQ_STR("no registered decoder takes a KTX2: call cog_decoder_register_ktx2", image.why);
    // Shorter than what one starts with.
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_read_image((cog_bytes){quadrants_bc7_ktx2, 11}, &image));
    CHECK_EQ_STR("no registered decoder takes the file", image.why);
}

TEST_CHILD(reads_with_the_builtins) {
    compose_core();
    cog_decoder_register_builtins();
    cog_decoder_register_ktx2();
    cog_decoded_image image = {};
    read_blocks(COG_BYTES(quadrants_bc7_ktx2), COG_GFX_FORMAT_BC7, 16, 16, 3, &image);
    cog_decoder_release_image(&image);
}

TEST(a_ktx2_is_taken_once_its_decoder_is_registered_alone_or_among_the_builtins_and_else_names_the_call) {
    SPAWN_SILENT(reads_unregistered);
    SPAWN_SILENT(reads_with_the_builtins);
}
