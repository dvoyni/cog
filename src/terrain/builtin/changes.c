// A terrain's heights, holes and grounds read and changed while the game runs (architecture.md, Terrain, Changing it).
// A write changes the heights or the splat maps the CPU keeps, and notes where. What rests on them follows once a
// frame, however many writes came: the patches' ranges and the normals along edges at the next scene_api->update, and
// what the GPU has, by those, as the terrain is next drawn (gpu_copy.c). A terrain that loads again keeps the writes
// until it has.

#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// ---- where a terrain changed

static terrain_grid_area join_areas(terrain_grid_area one, terrain_grid_area other) {
    return (terrain_grid_area){one.first_x < other.first_x ? one.first_x : other.first_x,
                               one.first_z < other.first_z ? one.first_z : other.first_z,
                               one.last_x > other.last_x ? one.last_x : other.last_x,
                               one.last_z > other.last_z ? one.last_z : other.last_z};
}

static const terrain_grid_area no_area = {INT32_MAX, INT32_MAX, -1, -1}; // which joins as nothing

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

// ---- a write of heights

// How metres in the world become a terrain's whole numbers.
typedef struct height_scale {
    float base;       // what 0 stands for
    float per_metre;
    float highest;    // terrain_get_highest_number
} height_scale;

static height_scale make_height_scale(const terrain_resource *terrain, float corner_y) {
    return (height_scale){corner_y + terrain->lowest, 65535 / (terrain->highest - terrain->lowest),
                          terrain_get_highest_number(terrain)};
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

// Makes write into terrain, as far as it reaches there: its heights and, no narrower than they are, its patches'
// ranges.
static void change_heights(terrain_resource *terrain, const terrain_write *write) {
    overlap part;
    if (!find_overlap(terrain, write->corner, write->area, &part)) return;
    const height_scale scale = make_height_scale(terrain, write->corner.y);
    terrain_height_range written_range = {UINT16_MAX, 0};
    terrain_grid_area changed_area = no_area;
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
            changed_area = join_areas(changed_area, (terrain_grid_area){x, z, x, z});
            if (!is_hole) written_range = terrain_join_ranges(written_range, (terrain_height_range){height, height});
        }
    }
    if (is_hole_refused) warn_of_hole(terrain, write->terrain);
    if (changed_area.last_x < 0) return;
    // So that the ranges hold the land at once, for a ray, and are as narrow as it is once they follow.
    terrain_widen_patches(terrain, terrain_find_patches(terrain, changed_area), written_range);
    terrain_add_area(&terrain->changed_areas, changed_area);
}

// ---- a write of a ground

// Whether terrain has ground, whose channels these are: without splat maps it has ground 0 alone, everywhere.
static bool has_ground(const terrain_resource *terrain, const terrain_ground_channels *channels, uint32_t ground) {
    return terrain->splat_map_count ? channels->own_count > 0 : !ground;
}

static bool has_paint(const terrain_write *write, const overlap *part) {
    for (uint32_t row = 0; row < part->depth; row++) {
        const uint8_t *weights = &write->weights[(size_t)(part->row + row) * write->area.width + part->column];
        for (uint32_t column = 0; column < part->width; column++)
            if (weights[column]) return true;
    }
    return false;
}

static void warn_of_paint(terrain_resource *terrain, const terrain_write *write) {
    if (__atomic_exchange_n(&terrain->is_warned_of_paint, true, __ATOMIC_RELAXED)) return;
    char name[256];
    terrain_write_name(write->terrain, name, sizeof name);
    core_api->log(COG_LOG_WARN, "%s does not have ground %" PRIu32 ", so painting it there changes nothing: its "
                                "grounds list all that it may ever have", name, write->ground);
}

