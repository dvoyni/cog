// Scenes and their nodes: each scene's tree under its root, local transforms and world transforms, and the attachment
// kinds' packed tables (api.md, scene; architecture.md, Scene and Errors).
//
// Every scene's nodes share one pool of slots, so a node's handle, its slot index in bits 0 to 31 and its slot's counter
// in bits 32 to 63, leads straight to its data. A slot's counter grows as its node is destroyed, which makes the old
// handle stale; a slot whose counter wraps to 0 is never used again, and no live node has counter 0, so no handle is 0.
// Freed slots are reused last freed first, so siblings keep their creation order by a sequence number of their own.
//
// Each node keeps its world transform once computed. A change to a node's local transform or parent marks it and its
// subtree, and a read computes the marked nodes from its node up to the first unmarked one, top down; the rest of a
// subtree waits for its own reads. A marked node's subtree is always marked too, so marking stops where it finds one.
//
// Node and scene calls are not thread-safe: the game calls them from its update, or from main() before cog_run, and
// render reads them, never at once. So nothing here locks, and a call from a background job's item does nothing.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <string.h>

// No slot: a root's parent, a missing child or sibling, the end of the free list.
constexpr uint32_t none = UINT32_MAX;

static const size_t record_sizes[COG_SCENE_KIND_COUNT] = {
    [COG_SCENE_CAMERA] = sizeof(cog_scene_camera),
    [COG_SCENE_MESH] = sizeof(cog_scene_node_mesh),
    [COG_SCENE_MATERIAL] = sizeof(cog_material),
    [COG_SCENE_ANIMATION] = sizeof(cog_scene_animations),
    [COG_SCENE_LIGHT] = sizeof(cog_light),
    [COG_SCENE_EMITTER] = sizeof(cog_scene_emitter),
    [COG_SCENE_SPRITE] = sizeof(cog_scene_sprite_node),
};

static void release_mesh(void *record) {
    cog_scene_text_release(record);
}

// What a kind's record holds beyond itself, let go as the record goes, or its scene: a text node's text and mesh.
static void (*const record_releases[COG_SCENE_KIND_COUNT])(void *record) = {
    [COG_SCENE_MESH] = release_mesh,
};

typedef struct scene {
    cog_scene handle;
    uint32_t root;
    cog_scene_table tables[COG_SCENE_KIND_COUNT];
    cog_scene_render *render;
    cog_scene_debug debug;
} scene;

typedef struct node {
    scene *scene;     // NULL for a free slot
    uint32_t counter; // the live node's; for a free slot, the next node's
    uint64_t created; // the node's place in creation order, across all scenes
    // Slots, or none. Children in creation order. A free slot's next_sibling is the next free one.
    uint32_t parent, first_child, last_child, prev_sibling, next_sibling;
    bool visible;
    bool marked; // its world transform is to be computed again
    uint32_t layers;
    uint64_t user_data;
    uint32_t kinds;                         // a bit per cog_scene_kind it carries
    uint32_t records[COG_SCENE_KIND_COUNT]; // its record's index in each kind's table it carries
    cog_vec3 position;
    cog_quat rotation;
    cog_vec3 scale;
    cog_mat4 world; // its world transform, unless marked
    // Its material instance data as written so far, from offset 0; what was never written reads zero.
    unsigned char *instance;
    uint32_t instance_size;
} node;

static cog_handles scenes = {.name = "scene"};

// The live scenes in the order they were created, which the default render draws them in.
static struct {
    scene **scenes;
    uint32_t count, capacity;
} created;

// For core's stale-handle message only: nodes keep their own slots.
static const cog_handles nodes_named = {.name = "node"};

static struct {
    node *nodes;
    uint32_t count, capacity;
    uint32_t first_free;
    uint64_t created; // nodes created so far
    uint64_t computed; // world transforms computed so far
} pool = {.first_free = none};

static cog_legacy_node handle_of(uint32_t slot) {
    return (cog_legacy_node){(uint64_t)pool.nodes[slot].counter << 32 | slot};
}

