// Terrains (architecture.md, Terrain, A terrain, and Size and heights): a resource holding its heights in CPU memory,
// READY at its create, from any thread, or once its file is loaded, which loader.c reads; its desc's checks; and the
// component by which an entity shows it, with the one that keeps what terrain gave the entity.

#include "ecs/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the component: it alone here calls ecs, so ecs is asked for as terrain is registered

static cog_component component, given_component;

// cog_terrain is a bare handle, whole a field named as its own is.
typedef struct terrain_handle {
    cog_terrain id;
} terrain_handle;

static const cog_field fields[] = {COG_FIELD_RESOURCE(terrain_handle, id)};

void terrain_register_component(void) {
    if (component) return;
    component = ecs_api->component_register("cog_terrain", sizeof(cog_terrain));
    if (!component || !ecs_api->component_describe(component, &(cog_component_desc){fields, 1}))
        core_api->log(COG_LOG_FATAL, "cog_terrain_builtin_register: cog_terrain is not registered: a game registers "
                                     "its own components after its plugins");
    given_component = ecs_api->component_register("cog_terrain_given", sizeof(terrain_given));
    ecs_api->derived_check_register(terrain_is_component_derived, nullptr);
}

cog_component terrain_component(void) {
    return component;
}

cog_component terrain_given_component(void) {
    return given_component;
}

// ---- the resource

terrain_resource *terrain_resource_make(uint32_t squares, uint32_t patch_squares, float grid_step, float lowest,
                                        float highest, bool has_holes) {
    const terrain_resource sizes = {.holder_count = 1, .squares = squares, .patch_squares = patch_squares,
                                    .grid_step = grid_step, .lowest = lowest, .highest = highest,
                                    .has_holes = has_holes, .edges = terrain_edges_make()};
    const size_t height_count = (size_t)(squares + 1) * (squares + 1);
    const uint32_t patch_count = terrain_count_finer_patches(&sizes, terrain_count_levels(&sizes));
    terrain_resource *terrain = core_api->alloc(sizeof *terrain + height_count * sizeof *terrain->heights +
                                                patch_count * sizeof *terrain->patch_ranges);
    *terrain = sizes;
    terrain->patch_ranges = (terrain_height_range *)&terrain->heights[height_count];
    return terrain;
}

void terrain_resource_hold(terrain_resource *terrain) {
    __atomic_add_fetch(&terrain->holder_count, 1, __ATOMIC_RELAXED);
}

void terrain_resource_release(terrain_resource *terrain) {
    if (!terrain || __atomic_sub_fetch(&terrain->holder_count, 1, __ATOMIC_ACQ_REL)) return;
    terrain_free_gpu_copy(terrain->gpu_copy);
    terrain_edges_free(terrain->edges);
    for (uint32_t i = 0; i < TERRAIN_MAX_SPLAT_MAPS; i++) core_api->free(terrain->splat_maps[i]);
    core_api->free(terrain);
}

// What a cog_terrain's handle holds. The terrain in it is never written over but replaced, by a load of its file, so
// that one loading again is there as it was until it is whole anew.
struct terrain_object {
    uint64_t handle;
    terrain_resource *terrain; // atomically; NULL until its first load ends
    terrain_resource *drawn;   // the last one drawn, held; NULL until one is; the main thread's
    terrain_held_writes held_writes; // until the load they wait for ends; under the lock
    uint32_t load_number;      // the latest load's, and one more once destroyed; atomically, written under the lock
    uint32_t holder_count;     // the handle and each load under way, atomically
};

// Taken as a load begins, as one ends, as an object is destroyed, and as a write is held or finds that it is not to be,
// so that none is left behind as a load ends.
static cog_mutex lock;

static terrain_object *make_object(cog_resource res, terrain_resource *terrain) {
    terrain_object *object = core_api->alloc_zero(sizeof *object);
    object->handle = res.id;
    object->terrain = terrain;
    object->holder_count = 1;
    return object;
}