// Makes write into terrain's splat maps, as far as it reaches there.
static void change_ground(terrain_resource *terrain, const terrain_write *write) {
    overlap part;
    if (!find_overlap(terrain, write->corner, write->area, &part)) return;
    const terrain_ground_channels channels = terrain_find_channels(terrain, write->ground);
    if (!has_ground(terrain, &channels, write->ground)) {
        if (has_paint(write, &part)) warn_of_paint(terrain, write);
        return;
    }
    if (!terrain->splat_map_count) return;
    // From the first point of the splat maps in part on, the next to each spacing grid points away.
    const uint32_t spacing = terrain->squares / terrain->splat_squares;
    terrain_grid_area changed_area = no_area;
    for (uint32_t row = -part.z % spacing; row < part.depth; row += spacing) {
        const uint8_t *weights = &write->weights[(size_t)(part.row + row) * write->area.width + part.column];
        for (uint32_t column = -part.x % spacing; column < part.width; column += spacing) {
            const int32_t x = (int32_t)((part.x + column) / spacing), z = (int32_t)((part.z + row) / spacing);
            if (terrain_change_weight(terrain, &channels, (uint32_t)x, (uint32_t)z, weights[column]))
                changed_area = join_areas(changed_area, (terrain_grid_area){x, z, x, z});
        }
    }
    if (changed_area.last_x < 0) return;
    terrain_add_area(&terrain->undrawn_paint, changed_area);
    if (write->ground >= terrain->checked_set_size) terrain->checked_material = (cog_material){};
}

static void make_write(terrain_resource *terrain, const terrain_write *write) {
    if (write->heights) change_heights(terrain, write);
    else change_ground(terrain, write);
}

// ---- held until a terrain has loaded again

struct terrain_held_write {
    terrain_held_write *next;
    terrain_write write; // its heights or its weights are those below
    alignas(float) uint8_t values[];
};

void terrain_hold_write(terrain_held_writes *held, const terrain_resource *was, const terrain_write *write) {
    overlap part;
    if (!find_overlap(was, write->corner, write->area, &part)) return;
    const uint8_t *values = write->heights ? (const uint8_t *)write->heights : write->weights;
    const size_t value_size = write->heights ? sizeof *write->heights : sizeof *write->weights;
    const size_t row_size = part.width * value_size;
    terrain_held_write *kept = core_api->alloc(sizeof *kept + part.depth * row_size);
    kept->next = nullptr;
    kept->write = *write;
    kept->write.area = (cog_terrain_area){(int32_t)(write->area.x + (int64_t)part.column),
                                          (int32_t)(write->area.z + (int64_t)part.row), part.width, part.depth};
    if (write->heights) kept->write.heights = (const float *)kept->values;
    else kept->write.weights = kept->values;
    for (uint32_t row = 0; row < part.depth; row++)
        memcpy(&kept->values[row * row_size],
               &values[((size_t)(part.row + row) * write->area.width + part.column) * value_size], row_size);
    if (held->last) held->last->next = kept;
    else held->first = kept;
    held->last = kept;
}

void terrain_make_held_writes(terrain_held_writes *held, terrain_resource *terrain) {
    for (terrain_held_write *kept = held->first, *next; kept; kept = next) {
        next = kept->next;
        if (terrain) make_write(terrain, &kept->write);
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
        for (uint32_t at = 0; at < terrain->changed_areas.count; at++) {
            const terrain_patch_area patches = terrain_find_patches(terrain, terrain->changed_areas.items[at]);
            terrain_measure_patches(terrain, patches);
            terrain_measure_coarser_patches(terrain, patches);
        }
        if (terrain->changed_areas.count) terrain_note_changes(&standing[i], &terrain->changed_areas, standing, count);
        terrain->changed_areas.count = 0;
    }
    // Once for each terrain, whose edges may be near what changed in several.
    const double began = metric_begin_timing(&update_time);
    for (uint32_t i = 0; i < count; i++) {
        terrain_resource *terrain = standing[i].terrain;
        terrain_follow_on_edges(terrain, standing, count);
        for (uint32_t at = 0; at < terrain->areas_to_follow.count; at++)
            terrain_add_area(&terrain->undrawn_areas, terrain->areas_to_follow.items[at]);
        terrain->areas_to_follow.count = 0;
    }
    metric_end_timing(&update_time, began);
}

