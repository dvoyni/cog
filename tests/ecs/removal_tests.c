// Removal queries: a query of a COG_TERM_REMOVED term buffering the rows that lose its component at a drain, destroyed
// or not, with their ids and its terms' last values, handed out as ordinary chunks and then emptied, each query at its
// own pace.

#include "test.h"

#include "cog.h"
#include "ecs/ecs.h"

#include <stdlib.h>

static cog_component health_component, armour_component, poisoned_component;

static void register_components(void) {
    if (health_component) return;
    health_component = ecs_api->component_register("removal_health", sizeof(uint32_t));
    armour_component = ecs_api->component_register("removal_armour", sizeof(uint64_t));
    poisoned_component = ecs_api->component_register("removal_poisoned", 0);
}

static void drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

// count entities of health 100 + i, with an armour of 1000 + i where armoured, drained.
static void create(cog_world world, uint32_t count, bool armoured, cog_entity *entities) {
    uint32_t *health = malloc(count * sizeof *health);
    uint64_t *armour = malloc(count * sizeof *armour);
    for (uint32_t i = 0; i < count; i++) {
        health[i] = 100 + i;
        armour[i] = 1000 + i;
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, (cog_component[]){health_component, armour_component},
                                            (const void *const[]){health, armour}, armoured ? 2 : 1, entities);
    drain(world, buffer);
    free(health);
    free(armour);
}

static void destroy(cog_world world, const cog_entity *entities, uint32_t count) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, entities, count);
    drain(world, buffer);
}

static void remove_component(cog_world world, const cog_entity *entities, uint32_t count, cog_component component) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, entities, count, component);
    drain(world, buffer);
}

// The rows query's next call hands out: their ids and the value of its term 0, a uint32_t, in hand-out order.
static uint32_t rows_of(cog_query query, cog_entity *ids, uint32_t *values, uint32_t capacity) {
    uint32_t chunk_count, rows = 0;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t at = 0; at < chunk_count; at++) {
        const cog_entity *column_ids = (const cog_entity *)((char *)chunks[at].base + chunks[at].offsets[0]);
        const uint32_t *column = cog_chunk_column(&chunks[at], 0);
        for (uint32_t row = 0; row < chunks[at].count; row++, rows++) {
            if (rows >= capacity) continue;
            ids[rows] = column_ids[row];
            values[rows] = column[row];
        }
    }
    return rows;
}

// Whether ids and values hold exactly the expected entities with their values, in any order.
static bool holds(const cog_entity *ids, const uint32_t *values, uint32_t count, const cog_entity *expected,
                  const uint32_t *expected_values, uint32_t expected_count) {
    if (count != expected_count) return false;
    for (uint32_t i = 0; i < expected_count; i++) {
        bool found = false;
        for (uint32_t at = 0; at < count; at++) {
            found |= ids[at].index == expected[i].index && ids[at].generation == expected[i].generation &&
                     values[at] == expected_values[i];
        }
        if (!found) return false;
    }
    return true;
}

TEST(destroying_three_entities_hands_a_removal_query_their_ids_and_last_values_once) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[10];
    create(world, 10, false, entities);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    CHECK_EQ_UINT(0, rows_of(query, nullptr, nullptr, 0));

    cog_entity gone[3] = {entities[2], entities[5], entities[9]};
    destroy(world, gone, 3);
    cog_entity ids[16];
    uint32_t values[16];
    uint32_t rows = rows_of(query, ids, values, 16);
    CHECK(holds(ids, values, rows, gone, (uint32_t[]){102, 105, 109}, 3));
    CHECK_EQ_UINT(0, rows_of(query, ids, values, 16));
    ecs_api->world_destroy(world);
}

TEST(a_removal_query_hands_out_chunks_laid_out_as_its_terms_through_the_private_header) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[2];
    create(world, 2, true, entities);
    cog_query query = ecs_api->query_create(
        world, (cog_term[]){{armour_component, COG_TERM_OPTIONAL}, {health_component, COG_TERM_REMOVED}}, 2);
    destroy(world, entities, 2);

    // Its buffer, read where ecs reads it, holds both rows before any walk.
    const ecs_removals *removals = ecs_query_removals(query);
    CHECK(removals != nullptr);
    uint32_t buffered = 0;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        for (uint32_t at = 0; at < removals->groups[group].used; at++) {
            buffered += removals->groups[group].chunks[at]->count;
        }
    }
    CHECK_EQ_UINT(2, buffered);

    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_UINT(2, chunks[0].count);
    CHECK_EQ_UINT(0, (uintptr_t)chunks[0].base % ECS_COLUMN_ALIGN);
    CHECK_EQ_UINT(ECS_CHUNK_HEADER_SIZE, chunks[0].offsets[0]);
    CHECK_EQ_UINT(0, chunks[0].offsets[1] % ECS_COLUMN_ALIGN);
    CHECK_EQ_UINT(0, chunks[0].offsets[2] % ECS_COLUMN_ALIGN);
    const uint64_t *armour = cog_chunk_column(&chunks[0], 0);
    const uint32_t *health = cog_chunk_column(&chunks[0], 1);
    const cog_entity *ids = (const cog_entity *)((char *)chunks[0].base + chunks[0].offsets[0]);
    for (uint32_t row = 0; row < 2; row++) {
        uint32_t i = ids[row].index == entities[0].index ? 0 : 1;
        CHECK_EQ_UINT(entities[i].generation, ids[row].generation);
        CHECK_EQ_UINT(1000 + i, armour[row]);
        CHECK_EQ_UINT(100 + i, health[row]);
    }
    ecs_api->world_destroy(world);
}

