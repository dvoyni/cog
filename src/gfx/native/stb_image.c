// stb_image, compiled into cog with internal linkage, so that a game with its
// own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the image decoding that calls it belongs
// in this one. The web decodes images in the browser. It allocates through
// cog's allocator (architecture.md, Errors).

#include "cog.h"

#define STBI_MALLOC(size) cog_alloc(size)
#define STBI_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define STBI_FREE(ptr) cog_free(ptr)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
