// cog's decoders of images, PNG's, JPEG's and WebP's, through the public calls alone (api.md, decoder; architecture.md,
// Decoders): each file's pixels against known ones, natively by stb_image and libwebp and on the web by the browser,
// which keeps what it decoded until its pixels are taken; files that do not decode; reads by jobs at once and in
// cog_test_run's steps; and what a read allocates, given back. Each test runs in a child that registers the decoders
// itself.

#include "decoder/reads.h"
#include "gfx/images.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

// ---- Pixels

// Reads file, whose image is of width by height, and takes its pixels, checking what image holds before and after.
static void read_pixels(cog_bytes file, int width, int height, cog_decoded_image *image) {
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(file, image));
    CHECK_EQ_INT(width, image->size.w);
    CHECK_EQ_INT(height, image->size.h);
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, image->format);
    CHECK_EQ_UINT(1, image->mip_count);
#if defined(__wasm__)
    // The browser's until asked for.
    CHECK(!image->data);
    CHECK(image->browser_image != 0);
#else
    CHECK(image->data);
#endif
    CHECK(cog_decoder_take_pixels(image));
    CHECK(image->data);
    CHECK_EQ_UINT((size_t)width * (size_t)height * 4, image->data_size);
    CHECK_EQ_UINT(0, image->browser_image);
    // Once there, taking them again changes nothing.
    const uint8_t *data = image->data;
    CHECK(cog_decoder_take_pixels(image));
    CHECK_EQ_PTR(data, image->data);
}

// Checks the pixel at x, y of image, each channel within tolerance.
static void check_pixel(const cog_decoded_image *image, int x, int y, const uint8_t expected[4], int tolerance) {
    const uint8_t *pixel = image->data + ((size_t)y * (size_t)image->size.w + (size_t)x) * 4;
    for (int channel = 0; channel < 4; channel++) {
        if (abs(expected[channel] - pixel[channel]) > tolerance) printf("pixel (%d, %d), channel %d\n", x, y, channel);
        CHECK_EQ_FLOAT(expected[channel], pixel[channel], tolerance);
    }
}

// A copy through the browser's 2D canvas keeps alpha exactly, and colours premultiplied by it in whole levels, so a
// colour under alpha a may come back off by half a level of 255 / a, and by the rounding back.
static int colour_tolerance(int alpha) {
#if defined(__wasm__)
    return alpha == 0 ? 255 : alpha == 255 ? 0 : 128 / alpha + 1;
#else
    (void)alpha;
    return 0;
#endif
}

// Checks the pixel at x, y of image: its alpha exactly, its colour within tolerance and what its alpha takes from it.
static void check_colour(const cog_decoded_image *image, int x, int y, const uint8_t expected[4], int tolerance) {
    const uint8_t *pixel = image->data + ((size_t)y * (size_t)image->size.w + (size_t)x) * 4;
    CHECK_EQ_INT(expected[3], pixel[3]);
    check_pixel(image, x, y, expected, tolerance + colour_tolerance(expected[3]));
}

// Checks file's pixels: every alpha there is, straight, over one colour.
static void check_every_alpha(cog_bytes file) {
    cog_decoded_image image = {};
    read_pixels(file, 16, 16, &image);
    CHECK(image.data);
    for (int alpha = 0; alpha < 256; alpha++)
        check_colour(&image, alpha % 16, alpha / 16, (const uint8_t[]){200, 100, 50, (uint8_t)alpha}, 0);
    cog_decoder_release_image(&image);
}

TEST_CHILD(reads_png_with_alpha) {
    compose_core();
    cog_decoder_register_png();
    cog_decoded_image image = {};
    read_pixels(COG_BYTES(rgba_png), 4, 4, &image);
    CHECK(image.data);
    for (int i = 0; i < 16; i++) {
        const uint8_t *pixel = image.data + i * 4;
        CHECK_EQ_INT(i * 12 + 10, pixel[3]);
        for (int channel = 0; channel < 3; channel++)
            CHECK_EQ_FLOAT((i * 4 + channel) * 3 + 1, pixel[channel], colour_tolerance(pixel[3]));
    }
    cog_decoder_release_image(&image);

    check_every_alpha(COG_BYTES(every_alpha_png));
}

