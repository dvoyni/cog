// What a game asks of a world's land (architecture.md, Terrain, Asking it): the ground under any number of places,
// and where a ray meets it, from the heights the CPU keeps and the entities as they stand at the call.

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

// A place in the square from grid point x, z of a terrain: how far across it along x and along z, 0 to 1.
typedef struct square_place {
    uint32_t x, z;
    float u, v;
} square_place;

// The height at place, in a square that is land, in metres above the terrain's entity: that of the triangle on its side
// of the diagonal from (x + 1, z) to (x, z + 1).
static float get_ground_height(const terrain_resource *terrain, square_place place) {
    const uint32_t x = place.x, z = place.z;
    const float right = terrain_get_height(terrain, x + 1, z), far = terrain_get_height(terrain, x, z + 1);
    if (place.u + place.v < 1) {
        const float corner = terrain_get_height(terrain, x, z);
        return corner + (right - corner) * place.u + (far - corner) * place.v;
    }
    const float corner = terrain_get_height(terrain, x + 1, z + 1);
    return corner + (far - corner) * (1 - place.u) + (right - corner) * (1 - place.v);
}

// The point of placed at place, in a square that is land, which stands at x, z in the world.
static cog_terrain_point make_point(const terrain_placed *placed, square_place place, float x, float z) {
    const terrain_resource *terrain = placed->terrain;
    const cog_vec3 near_normal = cog_vec3_lerp(terrain_get_normal(terrain, place.x, place.z),
                                               terrain_get_normal(terrain, place.x + 1, place.z), place.u);
    const cog_vec3 far_normal = cog_vec3_lerp(terrain_get_normal(terrain, place.x, place.z + 1),
                                              terrain_get_normal(terrain, place.x + 1, place.z + 1), place.u);
    // As the light has it: x and z are mixed, and y is what makes them a unit.
    cog_vec3 normal = cog_vec3_lerp(near_normal, far_normal, place.v);
    normal.y = terrain_get_up(normal.x, normal.z);
    return (cog_terrain_point){
        placed->entity, {x, placed->corner.y + get_ground_height(terrain, place), z}, normal,
        terrain_get_ground(terrain, (float)place.x + place.u, (float)place.z + place.v)};
}

