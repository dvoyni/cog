// Scenes over worlds, and the legacy node API over them (api.md, scene; architecture.md, Scene and Errors).
//
// A scene is an object over a world, one per world, kept in the world so that destroying the world destroys it. Each
// node is an entity of its world carrying cog_node, cog_transform and cog_visibility, under the scene's root, a root of
// the world's tree; its attachments are scene's components, and a node handle is its entity, its index in bits 0 to 31
// and its generation in bits 32 to 63, so no handle is 0. The node calls write components through the scene's own
// command buffer and apply it at once, then settle the tree where nodes came or went, so every call after sees what
// they did. Generations come from one counter for the process, in the order ids are reserved, so they order nodes by
// creation, which a reparented node's place among its siblings follows.
//
// What a node keeps beyond its components, and each attachment kind's table, are the scene's own, by entity index: its
// user data and material instance data, its records, and which kinds it carries. Its world transform is composed on
// request, as cog_entity_world_transform's; the update derives cog_world_transform (transform.c).
//
// Node and scene calls are not thread-safe: the game calls them from its update, or from main() before cog_run, and
// render reads them, never at once. So nothing here locks, and a call from a background job's item does nothing.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// The terms of the queries cameras, lights and picking keep.
static const struct {
    cog_term terms[3];
    uint32_t count;
} query_terms[COG_SCENE_QUERY_COUNT] = {
    [COG_SCENE_QUERY_CAMERAS] = {{{COG_CAMERA, COG_TERM_READONLY}}, 1},
    [COG_SCENE_QUERY_LIGHTS] = {{{COG_LIGHT, COG_TERM_READONLY}, {COG_WORLD_TRANSFORM, COG_TERM_READONLY}}, 2},
    [COG_SCENE_QUERY_PICKS] = {{{COG_BOUNDS, COG_TERM_READONLY},
                                {COG_WORLD_TRANSFORM, COG_TERM_READONLY},
                                {COG_VISIBILITY, COG_TERM_READONLY | COG_TERM_OPTIONAL}},
                               3},
};

// Each kind's record, beside the component that holds what the game gave, if any.
static const size_t record_sizes[COG_SCENE_KIND_COUNT] = {
    [COG_SCENE_MESH] = sizeof(cog_scene_node_mesh),
};

static const cog_component kind_components[COG_SCENE_KIND_COUNT] = {
    [COG_SCENE_MESH] = COG_MESH,
};

// What a kind's record holds beyond itself, let go as the record goes, or its scene: a text node's text.
static void (*const record_releases[COG_SCENE_KIND_COUNT])(void *record) = {
    [COG_SCENE_MESH] = cog_scene_text_release,
};

// A node's own: its entity's generation, 0 at an index holding no node of the scene.
typedef struct node {
    uint32_t generation;
    uint64_t user_data;
    uint32_t kinds;                         // a bit per cog_scene_kind it carries
    uint32_t records[COG_SCENE_KIND_COUNT]; // its record's index in each kind's table it carries
    // Its material instance data as written so far, from offset 0; what was never written reads zero.
    unsigned char *instance;
    uint32_t instance_size;
} node;

typedef struct scene {
    cog_scene handle;
    cog_world world;
    ecs_world *ecs; // the world's, live while the scene is
    cog_command_buffer buffer;
    cog_entity root;
    node *nodes; // by entity index
    uint32_t node_capacity;
    cog_scene_table tables[COG_SCENE_KIND_COUNT];
    cog_scene_derived *derived;
    cog_scene_sprites *sprites;
    cog_scene_texts *texts;
    cog_scene_sounds *sounds;
    cog_query queries[COG_SCENE_QUERY_COUNT];
    cog_scene_render *render;
    cog_scene_debug debug;
} scene;

static cog_handles scenes = {.name = "scene"};

// The live scenes in the order they were created, which the default render draws them in.
static struct {
    scene **scenes;
    uint32_t count, capacity;
} created;

// For core's stale-handle message only.
static const cog_handles nodes_named = {.name = "node"};

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// False, failing call, on a background job's item.
static bool usable(const char *call) {
    if (!cog_job_in_background_item()) return true;
    cog_fail_at_call(call, "scene and node calls do nothing in a background job");
    return false;
}