TEST(an_optional_term_a_removed_row_lacked_has_no_column) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity armoured, bare;
    create(world, 1, true, &armoured);
    create(world, 1, false, &bare);
    cog_query query = ecs_api->query_create(
        world, (cog_term[]){{health_component, COG_TERM_REMOVED}, {armour_component, COG_TERM_OPTIONAL}}, 2);
    destroy(world, (cog_entity[]){armoured, bare}, 2);

    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    CHECK_EQ_UINT(2, count);
    for (uint32_t at = 0; at < count; at++) {
        CHECK_EQ_UINT(1, chunks[at].count);
        const cog_entity *ids = (const cog_entity *)((char *)chunks[at].base + chunks[at].offsets[0]);
        const uint64_t *armour = cog_chunk_column(&chunks[at], 1);
        if (ids[0].index == armoured.index) CHECK(armour && armour[0] == 1000);
        else CHECK(armour == nullptr);
    }
    ecs_api->world_destroy(world);
}

TEST(removing_the_component_is_seen_as_destroying_is_and_adding_another_is_not) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[4];
    create(world, 4, true, entities);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, entities, 4, poisoned_component, nullptr);
    drain(world, buffer);
    remove_component(world, entities, 4, armour_component);
    cog_entity ids[8];
    uint32_t values[8];
    CHECK_EQ_UINT(0, rows_of(query, ids, values, 8));

    remove_component(world, (cog_entity[]){entities[1], entities[3]}, 2, health_component);
    uint32_t rows = rows_of(query, ids, values, 8);
    CHECK(holds(ids, values, rows, (cog_entity[]){entities[1], entities[3]}, (uint32_t[]){101, 103}, 2));
    CHECK_EQ_UINT(0, rows_of(query, ids, values, 8));

    // The entities still live, without it.
    CHECK(ecs_api->entity_read(world, entities[1], health_component) == nullptr);
    CHECK(ecs_api->entity_read(world, entities[0], health_component) != nullptr);
    ecs_api->world_destroy(world);
}

TEST(two_removal_queries_on_one_component_each_see_every_removal_at_their_own_pace) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[6];
    create(world, 6, false, entities);
    cog_query eager = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    cog_query lazy = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    cog_entity ids[8];
    uint32_t values[8];

    destroy(world, &entities[0], 1);
    uint32_t rows = rows_of(eager, ids, values, 8);
    CHECK(holds(ids, values, rows, &entities[0], (uint32_t[]){100}, 1));
    remove_component(world, &entities[1], 1, health_component);
    rows = rows_of(eager, ids, values, 8);
    CHECK(holds(ids, values, rows, &entities[1], (uint32_t[]){101}, 1));
    destroy(world, &entities[2], 1);
    destroy(world, &entities[3], 1);
    rows = rows_of(eager, ids, values, 8);
    CHECK(holds(ids, values, rows, &entities[2], (uint32_t[]){102, 103}, 2));

    // The lazy one, walked once after four drains, sees all four.
    rows = rows_of(lazy, ids, values, 8);
    CHECK(holds(ids, values, rows, entities, (uint32_t[]){100, 101, 102, 103}, 4));
    CHECK_EQ_UINT(0, rows_of(lazy, ids, values, 8));
    CHECK_EQ_UINT(0, rows_of(eager, ids, values, 8));
    ecs_api->world_destroy(world);
}

TEST(rows_that_did_not_match_a_removal_query_s_other_terms_are_not_buffered) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity armoured[2], bare[2];
    create(world, 2, true, armoured);
    create(world, 2, false, bare);
    cog_query with_armour =
        ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}, {armour_component, 0}}, 2);
    cog_query without_armour = ecs_api->query_create(
        world, (cog_term[]){{health_component, COG_TERM_REMOVED}, {armour_component, COG_TERM_WITHOUT}}, 2);
    destroy(world, (cog_entity[]){armoured[0], bare[0]}, 2);
    remove_component(world, (cog_entity[]){armoured[1], bare[1]}, 2, health_component);

    cog_entity ids[8];
    uint32_t values[8];
    uint32_t rows = rows_of(with_armour, ids, values, 8);
    CHECK(holds(ids, values, rows, armoured, (uint32_t[]){100, 101}, 2));
    rows = rows_of(without_armour, ids, values, 8);
    CHECK(holds(ids, values, rows, bare, (uint32_t[]){100, 101}, 2));
    ecs_api->world_destroy(world);
}