// Fills point where place is over or under placed; false where it is not, or in a hole of it.
static bool find_point(const terrain_placed *placed, cog_vec3 place, cog_terrain_point *point) {
    const terrain_resource *terrain = placed->terrain;
    square_place at;
    if (!find_square((place.x - placed->corner.x) / terrain->grid_step, terrain->squares, &at.x, &at.u) ||
        !find_square((place.z - placed->corner.z) / terrain->grid_step, terrain->squares, &at.z, &at.v))
        return false;
    if (!terrain_is_square_land(terrain, at.x, at.z)) return false;
    *point = make_point(placed, at, place.x, place.z);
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

// ---- a ray

// A ray over one terrain, counted from its corner: x and z in grid steps, y in metres. In double, so that far from the
// ray's origin, or the world's, it still meets the squares' lines where they are.
typedef struct terrain_ray {
    const terrain_resource *terrain;
    double x, y, z;                   // its origin
    double along_x, along_y, along_z; // for each unit of distance
    // The metres that rounding alone may put between two heights that are one: on the two sides of a square's edge, and
    // of an edge that two terrains share. A ray that comes to an edge so far below the ground is still above it.
    double rounding;
} terrain_ray;

// A stretch of a ray, by distance along it.
typedef struct ray_stretch {
    double enter, leave;
} ray_stretch;

// Where a ray meets the ground of a terrain.
typedef struct ground_hit {
    double distance;
    square_place place;
} ground_hit;

// A least and a greatest place along one axis.
typedef struct axis_bounds {
    double least, greatest;
} axis_bounds;

// Where the patch at number, along x or z among those of level, lies, in grid steps: one at an edge edge_reach past it.
static axis_bounds get_patch_bounds(const terrain_resource *terrain, uint32_t level, uint32_t number) {
    const uint32_t side = terrain->patch_squares << level, first = number * side, end = first + side;
    return (axis_bounds){first ? first : -(double)edge_reach,
                         end == terrain->squares ? end + (double)edge_reach : end};
}

// Cuts stretch to where a ray from origin on lies within bounds along one axis; false where nothing is left. A ray that
// runs along the line between two patches is in the one past it, as a place on it is.
static bool cut_stretch(ray_stretch *stretch, double origin, double along, axis_bounds bounds) {
    if (along == 0) return origin >= bounds.least && origin < bounds.greatest;
    const double to_least = (bounds.least - origin) / along, to_greatest = (bounds.greatest - origin) / along;
    stretch->enter = fmax(stretch->enter, fmin(to_least, to_greatest));
    stretch->leave = fmin(stretch->leave, fmax(to_least, to_greatest));
    return stretch->enter <= stretch->leave;
}

static float find_across(double steps, uint32_t square) {
    return cog_clamp((float)(steps - square), 0, 1);
}

static square_place find_place(const terrain_ray *ray, uint32_t x, uint32_t z, double distance) {
    return (square_place){x, z, find_across(ray->x + distance * ray->along_x, x),
                          find_across(ray->z + distance * ray->along_z, z)};
}

// How far ray is above the ground of the square at x, z at distance, below 0 under it.
static double get_height_above(const terrain_ray *ray, uint32_t x, uint32_t z, double distance) {
    return ray->y + distance * ray->along_y - get_ground_height(ray->terrain, find_place(ray, x, z, distance));
}

// Whether ray comes to the ground from above in stretch, all in the square of column and row.
static bool find_hit_in_square(const terrain_ray *ray, int32_t column, int32_t row, ray_stretch stretch,
                               ground_hit *hit) {
    const int32_t last = (int32_t)ray->terrain->squares - 1;
    const uint32_t x = (uint32_t)(column < 0 ? 0 : column > last ? last : column);
    const uint32_t z = (uint32_t)(row < 0 ? 0 : row > last ? last : row);
    if (!terrain_is_square_land(ray->terrain, x, z)) return false;
    // On each side of the diagonal the ground is flat, so the ends of a part tell whether the ray goes through there.
    const double across = ray->along_x + ray->along_z;
    const double diagonal = across == 0 ? stretch.leave : ((double)x + z + 1 - ray->x - ray->z) / across;
    const double ends[] = {stretch.enter, fmax(stretch.enter, fmin(diagonal, stretch.leave)), stretch.leave};
    double above = get_height_above(ray, x, z, ends[0]);
    for (uint32_t i = 1; i < 3; i++) {
        const double next_above = get_height_above(ray, x, z, ends[i]);
        if (above >= -ray->rounding && next_above < 0 && next_above < above) {
            const double left = fmax(above, 0);
            const double distance = ends[i - 1] + (ends[i] - ends[i - 1]) * (left / (left - next_above));
            *hit = (ground_hit){distance, find_place(ray, x, z, distance)};
            return true;
        }
        above = next_above;
    }
    return false;
}

// The row of a terrain's squares, along x or z, that a ray stands in at steps. One row more, edge_reach wide, lies past
// each edge, row -1 and row squares, and its ground is as high as the edge.
static int32_t find_row(const terrain_resource *terrain, double steps) {
    if (steps < 0) return -1;
    return steps >= terrain->squares ? (int32_t)terrain->squares : (int32_t)steps;
}

// Where row begins, and so where the one before it ends, in grid steps.
static double get_row_start(const terrain_resource *terrain, int32_t row) {
    if (row < 0) return -(double)edge_reach;
    return row > (int32_t)terrain->squares ? terrain->squares + (double)edge_reach : row;
}

// How far along it a ray leaves row, by the line it goes towards.
static double get_row_leave(const terrain_resource *terrain, int32_t row, double origin, double along) {
    return along == 0 ? INFINITY : (get_row_start(terrain, row + (along > 0)) - origin) / along;
}

// Walks the squares under stretch, all of it over the terrain, in the order ray comes to them, to the first where it
// meets the ground.
static bool walk_squares(const terrain_ray *ray, ray_stretch stretch, ground_hit *hit) {
    const terrain_resource *terrain = ray->terrain;
    int32_t column = find_row(terrain, ray->x + stretch.enter * ray->along_x);
    int32_t row = find_row(terrain, ray->z + stretch.enter * ray->along_z);
    for (;;) {
        const double leave_column = get_row_leave(terrain, column, ray->x, ray->along_x);
        const double leave_row = get_row_leave(terrain, row, ray->z, ray->along_z);
        const double leave = fmin(stretch.leave, fmax(stretch.enter, fmin(leave_column, leave_row)));
        if (find_hit_in_square(ray, column, row, (ray_stretch){stretch.enter, leave}, hit)) return true;
        if (leave >= stretch.leave) return false;
        if (leave_column < leave_row) column += ray->along_x > 0 ? 1 : -1;
        else row += ray->along_z > 0 ? 1 : -1;
        stretch.enter = leave;
    }
}

// Finds the nearest place where ray meets the ground in stretch, over the patch at x, z of level: by the patches in it
// of the level below, in the order ray comes to them, and in one of the finest by its squares.
static bool find_hit_in_patch(const terrain_ray *ray, uint32_t level, uint32_t x, uint32_t z, ray_stretch stretch,
                              ground_hit *hit) {
    const terrain_resource *terrain = ray->terrain;
    const terrain_height_range range = *terrain_get_patch_range(terrain, level, x, z);
    if (!terrain_has_land(range)) return false;
    // More than rounding below and above, so that what is cut off is not in doubt.
    const axis_bounds heights = {terrain_get_metres(terrain, range.least) - 2 * ray->rounding,
                                 terrain_get_metres(terrain, range.greatest) + 2 * ray->rounding};
    if (!cut_stretch(&stretch, ray->x, ray->along_x, get_patch_bounds(terrain, level, x)) ||
        !cut_stretch(&stretch, ray->z, ray->along_z, get_patch_bounds(terrain, level, z)) ||
        !cut_stretch(&stretch, ray->y, ray->along_y, heights))
        return false;
    if (!level) return walk_squares(ray, stretch, hit);
    // The nearest of the four first and the one across from it last. Of the two others a ray comes to one alone.
    const uint32_t nearest = (ray->along_x < 0 ? 1 : 0) | (ray->along_z < 0 ? 2 : 0);
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t part = i ^ nearest;
        if (find_hit_in_patch(ray, level - 1, x * 2 + (part & 1), z * 2 + (part >> 1), stretch, hit)) return true;
    }
    return false;
}

