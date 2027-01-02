// cog/plugins/terrain.h: terrain's api: large land, made of square terrains of heights. Transcribed from docs/api.md,
// terrain; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TERRAIN_H
#define COG_PUBLIC_TERRAIN_H

#include "../plugin.h"
#include "../math.h"
#include "../core.h"
#include "gfx.h"
#include "ecs.h"

#ifdef __cplusplus
extern "C" {
#endif

// Large land: square terrains of heights, side by side with no seam, simpler with distance, with holes and painted
// grounds. All terrains of a scene are of one number of squares and one grid step, and none is turned or scaled, by its
// own transform or by one above it: cog assumes it, and warns once of a terrain that is not so, naming what differs, and
// draws it as it comes. See architecture.md, Terrain.

// A terrain: its heights, its holes and its splat maps, a resource which any number of entities may show, and the
// component by which an entity shows it, beside its cog_transform, whose place is the terrain's corner of least x and
// z. Its look is the entity's cog_material: scene_api->update gives one without it the terrain's own, or
// "cog:materials/terrain". Described, so prefabs, saves and an agent's tools hold its id, never its heights.
typedef struct cog_terrain { uint64_t id; } cog_terrain;

// The height, in metres, that stands for a hole, and for where there is no terrain.
#define COG_TERRAIN_HOLE (-1.0e30f)

// All that is pointed at is copied.
typedef struct cog_terrain_desc {
    uint32_t         squares;         // a side: a power of two, patch_squares to 4096
    float            grid_step;       // metres from one height to the next; above 0
    float            lowest;          // metres above the entity that 0 stands for, and 65535; for good
    float            highest;         // above lowest
    const uint16_t  *heights;         // (squares + 1)^2, rows towards +Z, each towards +X, the first at the entity
    bool             holes;           // 65535 is a hole, taking out every square that touches it; else a height
    uint32_t         patch_squares;   // 16, 32 or 64; 0 = 16. Larger ones are fewer to choose and more triangles
    uint32_t         splat_points;    // a side of each splat map: 2^n + 1, squares + 1 at most
    const uint8_t   *splat_maps[2];   // splat_points^2 of 4 bytes, a weight for each of 4 grounds, rows as heights';
                                      // the second may be NULL, and the first where there are none: the set's ground 0
    const uint32_t  *grounds;         // the number in the material's set of each channel, the first map's then the
                                      // second's; NULL = 0, 1, 2 and so on
    uint32_t         ground_count;    // how many channels count, 4 at most for each splat map; 0 = all
    cog_gfx_texture  color_picture;   // the whole land from above, for far away, its outermost pixels on the terrain's
                                      // edges; 0 = none. The game's to keep and destroy
} cog_terrain_desc;

// A place on the ground. All zero where there is no terrain, a hole, or one still loading.
typedef struct cog_terrain_point {
    cog_entity terrain;    // the entity that shows it
    cog_vec3   position;   // in the world, on the triangle that is drawn from close by
    cog_vec3   normal;     // unit, smooth: mixed from the four heights' around, as the light has it
    uint32_t   ground;     // the number in the material's set of the ground there is most of
} cog_terrain_point;

typedef struct cog_terrain_hit {
    cog_terrain_point point;
    float             distance;   // along the ray
} cog_terrain_hit;

// A rectangle of a world's grid points, counted in grid steps from the world's origin.
typedef struct cog_terrain_area {
    int32_t  x, z;           // its least corner
    uint32_t width, depth;   // points along x and along z
} cog_terrain_area;

// How land is drawn, for the whole game, since terrains side by side with other numbers would part along their edge.
// What a new game has is beside each field.
typedef struct cog_terrain_settings {
    float picture_start, picture_end;   // metres from the camera from where a colour picture is mixed in, 0 or more,
                                        // and from where it is alone, above picture_start; 200, 300
    float square_pixels;                // a square that covers fewer pixels doubles in size, above 0; 6
    float slide;                        // the last part of a level's range over which its vertices slide to the next,
                                        // above 0 and up to 0.5; 0.15
} cog_terrain_settings;

COG_STATIC_ASSERT(sizeof(cog_terrain_settings) == 16, "cog_terrain_settings' layout");

typedef struct cog_terrain_api {
    cog_component (*component)(void);   // holds a cog_terrain

    // A size that is no 2^n squares, or fewer than a patch's, returns 0 and sets the last error, naming those that fit,
    // as every other value the desc does not allow does.
    COG_THREADSAFE cog_terrain (*create)(cog_resource res, const cog_terrain_desc *desc);
    COG_THREADSAFE cog_terrain (*get)(const char *id);   // "levels/hills.terrain.json"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*destroy)(cog_terrain terrain);

    // What is asked and changed is a world's land, whichever terrains it is made of, as their entities stand at the
    // call, before any scene_api->update, shown or not and on any layers. It is the true ground, never the simpler one
    // that is drawn far away, and needs no GPU. A terrain still loading is not there yet. The normals along an edge
    // alone are as the last scene_api->update left them: a neighbour counts in them from the first that finds it, and
    // stays once it has gone.

    // The ground under each of count places, or over it: a place's y is not read. points: count of them. From any
    // threads at once, while none makes another call on the world, writes it or changes a terrain.
    void (*get_points)(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);
    // The nearest place where ray meets the ground, from above alone and through holes; false, with *hit zeroed, for
    // none. scene_api->raycast leaves terrains out: for the nearest of both, cast both and compare the distances. From
    // threads as get_points.
    bool (*raycast)(cog_world world, cog_ray ray, cog_terrain_hit *hit);

    // Heights in metres, in the world, of area's points, width * depth of them, rows towards +Z, each towards +X. A
    // read gives COG_TERRAIN_HOLE for a hole and where there is no terrain. A write changes every terrain under area,
    // the row that two share in both, and is seen in the same frame; a read after it gives what it wrote. A height
    // outside a terrain's lowest to highest is cut to them, and COG_TERRAIN_HOLE opens a hole, which a height closes, in
    // a terrain made with holes: in another the point stays, which is warned of once. Where there is no terrain a write
    // does nothing. A write to a terrain that loads again is held until it has. The changes live as long as the
    // terrain does: a save holds none, and core_api->resource_reload brings its file's back. Best kept to about
    // 256 x 256 points a frame.
    void (*read_heights)(cog_world world, cog_terrain_area area, float *heights);
    void (*write_heights)(cog_world world, cog_terrain_area area, const float *heights);
    // How much of ground, a number in the material's set, there is at area's points, 0 to 255, laid out as heights. A
    // write shares out what is left among the point's other grounds, in proportion, and where there are none ground has
    // the point whole, whatever is written. Where a splat map has fewer points than there are heights only those on its
    // points count, and a read between them mixes. A terrain that does not have ground reads 0, as where there is none,
    // and is not painted, which is warned of once: list it in grounds from the start. All else is as for heights.
    void (*read_ground)(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t *weights);
    void (*write_ground)(cog_world world, cog_terrain_area area, uint32_t ground, const uint8_t *weights);

    // Every field counts from the next frame drawn, and nothing is compiled for it. Refused whole, with the last error
    // and nothing changed, for a field outside its range, not finite, and for NULL. A struct filled from nothing is not
    // the defaults: begin from get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_terrain_settings *settings);
    COG_THREADSAFE cog_terrain_settings (*get_settings)(void);   // what was last set, or the defaults
} cog_terrain_api;

#define COG_TERRAIN_API         "cog.terrain"
#define COG_TERRAIN_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_terrain_api *cog_terrain_api_get(void);   // the registered terrain at this header's version, or NULL

// Registers terrain's plugin, which neither cog_plugin_register_builtins nor cog_plugin_register_builtins_3d does:
// cog's, under COG_TERRAIN_API, in the place of whatever is there, with the loader of "*.terrain.json". Requires core,
// platform, gfx, ecs and scene, and for a file that names a material, cog_material_loader_register. It registers its
// component with ecs and its loader with core, so their plugins come before it, and a game's own components after:
// without them, or with a component of its name, it ends the process with a fatal log.
COG_API void cog_terrain_builtin_register(void);

static inline const cog_terrain_api *cog_terrain_api_get(void) {
    return (const cog_terrain_api *)cog_api_get(COG_TERRAIN_API, COG_TERRAIN_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TERRAIN_H
