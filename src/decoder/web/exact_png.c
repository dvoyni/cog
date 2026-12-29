// cog_decoder_read_exact_png on the web, over the browser's DecompressionStream, by cog.js's exact_png.js, and never its
// image decoder, which may multiply the first three channels by the fourth (exact_png.h; architecture.md, Decoders).

#include "decoder/exact_png.h"
#include "decoder/web/web.h"

// Starts unpacking a copy of a PNG's compressed bytes, which are to give unpacked_size: a decode's number, from 1.
COG_JS("decoder_unpack_start")
uint32_t cog_decoder_js_unpack_start(const void *packed, size_t packed_size, size_t unpacked_size);

// Copies what a DONE one gave to unpacked.
COG_JS("decoder_unpack_read") void cog_decoder_js_unpack_read(uint32_t decode, uint8_t *unpacked);

// While it works, browser_image is the decode's number.
static cog_decoder_answer read_exact_png(void *, cog_bytes file, cog_decoded_image *image) {
    exact_png png;
    cog_decoder_answer answer;
    if (!image->browser_image) {
        answer = open_exact_png(file, &png, image->why);
        if (answer != COG_DECODER_DONE) return answer;
        uint8_t *packed = copy_exact_png_packed(file, &png);
        image->browser_image = cog_decoder_js_unpack_start(packed, png.packed_size, png.unpacked_size);
        core_api->free(packed);
    }
    int32_t size[2]; // which it does not tell
    answer = cog_decoder_web_poll(image->browser_image, "PNG", size, image->why);
    // Read again, since this may be a later call than the one that started it.
    if (answer == COG_DECODER_DONE) answer = read_exact_png_header(file, &png, image->why);
    if (answer != COG_DECODER_DONE) return answer;
    uint8_t *unpacked = allocate_exact_png(&png, image);
    cog_decoder_js_unpack_read(image->browser_image, unpacked);
    cog_decoder_web_release_image(nullptr, image);
    return finish_exact_png(&png, unpacked, image);
}

static const cog_registered_image_decoder exact_png_decoder = {
    .decoder = {.name = "PNG", .read = read_exact_png, .release = cog_decoder_web_release_image}};

cog_decoder_answer cog_decoder_read_exact_png(cog_bytes file, cog_decoded_image *image) {
    return cog_decoder_read_image_by(&exact_png_decoder, file, image);
}
