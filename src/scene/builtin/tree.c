// The tree (architecture.md, Scene, The tree): nodes are entities carrying cog_node, whose links scene keeps, the roots
// in order in the tree of the scene over their world. One invariant holds at every return of a tree call: each node's
// parent, siblings and children name each other both ways, and a parent's first and last child, or the tree's first
// and last root, end its list. Drains know nothing of it: the settle brings the links up to the nodes they placed and
// removed, found through the tree's own CHANGED and REMOVED queries on cog_node, before any tree call reads them.
// Moving a node rewrites links, never rows, and stamps cog_node where they change. A tree call on a world with no scene
// over it does nothing and logs.

#include "scene/builtin/scene.h"
#include "core/api.h"

#include <string.h>

// An alive entity's cog_node, NULL where it is no node.
static cog_node *node_of(const cog_world_head *world, cog_entity entity) {
    return cog_record_value(cog_world_record(world, entity), scene_components.node);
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
    const cog_world_head *world;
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
        if (cog_entity_equal(found->entity, entity)) return found;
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
    const cog_record *record = cog_world_record(run->world, entity);
    cog_record_stamp(record, scene_components.node, cog_world_version(run->world));
    return cog_record_value(record, scene_components.node);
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
        return prev && cog_entity_equal(prev->next_sibling, entity);
    }
    if (!node->parent.index) return cog_entity_equal(run->tree->first_root, entity);
    const cog_node *parent = links_of(run, node->parent);
    return parent && cog_entity_equal(parent->first_child, entity);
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
static const char *parent_refusal(const cog_world_head *world, cog_entity entity, cog_entity parent) {
    if (!parent.index) return nullptr;
    if (!node_of(world, parent)) return "is no node";
    for (cog_entity above = parent; above.index; above = node_of(world, above)->parent) {
        if (cog_entity_equal(above, entity)) return "is the node or below it";
    }
    return nullptr;
}

// ---- settling

// Splices out each node the tree's removal query handed out in its chunks, in the order they left, their children
// becoming roots.
static void splice_departed(relink *run, const cog_chunk *chunks, uint32_t chunk_count) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    run->departed = COG_ARENA_ALLOC_ARRAY(arena, departed, count);
    uint32_t slot_count = 16;
    while (slot_count < count * 2) slot_count *= 2;
    run->slots = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, slot_count);
    memset(run->slots, 0, slot_count * sizeof *run->slots);
    run->slot_mask = slot_count - 1;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = cog_chunk_ids(&chunks[i]);
        const cog_node *nodes = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_entity entity = ids[row];
            if (departed_find(run, entity)) continue; // left twice; its first links are the ones still named
            uint32_t slot = entity.index & run->slot_mask;
            while (run->slots[slot]) slot = (slot + 1) & run->slot_mask;
            run->departed[run->departed_count] = (departed){entity, nodes[row], false};
            run->slots[slot] = ++run->departed_count;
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

// A node not yet linked: the parent its value names, and its links, which stay where they are as the settle runs.
typedef struct arrival {
    cog_entity entity, parent;
    cog_node *node;
} arrival;

// Whether a goes after b, its generation later, by wrapping difference: generations come from one counter taken as ids
// are reserved.
static bool is_after(const arrival *a, const arrival *b) {
    return (int32_t)(a->entity.generation - b->entity.generation) > 0;
}

// The end of the run of arrivals in order that begins at start, start itself at their end.
static uint32_t find_run_end(const arrival *arrivals, uint32_t start, uint32_t count) {
    if (start == count) return count;
    uint32_t end = start + 1;
    while (end < count && !is_after(&arrivals[end - 1], &arrivals[end])) end++;
    return end;
}

// Merges the two runs from start on into merged, at the same place: where they end.
static uint32_t merge_two_runs(const arrival *arrivals, uint32_t start, uint32_t count, arrival *merged) {
    uint32_t middle = find_run_end(arrivals, start, count), end = find_run_end(arrivals, middle, count);
    uint32_t first = start, second = middle, to = start;
    while (first < middle && second < end)
        merged[to++] = is_after(&arrivals[first], &arrivals[second]) ? arrivals[second++] : arrivals[first++];
    memcpy(merged + to, arrivals + first, (middle - first) * sizeof *arrivals);
    to += middle - first;
    memcpy(merged + to, arrivals + second, (end - second) * sizeof *arrivals);
    return end;
}

