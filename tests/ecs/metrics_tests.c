// ecs's metrics, read from core's list by frames the test ends itself (architecture.md, Profiling): the entities alive
// in all worlds, lowered by a destruction and by a world destroyed with its entities, and the commands applied, one for
// each entity reached. In a child, since profiling is on for a whole process.

#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

// Ends a frame, then checks how many entities stand and how many commands it applied.
static void check_frame(double entities, double commands) {
    core_api->metrics_end_frame();
    cog_metric_value alive = find_metric("cog.ecs.entities"), applied = find_metric("cog.ecs.commands");
    CHECK(alive.name && alive.stands && alive.unit == COG_METRIC_COUNT);
    CHECK(applied.name && !applied.stands && applied.unit == COG_METRIC_COUNT);
    CHECK_EQ_FLOAT(entities, alive.value, 0);
    CHECK_EQ_FLOAT(commands, applied.value, 0);
}

static void drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

TEST_CHILD(counts_entities_and_commands) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    cog_component score = ecs_api->component_register("metrics_score", sizeof(uint32_t));
    cog_world first = ecs_api->world_create(), second = ecs_api->world_create();
    // More than one chunk holds.
    static cog_entity entities[5000];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(first);
    ecs_api->command_buffer_create_entities(buffer, 5000, &score, nullptr, 1, entities);
    drain(first, buffer);
    cog_entity other;
    buffer = ecs_api->world_get_command_buffer(second);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &other);
    drain(second, buffer);
    check_frame(5001, 5001);

    // Two destroyed, one of them twice, whose second is dropped, as its addition is; then two given a value.
    buffer = ecs_api->world_get_command_buffer(first);
    ecs_api->command_buffer_destroy_entities(buffer, (const cog_entity[]){entities[0], entities[1], entities[0]}, 3);
    ecs_api->command_buffer_add(buffer, entities, 1, score, nullptr);
    ecs_api->command_buffer_set(buffer, &entities[2], 2, score, nullptr);
    drain(first, buffer);
    check_frame(4999, 4);

    // A world goes with those alive in it, and not with those reserved alone.
    buffer = ecs_api->world_get_command_buffer(first);
    ecs_api->command_buffer_create_entities(buffer, 7, &score, nullptr, 1, nullptr);
    ecs_api->world_destroy(first);
    check_frame(1, 0);
}

TEST(the_entities_alive_in_all_worlds_stand_and_each_command_applied_counts_once_for_each_entity_it_reached) {
    struct test_child child;
    SPAWN(counts_entities_and_commands, &child);
    check_child(&child);
}