// s's node at entity, NULL where it holds none there.
static node *node_of(const scene *s, cog_entity entity) {
    if (entity.index >= s->node_capacity || !entity.generation) return nullptr;
    node *n = &s->nodes[entity.index];
    return n->generation == entity.generation ? n : nullptr;
}

// The scene holding the node id names, alive, with the node in *found; NULL, silently, for none.
static scene *holder(cog_legacy_node id, node **found) {
    cog_entity entity = cog_scene_node_entity(id);
    for (uint32_t i = 0; i < created.count; i++) {
        scene *s = created.scenes[i];
        node *n = node_of(s, entity);
        if (!n) continue;
        // A node destroyed by a buffer of the game's is gone.
        ecs_record *record = ecs_entity_record(s->ecs, entity);
        if (!record || !record->table) return nullptr;
        *found = n;
        return s;
    }
    return nullptr;
}

// The scene holding the node id names, with the node in *found, or NULL: silently for 0, failing call otherwise.
static scene *find(cog_legacy_node id, const char *call, node **found) {
    if (!id.id || !usable(call)) return nullptr;
    scene *s = holder(id, found);
    if (!s) cog_handle_fail_stale(&nodes_named, id.id, call);
    return s;
}

// The scene id names, or NULL: silently for 0, failing call otherwise.
static scene *find_scene(cog_scene id, const char *call) {
    if (!id.id || !usable(call)) return nullptr;
    return cog_handle_get(&scenes, id.id, call, nullptr);
}

// An alive entity's component of s's world, NULL where it lacks it, or it is a tag.
static void *component_of(const scene *s, cog_entity entity, cog_component component) {
    ecs_record *record = ecs_entity_record(s->ecs, entity);
    if (!record || !record->table) return nullptr;
    char *column = ecs_chunk_column(record->table, record->chunk, component);
    return column ? column + (size_t)record->row * ecs_component_size(component) : nullptr;
}

static const cog_node *links_of(const scene *s, cog_entity entity) {
    return component_of(s, entity, COG_NODE);
}

// Applies what s's buffer holds, at once.
static void apply(scene *s) {
    ecs_command_buffer_apply(s->buffer, "cog_scene_update");
}

// Sets entity's component to value, adding it where it lacks it, or removes it for a NULL value, at once.
static void put(scene *s, cog_entity entity, cog_component component, const void *value) {
    if (value) cog_command_buffer_set_or_add(s->buffer, &entity, 1, component, value);
    else cog_command_buffer_remove(s->buffer, &entity, 1, component);
    apply(s);
}

// A new node of s under parent, {0} for a root, last among its children.
static cog_entity new_node(scene *s, cog_entity parent) {
    static const cog_component components[] = {COG_NODE, COG_TRANSFORM, COG_VISIBILITY};
    cog_node links = {.parent = parent};
    cog_transform transform = {.rotation = cog_quat_identity(), .scale = {1, 1, 1}};
    cog_visibility visibility = {.visible = true, .layers = 1};
    const void *values[] = {&links, &transform, &visibility};
    cog_entity entity;
    cog_command_buffer_create_entities(s->buffer, 1, components, values, 3, &entity);
    apply(s);
    ecs_tree_settle(s->ecs);
    if (entity.index >= s->node_capacity) {
        uint32_t capacity = s->node_capacity ? s->node_capacity : 64;
        while (capacity <= entity.index) capacity *= 2;
        s->nodes = cog_realloc(s->nodes, capacity * sizeof *s->nodes);
        memset(s->nodes + s->node_capacity, 0, (capacity - s->node_capacity) * sizeof *s->nodes);
        s->node_capacity = capacity;
    }
    s->nodes[entity.index] = (node){.generation = entity.generation};
    return entity;
}

static void *record_at(cog_scene_table *table, cog_scene_kind kind, uint32_t index) {
    return table->records + (size_t)index * record_sizes[kind];
}

// n's record of kind in s, or NULL if it has none, or the kind has no record.
static void *record_of(scene *s, node *n, cog_scene_kind kind) {
    return n->kinds & 1u << kind && record_sizes[kind] ? record_at(&s->tables[kind], kind, n->records[kind]) : nullptr;
}

