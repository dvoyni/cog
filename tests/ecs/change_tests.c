// Adding, removing and setting components through a command buffer: rows moving between tables through their edges,
// values kept and given, values set in place, and commands on entities no longer alive dropped and counted.

#include "test.h"

#include "cog.h"
#include "ecs/ecs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cog_component score_component, speed_component, flag_component;

static void register_components(void) {
    if (score_component) return;
    score_component = ecs_api->component_register("change_score", sizeof(uint32_t));
    speed_component = ecs_api->component_register("change_speed", sizeof(float));
    flag_component = ecs_api->component_register("change_flag", 0);
}

// The value of an alive entity's component with data, NULL where it is not alive or lacks it.
static void *value_of(cog_world world, cog_entity entity, cog_component component) {
    ecs_record *record = ecs_entity_record(ecs_world_get(world, "test"), entity);
    if (!record || !record->table) return nullptr;
    uint8_t *column = ecs_chunk_column(record->table, record->chunk, component);
    return column ? column + record->row * ecs_component_size(component) : nullptr;
}

static uint32_t score_of(cog_world world, cog_entity entity) {
    uint32_t *score = value_of(world, entity, score_component);
    return score ? *score : UINT32_MAX;
}

static float speed_of(cog_world world, cog_entity entity) {
    float *speed = value_of(world, entity, speed_component);
    return speed ? *speed : -1;
}

static ecs_table *table_of(cog_world world, cog_entity entity) {
    return ecs_entity_record(ecs_world_get(world, "test"), entity)->table;
}

// Submits buffer and drains it; the number of commands dropped.
static uint32_t drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    return ecs_api->world_drain_buffers(world);
}

// count entities of a score each, i + 1, drained.
static void create_scored(cog_world world, uint32_t count, cog_entity *entities) {
    uint32_t *scores = malloc(count * sizeof *scores);
    for (uint32_t i = 0; i < count; i++) scores[i] = i + 1;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, &score_component, (const void *const[]){scores}, 1, entities);
    CHECK_EQ_UINT(0, drain(world, buffer));
    free(scores);
}

// Every row of table: rows 0..count-1 of each chunk, every chunk but its last full, each record naming its row.
static void check_rows(cog_world world, ecs_table *table, uint32_t expected) {
    ecs_world *stored = ecs_world_get(world, "test");
    uint32_t rows = 0;
    for (uint32_t i = 0; i < table->chunk_count; i++) {
        ecs_chunk *chunk = table->chunks[i];
        CHECK(chunk->count > 0);
        if (i + 1 < table->chunk_count) CHECK_EQ_UINT(table->capacity, chunk->count);
        for (uint32_t row = 0; row < chunk->count; row++) {
            ecs_record *record = ecs_entity_record(stored, ecs_chunk_ids(chunk)[row]);
            CHECK(record != nullptr);
            CHECK(record->table == table);
            CHECK(record->chunk == chunk);
            CHECK_EQ_UINT(row, record->row);
        }
        rows += chunk->count;
    }
    CHECK_EQ_UINT(expected, rows);
}

TEST(adding_a_component_to_a_hundred_entities_moves_them_to_one_new_table) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 100;
    cog_entity entities[count];
    create_scored(world, count, entities);
    ecs_table *scored = table_of(world, entities[0]);

    float speeds[count];
    for (uint32_t i = 0; i < count; i++) speeds[i] = (float)i * 0.5f;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, entities, count, speed_component, speeds);
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_table *moved = table_of(world, entities[0]);
    CHECK(moved != scored);
    CHECK_EQ_UINT(2, moved->component_count);
    for (uint32_t i = 0; i < count; i++) {
        CHECK(ecs_api->entity_is_alive(world, entities[i]));
        CHECK(table_of(world, entities[i]) == moved);
        CHECK_EQ_UINT(i + 1, score_of(world, entities[i]));
        CHECK(speed_of(world, entities[i]) == speeds[i]);
    }
    check_rows(world, moved, count);
    check_rows(world, scored, 0);
    CHECK_EQ_UINT(0, scored->chunk_count);
    ecs_api->world_destroy(world);
}

