// Lists of levels of detail (api.md, scene; architecture.md, Scene, Levels of detail): a cog_mesh_lods and a
// cog_material_lods, resources holding a copy of their levels in CPU memory, READY at their create, from any thread;
// and what each scene update derives from the components of them in its world, through scene's own buffer: the first of
// each list as the entity's cog_mesh or cog_material.
//
// A list is freed on the main thread, at step 2 of the frame after its destroy, so a render reading it keeps it until
// the frame ends.
//
// A list may own its meshes, for src/gltf/ (scene/shared_mesh.h): it destroys them as it is freed, and is listed for a
// device loss as they are, so that a create into its handle puts a new one in its place. A game that makes none carries
// none of that, which a list reaches through its let_go alone.
//
// A CHANGED query hands out the chunks whose list, or whose mesh or material, was stamped since the last update, so a
// mesh the game sets beside a list is replaced at the next one. A list made or destroyed changes what every entity
// holding it has, and stamps none, so the update after looks at every entity with a list. One whose list is not READY
// has no mesh, or no material, until it is. What an entity has is written in place, and what it lacks is added by a
// command (given.c).
//
// A scene keeps the mesh and the material each entity was given, by which it tells one of the game's from that of the
// list before, so that it warns of the game's alone. With the component removed the mesh stays as the entity's own, and
// so does the material: a game that goes back to one mesh may set that very one as it removes the list, which no update
// could tell from scene's.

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
    core_api->free(*(void **)data);
}

// A list's destroy, from any thread: it goes by let_go, queued with its address.
static void queue_letting_go(void *list, void (*let_go)(void *data)) {
    __atomic_add_fetch(&list_changes, 1, __ATOMIC_ACQ_REL);
    platform_api->loop_queue(let_go, &list, sizeof list);
}

static void destroy_mesh_list(void *object) {
    const scene_mesh_lods *list = object;
    queue_letting_go(object, list->let_go);
}

static void destroy_material_list(void *object) {
    queue_letting_go(object, free_queued);
}

static const cog_resource_type mesh_lods_type = {.name = "mesh_lods", .destroy = destroy_mesh_list};
static const cog_resource_type material_lods_type = {.name = "material_lods", .destroy = destroy_material_list};

// Whether levels, name's, are 1 to 8, failing call with why if not.
static bool is_count_valid(const void *levels, uint32_t count, const char *name, const char *call) {
    if (!count || count > COG_MESH_MAX_LODS) {
        core_api->fail_at_call(call, "count is %" PRIu32 ", not 1 to %d levels", count, COG_MESH_MAX_LODS);
        return false;
    }
    if (!levels) core_api->fail_at_call(call, "%s is NULL", name);
    return levels;
}

