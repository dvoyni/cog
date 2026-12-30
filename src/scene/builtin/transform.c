// World transforms, shown and bounds (api.md, scene; architecture.md, Scene, Transforms and visibility): derived by
// each scene update below what changed, and one entity's world transform composed on request.
//
// Each entity carrying cog_transform has cog_world_transform, and each of those whose mesh is ready, or that has no
// mesh and a cog_local_bounds, cog_bounds. An update gives a new entity these and its cog_scene_entity (entity.c) in
// one command, so its row moves once, and before the tree is settled, so the settle sees that move in this update and
// not in the next. Once the tree is settled it gives cog_bounds where a mesh got ready since, and takes both from the
// entities that no longer qualify. Each goes through scene's buffer, applied at once; the rows moved are stamped, so
// the walk below finds them. It then takes the entities in the chunks whose cog_transform, cog_node or cog_visibility
// were stamped since its last walk, through three CHANGED queries, and derives each, those above it first: a world
// transform is its parent's times its own local transform, shown is its parent's shown and its own visibility, and
// bounds are its cog_local_bounds, else its mesh's, placed as its cog_sprite_data places them, under its world
// transform. Entities outside the tree have their local transform. A node without cog_transform moves nothing below it,
// its visibility still counting; an entity without cog_visibility is visible.
//
// It goes on below an entity, depth first, only where what the entity hands down to its children, its world transform
// and shown, changed: a node is found too for a child or a sibling that came or went, or for another row of its chunk,
// and may have a whole level below it. A node without cog_transform has no world transform to compare, so the parent
// and the visibility it was last derived with are kept for it.
//
// A game of many entities moves most of them each frame outside the tree, where each is derived from its own row alone:
// a chunk of those whose cog_transform was stamped is walked column by column, with no walk of a tree and no record of
// what was derived, and many such chunks on several threads at once (scene_split_chunks).
//
// A mesh's bounds change outside any update, as its versions are drawn or it goes, and so do the frames of a flipbook a
// sprite plays, which bound it: those count bounds_changes, and an update seeing the count moved derives every
// entity's bounds again. Otherwise only the bounds of entities whose mesh, cog_local_bounds, animation or sprite data
// chunk was stamped, and those below a change, are derived again, so an update of a still world derives nothing. They
// are derived last, by their chunks as those moved are, leaving out what the walks before derived with its world
// transform, so an entity that moves and changes its sprite in one update has its bounds derived once.
//
// The update writes the derived columns through their chunks and stamps them where a value changed, so an entity
// derived again as it was, such as one sharing a chunk with one that moved, uploads nothing; never cog_transform,
// cog_node or cog_visibility, so its own writes are no change it sees.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static const char call[] = "scene_api->update";

static uint64_t bounds_changes; // atomically

void scene_bounds_changed(void) {
    __atomic_fetch_add(&bounds_changes, 1, __ATOMIC_RELAXED);
}

// The queries a scene keeps: what lacks or keeps a derived component wrongly, what changed, and the meshes.
typedef enum query_kind {
    UNDERIVED,      // cog_transform without cog_world_transform, cog_mesh optional
    NEWLY_MESHED,   // cog_transform, cog_mesh and cog_world_transform without cog_scene_entity
    STRAY,          // cog_world_transform without cog_transform
    BOXED,          // cog_transform, cog_local_bounds and cog_world_transform without a mesh or cog_bounds
    UNMESHED,       // cog_bounds without a mesh or cog_local_bounds
    UNPLACED,       // cog_bounds without cog_transform
    MOVED,          // cog_transform changed
    LINKED,         // cog_node changed
    HIDDEN,         // cog_visibility changed
    MESHES_CHANGED, // cog_mesh changed, with cog_transform, cog_bounds optional
    MESHES,         // every mesh with cog_transform, cog_bounds optional
    FITTED_CHANGED, // cog_bounds whose mesh, cog_local_bounds, animation or sprite's data changed
    FITTED,         // every cog_bounds
    QUERY_COUNT,
} query_kind;

// The terms of UNDERIVED and NEWLY_MESHED that are a row's mesh, and its cog_local_bounds, which UNDERIVED alone has.
constexpr uint32_t mesh_term = 1;
constexpr uint32_t box_term = 2;

// The term of the mesh queries telling whether a row has cog_bounds.
constexpr uint32_t bounds_term = 2;