// False, failing call, on a background job's item.
static bool usable(const char *call) {
    if (!cog_job_in_background_item()) return true;
    cog_fail_at_call(call, "scene and node calls do nothing in a background job");
    return false;
}

// The live node id names, or NULL, silently.
static node *live(cog_legacy_node id) {
    uint32_t slot = (uint32_t)id.id, counter = (uint32_t)(id.id >> 32);
    if (slot >= pool.count || !pool.nodes[slot].scene || pool.nodes[slot].counter != counter) return nullptr;
    return &pool.nodes[slot];
}

// The live node id names, or NULL: silently for 0, failing call otherwise.
static node *find(cog_legacy_node id, const char *call) {
    if (!id.id || !usable(call)) return nullptr;
    node *n = live(id);
    if (!n) cog_handle_fail_stale(&nodes_named, id.id, call);
    return n;
}

// The scene id names, or NULL: silently for 0, failing call otherwise.
static scene *find_scene(cog_scene id, const char *call) {
    if (!id.id || !usable(call)) return nullptr;
    return cog_handle_get(&scenes, id.id, call, nullptr);
}

// Puts slot among parent's children at its place in creation order.
static void link(uint32_t slot, uint32_t parent) {
    node *n = &pool.nodes[slot], *p = &pool.nodes[parent];
    uint32_t prev = p->last_child;
    while (prev != none && pool.nodes[prev].created > n->created) prev = pool.nodes[prev].prev_sibling;
    uint32_t next = prev != none ? pool.nodes[prev].next_sibling : p->first_child;
    n->parent = parent;
    n->prev_sibling = prev;
    n->next_sibling = next;
    if (prev != none) pool.nodes[prev].next_sibling = slot;
    else p->first_child = slot;
    if (next != none) pool.nodes[next].prev_sibling = slot;
    else p->last_child = slot;
}

// A new node of s under parent, or none, last among its children.
static uint32_t new_node(scene *s, uint32_t parent) {
    uint32_t slot = pool.first_free, counter = 1;
    if (slot != none) {
        pool.first_free = pool.nodes[slot].next_sibling;
        counter = pool.nodes[slot].counter;
    } else {
        if (pool.count == pool.capacity) {
            pool.capacity = pool.capacity ? pool.capacity * 2 : 64;
            pool.nodes = cog_realloc(pool.nodes, pool.capacity * sizeof *pool.nodes);
        }
        slot = pool.count++;
    }
    node *n = &pool.nodes[slot];
    *n = (node){
        .scene = s,
        .counter = counter,
        .created = pool.created++,
        .parent = none,
        .first_child = none,
        .last_child = none,
        .prev_sibling = none,
        .next_sibling = none,
        .visible = true,
        .layers = 1,
        .rotation = cog_quat_identity(),
        .scale = {1, 1, 1},
        .marked = true,
    };
    if (parent != none) link(slot, parent);
    return slot;
}

static void *record_at(cog_scene_table *table, cog_scene_kind kind, uint32_t index) {
    return table->records + (size_t)index * record_sizes[kind];
}

// n's record of kind, or NULL if it has none.
static void *record_of(node *n, cog_scene_kind kind) {
    return n->kinds & 1u << kind ? record_at(&n->scene->tables[kind], kind, n->records[kind]) : nullptr;
}

// Removes slot's record of kind, if it has one, moving the table's last record into its place.
static void detach(uint32_t slot, cog_scene_kind kind) {
    node *n = &pool.nodes[slot];
    if (!(n->kinds & 1u << kind)) return;
    n->kinds &= ~(1u << kind);
    cog_scene_table *table = &n->scene->tables[kind];
    uint32_t index = n->records[kind], last = --table->count;
    if (record_releases[kind]) record_releases[kind](record_at(table, kind, index));
    if (index == last) return;
    memcpy(record_at(table, kind, index), record_at(table, kind, last), record_sizes[kind]);
    table->nodes[index] = table->nodes[last];
    pool.nodes[(uint32_t)table->nodes[index].id].records[kind] = index;
}

