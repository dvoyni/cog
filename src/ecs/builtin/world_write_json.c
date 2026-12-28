// cog_world_write_json, a world's entities, or some with all below them, written as JSON in the form of a prefab's file
// (architecture.md, ECS, A world's save), in an object file of its own, for its callers alone. Each is written by
// entity_write_json.c.
//
// The whole world's tree is laid out first, whatever is asked for, since ecs knows an entity's parent and not its
// children: every step goes over the entities a fixed number of times, but for one sort.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

#include <stdlib.h>
#include <string.h>

// An entity in the tree, by its index in the world; those it names by theirs, 0 for none. The one at 0 stands above the
// roots, and what stands in no tree is among them, last.
typedef struct tree_entry {
    cog_entity entity; // {0} for an index of none alive
    uint32_t parent, first_child, last_child, next;
    uint32_t linked_next; // the sibling its next sibling's field names
    uint32_t number;      // in the save, 0 for one not in it
    uint32_t walk;        // the walk up that came by it last
    bool is_in_tree;      // it has the component that has the parent
    bool is_linked;       // its next sibling's field names an entity, or a sibling's names it
    bool is_named;        // a sibling's next sibling's field names it
    bool is_placed;       // it is among its parent's children
    bool is_listed, is_below_listed, is_left_out;
} tree_entry;

typedef struct world_saving {
    ecs_world *world;
    tree_entry *entries;
    uint32_t entry_count;
    cog_entity *alive;    // every entity, in the order made
    uint32_t alive_count;
    uint32_t *saved;      // the indices of those written, in order
    uint32_t saved_count;
    uint32_t current;     // the index of the one being written
    cog_component unsaved;
} world_saving;

// ---- the tree

// Orders entities as they were made, by wrapping difference: generations come from one counter taken as ids are
// reserved.
static int compare_generations(const void *a, const void *b) {
    int32_t difference = (int32_t)(((const cog_entity *)a)->generation - ((const cog_entity *)b)->generation);
    return (difference > 0) - (difference < 0);
}

static void list_alive(world_saving *with) {
    cog_arena *arena = core_api->get_thread_arena();
    const ecs_world *world = with->world;
    uint32_t count = 0;
    for (uint32_t i = 0; i < world->table_count; i++)
        for (uint32_t j = 0; j < world->tables[i]->chunk_count; j++) count += world->tables[i]->chunks[j]->count;
    with->alive = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, count + 1);
    for (uint32_t i = 0; i < world->table_count; i++)
        for (uint32_t j = 0; j < world->tables[i]->chunk_count; j++) {
            ecs_chunk *chunk = world->tables[i]->chunks[j];
            memcpy(with->alive + with->alive_count, ecs_chunk_ids(chunk), chunk->count * sizeof(cog_entity));
            with->alive_count += chunk->count;
        }
    qsort(with->alive, with->alive_count, sizeof *with->alive, compare_generations);

    // Another thread's commands may be reserving indices past these, of none alive.
    with->entry_count = 1;
    for (uint32_t i = 0; i < count; i++)
        if (with->alive[i].index >= with->entry_count) with->entry_count = with->alive[i].index + 1;
    with->entries = core_api->arena_alloc_zero(arena, with->entry_count * sizeof *with->entries, alignof(tree_entry));
    with->saved = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count + 1);
    for (uint32_t i = 0; i < count; i++) with->entries[with->alive[i].index].entity = with->alive[i];
}

// The index of an entity alive, 0 for any other.
static uint32_t find_entry(const world_saving *with, cog_entity entity) {
    bool is_there = entity.index < with->entry_count && cog_entity_equal(with->entries[entity.index].entity, entity);
    return is_there ? entity.index : 0;
}

// The field described as the next sibling, in the component that has the parent; NULL while none is.
static const cog_field *find_next_sibling_field(cog_component component) {
    cog_component_desc desc;
    if (!component || !ecs_component_get_desc(component, &desc)) return nullptr;
    for (uint32_t i = 0; i < desc.inspected_count; i++)
        if (desc.inspected[i].is_next_sibling) return &desc.inspected[i];
    return nullptr;
}

// Makes a root of one of the entities of each ring of parents.
static void open_rings(world_saving *with) {
    tree_entry *entries = with->entries;
    for (uint32_t i = 0; i < with->alive_count; i++) {
        uint32_t at = with->alive[i].index, below = 0;
        for (; at && !entries[at].walk; below = at, at = entries[at].parent) entries[at].walk = i + 1;
        if (at && entries[at].walk == i + 1) entries[below].parent = 0;
    }
}

// Reads whose child each entity is, and which sibling it names as the next.
static void read_links(world_saving *with) {
    cog_component component;
    const cog_field *parent_field = ecs_parent_field_get(&component);
    const cog_field *next_field = find_next_sibling_field(component);
    if (!parent_field) return;
    tree_entry *entries = with->entries;
    for (uint32_t i = 0; i < with->alive_count; i++) {
        tree_entry *entry = &entries[with->alive[i].index];
        const char *value = cog_record_value(ecs_entity_record(with->world, entry->entity), component);
        if (!value) continue;
        entry->is_in_tree = true;
        entry->parent = find_entry(with, *(const cog_entity *)(value + parent_field->offset));
        if (!next_field) continue;
        cog_entity next = *(const cog_entity *)(value + next_field->offset);
        entry->is_linked = next.index != 0;
        entry->linked_next = find_entry(with, next);
    }
    open_rings(with);
    for (uint32_t i = 0; i < with->alive_count; i++) {
        tree_entry *entry = &entries[with->alive[i].index], *next = &entries[entry->linked_next];
        if (!next->is_in_tree || next->parent != entry->parent) entry->linked_next = 0;
        else next->is_linked = next->is_named = true;
    }
}

