// Destroying entities: a destroyed row is filled by its table's last, its id goes stale, an emptied chunk goes to the
// world's pool and new chunks come from it, and ecs_api->world_shrink frees the pool and the empty tables, as ecs's
// private header shows them.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct position {
    float x, y, z;
} position;

typedef struct health {
    uint16_t points;
} health;

static cog_component position_component, health_component;

static void register_components(void) {
    if (position_component) return;
    position_component = ecs_api->component_register("destroy_position", sizeof(position));
    health_component = ecs_api->component_register("destroy_health", sizeof(health));
}

static position position_of_index(uint32_t i) {
    return (position){(float)i, (float)i * 2, (float)i * 3};
}

static health health_of_index(uint32_t i) {
    return (health){(uint16_t)(i + 7)};
}

// Creates count entities of position and health, the ith with position_of_index(i) and health_of_index(i), drained.
static void create(cog_world world, uint32_t count, cog_entity *entities) {
    position *positions = malloc(count * sizeof *positions);
    health *healths = malloc(count * sizeof *healths);
    for (uint32_t i = 0; i < count; i++) {
        positions[i] = position_of_index(i);
        healths[i] = health_of_index(i);
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, (cog_component[]){position_component, health_component},
                                            (const void *const[]){positions, healths}, 2, entities);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    free(healths);
    free(positions);
}

static void destroy(cog_world world, const cog_entity *entities, uint32_t count) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, entities, count);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

static void *column(ecs_table *table, ecs_chunk *chunk, cog_component component, uint32_t row) {
    for (uint32_t i = 0; i < table->layout.component_count; i++) {
        if (table->layout.components[i] == component) {
            return (char *)chunk + table->layout.offsets[i] + row * ecs_component_size(component);
        }
    }
    return nullptr;
}

// Whether the entity created ith is alive at the row its record names, holding its id and its values.
static bool intact(ecs_world *world, cog_entity entity, uint32_t i) {
    ecs_record *record = ecs_entity_record(world, entity);
    if (!record || !record->table || record->row >= record->chunk->count) return false;
    position expected_position = position_of_index(i);
    health expected_health = health_of_index(i);
    return memcmp(&ecs_chunk_ids(record->chunk)[record->row], &entity, sizeof entity) == 0 &&
           memcmp(column(ecs_record_get_table(record), record->chunk, position_component, record->row),
                  &expected_position, sizeof expected_position) == 0 &&
           memcmp(column(ecs_record_get_table(record), record->chunk, health_component, record->row), &expected_health,
                  sizeof expected_health) == 0;
}

TEST(destroying_a_middle_entity_moves_the_last_row_into_its_place) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_entity entities[5];
    create(world, 5, entities);
    ecs_table *table = ecs_record_get_table(ecs_entity_record(stored, entities[0]));

    destroy(world, &entities[2], 1);
    CHECK(!ecs_api->entity_is_alive(world, entities[2]));
    CHECK_EQ_UINT(4, table->chunks[0]->count);
    ecs_record *moved = ecs_entity_record(stored, entities[4]);
    CHECK_EQ_PTR(table->chunks[0], moved->chunk);
    CHECK_EQ_UINT(2, moved->row);
    for (uint32_t i = 0; i < 5; i++) {
        if (i != 2) CHECK(intact(stored, entities[i], i));
    }
    ecs_api->world_destroy(world);
}

