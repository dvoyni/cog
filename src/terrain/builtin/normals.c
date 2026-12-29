// A terrain's normals, worked out from its heights (architecture.md, Terrain, Size and heights): one at a time for who
// asks, and a rectangle of them for the light.

#include "terrain/builtin/terrain.h"
#include "cog.h"

#include <math.h>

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
    const float up = 1 / sqrtf(slope_x * slope_x + slope_z * slope_z + 1);
    return (cog_vec3){-slope_x * up, up, -slope_z * up};
}

cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    const slope_row row = find_slope_row(terrain, 0, z);
    return get_normal(&row, x);
}

// -1 to 1 as 1 to 255, so that 0, the normal of flat land, is exact, as cog:wgsl/terrain reads it back.
static uint8_t pack(float value) {
    return (uint8_t)(value * 127 + 128.5f);
}

void terrain_lay_out_normals(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t squares = terrain->squares >> region->mip;
    const uint32_t first_x = (uint32_t)region->x, end_x = first_x + (uint32_t)region->size.w;
    const uint32_t first_z = (uint32_t)region->y, end_z = first_z + (uint32_t)region->size.h;
    for (uint32_t z = first_z; z < end_z; z++) {
        const slope_row row = find_slope_row(terrain, region->mip, z < squares ? z : squares);
        for (uint32_t x = first_x; x < end_x; x++) {
            const cog_vec3 normal = get_normal(&row, x < squares ? x : squares);
            *texels++ = pack(normal.x);
            *texels++ = pack(normal.z);
        }
    }
}
