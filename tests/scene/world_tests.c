// A scene over a world (api.md, scene; architecture.md, Scene, Scenes and updates, and Errors): one scene per world, a
// scene destroyed leaving its world's entities, a world destroyed leaving its scene to log until destroyed, handle 0,
// scene calls from a background job, the update and before the engine starts; and scene reaching ecs through the
// registry, so an ecs wrapped after the builtins sees a scene register its components, make its queries and command
// buffer, and walk its queries as it updates.

#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"
#include "ecs_calls.h"
#include "entities.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

TEST(destroying_a_scene_leaves_its_worlds_entities_and_a_new_scene_may_be_made_over_it) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = cog_scene_create(world);
    cog_component components[] = {cog_node_component(), cog_transform_component(), cog_camera_component()};
    cog_entity parent = entity_in(world, components, (const void *const[]){&(cog_node){}, nullptr, nullptr}, 1);
    cog_entity entity = entity_in(world, components,
                                  (const void *const[]){&(cog_node){.parent = parent},
                                                        &(cog_transform){.position = {1, 2, 3}, .scale = {1, 1, 1}},
                                                        &(cog_camera){.order = 2}},
                                  3);
    cog_scene_update(scene);
    cog_scene_destroy(scene);
    CHECK(!scene_is_live(scene, nullptr));
    CHECK(ecs_api->entity_is_alive(world, parent));
    CHECK(ecs_api->entity_is_alive(world, entity));
    CHECK_EQ_FLOAT(2, ((const cog_transform *)ecs_api->entity_read(world, entity, cog_transform_component()))->position.y,
                   0);
    CHECK_EQ_INT(2, ((const cog_camera *)ecs_api->entity_read(world, entity, cog_camera_component()))->order);
    CHECK(same_entity(parent, ((const cog_node *)ecs_api->entity_read(world, entity, cog_node_component()))->parent));
    cog_scene again = cog_scene_create(world);
    CHECK(again.id);
    CHECK(scene_is_live(again, nullptr));
    cog_scene_destroy(again);
    ecs_api->world_destroy(world);
}

TEST(destroying_a_world_leaves_its_scene_which_does_nothing_and_logs_until_destroyed) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = cog_scene_create(world);
    ecs_api->world_destroy(world);
    char gone[160];
    snprintf(gone, sizeof gone, "the world 0x%016llx of scene 0x%016llx is destroyed", (unsigned long long)world.id,
             (unsigned long long)scene.id);
    EXPECT_ERROR(gone);
    CHECK(!scene_is_live(scene, nullptr));
    cog_scene_update(scene);
    CHECK(strstr(core_api->get_last_error(), "cog_scene_update: ") == core_api->get_last_error());
    CHECK(strstr(core_api->get_last_error(), gone) != nullptr);
    cog_scene_set_time_scale(scene, 2);
    CHECK(strstr(core_api->get_last_error(), "cog_scene_set_time_scale: ") == core_api->get_last_error());
    uint32_t count = 7;
    CHECK(!cog_scene_get_cameras(scene, &count));
    CHECK_EQ_UINT(0, count);
    CHECK(strstr(core_api->get_last_error(), "cog_scene_get_cameras: ") == core_api->get_last_error());

    // Destroying it frees it, logging nothing.
    cog_scene_destroy(scene);
    CHECK(strstr(core_api->get_last_error(), "cog_scene_destroy") == nullptr);
    EXPECT_ERROR("cog_scene_update: scene 0x");
    cog_scene_update(scene);
    CHECK(strstr(core_api->get_last_error(), "is stale") != nullptr);
    cog_world other = ecs_api->world_create();
    cog_scene again = cog_scene_create(other);
    CHECK(again.id);
    cog_scene_destroy(again);
    ecs_api->world_destroy(other);
}

TEST(a_second_scene_over_a_world_is_refused_and_logged_and_handle_0_is_ignored_silently) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = cog_scene_create(world);
    char expected[160];
    snprintf(expected, sizeof expected, "cog_scene_create: world 0x%016llx has a scene already, scene 0x%016llx",
             (unsigned long long)world.id, (unsigned long long)scene.id);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, cog_scene_create(world).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK_EQ_UINT(0, cog_scene_create((cog_world){}).id);
    cog_scene none = {};
    uint32_t count = 7;
    cog_scene_destroy(none);
    cog_scene_update(none);
    cog_scene_set_time_scale(none, 2);
    CHECK_EQ_FLOAT(0, cog_scene_get_time(none), 0);
    cog_scene_set_ambient_light(none, (cog_vec3){1, 1, 1});
    cog_scene_set_listener(none, (cog_entity){});
    CHECK(!cog_scene_get_cameras(none, &count));
    CHECK_EQ_UINT(0, count);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    cog_scene_destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(an_update_settles_nodes_a_buffer_of_the_games_made_under_an_entity) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = cog_scene_create(world);
    cog_component components[] = {cog_node_component()};
    cog_entity parent = entity_in(world, components, (const void *const[]){&(cog_node){}}, 1);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity child;
    ecs_api->command_buffer_create_entities(buffer, 1, components, (const void *const[]){&(cog_node){.parent = parent}}, 1,
                                            &child);
    drain(world, buffer);
    cog_scene_update(scene);
    CHECK(same_entity(child, ((const cog_node *)ecs_api->entity_read(world, parent, cog_node_component()))->first_child));
    cog_scene_destroy(scene);
    ecs_api->world_destroy(world);
}