TEST(destroying_across_chunks_keeps_every_survivor_intact) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    constexpr uint32_t count = 2000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, entities);
    ecs_table *table = ecs_record_get_table(ecs_entity_record(stored, entities[0]));
    CHECK_EQ_UINT(3, table->chunk_count);

    // Every third, the first chunk's rows filled from the last chunk's.
    cog_entity *destroyed = malloc(count * sizeof *destroyed);
    uint32_t destroyed_count = 0;
    for (uint32_t i = 0; i < count; i += 3) destroyed[destroyed_count++] = entities[i];
    destroy(world, destroyed, destroyed_count);

    bool all_intact = true;
    for (uint32_t i = 0; i < count; i++) {
        all_intact = all_intact && (i % 3 == 0 ? !ecs_api->entity_is_alive(world, entities[i]) : intact(stored, entities[i], i));
    }
    CHECK(all_intact);
    uint32_t live = count - destroyed_count, full = live / table->layout.capacity;
    CHECK_EQ_UINT(full + 1, table->chunk_count);
    for (uint32_t chunk = 0; chunk < full; chunk++) CHECK_EQ_UINT(table->layout.capacity, table->chunks[chunk]->count);
    CHECK_EQ_UINT(live % table->layout.capacity, table->chunks[full]->count);
    CHECK_EQ_UINT(1, stored->pooled_count);
    free(destroyed);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(destroying_a_table_s_entities_and_creating_as_many_again_allocates_no_new_chunk) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    constexpr uint32_t count = 1000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, entities);
    ecs_table *table = ecs_record_get_table(ecs_entity_record(stored, entities[0]));
    CHECK_EQ_UINT(2, table->chunk_count);
    ecs_chunk *chunks[] = {table->chunks[0], table->chunks[1]};

    destroy(world, entities, count);
    CHECK_EQ_UINT(0, table->chunk_count);
    CHECK_EQ_UINT(2, stored->pooled_count);
    CHECK_EQ_UINT(1, stored->table_count); // emptied, kept

    create(world, count, entities);
    CHECK_EQ_UINT(0, stored->pooled_count);
    CHECK_EQ_PTR(table, ecs_record_get_table(ecs_entity_record(stored, entities[0])));
    CHECK_EQ_UINT(2, table->chunk_count);
    // The pooled chunks, taken back in either order.
    CHECK((table->chunks[0] == chunks[0] && table->chunks[1] == chunks[1]) ||
          (table->chunks[0] == chunks[1] && table->chunks[1] == chunks[0]));
    bool all_intact = true;
    for (uint32_t i = 0; i < count; i++) all_intact = all_intact && intact(stored, entities[i], i);
    CHECK(all_intact);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(shrinking_frees_the_pool_and_empty_tables_moving_nothing_live) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    constexpr uint32_t count = 1000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create(world, count, entities);
    // A second table, emptied, and a chunk of the first pooled.
    cog_entity alone[3];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 3, &health_component, nullptr, 1, alone);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    destroy(world, alone, 3);
    ecs_table *table = ecs_record_get_table(ecs_entity_record(stored, entities[0]));
    uint32_t second_chunk = table->layout.capacity;
    destroy(world, &entities[second_chunk], count - second_chunk);
    CHECK_EQ_UINT(2, stored->pooled_count);
    CHECK_EQ_UINT(2, stored->table_count);

    ecs_record *records = malloc(second_chunk * sizeof *records);
    for (uint32_t i = 0; i < second_chunk; i++) records[i] = *ecs_entity_record(stored, entities[i]);
    ecs_api->world_shrink(world);
    CHECK_EQ_UINT(0, stored->pooled_count);
    CHECK_EQ_UINT(1, stored->table_count);
    CHECK_EQ_PTR(table, stored->tables[0]);
    CHECK_EQ_UINT(1, table->chunk_count);
    bool all_kept = true;
    for (uint32_t i = 0; i < second_chunk; i++) {
        all_kept = all_kept && memcmp(&records[i], ecs_entity_record(stored, entities[i]), sizeof *records) == 0 &&
                   intact(stored, entities[i], i);
    }
    CHECK(all_kept);

    // The hash still finds the table kept, and the emptied set gets a new one.
    CHECK_EQ_PTR(table, ecs_table_get(stored, table->layout.components, table->layout.component_count));
    ecs_table_get(stored, &health_component, 1);
    CHECK_EQ_UINT(2, stored->table_count);
    ecs_api->world_shrink(world); // the new table, empty, goes too
    CHECK_EQ_UINT(1, stored->table_count);
    free(records);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(a_destroyed_id_is_stale_and_its_index_reused_carries_a_new_generation) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity first;
    create(world, 1, &first);
    destroy(world, &first, 1);
    CHECK(!ecs_api->entity_is_alive(world, first));

    cog_entity second;
    create(world, 1, &second);
    CHECK_EQ_UINT(first.index, second.index);
    CHECK(first.generation != second.generation);
    CHECK(!ecs_api->entity_is_alive(world, first));
    CHECK(ecs_api->entity_is_alive(world, second));

    destroy(world, &first, 1); // stale: dropped, the reuser untouched
    CHECK(ecs_api->entity_is_alive(world, second));
    CHECK(intact(ecs_world_get(world, "test"), second, 0));
    ecs_api->world_destroy(world);
}

TEST(a_destruction_applies_in_recording_order) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entities[2];
    ecs_api->command_buffer_create_entities(buffer, 2, &health_component, nullptr, 1, entities);
    // Destroyed after its creation, and the other twice, the second dropped.
    ecs_api->command_buffer_destroy_entities(buffer, (cog_entity[]){entities[0], entities[1], entities[1]}, 3);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK(!ecs_api->entity_is_alive(world, entities[0]));
    CHECK(!ecs_api->entity_is_alive(world, entities[1]));
    CHECK_EQ_UINT(1, ecs_world_get(world, "test")->pooled_count);
    ecs_api->world_destroy(world);
}

TEST(destroying_null_entities_fails) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    EXPECT_ERROR("ecs_api->command_buffer_destroy_entities: entities is NULL for 2 entities");
    ecs_api->command_buffer_destroy_entities(buffer, nullptr, 2);
    ecs_api->command_buffer_destroy_entities(buffer, nullptr, 0); // nothing to destroy
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(world);
}
