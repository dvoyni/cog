// A terrain's normals, worked out from its heights (architecture.md, Terrain, Size and heights): one at a time for who
// asks, and a rectangle of them for the light.

#include "terrain/builtin/terrain.h"
#include "cog.h"

#include <math.h>

static inline cog_vec3 make_normal(float slope_x, float slope_z) {
    const float up = 1 / sqrtf(slope_x * slope_x + slope_z * slope_z + 1);
    return (cog_vec3){-slope_x * up, up, -slope_z * up};
}

// What the normals along one row of a level's grid are worked out from.
typedef struct slope_row {
    const uint16_t *heights, *near, *far; // the row's, and those on both sides of it, or at an edge itself for one
    uint32_t squares, level;
    float slope_x, slope_z; // of a difference of 1 over one square along x, and between near and far
} slope_row;

static slope_row find_slope_row(const terrain_resource *terrain, uint32_t level, uint32_t z) {
    const uint32_t squares = terrain->squares >> level;
    const uint32_t near = z ? z - 1 : z, far = z < squares ? z + 1 : z;
    const size_t row_size = (size_t)(terrain->squares + 1) << level;
    const float slope = (terrain->highest - terrain->lowest) / 65535 / (terrain->grid_step * (float)(1u << level));
    return (slope_row){&terrain->heights[z * row_size], &terrain->heights[near * row_size],
                       &terrain->heights[far * row_size], squares, level, slope, slope / (float)(far - near)};
}

// The normal at point x of row, squares at most: across the slope over the heights on both sides of it, along x and
// along z, and at an edge over its own and the one within.
static inline cog_vec3 get_normal(const slope_row *row, uint32_t x) {
    const uint32_t left = x ? x - 1 : x, right = x < row->squares ? x + 1 : x;
    const int32_t rise_x = row->heights[right << row->level] - row->heights[left << row->level];
    const int32_t rise_z = row->far[x << row->level] - row->near[x << row->level];
    const float slope_x = (float)rise_x * (right - left == 2 ? row->slope_x / 2 : row->slope_x);
    const float slope_z = (float)rise_z * row->slope_z;
    return make_normal(slope_x, slope_z);
}

// ---- beside holes

// The slope at height, one of terrain's, along the axis on which the next height is stride away, over those before and
// after steps to both sides of it. A hole's mark is none, so there it is taken over half as many, and so on down to its
// own height; 0 where that is all there is.
static float find_slope(const terrain_resource *terrain, const uint16_t *height, size_t stride, uint32_t before,
                        uint32_t after) {
    while (before && terrain_is_hole_mark(terrain, *(height - before * stride))) before /= 2;
    while (after && terrain_is_hole_mark(terrain, height[after * stride])) after /= 2;
    if (!(before + after)) return 0;
    const int32_t rise = height[after * stride] - *(height - before * stride);
    const float range = terrain->highest - terrain->lowest;
    return (float)rise * (range / 65535) / (terrain->grid_step * (float)(before + after));
}

// The normal at grid point x, z, no hole's mark, of a terrain with holes: as get_normal's over the heights span steps
// away on both sides of it. Apart from that one, which has nothing to ask of a height and takes a third of the time.
static cog_vec3 get_normal_beside_holes(const terrain_resource *terrain, uint32_t span, uint32_t x, uint32_t z) {
    const uint32_t squares = terrain->squares, side = squares + 1;
    const uint16_t *height = &terrain->heights[(size_t)z * side + x];
    const uint32_t after_x = squares - x, after_z = squares - z;
    const float slope_x = find_slope(terrain, height, 1, x < span ? x : span, after_x < span ? after_x : span);
    const float slope_z = find_slope(terrain, height, side, z < span ? z : span, after_z < span ? after_z : span);
    return make_normal(slope_x, slope_z);
}

// ---- for who asks, and for the light

cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    if (terrain->has_holes) return get_normal_beside_holes(terrain, 1, x, z);
    const slope_row row = find_slope_row(terrain, 0, z);
    return get_normal(&row, x);
}

// -1 to 1 as 1 to 255, so that 0, the normal of flat land, is exact, as cog:wgsl/terrain reads it back.
static uint8_t pack(float value) {
    return (uint8_t)(value * 127 + 128.5f);
}

void terrain_lay_out_normals(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t level = region->mip, squares = terrain->squares >> level;
    const uint32_t first_x = (uint32_t)region->x, end_x = first_x + (uint32_t)region->size.w;
    const uint32_t first_z = (uint32_t)region->y, end_z = first_z + (uint32_t)region->size.h;
    for (uint32_t row_z = first_z; row_z < end_z; row_z++) {
        const uint32_t z = row_z < squares ? row_z : squares;
        const slope_row row = find_slope_row(terrain, level, z);
        for (uint32_t column = first_x; column < end_x; column++) {
            const uint32_t x = column < squares ? column : squares;
            cog_vec3 normal = {0, 1, 0};
            if (terrain->has_holes) {
                uint32_t land_x = x << level, land_z = z << level;
                if (terrain_find_land(terrain, level, &land_x, &land_z))
                    normal = get_normal_beside_holes(terrain, 1u << level, land_x, land_z);
            } else {
                normal = get_normal(&row, x);
            }
            *texels++ = pack(normal.x);
            *texels++ = pack(normal.z);
        }
    }
}
