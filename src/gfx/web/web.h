// gfx's web private header: what its web sources share, and what its tests reach.

#ifndef COG_GFX_WEB_H
#define COG_GFX_WEB_H

#include "gfx/gfx.h"

// For tests: the handles cog.js's webgpu.h holds now, each from its creation until the release of its last reference.
uint32_t cog_gfx_web_handle_count(void);

#endif // COG_GFX_WEB_H
