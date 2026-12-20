// World transforms, shown and bounds (api.md, scene; architecture.md, Scene, Transforms and visibility): derived by
// each scene update below what changed, and one entity's world transform composed on request.
//
// Each entity carrying cog_transform has cog_world_transform, and each of those whose mesh is ready cog_bounds. An
// update first gives them to the entities that lack them and takes them from those that no longer qualify, through
// scene's buffer, applied at once; the rows those move are stamped, so the walk below finds them. It then takes the
// entities in the chunks whose cog_transform, cog_node or cog_visibility were stamped since its last walk, through
// three CHANGED queries, and from each of those with no such entity above it derives its subtree top down, depth
// first: a world transform is its parent's times its own local transform, shown is its parent's shown and its own
// visibility, and bounds are its mesh's, placed as its cog_sprite_data places them, under its world transform.
// Entities outside the tree have their local transform. A node without cog_transform moves nothing below it, its
// visibility still counting; an entity without cog_visibility is visible.
//
// A mesh's bounds change outside any update, as its versions are drawn or it goes, and so do the frames of a flipbook a
// sprite plays, which bound it: those count bounds_changes, and an update seeing the count moved derives every
// entity's bounds again. Otherwise only the bounds of entities whose mesh, animation or sprite data chunk was stamped,
// and those below a change, are derived again, so an update of a still world derives nothing.
//
// The update writes the derived columns through their chunks and stamps them where a value changed, so an entity
// derived again as it was, such as one sharing a chunk with one that moved, uploads nothing; never cog_transform,
// cog_node or cog_visibility, so its own writes are no change it sees.

#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "cog_scene_update";

static uint64_t bounds_changes; // atomically

void scene_bounds_changed(void) {
    __atomic_fetch_add(&bounds_changes, 1, __ATOMIC_RELAXED);
}

// The queries a scene keeps: what lacks or keeps a derived component wrongly, what changed, and the meshes.
typedef enum query_kind {
    UNDERIVED,      // cog_transform without cog_world_transform
    STRAY,          // cog_world_transform without cog_transform
    UNMESHED,       // cog_bounds without a mesh
    UNPLACED,       // cog_bounds without cog_transform
    MOVED,          // cog_transform changed
    LINKED,         // cog_node changed
    HIDDEN,         // cog_visibility changed
    MESHES_CHANGED, // a mesh, an animation or a sprite's data changed, with cog_transform, cog_bounds optional
    MESHES,         // every mesh with cog_transform, cog_bounds optional
    QUERY_COUNT,
} query_kind;

// The term of the mesh queries telling whether a row has cog_bounds.
constexpr uint32_t bounds_term = 2;

typedef struct entities {
    cog_entity *items;
    uint32_t count, capacity;
} entities;

// What a subtree's walk hands down from a node to its children.
typedef struct placement {
    cog_mat4 matrix;
    bool shown;
} placement;

struct scene_derived {
    cog_world world;
    cog_query queries[QUERY_COUNT];
    uint64_t bounds_changes; // the count its last update saw
    uint64_t updates;
    // By entity index: twice the update that found it in a changed chunk, plus 1 once a walk derived it.
    uint64_t *found;
    uint32_t found_capacity;
    entities changed, add_world, drop_world, add_bounds, drop_bounds, bounded;
    placement *stack; // a walk's placements, by depth
    uint32_t stack_capacity;
};