// Frees a node's slot once its children are gone, with the records its kind bits name unless its whole scene goes,
// tables and all.
static void free_slot(uint32_t slot, bool scene_goes) {
    node *n = &pool.nodes[slot];
    if (!scene_goes)
        for (uint32_t kinds = n->kinds; kinds; kinds &= kinds - 1) detach(slot, (cog_scene_kind)__builtin_ctz(kinds));
    cog_free(n->instance);
    n->instance = nullptr;
    n->scene = nullptr;
    if (++n->counter == 0) return;
    n->next_sibling = pool.first_free;
    pool.first_free = slot;
}

// Frees top and everything under it, each node after its children, without recursing. top is already out of its
// parent's children.
static void free_subtree(uint32_t top, bool scene_goes) {
    uint32_t slot = top;
    for (;;) {
        while (pool.nodes[slot].first_child != none) slot = pool.nodes[slot].first_child;
        uint32_t parent = pool.nodes[slot].parent, next = pool.nodes[slot].next_sibling;
        free_slot(slot, scene_goes);
        if (slot == top) return;
        // slot was its parent's first child.
        pool.nodes[parent].first_child = next;
        slot = next != none ? next : parent;
    }
}

// Takes slot out of its parent's children.
static void unlink(uint32_t slot) {
    node *n = &pool.nodes[slot], *p = &pool.nodes[n->parent];
    if (n->prev_sibling != none) pool.nodes[n->prev_sibling].next_sibling = n->next_sibling;
    else p->first_child = n->next_sibling;
    if (n->next_sibling != none) pool.nodes[n->next_sibling].prev_sibling = n->prev_sibling;
    else p->last_child = n->prev_sibling;
}

// Marks top's world transform and its subtree's to be computed again, skipping subtrees already marked.
static void mark(uint32_t top) {
    for (uint32_t slot = top, next; slot != none; slot = next) {
        node *n = &pool.nodes[slot];
        next = none;
        if (!n->marked) {
            n->marked = true;
            next = n->first_child;
        }
        // Without a child to go down to, the next sibling of slot or of the nearest node above it, below top.
        while (next == none && slot != top) {
            next = pool.nodes[slot].next_sibling;
            if (next == none) slot = pool.nodes[slot].parent;
        }
    }
}

// slot's world transform, computing it and the marked nodes above it first.
static cog_mat4 world_of(uint32_t slot) {
    if (!pool.nodes[slot].marked) return pool.nodes[slot].world;
    uint32_t depth = 0;
    for (uint32_t above = slot; above != none && pool.nodes[above].marked; above = pool.nodes[above].parent) depth++;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t *path = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, depth);
    for (uint32_t i = 0, above = slot; i < depth; i++, above = pool.nodes[above].parent) path[i] = above;
    while (depth) {
        node *n = &pool.nodes[path[--depth]];
        cog_mat4 local = cog_mat4_trs(n->position, n->rotation, n->scale);
        n->world = n->parent != none ? cog_mat4_mul(pool.nodes[n->parent].world, local) : local;
        n->marked = false;
        pool.computed++;
    }
    cog_arena_reset_to(arena, start);
    return pool.nodes[slot].world;
}

// Scenes.

cog_scene cog_scene_create(void) {
    if (!usable(__func__)) return (cog_scene){};
    cog_scene_embed();
    scene *s = cog_alloc_zero(sizeof *s);
    s->handle = (cog_scene){cog_handle_make(&scenes, s)};
    s->root = new_node(s, none);
    s->render = cog_scene_render_make();
    s->debug.layers = UINT32_MAX;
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
    free_subtree(s->root, true);
    for (cog_scene_kind kind = 0; kind < COG_SCENE_KIND_COUNT; kind++) {
        if (record_releases[kind])
            for (uint32_t i = 0; i < s->tables[kind].count; i++)
                record_releases[kind](record_at(&s->tables[kind], kind, i));
        cog_free(s->tables[kind].records);
        cog_free(s->tables[kind].nodes);
    }
    cog_scene_render_free(s->render);
    cog_scene_debug_free(&s->debug);
    cog_free(s);
}

