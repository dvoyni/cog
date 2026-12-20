// The tree (architecture.md, Scene, The tree): nodes are entities carrying cog_node, whose links scene keeps, the roots
// in order in the tree of the scene over their world. One invariant holds at every return of a tree call: each node's
// parent, siblings and children name each other both ways, and a parent's first and last child, or the tree's first
// and last root, end its list. Drains know nothing of it: the settle brings the links up to the nodes they placed and
// removed, found through the tree's own CHANGED and REMOVED queries on cog_node, before any tree call reads them.
// Moving a node rewrites links, never rows, and stamps cog_node where they change. A tree call on a world with no scene
// over it does nothing and logs.

#include "ecs/ecs.h"
#include "scene/scene.h"
#include "core/api.h"

#include <stdlib.h>
#include <string.h>

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// An alive entity's cog_node, NULL where it is no node.
static cog_node *node_of(ecs_world *world, cog_entity entity) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record || !record->table) return nullptr;
    cog_node *column = ecs_chunk_column(record->table, record->chunk, scene_components.node);
    return column ? column + record->row : nullptr;
}

// A departed node, as the settle splices it out: its id and its links when it left, kept up to date as its neighbours
// are spliced too.
typedef struct departed {
    cog_entity entity;
    cog_node node;
    bool spliced;
} departed;

// A run of link changes: its world and tree, and the nodes departed since the last settle, by entity index through
// slots, an open-addressed table of indices into departed plus 1, 0 for an empty slot. A plain move has none.
typedef struct relink {
    ecs_world *world;
    scene_tree *tree;
    departed *departed;
    uint32_t departed_count;
    uint32_t *slots;
    uint32_t slot_mask;
} relink;

static departed *departed_find(const relink *run, cog_entity entity) {
    if (!run->departed_count) return nullptr;
    for (uint32_t slot = entity.index & run->slot_mask; run->slots[slot]; slot = (slot + 1) & run->slot_mask) {
        departed *found = &run->departed[run->slots[slot] - 1];
        if (same(found->entity, entity)) return found;
    }
    return nullptr;
}

// An entity's links: a departed node's, until it is spliced out, else an alive node's; NULL for neither.
static cog_node *links_of(const relink *run, cog_entity entity) {
    departed *found = departed_find(run, entity);
    return found && !found->spliced ? &found->node : node_of(run->world, entity);
}

// links_of for links about to change, stamping an alive node's cog_node with the world's version.
static cog_node *links_to_change(const relink *run, cog_entity entity) {
    departed *found = departed_find(run, entity);
    if (found && !found->spliced) return &found->node;
    ecs_record *record = ecs_entity_record(run->world, entity);
    const ecs_table *table = record->table;
    uint32_t column = 0;
    while (table->components[column] != scene_components.node) column++;
    if (record->chunk->versions[column] < run->world->version) record->chunk->versions[column] = run->world->version;
    return (cog_node *)ecs_chunk_column(record->table, record->chunk, scene_components.node) + record->row;
}

// The ends of parent's children, or of the tree's roots for {0}.
static cog_entity *first_of(const relink *run, cog_entity parent) {
    return parent.index ? &links_to_change(run, parent)->first_child : &run->tree->first_root;
}

static cog_entity *last_of(const relink *run, cog_entity parent) {
    return parent.index ? &links_to_change(run, parent)->last_child : &run->tree->last_root;
}

// Whether a node is in its parent's children, or the roots: the one before it, or the list's start, names it. A node
// whose links a buffer gave and no settle has linked is in none.
static bool linked(const relink *run, cog_entity entity, const cog_node *node) {
    if (node->prev_sibling.index) {
        const cog_node *prev = links_of(run, node->prev_sibling);
        return prev && same(prev->next_sibling, entity);
    }
    if (!node->parent.index) return same(run->tree->first_root, entity);
    const cog_node *parent = links_of(run, node->parent);
    return parent && same(parent->first_child, entity);
}