static void release_object(terrain_object *object) {
    if (__atomic_sub_fetch(&object->holder_count, 1, __ATOMIC_ACQ_REL)) return;
    terrain_resource_release(object->terrain);
    terrain_resource_release(object->drawn);
    terrain_make_held_writes(&object->held_writes, nullptr);
    core_api->free(object);
}

static void release_queued(void *data) {
    release_object(*(terrain_object **)data);
}

static void release_resource_queued(void *data) {
    terrain_resource_release(*(terrain_resource **)data);
}

static void destroy(void *resource) {
    terrain_object *object = resource;
    core_api->mutex_lock(&lock);
    __atomic_add_fetch(&object->load_number, 1, __ATOMIC_RELEASE);
    core_api->mutex_unlock(&lock);
    platform_api->loop_queue(release_queued, &object, sizeof object);
}

static const cog_resource_type terrain_type = {.name = "terrain", .destroy = destroy};

terrain_resource *terrain_read(cog_terrain terrain, const char *call) {
    const terrain_object *object = core_api->resource_object(terrain.id, &terrain_type, call, nullptr, nullptr);
    return object ? __atomic_load_n(&object->terrain, __ATOMIC_ACQUIRE) : nullptr;
}

terrain_resource *terrain_read_drawn(cog_terrain terrain) {
    terrain_object *object = core_api->resource_object(terrain.id, &terrain_type, nullptr, nullptr, nullptr);
    terrain_resource *held = object ? __atomic_load_n(&object->terrain, __ATOMIC_ACQUIRE) : nullptr;
    if (!held) return nullptr;
    // The first time it waits for its picture too, so that land loaded again stays as it was until then.
    const bool is_ready = terrain_prepare_gpu_copy(held);
    if (!is_ready || (object->drawn != held && terrain_get_picture_state(held) == COG_RESOURCE_PENDING))
        return object->drawn && terrain_has_gpu_copy(object->drawn) ? object->drawn : nullptr;
    if (object->drawn != held) {
        // An earlier view of the frame may show the one before.
        if (object->drawn) platform_api->loop_queue(release_resource_queued, &object->drawn, sizeof object->drawn);
        terrain_resource_hold(held);
        object->drawn = held;
    }
    return held;
}

terrain_resource *terrain_begin_write(cog_terrain handle, const terrain_write *write) {
    cog_resource_state state;
    bool is_reload_due;
    core_api->mutex_lock(&lock);
    terrain_object *object = core_api->resource_object(handle.id, &terrain_type, nullptr, &state, &is_reload_due);
    terrain_resource *terrain = object ? __atomic_load_n(&object->terrain, __ATOMIC_ACQUIRE) : nullptr;
    if (terrain && (is_reload_due || state == COG_RESOURCE_PENDING)) {
        if (write) terrain_hold_write(&object->held_writes, terrain, write);
        terrain = nullptr;
    }
    if (terrain) terrain_make_held_writes(&object->held_writes, terrain);
    core_api->mutex_unlock(&lock);
    return terrain;
}

// Makes the writes held for a terrain that was kept as its id loaded again: on the main thread, since it is in use.
static void make_held_queued(void *data) {
    terrain_begin_write(*(const cog_terrain *)data, nullptr);
}

void terrain_write_name(cog_terrain terrain, char *name, size_t size) {
    const char *id = core_api->resource_id_of(terrain.id);
    if (id) snprintf(name, size, "\"%s\": terrain", id);
    else snprintf(name, size, "terrain 0x%016" PRIx64, terrain.id);
}

cog_terrain terrain_get(const char *id) {
    terrain_embed();
    return (cog_terrain){core_api->resource_get(id, &terrain_type, "terrain_api->get", nullptr).id};
}

void terrain_destroy(cog_terrain terrain) {
    core_api->resource_destroy(terrain.id, &terrain_type, "terrain_api->destroy");
}

// ---- a load of its file

