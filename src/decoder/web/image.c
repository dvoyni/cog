// Images decoded by the browser through cog.js's image.js (web.h; architecture.md, Decoders): a copy of the file handed
// to createImageBitmap, which decodes it off the main thread, its pixels as stored, with no premultiplied alpha and no
// colour space applied, but turned by a JPEG's EXIF orientation, which no option leaves out. A read polls for its
// answer, or under cog_test_run waits for it in place, so that it ends in the step it starts in, as natively.

#include "decoder/web/web.h"

#include <stdio.h>

// Starts decoding a copy of size bytes of file, of the MIME type type: the image's number, from 1.
COG_JS("decoder_image_start")
uint32_t cog_decoder_js_image_start(const void *file, size_t size, const char *type);

// How far it has got: WORKING; DONE, with its width and height in size; or BROKEN, the browser's reason in why.
COG_JS("decoder_image_poll")
cog_decoder_answer cog_decoder_js_image_poll(uint32_t image, int32_t size[2], char *why, size_t why_size);

// core's: whether the game may be suspended until the browser answers, as in cog_test_run.
COG_JS("may_items_wait") bool cog_decoder_js_may_wait(void);

// Suspends the game, through JSPI, until the image is decoded or refused.
COG_JS("decoder_image_wait") void cog_decoder_js_image_wait(uint32_t image);

// Copies a decoded image's pixels to pixels, RGBA8, rows from the top, tightly packed: false, with the browser's reason
// in why, where it does not give them.
COG_JS("decoder_image_read")
bool cog_decoder_js_image_read(uint32_t image, uint8_t *pixels, char *why, size_t why_size);

// Lets go of an image, decoded or not yet, which the browser closes once it has answered.
COG_JS("decoder_image_release") void cog_decoder_js_image_release(uint32_t image);

// Room for the browser's reason, in a why that says what failed before it.
constexpr size_t reason_size = COG_DECODER_WHY_SIZE - 64;

cog_decoder_answer cog_decoder_web_read_image(void *payload, cog_bytes file, cog_decoded_image *image) {
    const cog_decoder_web_format *format = payload;
    if (cog_decoder_find_image_format(file) != format->format) return COG_DECODER_NOT_MINE;
    if (!image->browser_image) image->browser_image = cog_decoder_js_image_start(file.ptr, file.size, format->type);
    if (cog_decoder_js_may_wait()) cog_decoder_js_image_wait(image->browser_image);
    int32_t size[2];
    char reason[reason_size];
    cog_decoder_answer answer = cog_decoder_js_image_poll(image->browser_image, size, reason, sizeof reason);
    if (answer == COG_DECODER_BROKEN)
        snprintf(image->why, sizeof image->why, "the %s does not decode: %s", format->name, reason);
    if (answer != COG_DECODER_DONE) return answer;
    if ((uint64_t)size[0] * (uint64_t)size[1] * 4 > PTRDIFF_MAX) {
        snprintf(image->why, sizeof image->why, "the %s is %d by %d, whose pixels no web game's memory holds", format->name,
                 (int)size[0], (int)size[1]);
        return COG_DECODER_BROKEN;
    }
    cog_decoder_describe_pixels(image, size[0], size[1]);
    return COG_DECODER_DONE;
}

bool cog_decoder_web_take_pixels(cog_decoded_image *image) {
    char reason[reason_size];
    if (!cog_decoder_js_image_read(image->browser_image, image->data, reason, sizeof reason)) {
        snprintf(image->why, sizeof image->why, "the browser does not give its image's pixels: %s", reason);
        return false;
    }
    cog_decoder_web_release_image(nullptr, image);
    return true;
}

void cog_decoder_web_release_image(void *, cog_decoded_image *image) {
    if (image->browser_image) cog_decoder_js_image_release(image->browser_image);
    image->browser_image = 0;
}