TEST(removing_it_moves_them_back_through_the_edges) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 100;
    cog_entity entities[count];
    create_scored(world, count, entities);
    ecs_table *scored = table_of(world, entities[0]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, entities, count, speed_component, nullptr);
    CHECK_EQ_UINT(0, drain(world, buffer));
    ecs_table *moved = table_of(world, entities[0]);
    CHECK(speed_of(world, entities[0]) == 0); // not given, zeroed

    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, entities, count, speed_component);
    CHECK_EQ_UINT(0, drain(world, buffer));
    for (uint32_t i = 0; i < count; i++) {
        CHECK(table_of(world, entities[i]) == scored);
        CHECK_EQ_UINT(i + 1, score_of(world, entities[i]));
        CHECK(value_of(world, entities[i], speed_component) == nullptr);
    }
    check_rows(world, scored, count);
    check_rows(world, moved, 0);

    // Both ways are cached on both tables, and no third table was made.
    CHECK_EQ_UINT(1, scored->edge_count);
    CHECK(scored->edges[0].component == speed_component);
    CHECK(scored->edges[0].add == moved);
    CHECK_EQ_UINT(1, moved->edge_count);
    CHECK(moved->edges[0].remove == scored);
    CHECK_EQ_UINT(2, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(setting_overwrites_values_in_place_without_moving) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create_scored(world, 3, entities);
    ecs_record before = *ecs_entity_record(ecs_world_get(world, "test"), entities[1]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set(buffer, &entities[1], 1, score_component, &(uint32_t){42});
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_record after = *ecs_entity_record(ecs_world_get(world, "test"), entities[1]);
    CHECK(after.table == before.table);
    CHECK(after.chunk == before.chunk);
    CHECK_EQ_UINT(before.row, after.row);
    CHECK_EQ_UINT(1, score_of(world, entities[0]));
    CHECK_EQ_UINT(42, score_of(world, entities[1]));
    CHECK_EQ_UINT(3, score_of(world, entities[2]));
    ecs_api->world_destroy(world);
}

TEST(adding_a_component_an_entity_has_keeps_its_value) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[2];
    create_scored(world, 2, entities);
    ecs_record before = *ecs_entity_record(ecs_world_get(world, "test"), entities[0]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, entities, 2, score_component, (uint32_t[]){7, 8});
    CHECK_EQ_UINT(0, drain(world, buffer)); // nothing done, nothing dropped

    ecs_record after = *ecs_entity_record(ecs_world_get(world, "test"), entities[0]);
    CHECK(after.table == before.table);
    CHECK(after.chunk == before.chunk);
    CHECK_EQ_UINT(before.row, after.row);
    CHECK_EQ_UINT(1, score_of(world, entities[0]));
    CHECK_EQ_UINT(2, score_of(world, entities[1]));
    CHECK_EQ_UINT(1, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(setting_or_adding_sets_a_component_an_entity_has_in_place) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[2];
    create_scored(world, 2, entities);
    ecs_record before = *ecs_entity_record(ecs_world_get(world, "test"), entities[1]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set_or_add(buffer, entities, 2, score_component, (uint32_t[]){7, 8});
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_record after = *ecs_entity_record(ecs_world_get(world, "test"), entities[1]);
    CHECK(after.table == before.table);
    CHECK(after.chunk == before.chunk);
    CHECK_EQ_UINT(before.row, after.row);
    CHECK_EQ_UINT(7, score_of(world, entities[0]));
    CHECK_EQ_UINT(8, score_of(world, entities[1]));
    CHECK_EQ_UINT(1, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(setting_or_adding_adds_a_component_an_entity_lacks_moving_its_row) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create_scored(world, 3, entities);
    ecs_table *scored = table_of(world, entities[0]);

    // The first gains speed by an addition; then set_or_add sets it there and adds it to the others.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entities[0], 1, speed_component, &(float){1});
    ecs_api->command_buffer_set_or_add(buffer, entities, 3, speed_component, (float[]){4, 5, 6});
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_table *moved = table_of(world, entities[0]);
    CHECK(moved != scored);
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(table_of(world, entities[i]) == moved);
        CHECK_EQ_UINT(i + 1, score_of(world, entities[i]));
        CHECK(speed_of(world, entities[i]) == (float)(i + 4));
    }
    check_rows(world, moved, 3);
    check_rows(world, scored, 0);

    // Dropped like any other command on an entity not alive.
    cog_entity stale;
    cog_command_buffer discarded = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(discarded, 1, &score_component, nullptr, 1, &stale);
    ecs_api->command_buffer_discard(discarded);
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set_or_add(buffer, (cog_entity[]){stale, {}}, 2, speed_component, nullptr);
    CHECK_EQ_UINT(2, drain(world, buffer));
    ecs_api->world_destroy(world);
}

TEST(removing_or_setting_a_component_an_entity_lacks_does_nothing) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[2];
    create_scored(world, 2, entities);
    ecs_record before = *ecs_entity_record(ecs_world_get(world, "test"), entities[0]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, entities, 2, speed_component);
    ecs_api->command_buffer_set(buffer, entities, 2, speed_component, (float[]){1, 2});
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_record after = *ecs_entity_record(ecs_world_get(world, "test"), entities[0]);
    CHECK(after.table == before.table);
    CHECK(after.chunk == before.chunk);
    CHECK_EQ_UINT(before.row, after.row);
    CHECK(value_of(world, entities[0], speed_component) == nullptr);
    CHECK_EQ_UINT(1, score_of(world, entities[0]));
    CHECK_EQ_UINT(2, score_of(world, entities[1]));
    CHECK_EQ_UINT(1, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(commands_on_entities_not_alive_are_dropped_and_counted) {
    register_components();
    cog_world world = ecs_api->world_create(), other = ecs_api->world_create();
    cog_entity alive[2];
    create_scored(world, 2, alive);

    // A discarded creation's ids are stale; a creation queued after this one is still only reserved when it runs.
    cog_entity stale;
    cog_command_buffer discarded = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(discarded, 1, &score_component, nullptr, 1, &stale);
    ecs_api->command_buffer_discard(discarded);
    cog_command_buffer changes = ecs_api->world_get_command_buffer(world);
    cog_command_buffer later = ecs_api->world_get_command_buffer(world);
    cog_entity reserved;
    ecs_api->command_buffer_create_entities(later, 1, &score_component, nullptr, 1, &reserved);
    cog_entity foreign;
    create_scored(other, 1, &foreign);

    cog_entity mixed[] = {alive[0], stale, {}, alive[1], reserved, foreign};
    ecs_api->command_buffer_add(changes, mixed, 6, speed_component, (float[]){1, 2, 3, 4, 5, 6});
    ecs_api->command_buffer_set(changes, mixed, 6, score_component, (uint32_t[]){10, 20, 30, 40, 50, 60});
    ecs_api->command_buffer_remove(changes, &stale, 1, speed_component);
    ecs_api->world_submit(world, changes);
    ecs_api->world_submit(world, later);
    CHECK_EQ_UINT(4 + 4 + 1, ecs_api->world_drain_buffers(world));

    CHECK(speed_of(world, alive[0]) == 1);
    CHECK(speed_of(world, alive[1]) == 4);
    CHECK_EQ_UINT(10, score_of(world, alive[0]));
    CHECK_EQ_UINT(40, score_of(world, alive[1]));
    CHECK(ecs_api->entity_is_alive(world, reserved)); // created after, untouched
    CHECK(value_of(world, reserved, speed_component) == nullptr);
    CHECK_EQ_UINT(0, score_of(world, reserved));
    CHECK_EQ_UINT(1, score_of(other, foreign));
    ecs_api->world_destroy(other);
    ecs_api->world_destroy(world);
}

TEST(a_change_applies_to_an_entity_created_earlier_in_its_buffer) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, (const void *const[]){&(uint32_t){5}}, 1, &entity);
    ecs_api->command_buffer_add(buffer, &entity, 1, speed_component, &(float){2.5f});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(5, score_of(world, entity));
    CHECK(speed_of(world, entity) == 2.5f);
    ecs_api->world_destroy(world);
}

TEST(a_row_leaving_is_filled_by_its_table_s_last_row) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create_scored(world, 3, entities);
    ecs_table *scored = table_of(world, entities[0]);
    ecs_chunk *chunk = scored->chunks[0];

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entities[0], 1, flag_component, nullptr);
    CHECK_EQ_UINT(0, drain(world, buffer));

    CHECK_EQ_UINT(2, chunk->count);
    CHECK(ecs_chunk_ids(chunk)[0].index == entities[2].index);
    CHECK_EQ_UINT(0, ecs_entity_record(ecs_world_get(world, "test"), entities[2])->row);
    CHECK_EQ_UINT(3, score_of(world, entities[2]));
    CHECK_EQ_UINT(2, score_of(world, entities[1]));
    CHECK_EQ_UINT(1, score_of(world, entities[0]));
    check_rows(world, scored, 2);
    ecs_api->world_destroy(world);
}