TEST(a_png_reads_as_its_pixels_rows_from_the_top_with_straight_alpha) {
    SPAWN_SILENT(reads_png_with_alpha);
}

typedef struct expected_pixel {
    cog_bytes file;
    int width, height, x, y;
    uint8_t rgba[4];
    int tolerance;
} expected_pixel;

static const expected_pixel png_pixels[] = {
    {COG_BYTES(grey_4x2_png), 4, 2, 3, 1, {128, 128, 128, 255}},
    {COG_BYTES(grey_png), 4, 4, 0, 0, {0, 0, 0, 255}},
    {COG_BYTES(grey_png), 4, 4, 2, 1, {64, 64, 64, 255}},
    {COG_BYTES(grey_png), 4, 4, 3, 3, {255, 255, 255, 255}},
    {COG_BYTES(rgb_png), 4, 4, 3, 1, {130, 60, 250, 255}},
    {COG_BYTES(palette_png), 4, 4, 0, 0, {255, 0, 0, 255}},
    {COG_BYTES(palette_png), 4, 4, 1, 3, {0, 255, 0, 255}},
    {COG_BYTES(palette_png), 4, 4, 3, 2, {64, 64, 64, 255}},
    // 16 bits in 8: natively the high byte, and the browser rounds, so it may read one higher.
    {COG_BYTES(rgb16_png), 4, 4, 2, 2, {0x80, 0xff, 0x40, 255}, 1},
    {COG_BYTES(grey16_png), 4, 4, 1, 1, {0x80, 0x80, 0x80, 255}, 1},
};

static void check_expected_pixels(const expected_pixel *expected, size_t count) {
    for (size_t i = 0; i < count; i++) {
        cog_decoded_image image = {};
        read_pixels(expected[i].file, expected[i].width, expected[i].height, &image);
        CHECK(image.data);
        check_pixel(&image, expected[i].x, expected[i].y, expected[i].rgba, expected[i].tolerance);
        cog_decoder_release_image(&image);
    }
}

TEST_CHILD(reads_png_kinds) {
    compose_core();
    cog_decoder_register_png();
    check_expected_pixels(png_pixels, sizeof png_pixels / sizeof *png_pixels);
}

TEST(a_grey_a_palette_and_a_16_bit_png_read_as_8_bit_rgba_opaque_where_the_file_has_no_alpha) {
    SPAWN_SILENT(reads_png_kinds);
}

static const expected_pixel jpeg_pixels[] = {
    {COG_BYTES(quadrants_jpg), 16, 16, 4, 4, {255, 0, 0, 255}, 4},
    {COG_BYTES(quadrants_jpg), 16, 16, 12, 4, {0, 255, 0, 255}, 4},
    {COG_BYTES(quadrants_jpg), 16, 16, 4, 12, {0, 0, 255, 255}, 4},
    {COG_BYTES(quadrants_jpg), 16, 16, 12, 12, {255, 255, 255, 255}, 4},
    {COG_BYTES(progressive_jpg), 16, 16, 12, 4, {0, 255, 0, 255}, 4},
    {COG_BYTES(progressive_jpg), 16, 16, 4, 12, {0, 0, 255, 255}, 4},
    {COG_BYTES(dot_jpg), 1, 1, 0, 0, {128, 128, 128, 255}, 1},
};

TEST_CHILD(reads_jpegs) {
    compose_core();
    cog_decoder_register_jpeg();
    check_expected_pixels(jpeg_pixels, sizeof jpeg_pixels / sizeof *jpeg_pixels);
}

TEST(a_baseline_and_a_progressive_jpeg_read_as_their_pixels_opaque) {
    SPAWN_SILENT(reads_jpegs);
}

TEST_CHILD(reads_a_jpeg_of_short_scans) {
    compose_core();
    cog_decoder_register_jpeg();
    cog_decoded_image image = {};
    read_pixels(COG_BYTES(short_scans_jpg), 16, 16, &image);
    CHECK(image.data);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            uint8_t grey = (uint8_t)(x * 4 ^ y);
            check_pixel(&image, x, y, (const uint8_t[]){grey, grey, grey, 255}, 4);
        }
    cog_decoder_release_image(&image);
}