// Puts arrivals in order by merging the runs they come in, two at a time, since a table's new rows are one run most
// often: where they are then, arrivals itself or an array of the thread's arena.
static arrival *merge_runs(arrival *arrivals, uint32_t count) {
    arrival *merged = nullptr;
    while (find_run_end(arrivals, 0, count) < count) {
        if (!merged) merged = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), arrival, count);
        for (uint32_t start = 0; start < count;) start = merge_two_runs(arrivals, start, count, merged);
        arrival *ordered = merged;
        merged = arrivals;
        arrivals = ordered;
    }
    return arrivals;
}

// Links a node not yet linked, its links cleared and its chunk stamped, last under the parent its value names, looking
// up that parent and the sibling before it once each; as a root where it may not go there.
static void link_arrival(const relink *run, const arrival *arrived) {
    const cog_world_head *world = run->world;
    uint64_t version = cog_world_version(world);
    cog_entity parent = arrived->parent;
    const cog_record *record = parent.index ? cog_world_record(world, parent) : nullptr;
    cog_node *parent_node = cog_record_value(record, scene_components.node);
    const char *refusal = nullptr;
    if (parent.index && !parent_node) refusal = "is no node";
    // Only arrivals linked before it can be below it, so without a child its parent's ancestors need no walk.
    else if (arrived->node->first_child.index || cog_entity_equal(arrived->entity, parent))
        refusal = parent_refusal(world, arrived->entity, parent);
    if (refusal) {
        // A parent that left before either was linked makes it a root silently, as its children become.
        if (!departed_find(run, parent))
            core_api->fail_later("node %u: its parent %u %s, so it is made a root", arrived->entity.index, parent.index,
                                 refusal);
        parent = (cog_entity){};
        parent_node = nullptr;
    }
    if (parent_node) cog_record_stamp(record, scene_components.node, version);
    cog_entity *first = parent_node ? &parent_node->first_child : &run->tree->first_root;
    cog_entity *last = parent_node ? &parent_node->last_child : &run->tree->last_root;
    arrived->node->parent = parent;
    arrived->node->prev_sibling = *last;
    if (last->index) {
        const cog_record *sibling = cog_world_record(world, *last);
        cog_record_stamp(sibling, scene_components.node, version);
        ((cog_node *)cog_record_value(sibling, scene_components.node))->next_sibling = arrived->entity;
    } else {
        *first = arrived->entity;
    }
    *last = arrived->entity;
}

// Links each node not yet linked in chunks, last under the parent its value names, in the order of their ids'
// generations; one whose parent left since the last settle is a root.
static void link_arrivals(const relink *run, const cog_chunk *chunks, uint32_t chunk_count) {
    const cog_world_head *world = run->world;
    uint32_t rows = 0;
    for (uint32_t i = 0; i < chunk_count; i++) rows += chunks[i].count;
    arrival *arrivals = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), arrival, rows);
    uint32_t count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = cog_chunk_ids(&chunks[i]);
        cog_node *nodes = cog_chunk_column(&chunks[i], 0);
        uint32_t before = count;
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (linked(run, ids[row], &nodes[row])) continue;
            arrivals[count++] = (arrival){ids[row], nodes[row].parent, &nodes[row]};
        }
        // Read-only to the query, so the links the new ones are about to be given are stamped here.
        if (count > before)
            cog_chunk_stamp(cog_world_record(world, ids[0])->table, chunks[i].base, scene_components.node,
                            cog_world_version(world));
    }
    arrivals = merge_runs(arrivals, count);
    // Every new node's links are cleared before any is linked, so a parent's ancestors are walked through links alone.
    for (uint32_t i = 0; i < count; i++) *arrivals[i].node = (cog_node){};
    for (uint32_t i = 0; i < count; i++) link_arrival(run, &arrivals[i]);
}