TEST(moving_half_of_three_thousand_rows_keeps_every_table_dense) {
    register_components();
    cog_world world = ecs_api->world_create();
    constexpr uint32_t count = 3000;
    cog_entity *entities = malloc(count * sizeof *entities);
    create_scored(world, count, entities);
    ecs_table *scored = table_of(world, entities[0]);
    CHECK_EQ_UINT(3, scored->chunk_count);

    // Every other entity, so rows leave both chunks.
    cog_entity *halves = malloc(count / 2 * sizeof *halves);
    float *speeds = malloc(count / 2 * sizeof *speeds);
    for (uint32_t i = 0; i < count / 2; i++) {
        halves[i] = entities[i * 2];
        speeds[i] = (float)i;
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, halves, count / 2, speed_component, speeds);
    CHECK_EQ_UINT(0, drain(world, buffer));

    ecs_table *moved = table_of(world, entities[0]);
    check_rows(world, scored, count / 2);
    check_rows(world, moved, count / 2);
    CHECK_EQ_UINT(2, scored->chunk_count); // the emptied one freed
    for (uint32_t i = 0; i < count; i++) {
        CHECK_EQ_UINT(i + 1, score_of(world, entities[i]));
        if (i % 2 == 0) CHECK(speed_of(world, entities[i]) == (float)(i / 2));
        else CHECK(table_of(world, entities[i]) == scored);
    }
    free(speeds);
    free(halves);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(a_tag_is_added_and_removed_without_a_column) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create_scored(world, 1, &entity);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entity, 1, flag_component, nullptr);
    CHECK_EQ_UINT(0, drain(world, buffer));
    ecs_table *flagged = table_of(world, entity);
    CHECK_EQ_UINT(2, flagged->component_count);
    CHECK(ecs_chunk_column(flagged, flagged->chunks[0], flag_component) == nullptr);
    CHECK_EQ_UINT(1, score_of(world, entity));

    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &entity, 1, flag_component);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(1, table_of(world, entity)->component_count);
    CHECK_EQ_UINT(1, score_of(world, entity));
    ecs_api->world_destroy(world);
}