// Takes a linked node out of its parent's children, or the roots, leaving it unlinked but for its children.
static void detach(const relink *run, cog_entity entity) {
    cog_node *node = links_to_change(run, entity);
    if (node->prev_sibling.index) links_to_change(run, node->prev_sibling)->next_sibling = node->next_sibling;
    else *first_of(run, node->parent) = node->next_sibling;
    if (node->next_sibling.index) links_to_change(run, node->next_sibling)->prev_sibling = node->prev_sibling;
    else *last_of(run, node->parent) = node->prev_sibling;
    node->parent = node->prev_sibling = node->next_sibling = (cog_entity){};
}

// Puts an unlinked node under parent, after its child after, or first for {0}.
static void attach(const relink *run, cog_entity entity, cog_entity parent, cog_entity after) {
    cog_node *node = links_to_change(run, entity);
    cog_entity next = after.index ? links_of(run, after)->next_sibling : *first_of(run, parent);
    node->parent = parent;
    node->prev_sibling = after;
    node->next_sibling = next;
    if (after.index) links_to_change(run, after)->next_sibling = entity;
    else *first_of(run, parent) = entity;
    if (next.index) links_to_change(run, next)->prev_sibling = entity;
    else *last_of(run, parent) = entity;
}

// Moves every child of a node to the end of the roots, in order.
static void orphan_children(const relink *run, cog_entity entity) {
    for (cog_entity child; (child = links_of(run, entity)->first_child).index;) {
        detach(run, child);
        attach(run, child, (cog_entity){}, run->tree->last_root);
    }
}

// Why a node may not go under parent, NULL where it may: parent is {0}, or an alive node that is neither the node nor
// below it.
static const char *parent_refusal(ecs_world *world, cog_entity entity, cog_entity parent) {
    if (!parent.index) return nullptr;
    if (!node_of(world, parent)) return "is no node";
    for (cog_entity above = parent; above.index; above = node_of(world, above)->parent) {
        if (same(above, entity)) return "is the node or below it";
    }
    return nullptr;
}

// ---- settling

// Splices out each node the tree's removal query buffered, in the order they left, their children becoming roots.
static void splice_departed(relink *run, ecs_removals *removals) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t count = 0;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        for (uint32_t at = 0; at < removals->groups[group].used; at++)
            count += removals->groups[group].chunks[at]->count;
    }
    run->departed = COG_ARENA_ALLOC_ARRAY(arena, departed, count);
    uint32_t slot_count = 16;
    while (slot_count < count * 2) slot_count *= 2;
    run->slots = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, slot_count);
    memset(run->slots, 0, slot_count * sizeof *run->slots);
    run->slot_mask = slot_count - 1;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        ecs_removal_group *rows = &removals->groups[group];
        for (uint32_t at = 0; at < rows->used; at++) {
            ecs_chunk *chunk = rows->chunks[at];
            const cog_node *nodes = (const cog_node *)((char *)chunk + rows->offsets[1]);
            for (uint32_t row = 0; row < chunk->count; row++) {
                cog_entity entity = ecs_chunk_ids(chunk)[row];
                if (departed_find(run, entity)) continue; // left twice; its first links are the ones still named
                uint32_t slot = entity.index & run->slot_mask;
                while (run->slots[slot]) slot = (slot + 1) & run->slot_mask;
                run->departed[run->departed_count] = (departed){entity, nodes[row], false};
                run->slots[slot] = ++run->departed_count;
            }
        }
    }
    for (uint32_t i = 0; i < run->departed_count; i++) {
        departed *gone = &run->departed[i];
        if (!linked(run, gone->entity, &gone->node)) continue; // made and gone between settles
        orphan_children(run, gone->entity);
        detach(run, gone->entity);
        gone->spliced = true;
    }
}

// A node not yet linked, and the parent its value names.
typedef struct arrival {
    cog_entity entity, parent;
} arrival;