void scene_tree_settle(scene_tree *tree, const cog_world_head *world) {
    // The nodes departed since the last settle, handed out first, so the arrivals' query takes the later version.
    uint32_t departed_count;
    const cog_chunk *departures = ecs_api->query_chunks(tree->removals, &departed_count);
    // The chunks stamped since the last settle, which hold every node a drain placed since. The query takes a new
    // version, which the settle's stamps share, so it never sees them; the node functions' it sees once, all linked.
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(tree->arrivals, &chunk_count);
    if (!departed_count && !chunk_count) return;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    relink run = {world, tree};
    if (departed_count) splice_departed(&run, departures, departed_count);
    link_arrivals(&run, chunks, chunk_count);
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
static const cog_world_head *world_settled(cog_world handle, const char *call, scene_tree **tree) {
    const cog_world_head *world = ecs_api->world_head(handle, call);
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
    const cog_world_head *world = world_settled(handle, call, &tree);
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
        if (!sibling || !cog_entity_equal(sibling->parent, parent)) {
            core_api->fail_at_call(call, "entity %u is no child of %u", after.index, parent.index);
            return;
        }
    }
    if (cog_entity_equal(after, entity)) return; // already there
    ecs_api->world_take_version(handle); // the version its stamps take
    relink run = {world, tree};
    detach(&run, entity);
    attach(&run, entity, parent, after);
}

void scene_node_set_parent(cog_world world, cog_entity node, cog_entity parent) {
    place(world, node, parent, (cog_entity){}, true, "scene_api->node_set_parent");
}

void scene_node_set_parent_after(cog_world world, cog_entity node, cog_entity parent, cog_entity after) {
    place(world, node, parent, after, false, "scene_api->node_set_parent_after");
}

// The deepest first descendant of a node, the node itself where it has no children.
static cog_entity deepest_first(const cog_world_head *world, cog_entity entity) {
    for (cog_entity child; (child = node_of(world, entity)->first_child).index;) entity = child;
    return entity;
}

void scene_node_destroy_subtree(cog_world handle, cog_command_buffer buffer, cog_entity node) {
    static const char call[] = "scene_api->node_destroy_subtree";
    scene_tree *tree;
    const cog_world_head *world = world_settled(handle, call, &tree);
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
        if (cog_entity_equal(at, node)) break;
        cog_node *links = node_of(world, at);
        at = links->next_sibling.index ? deepest_first(world, links->next_sibling) : links->parent;
    }
    ecs_api->command_buffer_destroy_entities(buffer, subtree, count);
    core_api->free(subtree);
}

// ---- walking

// A node's cog_node in a settled world, NULL for a world or entity that is no node's.
static cog_node *node_in(cog_world handle, cog_entity entity, const char *call) {
    const cog_world_head *world = world_settled(handle, call, nullptr);
    return world ? node_of(world, entity) : nullptr;
}

cog_entity scene_node_get_parent(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "scene_api->node_get_parent");
    return node ? node->parent : (cog_entity){};
}

cog_entity scene_node_get_first_child(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "scene_api->node_get_first_child");
    return node ? node->first_child : (cog_entity){};
}

cog_entity scene_node_get_last_child(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "scene_api->node_get_last_child");
    return node ? node->last_child : (cog_entity){};
}

cog_entity scene_node_get_next_sibling(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "scene_api->node_get_next_sibling");
    return node ? node->next_sibling : (cog_entity){};
}

cog_entity scene_node_get_prev_sibling(cog_world world, cog_entity entity) {
    cog_node *node = node_in(world, entity, "scene_api->node_get_prev_sibling");
    return node ? node->prev_sibling : (cog_entity){};
}

cog_entity scene_world_first_root(cog_world handle) {
    scene_tree *tree;
    return world_settled(handle, "scene_api->world_first_root", &tree) ? tree->first_root : (cog_entity){};
}

cog_entity scene_world_last_root(cog_world handle) {
    scene_tree *tree;
    return world_settled(handle, "scene_api->world_last_root", &tree) ? tree->last_root : (cog_entity){};
}
