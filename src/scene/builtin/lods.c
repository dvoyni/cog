// Lists of levels of detail (api.md, scene; architecture.md, Scene, Levels of detail): a cog_mesh_lods, a resource
// holding a copy of its levels in CPU memory, READY at its create, from any thread; and what each scene update derives
// from the cog_mesh_lods components of its world, through scene's own buffer: the list's first mesh as the entity's
// cog_mesh.
//
// A list is freed on the main thread, at step 2 of the frame after its destroy, so a render reading it keeps it until
// the frame ends.
//
// A list may own its meshes, for src/gltf/ (scene/shared_mesh.h): it destroys them as it is freed, and is listed for a
// device loss as they are, so that a create into its handle puts a new one in its place. A game that makes none carries
// none of that, which a list reaches through its let_go alone.
//
// A CHANGED query hands out the chunks whose cog_mesh_lods or cog_mesh was stamped since the last update, so a mesh the
// game sets beside a list is replaced at the next one. A list made or destroyed changes what every entity
// holding it has, and stamps none, so the update after looks at every entity with a list. One whose list is not READY
// has no mesh until it is. What an entity has is written in place, and what it lacks is added by one command (given.c).
//
// A scene keeps the mesh each entity was given, by which it tells a mesh of the game's from that of the list before, so
// that it warns of the game's alone. With the component removed the mesh stays as the entity's own: a game that goes
// back to one mesh may set that very one as it removes the list, which no update could tell from scene's.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "scene/shared_mesh.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// How many times a list was made or destroyed, atomically.
static uint64_t list_changes;

static void free_queued(void *data) {
    core_api->free(*(scene_mesh_lods **)data);
}

static void destroy(void *object) {
    const scene_mesh_lods *list = object;
    __atomic_add_fetch(&list_changes, 1, __ATOMIC_ACQ_REL);
    platform_api->loop_queue(list->let_go, &object, sizeof object);
}

static const cog_resource_type mesh_lods_type = {.name = "mesh_lods", .destroy = destroy};

// Whether count lods make a list, failing call with why if not.
static bool is_list_valid(const cog_mesh_lod *lods, uint32_t count, const char *call) {
    if (!count || count > COG_MESH_MAX_LODS) {
        core_api->fail_at_call(call, "count is %" PRIu32 ", not 1 to %d levels", count, COG_MESH_MAX_LODS);
        return false;
    }
    if (!lods) {
        core_api->fail_at_call(call, "lods is NULL");
        return false;
    }
    if (!lods[0].mesh.id) {
        core_api->fail_at_call(call, "the first level's mesh is 0");
        return false;
    }
    for (uint32_t i = 1; i < count; i++)
        if (!(lods[i].pixels >= 0) || !isfinite(lods[i].pixels)) {
            core_api->fail_at_call(call, "level %" PRIu32 "'s pixels is %g, not a finite number of 0 or more", i,
                                   (double)lods[i].pixels);
            return false;
        }
    return true;
}

// Puts list, all zeros, into res, made of lods, which make one, and let go of by let_go.
static cog_mesh_lods put_list(cog_resource res, scene_mesh_lods *list, const cog_mesh_lod *lods, uint32_t count,
                              void (*let_go)(void *data), const char *call) {
    list->let_go = let_go;
    list->count = count;
    memcpy(list->items, lods, count * sizeof *lods);
    cog_mesh_lods made = {core_api->resource_put(res, &mesh_lods_type, list, COG_RESOURCE_READY, call)};
    __atomic_add_fetch(&list_changes, 1, __ATOMIC_ACQ_REL);
    return made;
}

cog_mesh_lods scene_mesh_lods_create(cog_resource res, const cog_mesh_lod *lods, uint32_t count) {
    static const char call[] = "scene_api->mesh_lods_create";
    if (!res.id || !is_list_valid(lods, count, call)) return (cog_mesh_lods){};
    return put_list(res, core_api->alloc_zero(sizeof(scene_mesh_lods)), lods, count, free_queued, call);
}

// ---- lists that own their meshes

typedef struct owning_list {
    scene_mesh_lods list; // first, as the resource's object
    uint32_t holds;       // its resource's, and its listing's until that has run: the main thread's once it is put
    cog_gfx_made made;
} owning_list;

static void destroy_meshes(const cog_mesh_lod *lods, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) scene_mesh_destroy(lods[i].mesh);
}