// ---- the api's

// The terrains of world, *count of them, for call, whose values, called name, must be there. The first one's grid step
// is that of every area.
static const terrain_placed *list_for_area(cog_world world, const void *values, const char *name, cog_arena *arena,
                                           uint32_t *count, const char *call) {
    *count = 0;
    if (values) return terrain_list_placed(world, arena, count, call);
    core_api->fail_at_call(call, "%s is NULL", name);
    return nullptr;
}

// find_overlap for the terrain at index in placed: false for one of another grid step too.
static bool find_placed_overlap(const terrain_placed *placed, uint32_t index, cog_terrain_area area, overlap *found) {
    return placed[index].terrain->grid_step == placed[0].terrain->grid_step &&
           find_overlap(placed[index].terrain, placed[index].corner, area, found);
}

void terrain_read_heights(cog_world world, cog_terrain_area area, float *heights) {
    if (!area.width || !area.depth) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena), point_count = (size_t)area.width * area.depth;
    uint32_t count;
    const terrain_placed *placed =
        list_for_area(world, heights, "heights", arena, &count, "terrain_api->read_heights");
    for (size_t i = 0; heights && i < point_count; i++) heights[i] = COG_TERRAIN_HOLE;
    // From the last, so that where two have land the first in the world's order stays.
    for (uint32_t i = count; i-- > 0;) {
        const terrain_resource *terrain = placed[i].terrain;
        overlap part;
        if (!find_placed_overlap(placed, i, area, &part)) continue;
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

void terrain_read_ground(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t *weights) {
    if (!area.width || !area.depth) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    uint32_t count;
    const terrain_placed *placed = list_for_area(world, weights, "weights", arena, &count, "terrain_api->read_ground");
    if (weights) memset(weights, 0, (size_t)area.width * area.depth);
    // From the last, so that where two have the ground the first in the world's order stays.
    for (uint32_t i = count; i-- > 0;) {
        const terrain_resource *terrain = placed[i].terrain;
        const terrain_ground_channels channels = terrain_find_channels(terrain, ground);
        overlap part;
        if (!has_ground(terrain, &channels, ground) || !find_placed_overlap(placed, i, area, &part)) continue;
        for (uint32_t row = 0; row < part.depth; row++) {
            uint8_t *to = &weights[(size_t)(part.row + row) * area.width + part.column];
            for (uint32_t column = 0; column < part.width; column++)
                to[column] = terrain->splat_map_count
                                 ? terrain_get_weight(terrain, &channels, part.x + column, part.z + row) : UINT8_MAX;
        }
    }
    core_api->arena_reset_to(arena, mark);
}

// Makes write, but for its terrain and corner, into every terrain of world under its area, its values called name.
static void write_area(cog_world world, terrain_write write, const char *name, const char *call) {
    if (!write.area.width || !write.area.depth) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const void *values = write.heights ? (const void *)write.heights : write.weights;
    uint32_t count;
    const terrain_placed *placed = list_for_area(world, values, name, arena, &count, call);
    for (uint32_t i = 0; i < count; i++) {
        overlap part;
        if (!find_placed_overlap(placed, i, write.area, &part)) continue;
        write.terrain = placed[i].handle;
        write.corner = placed[i].corner;
        terrain_resource *terrain = terrain_begin_write(write.terrain, &write);
        if (terrain) make_write(terrain, &write);
    }
    core_api->arena_reset_to(arena, mark);
}

void terrain_write_heights(cog_world world, cog_terrain_area area, const float *heights) {
    write_area(world, (terrain_write){.area = area, .heights = heights}, "heights", "terrain_api->write_heights");
}

void terrain_write_ground(cog_world world, cog_terrain_area area, uint32_t ground, const uint8_t *weights) {
    write_area(world, (terrain_write){.area = area, .weights = weights, .ground = ground}, "weights",
               "terrain_api->write_ground");
}