// Removes n's record of kind, if it has one, moving the table's last record into its place; its component stays.
static void detach(scene *s, node *n, cog_scene_kind kind) {
    if (!(n->kinds & 1u << kind)) return;
    n->kinds &= ~(1u << kind);
    cog_scene_table *table = &s->tables[kind];
    uint32_t index = n->records[kind], last = --table->count;
    if (record_releases[kind]) record_releases[kind](record_at(table, kind, index));
    if (index == last) return;
    if (record_sizes[kind]) memcpy(record_at(table, kind, index), record_at(table, kind, last), record_sizes[kind]);
    table->nodes[index] = table->nodes[last];
    s->nodes[(uint32_t)table->nodes[index].id].records[kind] = index;
}

// Lets go of what s keeps for n, its records with it, its components staying.
static void forget(scene *s, node *n) {
    for (uint32_t kinds = n->kinds; kinds; kinds &= kinds - 1) detach(s, n, (cog_scene_kind)__builtin_ctz(kinds));
    cog_free(n->instance);
    *n = (node){};
}

// The node after entity in a walk of top's subtree, depth first, {0} past it: entity's first child, else the next
// sibling of entity or of the nearest node above it, below top.
static cog_entity walk_next(const scene *s, cog_entity entity, cog_entity top) {
    cog_entity next = links_of(s, entity)->first_child;
    while (!next.index && !same(entity, top)) {
        const cog_node *links = links_of(s, entity);
        next = links->next_sibling;
        if (!next.index) entity = links->parent;
    }
    return next;
}

// Scenes.

// Destroys the scene of a world being destroyed.
static void destroy_with_world(void *payload) {
    cog_scene_destroy(((scene *)payload)->handle);
}

cog_scene cog_scene_create(cog_world world) {
    if (!world.id || !usable(__func__)) return (cog_scene){};
    ecs_world *ecs = ecs_world_use(world, __func__);
    if (!ecs) return (cog_scene){};
    if (ecs->scene) {
        cog_fail_at_call(__func__, "world 0x%016" PRIx64 " has a scene already, scene 0x%016" PRIx64, world.id,
                         ((scene *)ecs->scene)->handle.id);
        return (cog_scene){};
    }
    cog_scene_embed();
    scene *s = cog_alloc_zero(sizeof *s);
    s->handle = (cog_scene){cog_handle_make(&scenes, s)};
    s->world = world;
    s->ecs = ecs;
    s->buffer = cog_world_get_command_buffer(world);
    s->root = new_node(s, (cog_entity){});
    s->derived = cog_scene_derived_make(world);
    s->sprites = cog_scene_sprites_make(world);
    s->texts = cog_scene_texts_make(world);
    s->sounds = cog_scene_sounds_make(world);
    for (cog_scene_query which = 0; which < COG_SCENE_QUERY_COUNT; which++)
        s->queries[which] = cog_query_create(world, query_terms[which].terms, query_terms[which].count);
    s->render = cog_scene_render_make(world);
    s->debug.layers = UINT32_MAX;
    ecs->scene = s;
    ecs->scene_destroy = destroy_with_world;
    if (created.count == created.capacity) {
        created.capacity = created.capacity ? created.capacity * 2 : 4;
        created.scenes = cog_realloc(created.scenes, created.capacity * sizeof *created.scenes);
    }
    created.scenes[created.count++] = s;
    return s->handle;
}

void cog_scene_destroy(cog_scene id) {
    if (!id.id || !usable(__func__)) return;
    scene *s = cog_handle_retire(&scenes, id.id, __func__);
    if (!s) return;
    uint32_t i = 0;
    while (created.scenes[i] != s) i++;
    memmove(&created.scenes[i], &created.scenes[i + 1], (--created.count - i) * sizeof *created.scenes);
    for (cog_scene_kind kind = 0; kind < COG_SCENE_KIND_COUNT; kind++) {
        if (record_releases[kind])
            for (uint32_t i = 0; i < s->tables[kind].count; i++)
                record_releases[kind](record_at(&s->tables[kind], kind, i));
        cog_free(s->tables[kind].records);
        cog_free(s->tables[kind].nodes);
    }
    for (uint32_t i = 0; i < s->node_capacity; i++) cog_free(s->nodes[i].instance);
    cog_free(s->nodes);
    cog_command_buffer_discard(s->buffer);
    cog_scene_derived_free(s->derived);
    cog_scene_sprites_free(s->sprites);
    cog_scene_texts_free(s->texts);
    cog_scene_sounds_free(s->sounds);
    for (cog_scene_query which = 0; which < COG_SCENE_QUERY_COUNT; which++) cog_query_destroy(s->queries[which]);
    s->ecs->scene = nullptr;
    cog_scene_render_free(s->render);
    cog_scene_debug_free(&s->debug);
    cog_free(s);
}

