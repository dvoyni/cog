// Adding several components at once, ecs_api->command_buffer_add_components: what an addition of each component gives,
// each row moved once, whole tables together where the entities given are all a table's rows in order.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cog_component score_component, speed_component, weight_component, flag_component, side_component, apart_component;

static void register_components(void) {
    if (score_component) return;
    score_component = ecs_api->component_register("addition_score", sizeof(uint32_t));
    speed_component = ecs_api->component_register("addition_speed", sizeof(float));
    weight_component = ecs_api->component_register("addition_weight", sizeof(uint64_t));
    flag_component = ecs_api->component_register("addition_flag", 0);
    side_component = ecs_api->component_register("addition_side", 0);
    apart_component = ecs_api->component_register("addition_apart", 0);
}

static ecs_record *record_get(cog_world world, cog_entity entity) {
    return ecs_entity_record(ecs_world_get(world, "test"), entity);
}

static uint32_t drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    return ecs_api->world_drain_buffers(world);
}

// Creates count entities of components, zeroed but for their first, given values, drained at once.
static void create(cog_world world, uint32_t count, const cog_component *components, uint32_t component_count,
                   const void *values, cog_entity *entities) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, count, components,
                                            (const void *const[]){values, nullptr, nullptr, nullptr, nullptr},
                                            component_count, entities);
    CHECK_EQ_UINT(0, drain(world, buffer));
}

// The entities of the test below: some with speed already; then three chunks of a score alone, given all in order; one
// never alive; some of another table, every other one of them given; and some that have every component added.
enum { FAST = 3, SCORED = 3000, SIDE = 100, APART = 2, ENTITIES = FAST + SCORED + SIDE + APART };
enum { GIVEN = FAST + SCORED + 1 + SIDE / 2 + APART + 1 };

// What an entity holds, and which observers' queries handed its row out.
typedef struct outcome {
    uint32_t score, components, changed, removed;
    uint64_t weight;
    float speed;
} outcome;

// Marks in outcomes, by the index an entity's score gives, the rows query hands out.
static void mark_handed_out(cog_query query, outcome *outcomes, size_t mark_offset, uint32_t mark) {
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const uint32_t *scores = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            *(uint32_t *)((char *)&outcomes[scores[row]] + mark_offset) |= mark;
        }
    }
}

