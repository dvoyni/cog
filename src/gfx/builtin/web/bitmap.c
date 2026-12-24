// The image the browser decoded, the decoders', copied into a texture's place with copyExternalImageToTexture,
// which webgpu.h has no call for (architecture.md, External libraries; base.h, cog_gfx_bitmap_write): the image itself,
// then its edges into the padding around it, as cog_gfx_fill_cell fills a cell, each a copy of a rectangle of the image.

#include "gfx/builtin/gpu.h"
#include "gfx/builtin/web/web.h"

#include <stdio.h>

// Copies a rectangle of the image, from x, y, width by height, into mip 0 of layer of texture, to its pixel to_x,
// to_y: false, with the browser's reason in why, where it refused it at once.
COG_JS("gfx_image_copy")
bool cog_js_image_copy(WGPUQueue queue, WGPUTexture texture, uint32_t image, int32_t x, int32_t y, int32_t width,
                       int32_t height, uint32_t layer, int32_t to_x, int32_t to_y, char *why, size_t why_size);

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
    const cog_decoded_image *image = bitmap_write->image;
    char reason[256];
    for (int32_t y = 0; y < write->size.h;) {
        run down = run_at(y, write->size.h, bitmap_write->lead, image->size.h, bitmap_write->wrap);
        for (int32_t x = 0; x < write->size.w;) {
            run across = run_at(x, write->size.w, bitmap_write->lead, image->size.w, bitmap_write->wrap);
            if (!cog_js_image_copy(cog_gfx_queue(), write->object->gpu, image->browser_image, across.source,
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