void cog_scene_tree_settle(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) ecs_tree_settle(s->ecs);
}

void cog_scene_sprites_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_sprites_update(s->sprites, s->buffer);
}

void cog_scene_texts_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_texts_update(s->texts, s->buffer);
}

void cog_scene_derive(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_derived_update(s->derived, s->buffer);
}

void cog_scene_sounds_follow(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    if (s) cog_scene_sounds_update(s->sounds, id, s->buffer);
}

cog_world cog_scene_world(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->world : (cog_world){};
}

cog_legacy_node cog_scene_get_root(cog_scene id) {
    scene *s = find_scene(id, __func__);
    return s ? cog_scene_entity_node(s->root) : (cog_legacy_node){};
}

// Nodes.

cog_legacy_node cog_legacy_node_create(cog_scene id, cog_legacy_node parent) {
    scene *s = find_scene(id, __func__);
    if (!s) return (cog_legacy_node){};
    cog_entity parent_entity = s->root;
    if (parent.id) {
        node *p;
        scene *in = find(parent, __func__, &p);
        if (!in) return (cog_legacy_node){};
        if (in != s) {
            cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is in another scene than scene 0x%016" PRIx64,
                             parent.id, id.id);
            return (cog_legacy_node){};
        }
        parent_entity = cog_scene_node_entity(parent);
    }
    return cog_scene_entity_node(new_node(s, parent_entity));
}

void cog_legacy_node_destroy(cog_legacy_node id) {
    node *n;
    scene *s = find(id, __func__, &n);
    if (!s) return;
    cog_entity top = cog_scene_node_entity(id);
    if (same(top, s->root)) {
        cog_fail_at_call(__func__, "node 0x%016" PRIx64 " is its scene's root, which cannot be destroyed", id.id);
        return;
    }
    for (cog_entity entity = top; entity.index; entity = walk_next(s, entity, top)) {
        node *below = node_of(s, entity);
        if (below) forget(s, below);
    }
    cog_node_destroy_subtree(s->world, s->buffer, top);
    apply(s);
    ecs_tree_settle(s->ecs);
}

bool cog_legacy_node_is_valid(cog_legacy_node id) {
    node *n;
    return id.id && usable(__func__) && holder(id, &n);
}

bool cog_scene_node_usable(cog_legacy_node id, const char *call) {
    node *n;
    return find(id, call, &n);
}

cog_scene cog_legacy_node_get_scene(cog_legacy_node id) {
    node *n;
    scene *s = find(id, __func__, &n);
    return s ? s->handle : (cog_scene){};
}

// Tree.

void cog_legacy_node_set_parent(cog_legacy_node id, cog_legacy_node parent_id) {
    node *n;
    scene *s = find(id, __func__, &n);
    if (!s) return;
    cog_entity entity = cog_scene_node_entity(id), parent = s->root;
    if (same(entity, s->root)) {
        cog_fail_at_call(__func__, "node 0x%016" PRIx64 " is its scene's root, which cannot be moved", id.id);
        return;
    }
    if (parent_id.id) {
        node *p;
        scene *in = find(parent_id, __func__, &p);
        if (!in) return;
        if (in != s) {
            cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is in another scene than node 0x%016" PRIx64,
                             parent_id.id, id.id);
            return;
        }
        parent = cog_scene_node_entity(parent_id);
        for (cog_entity above = parent; above.index; above = links_of(s, above)->parent)
            if (same(above, entity)) {
                cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is node 0x%016" PRIx64 " or under it",
                                 parent_id.id, id.id);
                return;
            }
    }
    if (same(links_of(s, entity)->parent, parent)) return;
    // Its place in creation order: after the last of parent's children created before it.
    cog_entity after = links_of(s, parent)->last_child;
    while (after.index && after.generation > entity.generation) after = links_of(s, after)->prev_sibling;
    cog_node_set_parent_after(s->world, entity, parent, after);
}

