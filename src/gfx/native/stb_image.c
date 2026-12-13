// stb_image, compiled into cog with internal linkage, so that a game with its
// own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the image decoding that calls it belongs
// in this one: cog_gfx_image_decode, gfx.h's. The web decodes images in the
// browser. It allocates through cog's allocator (architecture.md, Errors),
// and decodes PNG and JPEG from memory only.

#include "gfx/gfx.h"
#include "cog.h"

#include <stdio.h>
#include <string.h>

#define STBI_MALLOC(size) cog_alloc(size)
#define STBI_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define STBI_FREE(ptr) cog_free(ptr)
#define STBI_ASSERT(x) COG_ASSERT(x)
#define STBI_FAILURE_USERMSG
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// The file's kind by its first bytes: "PNG", "JPEG", or NULL for neither.
static const char *kind_of(cog_bytes file) {
    static const uint8_t png[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, jpeg[] = {0xff, 0xd8, 0xff};
    if (file.size >= sizeof png && !memcmp(file.ptr, png, sizeof png)) return "PNG";
    if (file.size >= sizeof jpeg && !memcmp(file.ptr, jpeg, sizeof jpeg)) return "JPEG";
    return nullptr;
}

bool cog_gfx_image_decode(cog_bytes file, cog_gfx_image *image, char *why, size_t why_size) {
    const char *kind = kind_of(file);
    if (!kind) {
        snprintf(why, why_size, "not a PNG or JPEG");
        return false;
    }
    if (file.size > INT32_MAX) {
        snprintf(why, why_size, "the %s is larger than 2 GB", kind);
        return false;
    }
    int w, h;
    // 16-bit channels come as 8; grey goes to R, G and B, and alpha is opaque where the file has none.
    uint8_t *pixels = stbi_load_from_memory(file.ptr, (int)file.size, &w, &h, nullptr, 4);
    if (!pixels) {
        snprintf(why, why_size, "the %s does not decode: %s", kind, stbi_failure_reason());
        return false;
    }
    *image = (cog_gfx_image){.size = {w, h}, .pixels = pixels};
    return true;
}