// Earlier generations first, by wrapping difference: generations come from one counter taken as ids are reserved.
static int arrival_order(const void *a, const void *b) {
    int32_t difference = (int32_t)(((const arrival *)a)->entity.generation - ((const arrival *)b)->entity.generation);
    return (difference > 0) - (difference < 0);
}

// Links each node not yet linked in chunks, last under the parent its value names, in the order of their ids'
// generations; one whose parent left since the last settle is a root.
static void link_arrivals(const relink *run, const cog_chunk *chunks, uint32_t chunk_count) {
    ecs_world *world = run->world;
    uint32_t rows = 0;
    for (uint32_t i = 0; i < chunk_count; i++) rows += chunks[i].count;
    arrival *arrivals = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), arrival, rows);
    uint32_t count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = (const cog_entity *)((char *)chunks[i].base + chunks[i].offsets[0]);
        const cog_node *nodes = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (!linked(run, ids[row], &nodes[row])) arrivals[count++] = (arrival){ids[row], nodes[row].parent};
        }
    }
    if (!count) return;
    qsort(arrivals, count, sizeof *arrivals, arrival_order);
    // Every new node's links are cleared before any is linked, so a parent's ancestors are walked through links alone.
    for (uint32_t i = 0; i < count; i++) *node_of(world, arrivals[i].entity) = (cog_node){};
    for (uint32_t i = 0; i < count; i++) {
        cog_entity entity = arrivals[i].entity, parent = arrivals[i].parent;
        const char *refusal = parent_refusal(world, entity, parent);
        if (refusal && departed_find(run, parent)) {
            parent = (cog_entity){}; // its parent left before either was linked: a root, as its children become
        } else if (refusal) {
            core_api->fail_later("node %u: its parent %u %s, so it is made a root", entity.index, parent.index, refusal);
            parent = (cog_entity){};
        }
        attach(run, entity, parent, *last_of(run, parent));
    }
}

void scene_tree_settle(scene_tree *tree, ecs_world *world) {
    ecs_removals *removals = ecs_query_removals(tree->removals);
    bool departures = false;
    for (uint32_t group = 0; group < removals->group_count; group++) departures |= removals->groups[group].used > 0;
    // The chunks stamped since the last settle, which hold every node a drain placed since. The query takes a new
    // version, which the settle's stamps share, so it never sees them; the node functions' it sees once, all linked.
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(tree->arrivals, &chunk_count);
    if (!departures && !chunk_count) return;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    relink run = {world, tree};
    if (departures) splice_departed(&run, removals);
    link_arrivals(&run, chunks, chunk_count);
    ecs_removals_empty(removals);
    core_api->arena_reset_to(arena, mark);
}

void scene_tree_make(scene_tree *tree, cog_world world) {
    *tree = (scene_tree){
        .removals = ecs_api->query_create(world, &(cog_term){scene_components.node, COG_TERM_REMOVED}, 1),
        .arrivals =
            ecs_api->query_create(world, &(cog_term){scene_components.node, COG_TERM_CHANGED | COG_TERM_READONLY}, 1),
    };
}

void scene_tree_free(scene_tree *tree, cog_world world) {
    scene_query_destroy(world, tree->removals);
    scene_query_destroy(world, tree->arrivals);
}

// The world a tree call gets, with its tree in *tree where given, settled: NULL for {0} silently, and for a stale
// world or one with no scene over it, failing call.
static ecs_world *world_settled(cog_world handle, const char *call, scene_tree **tree) {
    ecs_world *world = ecs_world_use(handle, call);
    if (!world) return nullptr;
    scene_tree *found = scene_tree_of(handle, call);
    if (!found) return nullptr;
    scene_tree_settle(found, world);
    if (tree) *tree = found;
    return world;
}

// ---- moving