TEST(a_progressive_jpegs_last_blocks_read_whole_where_the_next_marker_is_read_ahead_of_them) {
    SPAWN_SILENT(reads_a_jpeg_of_short_scans);
}

TEST_CHILD(reads_lossless_webps) {
    compose_core();
    cog_decoder_register_webp();
    check_every_alpha(COG_BYTES(every_alpha_webp));

    cog_decoded_image image = {};
    read_pixels(COG_BYTES(pattern_webp), 67, 35, &image);
    for (int y = 0; y < 35; y++)
        for (int x = 0; x < 67; x++) {
            uint8_t blue = (uint8_t)(x * 5 ^ y * 9), alpha = (uint8_t)(255 - x - y);
            check_colour(&image, x, y, (const uint8_t[]){(uint8_t)(x * 3), (uint8_t)(y * 7), blue, alpha}, 0);
        }
    cog_decoder_release_image(&image);
}

TEST(a_lossless_webp_reads_as_its_originals_pixels_rows_from_the_top_with_straight_alpha) {
    SPAWN_SILENT(reads_lossless_webps);
}

// Reads file, gradient_webp's pixels under an alpha that falls by alpha_step a column, and checks each pixel.
static void check_gradient(cog_bytes file, int alpha_step) {
    cog_decoded_image image = {};
    read_pixels(file, 70, 38, &image);
    for (int y = 0; y < 38; y++)
        for (int x = 0; x < 70; x++) {
            const uint8_t expected[] = {(uint8_t)(x * 2), (uint8_t)(y * 4), 120, (uint8_t)(255 - x * alpha_step)};
            // What the compression gives, and a level for how the browser's decoder rounds.
            check_colour(&image, x, y, expected, 6);
        }
    cog_decoder_release_image(&image);
}

TEST_CHILD(reads_lossy_webps) {
    compose_core();
    cog_decoder_register_webp();
    check_gradient(COG_BYTES(gradient_webp), 0);
    check_gradient(COG_BYTES(gradient_36_144_dpi_webp), 0);
    check_gradient(COG_BYTES(soft_webp), 2);
}

TEST(a_lossy_webp_reads_within_a_few_levels_its_alpha_exact_or_opaque_where_it_has_none) {
    SPAWN_SILENT(reads_lossy_webps);
}

// ---- Files that do not decode

static void check_broken(cog_bytes file, const char *why) {
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_until_answered(file, &image));
    if (strncmp(image.why, why, strlen(why)) != 0) CHECK_EQ_STR(why, image.why);
    // The browser's or the library's own reason follows.
    CHECK(strlen(image.why) > strlen(why));
    CHECK(!image.data && !image.data_size && !image.browser_image && !image.state && !image.decoder);
    CHECK_EQ_STR("", core_api->get_last_error());
    CHECK(!cog_decoder_take_pixels(&image));
    cog_decoder_release_image(&image);
}

TEST_CHILD(reads_broken_files) {
    compose_core();
    cog_decoder_register_builtins();
    check_broken((cog_bytes){rgba_png, sizeof rgba_png / 2}, "the PNG does not decode: ");
    check_broken((cog_bytes){rgba_png, 8}, "the PNG does not decode: ");
    check_broken((cog_bytes){quadrants_jpg, 40}, "the JPEG does not decode: ");
    check_broken((cog_bytes){quadrants_jpg, 3}, "the JPEG does not decode: ");
    // A header that names no kind of PNG there is: a colour type of 7.
    static uint8_t wrong[sizeof rgba_png];
    memcpy(wrong, rgba_png, sizeof wrong);
    wrong[25] = 7;
    check_broken(COG_BYTES(wrong), "the PNG does not decode: ");
    // A lossless WebP's data starts with 0x2f, and a lossy one's holds 9d 01 2a.
    static const char webp_broken[] = "the WebP does not decode: ";
    static uint8_t lossless[sizeof pattern_webp], lossy[sizeof gradient_webp];
    memcpy(lossless, pattern_webp, sizeof lossless);
    lossless[20] = 0;
    check_broken(COG_BYTES(lossless), webp_broken);
    memcpy(lossy, gradient_webp, sizeof lossy);
    lossy[23] = 0;
    check_broken(COG_BYTES(lossy), webp_broken);
    // Cut in its signature's chunk, its header, its colours and its alpha.
    check_broken((cog_bytes){pattern_webp, 12}, webp_broken);
    check_broken((cog_bytes){gradient_webp, 26}, webp_broken);
    check_broken((cog_bytes){pattern_webp, sizeof pattern_webp / 2}, webp_broken);
    check_broken((cog_bytes){gradient_webp, sizeof gradient_webp / 2}, webp_broken);
    check_broken((cog_bytes){soft_webp, 50}, webp_broken);
}

