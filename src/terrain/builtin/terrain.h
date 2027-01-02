// terrain's private header: what each part of it offers the rest (architecture.md, Terrain).

#ifndef COG_TERRAIN_H
#define COG_TERRAIN_H

#include "cog.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// terrain's api's functions, which api.c puts in its struct (api.md, terrain), named terrain_<field>. Its own files
// call them directly; every other module reaches them through the registry.
cog_component terrain_component(void);
COG_THREADSAFE cog_terrain terrain_create(cog_resource res, const cog_terrain_desc *desc);
COG_THREADSAFE cog_terrain terrain_get(const char *id);
COG_THREADSAFE void terrain_destroy(cog_terrain terrain);
void terrain_get_points(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);
bool terrain_raycast(cog_world world, cog_ray ray, cog_terrain_hit *hit);
void terrain_read_heights(cog_world world, cog_terrain_area area, float *heights);
void terrain_write_heights(cog_world world, cog_terrain_area area, const float *heights);
void terrain_read_ground(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t *weights);
void terrain_write_ground(cog_world world, cog_terrain_area area, uint32_t ground, const uint8_t *weights);
COG_THREADSAFE void terrain_set_settings(const cog_terrain_settings *given);
COG_THREADSAFE cog_terrain_settings terrain_get_settings(void);

// ---- settings (settings.c)

// What land is drawn by in the frame that is drawn now: the same in all of it, whatever is set meanwhile, so that its
// views agree, and what chooses a patch's level with what slides its vertices. The main thread's.
cog_terrain_settings terrain_get_drawn_settings(void);

// ---- the component and the resource (terrain.c)

// Registers cog_terrain with ecs, once, and describes it (architecture.md, ECS, Described components), as terrain is
// registered, so after ecs is: the process ends with a fatal log without it, or where a component has its name already.
void terrain_register_component(void);

#define TERRAIN_DEFAULT_PATCH_SQUARES 16u   // a side
#define TERRAIN_MAX_SQUARES 4096u   // a side
#define TERRAIN_HOLE_MARK 65535u
#define TERRAIN_SPLAT_GROUNDS 4u    // that a splat map has weights for
#define TERRAIN_MAX_SPLAT_MAPS 2u
#define TERRAIN_MAX_GROUNDS (TERRAIN_SPLAT_GROUNDS * TERRAIN_MAX_SPLAT_MAPS)

// What the GPU has of a terrain (gpu_copy.c), and what is kept of its neighbours and of the normals along its edges
// (normals.c).
typedef struct terrain_gpu_copy terrain_gpu_copy;
typedef struct terrain_edges terrain_edges;

// The least and the greatest height at a patch's grid points, those on its edges too, as cog_terrain_desc has them,
// holes' marks left out: where all are, least is above greatest.
typedef struct terrain_height_range {
    uint16_t least, greatest;
} terrain_height_range;

static inline bool terrain_has_land(terrain_height_range range) {
    return range.least <= range.greatest;
}

static inline terrain_height_range terrain_join_ranges(terrain_height_range one, terrain_height_range other) {
    return (terrain_height_range){one.least < other.least ? one.least : other.least,
                                  one.greatest > other.greatest ? one.greatest : other.greatest};
}

// Points of a terrain's grid, the last ones included.
typedef struct terrain_grid_area {
    int32_t first_x, first_z, last_x, last_z;
} terrain_grid_area;

// Areas of heights that changed, or of splat points, together all that did and as little else as so few may hold.
typedef struct terrain_area_list {
    uint32_t count;
    terrain_grid_area items[32];
} terrain_area_list;

// The grounds of a terrain's splat maps: the number in the material's set of each channel that counts, the first map's
// and then the second's.
typedef struct terrain_ground_list {
    uint32_t numbers[TERRAIN_MAX_GROUNDS];
    uint32_t count;
} terrain_ground_list;

