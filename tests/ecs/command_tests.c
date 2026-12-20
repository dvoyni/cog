// Command buffers: entities created by recording, their ids real at once and alive once drained; buffers submitted,
// drained in order, discarded and returned to the world's pool. Recorded from one thread here.

#include "test.h"

#include "cog.h"
#include "ecs/ecs.h"

#include <stdio.h>
#include <string.h>

static cog_component score_component, flag_component;

static void register_components(void) {
    if (score_component) return;
    score_component = ecs_api->component_register("command_score", sizeof(uint32_t));
    flag_component = ecs_api->component_register("command_flag", 0);
}

// The entity's score, UINT32_MAX where it is not alive or has none.
static uint32_t score_of(cog_world world, cog_entity entity) {
    ecs_record *record = ecs_entity_record(ecs_world_get(world, "test"), entity);
    if (!record || !record->table) return UINT32_MAX;
    for (uint32_t i = 0; i < record->table->component_count; i++) {
        if (record->table->components[i] != score_component) continue;
        uint32_t value;
        memcpy(&value, (char *)record->chunk + record->table->offsets[i] + record->row * sizeof value, sizeof value);
        return value;
    }
    return UINT32_MAX;
}

TEST(created_ids_are_reserved_at_recording_and_alive_once_drained) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(buffer.id != 0);
    uint32_t scores[] = {10, 20, 30};
    cog_entity entities[3];
    ecs_api->command_buffer_create_entities(buffer, 3, &score_component, (const void *const[]){scores}, 1, entities);
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(entities[i].index != 0);
        CHECK(entities[i].generation != 0);
        CHECK(!ecs_api->entity_is_alive(world, entities[i]));
    }
    CHECK(entities[0].index != entities[1].index);
    CHECK(entities[1].index != entities[2].index);

    ecs_api->world_submit(world, buffer);
    CHECK(!ecs_api->entity_is_alive(world, entities[0])); // queued, not applied
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(ecs_api->entity_is_alive(world, entities[i]));
        CHECK_EQ_UINT(scores[i], score_of(world, entities[i]));
    }
    ecs_api->world_destroy(world);
}

TEST(values_not_given_are_zeroed) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity given_none, given_null;
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &given_none);
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){flag_component, score_component},
                                            (const void *const[]){nullptr, nullptr}, 2, &given_null);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK_EQ_UINT(0, score_of(world, given_none));
    CHECK_EQ_UINT(0, score_of(world, given_null));
    ecs_api->world_destroy(world);
}

TEST(entities_may_be_created_without_their_ids) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 5, &score_component, nullptr, 1, nullptr);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ecs_world *stored = ecs_world_get(world, "test");
    CHECK_EQ_UINT(1, stored->table_count);
    CHECK_EQ_UINT(5, stored->tables[0]->chunks[0]->count);
    ecs_api->world_destroy(world);
}

TEST(a_drain_applies_buffers_in_submission_order_each_in_recording_order) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer first = ecs_api->world_get_command_buffer(world);
    cog_command_buffer second = ecs_api->world_get_command_buffer(world);
    CHECK(first.id != second.id);
    cog_entity entities[4];
    ecs_api->command_buffer_create_entities(second, 1, &score_component, (const void *const[]){&(uint32_t){3}}, 1, &entities[2]);
    ecs_api->command_buffer_create_entities(first, 1, &score_component, (const void *const[]){&(uint32_t){1}}, 1, &entities[0]);
    ecs_api->command_buffer_create_entities(first, 1, &score_component, (const void *const[]){&(uint32_t){2}}, 1, &entities[1]);
    ecs_api->command_buffer_create_entities(second, 1, &score_component, (const void *const[]){&(uint32_t){4}}, 1, &entities[3]);
    ecs_api->world_submit(world, first);
    ecs_api->world_submit(world, second);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));

    ecs_world *stored = ecs_world_get(world, "test");
    ecs_chunk *chunk = stored->tables[0]->chunks[0];
    CHECK_EQ_UINT(4, chunk->count);
    for (uint32_t row = 0; row < 4; row++) {
        CHECK_EQ_UINT(row, ecs_entity_record(stored, entities[row])->row);
        CHECK_EQ_UINT(row + 1, score_of(world, entities[row]));
    }
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world)); // nothing queued
    ecs_api->world_destroy(world);
}

TEST(a_drained_buffer_returns_to_the_pool) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    for (uint32_t round = 0; round < 3; round++) {
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, nullptr);
        ecs_api->world_submit(world, buffer);
        ecs_api->world_drain_buffers(world);
    }
    CHECK_EQ_UINT(1, stored->buffer_count);
    ecs_api->world_destroy(world);
}

