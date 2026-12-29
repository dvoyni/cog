// cog/plugins/terrain.h: terrain's api: large land, made of square terrains of heights. Transcribed from docs/api.md,
// terrain; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TERRAIN_H
#define COG_PUBLIC_TERRAIN_H

#include "../plugin.h"
#include "../math.h"
#include "../core.h"
#include "ecs.h"

#ifdef __cplusplus
extern "C" {
#endif

// Large land: square terrains of heights, side by side. All terrains of a scene are of one number of squares and one
// grid step, and none is turned or scaled, by its own transform or by one above it: cog assumes it. See
// architecture.md, Terrain.

// A terrain: its heights and its holes, a resource which any number of entities may show, and the component by which an
// entity shows it, beside its cog_transform, whose place is the terrain's corner of least x and z. Described, so
// prefabs, saves and an agent's tools hold its id, never its heights.
typedef struct cog_terrain { uint64_t id; } cog_terrain;

// All that is pointed at is copied.
typedef struct cog_terrain_desc {
    uint32_t         squares;         // a side: a power of two, patch_squares to 4096
    float            grid_step;       // metres from one height to the next; above 0
    float            lowest;          // metres above the entity that 0 stands for, and 65535; for good
    float            highest;         // above lowest
    const uint16_t  *heights;         // (squares + 1)^2, rows towards +Z, each towards +X, the first at the entity
    bool             holes;           // 65535 is a hole, taking out every square that touches it; else a height
    uint32_t         patch_squares;   // 16, 32 or 64; 0 = 16. Larger ones are fewer to choose and more triangles
} cog_terrain_desc;

// A place on the ground. All zero where there is no terrain, a hole, or one still loading.
typedef struct cog_terrain_point {
    cog_entity terrain;    // the entity that shows it
    cog_vec3   position;   // in the world, on the triangle that is drawn from close by
    cog_vec3   normal;     // unit, smooth: mixed from the four heights' around, as the light has it
} cog_terrain_point;

typedef struct cog_terrain_hit {
    cog_terrain_point point;
    float             distance;   // along the ray
} cog_terrain_hit;

typedef struct cog_terrain_api {
    cog_component (*component)(void);   // holds a cog_terrain

    // A size that is no 2^n squares, or fewer than a patch's, returns 0 and sets the last error, naming those that fit,
    // as every other value the desc does not allow does.
    COG_THREADSAFE cog_terrain (*create)(cog_resource res, const cog_terrain_desc *desc);
    COG_THREADSAFE cog_terrain (*get)(const char *id);   // "levels/hills.terrain.json"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*destroy)(cog_terrain terrain);

    // What is asked is of a world's land, whichever terrains it is made of, as their entities stand at the call, before
    // any scene_api->update, shown or not and on any layers. It is the true ground, never the simpler one that is drawn
    // far away, and needs no GPU. A terrain still loading is not there yet. The normals along an edge alone are as the
    // last scene_api->update left them: a neighbour counts in them from the first that finds it, and stays once it has
    // gone.

    // The ground under each of count places, or over it: a place's y is not read. points: count of them. From any
    // threads at once, while none makes another call on the world, writes it or changes a terrain.
    void (*get_points)(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);
    // The nearest place where ray meets the ground, from above alone and through holes; false, with *hit zeroed, for
    // none. scene_api->raycast leaves terrains out: for the nearest of both, cast both and compare the distances. From
    // threads as get_points.
    bool (*raycast)(cog_world world, cog_ray ray, cog_terrain_hit *hit);
} cog_terrain_api;

#define COG_TERRAIN_API         "cog.terrain"
#define COG_TERRAIN_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_terrain_api *cog_terrain_api_get(void);   // the registered terrain at this header's version, or NULL

// Registers terrain's plugin, which neither cog_plugin_register_builtins nor cog_plugin_register_builtins_3d does:
// cog's, under COG_TERRAIN_API, in the place of whatever is there, with the loader of "*.terrain.json". Requires core,
// platform, ecs and scene. It registers its component with ecs and its loader with core, so their plugins come before
// it, and a game's own components after: without them, or with a component of its name, it ends the process with a
// fatal log.
COG_API void cog_terrain_builtin_register(void);

static inline const cog_terrain_api *cog_terrain_api_get(void) {
    return (const cog_terrain_api *)cog_api_get(COG_TERRAIN_API, COG_TERRAIN_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TERRAIN_H