static void let_go_of_hold(owning_list *owner) {
    if (--owner->holds) return;
    gfx_api->made_remove(&owner->made);
    core_api->free(owner);
}

static void let_go_owning_queued(void *data) {
    owning_list *owner = *(owning_list **)data;
    destroy_meshes(owner->list.items, owner->list.count);
    let_go_of_hold(owner);
}

// A device loss's release of a list whose meshes went with the device.
static bool lose(void *) {
    __atomic_add_fetch(&list_changes, 1, __ATOMIC_ACQ_REL);
    return true;
}

// Lists for a device loss a list that owns its meshes, or loses it at once where a loss took them first. The main
// thread's.
static void list_queued(void *data) {
    owning_list *owner = *(owning_list **)data;
    const uint64_t handle = owner->made.handle;
    bool is_lost = false;
    for (uint32_t i = 0; i < owner->list.count; i++)
        is_lost = is_lost || scene_mesh_is_lost(owner->list.items[i].mesh);
    if (is_lost) {
        lose(owner);
        core_api->resource_lost(handle, owner);
    } else {
        gfx_api->made_add(&owner->made, handle, owner, lose);
    }
    let_go_of_hold(owner);
}

cog_mesh_lods scene_mesh_lods_create_owning(cog_resource res, const cog_mesh_lod *lods, uint32_t count) {
    static const char call[] = "scene_mesh_lods_create_owning";
    if (!res.id || !is_list_valid(lods, count, call)) {
        if (lods) destroy_meshes(lods, count);
        return (cog_mesh_lods){};
    }
    owning_list *owner = core_api->alloc_zero(sizeof *owner);
    owner->holds = 2;
    owner->made.handle = res.id;
    cog_mesh_lods made = put_list(res, &owner->list, lods, count, let_go_owning_queued, call);
    // At once inside the render callback, as its meshes are.
    scene_run_on_main(list_queued, owner);
    return made;
}

cog_mesh_lods scene_mesh_lods_get(const char *id) {
    return (cog_mesh_lods){core_api->resource_get(id, &mesh_lods_type, "scene_api->mesh_lods_get", nullptr).id};
}

const scene_mesh_lods *scene_find_mesh_lods(cog_mesh_lods lods, const char *call) {
    cog_resource_state state;
    const scene_mesh_lods *list = core_api->resource_object(lods.id, &mesh_lods_type, call, &state, nullptr);
    return state == COG_RESOURCE_READY ? list : nullptr;
}

uint32_t scene_mesh_lods_get_count(cog_mesh_lods lods) {
    const scene_mesh_lods *list = scene_find_mesh_lods(lods, "scene_api->mesh_lods_get_count");
    return list ? list->count : 0;
}

void scene_mesh_lods_destroy(cog_mesh_lods lods) {
    core_api->resource_destroy(lods.id, &mesh_lods_type, "scene_api->mesh_lods_destroy");
}

// ---- what entities with a list are given

static const char update_call[] = "scene_api->update";

// The terms of both queries, in order.
enum { LODS_TERM, MESH_TERM, TERM_COUNT };

// What an entity was given, by its index.
typedef struct given_mesh {
    uint32_t generation; // the entity's, 0 for none
    bool is_warned;      // of a mesh of the game's beside its list
    cog_mesh mesh;       // the last, 0 while its list was not READY
} given_mesh;

struct scene_lods {
    cog_world world;
    cog_query changed, all;
    uint64_t list_changes; // the count its last update saw
    scene_giving giving;
    given_mesh *given;
    uint32_t given_capacity;
};

// A list's first mesh, kept for the neighbours sharing the list.
typedef struct first_mesh {
    cog_mesh_lods lods;
    cog_mesh mesh; // 0 for a list not READY
    bool is_ready;
} first_mesh;

scene_lods *scene_lods_make(cog_world world) {
    cog_term terms[TERM_COUNT] = {
        [LODS_TERM] = {scene_components.mesh_lods, COG_TERM_READONLY | COG_TERM_CHANGED},
        [MESH_TERM] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED},
    };

    scene_lods *system = core_api->alloc_zero(sizeof *system);
    system->world = world;
    system->giving = scene_giving_make(world, 0);
    system->changed = ecs_api->query_create(world, terms, TERM_COUNT);
    for (uint32_t i = 0; i < TERM_COUNT; i++) terms[i].flags &= ~COG_TERM_CHANGED;
    system->all = ecs_api->query_create(world, terms, TERM_COUNT);
    return system;
}