// A terrain, whole. What its handle holds of it is let go of on the main thread, at step 2 of the frame after its
// destroy, or after its file's next load took its place, so whoever reads it keeps it until the frame ends.
typedef struct terrain_resource {
    uint32_t holder_count;    // atomically
    terrain_gpu_copy *gpu_copy; // the main thread's; NULL until it is first drawn
    uint32_t squares;       // a side
    uint32_t patch_squares; // a patch's, a side
    float grid_step;
    float lowest, highest;
    bool has_holes;         // a height of TERRAIN_HOLE_MARK is no height but a hole
    terrain_height_range *patch_ranges; // of every patch of every level, the finest first (patches.c); behind heights
    terrain_edges *edges; // written by scene_api->update alone
    // Where heights changed (changes.c): since the last scene_api->update; during one, what it follows, a neighbour's
    // near the edge among it, whose areas may lie past the terrain's own; and that since, until the GPU's copy has it.
    terrain_area_list changed_areas, areas_to_follow, undrawn_areas;
    uint32_t drawn_change_count; // how many times those went into it, paint not among them
    terrain_area_list undrawn_paint; // where splat maps changed, in their points, until the GPU's copy has it
    bool is_warned_of_hole, is_warned_of_paint; // atomically
    uint32_t splat_map_count;
    // Those: (splat_squares + 1)^2 of a weight for each of 4 grounds, core_api->alloc's. NULL past the last.
    uint8_t *splat_maps[TERRAIN_MAX_SPLAT_MAPS];
    uint32_t splat_squares; // a side of both, between their points
    terrain_ground_list grounds;
    cog_gfx_texture color_picture; // 0 = none
    cog_material material;  // the one its file names; 0 = none
    // The last material whose set was compared with grounds, how many that has, and whether it lacked one: scene's
    // draw's, but that a write which paints with a ground past the set has it compared again.
    cog_material checked_material;
    uint32_t checked_set_size;
    bool is_warned_of_ground;
    uint16_t heights[];   // (squares + 1)^2, as cog_terrain_desc has them
} terrain_resource;

// A new one of those, held once, whose heights the caller fills, and then has its patches measured, before anyone else
// sees it.
COG_THREADSAFE terrain_resource *terrain_resource_make(uint32_t squares, uint32_t patch_squares, float grid_step,
                                                       float lowest, float highest, bool has_holes);

// Whether a patch may have squares a side.
static inline bool terrain_is_patch_size(uint64_t squares) {
    return squares == 16 || squares == 32 || squares == 64;
}

// Holds terrain once more, and lets go of one hold, which frees it, the GPU's copy with it, after the last.
COG_THREADSAFE void terrain_resource_hold(terrain_resource *terrain);
COG_THREADSAFE void terrain_resource_release(terrain_resource *terrain);

// What terrain holds once it is whole, NULL before, silently, and for one that failed; NULL for a stale handle and for
// another type's too, failing call. One loading again gives what it held until that is whole.
COG_THREADSAFE terrain_resource *terrain_read(cog_terrain terrain, const char *call);

// What is drawn of terrain, NULL for nothing, silently: what it holds once the GPU has a copy, which this begins where
// it has none, and until then what was drawn before, where its file was loaded again. It is kept until the frame has
// been drawn. The main thread's.
terrain_resource *terrain_read_drawn(cog_terrain terrain);

// A write to one terrain, of heights or of how much there is of a ground.
typedef struct terrain_write {
    cog_terrain terrain;
    cog_vec3 corner;        // where an entity shows it
    cog_terrain_area area;  // of the world
    const float *heights;   // of all of area; NULL for a write of a ground
    const uint8_t *weights; // as heights, and NULL for a write of those
    uint32_t ground;        // the one weights are of, its number in the material's set
} terrain_write;

// What terrain holds, to be written now, once the writes held for it are made. NULL where there is none, or where it
// loads again, which keeps a copy of write, made into what it loads before anyone sees that. write may be NULL.
terrain_resource *terrain_begin_write(cog_terrain terrain, const terrain_write *write);

// Writes what a log calls terrain into name: its id, or its handle where it has none.
void terrain_write_name(cog_terrain terrain, char *name, size_t size);

// Whether height, one of terrain's, is the mark of a hole.
static inline bool terrain_is_hole_mark(const terrain_resource *terrain, uint16_t height) {
    return terrain->has_holes && height == TERRAIN_HOLE_MARK;
}

// Whether the square from grid point x, z to the next along both, below squares each, is land: a hole takes out every
// square that touches its mark. All that is drawn and asked goes by this alone.
static inline bool terrain_is_square_land(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    const uint16_t *near = &terrain->heights[(size_t)z * (terrain->squares + 1) + x];
    const uint16_t *far = near + terrain->squares + 1;
    return !terrain_is_hole_mark(terrain, near[0]) && !terrain_is_hole_mark(terrain, near[1]) &&
           !terrain_is_hole_mark(terrain, far[0]) && !terrain_is_hole_mark(terrain, far[1]);
}

