// A terrain's heights and holes read and changed while the game runs (architecture.md, Terrain, Changing it). A write
// changes the heights the CPU keeps, and notes where. What rests on them follows once a frame, however many writes
// came: the patches' ranges and the normals along edges at the next scene_api->update, and what the GPU has, by those,
// as the terrain is next drawn (gpu_copy.c). A terrain that loads again keeps the writes until it has.

#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

// ---- where heights changed

static terrain_grid_area join_areas(terrain_grid_area one, terrain_grid_area other) {
    return (terrain_grid_area){one.first_x < other.first_x ? one.first_x : other.first_x,
                               one.first_z < other.first_z ? one.first_z : other.first_z,
                               one.last_x > other.last_x ? one.last_x : other.last_x,
                               one.last_z > other.last_z ? one.last_z : other.last_z};
}

static int64_t count_points(terrain_grid_area area) {
    return ((int64_t)area.last_x - area.first_x + 1) * ((int64_t)area.last_z - area.first_z + 1);
}

void terrain_add_area(terrain_area_list *list, terrain_grid_area area) {
    constexpr uint32_t capacity = sizeof list->items / sizeof *list->items;
    uint32_t nearest = 0;
    int64_t least_waste = INT64_MAX; // the points that joining the two would take in for nothing
    for (uint32_t i = 0; i < list->count; i++) {
        const int64_t waste = count_points(join_areas(list->items[i], area)) - count_points(list->items[i]) -
                              count_points(area);
        if (waste < least_waste) least_waste = waste, nearest = i;
    }
    if (least_waste > 0 && list->count < capacity) list->items[list->count++] = area;
    else list->items[nearest] = join_areas(list->items[nearest], area);
}

// ---- an area of a world on a terrain

// The part of an area that a terrain has points under: width * depth of them, from x, z of the terrain's grid on, and
// from column, row of the area.
typedef struct overlap {
    uint32_t x, z, column, row, width, depth;
} overlap;

// Along one axis: count points from first on, in grid steps from the world's origin, over a terrain whose corner is at
// corner metres. false where the two do not meet.
static bool find_overlap_along(const terrain_resource *terrain, float corner, int32_t first, uint32_t count,
                               uint32_t *at, uint32_t *skipped, uint32_t *size) {
    const float steps = roundf(corner / terrain->grid_step);
    if (!(fabsf(steps) < 1e10f)) return false; // past every area
    const int64_t from = first - (int64_t)steps, end = from + count, side = (int64_t)terrain->squares + 1;
    const int64_t begin = from > 0 ? from : 0, last = end < side ? end : side;
    if (begin >= last) return false;
    *at = (uint32_t)begin, *skipped = (uint32_t)(begin - from), *size = (uint32_t)(last - begin);
    return true;
}

static bool find_overlap(const terrain_resource *terrain, cog_vec3 corner, cog_terrain_area area, overlap *found) {
    return find_overlap_along(terrain, corner.x, area.x, area.width, &found->x, &found->column, &found->width) &&
           find_overlap_along(terrain, corner.z, area.z, area.depth, &found->z, &found->row, &found->depth);
}

// ---- a write

// How metres in the world become a terrain's whole numbers.
typedef struct height_scale {
    float base;       // what 0 stands for
    float per_metre;
    float highest;    // a number no height is above: the one below the mark of a hole, where there are holes
} height_scale;

static height_scale make_height_scale(const terrain_resource *terrain, float corner_y) {
    return (height_scale){corner_y + terrain->lowest, 65535 / (terrain->highest - terrain->lowest),
                          terrain->has_holes ? TERRAIN_HOLE_MARK - 1 : UINT16_MAX};
}

static uint16_t pack_height(const height_scale *scale, float metres) {
    const float number = (metres - scale->base) * scale->per_metre;
    if (!(number > 0)) return 0;
    return (uint16_t)((number < scale->highest ? number : scale->highest) + 0.5f);
}