void scene_lods_free(scene_lods *system) {
    scene_query_destroy(system->world, system->changed);
    scene_query_destroy(system->world, system->all);
    scene_giving_free(&system->giving);
    core_api->free(system->given);
    core_api->free(system);
}

bool scene_lods_is_mesh_given(cog_world world, cog_entity entity) {
    const cog_mesh_lods *lods = ecs_api->entity_read(world, entity, scene_components.mesh_lods);
    const scene_mesh_lods *list = lods ? scene_find_mesh_lods(*lods, nullptr) : nullptr;
    const cog_mesh *mesh = ecs_api->entity_read(world, entity, scene_components.mesh);
    return list && mesh && mesh->id == list->items[0].mesh.id;
}

// Has room in system->given for index_count entity indices.
static void grow_given(scene_lods *system, uint32_t index_count) {
    uint32_t capacity = system->given_capacity;
    system->given = scene_make_room(system->given, &system->given_capacity, index_count, sizeof *system->given);
    if (system->given_capacity > capacity)
        memset(system->given + capacity, 0, (system->given_capacity - capacity) * sizeof *system->given);
}

// Warns, once, where the mesh entity has is the game's own.
static void check_mesh(const scene_lods *system, given_mesh *given, cog_entity entity, cog_mesh mesh) {
    if (given->is_warned || !mesh.id || mesh.id == given->mesh.id ||
        scene_is_component_derived(nullptr, system->world, entity, scene_components.mesh))
        return;
    core_api->log(COG_LOG_WARN, "%s: entity %u has a cog_mesh of its own beside its cog_mesh_lods, whose first mesh "
                                "takes its place", update_call, entity.index);
    given->is_warned = true;
}

// Gives entity, whose mesh is has, NULL for none, its list's first, or takes its mesh away through buffer while the
// list is not READY: true where it recorded a removal.
static bool derive(scene_lods *system, const cog_world_head *world, cog_command_buffer buffer, cog_entity entity,
                   const first_mesh *first, const cog_mesh *has) {
    given_mesh *given = &system->given[entity.index];
    if (given->generation != entity.generation) *given = (given_mesh){.generation = entity.generation};
    bool is_same = has && has->id == first->mesh.id;
    if (has && !is_same) check_mesh(system, given, entity, *has);
    given->mesh = first->mesh;
    if (is_same) return false;
    if (first->mesh.id) {
        scene_give(&system->giving, buffer, world, entity, (const void *const[SCENE_GIVEN_COUNT]){
            [SCENE_GIVEN_MESH] = &first->mesh}, SCENE_MESH_CHANGES, first->is_ready);
        return false;
    }
    if (has) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh);
    return has;
}

static first_mesh find_first(cog_mesh_lods lods) {
    const scene_mesh_lods *list = scene_find_mesh_lods(lods, update_call);
    first_mesh first = {.lods = lods, .mesh = list ? list->items[0].mesh : (cog_mesh){}};
    first.is_ready = scene_mesh_bounds(first.mesh, &(cog_box){});
    return first;
}

void scene_lods_update(scene_lods *system, cog_command_buffer buffer) {
    const cog_world_head *world = ecs_api->world_head(system->world, update_call);
    if (!world) return;
    uint64_t changes = __atomic_load_n(&list_changes, __ATOMIC_ACQUIRE);
    uint32_t count;
    const cog_chunk *chunks =
        ecs_api->query_chunks(changes == system->list_changes ? system->changed : system->all, &count);
    system->list_changes = changes;
    if (!count) return;
    grow_given(system, world->next_index);
    bool recorded = false;
    first_mesh first = {};
    for (uint32_t i = 0; i < count; i++) {
        const cog_mesh_lods *lods = cog_chunk_column(&chunks[i], LODS_TERM);
        const cog_mesh *meshes = cog_chunk_column(&chunks[i], MESH_TERM);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (!lods[row].id) continue; // no list, so a mesh of the game's stands
            if (lods[row].id != first.lods.id) first = find_first(lods[row]);
            recorded |= derive(system, world, buffer, cog_chunk_ids(&chunks[i])[row], &first,
                               meshes ? &meshes[row] : nullptr);
        }
    }
    recorded |= scene_giving_finish(&system->giving, buffer);
    if (recorded) ecs_api->command_buffer_apply(buffer, update_call);
}