// The highest number that is a height of terrain's: the one below the mark of a hole, where there are holes.
static inline uint16_t terrain_get_highest_number(const terrain_resource *terrain) {
    return terrain->has_holes ? TERRAIN_HOLE_MARK - 1 : UINT16_MAX;
}

// What one of terrain's heights stands for, in metres above the terrain's entity.
static inline float terrain_get_metres(const terrain_resource *terrain, uint16_t height) {
    return cog_lerp(terrain->lowest, terrain->highest, (float)height / 65535);
}

// The height at grid point x, z, squares at most each, no hole's mark, in metres above the terrain's entity.
static inline float terrain_get_height(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    return terrain_get_metres(terrain, terrain->heights[(size_t)z * (terrain->squares + 1) + x]);
}

// A load of a terrain's file, which goes on once its loader has returned.
typedef struct terrain_object terrain_object;
typedef struct terrain_load {
    terrain_object *object;
    uint32_t number;
} terrain_load;

// Begins a load into res, inside its id's loader: a terrain that is PENDING until one of the two below ends the load,
// once, from any thread. object is NULL where the id was unloaded meanwhile, and there is nothing to end.
COG_THREADSAFE terrain_load terrain_begin_load(cog_resource res);

// Whether what load reads is of no use any more, its id unloaded, failed or loading anew. It stays so.
COG_THREADSAFE bool terrain_is_load_over(terrain_load load);

// Takes terrain, held once, which reads READY and whole from now on, or is freed where load is over. It may be
// NULL there alone.
COG_THREADSAFE void terrain_end_load(terrain_load load, terrain_resource *terrain);

// Fails load's id for why, unless load is over.
COG_THREADSAFE void terrain_fail_load(terrain_load load, const char *why);

// ---- a terrain's file (loader.c)

// Registers the loader of "*.terrain.json" with core.
void terrain_register_loader(void);

// ---- holes (holes.c)

// Lays out the texels of region of the holes' mask, a texel for each square: 0 in a hole, 255 on land.
void terrain_lay_out_holes(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels);

// How far away along either axis the land that stands in for a mark of level's grid may be, in grid steps, and so how
// far a height that changes may change what stands at a mark: from a square's corner to the furthest land in it, and in
// one twice as large, as which it slides.
static inline uint32_t terrain_get_land_reach(uint32_t level) {
    return (2u << level) - 1;
}

// terrain_find_land for a hole's mark.
bool terrain_find_land_beside_mark(const terrain_resource *terrain, uint32_t level, uint32_t *x, uint32_t *z);

// Moves *x, *z, a grid point of level, to the land that stands in for it on the GPU: itself, or for a hole's mark the
// nearest to it, whatever the level, within terrain_get_land_reach. false where there is none, so that no pixel shows
// what stands there. It goes by the patches' ranges too, so they are measured first.
//
// Near by no pixel shows a mark at all, but simpler land has only every second, fourth or eighth height, and a mark
// among them is the corner of a square that has land in it still. At its number it would be a spike beside the hole.
static inline bool terrain_find_land(const terrain_resource *terrain, uint32_t level, uint32_t *x, uint32_t *z) {
    const uint16_t height = terrain->heights[(size_t)*z * (terrain->squares + 1) + *x];
    return !terrain_is_hole_mark(terrain, height) || terrain_find_land_beside_mark(terrain, level, x, z);
}

// ---- grounds (grounds.c)

// Whether a splat map of points a side fits a terrain of squares: 2^n + 1 of them, as many as its heights or fewer.
bool terrain_is_splat_size(uint32_t squares, uint32_t points);

// The grounds of count channels, TERRAIN_MAX_GROUNDS at most: numbers, or 0, 1, 2 and so on for NULL.
terrain_ground_list terrain_make_grounds(const uint32_t *numbers, uint32_t count);

// Has terrain, which no one else sees yet, keep count splat_maps, core_api->alloc's, points a side, the channels that
// grounds leaves out at 0. grounds of count 0 are 0, 1, 2 and so on, one for each channel.
void terrain_take_splat_maps(terrain_resource *terrain, uint8_t *const *splat_maps, uint32_t count, uint32_t points,
                             terrain_ground_list grounds);

// Lays out the texels of region of the splat maps' texture, a layer for each map, a byte for each of its grounds, the
// last point repeated past them.
// A texel of a mip is the mean of the points around it, the nearer the more, up to the next texel on each side: made of
// the points alone and not of the mip above it, so any region of it may be made alone. One on the terrain's edge is the
// mean along the edge, and one on its corner the point there, so that two terrains side by side have the same.
void terrain_lay_out_splat_maps(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels);