// Whether count lods make a list, failing call with why if not.
static bool is_list_valid(const cog_mesh_lod *lods, uint32_t count, const char *call) {
    if (!is_count_valid(lods, count, "lods", call)) return false;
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

// Makes list a resource of type into res, for call, giving its handle.
static uint64_t put_list(cog_resource res, const cog_resource_type *type, void *list, const char *call) {
    const uint64_t id = core_api->resource_put(res, type, list, COG_RESOURCE_READY, call);
    __atomic_add_fetch(&list_changes, 1, __ATOMIC_ACQ_REL);
    return id;
}

// Puts list, all zeros, into res, made of lods, which make one, and let go of by let_go.
static cog_mesh_lods put_mesh_list(cog_resource res, scene_mesh_lods *list, const cog_mesh_lod *lods, uint32_t count,
                                   void (*let_go)(void *data), const char *call) {
    list->let_go = let_go;
    list->count = count;
    list->triangle_pixels = scene_get_detail_settings().triangle_pixels;
    memcpy(list->items, lods, count * sizeof *lods);
    return (cog_mesh_lods){put_list(res, &mesh_lods_type, list, call)};
}

cog_mesh_lods scene_mesh_lods_create(cog_resource res, const cog_mesh_lod *lods, uint32_t count) {
    static const char call[] = "scene_api->mesh_lods_create";
    if (!res.id || !is_list_valid(lods, count, call)) return (cog_mesh_lods){};
    return put_mesh_list(res, core_api->alloc_zero(sizeof(scene_mesh_lods)), lods, count, free_queued, call);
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
    cog_mesh_lods made = put_mesh_list(res, &owner->list, lods, count, let_go_owning_queued, call);
    // At once inside the render callback, as its meshes are.
    scene_run_on_main(list_queued, owner);
    return made;
}

cog_mesh_lods scene_mesh_lods_get(const char *id) {
    return (cog_mesh_lods){core_api->resource_get(id, &mesh_lods_type, "scene_api->mesh_lods_get", nullptr).id};
}

const scene_mesh_lods *scene_find_mesh_lods(cog_mesh_lods lods, const char *call) {
    return scene_find_ready(lods.id, &mesh_lods_type, call);
}

// How many levels the list of type that id names has, 0 for one not READY and for 0.
static uint32_t get_count(uint64_t id, const cog_resource_type *type, const char *call) {
    const uint32_t *count = scene_find_ready(id, type, call); // what both kinds of list begin with
    return count ? *count : 0;
}

uint32_t scene_mesh_lods_get_count(cog_mesh_lods lods) {
    return get_count(lods.id, &mesh_lods_type, "scene_api->mesh_lods_get_count");
}

void scene_mesh_lods_destroy(cog_mesh_lods lods) {
    core_api->resource_destroy(lods.id, &mesh_lods_type, "scene_api->mesh_lods_destroy");
}

cog_material_lods scene_material_lods_create(cog_resource res, const cog_material *materials, uint32_t count) {
    static const char call[] = "scene_api->material_lods_create";
    if (!res.id || !is_count_valid(materials, count, "materials", call)) return (cog_material_lods){};
    scene_material_lods *list = core_api->alloc(sizeof *list);
    list->count = count;
    for (uint32_t i = 0; i < COG_MESH_MAX_LODS; i++) list->items[i] = materials[i < count ? i : count - 1];
    return (cog_material_lods){put_list(res, &material_lods_type, list, call)};
}

cog_material_lods scene_material_lods_get(const char *id) {
    return (cog_material_lods){
        core_api->resource_get(id, &material_lods_type, "scene_api->material_lods_get", nullptr).id};
}

const scene_material_lods *scene_find_material_lods(cog_material_lods lods, const char *call) {
    return scene_find_ready(lods.id, &material_lods_type, call);
}

uint32_t scene_material_lods_get_count(cog_material_lods lods) {
    return get_count(lods.id, &material_lods_type, "scene_api->material_lods_get_count");
}

void scene_material_lods_destroy(cog_material_lods lods) {
    core_api->resource_destroy(lods.id, &material_lods_type, "scene_api->material_lods_destroy");
}

// ---- what entities with a list are given

static const char update_call[] = "scene_api->update";

// What an entity may have a list of.
typedef enum listed_kind { LISTED_MESH, LISTED_MATERIAL, LISTED_COUNT } listed_kind;

// Of each, its list's type, what it is among the given, and its name.
static const struct {
    const cog_resource_type *type;
    scene_given_part part;
    const char *name;
} kinds[LISTED_COUNT] = {
    [LISTED_MESH] = {&mesh_lods_type, SCENE_GIVEN_MESH, "mesh"},
    [LISTED_MATERIAL] = {&material_lods_type, SCENE_GIVEN_MATERIAL, "material"},
};

// The terms of every query, each a bare handle: the list of each kind, then what it gives.
enum { LODS_TERMS, OWN_TERMS = LODS_TERMS + LISTED_COUNT, TERM_COUNT = OWN_TERMS + LISTED_COUNT };

// What an entity was given, by its index.
typedef struct given_items {
    uint32_t generation;          // the entity's, 0 for none
    bool is_warned[LISTED_COUNT]; // of one of the game's beside its list
    uint64_t ids[LISTED_COUNT];   // the last mesh and material, 0 while its list was not READY
} given_items;

struct scene_lods {
    cog_world world;
    // The entities with a list of meshes, and those with one of materials alone, so that each is given all at once.
    // First all of each, then those changed alone.
    cog_query queries[2][LISTED_COUNT];
    uint64_t list_changes; // the count its last update saw
    scene_giving giving;
    given_items *given;
    uint32_t given_capacity;
};

// A list's first mesh or material, kept for the neighbours sharing the list.
typedef struct first_item {
    uint64_t lods;
    const uint64_t *id; // in the list, NULL for one not READY
} first_item;

// What an update derives with.
typedef struct deriving {
    scene_lods *system;
    const cog_world_head *world;
    cog_command_buffer buffer;
    first_item firsts[LISTED_COUNT];
    bool recorded; // a removal
} deriving;

scene_lods *scene_lods_make(cog_world world) {
    scene_lods *system = core_api->alloc_zero(sizeof *system);
    system->world = world;
    system->giving = scene_giving_make(world, 0);
    for (listed_kind kind = 0; kind < LISTED_COUNT; kind++) {
        cog_term terms[TERM_COUNT] = {
            [LODS_TERMS + LISTED_MESH].component = scene_components.mesh_lods,
            [LODS_TERMS + LISTED_MATERIAL].component = scene_components.material_lods,
            [OWN_TERMS + LISTED_MESH].component = scene_components.mesh,
            [OWN_TERMS + LISTED_MATERIAL].component = scene_components.material,
        };
        for (int is_changed = 0; is_changed < 2; is_changed++) {
            for (uint32_t i = 0; i < TERM_COUNT; i++)
                terms[i].flags = i < kind ? COG_TERM_WITHOUT
                                          : COG_TERM_READONLY | (i > kind ? COG_TERM_OPTIONAL : 0) |
                                                (is_changed ? COG_TERM_CHANGED : 0);
            system->queries[is_changed][kind] = ecs_api->query_create(world, terms, TERM_COUNT);
        }
    }
    return system;
}

void scene_lods_free(scene_lods *system) {
    for (int i = 0; i < 2 * LISTED_COUNT; i++)
        scene_query_destroy(system->world, system->queries[i / LISTED_COUNT][i % LISTED_COUNT]);
    scene_giving_free(&system->giving);
    core_api->free(system->given);
    core_api->free(system);
}

// The first mesh's or material's id in the list of kind that lods names: NULL for one not READY, a stale one failing
// call.
static const uint64_t *find_first(listed_kind kind, uint64_t lods, const char *call) {
    const void *list = scene_find_ready(lods, kinds[kind].type, call);
    if (!list) return nullptr;
    return kind == LISTED_MESH ? &((const scene_mesh_lods *)list)->items[0].mesh.id
                               : &((const scene_material_lods *)list)->items[0].id;
}

bool scene_lods_is_given(cog_world world, cog_entity entity, cog_component component) {
    const bool is_mesh = component == scene_components.mesh;
    const uint64_t *lods = ecs_api->entity_read(
        world, entity, is_mesh ? scene_components.mesh_lods : scene_components.material_lods);
    const uint64_t *own = ecs_api->entity_read(world, entity, component);
    const uint64_t *first = lods && own ? find_first(is_mesh ? LISTED_MESH : LISTED_MATERIAL, *lods, nullptr) : nullptr;
    return first && *first == *own;
}

// Has room in system->given for index_count entity indices.
static void grow_given(scene_lods *system, uint32_t index_count) {
    uint32_t capacity = system->given_capacity;
    system->given = scene_make_room(system->given, &system->given_capacity, index_count, sizeof *system->given);
    if (system->given_capacity > capacity)
        memset(system->given + capacity, 0, (system->given_capacity - capacity) * sizeof *system->given);
}

// Warns, once, where id, what entity has of kind, is the game's own.
static void check_own(const scene_lods *system, listed_kind kind, given_items *given, cog_entity entity, uint64_t id) {
    if (given->is_warned[kind] || !id || id == given->ids[kind] ||
        scene_is_component_derived(nullptr, system->world, entity, system->giving.components[kinds[kind].part]))
        return;
    const char *name = kinds[kind].name;
    core_api->log(COG_LOG_WARN, "%s: entity %u has a cog_%s of its own beside its cog_%s_lods, whose first %s "
                                "takes its place", update_call, entity.index, name, name, name);
    given->is_warned[kind] = true;
}

// Gives the entity at row of chunk the first of each list it has, or takes that away while the list is not READY.
static void derive(deriving *d, const cog_chunk *chunk, uint32_t row) {
    scene_lods *system = d->system;
    const cog_entity entity = cog_chunk_ids(chunk)[row];
    given_items *given = &system->given[entity.index];
    if (given->generation != entity.generation) *given = (given_items){.generation = entity.generation};
    const void *values[SCENE_GIVEN_COUNT];
    uint32_t changes = 0;
    uint64_t mesh = 0; // what it ends up with
    for (listed_kind kind = 0; kind < LISTED_COUNT; kind++) {
        const scene_given_part part = kinds[kind].part;
        const uint64_t *lods = cog_chunk_column(chunk, LODS_TERMS + kind);
        const uint64_t *has = cog_chunk_column(chunk, OWN_TERMS + kind);
        if (has) has += row;
        if (kind == LISTED_MESH && has) mesh = *has;
        if (!lods || !lods[row]) continue; // no list, so one of the game's stands
        first_item *first = &d->firsts[kind];
        if (lods[row] != first->lods) *first = (first_item){lods[row], find_first(kind, lods[row], update_call)};
        const uint64_t id = first->id ? *first->id : 0;
        if (kind == LISTED_MESH) mesh = id;
        if (has && *has != id) check_own(system, kind, given, entity, *has);
        given->ids[kind] = id;
        values[part] = first->id;
        if (first->id) {
            if (!has || *has != id) changes |= 1u << part;
        } else if (has) {
            ecs_api->command_buffer_remove(d->buffer, &entity, 1, system->giving.components[part]);
            d->recorded = true;
        }
    }
    if (changes)
        scene_give(&system->giving, d->buffer, d->world, entity, values, changes,
                   scene_mesh_bounds((cog_mesh){mesh}, &(cog_box){}));
}

void scene_lods_update(scene_lods *system, cog_command_buffer buffer) {
    deriving d = {.system = system, .world = ecs_api->world_head(system->world, update_call), .buffer = buffer};
    if (!d.world) return;
    const uint64_t changes = __atomic_load_n(&list_changes, __ATOMIC_ACQUIRE);
    const cog_query *queries = system->queries[changes == system->list_changes];
    system->list_changes = changes;
    for (listed_kind kind = 0; kind < LISTED_COUNT; kind++) {
        uint32_t count;
        const cog_chunk *chunks = ecs_api->query_chunks(queries[kind], &count);
        if (count) grow_given(system, d.world->next_index);
        for (uint32_t i = 0; i < count; i++)
            for (uint32_t row = 0; row < chunks[i].count; row++) derive(&d, &chunks[i], row);
    }
    if (scene_giving_finish(&system->giving, buffer) || d.recorded) ecs_api->command_buffer_apply(buffer, update_call);
}
