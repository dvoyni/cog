// Scenes and nodes: roots, handles going stale as slots are reused, world transforms, handle 0, and node calls from a
// background job, the update and before the engine starts (api.md, scene; architecture.md, Scene and Errors).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "test.h"

#include <string.h>

static void check_mat4(cog_mat4 expected, cog_mat4 actual) {
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected.m[i], actual.m[i], 1e-4);
}

static const cog_vec3 one = {1, 1, 1};

TEST(a_node_two_levels_down_has_its_parents_transforms_times_its_own_as_its_world_transform) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, parent);
    cog_quat turn = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 0.5f);
    cog_quat tilt = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -0.3f);
    cog_legacy_node_set_transform(root, (cog_vec3){0, -1, 0}, cog_quat_identity(), one);
    cog_legacy_node_set_transform(parent, (cog_vec3){1, 2, 3}, turn, (cog_vec3){2, 2, 2});
    cog_legacy_node_set_transform(child, (cog_vec3){-4, 0, 5}, tilt, (cog_vec3){1, 3, 1});
    cog_mat4 expected = cog_mat4_mul(cog_mat4_trs((cog_vec3){0, -1, 0}, cog_quat_identity(), one),
                                     cog_mat4_mul(cog_mat4_trs((cog_vec3){1, 2, 3}, turn, (cog_vec3){2, 2, 2}),
                                                  cog_mat4_trs((cog_vec3){-4, 0, 5}, tilt, (cog_vec3){1, 3, 1})));
    check_mat4(expected, cog_legacy_node_get_world_transform(child));
    cog_scene_destroy(scene);
}

TEST(a_new_node_has_no_translation_or_rotation_and_scale_1_and_belongs_to_its_scene_under_the_root) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK(node.id);
    CHECK(cog_legacy_node_is_valid(node));
    CHECK(cog_legacy_node_is_valid(cog_scene_get_root(scene)));
    CHECK_EQ_UINT(scene.id, cog_legacy_node_get_scene(node).id);
    CHECK_EQ_UINT(scene.id, cog_legacy_node_get_scene(cog_scene_get_root(scene)).id);
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

TEST(a_destroyed_nodes_slot_is_reused_by_another_handle_and_calls_with_the_old_one_do_nothing_and_log_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node old = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(old);
    CHECK(!cog_legacy_node_is_valid(old));
    cog_legacy_node next = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT((uint32_t)old.id, (uint32_t)next.id);
    CHECK(old.id != next.id);
    CHECK(cog_legacy_node_is_valid(next));
    CHECK(!cog_legacy_node_is_valid(old));
    EXPECT_ERROR("is stale");
    cog_legacy_node_set_transform(old, (cog_vec3){1, 2, 3}, cog_quat_identity(), one);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_transform: node 0x"));
    CHECK(strstr(cog_get_last_error(), "is stale"));
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(next));
    CHECK_EQ_UINT(0, cog_legacy_node_get_scene(old).id);
    cog_legacy_node_destroy(old);
    CHECK(cog_legacy_node_is_valid(next));
    cog_scene_destroy(scene);
}

TEST(destroying_a_node_destroys_its_children) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node first = cog_legacy_node_create(scene, parent);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, first);
    cog_legacy_node second = cog_legacy_node_create(scene, parent);
    cog_legacy_node sibling = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(parent);
    CHECK(!cog_legacy_node_is_valid(parent));
    CHECK(!cog_legacy_node_is_valid(first));
    CHECK(!cog_legacy_node_is_valid(grandchild));
    CHECK(!cog_legacy_node_is_valid(second));
    CHECK(cog_legacy_node_is_valid(sibling));
    cog_scene_destroy(scene);
}

TEST(destroying_the_root_is_logged_and_does_nothing) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    cog_legacy_node child = cog_legacy_node_create(scene, (cog_legacy_node){});
    EXPECT_ERROR("root, which cannot be destroyed");
    cog_legacy_node_destroy(root);
    CHECK(cog_legacy_node_is_valid(root));
    CHECK(cog_legacy_node_is_valid(child));
    cog_scene_destroy(scene);
}

