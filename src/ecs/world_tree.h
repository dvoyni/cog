// A world's entities laid out as a tree, in the order of a world's save (architecture.md, ECS, A world's save), for
// ecs's builtin, which writes that save, and ecs's tools for an agent alike. It is outside every implementation, over
// ecs's published storage and descriptions, since ecs knows an entity's parent and not its children.

#ifndef COG_ECS_WORLD_TREE_H
#define COG_ECS_WORLD_TREE_H

#include "cog.h"

// An entity in the tree; those it names by their indices, 0 for none.
typedef struct ecs_tree_entry {
    cog_entity entity; // {0} for an index of none alive
    uint32_t parent;   // 0 for a root: with no parent alive, or, where parents go round, one of that ring
    uint32_t first_child, next;

    // The rest is world_tree.c's.
    uint32_t last_child;
    uint32_t linked_next; // the sibling its next sibling's field names
    uint32_t walk;        // the walk up that came by it last
    bool is_in_tree;      // it has the component that has the parent
    bool is_linked;       // its next sibling's field names an entity, or a sibling's names it
    bool is_named;        // a sibling's next sibling's field names it
    bool is_placed;       // it is among its parent's children
} ecs_tree_entry;

typedef struct ecs_world_tree {
    ecs_tree_entry *entries; // by the entities' indices; the one at 0 stands above the roots
    uint32_t entry_count;
    cog_entity *alive;       // every entity, in the order made
    uint32_t alive_count;
    cog_component last_component; // the highest id any of them has, 0 for none
} ecs_world_tree;

// ecs_api->component_get_desc, or the builtin's own.
typedef bool (*ecs_get_desc_fn)(cog_component component, cog_component_desc *desc);

// Reads world's tree into the thread's arena, true until an entity comes, goes or moves in it. Siblings are in their
// next siblings' order, then, among the roots too, those of the tree that nothing links and last what stands in no
// tree, each in the order made. Every step goes over the entities a fixed number of times, but for one sort.
ecs_world_tree ecs_world_tree_read(const cog_world_head *world, ecs_get_desc_fn get_desc);

// The index of an entity alive, 0 for any other.
uint32_t ecs_world_tree_find(const ecs_world_tree *tree, cog_entity entity);

// The one after at in tree order among those below top, past those below at where skips_below is set; 0 after the last.
// The first is the one after top itself; a top of 0 is the whole world's.
uint32_t ecs_world_tree_find_next_below(const ecs_world_tree *tree, uint32_t top, uint32_t at, bool skips_below);

#endif // COG_ECS_WORLD_TREE_H