scene_derived *scene_derived_make(cog_world world) {
    const cog_term terms[QUERY_COUNT][5] = {
        [UNDERIVED] = {{scene_components.transform, COG_TERM_READONLY},
                       {scene_components.world_transform, COG_TERM_WITHOUT}},
        [STRAY] = {{scene_components.world_transform, COG_TERM_READONLY},
                   {scene_components.transform, COG_TERM_WITHOUT}},
        [UNMESHED] = {{scene_components.bounds, COG_TERM_READONLY}, {scene_components.mesh, COG_TERM_WITHOUT}},
        [UNPLACED] = {{scene_components.bounds, COG_TERM_READONLY}, {scene_components.transform, COG_TERM_WITHOUT}},
        [MOVED] = {{scene_components.transform, COG_TERM_READONLY | COG_TERM_CHANGED}},
        [LINKED] = {{scene_components.node, COG_TERM_READONLY | COG_TERM_CHANGED}},
        [HIDDEN] = {{scene_components.visibility, COG_TERM_READONLY | COG_TERM_CHANGED}},
        [MESHES_CHANGED] = {{scene_components.mesh, COG_TERM_READONLY | COG_TERM_CHANGED},
                            {scene_components.transform, COG_TERM_READONLY},
                            {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                            {scene_components.animation_state,
                             COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED},
                            {scene_components.sprite_data, COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED}},
        [MESHES] = {{scene_components.mesh, COG_TERM_READONLY},
                    {scene_components.transform, COG_TERM_READONLY},
                    {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
    };

    scene_derived *d = core_api->alloc_zero(sizeof *d);
    d->world = world;
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) {
        uint32_t count = 0;
        while (count < sizeof terms[kind] / sizeof *terms[kind] && terms[kind][count].component) count++;
        d->queries[kind] = ecs_api->query_create(world, terms[kind], count);
    }
    d->stack_capacity = 16;
    d->stack = core_api->alloc(d->stack_capacity * sizeof *d->stack);
    return d;
}

void scene_derived_free(scene_derived *d) {
    for (query_kind kind = 0; kind < QUERY_COUNT; kind++) scene_query_destroy(d->world, d->queries[kind]);
    entities *lists[] = {&d->changed, &d->add_world, &d->drop_world, &d->add_bounds, &d->drop_bounds, &d->bounded};
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) core_api->free(lists[i]->items);
    core_api->free(d->found);
    core_api->free(d->stack);
    core_api->free(d);
}

static void push(entities *list, cog_entity entity) {
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 64;
        list->items = core_api->realloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = entity;
}

static const cog_entity *ids_of(const cog_chunk *chunk) {
    return ecs_chunk_ids(chunk->base);
}

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// Every entity query hands out, into list.
static void collect(cog_query query, entities *list) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++) push(list, ids_of(&chunks[i])[row]);
}

// Sorts the rows of one of the mesh queries' chunks: those whose mesh is ready gain cog_bounds where they lack it and
// have it derived again where they have it, and the others lose it.
static void sort_meshes(scene_derived *d, cog_query query) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_mesh *meshes = cog_chunk_column(chunk, 0);
        bool bounded = chunk->offsets[1 + bounds_term] != COG_NO_COLUMN;
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_box box;
            bool ready = scene_mesh_bounds(meshes[row], &box);
            if (ready) push(bounded ? &d->bounded : &d->add_bounds, ids_of(chunk)[row]);
            else if (bounded) push(&d->drop_bounds, ids_of(chunk)[row]);
        }
    }
}

// Records list's change into buffer, emptying it: true where it held any.
static bool record(cog_command_buffer buffer, entities *list, cog_component component, bool add) {
    if (!list->count) return false;
    if (add) ecs_api->command_buffer_add(buffer, list->items, list->count, component, nullptr);
    else ecs_api->command_buffer_remove(buffer, list->items, list->count, component);
    list->count = 0;
    return true;
}

// An alive entity's row, its component's value there, NULL where it lacks it.
static void *value_of(const ecs_record *row, cog_component component) {
    char *column = ecs_chunk_column(row->table, row->chunk, component);
    return column ? column + (size_t)row->row * ecs_component_size(component) : nullptr;
}

// Stamps row's chunk's column of component, which its table has, with version.
static void stamp(const ecs_record *row, cog_component component, uint64_t version) {
    uint32_t column = ecs_column_of(row->table, component);
    if (row->chunk->versions[column] < version) row->chunk->versions[column] = version;
}

// The links of the entity row holds, NULL for one outside the tree.
static const cog_node *links_at(const ecs_record *row) {
    return value_of(row, scene_components.node);
}

