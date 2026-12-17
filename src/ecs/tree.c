// The tree (architecture.md, ECS, The tree): nodes are entities carrying cog_node, whose links cog keeps, the roots
// in order in their world. One invariant holds at every return: each node's parent, siblings and children name each
// other both ways, and a parent's first and last child, or the world's first and last root, end its list. Moving a node
// rewrites links, never rows.

#include "core/core.h"
#include "ecs/ecs.h"

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// An alive entity's cog_node, NULL where it is no node.
static cog_node *node_of(ecs_world *world, cog_entity entity) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record || !record->table) return nullptr;
    cog_node *column = ecs_chunk_column(record->table, record->chunk, COG_NODE);
    return column ? column + record->row : nullptr;
}

// The ends of parent's children, or of the world's roots for {0}.
static cog_entity *first_of(ecs_world *world, cog_entity parent) {
    return parent.index ? &node_of(world, parent)->first_child : &world->first_root;
}

static cog_entity *last_of(ecs_world *world, cog_entity parent) {
    return parent.index ? &node_of(world, parent)->last_child : &world->last_root;
}

// Takes a linked node out of its parent's children, or the roots, leaving it unlinked but for its children.
static void detach(ecs_world *world, cog_node *node) {
    if (node->prev_sibling.index) node_of(world, node->prev_sibling)->next_sibling = node->next_sibling;
    else *first_of(world, node->parent) = node->next_sibling;
    if (node->next_sibling.index) node_of(world, node->next_sibling)->prev_sibling = node->prev_sibling;
    else *last_of(world, node->parent) = node->prev_sibling;
    node->parent = node->prev_sibling = node->next_sibling = (cog_entity){};
}

// Puts an unlinked node under parent, after its child after, or first for {0}.
static void attach(ecs_world *world, cog_entity entity, cog_node *node, cog_entity parent, cog_entity after) {
    cog_entity next = after.index ? node_of(world, after)->next_sibling : *first_of(world, parent);
    node->parent = parent;
    node->prev_sibling = after;
    node->next_sibling = next;
    if (after.index) node_of(world, after)->next_sibling = entity;
    else *first_of(world, parent) = entity;
    if (next.index) node_of(world, next)->prev_sibling = entity;
    else *last_of(world, parent) = entity;
}

// Whether a node may go under parent: parent is {0}, or a node that is neither it nor below it; failing call where not.
static bool parent_fits(ecs_world *world, cog_entity entity, cog_entity parent, const char *call) {
    if (!parent.index) return true;
    if (!node_of(world, parent)) {
        cog_fail_at_call(call, "parent %u of node %u is no node", parent.index, entity.index);
        return false;
    }
    for (cog_entity above = parent; above.index; above = node_of(world, above)->parent) {
        if (same(above, entity)) {
            cog_fail_at_call(call, "parent %u is node %u or below it", parent.index, entity.index);
            return false;
        }
    }
    return true;
}

// Moves a node under parent after its child after, first for {0}, or last where last is set, once each is checked.
static void place(ecs_world *world, cog_entity entity, cog_entity parent, cog_entity after, bool last,
                  const char *call) {
    cog_node *node = node_of(world, entity);
    if (!node) {
        cog_fail_at_call(call, "entity %u is no node", entity.index);
        return;
    }
    if (!parent_fits(world, entity, parent, call)) return;
    if (last) {
        after = *last_of(world, parent);
    } else if (after.index) {
        cog_node *sibling = node_of(world, after);
        if (!sibling || !same(sibling->parent, parent)) {
            cog_fail_at_call(call, "entity %u is no child of %u", after.index, parent.index);
            return;
        }
    }
    if (same(after, entity)) return; // already there
    detach(world, node);
    attach(world, entity, node, parent, after);
}

void cog_node_set_parent(cog_world world, cog_entity node, cog_entity parent) {
    static const char call[] = "cog_node_set_parent";
    ecs_world *stored = ecs_world_get(world, call);
    if (stored) place(stored, node, parent, (cog_entity){}, true, call);
}

void cog_node_set_parent_after(cog_world world, cog_entity node, cog_entity parent, cog_entity after) {
    static const char call[] = "cog_node_set_parent_after";
    ecs_world *stored = ecs_world_get(world, call);
    if (stored) place(stored, node, parent, after, false, call);
}

// ---- walking

// A node's cog_node in world, NULL for a world or entity that is no node's.
static cog_node *node_in(cog_world world, cog_entity entity, const char *call) {
    ecs_world *stored = ecs_world_get(world, call);
    return stored ? node_of(stored, entity) : nullptr;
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

cog_entity cog_world_first_root(cog_world world) {
    ecs_world *stored = ecs_world_get(world, "cog_world_first_root");
    return stored ? stored->first_root : (cog_entity){};
}

cog_entity cog_world_last_root(cog_world world) {
    ecs_world *stored = ecs_world_get(world, "cog_world_last_root");
    return stored ? stored->last_root : (cog_entity){};
}

// ---- at a drain

static const char drain_call[] = "cog_world_drain_buffers";

void ecs_tree_link(ecs_world *world, const cog_entity *entities, uint32_t count) {
    if (!count || !node_of(world, entities[0])) return;
    // Every node's links are cleared before any is linked, so a parent's ancestors are walked through links alone.
    cog_arena *arena = cog_get_thread_arena();
    size_t mark = cog_arena_mark(arena);
    cog_entity *parents = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, count);
    for (uint32_t i = 0; i < count; i++) {
        cog_node *node = node_of(world, entities[i]);
        parents[i] = node->parent;
        *node = (cog_node){};
    }
    for (uint32_t i = 0; i < count; i++) {
        cog_entity parent = parent_fits(world, entities[i], parents[i], drain_call) ? parents[i] : (cog_entity){};
        attach(world, entities[i], node_of(world, entities[i]), parent, *last_of(world, parent));
    }
    cog_arena_reset_to(arena, mark);
}

void ecs_tree_reparent(ecs_world *world, cog_entity node, cog_entity parent) {
    place(world, node, parent, (cog_entity){}, true, drain_call);
}

void ecs_tree_unlink(ecs_world *world, cog_entity entity) {
    cog_node *node = node_of(world, entity);
    if (!node) return;
    while (node->first_child.index) {
        cog_entity child = node->first_child;
        cog_node *child_node = node_of(world, child);
        detach(world, child_node);
        attach(world, child, child_node, (cog_entity){}, world->last_root);
    }
    detach(world, node);
}

void ecs_tree_destroy(ecs_world *world, cog_entity entity) {
    // Down to a leaf, which goes, then back to its parent, whose first child is then the leaf's next sibling.
    for (cog_entity at = entity;;) {
        cog_node *node = node_of(world, at);
        if (node && node->first_child.index) {
            at = node->first_child;
            continue;
        }
        cog_entity parent = node ? node->parent : (cog_entity){};
        ecs_entity_destroy(world, at);
        if (same(at, entity)) return;
        at = parent;
    }
}
