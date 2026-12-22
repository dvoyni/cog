// Images on the web, decoded by the browser through cog.js (architecture.md, External libraries; gfx.h, Images): a
// PNG or JPEG file handed to createImageBitmap, which decodes it off the main thread, its pixels as stored, with no
// premultiplied alpha and no colour space applied; its answer is polled, as the background job item waiting for it
// runs again, or waited for in the item under cog_test_run, so that a decode ends in the step it starts in, as
// natively. What it decoded stays the browser's, never reaching the game's memory, and a write copies it into its
// texture's place with copyExternalImageToTexture, which webgpu.h has no call for: the image itself, then its edges
// into the padding around it, as cog_gfx_fill_cell fills a cell, each a copy of a rectangle of the image.

#include "gfx/builtin/gpu.h"
#include "gfx/builtin/web/web.h"

#include <stdio.h>
#include <string.h>

// Starts decoding size bytes of file, copied, as a PNG or a JPEG: the decode's id.
COG_JS("gfx_image_decode") uint32_t cog_js_image_decode(const void *file, size_t size, bool jpeg);

// The decode's answer: DECODING; DECODED, its image's width and height in size[0] and size[1], the decode's id now
// naming the image; or FAILED, the browser's reason in why, ended with a NUL.
COG_JS("gfx_image_poll")
cog_gfx_image_state cog_js_image_poll(uint32_t decode, int32_t size[2], char *why, size_t why_size);

// platform's: whether a background job's item may suspend the game until the browser answers, as in cog_test_run's
// steps.
COG_JS("may_items_wait") bool cog_js_may_items_wait(void);

// Suspends the game, through JSPI, until the decode has its answer.
COG_JS("gfx_image_wait") void cog_js_image_wait(uint32_t decode);

// Lets go of a decode, or of the image it decoded, which the browser closes, once it has answered.
COG_JS("gfx_image_release") void cog_js_image_release(uint32_t image);

// Copies a rectangle of the image, from x, y, width by height, into mip 0 of layer of texture, to its pixel to_x,
// to_y: false, with the browser's reason in why, where it refused it at once.
COG_JS("gfx_image_copy")
bool cog_js_image_copy(WGPUQueue queue, WGPUTexture texture, uint32_t image, int32_t x, int32_t y, int32_t width,
                       int32_t height, uint32_t layer, int32_t to_x, int32_t to_y, char *why, size_t why_size);

cog_gfx_image_state cog_gfx_image_decode(cog_bytes file, cog_gfx_image *image, char *why, size_t why_size) {
    // The browser decodes more than PNG and JPEG, which are all cog takes.
    const char *kind = cog_gfx_image_kind(file);
    if (!kind) {
        snprintf(why, why_size, "not a PNG or JPEG");
        return COG_GFX_IMAGE_FAILED;
    }
    if (!image->browser_image)
        image->browser_image = cog_js_image_decode(file.ptr, file.size, !strcmp(kind, "JPEG"));
    int32_t size[2];
    char reason[256];
    if (cog_js_may_items_wait()) cog_js_image_wait(image->browser_image);
    cog_gfx_image_state state = cog_js_image_poll(image->browser_image, size, reason, sizeof reason);
    if (state == COG_GFX_IMAGE_DECODED) image->size = (cog_size){size[0], size[1]};
    if (state == COG_GFX_IMAGE_FAILED) {
        cog_gfx_image_release(image);
        snprintf(why, why_size, "the %s does not decode: %s", kind, reason);
    }
    return state;
}

void cog_gfx_image_release(cog_gfx_image *image) {
    if (image->browser_image) cog_js_image_release(image->browser_image);
    *image = (cog_gfx_image){};
}

// A stretch of a cell's pixels along one side whose pixels take consecutive ones of the image, as
// cog_gfx_cell_source gives them: where it starts, the image's pixel it starts with, and its length.
typedef struct run {
    int32_t at, source, length;
} run;

// The run starting at at, along a side of length pixels, the image's of size starting at lead.
static run run_at(int32_t at, int32_t length, int32_t lead, int32_t size, bool wrap) {
    run found = {at, cog_gfx_cell_source(at - lead, size, wrap), 1};
    while (at + found.length < length &&
           cog_gfx_cell_source(at + found.length - lead, size, wrap) == found.source + found.length)
        found.length++;
    return found;
}

bool cog_gfx_copy_bitmap(const cog_gfx_write *write, char why[cog_gfx_why_size]) {
    const cog_gfx_bitmap_write *bitmap_write = &write->bitmap;
    char reason[256];
    for (int32_t y = 0; y < write->size.h;) {
        run down = run_at(y, write->size.h, bitmap_write->lead, bitmap_write->size.h, bitmap_write->wrap);
        for (int32_t x = 0; x < write->size.w;) {
            run across = run_at(x, write->size.w, bitmap_write->lead, bitmap_write->size.w, bitmap_write->wrap);
            if (!cog_js_image_copy(cog_gfx_queue(), write->object->gpu, bitmap_write->bitmap, across.source,
                                   down.source, across.length, down.length, write->layer, write->x + x, write->y + y,
                                   reason, sizeof reason)) {
                snprintf(why, cog_gfx_why_size, "the browser refused to copy its image in: %s", reason);
                return false;
            }
            x += across.length;
        }
        y += down.length;
    }
    return true;
}
