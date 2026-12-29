// A terrain's normals, worked out from its heights (architecture.md, Terrain, Size and heights): one at a time for who
// asks, and a rectangle of them for the light.

#include "terrain/builtin/terrain.h"
#include "cog.h"

#include <math.h>

// The slope at height, one of terrain's, along the axis on which the next height is stride away, over those before and
// after steps to both sides of it. A hole's mark is none, so there it is taken over half as many, and so on down to its
// own height; 0 where that is all there is.
static inline float find_slope(const terrain_resource *terrain, const uint16_t *height, size_t stride, uint32_t before,
                               uint32_t after) {
    while (before && terrain_is_hole_mark(terrain, *(height - before * stride))) before /= 2;
    while (after && terrain_is_hole_mark(terrain, height[after * stride])) after /= 2;
    if (!(before + after)) return 0;
    const int32_t rise = height[after * stride] - *(height - before * stride);
    return (float)rise * ((terrain->highest - terrain->lowest) / 65535 / terrain->grid_step) / (float)(before + after);
}

// The normal at grid point x, z, no hole's mark: across the slope over the heights span steps away on both sides of it,
// along x and along z, and at an edge over its own and the one within.
static inline cog_vec3 get_normal(const terrain_resource *terrain, uint32_t span, uint32_t x, uint32_t z) {
    const uint32_t squares = terrain->squares, side = squares + 1;
    const uint16_t *height = &terrain->heights[(size_t)z * side + x];
    const float slope_x = find_slope(terrain, height, 1, x < span ? x : span, squares - x < span ? squares - x : span);
    const float slope_z =
        find_slope(terrain, height, side, z < span ? z : span, squares - z < span ? squares - z : span);
    const float up = 1 / sqrtf(slope_x * slope_x + slope_z * slope_z + 1);
    return (cog_vec3){-slope_x * up, up, -slope_z * up};
}

cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    return get_normal(terrain, 1, x, z);
}

// -1 to 1 as 1 to 255, so that 0, the normal of flat land, is exact, as cog:wgsl/terrain reads it back.
static uint8_t pack(float value) {
    return (uint8_t)(value * 127 + 128.5f);
}

void terrain_lay_out_normals(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t level = region->mip, squares = terrain->squares >> level;
    const uint32_t first_x = (uint32_t)region->x, end_x = first_x + (uint32_t)region->size.w;
    const uint32_t first_z = (uint32_t)region->y, end_z = first_z + (uint32_t)region->size.h;
    for (uint32_t row = first_z; row < end_z; row++) {
        for (uint32_t column = first_x; column < end_x; column++) {
            uint32_t x = (column < squares ? column : squares) << level, z = (row < squares ? row : squares) << level;
            const bool is_land = terrain_find_land(terrain, level, &x, &z);
            const cog_vec3 normal = is_land ? get_normal(terrain, 1u << level, x, z) : (cog_vec3){0, 1, 0};
            *texels++ = pack(normal.x);
            *texels++ = pack(normal.z);
        }
    }
}
