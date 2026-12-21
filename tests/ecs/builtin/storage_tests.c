// Tables and chunks: entities created through a command buffer land in the table of their set, filling 16 KiB chunks
// whose columns sit at the same 64-byte-aligned offsets in each, as ecs's private header shows them.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct position {
    float x, y, z;
} position;

typedef struct health {
    uint16_t points;
} health;

// The components, registered once for the process.
static cog_component position_component, health_component, tag_component, largest_component;

static void register_components(void) {
    if (position_component) return;
    position_component = ecs_api->component_register("storage_position", sizeof(position));
    health_component = ecs_api->component_register("storage_health", sizeof(health));
    tag_component = ecs_api->component_register("storage_tag", 0);
    largest_component = ecs_api->component_register("storage_largest", ECS_COMPONENT_MAX_SIZE);
}

// Creates count entities of components with values, drained at once.
static void create(cog_world world, uint32_t count, const cog_component *components, const void *const *values,
                   uint32_t component_count, cog_entity *entities) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, components, values, component_count, entities);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

static uint32_t column_index(const ecs_table *table, cog_component component) {
    for (uint32_t i = 0; i < table->layout.component_count; i++) {
        if (table->layout.components[i] == component) return i;
    }
    return UINT32_MAX;
}

TEST(a_thousand_entities_fill_chunks_to_their_capacity) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 1000;
    position *positions = malloc(count * sizeof *positions);
    health *healths = malloc(count * sizeof *healths);
    for (uint32_t i = 0; i < count; i++) {
        positions[i] = (position){(float)i, (float)i * 2, (float)i * 3};
        healths[i] = (health){(uint16_t)(i + 7)};
    }
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, (cog_component[]){health_component, position_component},
           (const void *const[]){healths, positions}, 2, entities);

    ecs_world *stored = ecs_world_get(world, "test");
    CHECK_EQ_UINT(1, stored->table_count);
    ecs_table *table = stored->tables[0];
    // 22 bytes a row: 741 rows by bytes alone, 736 once each column is padded to 64 bytes.
    CHECK_EQ_UINT(736, table->layout.capacity);
    CHECK_EQ_UINT(2, table->chunk_count);
    CHECK_EQ_UINT(table->layout.capacity, table->chunks[0]->count);
    CHECK_EQ_UINT(count - table->layout.capacity, table->chunks[1]->count);

    uint32_t at_position = column_index(table, position_component);
    uint32_t at_health = column_index(table, health_component);
    uint32_t position_offset = table->layout.offsets[at_position], health_offset = table->layout.offsets[at_health];
    CHECK_EQ_UINT(0, position_offset % ECS_COLUMN_ALIGN);
    CHECK_EQ_UINT(0, health_offset % ECS_COLUMN_ALIGN);
    CHECK(position_offset >= ECS_CHUNK_HEADER_SIZE + table->layout.capacity * sizeof(cog_entity));
    CHECK(health_offset >= ECS_CHUNK_HEADER_SIZE + table->layout.capacity * sizeof(cog_entity));

    // Each chunk is a 64-byte-aligned block, its values at the table's offsets.
    bool all_found = true;
    for (uint32_t index = 0; index < table->chunk_count; index++) {
        ecs_chunk *chunk = table->chunks[index];
        CHECK_EQ_UINT(0, (uintptr_t)chunk % ECS_COLUMN_ALIGN);
        const position *chunk_positions = (const position *)((const char *)chunk + position_offset);
        const health *chunk_healths = (const health *)((const char *)chunk + health_offset);
        for (uint32_t row = 0; row < chunk->count; row++) {
            uint32_t i = index * table->layout.capacity + row;
            ecs_record *record = ecs_entity_record(stored, entities[i]);
            all_found = all_found && record && record->chunk == chunk && record->row == row &&
                        memcmp(&ecs_chunk_ids(chunk)[row], &entities[i], sizeof *entities) == 0 &&
                        memcmp(&chunk_positions[row], &positions[i], sizeof *positions) == 0 &&
                        chunk_healths[row].points == healths[i].points;
        }
    }
    CHECK(all_found);
    free(entities);
    free(healths);
    free(positions);
    ecs_api->world_destroy(world);
}

