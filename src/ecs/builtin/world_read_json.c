// cog_world_read_json, a save read into a world's command buffer (architecture.md, ECS, A world's save), in an object
// file of its own, for its callers alone. Its entities are read by entity_read_json.c, as a prefab's file's are.
//
// They are put together first in a world set aside, as a prefab's are as it closes. So one whose parent is not there is
// dropped there, with all below it, and a refusal frees that world, the one given never touched. What is left goes into
// the buffer a table at a time, which a drain appends whole, each entity reserved in the order it was read, which
// siblings keep.

#include "ecs/builtin/entity_read_json.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

static const char call[] = "cog_world_read_json";

// Whether a prefab that the save copies in is not there yet. Each such one starts loading.
static bool is_waiting(const ecs_entities_reading *reading) {
    bool is_pending = false;
    for (uint32_t i = 0; i < reading->count; i++) {
        const char *id = reading->entities[i].prefab;
        if (id && ecs_prefab_get_own_state(ecs_prefab_get(id), call) == COG_RESOURCE_PENDING) is_pending = true;
    }
    return is_pending;
}

// ---- the world aside

static ecs_world *make_world_aside(void) {
    ecs_world *aside = ecs_world_make();
    aside->records_prefab = true;
    aside->has_ages = true;
    return aside;
}

// The id of the entity at an index of the world aside; {0} for none.
static cog_entity get_entity(const ecs_world *aside, uint32_t index) {
    const ecs_record *record = &aside->head.pages[index / ECS_PAGE_RECORDS][index % ECS_PAGE_RECORDS];
    return record->table ? (cog_entity){index, record->generation} : (cog_entity){};
}

static bool has_unnumbered_parent(const ecs_entities_reading *reading) {
    for (uint32_t i = 0; i < reading->count; i++)
        if (reading->entities[i].parent == ECS_UNNUMBERED_PARENT) return true;
    return false;
}

// Fails in where parents go round through an entity of a copy that the save does not number.
static void check_rounds(const ecs_entities_reading *reading, ecs_world *aside, cog_json *in) {
    if (!has_unnumbered_parent(reading)) return;
    cog_component component;
    const cog_field *field = ecs_parent_field_get(&component);
    uint32_t index_count = aside->head.next_index;
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t *parents = core_api->arena_alloc_zero(arena, index_count * sizeof *parents, alignof(uint32_t));
    for (uint32_t i = 1; i < index_count; i++) {
        const uint8_t *value = cog_record_value(ecs_entity_record(aside, get_entity(aside, i)), component);
        if (value) parents[i] = ((const cog_entity *)(value + field->offset))->index;
    }
    // By index, the entity whose climb first passed it.
    uint32_t *climbed = core_api->arena_alloc_zero(arena, index_count * sizeof *climbed, alignof(uint32_t));
    for (uint32_t i = 1; i < index_count; i++) {
        uint32_t at = i;
        for (; at && !climbed[at]; at = parents[at]) climbed[at] = i;
        if (!at || climbed[at] != i) continue;
        while (!reading->recorded_places[at]) at = parents[at]; // the save gave one of them its parent
        uint32_t place = reading->recorded_places[at] - 1;
        ecs_entities_open_at(reading, place, in);
        cog_json_fail(in, "entity %" PRIu64 " is below itself: its parents go round", reading->entities[place].number);
        return;
    }
}

// Destroys what was made in place for the entities dropped.
static void drop_unused_resources(ecs_save_reading *save, ecs_world *aside) {
    for (uint32_t i = 0; i < save->made_count; i++)
        if (!ecs_entity_record(aside, save->made[i].entity))
            core_api->resource_destroy(save->made[i].resource, nullptr, nullptr);
}

// ---- recording

// Records the rows of a table of the world aside, which their own strings leave. ids has their ids by those they had.
static void record_table(cog_command_buffer buffer, ecs_table *table, const cog_entity *ids) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < table->chunk_count; i++) count += table->chunks[i]->count;
    if (!count) return;
    cog_entity *entities;
    uint8_t *values = ecs_command_buffer_add_rows(buffer, table, count, &entities);
    for (uint32_t i = 0; i < table->chunk_count; i++)
        for (uint32_t row = 0; row < table->chunks[i]->count; row++)
            *entities++ = ids[ecs_chunk_ids(table->chunks[i])[row].index];
    for (uint32_t column = 0; column < table->layout.component_count; column++) {
        size_t size = table->layout.sizes[column];
        uint8_t *value = values;
        for (uint32_t i = 0; i < table->chunk_count; i++) {
            const ecs_chunk *chunk = table->chunks[i];
            memcpy(values, (const uint8_t *)chunk + table->layout.offsets[column], chunk->count * size);
            values += chunk->count * size;
        }
        uint32_t field_count;
        const ecs_field_item *fields =
            ecs_component_get_items(table->layout.components[column], ECS_LISTED_ENTITIES, &field_count);
        for (uint32_t row = 0; field_count && row < count; row++, value += size)
            for (uint32_t i = 0; i < field_count; i++) {
                cog_entity named; // one of the world aside, or none, at index 0
                memcpy(&named, value + fields[i].offset, sizeof named);
                memcpy(value + fields[i].offset, &ids[named.index], sizeof named);
            }
    }
    table->has_own_strings = false;
}

