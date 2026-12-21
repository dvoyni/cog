// ecs's published storage, read as a plugin over a world reads it: through cog/plugins/ecs.h's inline readers of a world's
// head, its records, tables and chunks, its stamps, and the calls that give the head, take a version and apply a buffer
// at once. Nothing here includes ecs's private header.

#include "test.h"

#include "cog.h"

#include <stdint.h>
#include <stdio.h>

typedef struct position {
    float x, y, z;
} position;

// The components, registered once for the process.
static cog_component position_component, health_component, tag_component, absent_component;

static void register_components(void) {
    if (position_component) return;
    position_component = ecs_api->component_register("layout_position", sizeof(position));
    health_component = ecs_api->component_register("layout_health", sizeof(uint32_t));
    tag_component = ecs_api->component_register("layout_tag", 0);
    absent_component = ecs_api->component_register("layout_absent", sizeof(uint32_t));
}

// Creates count entities, at most 4, of position, health and the tag, entity i at (i, 2i, 3i) of health i + 7, drained at once.
static void create(cog_world world, uint32_t count, cog_entity *entities) {
    position positions[4];
    uint32_t healths[4];
    for (uint32_t i = 0; i < count; i++) {
        positions[i] = (position){(float)i, (float)i * 2, (float)i * 3};
        healths[i] = i + 7;
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count,
                                            (cog_component[]){position_component, health_component, tag_component},
                                            (const void *const[]){positions, healths, nullptr}, 3, entities);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

TEST(an_entitys_record_gives_its_values_through_its_table) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create(world, 3, entities);
    const cog_world_head *head = ecs_api->world_head(world, "test");
    CHECK(head != nullptr);
    CHECK_EQ_PTR(head, ecs_api->world_head(world, "test")); // where it stays until the world is destroyed
    const cog_record *record = cog_world_record(head, entities[2]);
    CHECK(record != nullptr);
    CHECK(record->table != nullptr);
    const position *placed = cog_record_value(record, position_component);
    CHECK(placed != nullptr);
    CHECK_EQ_FLOAT(2, placed->x, 0);
    CHECK_EQ_FLOAT(6, placed->z, 0);
    CHECK_EQ_UINT(9, *(const uint32_t *)cog_record_value(record, health_component));
    // The same value through the table: its column in the chunk, at the row times the component's size.
    const cog_table *table = record->table;
    CHECK_EQ_UINT(sizeof(position), cog_table_size(table, position_component));
    const char *column = cog_table_column(table, record->chunk, position_component);
    CHECK_EQ_PTR(placed, column + (size_t)record->row * cog_table_size(table, position_component));
    CHECK_EQ_UINT(3, table->component_count);
    CHECK(cog_table_find(table, tag_component) < 3);
    // A tag's column is of size 0 at the chunk's block, which tells the entity has it; a component the table lacks has
    // no column, no value and no index.
    CHECK_EQ_UINT(0, cog_table_size(table, tag_component));
    CHECK_EQ_PTR(record->chunk, cog_table_column(table, record->chunk, tag_component));
    CHECK_EQ_PTR(record->chunk, cog_record_value(record, tag_component));
    CHECK_EQ_UINT(UINT32_MAX, cog_table_find(table, absent_component));
    CHECK_EQ_UINT(0, cog_table_size(table, absent_component));
    CHECK(cog_record_value(record, absent_component) == nullptr);
    CHECK(cog_record_value(nullptr, position_component) == nullptr);
    ecs_api->world_destroy(world);
}

TEST(a_record_is_none_for_0_a_destroyed_entity_and_another_worlds_and_unplaced_while_reserved) {
    register_components();
    cog_world world = ecs_api->world_create(), other = ecs_api->world_create();
    cog_entity entities[2], elsewhere;
    create(world, 2, entities);
    create(other, 1, &elsewhere);
    const cog_world_head *head = ecs_api->world_head(world, "test");
    CHECK(cog_world_record(head, (cog_entity){}) == nullptr);
    CHECK(cog_world_record(head, elsewhere) == nullptr);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &entities[0], 1);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(cog_world_record(head, entities[0]) == nullptr);
    CHECK(cog_world_record(head, entities[1]) != nullptr);
    // An id a buffer reserved has a record, not placed until a drain applies its creation.
    cog_entity reserved;
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &position_component, nullptr, 1, &reserved);
    const cog_record *record = cog_world_record(head, reserved);
    CHECK(record != nullptr);
    CHECK(record->table == nullptr);
    CHECK(cog_record_value(record, position_component) == nullptr);
    CHECK_EQ_UINT(0, cog_record_version(record, position_component));
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(other);
    ecs_api->world_destroy(world);
}