terrain_load terrain_begin_load(cog_resource res) {
    bool is_lost;
    terrain_object *object = core_api->resource_awaited(res.id, &terrain_type, &is_lost);
    if (!object) {
        object = make_object(res, nullptr);
        object->load_number = 1;
        object->holder_count = 2;
        // Refused, or dropped with its id, the object is destroyed, and so the load over.
        core_api->resource_put(res, &terrain_type, object, COG_RESOURCE_PENDING, "terrain_api->get");
        return (terrain_load){object, 1};
    }
    // Kept as the reload's own create, but PENDING again. What core holds is not released before it is destroyed, which
    // waits for the lock.
    terrain_load load = {};
    core_api->mutex_lock(&lock);
    core_api->resource_lost(res.id, object);
    if (core_api->resource_keep(res.id, object)) {
        __atomic_add_fetch(&object->holder_count, 1, __ATOMIC_RELAXED);
        load = (terrain_load){object, __atomic_add_fetch(&object->load_number, 1, __ATOMIC_RELEASE)};
    }
    core_api->mutex_unlock(&lock);
    return load;
}

bool terrain_is_load_over(terrain_load load) {
    return __atomic_load_n(&load.object->load_number, __ATOMIC_ACQUIRE) != load.number;
}

void terrain_end_load(terrain_load load, terrain_resource *terrain) {
    terrain_object *object = load.object;
    core_api->mutex_lock(&lock);
    if (!terrain_is_load_over(load)) {
        // Where one more reload was asked for meanwhile, they wait for that.
        bool is_reload_due;
        core_api->resource_object(object->handle, &terrain_type, nullptr, nullptr, &is_reload_due);
        if (!is_reload_due) terrain_make_held_writes(&object->held_writes, terrain);
        terrain = __atomic_exchange_n(&object->terrain, terrain, __ATOMIC_ACQ_REL);
        core_api->resource_ready(object->handle, object);
    }
    core_api->mutex_unlock(&lock);
    // The one it took the place of, which may be read until the frame ends, or its own where it came too late.
    if (terrain) platform_api->loop_queue(release_resource_queued, &terrain, sizeof terrain);
    release_object(object);
}

void terrain_fail_load(terrain_load load, const char *why) {
    if (!terrain_is_load_over(load)) core_api->resource_failed(load.object->handle, load.object, "%s", why);
    release_object(load.object);
}

// ---- making one

// What a patch of desc's terrain has.
static uint32_t get_patch_squares(const cog_terrain_desc *desc) {
    return desc->patch_squares ? desc->patch_squares : TERRAIN_DEFAULT_PATCH_SQUARES;
}

// Whether desc's squares make patches and a terrain, failing call with the sizes that do where they do not.
static bool are_sizes_valid(const cog_terrain_desc *desc, const char *call) {
    const uint32_t squares = desc->squares, patch_squares = get_patch_squares(desc);
    if (!terrain_is_patch_size(patch_squares)) {
        core_api->fail_at_call(call, "patch_squares is %" PRIu32 ", not 16, 32 or 64", patch_squares);
        return false;
    }
    if (squares >= patch_squares && squares <= TERRAIN_MAX_SQUARES && !(squares & (squares - 1))) return true;
    core_api->fail_at_call(call, "squares is %" PRIu32 ": a terrain in patches of %" PRIu32 " has a power of two from "
                                 "%" PRIu32 " to %u a side, and one height more",
                           squares, patch_squares, patch_squares, TERRAIN_MAX_SQUARES);
    return false;
}

static uint32_t count_splat_maps(const cog_terrain_desc *desc) {
    return !desc->splat_maps[0] ? 0 : !desc->splat_maps[1] ? 1 : 2;
}

// Whether desc's splat maps and their grounds are what a terrain may have, failing call otherwise.
static bool are_grounds_valid(const cog_terrain_desc *desc, const char *call) {
    if (desc->splat_maps[1] && !desc->splat_maps[0]) {
        core_api->fail_at_call(call, "splat_maps has a second and no first");
        return false;
    }
    const uint32_t most = count_splat_maps(desc) * TERRAIN_SPLAT_GROUNDS;
    if (desc->ground_count > most) {
        core_api->fail_at_call(call, "ground_count is %" PRIu32 ", more than %" PRIu32 ": 4 for each splat map",
                               desc->ground_count, most);
        return false;
    }
    if (!most || terrain_is_splat_size(desc->squares, desc->splat_points)) return true;
    core_api->fail_at_call(call, "splat_points is %" PRIu32 ": a splat map of a terrain of %" PRIu32 " squares has 1 "
                                 "point more a side than a power of two from 1 to %" PRIu32,
                           desc->splat_points, desc->squares, desc->squares);
    return false;
}