TEST(removing_the_last_component_leaves_an_entity_of_none) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create_scored(world, 1, &entity);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &entity, 1, score_component);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(ecs_api->entity_is_alive(world, entity));
    CHECK_EQ_UINT(0, table_of(world, entity)->component_count);
    ecs_api->world_destroy(world);
}

TEST(an_addition_overflowing_a_chunk_is_left_undone) {
    static cog_component halves[2];
    if (!halves[0]) {
        halves[0] = ecs_api->component_register("change_first_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
        halves[1] = ecs_api->component_register("change_second_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
    }
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, &halves[0], nullptr, 1, &entity);
    CHECK_EQ_UINT(0, drain(world, buffer));
    ecs_table *before = table_of(world, entity);

    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entity, 1, halves[1], nullptr);
    char expected[160];
    snprintf(expected, sizeof expected,
             "ecs_api->world_drain_buffers: adding component %u to entity %u makes a row more than a chunk holds beside "
             "its id", halves[1], entity.index);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(table_of(world, entity) == before);
    ecs_api->world_destroy(world);
}

TEST(a_change_of_a_component_not_registered_is_refused) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_component missing = ecs_component_count() + 1;
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_add: component %u is not registered", missing);
    EXPECT_ERROR(expected);
    ecs_api->command_buffer_add(buffer, &(cog_entity){1, 1}, 1, missing, nullptr);
    EXPECT_ERROR("ecs_api->command_buffer_remove: entities is NULL for 2 entities");
    ecs_api->command_buffer_remove(buffer, nullptr, 2, missing);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world)); // nothing recorded, nothing dropped
    ecs_api->world_destroy(world);
}

TEST(commands_on_destroyed_entities_are_dropped_and_counted) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create_scored(world, 3, entities);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &entities[1], 1);
    ecs_api->command_buffer_add(buffer, entities, 3, speed_component, nullptr);
    ecs_api->command_buffer_set(buffer, entities, 3, score_component, (uint32_t[]){10, 20, 30});
    ecs_api->command_buffer_remove(buffer, &entities[1], 1, score_component);
    ecs_api->command_buffer_destroy_entities(buffer, &entities[1], 1);
    CHECK_EQ_UINT(4, drain(world, buffer));
    CHECK(!ecs_api->entity_is_alive(world, entities[1]));
    CHECK_EQ_UINT(10, score_of(world, entities[0]));
    CHECK_EQ_UINT(30, score_of(world, entities[2]));
    CHECK(speed_of(world, entities[2]) == 0);
    ecs_api->world_destroy(world);
}

TEST(shrinking_frees_an_emptied_table_the_edges_led_to) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_entity entity;
    create_scored(world, 1, &entity);

    // Through score and speed, then score, speed and flag, to score and flag, whose edge back leads to the second.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &entity, 1, speed_component, nullptr);
    ecs_api->command_buffer_add(buffer, &entity, 1, flag_component, nullptr);
    ecs_api->command_buffer_remove(buffer, &entity, 1, speed_component);
    CHECK_EQ_UINT(0, drain(world, buffer));
    ecs_table *flagged = table_of(world, entity);
    CHECK_EQ_UINT(4, stored->table_count);

    // Every table but the last is empty: shrinking frees them, and the last forgets its edge to one.
    ecs_api->world_shrink(world);
    CHECK_EQ_UINT(1, stored->table_count);
    CHECK(stored->tables[0] == flagged);
    CHECK_EQ_UINT(0, flagged->edge_count);

    // The ways out are made again: removing the flag and adding speed lead to new tables.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &entity, 1, flag_component);
    ecs_api->command_buffer_add(buffer, &entity, 1, speed_component, &(float){3});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(1, score_of(world, entity));
    CHECK(speed_of(world, entity) == 3);
    CHECK_EQ_UINT(2, table_of(world, entity)->component_count);
    ecs_api->world_destroy(world);
}
