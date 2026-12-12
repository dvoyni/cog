// stb_image, compiled into cog with internal linkage, so that a game with its
// own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the image decoding that calls it belongs
// in this one. The web decodes images in the browser.

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