TEST(two_sets_land_in_two_tables) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity first, second, third;
    create(world, 1, (cog_component[]){position_component}, nullptr, 1, &first);
    create(world, 1, (cog_component[]){position_component, health_component}, nullptr, 2, &second);
    create(world, 1, (cog_component[]){health_component, position_component}, nullptr, 2, &third); // the same set

    ecs_world *stored = ecs_world_get(world, "test");
    CHECK_EQ_UINT(2, stored->table_count);
    ecs_table *alone = ecs_record_get_table(ecs_entity_record(stored, first));
    ecs_table *both = ecs_record_get_table(ecs_entity_record(stored, second));
    CHECK(alone != both);
    CHECK_EQ_PTR(both, ecs_record_get_table(ecs_entity_record(stored, third)));
    CHECK_EQ_UINT(1, alone->layout.component_count);
    CHECK_EQ_UINT(2, both->layout.component_count);
    CHECK(both->layout.components[0] < both->layout.components[1]);
    CHECK_EQ_UINT(2, both->chunks[0]->count);
    ecs_api->world_destroy(world);
}

TEST(a_tag_adds_no_column) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity untagged, tagged;
    create(world, 1, (cog_component[]){position_component}, nullptr, 1, &untagged);
    create(world, 1, (cog_component[]){position_component, tag_component}, nullptr, 2, &tagged);

    ecs_world *stored = ecs_world_get(world, "test");
    ecs_table *without = ecs_record_get_table(ecs_entity_record(stored, untagged));
    ecs_table *with = ecs_record_get_table(ecs_entity_record(stored, tagged));
    CHECK(without != with);
    CHECK_EQ_UINT(without->layout.capacity, with->layout.capacity);
    CHECK_EQ_UINT(0, with->layout.offsets[column_index(with, tag_component)]);
    CHECK_EQ_UINT(without->layout.offsets[0], with->layout.offsets[column_index(with, position_component)]);
    ecs_api->world_destroy(world);
}

TEST(an_entity_of_no_components_has_a_table) {
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, nullptr, nullptr, 0, &entity);
    CHECK(ecs_api->entity_is_alive(world, entity));
    ecs_table *table = ecs_record_get_table(ecs_entity_record(ecs_world_get(world, "test"), entity));
    CHECK_EQ_UINT(0, table->layout.component_count);
    CHECK_EQ_UINT((ECS_CHUNK_SIZE - ECS_CHUNK_HEADER_SIZE) / sizeof(cog_entity), table->layout.capacity);
    ecs_api->world_destroy(world);
}

TEST(the_largest_component_fits_one_row_beside_its_id) {
    register_components();
    CHECK(largest_component != 0);
    CHECK(ecs_row_fits(&largest_component, 1));
    EXPECT_ERROR("ecs_api->component_register: \"storage_too_large\"'s size 16257 is more than a chunk holds, 16256");
    CHECK_EQ_UINT(0, ecs_api->component_register("storage_too_large", ECS_COMPONENT_MAX_SIZE + 1));

    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create(world, 3, &largest_component, nullptr, 1, entities);
    ecs_table *table = ecs_record_get_table(ecs_entity_record(ecs_world_get(world, "test"), entities[2]));
    CHECK_EQ_UINT(1, table->layout.capacity);
    CHECK_EQ_UINT(3, table->chunk_count);
    CHECK_EQ_UINT(ECS_CHUNK_HEADER_SIZE + ECS_COLUMN_ALIGN, table->layout.offsets[0]);
    ecs_api->world_destroy(world);
}

TEST(tables_are_found_through_the_hash_as_they_grow) {
    // Every pair of tags of its own, more tables than the first buckets, each made once and found again.
    constexpr uint32_t tag_count = 15;
    static cog_component tags[tag_count];
    for (uint32_t i = 0; i < tag_count && !tags[i]; i++) {
        char name[32];
        snprintf(name, sizeof name, "storage_hashed_%u", i);
        tags[i] = ecs_api->component_register(name, 0);
    }
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    for (uint32_t first = 0; first < tag_count; first++) {
        for (uint32_t second = first + 1; second < tag_count; second++) {
            ecs_table_get(stored, (cog_component[]){tags[first], tags[second]}, 2);
        }
    }
    constexpr uint32_t pairs = tag_count * (tag_count - 1) / 2;
    CHECK_EQ_UINT(pairs, stored->table_count);
    CHECK(stored->bucket_count >= pairs);
    bool all_found = true;
    for (uint32_t i = 0; i < pairs; i++) {
        ecs_table *table = stored->tables[i];
        all_found = all_found && ecs_table_get(stored, table->layout.components, 2) == table;
    }
    CHECK(all_found);
    CHECK_EQ_UINT(pairs, stored->table_count);
    ecs_api->world_destroy(world);
}