// The number in the material's set of the ground there is most of at x, z, in grid steps from the corner, 0 to squares:
// of two alike the first in grounds.
uint32_t terrain_get_ground(const terrain_resource *terrain, float x, float z);

// A terrain's channels, parted for one of its grounds. The others are in the order of their numbers, so that two
// terrains that hold the same grounds in other channels round alike.
typedef struct terrain_ground_channels {
    uint32_t own[TERRAIN_MAX_GROUNDS], others[TERRAIN_MAX_GROUNDS]; // own has several for a number listed as often
    uint32_t own_count, other_count;
} terrain_ground_channels;

terrain_ground_channels terrain_find_channels(const terrain_resource *terrain, uint32_t ground);

// How much there is of the ground of channels, some of terrain's own, at grid point x, z, squares at most each: 0 to
// 255, mixed between splat points as it is drawn.
uint8_t terrain_get_weight(const terrain_resource *terrain, const terrain_ground_channels *channels, uint32_t x,
                           uint32_t z);

// Gives the splat point at column, row weight of the ground of channels, some of terrain's own, and the others what is
// left, in proportion: false where that changes nothing, as where there is that much or where there are no others.
bool terrain_change_weight(terrain_resource *terrain, const terrain_ground_channels *channels, uint32_t column,
                           uint32_t row, uint8_t weight);

// Warns, once for terrain, where it is painted with a ground that material's set does not have, by the layers of its
// base_color_texture, once that has loaded. The main thread's.
void terrain_check_grounds(terrain_resource *terrain, cog_terrain handle, cog_material material);

// ---- normals (normals.c)

// The unit normal at grid point x, z, squares at most each, no hole's mark: across the slope over the heights on both
// sides of it, along x and along z, and beside a hole's mark over its own and the one on the other side. At an edge it
// is as the last scene_api->update to find a neighbour there left it, and with none so far it is over the edge's own
// height and the one within.
cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z);

// Lays out the texels of region of the normals' texture, a texel for each point of its mip's grid, the last repeated
// past them: a normal's x and z, a byte each. A mip's grid has every (1 << mip)th height, and its normals are worked
// out from those alone. A hole's mark has the normal of the land nearest to it, straight up where there is none.
void terrain_lay_out_normals(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels);

// The sides of a terrain, by which its edges are told apart.
typedef enum terrain_side {
    TERRAIN_SIDE_LEFT,  // of least x
    TERRAIN_SIDE_RIGHT, // of greatest x
    TERRAIN_SIDE_NEAR,  // of least z
    TERRAIN_SIDE_FAR,   // of greatest z
    TERRAIN_SIDE_COUNT,
} terrain_side;

// Whether side runs along z, and whether it is the one of greatest x or z.
static inline bool terrain_is_side_column(terrain_side side) {
    return side == TERRAIN_SIDE_LEFT || side == TERRAIN_SIDE_RIGHT;
}

static inline bool terrain_is_side_greatest(terrain_side side) {
    return side == TERRAIN_SIDE_RIGHT || side == TERRAIN_SIDE_FAR;
}

// The y of a unit normal of land whose x and z these are.
static inline float terrain_get_up(float x, float z) {
    return sqrtf(fmaxf(0, 1 - x * x - z * z));
}

// Those of a terrain made now, with no neighbour found.
COG_THREADSAFE terrain_edges *terrain_edges_make(void);
COG_THREADSAFE void terrain_edges_free(terrain_edges *edges);

// A number no other terrain has, not even one that stands where this one was in memory.
COG_THREADSAFE uint64_t terrain_get_number(const terrain_resource *terrain);

// Goes up, from 0, each time the normals along side change.
COG_THREADSAFE uint32_t terrain_get_edge_version(const terrain_resource *terrain, terrain_side side);

// A terrain as an entity shows it in an update.
typedef struct terrain_standing {
    terrain_resource *terrain;
    cog_terrain handle;
    cog_mat4 transform; // the entity's, in the world
    bool has_changed;   // since the update before: it came, moved or changed
} terrain_standing;

// Finds the neighbours of those of standing, all of a world's, that have changed, and of those they stand beside, and
// works out anew the normals along each edge that has another neighbour than before. Warns of each terrain that is not
// as the others are, once.
void terrain_find_neighbours(const terrain_standing *standing, uint32_t count);