static void warn_of_hole(terrain_resource *terrain, cog_terrain handle) {
    if (__atomic_exchange_n(&terrain->is_warned_of_hole, true, __ATOMIC_RELAXED)) return;
    char name[256];
    terrain_write_name(handle, name, sizeof name);
    core_api->log(COG_LOG_WARN, "%s is not made with holes, so a hole written into it changes nothing", name);
}

void terrain_change_heights(terrain_resource *terrain, const terrain_write *write) {
    overlap part;
    if (!find_overlap(terrain, write->corner, write->area, &part)) return;
    const height_scale scale = make_height_scale(terrain, write->corner.y);
    terrain_height_range written = {UINT16_MAX, 0};
    terrain_grid_area changed = {INT32_MAX, INT32_MAX, -1, -1};
    bool is_hole_refused = false;
    for (uint32_t row = 0; row < part.depth; row++) {
        const float *from = &write->heights[(size_t)(part.row + row) * write->area.width + part.column];
        uint16_t *to = &terrain->heights[(size_t)(part.z + row) * (terrain->squares + 1) + part.x];
        for (uint32_t column = 0; column < part.width; column++) {
            const bool is_hole = from[column] == COG_TERRAIN_HOLE;
            if (is_hole && !terrain->has_holes) {
                is_hole_refused = true;
                continue;
            }
            const uint16_t height = is_hole ? TERRAIN_HOLE_MARK : pack_height(&scale, from[column]);
            if (height == to[column]) continue;
            // Whole, since background jobs may be laying out the GPU's first copy. What they make of it does not
            // matter: the area is written again once that copy is whole.
            __atomic_store_n(&to[column], height, __ATOMIC_RELAXED);
            const int32_t x = (int32_t)(part.x + column), z = (int32_t)(part.z + row);
            changed = join_areas(changed, (terrain_grid_area){x, z, x, z});
            if (is_hole) continue;
            written.least = height < written.least ? height : written.least;
            written.greatest = height > written.greatest ? height : written.greatest;
        }
    }
    if (is_hole_refused) warn_of_hole(terrain, write->terrain);
    if (changed.last_x < 0) return;
    // So that the ranges hold the land at once, for a ray, and are as narrow as it is once they follow.
    terrain_widen_patches(terrain, terrain_find_patches(terrain, changed), written);
    terrain_add_area(&terrain->changed, changed);
}

// ---- held until a terrain has loaded again

struct terrain_held_write {
    terrain_held_write *next;
    terrain_write write; // its heights are those below
    float heights[];
};

void terrain_hold_write(terrain_held_writes *held, const terrain_resource *was, const terrain_write *write) {
    overlap part;
    if (!find_overlap(was, write->corner, write->area, &part)) return;
    terrain_held_write *kept =
        core_api->alloc(sizeof *kept + (size_t)part.width * part.depth * sizeof *kept->heights);
    kept->next = nullptr;
    kept->write = *write;
    kept->write.area = (cog_terrain_area){(int32_t)(write->area.x + (int64_t)part.column),
                                          (int32_t)(write->area.z + (int64_t)part.row), part.width, part.depth};
    kept->write.heights = kept->heights;
    for (uint32_t row = 0; row < part.depth; row++)
        memcpy(&kept->heights[(size_t)row * part.width],
               &write->heights[(size_t)(part.row + row) * write->area.width + part.column],
               part.width * sizeof *kept->heights);
    if (held->last) held->last->next = kept;
    else held->first = kept;
    held->last = kept;
}

void terrain_make_held_writes(terrain_held_writes *held, terrain_resource *terrain) {
    for (terrain_held_write *kept = held->first, *next; kept; kept = next) {
        next = kept->next;
        if (terrain) terrain_change_heights(terrain, &kept->write);
        core_api->free(kept);
    }
    *held = (terrain_held_writes){};
}

