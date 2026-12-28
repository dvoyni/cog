// A world's entities laid out as a tree (world_tree.h), in an object file of its own, which cog_world_write_json and
// cog_ecs_mcp_register bring.

#include "ecs/world_tree.h"
#include "core/api.h"

#include <stdlib.h>

// Orders entities as they were made, by wrapping difference: generations come from one counter taken as ids are
// reserved.
static int compare_generations(const void *a, const void *b) {
    int32_t difference = (int32_t)(((const cog_entity *)a)->generation - ((const cog_entity *)b)->generation);
    return (difference > 0) - (difference < 0);
}

static void list_alive(ecs_world_tree *tree, const cog_world_head *world) {
    cog_arena *arena = core_api->get_thread_arena();
    // Another thread's commands may be reserving entities, which have no table yet.
    uint32_t next_index = __atomic_load_n(&world->next_index, __ATOMIC_ACQUIRE);
    cog_record *const *pages = __atomic_load_n(&world->pages, __ATOMIC_ACQUIRE);
    tree->alive = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, next_index + 1);
    tree->entry_count = 1;
    for (uint32_t index = 1; index < next_index; index++) {
        const cog_record *record = &pages[index / COG_WORLD_PAGE_RECORDS][index % COG_WORLD_PAGE_RECORDS];
        const cog_table *table = __atomic_load_n(&record->table, __ATOMIC_RELAXED);
        if (!table) continue;
        tree->alive[tree->alive_count++] = (cog_entity){index, record->generation};
        tree->entry_count = index + 1;
        cog_component last = table->component_count ? table->components[table->component_count - 1] : 0;
        if (last > tree->last_component) tree->last_component = last;
    }
    tree->entries =
        core_api->arena_alloc_zero(arena, tree->entry_count * sizeof *tree->entries, alignof(ecs_tree_entry));
    for (uint32_t i = 0; i < tree->alive_count; i++) tree->entries[tree->alive[i].index].entity = tree->alive[i];
    qsort(tree->alive, tree->alive_count, sizeof *tree->alive, compare_generations);
}

// The field described as the parent, in *component, and the one described as the next sibling beside it; each NULL
// where no entity has one.
static const cog_field *find_link_fields(const ecs_world_tree *tree, ecs_get_desc_fn get_desc, cog_component *component,
                                         const cog_field **next_field) {
    *next_field = nullptr;
    for (*component = 1; *component <= tree->last_component; ++*component) {
        cog_component_desc desc;
        if (!get_desc(*component, &desc)) continue;
        for (uint32_t i = 0; i < desc.field_count; i++) {
            if (!desc.fields[i].is_parent) continue;
            for (uint32_t j = 0; j < desc.inspected_count; j++)
                if (desc.inspected[j].is_next_sibling) *next_field = &desc.inspected[j];
            return &desc.fields[i];
        }
    }
    return nullptr;
}

// Makes a root of one of the entities of each ring of parents.
static void open_rings(const ecs_world_tree *tree) {
    ecs_tree_entry *entries = tree->entries;
    for (uint32_t i = 0; i < tree->alive_count; i++) {
        uint32_t at = tree->alive[i].index, below = 0;
        for (; at && !entries[at].walk; below = at, at = entries[at].parent) entries[at].walk = i + 1;
        if (at && entries[at].walk == i + 1) entries[below].parent = 0;
    }
}

// Reads whose child each entity is, and which sibling it names as the next.
static void read_links(const ecs_world_tree *tree, const cog_world_head *world, ecs_get_desc_fn get_desc) {
    cog_component component;
    const cog_field *next_field, *parent_field = find_link_fields(tree, get_desc, &component, &next_field);
    if (!parent_field) return;
    ecs_tree_entry *entries = tree->entries;
    for (uint32_t i = 0; i < tree->alive_count; i++) {
        ecs_tree_entry *entry = &entries[tree->alive[i].index];
        const char *value = cog_record_value(cog_world_record(world, entry->entity), component);
        if (!value) continue;
        entry->is_in_tree = true;
        entry->parent = ecs_world_tree_find(tree, *(const cog_entity *)(value + parent_field->offset));
        if (!next_field) continue;
        cog_entity next = *(const cog_entity *)(value + next_field->offset);
        entry->is_linked = next.index != 0;
        entry->linked_next = ecs_world_tree_find(tree, next);
    }
    open_rings(tree);
    for (uint32_t i = 0; i < tree->alive_count; i++) {
        ecs_tree_entry *entry = &entries[tree->alive[i].index], *next = &entries[entry->linked_next];
        if (!next->is_in_tree || next->parent != entry->parent) entry->linked_next = 0;
        else next->is_linked = next->is_named = true;
    }
}

// Puts the entity at index last among its parent's children.
static void place_entry(ecs_tree_entry *entries, uint32_t index) {
    ecs_tree_entry *entry = &entries[index], *parent = &entries[entry->parent];
    if (parent->last_child) entries[parent->last_child].next = index;
    else parent->first_child = index;
    parent->last_child = index;
    entry->is_placed = true;
}

// Puts every entity among its parent's children: those linked in their order, then the others of the tree and then what
// stands in none, as they were made.
static void place_all(const ecs_world_tree *tree) {
    ecs_tree_entry *entries = tree->entries;
    for (uint32_t i = 0; i < tree->alive_count; i++) {
        uint32_t at = tree->alive[i].index;
        if (!entries[at].is_linked || entries[at].is_named) continue;
        for (; at && !entries[at].is_placed; at = entries[at].linked_next) place_entry(entries, at);
    }
    for (int is_in_tree = 1; is_in_tree >= 0; is_in_tree--)
        for (uint32_t i = 0; i < tree->alive_count; i++) {
            uint32_t at = tree->alive[i].index;
            if (!entries[at].is_placed && entries[at].is_in_tree == is_in_tree) place_entry(entries, at);
        }
}

ecs_world_tree ecs_world_tree_read(const cog_world_head *world, ecs_get_desc_fn get_desc) {
    ecs_world_tree tree = {};
    list_alive(&tree, world);
    read_links(&tree, world, get_desc);
    place_all(&tree);
    return tree;
}

uint32_t ecs_world_tree_find(const ecs_world_tree *tree, cog_entity entity) {
    bool is_there = entity.index < tree->entry_count && cog_entity_equal(tree->entries[entity.index].entity, entity);
    return is_there ? entity.index : 0;
}

uint32_t ecs_world_tree_find_next_below(const ecs_world_tree *tree, uint32_t top, uint32_t at, bool skips_below) {
    const ecs_tree_entry *entries = tree->entries;
    if (!skips_below && entries[at].first_child) return entries[at].first_child;
    for (; at != top; at = entries[at].parent)
        if (entries[at].next) return entries[at].next;
    return 0;
}