cog_legacy_node cog_legacy_node_get_parent(cog_legacy_node id) {
    const cog_node *links = cog_scene_node_get(id, COG_NODE, __func__);
    return links ? cog_scene_entity_node(links->parent) : (cog_legacy_node){};
}

cog_legacy_node cog_legacy_node_get_first_child(cog_legacy_node id) {
    const cog_node *links = cog_scene_node_get(id, COG_NODE, __func__);
    return links ? cog_scene_entity_node(links->first_child) : (cog_legacy_node){};
}

cog_legacy_node cog_legacy_node_get_next_sibling(cog_legacy_node id) {
    node *n;
    scene *s = find(id, __func__, &n);
    // The root's siblings are the world's other roots, which are no nodes of the scene.
    if (!s || same(cog_scene_node_entity(id), s->root)) return (cog_legacy_node){};
    return cog_scene_entity_node(links_of(s, cog_scene_node_entity(id))->next_sibling);
}

// Visibility, layers and user data.

// Sets the node id names' cog_visibility to visible, or its layers to layers where visible is NULL.
static void set_visibility(cog_legacy_node id, const bool *visible, uint32_t layers, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    if (!s) return;
    cog_entity entity = cog_scene_node_entity(id);
    cog_visibility v = *(const cog_visibility *)component_of(s, entity, COG_VISIBILITY);
    if (visible) v.visible = *visible;
    else v.layers = layers;
    put(s, entity, COG_VISIBILITY, &v);
}

// The node id names' cog_visibility, {0} for one that cannot be used.
static cog_visibility visibility_of(cog_legacy_node id, const char *call) {
    const cog_visibility *v = cog_scene_node_get(id, COG_VISIBILITY, call);
    return v ? *v : (cog_visibility){};
}

void cog_legacy_node_set_visible(cog_legacy_node id, bool visible) {
    set_visibility(id, &visible, 0, __func__);
}

bool cog_legacy_node_is_visible(cog_legacy_node id) {
    return visibility_of(id, __func__).visible;
}

void cog_legacy_node_set_layers(cog_legacy_node id, uint32_t mask) {
    set_visibility(id, nullptr, mask, __func__);
}

uint32_t cog_legacy_node_get_layers(cog_legacy_node id) {
    return visibility_of(id, __func__).layers;
}

void cog_legacy_node_set_user_data(cog_legacy_node id, uint64_t value) {
    node *n;
    if (find(id, __func__, &n)) n->user_data = value;
}

uint64_t cog_legacy_node_get_user_data(cog_legacy_node id) {
    node *n;
    return find(id, __func__, &n) ? n->user_data : 0;
}

// Transforms.

// Sets the node id names' local transform, its parts given.
static void set_transform(cog_legacy_node id, const cog_vec3 *position, const cog_quat *rotation, const cog_vec3 *scale,
                          const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    if (!s) return;
    cog_entity entity = cog_scene_node_entity(id);
    cog_transform t = *(const cog_transform *)component_of(s, entity, COG_TRANSFORM);
    if (position) t.position = *position;
    if (rotation) t.rotation = *rotation;
    if (scale) t.scale = *scale;
    put(s, entity, COG_TRANSFORM, &t);
}

// The node id names' local transform, {0} for one that cannot be used.
static cog_transform transform_of(cog_legacy_node id, const char *call) {
    const cog_transform *t = cog_scene_node_get(id, COG_TRANSFORM, call);
    return t ? *t : (cog_transform){};
}

void cog_legacy_node_set_transform(cog_legacy_node id, cog_vec3 position, cog_quat rotation, cog_vec3 scale) {
    set_transform(id, &position, &rotation, &scale, __func__);
}

void cog_legacy_node_set_position(cog_legacy_node id, cog_vec3 position) {
    set_transform(id, &position, nullptr, nullptr, __func__);
}

void cog_legacy_node_set_rotation(cog_legacy_node id, cog_quat rotation) {
    set_transform(id, nullptr, &rotation, nullptr, __func__);
}