TEST(a_truncated_or_corrupt_file_is_broken_with_the_reason_and_leaves_nothing_to_release) {
    SPAWN_SILENT(reads_broken_files);
}

#if !defined(__wasm__)
static void check_reason(cog_bytes file, const char *why) {
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image(file, &image));
    CHECK_EQ_STR(why, image.why);
}

TEST_CHILD(tells_why_a_webp_is_broken) {
    compose_core();
    cog_decoder_register_webp();
    // Cut anywhere, copied so that a read past its end is caught.
    static const cog_bytes files[] = {COG_BYTES(pattern_webp), COG_BYTES(gradient_webp), COG_BYTES(soft_webp)};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        for (size_t size = 12; size < files[i].size - 1; size += 7) {
            uint8_t *cut = memcpy(core_api->alloc(size), files[i].ptr, size);
            check_reason((cog_bytes){cut, size}, "the WebP does not decode: the file is cut short");
            core_api->free(cut);
        }
    static uint8_t lossless[sizeof pattern_webp];
    memcpy(lossless, pattern_webp, sizeof lossless);
    lossless[20] = 0;
    check_reason(COG_BYTES(lossless), "the WebP does not decode: its data is corrupt");
    check_reason(COG_BYTES(animated_webp), "the WebP does not decode: it is animated");
}

TEST(natively_a_webps_reason_tells_a_file_cut_short_from_a_corrupt_and_an_animated_one) {
    SPAWN_SILENT(tells_why_a_webp_is_broken);
}
#endif

// ---- Which decoders are registered

static void check_not_mine(cog_bytes file, const char *why) {
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_NOT_MINE, cog_decoder_read_image(file, &image));
    CHECK_EQ_STR(why, image.why);
    CHECK(!image.data && !image.state && !image.decoder && !image.browser_image);
    CHECK_EQ_STR("", core_api->get_last_error());
}

static const char png_missing[] = "no registered decoder takes a PNG: call cog_decoder_register_png";
static const char jpeg_missing[] = "no registered decoder takes a JPEG: call cog_decoder_register_jpeg";
static const char webp_missing[] = "no registered decoder takes a WebP: call cog_decoder_register_webp";
static const char none_takes[] = "no registered decoder takes the file";

TEST_CHILD(reads_with_no_decoder) {
    compose_core();
    check_not_mine(COG_BYTES(rgba_png), png_missing);
    check_not_mine(COG_BYTES(dot_jpg), jpeg_missing);
    check_not_mine(COG_BYTES(dot_webp), webp_missing);
    check_not_mine((cog_bytes){"this is no image", 16}, none_takes);
}

TEST_CHILD(reads_with_png_alone) {
    compose_core();
    cog_decoder_register_png();
    check_not_mine(COG_BYTES(dot_jpg), jpeg_missing);
    // Shorter than what a PNG starts with.
    check_not_mine((cog_bytes){rgba_png, 7}, none_takes);
}

TEST_CHILD(reads_with_jpeg_alone) {
    compose_core();
    cog_decoder_register_jpeg();
    check_not_mine(COG_BYTES(rgba_png), png_missing);
    check_not_mine((cog_bytes){dot_jpg, 2}, none_takes);
}

TEST_CHILD(reads_with_webp_alone) {
    compose_core();
    cog_decoder_register_webp();
    check_not_mine(COG_BYTES(rgba_png), png_missing);
    check_not_mine(COG_BYTES(dot_jpg), jpeg_missing);
    check_not_mine((cog_bytes){dot_webp, 11}, none_takes);
    // A WAV starts with RIFF too.
    check_not_mine((cog_bytes){"RIFF\x24\0\0\0WAVEfmt ", 16}, none_takes);
}