// Records every entity of the world aside into a buffer of world, and leads the save's to their ids there.
static cog_command_buffer record_world(ecs_entities_reading *reading, ecs_world *aside, ecs_world *world) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t index_count = aside->head.next_index, count = 0;
    cog_entity *reserved = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, index_count);
    cog_entity *ids = core_api->arena_alloc_zero(arena, index_count * sizeof *ids, alignof(cog_entity));
    for (uint32_t i = 1; i < index_count; i++) count += get_entity(aside, i).index != 0;
    ecs_entities_reserve(world, reserved, count);
    for (uint32_t i = 1; i < index_count; i++)
        if (get_entity(aside, i).index) ids[i] = *reserved++;
    cog_command_buffer buffer = ecs_command_buffer_take(world);
    for (uint32_t i = 0; i < aside->table_count; i++) record_table(buffer, aside->tables[i], ids);
    for (uint32_t i = 0; i < reading->count; i++) {
        ecs_file_entity *entity = &reading->entities[i];
        entity->entity = entity->parent == ECS_LOST_PARENT ? (cog_entity){} : ids[entity->entity.index];
    }
    return buffer;
}

// Reads the entities of a save whose numbers are read, the prefabs it copies in there or failed, into a buffer of
// world; {0}, where in fails, with nothing of them left but what was made in place.
static cog_command_buffer read_entities(ecs_entities_reading *reading, cog_json *in, ecs_world *world) {
    ecs_world *aside = make_world_aside();
    reading->buffer = ecs_command_buffer_take(aside);
    ecs_entities_record(reading, in);
    if (in->problem[0]) {
        ecs_command_buffer_discard(reading->buffer); // with the world aside
        return (cog_command_buffer){};
    }
    const char *const *names; // of which a world has none
    ecs_command_buffer_close(reading->buffer, call, &names);
    if (reading->has_lost) ecs_world_drop_lost(aside);
    check_rounds(reading, aside, in);
    cog_command_buffer buffer = {};
    if (!in->problem[0]) {
        if (reading->has_lost) drop_unused_resources(reading->save, aside);
        buffer = record_world(reading, aside, world);
    }
    ecs_world_free(aside);
    return buffer;
}

// Gives recording the ids of those with no parent, in the thread's arena.
static void list_roots(const ecs_entities_reading *reading, cog_world_recording *recording) {
    cog_entity *roots = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_entity, reading->count);
    for (uint32_t i = 0; i < reading->count; i++)
        if (reading->entities[i].parent == ECS_NO_PARENT) roots[recording->root_count++] = reading->entities[i].entity;
    recording->roots = roots;
}

cog_world_recording cog_world_read_json(cog_world handle, cog_json *in) {
    cog_world_recording recording = {.state = COG_RESOURCE_FAILED};
    ecs_world *world = ecs_world_get(handle, call);
    if (!world) {
        cog_json_fail(in, "there is no world to read it into");
        return recording;
    }
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    ecs_save_reading save = {};
    ecs_entities_reading reading;
    ecs_entities_begin(&reading, call, in, (cog_resource){}, &save);
    ecs_entities_read_identities(&reading, in);
    if (!in->problem[0]) ecs_entities_find_places(&reading, in);
    if (!in->problem[0] && is_waiting(&reading)) recording.state = COG_RESOURCE_PENDING;
    else if (!in->problem[0]) recording.buffer = read_entities(&reading, in, world);
    core_api->arena_reset_to(arena, mark);

    if (recording.buffer.id) {
        recording.state = COG_RESOURCE_READY;
        list_roots(&reading, &recording);
    } else if (in->problem[0]) {
        ecs_save_drop_made(&save, 0);
        core_api->fail_at_call(call, "%s", in->problem);
    }
    core_api->free(save.made);
    core_api->free(reading.entities);
    return recording;
}