TEST(a_submitted_buffer_is_stale) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->world_submit(world, buffer);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_create_entities: command buffer 0x%016llx is stale",
             (unsigned long long)buffer.id);
    EXPECT_ERROR(expected);
    cog_entity entity = {1, 1};
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &entity);
    CHECK_EQ_UINT(0, entity.index);
    ecs_api->world_drain_buffers(world);
    CHECK_EQ_UINT(0, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(a_buffer_is_submitted_to_its_own_world) {
    cog_world world = ecs_api->world_create(), other = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->world_submit: command buffer 0x%016llx is another world's",
             (unsigned long long)buffer.id);
    EXPECT_ERROR(expected);
    ecs_api->world_submit(other, buffer);
    ecs_api->command_buffer_discard(buffer); // still taken
    ecs_api->world_destroy(other);
    ecs_api->world_destroy(world);
}

TEST(discarding_frees_the_reserved_ids) {
    register_components();
    cog_world world = ecs_api->world_create();
    ecs_world *stored = ecs_world_get(world, "test");
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity discarded[2];
    ecs_api->command_buffer_create_entities(buffer, 2, &score_component, nullptr, 1, discarded);
    ecs_api->command_buffer_discard(buffer);
    CHECK(ecs_entity_record(stored, discarded[0]) == nullptr);
    CHECK(ecs_entity_record(stored, discarded[1]) == nullptr);

    // Their indices come again, under new generations, and the discarded buffer is pooled, applying nothing.
    buffer = ecs_api->world_get_command_buffer(world);
    cog_entity created[2];
    ecs_api->command_buffer_create_entities(buffer, 2, &score_component, nullptr, 1, created);
    CHECK_EQ_UINT(1, stored->buffer_count);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    for (uint32_t i = 0; i < 2; i++) {
        CHECK(created[i].index == discarded[0].index || created[i].index == discarded[1].index);
        CHECK(!ecs_api->entity_is_alive(world, discarded[i]));
        CHECK(ecs_api->entity_is_alive(world, created[i]));
    }
    CHECK_EQ_UINT(2, stored->tables[0]->chunks[0]->count);
    ecs_api->world_destroy(world);
}

TEST(a_creation_of_a_component_not_registered_is_refused) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_component missing = ecs_component_count() + 1;
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_create_entities: component %u is not registered", missing);
    EXPECT_ERROR(expected);
    cog_entity entity = {1, 1};
    ecs_api->command_buffer_create_entities(buffer, 1, &missing, nullptr, 1, &entity);
    CHECK_EQ_UINT(0, entity.index);
    CHECK_EQ_UINT(0, entity.generation);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK_EQ_UINT(0, ecs_world_get(world, "test")->table_count);
    ecs_api->world_destroy(world);
}

TEST(a_creation_naming_a_component_twice_is_refused) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_create_entities: component %u is given twice",
             score_component);
    EXPECT_ERROR(expected);
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){score_component, score_component}, nullptr, 2,
                                            nullptr);
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(world);
}

TEST(a_creation_whose_row_overflows_a_chunk_is_refused) {
    // Each fits a chunk beside the ids, both together do not.
    static cog_component halves[2];
    if (!halves[0]) {
        halves[0] = ecs_api->component_register("command_first_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
        halves[1] = ecs_api->component_register("command_second_half", ECS_COMPONENT_MAX_SIZE / 2 + 64);
    }
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    EXPECT_ERROR("ecs_api->command_buffer_create_entities: the 2 components' row is more than a chunk holds beside its id");
    cog_entity entity = {1, 1};
    ecs_api->command_buffer_create_entities(buffer, 1, halves, nullptr, 2, &entity);
    CHECK_EQ_UINT(0, entity.index);
    ecs_api->command_buffer_discard(buffer);
    ecs_api->world_destroy(world);
}

TEST(a_stale_world_gives_no_buffer) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer taken = ecs_api->world_get_command_buffer(world);
    ecs_api->world_destroy(world);
    CHECK_EQ_UINT(0, ecs_api->world_get_command_buffer((cog_world){}).id);
    char expected[128];
    snprintf(expected, sizeof expected, "ecs_api->world_get_command_buffer: world 0x%016llx is stale",
             (unsigned long long)world.id);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, ecs_api->world_get_command_buffer(world).id);
    // The world's destruction made its taken buffer stale.
    snprintf(expected, sizeof expected, "ecs_api->command_buffer_discard: command buffer 0x%016llx is stale",
             (unsigned long long)taken.id);
    EXPECT_ERROR(expected);
    ecs_api->command_buffer_discard(taken);
}