// Puts the entity at index last among its parent's children.
static void place_entry(tree_entry *entries, uint32_t index) {
    tree_entry *entry = &entries[index], *parent = &entries[entry->parent];
    if (parent->last_child) entries[parent->last_child].next = index;
    else parent->first_child = index;
    parent->last_child = index;
    entry->is_placed = true;
}

// Puts every entity among its parent's children: those linked in their order, then the others of the tree and then what
// stands in none, as they were made.
static void place_all(world_saving *with) {
    tree_entry *entries = with->entries;
    for (uint32_t i = 0; i < with->alive_count; i++) {
        uint32_t at = with->alive[i].index;
        if (!entries[at].is_linked || entries[at].is_named) continue;
        for (; at && !entries[at].is_placed; at = entries[at].linked_next) place_entry(entries, at);
    }
    for (int is_in_tree = 1; is_in_tree >= 0; is_in_tree--)
        for (uint32_t i = 0; i < with->alive_count; i++) {
            uint32_t at = with->alive[i].index;
            if (!entries[at].is_placed && entries[at].is_in_tree == is_in_tree) place_entry(entries, at);
        }
}

// The one after at in tree order among those below top, past those below at where skips_below is set; 0 after the last.
static uint32_t find_next_below(const tree_entry *entries, uint32_t top, uint32_t at, bool skips_below) {
    if (!skips_below && entries[at].first_child) return entries[at].first_child;
    for (; at != top; at = entries[at].parent)
        if (entries[at].next) return entries[at].next;
    return 0;
}

// ---- what is saved

static bool is_unsaved(const world_saving *with, uint32_t index) {
    return with->unsaved &&
           cog_record_value(ecs_entity_record(with->world, with->entries[index].entity), with->unsaved);
}

// Numbers the entity at top and all below it, but for what is not saved.
static void number_entities(world_saving *with, uint32_t top) {
    for (uint32_t at = top; at;) {
        bool is_left_out = is_unsaved(with, at);
        if (!is_left_out) {
            with->saved[with->saved_count++] = at;
            with->entries[at].number = with->saved_count;
        }
        at = find_next_below(with->entries, top, at, is_left_out);
    }
}

// Numbers those listed and all below them, one below another where that one has it.
static void number_listed(world_saving *with, const cog_entity *entities, uint32_t count) {
    tree_entry *entries = with->entries;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = find_entry(with, entities[i]);
        if (index) entries[index].is_listed = true;
    }
    for (uint32_t at = find_next_below(entries, 0, 0, false); at; at = find_next_below(entries, 0, at, false)) {
        const tree_entry *parent = &entries[entries[at].parent];
        entries[at].is_below_listed = parent->is_listed || parent->is_below_listed;
        entries[at].is_left_out = parent->is_left_out || is_unsaved(with, at);
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = find_entry(with, entities[i]);
        const tree_entry *entry = &entries[index];
        if (index && !entry->is_below_listed && !entry->is_left_out && !entry->number) number_entities(with, index);
    }
}

// The number of an entity in the save, the parent's as the tree has it, which a ring of parents was opened for.
static uint64_t get_saved_number(const void *payload, const cog_field *field, cog_entity entity) {
    const world_saving *with = payload;
    uint32_t index = field->is_parent ? with->entries[with->current].parent : find_entry(with, entity);
    return with->entries[index].number;
}

// Writes the entity at with's current with what the game gave it.
static void write_current(const world_saving *with, cog_world world, ecs_entity_writing *writing) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    const tree_entry *entry = &with->entries[with->current];
    const ecs_record *record = ecs_entity_record(with->world, entry->entity);
    const cog_table *table = record->table;
    cog_component *components = COG_ARENA_ALLOC_ARRAY(arena, cog_component, table->component_count);
    const void **values = COG_ARENA_ALLOC_ARRAY(arena, const void *, table->component_count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < table->component_count; i++) {
        if (ecs_component_is_derived(world, entry->entity, table->components[i])) continue;
        components[count] = table->components[i];
        values[count++] = cog_record_value(record, table->components[i]);
    }
    ecs_entity_write_json(writing, entry->number, nullptr, components, values, count);
    core_api->arena_reset_to(arena, mark);
}

void cog_world_write_json(cog_json_writer *out, const char *name, cog_world world, const cog_world_writing *writing) {
    static const char call[] = "cog_world_write_json";
    world_saving with = {.world = ecs_world_use(world, call), .unsaved = writing ? writing->unsaved : 0};
    if (!with.world) return;
    uint32_t depth = out->depth;
    cog_json_writer_begin_array(out, name);
    if (out->depth == depth) return; // refused, saying why
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    list_alive(&with);
    read_links(&with);
    place_all(&with);
    if (writing && writing->entities)
        number_listed(&with, writing->entities, writing->entity_count);
    else
        for (uint32_t at = with.entries[0].first_child; at; at = with.entries[at].next) number_entities(&with, at);

    ecs_entity_writing entity_writing = {.call = call, .out = out, .get_number = get_saved_number, .payload = &with,
                                         .is_save = true, .time = (float)with.world->time};
    for (uint32_t i = 0; i < with.saved_count; i++) {
        with.current = with.saved[i];
        write_current(&with, world, &entity_writing);
    }
    cog_json_writer_end_array(out);
    core_api->arena_reset_to(arena, mark);
}