// Scene calls by thread, through making a scene, whose handle shows whether the call applied.

static bool make_a_scene(void *payload, uint32_t) {
    *(cog_scene *)payload = cog_scene_create(ecs_api->world_create());
    return true;
}

// The scene make makes, run as a job of priority.
static cog_scene made_by(cog_job_fn make, cog_job_priority priority) {
    cog_scene made = {};
    cog_job job = core_api->job_run(make, &made, 1, priority);
    core_api->job_wait(job);
    core_api->job_release(job);
    return made;
}

static bool make_a_scene_in_a_high_priority_job(void *payload, uint32_t) {
    cog_job job = core_api->job_run(make_a_scene, payload, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    return true;
}

TEST(a_scene_call_from_a_background_job_does_nothing_and_logs_it) {
    EXPECT_ERROR("cog_scene_create: scene calls do nothing in a background job");
    CHECK_EQ_UINT(0, made_by(make_a_scene, COG_JOB_BACKGROUND).id);
}

TEST(a_scene_call_from_a_high_priority_job_a_background_job_started_does_nothing_and_logs_it) {
    EXPECT_ERROR("cog_scene_create: scene calls do nothing in a background job");
    CHECK_EQ_UINT(0, made_by(make_a_scene_in_a_high_priority_job, COG_JOB_BACKGROUND).id);
}

TEST(a_scene_call_from_a_high_priority_job_applies) {
    cog_scene made = made_by(make_a_scene, COG_JOB_HIGH);
    CHECK(scene_is_live(made, nullptr));
    cog_scene_destroy(made);
}

TEST(a_scene_call_before_the_engine_starts_applies) {
    cog_scene made = {};
    make_a_scene(&made, 0);
    CHECK(scene_is_live(made, nullptr));
    cog_scene_destroy(made);
}

static cog_scene made_in_update;

static void make_in_update(void *) {
    make_a_scene(&made_in_update, 0);
}

static double zero_clock(void) {
    return 0;
}

TEST_CHILD(makes_a_scene_in_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = zero_clock};
    platform_api->on_update(make_in_update, nullptr);
    cog_loop_start();
    cog_loop_frame();
    cog_loop_wait_for_update();
    CHECK(scene_is_live(made_in_update, nullptr));
}

TEST(a_scene_call_from_the_update_applies) {
    struct test_child child;
    SPAWN(makes_a_scene_in_the_update, &child);
    // The first line is the version's; anything after it is a failure's.
    const char *rest = strchr(child.output, '\n');
    CHECK_EQ_STR("", rest ? rest + 1 : child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- scene reaching ecs through the registry

TEST_CHILD(makes_and_updates_a_scene_through_a_counting_ecs) {
    test_compose_counting_ecs();
    cog_world world = ecs_api->world_create();
    int64_t registered = TEST_ECS_CALLS(component_register), queries = TEST_ECS_CALLS(query_create);
    int64_t buffers = TEST_ECS_CALLS(world_get_command_buffer);
    // The first scene registers scene's components, and each makes its queries and its command buffer.
    cog_scene scene = cog_scene_create(world);
    CHECK(TEST_ECS_CALLS(component_register) > registered);
    CHECK(TEST_ECS_CALLS(query_create) > queries);
    CHECK_EQ_INT(buffers + 1, TEST_ECS_CALLS(world_get_command_buffer));
    // An update walks its queries, gets the world's head for its readers, takes versions for its stamps, and applies
    // its own buffer at once, giving the new transformed entity cog_world_transform.
    cog_component components[] = {cog_node_component(), cog_transform_component()};
    entity_in(world, components, (const void *const[]){&(cog_node){}, &(cog_transform){.scale = {1, 1, 1}}}, 2);
    int64_t walks = TEST_ECS_CALLS(query_chunks), heads = TEST_ECS_CALLS(world_head);
    int64_t versions = TEST_ECS_CALLS(world_take_version), applied = TEST_ECS_CALLS(command_buffer_apply);
    cog_scene_update(scene);
    CHECK(TEST_ECS_CALLS(query_chunks) > walks);
    CHECK(TEST_ECS_CALLS(world_head) > heads);
    CHECK(TEST_ECS_CALLS(world_take_version) > versions);
    CHECK(TEST_ECS_CALLS(command_buffer_apply) > applied);
    cog_scene_destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(an_ecs_wrapped_after_the_builtins_sees_a_scene_register_its_components_make_its_queries_walk_them_and_apply_its_buffer) {
    struct test_child child;
    SPAWN(makes_and_updates_a_scene_through_a_counting_ecs, &child);
    const char *rest = strchr(child.output, '\n');
    CHECK_EQ_STR("", rest ? rest + 1 : child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
