// Command buffers across threads: job items each recording and submitting a buffer of their own, ids reserved safely
// beside the thread reading the world, buffers applied in submission order, and discarded ones' ids never alive. In
// single-thread mode and on the web, a job's items run inline in its wait, so the same tests run there on one thread;
// those that need a worker beside the main thread skip.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <stdlib.h>
#include <string.h>

static cog_component score_component;

static void register_components(void) {
    if (!score_component) score_component = ecs_api->component_register("thread_score", sizeof(uint32_t));
}

static int compare_entities(const void *first, const void *second) {
    const cog_entity *left = first, *right = second;
    return (left->index > right->index) - (left->index < right->index);
}

constexpr uint32_t item_count = 8;
constexpr uint32_t per_item = 1000;

// What each item records into: its world, and the ids it was handed back, by item.
typedef struct recording {
    cog_world world;
    cog_entity entities[item_count][per_item];
} recording;

// An item takes a buffer of its own, records per_item creations into it, each scored by its item and place, and
// submits it.
static bool record_item(void *payload, uint32_t index) {
    recording *recorded = payload;
    uint32_t scores[per_item];
    for (uint32_t i = 0; i < per_item; i++) scores[i] = index * per_item + i;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(recorded->world);
    ecs_api->command_buffer_create_entities(buffer, per_item, &score_component, (const void *const[]){scores}, 1,
                                            recorded->entities[index]);
    ecs_api->world_submit(recorded->world, buffer);
    return true;
}

TEST(eight_job_items_each_record_a_thousand_creations_and_one_drain_creates_them_all) {
    register_components();
    recording *recorded = calloc(1, sizeof *recorded);
    recorded->world = ecs_api->world_create();
    core_api->job_wait(core_api->job_run(record_item, recorded, item_count, COG_JOB_HIGH));

    constexpr uint32_t total = item_count * per_item;
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(recorded->world));
    cog_entity *sorted = malloc(total * sizeof *sorted);
    memcpy(sorted, recorded->entities, total * sizeof *sorted);
    qsort(sorted, total, sizeof *sorted, compare_entities);
    uint32_t duplicates = 0, dead = 0, wrong = 0;
    for (uint32_t i = 0; i < total; i++) {
        if (sorted[i].index == 0 || (i > 0 && sorted[i].index == sorted[i - 1].index)) duplicates++;
    }
    for (uint32_t item = 0; item < item_count; item++) {
        for (uint32_t i = 0; i < per_item; i++) {
            cog_entity entity = recorded->entities[item][i];
            if (!ecs_api->entity_is_alive(recorded->world, entity)) dead++;
            const uint32_t *score = ecs_api->entity_read(recorded->world, entity, score_component);
            if (!score || *score != item * per_item + i) wrong++;
        }
    }
    CHECK_EQ_UINT(0, duplicates);
    CHECK_EQ_UINT(0, dead);
    CHECK_EQ_UINT(0, wrong);
    CHECK_EQ_UINT(total, ecs_world_get(recorded->world, "test")->head.next_index - 1);
    free(sorted);
    ecs_api->world_destroy(recorded->world);
    free(recorded);
}

TEST(the_index_is_read_while_job_items_reserve) {
    if (core_api->job_get_worker_count() == 0) SKIP("no worker threads to reserve beside the reading thread: single-thread "
                                              "mode, the web or one core");
    register_components();
    recording *recorded = calloc(1, sizeof *recorded);
    recorded->world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(recorded->world);
    cog_entity first;
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &first);
    ecs_api->world_submit(recorded->world, buffer);
    ecs_api->world_drain_buffers(recorded->world);

    // The items' reservations grow the index past several directories while this thread reads it, as an update reads
    // the world while a loader records. Polling runs no item here, so only workers reserve.
    cog_job job = core_api->job_run(record_item, recorded, item_count, COG_JOB_HIGH);
    uint32_t misread = 0;
    while (!core_api->job_is_done(job)) {
        if (!ecs_api->entity_is_alive(recorded->world, first)) misread++;
    }
    core_api->job_wait(job);
    CHECK_EQ_UINT(0, misread);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(recorded->world));
    CHECK(ecs_api->entity_is_alive(recorded->world, recorded->entities[item_count - 1][per_item - 1]));
    ecs_api->world_destroy(recorded->world);
    free(recorded);
}

TEST(a_set_in_a_buffer_submitted_later_wins) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, (const void *const[]){&(uint32_t){1}}, 1, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    // The later buffer is taken and recorded first, but the earlier one is submitted first.
    cog_command_buffer later = ecs_api->world_get_command_buffer(world);
    cog_command_buffer earlier = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set(later, &entity, 1, score_component, &(uint32_t){3});
    ecs_api->command_buffer_set(earlier, &entity, 1, score_component, &(uint32_t){2});
    ecs_api->world_submit(world, earlier);
    ecs_api->world_submit(world, later);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK_EQ_UINT(3, *(const uint32_t *)ecs_api->entity_read(world, entity, score_component));
    ecs_api->world_destroy(world);
}

TEST(a_discarded_buffer_s_ids_never_become_alive_and_their_indices_come_again_under_new_generations) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_command_buffer discarded = ecs_api->world_get_command_buffer(world);
    cog_entity gone[3];
    ecs_api->command_buffer_create_entities(discarded, 3, &score_component, nullptr, 1, gone);
    ecs_api->command_buffer_set(discarded, gone, 3, score_component, nullptr);
    ecs_api->command_buffer_discard(discarded);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    for (uint32_t i = 0; i < 3; i++) CHECK(!ecs_api->entity_is_alive(world, gone[i]));

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity made[3];
    ecs_api->command_buffer_create_entities(buffer, 3, &score_component, nullptr, 1, made);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(ecs_api->entity_is_alive(world, made[i]));
        bool reused = false;
        for (uint32_t j = 0; j < 3; j++) {
            if (made[i].index != gone[j].index) continue;
            reused = true;
            CHECK(made[i].generation != gone[j].generation);
            CHECK(!ecs_api->entity_is_alive(world, gone[j]));
        }
        CHECK(reused);
    }
    ecs_api->world_destroy(world);
}