void cog_legacy_node_set_scale(cog_legacy_node id, cog_vec3 scale) {
    set_transform(id, nullptr, nullptr, &scale, __func__);
}

cog_vec3 cog_legacy_node_get_position(cog_legacy_node id) {
    return transform_of(id, __func__).position;
}

cog_quat cog_legacy_node_get_rotation(cog_legacy_node id) {
    return transform_of(id, __func__).rotation;
}

cog_vec3 cog_legacy_node_get_scale(cog_legacy_node id) {
    return transform_of(id, __func__).scale;
}

cog_mat4 cog_legacy_node_get_world_transform(cog_legacy_node id) {
    node *n;
    scene *s = find(id, __func__, &n);
    return s ? cog_entity_world_transform(s->world, cog_scene_node_entity(id)) : (cog_mat4){};
}

// Components and attachments.

const void *cog_scene_node_read(cog_legacy_node id, cog_component component) {
    node *n;
    scene *s = holder(id, &n);
    return s ? component_of(s, cog_scene_node_entity(id), component) : nullptr;
}

const void *cog_scene_node_get(cog_legacy_node id, cog_component component, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    return s ? component_of(s, cog_scene_node_entity(id), component) : nullptr;
}

void cog_scene_node_write(cog_legacy_node id, cog_component component, const void *value, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    if (s) put(s, cog_scene_node_entity(id), component, value);
}

bool cog_scene_entity_get(cog_scene id, cog_entity entity, cog_component component, const void **value,
                          const char *call) {
    scene *s = find_scene(id, call);
    ecs_record *record = s ? ecs_entity_record(s->ecs, entity) : nullptr;
    if (!record || !record->table) return false;
    char *column = ecs_chunk_column(record->table, record->chunk, component);
    *value = column ? column + (size_t)record->row * ecs_component_size(component) : nullptr;
    return true;
}

void cog_scene_entity_put(cog_scene id, cog_entity entity, cog_component component, const void *value) {
    scene *s = find_scene(id, nullptr);
    if (s) put(s, entity, component, value);
}

bool cog_scene_attach(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    if (!s) return false;
    if (n->kinds & 1u << kind) return true;
    cog_scene_table *table = &s->tables[kind];
    if (table->count == table->capacity) {
        table->capacity = table->capacity ? table->capacity * 2 : 4;
        if (record_sizes[kind]) table->records = cog_realloc(table->records, table->capacity * record_sizes[kind]);
        table->nodes = cog_realloc(table->nodes, table->capacity * sizeof *table->nodes);
    }
    uint32_t index = table->count++;
    table->nodes[index] = id;
    n->kinds |= 1u << kind;
    n->records[kind] = index;
    if (record_sizes[kind]) memset(record_at(table, kind, index), 0, record_sizes[kind]);
    return true;
}

void cog_scene_detach(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    if (!s || !(n->kinds & 1u << kind)) return;
    detach(s, n, kind);
    if (kind_components[kind]) put(s, cog_scene_node_entity(id), kind_components[kind], nullptr);
}

void *cog_scene_get_record(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    node *n;
    scene *s = find(id, call, &n);
    return s ? record_of(s, n, kind) : nullptr;
}

bool cog_scene_node_carries(cog_legacy_node id, cog_scene_kind kind) {
    node *n;
    return holder(id, &n) && n->kinds & 1u << kind;
}

void cog_scene_render_default(cog_gfx_texture target) {
    for (uint32_t i = 0; i < created.count; i++) cog_scene_render_forward(created.scenes[i]->handle, target);
}

cog_world cog_scene_get_world(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->world : (cog_world){};
}

cog_query cog_scene_get_query(cog_scene id, cog_scene_query which, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->queries[which] : (cog_query){};
}

cog_scene_render *cog_scene_get_render(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? s->render : nullptr;
}

cog_scene_debug *cog_scene_get_debug(cog_scene id, const char *call) {
    scene *s = find_scene(id, call);
    return s ? &s->debug : nullptr;
}

bool cog_scene_is_live(cog_scene id, const char *call) {
    return cog_handle_get(&scenes, id.id, call, nullptr);
}

