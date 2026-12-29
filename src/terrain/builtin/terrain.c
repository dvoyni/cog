// Terrains (architecture.md, Terrain, A terrain, and Size and heights): a resource holding its heights in CPU memory,
// READY at its create, from any thread; its desc's checks; and the component by which an entity shows it.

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

static void free_queued(void *data) {
    core_api->free(*(terrain_resource **)data);
}

static void destroy(void *object) {
    platform_api->loop_queue(free_queued, &object, sizeof object);
}

static const cog_resource_type terrain_type = {.name = "terrain", .destroy = destroy};

const terrain_resource *terrain_read(cog_terrain terrain, const char *call) {
    cog_resource_state state;
    const terrain_resource *object = core_api->resource_object(terrain.id, &terrain_type, call, &state, nullptr);
    return state == COG_RESOURCE_READY ? object : nullptr;
}

void terrain_destroy(cog_terrain terrain) {
    core_api->resource_destroy(terrain.id, &terrain_type, "terrain_api->destroy");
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
    return (cog_terrain){core_api->resource_put(res, &terrain_type, terrain, COG_RESOURCE_READY, call)};
}
