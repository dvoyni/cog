// Images on the web: the browser is to decode them, through cog.js (architecture.md, External libraries), in this
// step's place; until it does, none decodes, and an image texture fails, logged with its id (gfx.h, Images).

#include "gfx/gfx.h"

#include <stdio.h>

bool cog_gfx_image_decode(cog_bytes, cog_gfx_image *, char *why, size_t why_size) {
    snprintf(why, why_size, "images are not decoded on the web yet");
    return false;
}
