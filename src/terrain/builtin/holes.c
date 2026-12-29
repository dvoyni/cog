// A terrain's holes (architecture.md, Terrain, Holes): the mask they are cut by, and the land that stands in for a
// hole's mark, which is no height, wherever the GPU reads one.

#include "terrain/builtin/terrain.h"
#include "cog.h"

void terrain_lay_out_holes(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t first_x = (uint32_t)region->x, end_x = first_x + (uint32_t)region->size.w;
    const uint32_t first_z = (uint32_t)region->y, end_z = first_z + (uint32_t)region->size.h;
    for (uint32_t z = first_z; z < end_z; z++)
        for (uint32_t x = first_x; x < end_x; x++) *texels++ = terrain_is_square_land(terrain, x, z) ? 255 : 0;
}

// Whether there may be land reach points away from grid point x, z, by what each patch has: a quick no in the middle of
// a wide hole, over which a search of every point would take long.
static bool may_have_land_near(const terrain_resource *terrain, uint32_t x, uint32_t z, uint32_t reach) {
    uint32_t level = 0;
    while (terrain->patch_squares << level < reach) level++;
    const uint32_t side = terrain->patch_squares << level, last = terrain_count_patches(terrain, level) - 1;
    for (uint32_t near_z = z > reach ? (z - reach) / side : 0; near_z <= last && near_z * side <= z + reach; near_z++) {
        for (uint32_t near_x = x > reach ? (x - reach) / side : 0; near_x <= last && near_x * side <= x + reach;
             near_x++) {
            const terrain_height_range *range = terrain_get_patch_range(terrain, level, near_x, near_z);
            if (range->least <= range->greatest) return true;
        }
    }
    return false;
}

// Points of a terrain's grid, the last ones included.
typedef struct grid_area {
    int32_t first_x, first_z, last_x, last_z;
} grid_area;

// Moves *x, *z to the point of area nearest to it that is no hole's mark, reach points away at most along either axis,
// and leaves them where there is none.
static bool find_land_in(const terrain_resource *terrain, grid_area area, int32_t reach, uint32_t *x, uint32_t *z) {
    const int32_t at_x = (int32_t)*x, at_z = (int32_t)*z;
    for (int32_t distance = 1; distance <= reach; distance++) {
        for (int32_t row = at_z - distance; row <= at_z + distance; row++) {
            if (row < area.first_z || row > area.last_z) continue;
            const uint16_t *heights = &terrain->heights[(size_t)row * (terrain->squares + 1)];
            // All of the first and the last row of those so far away, and both ends of the rows between.
            const int32_t next = row == at_z - distance || row == at_z + distance ? 1 : 2 * distance;
            for (int32_t column = at_x - distance; column <= at_x + distance; column += next) {
                if (column < area.first_x || column > area.last_x) continue;
                if (terrain_is_hole_mark(terrain, heights[column])) continue;
                *x = (uint32_t)column, *z = (uint32_t)row;
                return true;
            }
        }
    }
    return false;
}

bool terrain_find_land_beside_mark(const terrain_resource *terrain, uint32_t level, uint32_t *x, uint32_t *z) {
    const int32_t squares = (int32_t)terrain->squares, at_x = (int32_t)*x, at_z = (int32_t)*z;
    // From a square's corner to the furthest land in it, and in one twice as large, as which it slides.
    const int32_t reach = (2 << level) - 1;
    if (!may_have_land_near(terrain, *x, *z, (uint32_t)reach)) return false;
    // Along an edge first, which a terrain beside it has too, so that the two part nowhere. At a corner, where four
    // may meet, each has two of the four edges alone.
    if (at_x == 0 || at_x == squares)
        if (find_land_in(terrain, (grid_area){at_x, 0, at_x, squares}, reach, x, z)) return true;
    if (at_z == 0 || at_z == squares)
        if (find_land_in(terrain, (grid_area){0, at_z, squares, at_z}, reach, x, z)) return true;
    return find_land_in(terrain, (grid_area){0, 0, squares, squares}, reach, x, z);
}