TEST_CHILD(reads_with_every_builtin) {
    compose_core();
    cog_decoder_register_builtins();
    cog_decoder_register_builtins();
    cog_decoder_register_png();
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(dot_png), &image));
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(dot_jpg), &image));
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(dot_webp), &image));
    cog_decoder_release_image(&image);
    check_not_mine((cog_bytes){"this is no image", 16}, none_takes);
    check_not_mine((cog_bytes){}, "the file is empty");
    check_not_mine((cog_bytes){rgba_png, 0}, "the file is empty");
}

TEST(a_file_whose_decoder_is_not_registered_is_not_taken_the_reason_naming_the_call_where_cog_knows_the_format) {
    SPAWN_SILENT(reads_with_no_decoder);
    SPAWN_SILENT(reads_with_png_alone);
    SPAWN_SILENT(reads_with_jpeg_alone);
    SPAWN_SILENT(reads_with_webp_alone);
}

TEST(the_builtins_read_every_format_of_cogs_registered_once_or_again) {
    SPAWN_SILENT(reads_with_every_builtin);
}

// ---- When a read ends

#if defined(__wasm__)
TEST_CHILD(reads_while_the_browser_works) {
    compose_core();
    cog_decoder_register_png();
    // The file is copied at the first call, and the browser answers only once the program gives control back.
    static uint8_t file[sizeof dot_png];
    memcpy(file, dot_png, sizeof file);
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image(COG_BYTES(file), &image));
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image(COG_BYTES(file), &image));
    CHECK(!cog_decoder_take_pixels(&image));
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(file), &image));
    cog_decoder_release_image(&image);
    CHECK(!image.browser_image && !image.decoder);

    // Given up while the browser works, and another read after it.
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image(COG_BYTES(file), &image));
    cog_decoder_release_image(&image);
    CHECK(!image.browser_image && !image.decoder);
    read_pixels(COG_BYTES(file), 1, 1, &image);
    cog_decoder_release_image(&image);
}

TEST(on_the_web_a_read_is_working_until_the_browser_answers_and_may_be_given_up) {
    SPAWN_SILENT(reads_while_the_browser_works);
}

TEST_CHILD(counts_closed_bitmaps) {
    compose_core();
    cog_decoder_register_png();
    test_web_run_script("window.closedBitmaps = 0;"
                        "const close = ImageBitmap.prototype.close;"
                        "ImageBitmap.prototype.close = function () { closedBitmaps++; close.call(this); };");
    static const char count[] = "return closedBitmaps;";
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(dot_png), &image));
    CHECK_EQ_INT(0, test_web_run_script(count));
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(1, test_web_run_script(count));

    // Taking the pixels lets it go, and the release after closes nothing more.
    read_pixels(COG_BYTES(dot_png), 1, 1, &image);
    CHECK_EQ_INT(2, test_web_run_script(count));
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(2, test_web_run_script(count));

    // Given up while the browser works: closed once it has answered.
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image(COG_BYTES(dot_png), &image));
    cog_decoder_release_image(&image);
    while (test_web_run_script(count) < 3) test_wait_for_browser();
}

TEST(on_the_web_the_browser_lets_its_image_go_with_the_release_or_the_pixels_taken) {
    SPAWN_SILENT(counts_closed_bitmaps);
}
#endif

static int read_at_once(void *) {
    cog_decoded_image image = {};
    if (cog_decoder_read_image(COG_BYTES(dot_png), &image) != COG_DECODER_DONE) return 1;
    if (image.size.w != 1 || image.size.h != 1) return 2;
    cog_decoder_release_image(&image);
    if (cog_decoder_read_image((cog_bytes){rgba_png, sizeof rgba_png / 2}, &image) != COG_DECODER_BROKEN) return 3;
    return 0;
}

TEST_CHILD(reads_in_a_test_run) {
    compose_headless();
    cog_decoder_register_png();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, read_at_once, nullptr));
}

TEST(under_cog_test_run_a_read_ends_in_the_call_it_starts_in) {
    SPAWN_SILENT(reads_in_a_test_run);
}

constexpr uint32_t read_count = 64;