TEST(a_removal_query_ignores_changed_and_its_buffer_fills_many_chunks) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity *entities = malloc(5000 * sizeof *entities);
    create(world, 5000, true, entities);
    cog_query query = ecs_api->query_create(
        world, (cog_term[]){{health_component, COG_TERM_REMOVED | COG_TERM_CHANGED}, {armour_component, 0}}, 2);
    destroy(world, entities, 5000);

    uint32_t count, rows = 0;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    CHECK(count > 1);
    uint64_t sum = 0;
    for (uint32_t at = 0; at < count; at++) {
        const uint32_t *health = cog_chunk_column(&chunks[at], 0);
        for (uint32_t row = 0; row < chunks[at].count; row++) sum += health[row];
        rows += chunks[at].count;
    }
    CHECK_EQ_UINT(5000, rows);
    CHECK_EQ_UINT(5000ull * 100 + 4999ull * 5000 / 2, sum);
    ecs_api->query_chunks(query, &count);
    CHECK_EQ_UINT(0, count);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(a_removal_query_destroyed_or_outliving_a_shrunk_table_leaves_removals_working) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create(world, 3, true, entities);
    cog_query dropped = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    cog_query kept = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    destroy(world, &entities[0], 1);
    ecs_api->query_destroy(dropped);
    destroy(world, &entities[1], 1);
    // The emptied table is freed while its row waits in kept's buffer.
    destroy(world, &entities[2], 1);
    ecs_api->world_shrink(world);

    cog_entity ids[4];
    uint32_t values[4];
    uint32_t rows = rows_of(kept, ids, values, 4);
    CHECK(holds(ids, values, rows, entities, (uint32_t[]){100, 101, 102}, 3));
    cog_entity again;
    create(world, 1, true, &again);
    destroy(world, &again, 1);
    rows = rows_of(kept, ids, values, 4);
    CHECK(holds(ids, values, rows, &again, (uint32_t[]){100}, 1));
    ecs_api->world_destroy(world);
}

TEST(a_removal_query_whose_terms_do_not_fit_one_chunk_s_row_is_refused) {
    register_components();
    static cog_component large_component, larger_component;
    if (!large_component) {
        large_component = ecs_api->component_register("removal_large", 8000);
        larger_component = ecs_api->component_register("removal_larger", 9000);
    }
    cog_world world = ecs_api->world_create();
    EXPECT_ERROR("ecs_api->query_create: the 2 terms' row is more than a chunk holds beside its id");
    cog_query refused = ecs_api->query_create(
        world, (cog_term[]){{large_component, COG_TERM_REMOVED}, {larger_component, COG_TERM_OPTIONAL}}, 2);
    CHECK_EQ_UINT(0, refused.id);
    // Excluding the second leaves a row that fits.
    cog_query kept = ecs_api->query_create(
        world, (cog_term[]){{large_component, COG_TERM_REMOVED}, {larger_component, COG_TERM_WITHOUT}}, 2);
    CHECK(kept.id != 0);
    ecs_api->world_destroy(world);
}

TEST(ecs_code_reads_departed_rows_last_values_through_the_private_header_and_empties_them) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entities[3];
    create(world, 3, false, entities);
    cog_query query = ecs_api->query_create(world, (cog_term[]){{health_component, COG_TERM_REMOVED}}, 1);
    destroy(world, &entities[0], 1);
    remove_component(world, &entities[2], 1, health_component);

    ecs_removals *removals = ecs_query_removals(query);
    cog_entity ids[4];
    uint32_t values[4], rows = 0;
    for (uint32_t group = 0; group < removals->group_count; group++) {
        const ecs_removal_group *read = &removals->groups[group];
        for (uint32_t at = 0; at < read->used; at++) {
            const uint32_t *health = (const uint32_t *)((char *)read->chunks[at] + read->offsets[1]);
            for (uint32_t row = 0; row < read->chunks[at]->count && rows < 4; row++, rows++) {
                ids[rows] = ecs_chunk_ids(read->chunks[at])[row];
                values[rows] = health[row];
            }
        }
    }
    CHECK(holds(ids, values, rows, (cog_entity[]){entities[0], entities[2]}, (uint32_t[]){100, 102}, 2));
    ecs_removals_empty(removals);
    CHECK_EQ_UINT(0, rows_of(query, ids, values, 4));
    ecs_api->world_destroy(world);
}