// Whether desc's colour picture is a texture, or none, failing call otherwise. One that failed to load is.
static bool is_picture_valid(const cog_terrain_desc *desc, const char *call) {
    if (!desc->color_picture.id) return true;
    // why is empty for a handle reading FAILED only where the read failed call itself: a stale one or another type's.
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(desc->color_picture.id, gfx_resource_type_get(COG_GFX_RESOURCE_TEXTURE), call,
                                  &state, why);
    return state != COG_RESOURCE_FAILED || why[0];
}

static bool is_desc_valid(const cog_terrain_desc *desc, const char *call) {
    if (!desc) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!are_sizes_valid(desc, call)) return false;
    if (!(desc->grid_step > 0) || !isfinite(desc->grid_step)) {
        core_api->fail_at_call(call, "grid_step is %g, not above 0", (double)desc->grid_step);
        return false;
    }
    if (!isfinite(desc->lowest) || !isfinite(desc->highest) || desc->highest <= desc->lowest) {
        core_api->fail_at_call(call, "highest is %g, not above lowest, %g", (double)desc->highest,
                               (double)desc->lowest);
        return false;
    }
    if (!desc->heights) {
        core_api->fail_at_call(call, "heights is NULL");
        return false;
    }
    return are_grounds_valid(desc, call) && is_picture_valid(desc, call);
}

cog_terrain terrain_create(cog_resource res, const cog_terrain_desc *desc) {
    static const char call[] = "terrain_api->create";
    if (!res.id || !is_desc_valid(desc, call)) return (cog_terrain){};
    terrain_embed();
    const size_t side = desc->squares + 1;
    terrain_resource *terrain = terrain_resource_make(desc->squares, get_patch_squares(desc), desc->grid_step,
                                                      desc->lowest, desc->highest, desc->holes);
    memcpy(terrain->heights, desc->heights, side * side * sizeof *desc->heights);
    const uint32_t splat_map_count = count_splat_maps(desc);
    if (splat_map_count) {
        const size_t splat_size = (size_t)desc->splat_points * desc->splat_points * TERRAIN_SPLAT_GROUNDS;
        uint8_t *splat_maps[TERRAIN_MAX_SPLAT_MAPS];
        for (uint32_t i = 0; i < splat_map_count; i++)
            splat_maps[i] = memcpy(core_api->alloc(splat_size), desc->splat_maps[i], splat_size);
        // Without a count grounds has a number for each channel.
        const uint32_t ground_count = desc->ground_count ? desc->ground_count
                                                         : splat_map_count * TERRAIN_SPLAT_GROUNDS;
        terrain_take_splat_maps(terrain, splat_maps, splat_map_count, desc->splat_points,
                                terrain_make_grounds(desc->grounds, ground_count));
    }
    terrain->color_picture = desc->color_picture;
    const uint32_t patches = terrain_count_patches(terrain, 0);
    const terrain_patch_area all = {.end_x = patches, .end_z = patches};
    terrain_measure_patches(terrain, all);
    terrain_measure_coarser_patches(terrain, all);
    terrain_object *object = make_object(res, terrain);
    // Inside its id's reload, by a loader of the game's own, core keeps the terrain that is there and drops this one.
    bool is_lost;
    const bool is_reload = core_api->resource_awaited(res.id, &terrain_type, &is_lost);
    const cog_terrain made = {core_api->resource_put(res, &terrain_type, object, COG_RESOURCE_READY, call)};
    if (is_reload) platform_api->loop_queue(make_held_queued, &made, sizeof made);
    return made;
}
