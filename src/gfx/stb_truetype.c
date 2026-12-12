// stb_truetype, compiled into cog with internal linkage, so that a game with
// its own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the font code that calls it belongs in
// this one.

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