// The terms of MOVED, which its chunks give columns in: what an entity outside the tree is derived from and into.
enum {
    MOVED_TRANSFORM,
    MOVED_WORLD,
    MOVED_BOUNDS,
    MOVED_NODE,
    MOVED_VISIBILITY,
    MOVED_MESH,
    MOVED_SPRITE,
    MOVED_ANIMATION,
    MOVED_LOCAL_BOUNDS,
    MOVED_TERM_COUNT,
};

// The terms of FITTED_CHANGED and FITTED: what an entity's bounds are derived from and into.
enum {
    FITTED_BOUNDS,
    FITTED_MESH,
    FITTED_WORLD,
    FITTED_NODE,
    FITTED_SPRITE,
    FITTED_ANIMATION,
    FITTED_LOCAL_BOUNDS,
};

typedef struct entities {
    cog_entity *items;
    uint32_t count, capacity;
} entities;

// What scene adds to an entity, each with those before it.
typedef enum gain {
    GAIN_WORLD,  // cog_world_transform: it has no mesh and no cog_local_bounds
    GAIN_ROW,    // cog_scene_entity too: its mesh is not ready
    GAIN_BOUNDS, // cog_bounds too
    GAIN_COUNT,
} gain;
static_assert(GAIN_COUNT == SCENE_GAIN_COUNT);

// What a subtree's walk hands down from a node to its children.
typedef struct placement {
    cog_mat4 matrix;
    bool shown;
    bool changed; // since the last update that derived the node
} placement;

// What an entity without cog_world_transform was last derived with: its parent and its own visibility, or nothing.
typedef struct derived_inputs {
    cog_entity parent;
    enum { INPUTS_NONE, INPUTS_VISIBLE, INPUTS_HIDDEN } visibility;
} derived_inputs;

struct scene_derived {
    cog_world world;
    cog_query queries[QUERY_COUNT];
    uint64_t bounds_changes; // the count its last update saw
    uint64_t updates;
    uint64_t walked; // the world's version at the end of its last update
    // By entity index: twice the update that found it in a changed chunk, plus 1 once that one derived it.
    uint64_t *found;
    derived_inputs *last_inputs; // by entity index too, apart, since only entities without cog_world_transform need it
    uint32_t found_capacity;
    entities gaining[GAIN_COUNT];
    entities changed, found_path, drop_world, add_bounds, drop_bounds;
    placement *stack; // a walk's placements, by depth
    uint32_t stack_capacity;
};