static terrain_ray make_terrain_ray(const terrain_placed *placed, cog_ray ray) {
    const terrain_resource *terrain = placed->terrain;
    const double step = terrain->grid_step;
    return (terrain_ray){
        .terrain = terrain,
        .x = ((double)ray.origin.x - placed->corner.x) / step,
        .y = (double)ray.origin.y - placed->corner.y,
        .z = ((double)ray.origin.z - placed->corner.z) / step,
        .along_x = ray.direction.x / step,
        .along_y = ray.direction.y,
        .along_z = ray.direction.z / step,
        .rounding = 1e-6 * ((double)fabsf(terrain->lowest) + fabsf(terrain->highest)),
    };
}

static bool is_finite(cog_vec3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

// Whether ray goes anywhere, from somewhere.
static bool has_direction(cog_ray ray) {
    return is_finite(ray.origin) && is_finite(ray.direction) &&
           (ray.direction.x != 0 || ray.direction.y != 0 || ray.direction.z != 0);
}

bool terrain_raycast(cog_world world, cog_ray ray, cog_terrain_hit *hit) {
    static const char call[] = "terrain_api->raycast";
    if (!hit) {
        core_api->fail_at_call(call, "hit is NULL");
        return false;
    }
    *hit = (cog_terrain_hit){};
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    uint32_t placed_count;
    const terrain_placed *placed = terrain_list_placed(world, arena, &placed_count, call);
    if (!has_direction(ray)) placed_count = 0;
    const terrain_placed *nearest = nullptr;
    ground_hit found = {.distance = INFINITY};
    for (uint32_t i = 0; i < placed_count; i++) {
        const terrain_ray over = make_terrain_ray(&placed[i], ray);
        const uint32_t coarsest = terrain_count_levels(over.terrain) - 1; // where one patch is all of the terrain
        ground_hit met;
        if (!find_hit_in_patch(&over, coarsest, 0, 0, (ray_stretch){0, found.distance}, &met)) continue;
        if (met.distance >= found.distance) continue;
        found = met;
        nearest = &placed[i];
    }
    if (nearest) {
        const float x = (float)(ray.origin.x + found.distance * ray.direction.x);
        const float z = (float)(ray.origin.z + found.distance * ray.direction.z);
        *hit = (cog_terrain_hit){make_point(nearest, found.place, x, z), (float)found.distance};
    }
    core_api->arena_reset_to(arena, mark);
    return nearest;
}
