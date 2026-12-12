// stb_truetype, compiled into cog with internal linkage, so that a game with
// its own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the font code that calls it belongs in
// this one. It allocates through cog's allocator (architecture.md, Errors).

#include "cog.h"

#define STBTT_malloc(size, user) ((void)(user), cog_alloc(size))
#define STBTT_free(ptr, user) ((void)(user), cog_free(ptr))
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
