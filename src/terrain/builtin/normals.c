// A terrain's normals, worked out from its heights (architecture.md, Terrain, Size and heights).

#include "terrain/builtin/terrain.h"
#include "cog.h"

cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    const uint32_t left = x ? x - 1 : x, right = x < terrain->squares ? x + 1 : x;
    const uint32_t near = z ? z - 1 : z, far = z < terrain->squares ? z + 1 : z;
    const float rise_x = terrain_get_height(terrain, right, z) - terrain_get_height(terrain, left, z);
    const float rise_z = terrain_get_height(terrain, x, far) - terrain_get_height(terrain, x, near);
    return cog_vec3_normalize((cog_vec3){-rise_x / ((float)(right - left) * terrain->grid_step), 1,
                                         -rise_z / ((float)(far - near) * terrain->grid_step)});
}