scene_derived *scene_derived_make(cog_world world) {
    const cog_term terms[QUERY_COUNT][MOVED_TERM_COUNT] = {
        [UNDERIVED] = {{scene_components.transform, COG_TERM_READONLY},
                       [mesh_term] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                       [box_term] = {scene_components.local_bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                       {scene_components.world_transform, COG_TERM_WITHOUT}},
        [NEWLY_MESHED] = {{scene_components.transform, COG_TERM_READONLY},
                          [mesh_term] = {scene_components.mesh, COG_TERM_READONLY},
                          {scene_components.world_transform, COG_TERM_READONLY},
                          {scene_components.entity, COG_TERM_WITHOUT}},
        [STRAY] = {{scene_components.world_transform, COG_TERM_READONLY},
                   {scene_components.transform, COG_TERM_WITHOUT}},
        [BOXED] = {{scene_components.transform, COG_TERM_READONLY},
                   {scene_components.local_bounds, COG_TERM_READONLY},
                   {scene_components.world_transform, COG_TERM_READONLY},
                   {scene_components.mesh, COG_TERM_WITHOUT},
                   {scene_components.bounds, COG_TERM_WITHOUT}},
        [UNMESHED] = {{scene_components.bounds, COG_TERM_READONLY},
                      {scene_components.mesh, COG_TERM_WITHOUT},
                      {scene_components.local_bounds, COG_TERM_WITHOUT}},
        [UNPLACED] = {{scene_components.bounds, COG_TERM_READONLY}, {scene_components.transform, COG_TERM_WITHOUT}},
        [MOVED] = {[MOVED_TRANSFORM] = {scene_components.transform, COG_TERM_READONLY | COG_TERM_CHANGED},
                   [MOVED_WORLD] = {scene_components.world_transform, COG_TERM_READONLY},
                   [MOVED_BOUNDS] = {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_NODE] = {scene_components.node, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_VISIBILITY] = {scene_components.visibility, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_MESH] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_SPRITE] = {scene_components.sprite_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_ANIMATION] = {scene_components.animation_state, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                   [MOVED_LOCAL_BOUNDS] = {scene_components.local_bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
        [LINKED] = {{scene_components.node, COG_TERM_READONLY | COG_TERM_CHANGED}},
        [HIDDEN] = {{scene_components.visibility, COG_TERM_READONLY | COG_TERM_CHANGED}},
        [MESHES_CHANGED] = {{scene_components.mesh, COG_TERM_READONLY | COG_TERM_CHANGED},
                            {scene_components.transform, COG_TERM_READONLY},
                            {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
        [MESHES] = {{scene_components.mesh, COG_TERM_READONLY},
                    {scene_components.transform, COG_TERM_READONLY},
                    {scene_components.bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
        [FITTED_CHANGED] = {[FITTED_BOUNDS] = {scene_components.bounds, COG_TERM_READONLY},
                            [FITTED_MESH] = {scene_components.mesh,
                                             COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED},
                            [FITTED_WORLD] = {scene_components.world_transform, COG_TERM_READONLY},
                            [FITTED_NODE] = {scene_components.node, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                            [FITTED_SPRITE] = {scene_components.sprite_data,
                                               COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED},
                            [FITTED_ANIMATION] = {scene_components.animation_state,
                                                  COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED},
                            [FITTED_LOCAL_BOUNDS] = {scene_components.local_bounds,
                                                     COG_TERM_READONLY | COG_TERM_OPTIONAL | COG_TERM_CHANGED}},
        [FITTED] = {[FITTED_BOUNDS] = {scene_components.bounds, COG_TERM_READONLY},
                    [FITTED_MESH] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                    [FITTED_WORLD] = {scene_components.world_transform, COG_TERM_READONLY},
                    [FITTED_NODE] = {scene_components.node, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                    [FITTED_SPRITE] = {scene_components.sprite_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                    [FITTED_ANIMATION] = {scene_components.animation_state, COG_TERM_READONLY | COG_TERM_OPTIONAL},
                    [FITTED_LOCAL_BOUNDS] = {scene_components.local_bounds, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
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
    entities *lists[] = {&d->gaining[GAIN_WORLD], &d->gaining[GAIN_ROW], &d->gaining[GAIN_BOUNDS],
                         &d->changed, &d->found_path, &d->drop_world, &d->add_bounds, &d->drop_bounds};
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) core_api->free(lists[i]->items);
    core_api->free(d->found);
    core_api->free(d->last_inputs);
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

// Chunk's entities, into list.
static void collect_chunk(const cog_chunk *chunk, entities *list) {
    for (uint32_t row = 0; row < chunk->count; row++) push(list, cog_chunk_ids(chunk)[row]);
}

// Every entity query hands out, into list.
static void collect(cog_query query, entities *list) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) collect_chunk(&chunks[i], list);
}

// A mesh's bounds as last looked up, kept for the neighbours sharing it: zeroed, mesh 0's, which has none.
typedef struct mesh_bounds {
    cog_mesh mesh;
    bool ready;
    cog_box box;
} mesh_bounds;

// Makes kept mesh's: whether mesh is ready.
static inline bool look_up(mesh_bounds *kept, cog_mesh mesh) {
    if (kept->mesh.id != mesh.id) {
        kept->mesh = mesh;
        kept->ready = scene_mesh_bounds(mesh, &kept->box);
    }
    return kept->ready;
}

// Sorts the entities query, UNDERIVED or NEWLY_MESHED, hands out by what each gains.
static void sort_gaining(scene_derived *d, cog_query query) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    mesh_bounds kept = {};
    for (uint32_t i = 0; i < count; i++) {
        const cog_mesh *meshes = cog_chunk_column(&chunks[i], mesh_term);
        if (!meshes) {
            collect_chunk(&chunks[i],
                          &d->gaining[cog_chunk_column(&chunks[i], box_term) ? GAIN_BOUNDS : GAIN_WORLD]);
            continue;
        }
        for (uint32_t row = 0; row < chunks[i].count; row++)
            push(&d->gaining[look_up(&kept, meshes[row]) ? GAIN_BOUNDS : GAIN_ROW], cog_chunk_ids(&chunks[i])[row]);
    }
}

void scene_derived_give(scene_derived *d, cog_command_buffer buffer) {
    if (!ecs_api->world_head(d->world, call)) return;
    sort_gaining(d, d->queries[UNDERIVED]);
    sort_gaining(d, d->queries[NEWLY_MESHED]);
    collect(d->queries[BOXED], &d->gaining[GAIN_BOUNDS]);
    cog_component added[GAIN_COUNT];
    scene_list_gained_components(added);
    bool any = false;
    for (gain last = 0; last < GAIN_COUNT; last++) {
        entities *list = &d->gaining[last];
        if (!list->count) continue;
        ecs_api->command_buffer_add_components(buffer, list->items, list->count, added, nullptr, last + 1);
        list->count = 0;
        any = true;
    }
    if (any) ecs_api->command_buffer_apply(buffer, call);
}

// Sorts the rows of one of the mesh queries' chunks: those whose mesh is ready gain cog_bounds where they lack it, and
// the others lose it.
static void sort_meshes(scene_derived *d, cog_query query) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    mesh_bounds kept = {};
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_mesh *meshes = cog_chunk_column(chunk, 0);
        bool bounded = chunk->offsets[1 + bounds_term] != COG_NO_COLUMN;
        for (uint32_t row = 0; row < chunk->count; row++)
            if (look_up(&kept, meshes[row]) != bounded)
                push(bounded ? &d->drop_bounds : &d->add_bounds, cog_chunk_ids(chunk)[row]);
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

// The links of the entity row holds, NULL for one outside the tree.
static const cog_node *links_at(const cog_record *row) {
    return cog_record_value(row, scene_components.node);
}

// An alive entity's row, NULL for a stale one.
static const cog_record *row_of(const cog_world_head *world, cog_entity entity) {
    const cog_record *row = cog_world_record(world, entity);
    return row && row->table ? row : nullptr;
}

// Derives bounds from local, or else mesh, looked up through kept, placed for sprite and playing, each NULL for none,
// under matrix: true where they changed, false too while mesh is not ready, and with neither local nor mesh.
static inline bool fit_bounds(cog_bounds *bounds, const cog_local_bounds *local, const cog_mesh *mesh,
                              const cog_sprite_data *sprite, const cog_animation_state *playing,
                              const cog_mat4 *matrix, mesh_bounds *kept) {
    if (mesh ? !look_up(kept, *mesh) : !local) return false;
    cog_box box = scene_box_transform(scene_get_own_box(local, sprite, playing, kept->box, call), *matrix);
    if (!memcmp(&bounds->box, &box, sizeof box)) return false;
    bounds->box = box;
    return true;
}

// Derives the bounds of row's entity under matrix, where it has cog_bounds and no mesh that is not ready.
static void derive_bounds(const cog_record *row, const cog_mat4 *matrix, uint64_t version, mesh_bounds *kept) {
    cog_bounds *bounds = cog_record_value(row, scene_components.bounds);
    const cog_mesh *mesh = cog_record_value(row, scene_components.mesh);
    if (!bounds) return;
    if (fit_bounds(bounds, cog_record_value(row, scene_components.local_bounds), mesh,
                   cog_record_value(row, scene_components.sprite_data),
                   cog_record_value(row, scene_components.animation_state), matrix, kept))
        cog_record_stamp(row, scene_components.bounds, version);
}

// Keeps in inputs what an entity without cog_world_transform is derived with: whether that differs from the last time.
static bool keep_inputs(derived_inputs *inputs, const cog_node *links, bool visible) {
    const derived_inputs now = {links ? links->parent : (cog_entity){}, visible ? INPUTS_VISIBLE : INPUTS_HIDDEN};
    if (inputs->visibility == now.visibility && cog_entity_equal(inputs->parent, now.parent)) return false;
    *inputs = now;
    return true;
}

// Derives row's entity under its parent's placement, giving its own, for its children, and keeping in inputs what it is
// derived with where it has no cog_world_transform.
static placement derive(const cog_record *row, derived_inputs *inputs, placement parent, uint64_t version,
                        mesh_bounds *kept) {
    const cog_transform *t = cog_record_value(row, scene_components.transform);
    const cog_visibility *v = cog_record_value(row, scene_components.visibility);
    bool visible = !v || v->visible;
    bool shown = parent.shown && visible;
    cog_mat4 matrix = t ? cog_mat4_mul(parent.matrix, cog_mat4_trs(t->position, t->rotation, t->scale)) : parent.matrix;
    cog_world_transform *world = cog_record_value(row, scene_components.world_transform);
    bool changed;
    if (world) {
        changed = memcmp(&world->matrix, &matrix, sizeof matrix) || world->shown != shown;
        if (changed) {
            *world = (cog_world_transform){matrix, shown};
            cog_record_stamp(row, scene_components.world_transform, version);
        }
    } else {
        // A cog_transform alone, its row with no room for the other, has nothing to compare.
        changed = keep_inputs(inputs, links_at(row), visible) || parent.changed || t;
    }
    derive_bounds(row, &matrix, version, kept);
    return (placement){matrix, shown, changed};
}

// Derives the entities of a chunk of MOVED outside the tree, whose place is their own and which place none, column by
// column: what derive does for each. Each of world transforms and bounds is stamped where any changed.
static void derive_outside_tree(const cog_world_head *head, const cog_chunk *chunk, uint64_t version,
                                mesh_bounds *kept) {
    const cog_transform *transforms = cog_chunk_column(chunk, MOVED_TRANSFORM);
    // Read-only to the query, so its own writes stamp nothing but the stamps below.
    cog_world_transform *worlds = cog_chunk_column(chunk, MOVED_WORLD);
    cog_bounds *bounds = cog_chunk_column(chunk, MOVED_BOUNDS);
    const cog_visibility *visibilities = cog_chunk_column(chunk, MOVED_VISIBILITY);
    const cog_mesh *meshes = cog_chunk_column(chunk, MOVED_MESH);
    const cog_sprite_data *sprites = cog_chunk_column(chunk, MOVED_SPRITE);
    const cog_animation_state *playing = cog_chunk_column(chunk, MOVED_ANIMATION);
    const cog_local_bounds *locals = cog_chunk_column(chunk, MOVED_LOCAL_BOUNDS);
    bool moved = false, resized = false;
    for (uint32_t row = 0; row < chunk->count; row++) {
        const cog_transform *t = &transforms[row];
        cog_world_transform own = {.matrix = cog_mat4_trs(t->position, t->rotation, t->scale),
                                   .shown = !visibilities || visibilities[row].visible};
        if (memcmp(&worlds[row].matrix, &own.matrix, sizeof own.matrix) || worlds[row].shown != own.shown) {
            worlds[row] = own;
            moved = true;
        }
        if (bounds)
            resized |= fit_bounds(&bounds[row], locals ? &locals[row] : nullptr, meshes ? &meshes[row] : nullptr,
                                  sprites ? &sprites[row] : nullptr, playing ? &playing[row] : nullptr, &own.matrix,
                                  kept);
    }
    const cog_table *table = cog_world_record(head, cog_chunk_ids(chunk)[0])->table;
    if (moved) cog_chunk_stamp(table, chunk->base, scene_components.world_transform, version);
    if (resized) cog_chunk_stamp(table, chunk->base, scene_components.bounds, version);
}

// The chunks of MOVED being derived, and the version they are stamped at.
typedef struct outside_tree {
    const cog_world_head *head;
    const cog_chunk *chunks;
    uint64_t version;
} outside_tree;

// Those from first to end, each chunk written and stamped by the one thread that takes it.
static void derive_chunks_outside_tree(void *payload, uint32_t first, uint32_t end) {
    const outside_tree *o = payload;
    mesh_bounds kept = {};
    for (uint32_t i = first; i < end; i++)
        if (!cog_chunk_column(&o->chunks[i], MOVED_NODE))
            derive_outside_tree(o->head, &o->chunks[i], o->version, &kept);
}

// The chunks of FITTED_CHANGED or FITTED being derived, and the version they are stamped at.
typedef struct fitted {
    const scene_derived *d;
    const cog_world_head *head;
    const cog_chunk *chunks;
    uint64_t version;
} fitted;

// Derives the bounds of chunk's entities, but for those this update derived with their world transforms: a chunk
// outside the tree whose cog_transform was stamped since the last update, and in one of nodes those derived one by one.
static void fit_chunk(const fitted *f, const cog_chunk *chunk, mesh_bounds *kept) {
    const scene_derived *d = f->d;
    const cog_entity *ids = cog_chunk_ids(chunk);
    const cog_table *table = cog_world_record(f->head, ids[0])->table;
    bool in_tree = cog_chunk_column(chunk, FITTED_NODE);
    if (!in_tree && cog_chunk_version(table, chunk->base, scene_components.transform) > d->walked) return;
    cog_bounds *bounds = cog_chunk_column(chunk, FITTED_BOUNDS);
    const cog_mesh *meshes = cog_chunk_column(chunk, FITTED_MESH);
    const cog_world_transform *worlds = cog_chunk_column(chunk, FITTED_WORLD);
    const cog_sprite_data *sprites = cog_chunk_column(chunk, FITTED_SPRITE);
    const cog_animation_state *playing = cog_chunk_column(chunk, FITTED_ANIMATION);
    const cog_local_bounds *locals = cog_chunk_column(chunk, FITTED_LOCAL_BOUNDS);
    bool resized = false;
    for (uint32_t row = 0; row < chunk->count; row++) {
        if (in_tree && d->found[ids[row].index] == d->updates * 2 + 1) continue;
        resized |= fit_bounds(&bounds[row], locals ? &locals[row] : nullptr, meshes ? &meshes[row] : nullptr,
                              sprites ? &sprites[row] : nullptr, playing ? &playing[row] : nullptr,
                              &worlds[row].matrix, kept);
    }
    if (resized) cog_chunk_stamp(table, chunk->base, scene_components.bounds, f->version);
}

// Those from first to end, each chunk written and stamped by the one thread that takes it.
static void fit_chunks(void *payload, uint32_t first, uint32_t end) {
    const fitted *f = payload;
    mesh_bounds kept = {};
    for (uint32_t i = first; i < end; i++) fit_chunk(f, &f->chunks[i], &kept);
}

// The placement the parent of row's entity hands down, all above it derived by now, so not changed: the world transform
// of the nearest node above it carrying one, the nodes between moving nothing, and shown where that one and every node
// between are visible.
static placement placement_above(const cog_world_head *world, const cog_record *row) {
    bool shown = true;
    const cog_node *links = links_at(row);
    for (cog_entity above = links ? links->parent : (cog_entity){}; above.index;) {
        const cog_record *at = row_of(world, above);
        if (!at) break;
        const cog_world_transform *derived = cog_record_value(at, scene_components.world_transform);
        if (derived) return (placement){.matrix = derived->matrix, .shown = derived->shown && shown};
        const cog_visibility *v = cog_record_value(at, scene_components.visibility);
        if (v && !v->visible) shown = false;
        links = links_at(at);
        above = links ? links->parent : (cog_entity){};
    }
    return (placement){.matrix = cog_mat4_identity(), .shown = shown};
}

// Derives top under its parent's placement, and depth first all below it that its change reaches.
static void derive_below(scene_derived *d, const cog_world_head *world, cog_entity top, placement parent,
                         uint64_t version, mesh_bounds *kept) {
    uint32_t depth = 0;
    d->stack[0] = parent;
    for (cog_entity at = top;;) {
        const cog_record *row = row_of(world, at);
        placement own = derive(row, &d->last_inputs[at.index], d->stack[depth], version, kept);
        d->found[at.index] = d->updates * 2 + 1;
        const cog_node *links = links_at(row);
        if (own.changed && links && links->first_child.index) {
            if (++depth == d->stack_capacity) {
                d->stack_capacity *= 2;
                d->stack = core_api->realloc(d->stack, d->stack_capacity * sizeof *d->stack);
            }
            d->stack[depth] = own;
            at = links->first_child;
            continue;
        }
        // The next sibling of at or of the nearest node above it, below top.
        while (!cog_entity_equal(at, top)) {
            links = links_at(row_of(world, at));
            if (links->next_sibling.index) break;
            at = links->parent;
            depth--;
        }
        if (cog_entity_equal(at, top)) return;
        at = links->next_sibling;
    }
}

// Derives entity, found changed in this update, after each node above it found too, from the top down, so that each is
// derived once, under what those above it hand down now, whether or not a walk from one of them reaches it. The climb
// ends at a node this update derived, since all found above that one are derived.
static void derive_found(scene_derived *d, const cog_world_head *world, cog_entity entity, uint64_t version,
                         mesh_bounds *kept) {
    const uint64_t found = d->updates * 2;
    for (cog_entity at = entity; at.index && d->found[at.index] <= found;) {
        const cog_record *row = row_of(world, at);
        if (!row) break;
        if (d->found[at.index] == found) push(&d->found_path, at);
        const cog_node *links = links_at(row);
        at = links ? links->parent : (cog_entity){};
    }
    while (d->found_path.count) {
        cog_entity at = d->found_path.items[--d->found_path.count];
        if (d->found[at.index] != found) continue; // derived by the walk from one above it
        derive_below(d, world, at, placement_above(world, row_of(world, at)), version, kept);
    }
}

void scene_derived_update(scene_derived *d, cog_command_buffer buffer) {
    const cog_world_head *world = ecs_api->world_head(d->world, call);
    if (!world) return;
    if (world->next_index > d->found_capacity) {
        uint32_t before = d->found_capacity, capacity = before ? before : 64;
        while (capacity < world->next_index) capacity *= 2;
        d->found = core_api->realloc(d->found, capacity * sizeof *d->found);
        memset(d->found + before, 0, (capacity - before) * sizeof *d->found);
        d->last_inputs = core_api->realloc(d->last_inputs, capacity * sizeof *d->last_inputs);
        memset(d->last_inputs + before, 0, (capacity - before) * sizeof *d->last_inputs);
        d->found_capacity = capacity;
    }
    collect(d->queries[STRAY], &d->drop_world);
    // What it was derived with before it had cog_world_transform tells nothing now.
    for (uint32_t i = 0; i < d->drop_world.count; i++)
        d->last_inputs[d->drop_world.items[i].index].visibility = INPUTS_NONE;
    collect(d->queries[UNMESHED], &d->drop_bounds);
    collect(d->queries[UNPLACED], &d->drop_bounds);
    uint64_t changes = __atomic_load_n(&bounds_changes, __ATOMIC_RELAXED);
    bool all = changes != d->bounds_changes;
    sort_meshes(d, d->queries[MESHES_CHANGED]);
    if (all) sort_meshes(d, d->queries[MESHES]);
    d->bounds_changes = changes;
    bool moved = record(buffer, &d->drop_world, scene_components.world_transform, false);
    moved |= record(buffer, &d->drop_bounds, scene_components.bounds, false);
    moved |= record(buffer, &d->add_bounds, scene_components.bounds, true);
    if (moved) ecs_api->command_buffer_apply(buffer, call);

    // Rows the changes moved are stamped, so these find them.
    d->updates++;
    d->changed.count = 0;
    uint32_t moved_count;
    const cog_chunk *moved_chunks = ecs_api->query_chunks(d->queries[MOVED], &moved_count);
    for (uint32_t i = 0; i < moved_count; i++)
        if (cog_chunk_column(&moved_chunks[i], MOVED_NODE)) collect_chunk(&moved_chunks[i], &d->changed);
    collect(d->queries[LINKED], &d->changed);
    collect(d->queries[HIDDEN], &d->changed);
    for (uint32_t i = 0; i < d->changed.count; i++) d->found[d->changed.items[i].index] = d->updates * 2;
    uint64_t version = ecs_api->world_take_version(d->world);
    scene_split_chunks(moved_count, derive_chunks_outside_tree, &(outside_tree){world, moved_chunks, version});
    mesh_bounds kept = {};
    for (uint32_t i = 0; i < d->changed.count; i++) derive_found(d, world, d->changed.items[i], version, &kept);
    uint32_t fitted_count;
    const cog_chunk *fitted_chunks = ecs_api->query_chunks(d->queries[FITTED_CHANGED], &fitted_count);
    if (all) fitted_chunks = ecs_api->query_chunks(d->queries[FITTED], &fitted_count);
    scene_split_chunks(fitted_count, fit_chunks, &(fitted){d, world, fitted_chunks, version});
    d->walked = cog_world_version(world);
}

cog_mat4 scene_entity_world_transform(cog_world world_handle, cog_entity entity) {
    const cog_world_head *world = ecs_api->world_head(world_handle, "scene_api->entity_world_transform");
    cog_mat4 matrix = cog_mat4_identity();
    for (const cog_record *row = world ? row_of(world, entity) : nullptr; row;) {
        const cog_transform *t = cog_record_value(row, scene_components.transform);
        if (t) matrix = cog_mat4_mul(cog_mat4_trs(t->position, t->rotation, t->scale), matrix);
        const cog_node *links = links_at(row);
        row = links && links->parent.index ? row_of(world, links->parent) : nullptr;
    }
    return matrix;
}
