// cog_world_write_json, a world's entities, or some with all below them, written as JSON in the form of a prefab's file
// (architecture.md, ECS, A world's save), in an object file of its own, for its callers alone. Each is written by
// entity_write_json.c.
//
// The whole world's tree is laid out first, whatever is asked for, by ecs/world_tree.c.

#include "ecs/builtin/ecs.h"
#include "ecs/world_tree.h"
#include "core/api.h"
#include "cog/json.h"

// What the save has of an entity, by its index in the world.
typedef struct saved_entry {
    uint32_t number; // 0 for one not in it
    bool is_listed, is_below_listed, is_left_out;
} saved_entry;

typedef struct world_saving {
    ecs_world *world;
    ecs_world_tree tree;
    saved_entry *entries;
    uint32_t *saved;      // the indices of those written, in order
    uint32_t saved_count;
    uint32_t current;     // the index of the one being written
    cog_component unsaved;
} world_saving;

// ---- what is saved

static bool is_unsaved(const world_saving *with, uint32_t index) {
    return with->unsaved &&
           cog_record_value(ecs_entity_record(with->world, with->tree.entries[index].entity), with->unsaved);
}

// Numbers the entity at top and all below it, but for what is not saved.
static void number_entities(world_saving *with, uint32_t top) {
    for (uint32_t at = top; at;) {
        bool is_left_out = is_unsaved(with, at);
        if (!is_left_out) {
            with->saved[with->saved_count++] = at;
            with->entries[at].number = with->saved_count;
        }
        at = ecs_world_tree_find_next_below(&with->tree, top, at, is_left_out);
    }
}

// Numbers those listed and all below them, one below another where that one has it.
static void number_listed(world_saving *with, const cog_entity *entities, uint32_t count) {
    const ecs_world_tree *tree = &with->tree;
    saved_entry *entries = with->entries;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = ecs_world_tree_find(tree, entities[i]);
        if (index) entries[index].is_listed = true;
    }
    for (uint32_t at = 0; (at = ecs_world_tree_find_next_below(tree, 0, at, false));) {
        const saved_entry *parent = &entries[tree->entries[at].parent];
        entries[at].is_below_listed = parent->is_listed || parent->is_below_listed;
        entries[at].is_left_out = parent->is_left_out || is_unsaved(with, at);
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = ecs_world_tree_find(tree, entities[i]);
        const saved_entry *entry = &entries[index];
        if (index && !entry->is_below_listed && !entry->is_left_out && !entry->number) number_entities(with, index);
    }
}

// The number of an entity in the save, the parent's as the tree has it, which a ring of parents was opened for.
static uint64_t get_saved_number(const void *payload, const cog_field *field, cog_entity entity) {
    const world_saving *with = payload;
    uint32_t index = field->is_parent ? with->tree.entries[with->current].parent
                                      : ecs_world_tree_find(&with->tree, entity);
    return with->entries[index].number;
}

// Writes the entity at with's current with what the game gave it.
static void write_current(const world_saving *with, cog_world world, ecs_entity_writing *writing) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    cog_entity entity = with->tree.entries[with->current].entity;
    const ecs_record *record = ecs_entity_record(with->world, entity);
    const cog_table *table = record->table;
    cog_component *components = COG_ARENA_ALLOC_ARRAY(arena, cog_component, table->component_count);
    const void **values = COG_ARENA_ALLOC_ARRAY(arena, const void *, table->component_count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < table->component_count; i++) {
        if (ecs_component_is_derived_unchecked(world, entity, table->components[i])) continue;
        components[count] = table->components[i];
        values[count++] = cog_record_value(record, table->components[i]);
    }
    ecs_entity_write_json(writing, with->entries[with->current].number, nullptr, components, values, count);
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
    with.tree = ecs_world_tree_read(&with.world->head, ecs_component_get_desc);
    with.entries =
        core_api->arena_alloc_zero(arena, with.tree.entry_count * sizeof *with.entries, alignof(saved_entry));
    with.saved = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, with.tree.alive_count + 1);
    if (writing && writing->entities)
        number_listed(&with, writing->entities, writing->entity_count);
    else
        for (uint32_t at = with.tree.entries[0].first_child; at; at = with.tree.entries[at].next)
            number_entities(&with, at);

    ecs_entity_writing entity_writing = {.call = call, .out = out, .get_number = get_saved_number, .payload = &with,
                                         .is_save = true, .time = (float)with.world->time};
    for (uint32_t i = 0; i < with.saved_count; i++) {
        with.current = with.saved[i];
        write_current(&with, world, &entity_writing);
    }
    cog_json_writer_end_array(out);
    core_api->arena_reset_to(arena, mark);
}
