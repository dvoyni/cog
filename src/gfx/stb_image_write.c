// stb_image_write, its PNG writer alone, compiled into cog with internal linkage, so that a game with its own copy
// links without a clash (architecture.md, Libraries). Internal linkage reaches no other file, so the encoding that
// calls it is in this one: cog_gfx_encode_png, which gfx's tool alone calls, so a game without the tool links none of
// it. It allocates through cog's allocator (architecture.md, Errors).

#include "gfx/mcp.h"
#include "core/api.h"

#define STBIW_MALLOC(size) core_api->alloc(size)
#define STBIW_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define STBIW_FREE(ptr) core_api->free(ptr)
#define STBIW_ASSERT(x) COG_ASSERT(x)
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

cog_bytes cog_gfx_encode_png(cog_bytes pixels, cog_size size, bool is_bgra) {
    size_t count = (size_t)size.w * (size_t)size.h, red = is_bgra ? 2 : 0, blue = 2 - red;
    COG_ASSERT(pixels.size == count * 4);
    uint8_t *rgb = core_api->alloc(count * 3);
    const uint8_t *from = pixels.ptr;
    for (size_t i = 0; i < count; i++) {
        rgb[i * 3] = from[i * 4 + red];
        rgb[i * 3 + 1] = from[i * 4 + 1];
        rgb[i * 3 + 2] = from[i * 4 + blue];
    }
    int png_size;
    uint8_t *png = stbi_write_png_to_mem(rgb, (ptrdiff_t)size.w * 3, size.w, size.h, 3, &png_size);
    core_api->free(rgb);
    COG_ASSERT(png); // it fails only for a picture of over 2 GB
    return (cog_bytes){png, (size_t)png_size};
}