typedef struct job_reads {
    cog_decoded_image images[read_count];
    cog_decoder_answer answers[read_count];
} job_reads;

static bool read_item(void *payload, uint32_t index) {
    job_reads *reads = payload;
    static const cog_bytes files[] = {COG_BYTES(every_alpha_png), COG_BYTES(quadrants_jpg), COG_BYTES(gradient_webp),
                                      COG_BYTES(every_alpha_webp)};
    cog_bytes file = files[index % 4];
    reads->answers[index] = cog_decoder_read_image(file, &reads->images[index]);
    return true;
}

static void check_job_reads(void) {
    static job_reads reads;
    // Waited on, since no read of cog's is left working here: workers read several at once, and the web one by one.
    core_api->job_wait(core_api->job_run(read_item, &reads, read_count, COG_JOB_HIGH));
    for (uint32_t i = 0; i < read_count; i++) {
        cog_decoded_image *image = &reads.images[i];
        CHECK_EQ_INT(COG_DECODER_DONE, reads.answers[i]);
        CHECK(cog_decoder_take_pixels(image));
        if (i % 4 == 1) check_pixel(image, 12, 4, (uint8_t[]){0, 255, 0, 255}, 4);
        else if (i % 4 == 2) check_pixel(image, 60, 30, (uint8_t[]){120, 120, 120, 255}, 6);
        else check_pixel(image, 15, 15, (uint8_t[]){200, 100, 50, 255}, 0);
        cog_decoder_release_image(image);
    }
}

static int run_job_reads(void *) {
    check_job_reads();
    return 0;
}

TEST_CHILD(reads_by_jobs) {
    compose_headless();
    cog_decoder_register_builtins();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, run_job_reads, nullptr));
}

TEST(a_jobs_items_read_many_files_at_once) {
    SPAWN_SILENT(reads_by_jobs);
}

// ---- What a read allocates

TEST_CHILD(reads_through_a_counting_core) {
    compose_counting_core();
    cog_decoder_register_builtins();
    CHECK_EQ_INT(0, test_allocations.allocs);
    cog_decoded_image image = {};
    static const struct {
        cog_bytes file;
        int width, height;
    } files[] = {{COG_BYTES(rgba_png), 4, 4}, {COG_BYTES(quadrants_jpg), 16, 16}, {COG_BYTES(soft_webp), 70, 38}};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        test_allocations.allocs = 0;
        read_pixels(files[i].file, files[i].width, files[i].height, &image);
#if !defined(__wasm__)
        // stb_image's and libwebp's own buffers too.
        CHECK(test_allocations.allocs > 1);
#endif
        CHECK_EQ_INT(1, test_allocations_count_live());
        cog_decoder_release_image(&image);
        CHECK_EQ_INT(0, test_allocations_count_live());
    }
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_until_answered((cog_bytes){rgba_png, sizeof rgba_png / 2}, &image));
    CHECK_EQ_INT(0, test_allocations_count_live());
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_until_answered((cog_bytes){soft_webp, sizeof soft_webp / 2}, &image));
    CHECK_EQ_INT(0, test_allocations_count_live());
    // A WebP cut after a canvas of 65535 x 65535 takes no memory for it: none may be there, which would end the game.
    static const uint8_t canvas[] = "RIFF\x16\0\0\0WEBPVP8X\x0a\0\0\0\0\0\0\0\xfe\xff\0\xfe\xff";
    static_assert(sizeof canvas == 30);
    test_allocations.largest = 0;
    CHECK_EQ_INT(COG_DECODER_BROKEN, read_until_answered(COG_BYTES(canvas), &image));
    CHECK(test_allocations.largest < 1 << 20);
    CHECK_EQ_INT(0, test_allocations_count_live());

    // Kept by the caller, who frees it.
    read_pixels(files[0].file, 4, 4, &image);
    uint8_t *kept = image.data;
    image.data = nullptr;
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(1, test_allocations_count_live());
    CHECK_EQ_INT(10, kept[3]);
    core_api->free(kept);
    CHECK_EQ_INT(0, test_allocations_count_live());
}

TEST(an_images_pixels_are_cores_memory_freed_by_its_release_or_kept_by_the_caller) {
    SPAWN_SILENT(reads_through_a_counting_core);
}