// Adds weight, flag and speed to the entities, by one command or by one for each, in a world of its own.
static void run_additions(bool at_once, outcome *outcomes) {
    const cog_component observed[] = {score_component, speed_component, weight_component, flag_component};
    cog_world world = ecs_api->world_create();
    cog_entity *entities = malloc(ENTITIES * sizeof *entities), *given = malloc(GIVEN * sizeof *given);
    uint32_t *scores = malloc(ENTITIES * sizeof *scores);
    for (uint32_t i = 0; i < ENTITIES; i++) scores[i] = i;
    cog_entity *scored = entities + FAST, *side = scored + SCORED, *apart = side + SIDE;
    create(world, FAST, (cog_component[]){score_component, speed_component}, 2, scores, entities);
    create(world, SCORED, &score_component, 1, scores + FAST, scored);
    create(world, SIDE, (cog_component[]){score_component, side_component}, 2, scores + FAST + SCORED, side);
    create(world, APART, (cog_component[]){score_component, speed_component, weight_component, flag_component, apart_component},
           5, scores + FAST + SCORED + SIDE, apart);

    uint32_t given_count = 0;
    for (uint32_t i = 0; i < FAST + SCORED; i++) given[given_count++] = entities[i];
    given[given_count++] = (cog_entity){};
    for (uint32_t i = 0; i < SIDE; i += 2) given[given_count++] = side[i];
    for (uint32_t i = 0; i < APART; i++) given[given_count++] = apart[i];
    given[given_count++] = scored[0]; // again: it has them all by then
    CHECK_EQ_UINT(GIVEN, given_count);
    uint64_t *weights = malloc(GIVEN * sizeof *weights);
    float *speeds = malloc(GIVEN * sizeof *speeds);
    for (uint32_t i = 0; i < GIVEN; i++) {
        weights[i] = 1000 + i;
        speeds[i] = (float)i + 0.5f;
    }

    cog_query changed[4], removed[4];
    for (uint32_t i = 0; i < 4; i++) {
        changed[i] = ecs_api->query_create(
            world, (cog_term[]){{score_component, COG_TERM_READONLY}, {observed[i], COG_TERM_READONLY | COG_TERM_CHANGED}}, 2);
        removed[i] = ecs_api->query_create(world, (cog_term[]){{score_component, 0}, {observed[i], COG_TERM_REMOVED}}, 2);
        ecs_api->query_chunks(changed[i], nullptr);
    }

    // Given in no order of their ids, the tag without values.
    const cog_component added[] = {weight_component, flag_component, speed_component};
    const void *const values[] = {weights, nullptr, speeds};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (at_once) ecs_api->command_buffer_add_components(buffer, given, GIVEN, added, values, 3);
    for (uint32_t i = 0; !at_once && i < 3; i++) ecs_api->command_buffer_add(buffer, given, GIVEN, added[i], values[i]);
    CHECK_EQ_UINT(at_once ? 1 : 3, drain(world, buffer)); // the one not alive, once a command

    memset(outcomes, 0, ENTITIES * sizeof *outcomes);
    for (uint32_t i = 0; i < 4; i++) {
        mark_handed_out(changed[i], outcomes, offsetof(outcome, changed), 1u << i);
        mark_handed_out(removed[i], outcomes, offsetof(outcome, removed), 1u << i);
    }
    bool rows_named = true;
    for (uint32_t i = 0; i < ENTITIES; i++) {
        const ecs_record *record = record_get(world, entities[i]);
        rows_named &= cog_entity_equal(ecs_chunk_ids(record->chunk)[record->row], entities[i]);
        for (uint32_t at = 0; at < 4; at++) {
            if (cog_table_find(record->table, observed[at]) != UINT32_MAX) outcomes[i].components |= 1u << at;
        }
        outcomes[i].score = *(uint32_t *)cog_record_value(record, score_component);
        const float *speed = cog_record_value(record, speed_component);
        const uint64_t *weight = cog_record_value(record, weight_component);
        if (speed) outcomes[i].speed = *speed;
        if (weight) outcomes[i].weight = *weight;
    }
    CHECK(rows_named);
    free(speeds);
    free(weights);
    free(scores);
    free(given);
    free(entities);
    ecs_api->world_destroy(world);
}

TEST(adding_several_components_at_once_gives_what_adding_each_does) {
    register_components();
    outcome *each = malloc(ENTITIES * sizeof *each), *at_once = malloc(ENTITIES * sizeof *at_once);
    run_additions(false, each);
    run_additions(true, at_once);
    uint32_t different_count = 0;
    for (uint32_t i = 0; i < ENTITIES; i++) {
        different_count += each[i].score != at_once[i].score || each[i].components != at_once[i].components ||
                           each[i].changed != at_once[i].changed || each[i].removed != at_once[i].removed ||
                           each[i].weight != at_once[i].weight || each[i].speed != at_once[i].speed;
    }
    CHECK_EQ_UINT(0, different_count);

    // One with speed keeps it; a table's last row takes its own values; the ones that had them all are not stamped.
    const outcome *last = &at_once[FAST + SCORED - 1], *apart = &at_once[ENTITIES - 1];
    CHECK(at_once[1].speed == 0);
    CHECK(at_once[1].weight == 1001);
    CHECK_EQ_UINT(FAST + SCORED - 1, last->score);
    CHECK(last->speed == (float)(FAST + SCORED - 1) + 0.5f);
    CHECK_EQ_UINT(0xF, last->components);
    CHECK_EQ_UINT(0xF, last->changed);
    CHECK_EQ_UINT(0, last->removed);
    CHECK_EQ_UINT(0, apart->changed);
    CHECK(apart->weight == 0);
    free(at_once);
    free(each);
}