// An alive entity's row, NULL for a stale one.
static const ecs_record *row_of(ecs_world *world, cog_entity entity) {
    const ecs_record *row = ecs_entity_record(world, entity);
    return row && row->table ? row : nullptr;
}

// Derives the bounds of row's entity under matrix, where it has cog_bounds and its mesh is ready.
static void derive_bounds(const ecs_record *row, cog_mat4 matrix, uint64_t version) {
    cog_bounds *bounds = value_of(row, scene_components.bounds);
    const cog_mesh *mesh = value_of(row, scene_components.mesh);
    cog_box box;
    if (!bounds || !mesh || !scene_mesh_bounds(*mesh, &box)) return;
    const cog_sprite_data *sprite = value_of(row, scene_components.sprite_data);
    if (sprite) box = scene_sprite_bounds(sprite, value_of(row, scene_components.animation_state), box, call);
    box = scene_box_transform(box, matrix);
    if (!memcmp(&bounds->box, &box, sizeof box)) return;
    bounds->box = box;
    stamp(row, scene_components.bounds, version);
}

// Derives row's entity under its parent's placement, giving its own, for its children.
static placement derive(const ecs_record *row, placement parent, uint64_t version) {
    const cog_transform *t = value_of(row, scene_components.transform);
    const cog_visibility *v = value_of(row, scene_components.visibility);
    placement own = {
        .matrix = t ? cog_mat4_mul(parent.matrix, cog_mat4_trs(t->position, t->rotation, t->scale)) : parent.matrix,
        .shown = parent.shown && (!v || v->visible),
    };
    cog_world_transform *world = value_of(row, scene_components.world_transform);
    if (world && (memcmp(&world->matrix, &own.matrix, sizeof own.matrix) || world->shown != own.shown)) {
        *world = (cog_world_transform){own.matrix, own.shown};
        stamp(row, scene_components.world_transform, version);
    }
    derive_bounds(row, own.matrix, version);
    return own;
}

// The placement entity's parent hands down: the world transform of the nearest node above it carrying one, the nodes
// between moving nothing, and shown where that one and every node between are visible.
static placement placement_above(ecs_world *world, const ecs_record *row) {
    bool shown = true;
    const cog_node *links = links_at(row);
    for (cog_entity above = links ? links->parent : (cog_entity){}; above.index;) {
        const ecs_record *at = row_of(world, above);
        if (!at) break;
        const cog_world_transform *derived = value_of(at, scene_components.world_transform);
        if (derived) return (placement){derived->matrix, derived->shown && shown};
        const cog_visibility *v = value_of(at, scene_components.visibility);
        if (v && !v->visible) shown = false;
        links = links_at(at);
        above = links ? links->parent : (cog_entity){};
    }
    return (placement){cog_mat4_identity(), shown};
}

// Whether a node above the alive entity row holds was found changed in this update.
static bool found_above(const scene_derived *d, ecs_world *world, const ecs_record *row) {
    const cog_node *links = links_at(row);
    for (cog_entity above = links ? links->parent : (cog_entity){}; above.index;) {
        if (d->found[above.index] >= d->updates * 2) return true;
        const ecs_record *at = row_of(world, above);
        links = at ? links_at(at) : nullptr;
        above = links ? links->parent : (cog_entity){};
    }
    return false;
}

// Derives top's subtree, depth first, from its parent's placement.
static void derive_below(scene_derived *d, ecs_world *world, cog_entity top, placement parent, uint64_t version) {
    uint32_t depth = 0;
    d->stack[0] = parent;
    for (cog_entity at = top;;) {
        const ecs_record *row = row_of(world, at);
        placement own = derive(row, d->stack[depth], version);
        d->found[at.index] = d->updates * 2 + 1;
        const cog_node *links = links_at(row);
        if (links && links->first_child.index) {
            if (++depth == d->stack_capacity) {
                d->stack_capacity *= 2;
                d->stack = core_api->realloc(d->stack, d->stack_capacity * sizeof *d->stack);
            }
            d->stack[depth] = own;
            at = links->first_child;
            continue;
        }
        // The next sibling of at or of the nearest node above it, below top.
        while (!same(at, top)) {
            links = links_at(row_of(world, at));
            if (links->next_sibling.index) break;
            at = links->parent;
            depth--;
        }
        if (same(at, top)) return;
        at = links->next_sibling;
    }
}