// Adds areas, where heights of changed did, to what it and each neighbour whose normals along the edges they count in
// has to follow. changed is one of standing.
void terrain_note_changes(const terrain_standing *changed, const terrain_area_list *areas,
                          const terrain_standing *standing, uint32_t count);

// Works out anew the normals kept along the edges of terrain, one of standing, near what it has to follow.
void terrain_follow_on_edges(terrain_resource *terrain, const terrain_standing *standing, uint32_t count);

// ---- changed while the game runs (changes.c)

// Adds area to list, joined with one there where that takes in nothing else, or where the list is full.
void terrain_add_area(terrain_area_list *list, terrain_grid_area area);

// The writes kept for a terrain that loads again, in the order they came.
typedef struct terrain_held_write terrain_held_write;
typedef struct terrain_held_writes {
    terrain_held_write *first, *last;
} terrain_held_writes;

// Keeps a copy of the part of write that reaches the terrain as it was.
void terrain_hold_write(terrain_held_writes *held, const terrain_resource *was, const terrain_write *write);

// Makes all of held into terrain, or none where it is NULL, and lets go of them.
void terrain_make_held_writes(terrain_held_writes *held, terrain_resource *terrain);

// Has the patches' ranges and the normals along edges follow what changed of the terrains in standing, all of a
// world's, and notes it for the GPU's copies.
void terrain_follow_changes(const terrain_standing *standing, uint32_t count);

// ---- ids of cog's own (embedded.c)

// Embeds "cog:wgsl/terrain", "cog:wgsl/ground", "cog:shaders/terrain", "cog:materials/terrain" and the patches' grids,
// at its first call. Whatever may be the first of terrain's functions to run calls it. It gets nothing, since in a
// loader what is got is waited for.
COG_THREADSAFE void terrain_embed(void);

// The grid every patch of patch_squares a side is drawn from, its vertices the squares' corners, counted from its own
// of least x and z, and "cog:materials/terrain".
cog_mesh terrain_get_patch_mesh(uint32_t patch_squares);
cog_material terrain_get_default_material(void);

// ---- what the GPU has of a terrain (gpu_copy.c)

// How many mips the GPU has of a texture over squares a side, a power of two: at the last, 16 of them are all of it.
static inline uint32_t terrain_count_mips_over(uint32_t squares) {
    constexpr uint32_t least = TERRAIN_DEFAULT_PATCH_SQUARES;
    return squares > least ? (uint32_t)__builtin_ctz(squares / least) + 1 : 1;
}

// How many it has of a terrain's heights and of its normals: by its squares, whatever its patches have, so that
// terrains side by side are as simple as one another far away.
static inline uint32_t terrain_count_mips(const terrain_resource *terrain) {
    return terrain_count_mips_over(terrain->squares);
}

// Whether the GPU has all of its copy of terrain, true at once where it has. Where it has none it is begun, to be
// made over the frames to come, and once more where the device was lost since. Where it has, what changed since is
// written into it. The main thread's.
bool terrain_prepare_gpu_copy(terrain_resource *terrain);

// Whether it still has it all, beginning nothing. The main thread's.
bool terrain_has_gpu_copy(const terrain_resource *terrain);

COG_THREADSAFE void terrain_free_gpu_copy(terrain_gpu_copy *copy); // nothing for NULL

// The state of terrain's colour picture: FAILED for one destroyed too, and for none, all of which are drawn alike.
cog_resource_state terrain_get_picture_state(const terrain_resource *terrain);

// What scene binds in group 3 for a terrain that has one, *count of them, the colour picture among them for
// has_picture, until it is freed or asked again. Its uniform has the frame's settings from then on. The main thread's.
const cog_gfx_bind *terrain_get_gpu_bindings(const terrain_resource *terrain, bool has_picture, uint32_t *count);

// ---- patches (patches.c)

// How many patches a side a terrain has at level, where a patch is 1 << level patches of the finest a side: 0 past its
// last level.
static inline uint32_t terrain_count_patches(const terrain_resource *terrain, uint32_t level) {
    return terrain->squares / terrain->patch_squares >> level;
}

// How many levels a terrain has: at the last, one patch is all of it.
static inline uint32_t terrain_count_levels(const terrain_resource *terrain) {
    uint32_t count = 0;
    while (terrain_count_patches(terrain, count)) count++;
    return count;
}

