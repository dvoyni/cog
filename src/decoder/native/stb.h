// stb_image, compiled with internal linkage into each decoder that includes this, png.c and jpeg.c, once it has defined
// STBI_ONLY_ its format, so that each links that format's code alone and a game with its own copy links without a clash
// (architecture.md, Decoders and Libraries). It allocates through cog's allocator (architecture.md, Errors) and decodes
// from memory only.

#pragma once

#include "cog.h"
#include "core/api.h"
#include "decoder/decoder.h"

#include <stdio.h>

#define STBI_MALLOC(size) core_api->alloc(size)
#define STBI_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define STBI_FREE(ptr) core_api->free(ptr)
#define STBI_ASSERT(x) COG_ASSERT(x)
#define STBI_FAILURE_USERMSG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// Reads file, whose first bytes are name's format's, whole, at once: grey in R, G and B, alpha opaque where the file has
// none, 16-bit channels in 8.
static cog_decoder_answer read_by_stb(cog_bytes file, const char *name, cog_decoded_image *image) {
    if (file.size > INT32_MAX) {
        snprintf(image->why, sizeof image->why, "the %s is larger than 2 GB", name);
        return COG_DECODER_BROKEN;
    }
    int width, height;
    image->data = stbi_load_from_memory(file.ptr, (int)file.size, &width, &height, nullptr, 4);
    if (!image->data) {
        snprintf(image->why, sizeof image->why, "the %s does not decode: %s", name, stbi_failure_reason());
        return COG_DECODER_BROKEN;
    }
    cog_decoder_describe_pixels(image, width, height);
    return COG_DECODER_DONE;
}