cog_legacy_node cog_scene_get_root(cog_scene id) {
    scene *s = find_scene(id, __func__);
    return s ? handle_of(s->root) : (cog_legacy_node){};
}

// Nodes.

cog_legacy_node cog_legacy_node_create(cog_scene id, cog_legacy_node parent) {
    scene *s = find_scene(id, __func__);
    if (!s) return (cog_legacy_node){};
    uint32_t parent_slot = s->root;
    if (parent.id) {
        node *p = find(parent, __func__);
        if (!p) return (cog_legacy_node){};
        if (p->scene != s) {
            cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is in another scene than scene 0x%016" PRIx64,
                             parent.id, id.id);
            return (cog_legacy_node){};
        }
        parent_slot = (uint32_t)parent.id;
    }
    return handle_of(new_node(s, parent_slot));
}

void cog_legacy_node_destroy(cog_legacy_node id) {
    node *n = find(id, __func__);
    if (!n) return;
    if (n->parent == none) {
        cog_fail_at_call(__func__, "node 0x%016" PRIx64 " is its scene's root, which cannot be destroyed", id.id);
        return;
    }
    uint32_t slot = (uint32_t)id.id;
    unlink(slot);
    free_subtree(slot, false);
}

bool cog_legacy_node_is_valid(cog_legacy_node id) {
    return id.id && usable(__func__) && live(id);
}

bool cog_scene_node_usable(cog_legacy_node id, const char *call) {
    return find(id, call);
}

cog_scene cog_legacy_node_get_scene(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->scene->handle : (cog_scene){};
}

// Tree.

// slot's handle, or 0 for none.
static cog_legacy_node handle_or_0(uint32_t slot) {
    return slot != none ? handle_of(slot) : (cog_legacy_node){};
}

void cog_legacy_node_set_parent(cog_legacy_node id, cog_legacy_node parent_id) {
    node *n = find(id, __func__);
    if (!n) return;
    if (n->parent == none) {
        cog_fail_at_call(__func__, "node 0x%016" PRIx64 " is its scene's root, which cannot be moved", id.id);
        return;
    }
    uint32_t slot = (uint32_t)id.id, parent = n->scene->root;
    if (parent_id.id) {
        node *p = find(parent_id, __func__);
        if (!p) return;
        if (p->scene != n->scene) {
            cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is in another scene than node 0x%016" PRIx64,
                             parent_id.id, id.id);
            return;
        }
        parent = (uint32_t)parent_id.id;
        for (uint32_t above = parent; above != none; above = pool.nodes[above].parent)
            if (above == slot) {
                cog_fail_at_call(__func__, "parent 0x%016" PRIx64 " is node 0x%016" PRIx64 " or under it",
                                 parent_id.id, id.id);
                return;
            }
    }
    if (n->parent == parent) return;
    unlink(slot);
    link(slot, parent);
    mark(slot);
}

cog_legacy_node cog_legacy_node_get_parent(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? handle_or_0(n->parent) : (cog_legacy_node){};
}

cog_legacy_node cog_legacy_node_get_first_child(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? handle_or_0(n->first_child) : (cog_legacy_node){};
}

cog_legacy_node cog_legacy_node_get_next_sibling(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? handle_or_0(n->next_sibling) : (cog_legacy_node){};
}

// Visibility, layers and user data.

void cog_legacy_node_set_visible(cog_legacy_node id, bool visible) {
    node *n = find(id, __func__);
    if (n) n->visible = visible;
}

bool cog_legacy_node_is_visible(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n && n->visible;
}

void cog_legacy_node_set_layers(cog_legacy_node id, uint32_t mask) {
    node *n = find(id, __func__);
    if (n) n->layers = mask;
}

uint32_t cog_legacy_node_get_layers(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->layers : 0;
}

void cog_legacy_node_set_user_data(cog_legacy_node id, uint64_t value) {
    node *n = find(id, __func__);
    if (n) n->user_data = value;
}