TEST(a_chunks_ids_are_its_rows_entities) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[4];
    create(world, 4, entities);
    cog_query query = ecs_api->query_create(world, &(cog_term){position_component, COG_TERM_READONLY}, 1);
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_UINT(4, chunks[0].count);
    bool all = true;
    for (uint32_t row = 0; row < 4; row++) all = all && cog_entity_equal(entities[row], cog_chunk_ids(&chunks[0])[row]);
    CHECK(all);
    CHECK(!cog_entity_equal(entities[0], entities[1]));
    CHECK(!cog_entity_equal(entities[0], (cog_entity){entities[0].index, entities[0].generation + 1}));
    // A chunk's block begins with its head, whose rows are the chunk's.
    CHECK_EQ_UINT(4, ((const cog_chunk_head *)chunks[0].base)->count);
    ecs_api->world_destroy(world);
}

TEST(a_stamp_of_a_plugins_own_at_a_version_it_took_is_a_change_to_a_query_walked_before) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, &entity);
    cog_query changed = ecs_api->query_create(world, &(cog_term){health_component, COG_TERM_CHANGED | COG_TERM_READONLY}, 1);
    uint32_t count;
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(1, count); // its first walk hands out all
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);
    const cog_world_head *head = ecs_api->world_head(world, "test");
    uint64_t version = ecs_api->world_take_version(world);
    CHECK(version > 0);
    CHECK_EQ_UINT(version, cog_world_version(head));
    const cog_record *record = cog_world_record(head, entity);
    CHECK(cog_record_version(record, health_component) < version);
    cog_record_stamp(record, health_component, version);
    CHECK_EQ_UINT(version, cog_record_version(record, health_component));
    CHECK_EQ_UINT(version, cog_chunk_version(record->table, record->chunk, health_component));
    // Never lowered; a component the table lacks is no stamp.
    cog_chunk_stamp(record->table, record->chunk, health_component, version - 1);
    cog_record_stamp(record, absent_component, version);
    CHECK_EQ_UINT(version, cog_record_version(record, health_component));
    CHECK_EQ_UINT(0, cog_record_version(record, absent_component));
    // The query walked before sees it once; the position's column is unstamped.
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(1, count);
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);
    CHECK(cog_record_version(record, position_component) < version);
    ecs_api->world_destroy(world);
}

TEST(a_buffer_applied_at_once_places_its_entities_leaving_the_queue_as_it_is_and_stays_taken) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity queued, applied;
    cog_command_buffer waiting = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(waiting, 1, &position_component, nullptr, 1, &queued);
    ecs_api->world_submit(world, waiting);
    cog_command_buffer own = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(own, 1, &health_component, nullptr, 1, &applied);
    CHECK_EQ_UINT(0, ecs_api->command_buffer_apply(own, "test"));
    CHECK(ecs_api->entity_is_alive(world, applied));
    CHECK(!ecs_api->entity_is_alive(world, queued));
    // Still taken, and emptied: it records and applies again, and a command on a dead entity is dropped.
    ecs_api->command_buffer_destroy_entities(own, &applied, 1);
    CHECK_EQ_UINT(0, ecs_api->command_buffer_apply(own, "test"));
    CHECK(!ecs_api->entity_is_alive(world, applied));
    ecs_api->command_buffer_add(own, &applied, 1, tag_component, nullptr);
    CHECK_EQ_UINT(1, ecs_api->command_buffer_apply(own, "test"));
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(ecs_api->entity_is_alive(world, queued));
    ecs_api->command_buffer_discard(own);
    ecs_api->world_destroy(world);
}

TEST(a_destroyed_worlds_head_version_and_buffers_are_none_failing_their_calls) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->world_destroy(world);
    CHECK(ecs_api->world_head((cog_world){}, "test") == nullptr); // silently
    CHECK(ecs_api->world_head(world, nullptr) == nullptr);        // silently
    char expected[128];
    snprintf(expected, sizeof expected, "test: world 0x%016llx is stale", (unsigned long long)world.id);
    EXPECT_ERROR(expected);
    CHECK(ecs_api->world_head(world, "test") == nullptr);
    snprintf(expected, sizeof expected, "ecs_api->world_take_version: world 0x%016llx is stale",
             (unsigned long long)world.id);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, ecs_api->world_take_version(world));
    snprintf(expected, sizeof expected, "test: command buffer 0x%016llx is stale", (unsigned long long)buffer.id);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, ecs_api->command_buffer_apply(buffer, "test"));
}