// ---- what follows once a frame

void terrain_follow_changes(const terrain_standing *standing, uint32_t count) {
    // architecture.md, cog's metrics
    static cog_kept_metric update_time = {"cog.terrain.update", COG_METRIC_SECONDS, false};
    for (uint32_t i = 0; i < count; i++) {
        terrain_resource *terrain = standing[i].terrain;
        for (uint32_t at = 0; at < terrain->changed.count; at++) {
            const terrain_patch_area patches = terrain_find_patches(terrain, terrain->changed.items[at]);
            terrain_measure_patches(terrain, patches);
            terrain_measure_coarser_patches(terrain, patches);
        }
        if (terrain->changed.count) terrain_note_changes(&standing[i], &terrain->changed, standing, count);
        terrain->changed.count = 0;
    }
    // Once for each terrain, whose edges may be near what changed in several.
    const double began = metric_begin_timing(&update_time);
    for (uint32_t i = 0; i < count; i++) {
        terrain_resource *terrain = standing[i].terrain;
        terrain_follow_on_edges(terrain, standing, count);
        for (uint32_t at = 0; terrain->gpu_copy && at < terrain->to_follow.count; at++)
            terrain_add_area(&terrain->undrawn, terrain->to_follow.items[at]);
        terrain->to_follow.count = 0;
    }
    metric_end_timing(&update_time, began);
}

// ---- the api's

// The terrains of world, *count of them, for call, whose heights must be there. The first one's grid step is that of
// every area.
static const terrain_placed *list_for_area(cog_world world, const float *heights, cog_arena *arena, uint32_t *count,
                                           const char *call) {
    *count = 0;
    if (heights) return terrain_list_placed(world, arena, count, call);
    core_api->fail_at_call(call, "heights is NULL");
    return nullptr;
}

void terrain_read_heights(cog_world world, cog_terrain_area area, float *heights) {
    if (!area.width || !area.depth) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena), point_count = (size_t)area.width * area.depth;
    uint32_t count;
    const terrain_placed *placed = list_for_area(world, heights, arena, &count, "terrain_api->read_heights");
    for (size_t i = 0; heights && i < point_count; i++) heights[i] = COG_TERRAIN_HOLE;
    // From the last, so that where two have land the first in the world's order stays.
    for (uint32_t i = count; i-- > 0;) {
        const terrain_resource *terrain = placed[i].terrain;
        overlap part;
        if (terrain->grid_step != placed[0].terrain->grid_step ||
            !find_overlap(terrain, placed[i].corner, area, &part))
            continue;
        for (uint32_t row = 0; row < part.depth; row++) {
            const uint16_t *from = &terrain->heights[(size_t)(part.z + row) * (terrain->squares + 1) + part.x];
            float *to = &heights[(size_t)(part.row + row) * area.width + part.column];
            for (uint32_t column = 0; column < part.width; column++)
                if (!terrain_is_hole_mark(terrain, from[column]))
                    to[column] = placed[i].corner.y + terrain_get_metres(terrain, from[column]);
        }
    }
    core_api->arena_reset_to(arena, mark);
}

void terrain_write_heights(cog_world world, cog_terrain_area area, const float *heights) {
    if (!area.width || !area.depth) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    uint32_t count;
    const terrain_placed *placed = list_for_area(world, heights, arena, &count, "terrain_api->write_heights");
    for (uint32_t i = 0; i < count; i++) {
        overlap part;
        if (placed[i].terrain->grid_step != placed[0].terrain->grid_step ||
            !find_overlap(placed[i].terrain, placed[i].corner, area, &part))
            continue;
        const terrain_write write = {placed[i].handle, placed[i].corner, area, heights};
        terrain_resource *terrain = terrain_begin_write(&write);
        if (terrain) terrain_change_heights(terrain, &write);
    }
    core_api->arena_reset_to(arena, mark);
}