const cog_scene_table *cog_scene_get_table(cog_scene id, cog_scene_kind kind, const char *call) {
    scene *s = find_scene(id, call);
    return s ? &s->tables[kind] : nullptr;
}

// Material instance data: kept whole, as written, for the getters, and its first cog_scene_legacy_instance_size bytes
// in the stand-in component, which the mirror reads for the material's instance component where the node lacks it, so
// a material set after the writes still finds them. Bytes past those never reach a shader.

cog_component cog_scene_legacy_instance(void) {
    static cog_component standin; // registered once per process, as components are
    if (!standin) standin = cog_component_register("cog:legacy_instance_data", cog_scene_legacy_instance_size);
    return standin;
}

cog_component cog_scene_legacy_instance_component(uint32_t size) {
    // Each size's, in the order first asked for: a few sizes, for the node API's last days.
    static struct sized {
        uint32_t size;
        cog_component component;
    } made[16];
    static uint32_t count;
    for (uint32_t i = 0; i < count; i++)
        if (made[i].size == size) return made[i].component;
    if (count == sizeof made / sizeof *made) {
        cog_fail_at_call(__func__, "more than %u sizes of legacy instance components", count);
        return 0;
    }
    char name[48];
    snprintf(name, sizeof name, "cog:legacy_instance_%" PRIu32, size);
    made[count] = (struct sized){size, cog_component_register(name, size)};
    return made[count++].component;
}

void cog_legacy_node_set_material_instance_data(cog_legacy_node id, uint32_t offset, cog_bytes data) {
    node *n;
    if (!find(id, __func__, &n) || !data.size) return;
    if (!data.ptr) {
        cog_fail_at_call(__func__, "data.ptr is NULL with a size of %zu", data.size);
        return;
    }
    if (data.size > UINT32_MAX - offset) {
        cog_fail_at_call(__func__, "offset %" PRIu32 " and data.size %zu end past 4 GiB", offset, data.size);
        return;
    }
    uint32_t end = offset + (uint32_t)data.size;
    if (end > n->instance_size) {
        n->instance = cog_realloc(n->instance, end);
        memset(n->instance + n->instance_size, 0, end - n->instance_size);
        n->instance_size = end;
    }
    memcpy(n->instance + offset, data.ptr, data.size);
    if (offset >= cog_scene_legacy_instance_size) return;
    unsigned char standin[cog_scene_legacy_instance_size] = {};
    memcpy(standin, n->instance, n->instance_size < sizeof standin ? n->instance_size : sizeof standin);
    cog_scene_node_write(id, cog_scene_legacy_instance(), standin, __func__);
}

cog_bytes cog_scene_node_instance_data(cog_legacy_node id) {
    node *n;
    return holder(id, &n) ? (cog_bytes){n->instance, n->instance_size} : (cog_bytes){};
}

// Waiting entities.

void cog_scene_waiting_add(cog_scene_waiting *waiting, uint32_t index_count, cog_entity entity) {
    if (index_count > waiting->listed_capacity) {
        uint32_t capacity = waiting->listed_capacity ? waiting->listed_capacity : 64;
        while (capacity < index_count) capacity *= 2;
        waiting->listed = cog_realloc(waiting->listed, capacity * sizeof *waiting->listed);
        memset(waiting->listed + waiting->listed_capacity, 0,
               (capacity - waiting->listed_capacity) * sizeof *waiting->listed);
        waiting->listed_capacity = capacity;
    }
    if (waiting->listed[entity.index] == entity.generation) return;
    waiting->listed[entity.index] = entity.generation;
    if (waiting->count == waiting->capacity) {
        waiting->capacity = waiting->capacity ? waiting->capacity * 2 : 16;
        waiting->entities = cog_realloc(waiting->entities, waiting->capacity * sizeof *waiting->entities);
    }
    waiting->entities[waiting->count++] = entity;
}

uint32_t cog_scene_waiting_take(cog_scene_waiting *waiting) {
    uint32_t count = waiting->count;
    for (uint32_t i = 0; i < count; i++) waiting->listed[waiting->entities[i].index] = 0;
    waiting->count = 0;
    return count;
}

void cog_scene_waiting_free(cog_scene_waiting *waiting) {
    cog_free(waiting->entities);
    cog_free(waiting->listed);
    *waiting = (cog_scene_waiting){};
}