// Moves a node under parent after its child after, first for {0}, or last where last is set, once each is checked.
static void place(cog_world handle, cog_entity entity, cog_entity parent, cog_entity after, bool last,
                  const char *call) {
    scene_tree *tree;
    ecs_world *world = world_settled(handle, call, &tree);
    if (!world) return;
    if (!node_of(world, entity)) {
        core_api->fail_at_call(call, "entity %u is no node", entity.index);
        return;
    }
    const char *refusal = parent_refusal(world, entity, parent);
    if (refusal) {
        core_api->fail_at_call(call, "parent %u of node %u %s", parent.index, entity.index, refusal);
        return;
    }
    if (last) {
        after = parent.index ? node_of(world, parent)->last_child : tree->last_root;
    } else if (after.index) {
        cog_node *sibling = node_of(world, after);
        if (!sibling || !same(sibling->parent, parent)) {
            core_api->fail_at_call(call, "entity %u is no child of %u", after.index, parent.index);
            return;
        }
    }
    if (same(after, entity)) return; // already there
    world->version++; // the version its stamps take
    relink run = {world, tree};
    detach(&run, entity);
    attach(&run, entity, parent, after);
}

void cog_node_set_parent(cog_world world, cog_entity node, cog_entity parent) {
    place(world, node, parent, (cog_entity){}, true, "cog_node_set_parent");
}

void cog_node_set_parent_after(cog_world world, cog_entity node, cog_entity parent, cog_entity after) {
    place(world, node, parent, after, false, "cog_node_set_parent_after");
}

// The deepest first descendant of a node, the node itself where it has no children.
static cog_entity deepest_first(ecs_world *world, cog_entity entity) {
    for (cog_entity child; (child = node_of(world, entity)->first_child).index;) entity = child;
    return entity;
}

void cog_node_destroy_subtree(cog_world handle, cog_command_buffer buffer, cog_entity node) {
    static const char call[] = "cog_node_destroy_subtree";
    scene_tree *tree;
    ecs_world *world = world_settled(handle, call, &tree);
    if (!world) return;
    if (!node_of(world, node)) {
        core_api->fail_at_call(call, "entity %u is no node", node.index);
        return;
    }
    // Children first: each node after its whole subtree, siblings in order.
    cog_entity *subtree = nullptr;
    uint32_t count = 0, capacity = 0;
    for (cog_entity at = deepest_first(world, node);;) {
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 64;
            subtree = core_api->realloc(subtree, capacity * sizeof *subtree);
        }
        subtree[count++] = at;
        if (same(at, node)) break;
        cog_node *links = node_of(world, at);
        at = links->next_sibling.index ? deepest_first(world, links->next_sibling) : links->parent;
    }
    ecs_api->command_buffer_destroy_entities(buffer, subtree, count);
    core_api->free(subtree);
}

// ---- walking

// A node's cog_node in a settled world, NULL for a world or entity that is no node's.
static cog_node *node_in(cog_world handle, cog_entity entity, const char *call) {
    ecs_world *world = world_settled(handle, call, nullptr);
    return world ? node_of(world, entity) : nullptr;
}

cog_entity cog_node_get_parent(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "cog_node_get_parent");
    return node ? node->parent : (cog_entity){};
}

cog_entity cog_node_get_first_child(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "cog_node_get_first_child");
    return node ? node->first_child : (cog_entity){};
}

cog_entity cog_node_get_last_child(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "cog_node_get_last_child");
    return node ? node->last_child : (cog_entity){};
}

cog_entity cog_node_get_next_sibling(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "cog_node_get_next_sibling");
    return node ? node->next_sibling : (cog_entity){};
}

cog_entity cog_node_get_prev_sibling(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "cog_node_get_prev_sibling");
    return node ? node->prev_sibling : (cog_entity){};
}

cog_entity cog_world_first_root(cog_world handle) {
    scene_tree *tree;
    return world_settled(handle, "cog_world_first_root", &tree) ? tree->first_root : (cog_entity){};
}

cog_entity cog_world_last_root(cog_world handle) {
    scene_tree *tree;
    return world_settled(handle, "cog_world_last_root", &tree) ? tree->last_root : (cog_entity){};
}
