// Terrains (architecture.md, Terrain, A terrain, and Size and heights): a resource holding its heights in CPU memory,
// READY at its create, from any thread, or once its file is loaded, which loader.c reads; its desc's checks; and the
// component by which an entity shows it.

#include "ecs/api.h"
#include "platform/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// ---- the component: it alone here calls ecs, so ecs is asked for as terrain is registered

static cog_component component;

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
}

cog_component terrain_component(void) {
    return component;
}

// ---- the resource

// What a cog_terrain's handle holds. The terrain in it is never written over but replaced, by a load of its file, so
// that one loading again is there as it was until it is whole anew.
struct terrain_object {
    uint64_t handle;
    terrain_resource *terrain; // atomically; NULL until its first load ends
    uint32_t load_number;      // the latest load's, and one more once destroyed; atomically, written under the lock
    uint32_t holder_count;     // the handle and each load under way, atomically
};

// Taken as a load begins, as one ends and as an object is destroyed.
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
    core_api->free(object->terrain);
    core_api->free(object);
}

static void release_queued(void *data) {
    release_object(*(terrain_object **)data);
}

static void free_queued(void *data) {
    core_api->free(*(terrain_resource **)data);
}

static void destroy(void *resource) {
    terrain_object *object = resource;
    core_api->mutex_lock(&lock);
    __atomic_add_fetch(&object->load_number, 1, __ATOMIC_RELEASE);
    core_api->mutex_unlock(&lock);
    platform_api->loop_queue(release_queued, &object, sizeof object);
}

static const cog_resource_type terrain_type = {.name = "terrain", .destroy = destroy};

const terrain_resource *terrain_read(cog_terrain terrain, const char *call) {
    const terrain_object *object = core_api->resource_object(terrain.id, &terrain_type, call, nullptr, nullptr);
    return object ? __atomic_load_n(&object->terrain, __ATOMIC_ACQUIRE) : nullptr;
}

cog_terrain terrain_get(const char *id) {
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
        terrain = __atomic_exchange_n(&object->terrain, terrain, __ATOMIC_ACQ_REL);
        core_api->resource_ready(object->handle, object);
    }
    core_api->mutex_unlock(&lock);
    // The one it took the place of, which may be read until the frame ends, or its own where it came too late.
    if (terrain) platform_api->loop_queue(free_queued, &terrain, sizeof terrain);
    release_object(object);
}

void terrain_fail_load(terrain_load load, const char *why) {
    if (!terrain_is_load_over(load)) core_api->resource_failed(load.object->handle, load.object, "%s", why);
    release_object(load.object);
}

// ---- making one

// Whether squares a side make a terrain, failing call with the sizes that do where they do not.
static bool is_size_valid(uint32_t squares, const char *call) {
    if (squares >= TERRAIN_MIN_SQUARES && squares <= TERRAIN_MAX_SQUARES && !(squares & (squares - 1))) return true;
    core_api->fail_at_call(call, "squares is %" PRIu32 ": a terrain has 16, 32, 64, 128, 256, 512, 1024, 2048 or 4096 "
                                 "a side, and one height more", squares);
    return false;
}

static bool is_desc_valid(const cog_terrain_desc *desc, const char *call) {
    if (!desc) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!is_size_valid(desc->squares, call)) return false;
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
    return true;
}

cog_terrain terrain_create(cog_resource res, const cog_terrain_desc *desc) {
    static const char call[] = "terrain_api->create";
    if (!res.id || !is_desc_valid(desc, call)) return (cog_terrain){};
    const size_t side = desc->squares + 1, size = side * side * sizeof *desc->heights;
    terrain_resource *terrain = core_api->alloc(sizeof *terrain + size);
    terrain->squares = desc->squares;
    terrain->grid_step = desc->grid_step;
    terrain->lowest = desc->lowest;
    terrain->highest = desc->highest;
    memcpy(terrain->heights, desc->heights, size);
    terrain_object *object = make_object(res, terrain);
    return (cog_terrain){core_api->resource_put(res, &terrain_type, object, COG_RESOURCE_READY, call)};
}