// How many patches the levels finer than level have together, so where its own begin among patch_ranges:
// all of them past the last level.
static inline uint32_t terrain_count_finer_patches(const terrain_resource *terrain, uint32_t level) {
    const uint32_t finest = terrain_count_patches(terrain, 0), side = finest >> level;
    return (finest * finest - side * side) * 4 / 3;
}

// The range of the patch at x, z, counted in patches of its level. Since a coarser patch's holds the finer ones' in it,
// it holds the patch at whichever level its vertices are drawn.
static inline terrain_height_range *terrain_get_patch_range(const terrain_resource *terrain, uint32_t level, uint32_t x,
                                                            uint32_t z) {
    return &terrain->patch_ranges[terrain_count_finer_patches(terrain, level) +
                                  z * terrain_count_patches(terrain, level) + x];
}

// A rectangle of a terrain's finest patches, the ends not in it.
typedef struct terrain_patch_area {
    uint32_t first_x, first_z, end_x, end_z;
} terrain_patch_area;

// Works out the ranges of area's patches from the heights, and the second, once that is done for all of area, those of
// every coarser patch over it. Two areas apart may be measured by two threads at once, by the first alone.
COG_THREADSAFE void terrain_measure_patches(terrain_resource *terrain, terrain_patch_area area);
COG_THREADSAFE void terrain_measure_coarser_patches(terrain_resource *terrain, terrain_patch_area area);

// The finest patches that have a grid point of area, which lies in terrain, on their edges too.
terrain_patch_area terrain_find_patches(const terrain_resource *terrain, terrain_grid_area area);

// Has the ranges of area's patches, and of those over them, hold range too.
void terrain_widen_patches(terrain_resource *terrain, terrain_patch_area area, terrain_height_range range);

// A subscriber of COG_SCENE_DRAW_HOOK: has each terrain the view shows drawn, a drawing for each patch in view, whose
// level it chooses by the view's detail, and has the GPU's copies made of all that the world's entities show, in view
// or not.
void terrain_draw_patches(void *payload, void *data);

// ---- what terrain gives an entity that shows one (given.c)

// Beside a cog_terrain that terrain has given its entity what it is drawn by, a component of terrain's own.
typedef struct terrain_given {
    cog_material material; // the cog_material given; 0 = none, the game's own standing there
    // The terrain shown and the entity's world transform at the last update.
    uint64_t terrain_number;
    cog_mat4 transform;
} terrain_given;

cog_component terrain_given_component(void); // terrain.c's, registered with cog_terrain

// A subscriber of COG_SCENE_UPDATE_HOOK: gives each entity of the scene's world whose terrain is READY its
// cog_local_bounds and, where it has none, its cog_material, and takes both away with its cog_terrain. Where a terrain
// came, moved or changed since the last update it has the neighbours found, and where heights were written it has what
// rests on them follow.
void terrain_give_components(void *payload, void *data);

// Tells ecs which cog_material terrain gave, for ecs_api->derived_check_register.
bool terrain_is_component_derived(void *payload, cog_world world, cog_entity entity, cog_component component);

// ---- a world's terrains (questions.c)

// The terms of the query of a world's terrains.
enum { TERRAIN_SHOWN, TERRAIN_TRANSFORM, TERRAIN_LOCAL_BOUNDS, TERRAIN_MATERIAL, TERRAIN_GIVEN, TERRAIN_TERM_COUNT };

// A world's queries.
typedef enum terrain_query {
    TERRAIN_QUERY_SHOWN, // the entities with cog_terrain and cog_transform, by the terms above
    TERRAIN_QUERY_LEFT,  // those that lost their cog_terrain and still have terrain_given, their one column
    TERRAIN_QUERY_COUNT,
} terrain_query;

// The chunks of a query of world, as ecs_api->query_chunks gives them, while no thread asks for points or a ray: none
// for {0}, silently, and for a stale world, failing call.
const cog_chunk *terrain_get_chunks(cog_world world, terrain_query query, uint32_t *count, const char *call);

// A terrain as an entity shows it.
typedef struct terrain_placed {
    cog_entity entity;
    cog_terrain handle;
    const terrain_resource *terrain;
    cog_vec3 corner; // its place in the world, of least x and z
} terrain_placed;

// Every terrain of world that is READY, *count of them, in the world's order and as the entities stand now, in arena.
// None for {0}, silently, and for a stale world, failing call. Several threads may ask at once, while none makes
// another call on the world or writes it.
const terrain_placed *terrain_list_placed(cog_world world, cog_arena *arena, uint32_t *count, const char *call);

#endif