TEST(rows_given_several_components_go_straight_to_their_table_zeroed_where_no_values_are_given) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    constexpr uint32_t count = 10;
    cog_entity entities[count];
    uint64_t weights[count];
    memset(weights, 0xFF, sizeof weights);
    // A chunk full of another table's values, which the rows below then reuse.
    create(world, count, &weight_component, 1, weights, entities);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, entities, count);
    CHECK_EQ_UINT(0, drain(world, buffer));
    create(world, count, &flag_component, 1, nullptr, entities);
    uint32_t table_count = stored->table_count;

    // The whole table but its last, one by one; then the last, the whole table left.
    buffer = ecs_api->world_get_command_buffer(world);
    const cog_component added[] = {weight_component, speed_component, score_component};
    ecs_api->command_buffer_add_components(buffer, entities, count - 1, added, nullptr, 3);
    ecs_api->command_buffer_add_components(buffer, &entities[count - 1], 1, added, nullptr, 3);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(table_count + 1, stored->table_count);
    for (uint32_t i = 0; i < count; i++) {
        const ecs_record *record = record_get(world, entities[i]);
        CHECK_EQ_UINT(4, record->table->component_count);
        CHECK(*(uint64_t *)cog_record_value(record, weight_component) == 0);
        CHECK(*(float *)cog_record_value(record, speed_component) == 0);
        CHECK_EQ_UINT(0, *(uint32_t *)cog_record_value(record, score_component));
    }
    ecs_api->world_destroy(world);
}

TEST(an_addition_of_several_components_overflowing_a_chunk_adds_none_of_them) {
    register_components();
    static cog_component halves[2];
    if (!halves[0]) {
        halves[0] = ecs_api->component_register("addition_first_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
        halves[1] = ecs_api->component_register("addition_second_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
    }
    cog_world world = ecs_api->world_create();
    cog_entity large, small;
    create(world, 1, &halves[0], 1, nullptr, &large);
    create(world, 1, &score_component, 1, nullptr, &small);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add_components(buffer, (cog_entity[]){large, small}, 2,
                                           (cog_component[]){flag_component, halves[1]}, nullptr, 2);
    char expected[160];
    snprintf(expected, sizeof expected,
             "ecs_api->world_drain_buffers: adding 2 components to entity %u makes a row more than a chunk holds beside "
             "its id", large.index);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(1, record_get(world, large)->table->component_count);
    CHECK_EQ_UINT(3, record_get(world, small)->table->component_count);

    // Both together fit no row.
    buffer = ecs_api->world_get_command_buffer(world);
    EXPECT_ERROR("ecs_api->command_buffer_add_components: the 2 components' row is more than a chunk holds beside its id");
    ecs_api->command_buffer_add_components(buffer, &small, 1, halves, nullptr, 2);
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(world);
}

TEST(an_addition_naming_a_component_twice_or_one_not_registered_is_refused) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity entity;
    create(world, 1, &score_component, 1, nullptr, &entity);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_add_components: component %u is given twice", flag_component);
    EXPECT_ERROR(expected);
    ecs_api->command_buffer_add_components(buffer, &entity, 1,
                                           (cog_component[]){flag_component, speed_component, flag_component}, nullptr, 3);
    cog_component missing = ecs_component_count() + 1;
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_add_components: component %u is not registered", missing);
    EXPECT_ERROR(expected);
    ecs_api->command_buffer_add_components(buffer, &entity, 1, (cog_component[]){missing, flag_component}, nullptr, 2);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK_EQ_UINT(1, record_get(world, entity)->table->component_count);
    ecs_api->world_destroy(world);
}
