// stb_image, compiled into cog with internal linkage, so that a game with its
// own copy links without a clash (architecture.md, Libraries). Internal linkage
// reaches no other file, so the image decoding that calls it belongs in this
// one: cog_gfx_image_decode, base.h's, and what it decoded read and let go of.
// The web decodes images in the browser. It allocates through cog's allocator
// (architecture.md, Errors), and decodes PNG and JPEG from memory only.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>

#define STBI_MALLOC(size) core_api->alloc(size)
#define STBI_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define STBI_FREE(ptr) core_api->free(ptr)
#define STBI_ASSERT(x) COG_ASSERT(x)
#define STBI_FAILURE_USERMSG
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

cog_gfx_image_state cog_gfx_image_decode(cog_bytes file, cog_gfx_image *image, char *why, size_t why_size) {
    const char *kind = cog_gfx_image_kind(file);
    if (!kind) {
        snprintf(why, why_size, "not a PNG or JPEG");
        return COG_GFX_IMAGE_FAILED;
    }
    if (file.size > INT32_MAX) {
        snprintf(why, why_size, "the %s is larger than 2 GB", kind);
        return COG_GFX_IMAGE_FAILED;
    }
    int w, h;
    // 16-bit channels come as 8; grey goes to R, G and B, and alpha is opaque where the file has none.
    uint8_t *pixels = stbi_load_from_memory(file.ptr, (int)file.size, &w, &h, nullptr, 4);
    if (!pixels) {
        snprintf(why, why_size, "the %s does not decode: %s", kind, stbi_failure_reason());
        return COG_GFX_IMAGE_FAILED;
    }
    *image = (cog_gfx_image){.size = {w, h}, .pixels = pixels};
    return COG_GFX_IMAGE_DECODED;
}

// They are in the game's memory from the decode on.
bool cog_gfx_image_read_pixels(cog_gfx_image *, char *, size_t) {
    return true;
}

void cog_gfx_image_release(cog_gfx_image *image) {
    core_api->free(image->pixels);
    *image = (cog_gfx_image){};
}