TEST(destroying_a_scene_destroys_its_nodes_and_leaves_other_scenes_alone) {
    cog_scene doomed = cog_scene_create(cog_world_create()), kept = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(doomed);
    cog_legacy_node node = cog_legacy_node_create(doomed, (cog_legacy_node){});
    cog_legacy_node other = cog_legacy_node_create(kept, (cog_legacy_node){});
    cog_scene_destroy(doomed);
    CHECK(!cog_legacy_node_is_valid(root));
    CHECK(!cog_legacy_node_is_valid(node));
    CHECK(cog_legacy_node_is_valid(other));
    EXPECT_ERROR("cog_scene_get_root: scene 0x");
    CHECK_EQ_UINT(0, cog_scene_get_root(doomed).id);
    cog_scene_destroy(kept);
}

TEST(a_node_cannot_be_created_under_a_parent_in_another_scene) {
    cog_scene a = cog_scene_create(cog_world_create()), b = cog_scene_create(cog_world_create());
    cog_legacy_node in_a = cog_legacy_node_create(a, (cog_legacy_node){});
    EXPECT_ERROR("is in another scene");
    CHECK_EQ_UINT(0, cog_legacy_node_create(b, in_a).id);
    cog_scene_destroy(a);
    cog_scene_destroy(b);
}

TEST(every_node_and_scene_call_ignores_handle_0_silently) {
    cog_scene none = {};
    cog_legacy_node nothing = {};
    cog_camera camera = {};
    uint32_t count = 7;
    cog_scene_destroy(none);
    CHECK_EQ_UINT(0, cog_scene_get_root(none).id);
    CHECK_EQ_UINT(0, cog_legacy_node_create(none, nothing).id);
    CHECK(!cog_scene_get_cameras(none, &count));
    CHECK_EQ_UINT(0, count);
    cog_legacy_node_destroy(nothing);
    CHECK(!cog_legacy_node_is_valid(nothing));
    CHECK_EQ_UINT(0, cog_legacy_node_get_scene(nothing).id);
    cog_legacy_node_set_transform(nothing, (cog_vec3){1, 2, 3}, cog_quat_identity(), one);
    check_mat4((cog_mat4){}, cog_legacy_node_get_world_transform(nothing));
    cog_legacy_node_set_camera(nothing, &camera);
    cog_legacy_node_set_camera(nothing, nullptr);
    CHECK(!cog_legacy_node_get_camera(nothing));
}

// Node calls by thread.

static bool move_node(void *payload, uint32_t) {
    cog_legacy_node_set_transform(*(cog_legacy_node *)payload, (cog_vec3){1, 2, 3}, cog_quat_identity(), one);
    return true;
}

TEST(set_transform_from_a_background_job_leaves_the_node_as_it_was_and_logs_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    EXPECT_ERROR("cog_legacy_node_set_transform: scene and node calls do nothing in a background job");
    cog_job job = cog_job_run(move_node, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

static bool move_node_in_a_high_priority_job(void *payload, uint32_t) {
    cog_job job = cog_job_run(move_node, payload, 1, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    return true;
}

TEST(set_transform_from_a_high_priority_job_a_background_job_started_leaves_the_node_as_it_was_and_logs_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    EXPECT_ERROR("cog_legacy_node_set_transform: scene and node calls do nothing in a background job");
    cog_job job = cog_job_run(move_node_in_a_high_priority_job, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

TEST(set_transform_from_a_high_priority_job_applies) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_job job = cog_job_run(move_node, &node, 1, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    check_mat4(cog_mat4_translate((cog_vec3){1, 2, 3}), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

TEST(set_transform_before_the_engine_starts_applies) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    move_node(&node, 0);
    check_mat4(cog_mat4_translate((cog_vec3){1, 2, 3}), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

static cog_legacy_node updated;

static void move_in_update(void *) {
    move_node(&updated, 0);
}

static double zero_clock(void) {
    return 0;
}

TEST_CHILD(moves_a_node_in_the_update) {
    cog_scene scene = cog_scene_create(cog_world_create());
    updated = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_hooks = (cog_loop_hooks){.clock = zero_clock};
    cog_on_update(move_in_update, nullptr);
    cog_loop_start();
    cog_loop_frame();
    cog_loop_wait_for_update();
    check_mat4(cog_mat4_translate((cog_vec3){1, 2, 3}), cog_legacy_node_get_world_transform(updated));
}

TEST(set_transform_from_the_update_applies) {
    struct test_child child;
    SPAWN(moves_a_node_in_the_update, &child);
    // The first line is the version's; anything after it is a failure's.
    const char *rest = strchr(child.output, '\n');
    CHECK_EQ_STR("", rest ? rest + 1 : child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
