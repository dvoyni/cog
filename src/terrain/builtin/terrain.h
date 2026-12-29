// terrain's private header: what each part of it offers the rest (architecture.md, Terrain).

#ifndef COG_TERRAIN_H
#define COG_TERRAIN_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// terrain's api's functions, which api.c puts in its struct (api.md, terrain), named terrain_<field>. Its own files
// call them directly; every other module reaches them through the registry.
cog_component terrain_component(void);
COG_THREADSAFE cog_terrain terrain_create(cog_resource res, const cog_terrain_desc *desc);
COG_THREADSAFE void terrain_destroy(cog_terrain terrain);
void terrain_get_points(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);

// ---- the component and the resource (terrain.c)

// Registers cog_terrain with ecs, once, and describes it (architecture.md, ECS, Described components), as terrain is
// registered, so after ecs is: the process ends with a fatal log without it, or where a component has its name already.
void terrain_register_component(void);

#define TERRAIN_MIN_SQUARES 16u     // a patch's, a side
#define TERRAIN_MAX_SQUARES 4096u   // a side

// What a cog_terrain's handle holds. It is freed on the main thread, at step 2 of the frame after its destroy, so
// whoever reads it keeps it until the frame ends.
typedef struct terrain_resource {
    uint32_t squares;     // a side
    float grid_step;
    float lowest, highest;
    uint16_t heights[];   // (squares + 1)^2, as cog_terrain_desc has them
} terrain_resource;

// What terrain holds once it is READY, NULL before, silently, and for one that failed; NULL for a stale handle and for
// another type's too, failing call.
COG_THREADSAFE const terrain_resource *terrain_read(cog_terrain terrain, const char *call);

// The height at grid point x, z, squares at most each, in metres above the terrain's entity.
static inline float terrain_get_height(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    const uint16_t height = terrain->heights[(size_t)z * (terrain->squares + 1) + x];
    return cog_lerp(terrain->lowest, terrain->highest, (float)height / 65535);
}

// ---- normals (normals.c)

// The unit normal at grid point x, z, squares at most each: across the slope over the heights on both sides of it,
// along x and along z, and at an edge over its own and the one within.
cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z);

// ---- a world's terrains (questions.c)

// A terrain as an entity shows it.
typedef struct terrain_placed {
    cog_entity entity;
    const terrain_resource *terrain;
    cog_vec3 corner; // its place in the world, of least x and z
} terrain_placed;

// Every terrain of world that is READY, *count of them, in the world's order and as the entities stand now, in arena.
// None for {0}, silently, and for a stale world, failing call. Several threads may ask at once, while none makes
// another call on the world or writes it.
const terrain_placed *terrain_list_placed(cog_world world, cog_arena *arena, uint32_t *count, const char *call);

#endif