void scene_derived_update(scene_derived *d, cog_command_buffer buffer) {
    ecs_world *world = ecs_world_use(d->world, call);
    if (!world) return;
    collect(d->queries[UNDERIVED], &d->add_world);
    collect(d->queries[STRAY], &d->drop_world);
    collect(d->queries[UNMESHED], &d->drop_bounds);
    collect(d->queries[UNPLACED], &d->drop_bounds);
    uint64_t changes = __atomic_load_n(&bounds_changes, __ATOMIC_RELAXED);
    d->bounded.count = 0;
    sort_meshes(d, d->queries[MESHES_CHANGED]);
    if (changes != d->bounds_changes) sort_meshes(d, d->queries[MESHES]);
    d->bounds_changes = changes;
    bool moved = record(buffer, &d->drop_world, scene_components.world_transform, false);
    moved |= record(buffer, &d->drop_bounds, scene_components.bounds, false);
    moved |= record(buffer, &d->add_world, scene_components.world_transform, true);
    moved |= record(buffer, &d->add_bounds, scene_components.bounds, true);
    if (moved) ecs_command_buffer_apply(buffer, call);

    // Rows the changes moved are stamped, so these find them.
    d->updates++;
    d->changed.count = 0;
    collect(d->queries[MOVED], &d->changed);
    collect(d->queries[LINKED], &d->changed);
    collect(d->queries[HIDDEN], &d->changed);
    if (world->next_index > d->found_capacity) {
        uint32_t capacity = d->found_capacity ? d->found_capacity : 64;
        while (capacity < world->next_index) capacity *= 2;
        d->found = core_api->realloc(d->found, capacity * sizeof *d->found);
        memset(d->found + d->found_capacity, 0, (capacity - d->found_capacity) * sizeof *d->found);
        d->found_capacity = capacity;
    }
    for (uint32_t i = 0; i < d->changed.count; i++) d->found[d->changed.items[i].index] = d->updates * 2;
    uint64_t version = ++world->version;
    for (uint32_t i = 0; i < d->changed.count; i++) {
        cog_entity entity = d->changed.items[i];
        const ecs_record *row = row_of(world, entity);
        // Found twice, by two of its components, derived by a walk already, or below a node found, whose walk derives
        // it.
        if (d->found[entity.index] != d->updates * 2 || found_above(d, world, row)) continue;
        derive_below(d, world, entity, placement_above(world, row), version);
    }
    for (uint32_t i = 0; i < d->bounded.count; i++) {
        // A walk derived its bounds already.
        if (d->found[d->bounded.items[i].index] == d->updates * 2 + 1) continue;
        const ecs_record *row = row_of(world, d->bounded.items[i]);
        const cog_world_transform *derived = row ? value_of(row, scene_components.world_transform) : nullptr;
        if (derived) derive_bounds(row, derived->matrix, version);
    }
}

cog_mat4 cog_entity_world_transform(cog_world world_handle, cog_entity entity) {
    ecs_world *world = ecs_world_use(world_handle, __func__);
    cog_mat4 matrix = cog_mat4_identity();
    for (const ecs_record *row = world ? row_of(world, entity) : nullptr; row;) {
        const cog_transform *t = value_of(row, scene_components.transform);
        if (t) matrix = cog_mat4_mul(cog_mat4_trs(t->position, t->rotation, t->scale), matrix);
        const cog_node *links = links_at(row);
        row = links && links->parent.index ? row_of(world, links->parent) : nullptr;
    }
    return matrix;
}
