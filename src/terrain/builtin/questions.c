// What a game asks of a world's land (architecture.md, Terrain, Asking it): the ground under any number of places, from
// the heights the CPU keeps and the entities as they stand at the call.

#include "ecs/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

// ---- a world's terrains

// A world's queries of its terrains, made at the first question, which go with the world.
typedef struct world_queries {
    cog_world world;
    cog_query queries[TERRAIN_QUERY_COUNT];
} world_queries;

// Several threads may ask at once, and asking a world its chunks writes what the world and the query keep, so the
// terrains are listed under this lock, which the queries are under too.
static cog_mutex lock;
static struct {
    world_queries *items;
    uint32_t count, capacity;
} queries;

// Whether world is not destroyed. Not by world_head, which writes to the world: another thread may be using it.
static bool is_world_there(cog_world world) {
    uint32_t count;
    const cog_world *worlds = ecs_api->get_worlds(&count);
    for (uint32_t i = 0; i < count; i++)
        if (worlds[i].id == world.id) return true;
    return false;
}

// The queries of world, made in the place of those of a world that is gone, if there is one. Under the lock.
static const world_queries *get_queries(cog_world world) {
    for (uint32_t i = 0; i < queries.count; i++)
        if (queries.items[i].world.id == world.id) return &queries.items[i];
    uint32_t place = 0;
    while (place < queries.count && is_world_there(queries.items[place].world)) place++;
    if (place == queries.capacity) {
        queries.capacity = queries.capacity ? queries.capacity * 2 : 4;
        queries.items = core_api->realloc(queries.items, queries.capacity * sizeof *queries.items);
    }
    if (place == queries.count) queries.count++;
    const cog_term terms[TERRAIN_TERM_COUNT] = {
        [TERRAIN_SHOWN] = {terrain_component(), COG_TERM_READONLY},
        [TERRAIN_TRANSFORM] = {scene_api->transform_component(), COG_TERM_READONLY},
        [TERRAIN_LOCAL_BOUNDS] = {scene_api->local_bounds_component(), COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [TERRAIN_MATERIAL] = {scene_api->material_component(), COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [TERRAIN_GIVEN] = {terrain_given_component(), COG_TERM_READONLY | COG_TERM_OPTIONAL},
    };
    const cog_term left[] = {{terrain_given_component(), COG_TERM_READONLY}, {terrain_component(), COG_TERM_WITHOUT}};
    queries.items[place] = (world_queries){
        world,
        {[TERRAIN_QUERY_SHOWN] = ecs_api->query_create(world, terms, TERRAIN_TERM_COUNT),
         [TERRAIN_QUERY_LEFT] = ecs_api->query_create(world, left, 2)},
    };
    return &queries.items[place];
}

const cog_chunk *terrain_get_chunks(cog_world world, terrain_query query, uint32_t *count, const char *call) {
    *count = 0;
    if (!ecs_api->world_head(world, call)) return nullptr;
    core_api->mutex_lock(&lock);
    const cog_chunk *chunks = ecs_api->query_chunks(get_queries(world)->queries[query], count);
    core_api->mutex_unlock(&lock);
    return chunks;
}

const terrain_placed *terrain_list_placed(cog_world world, cog_arena *arena, uint32_t *count, const char *call) {
    *count = 0;
    terrain_placed *placed = nullptr;
    core_api->mutex_lock(&lock);
    if (ecs_api->world_head(world, call)) {
        uint32_t chunk_count, row_count = 0;
        const cog_chunk *chunks = ecs_api->query_chunks(get_queries(world)->queries[TERRAIN_QUERY_SHOWN], &chunk_count);
        for (uint32_t i = 0; i < chunk_count; i++) row_count += chunks[i].count;
        if (row_count) placed = COG_ARENA_ALLOC_ARRAY(arena, terrain_placed, row_count);
        for (uint32_t i = 0; i < chunk_count; i++) {
            const cog_entity *ids = cog_chunk_ids(&chunks[i]);
            const cog_terrain *terrains = cog_chunk_column(&chunks[i], TERRAIN_SHOWN);
            for (uint32_t row = 0; row < chunks[i].count; row++) {
                const terrain_resource *terrain = terrain_read(terrains[row], call);
                if (!terrain) continue;
                const cog_mat4 matrix = scene_api->entity_world_transform(world, ids[row]);
                placed[(*count)++] = (terrain_placed){ids[row], terrains[row], terrain,
                                                      {matrix.m[12], matrix.m[13], matrix.m[14]}};
            }
        }
    }
    core_api->mutex_unlock(&lock);
    return placed;
}

// ---- points

// How far past its edge a terrain still has ground, in grid steps. Terrains side by side may stand so far off
// (architecture.md, Terrain, Neighbours and the light), and rounding alone parts them a little; no place falls between.
static const float edge_reach = 0.01f;

// The square under one coordinate of a place, steps from the corner, and how far across it the place is, 0 to 1. false
// for one past the terrain's edge.
static bool find_square(float steps, uint32_t squares, uint32_t *square, float *across) {
    if (!(steps >= -edge_reach && steps <= (float)squares + edge_reach)) return false;
    steps = cog_clamp(steps, 0, (float)squares);
    *square = steps < (float)squares ? (uint32_t)steps : squares - 1;
    *across = steps - (float)*square;
    return true;
}

// Fills point where place is over or under placed; false where it is not, or in a hole of it.
static bool find_point(const terrain_placed *placed, cog_vec3 place, cog_terrain_point *point) {
    const terrain_resource *terrain = placed->terrain;
    uint32_t x, z;
    float u, v;
    if (!find_square((place.x - placed->corner.x) / terrain->grid_step, terrain->squares, &x, &u) ||
        !find_square((place.z - placed->corner.z) / terrain->grid_step, terrain->squares, &z, &v))
        return false;
    if (!terrain_is_square_land(terrain, x, z)) return false;
    // By the triangle on place's side of the diagonal from (x + 1, z) to (x, z + 1).
    const float right = terrain_get_height(terrain, x + 1, z), far = terrain_get_height(terrain, x, z + 1);
    float height;
    if (u + v < 1) {
        const float corner = terrain_get_height(terrain, x, z);
        height = corner + (right - corner) * u + (far - corner) * v;
    } else {
        const float corner = terrain_get_height(terrain, x + 1, z + 1);
        height = corner + (far - corner) * (1 - u) + (right - corner) * (1 - v);
    }
    const cog_vec3 near_normal =
        cog_vec3_lerp(terrain_get_normal(terrain, x, z), terrain_get_normal(terrain, x + 1, z), u);
    const cog_vec3 far_normal =
        cog_vec3_lerp(terrain_get_normal(terrain, x, z + 1), terrain_get_normal(terrain, x + 1, z + 1), u);
    // As the light has it: x and z are mixed, and y is what makes them a unit.
    cog_vec3 normal = cog_vec3_lerp(near_normal, far_normal, v);
    normal.y = terrain_get_up(normal.x, normal.z);
    *point = (cog_terrain_point){placed->entity, {place.x, placed->corner.y + height, place.z}, normal};
    return true;
}

void terrain_get_points(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count) {
    static const char call[] = "terrain_api->get_points";
    if (!count) return;
    if (!points) {
        core_api->fail_at_call(call, "points is NULL");
        return;
    }
    memset(points, 0, count * sizeof *points);
    if (!places) {
        core_api->fail_at_call(call, "places is NULL");
        return;
    }
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    uint32_t placed_count;
    const terrain_placed *placed = terrain_list_placed(world, arena, &placed_count, call);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t at = 0; at < placed_count; at++)
            if (find_point(&placed[at], places[i], &points[i])) break;
    core_api->arena_reset_to(arena, mark);
}
