#pragma once
#include <cog.h>
float land_noise(float x, float y, uint32_t seed);   // -0.7 to 0.7 or so
cog_terrain create_land(const cog_core_api *core, const cog_terrain_api *terrain);   // its corner at 0, 0, 4096 m a side