uint64_t cog_legacy_node_get_user_data(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->user_data : 0;
}

bool cog_scene_node_shown(cog_legacy_node id) {
    if (!live(id)) return false;
    for (uint32_t slot = (uint32_t)id.id; slot != none; slot = pool.nodes[slot].parent)
        if (!pool.nodes[slot].visible) return false;
    return true;
}

bool cog_scene_node_drawn(cog_legacy_node id, uint32_t layers) {
    node *n = live(id);
    return n && n->layers & (layers ? layers : 1) && cog_scene_node_shown(id);
}

// Transforms.

// The node id names, as find gives it, with its subtree marked for the local transform the caller sets.
static node *moving(cog_legacy_node id, const char *call) {
    node *n = find(id, call);
    if (n) mark((uint32_t)id.id);
    return n;
}

void cog_legacy_node_set_transform(cog_legacy_node id, cog_vec3 position, cog_quat rotation, cog_vec3 scale) {
    node *n = moving(id, __func__);
    if (!n) return;
    n->position = position;
    n->rotation = rotation;
    n->scale = scale;
}

void cog_legacy_node_set_position(cog_legacy_node id, cog_vec3 position) {
    node *n = moving(id, __func__);
    if (n) n->position = position;
}

void cog_legacy_node_set_rotation(cog_legacy_node id, cog_quat rotation) {
    node *n = moving(id, __func__);
    if (n) n->rotation = rotation;
}

void cog_legacy_node_set_scale(cog_legacy_node id, cog_vec3 scale) {
    node *n = moving(id, __func__);
    if (n) n->scale = scale;
}

cog_vec3 cog_legacy_node_get_position(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->position : (cog_vec3){};
}

cog_quat cog_legacy_node_get_rotation(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->rotation : (cog_quat){};
}

cog_vec3 cog_legacy_node_get_scale(cog_legacy_node id) {
    node *n = find(id, __func__);
    return n ? n->scale : (cog_vec3){};
}

cog_mat4 cog_legacy_node_get_world_transform(cog_legacy_node id) {
    return find(id, __func__) ? world_of((uint32_t)id.id) : (cog_mat4){};
}

uint64_t cog_scene_world_transforms_computed(void) {
    return pool.computed;
}

// Attachments.

void *cog_scene_attach(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    node *n = find(id, call);
    if (!n) return nullptr;
    void *record = record_of(n, kind);
    if (record) return record;
    cog_scene_table *table = &n->scene->tables[kind];
    if (table->count == table->capacity) {
        table->capacity = table->capacity ? table->capacity * 2 : 4;
        table->records = cog_realloc(table->records, table->capacity * record_sizes[kind]);
        table->nodes = cog_realloc(table->nodes, table->capacity * sizeof *table->nodes);
    }
    uint32_t index = table->count++;
    table->nodes[index] = id;
    n->kinds |= 1u << kind;
    n->records[kind] = index;
    return memset(record_at(table, kind, index), 0, record_sizes[kind]);
}

void cog_scene_detach(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    if (find(id, call)) detach((uint32_t)id.id, kind);
}

void *cog_scene_get_record(cog_legacy_node id, cog_scene_kind kind, const char *call) {
    node *n = find(id, call);
    return n ? record_of(n, kind) : nullptr;
}

void cog_scene_render_default(cog_gfx_texture target) {
    for (uint32_t i = 0; i < created.count; i++) cog_scene_render_forward(created.scenes[i]->handle, target);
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

// Material instance data: kept whole, as written, and cut to the material's instance_size where render packs it, so a
// material set after the writes still finds them.

void cog_legacy_node_set_material_instance_data(cog_legacy_node id, uint32_t offset, cog_bytes data) {
    node *n = find(id, __func__);
    if (!n || !data.size) return;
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
}

cog_bytes cog_scene_node_instance_data(cog_legacy_node id) {
    node *n = live(id);
    return n ? (cog_bytes){n->instance, n->instance_size} : (cog_bytes){};
}
