// Local transforms set whole or in parts, and world transforms computed on request: only for nodes whose own or an
// ancestor's transform or parent changed since they were last computed (api.md, scene; architecture.md, Scene and
// Errors).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const cog_vec3 one = {1, 1, 1};

static void check_mat4(cog_mat4 expected, cog_mat4 actual) {
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected.m[i], actual.m[i], 1e-4);
}

static void check_vec3(cog_vec3 expected, cog_vec3 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.z, actual.z, 0);
}

static void check_quat(cog_quat expected, cog_quat actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.z, actual.z, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
}

// node's local transform as one matrix, from its parts.
static cog_mat4 local(cog_legacy_node node) {
    return cog_mat4_trs(cog_legacy_node_get_position(node), cog_legacy_node_get_rotation(node), cog_legacy_node_get_scale(node));
}

// The cog_mat4_trs products down from node's root to node.
static cog_mat4 expected_world(cog_legacy_node node) {
    cog_mat4 world = cog_mat4_identity();
    for (; node.id; node = cog_legacy_node_get_parent(node)) world = cog_mat4_mul(local(node), world);
    return world;
}

TEST(a_new_node_has_position_0_the_identity_rotation_and_scale_1_and_its_parents_world_transform) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_transform(parent, (cog_vec3){1, 2, 3}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.7f),
                           (cog_vec3){2, 3, 4});
    cog_mat4 parent_world = cog_legacy_node_get_world_transform(parent);
    cog_legacy_node node = cog_legacy_node_create(scene, parent);
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_position(node));
    check_quat(cog_quat_identity(), cog_legacy_node_get_rotation(node));
    check_vec3(one, cog_legacy_node_get_scale(node));
    check_mat4(parent_world, cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

TEST(each_parts_setter_changes_only_its_part_and_the_getters_return_what_was_set_also_after_set_transform) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_quat turn = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 0.5f);
    cog_quat tilt = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -0.3f);

    cog_legacy_node_set_position(node, (cog_vec3){1, 2, 3});
    check_vec3((cog_vec3){1, 2, 3}, cog_legacy_node_get_position(node));
    check_quat(cog_quat_identity(), cog_legacy_node_get_rotation(node));
    check_vec3(one, cog_legacy_node_get_scale(node));

    cog_legacy_node_set_rotation(node, turn);
    check_vec3((cog_vec3){1, 2, 3}, cog_legacy_node_get_position(node));
    check_quat(turn, cog_legacy_node_get_rotation(node));
    check_vec3(one, cog_legacy_node_get_scale(node));

    cog_legacy_node_set_scale(node, (cog_vec3){-1, 2, 0.5f});
    check_vec3((cog_vec3){1, 2, 3}, cog_legacy_node_get_position(node));
    check_quat(turn, cog_legacy_node_get_rotation(node));
    check_vec3((cog_vec3){-1, 2, 0.5f}, cog_legacy_node_get_scale(node));
    check_mat4(cog_mat4_trs((cog_vec3){1, 2, 3}, turn, (cog_vec3){-1, 2, 0.5f}), cog_legacy_node_get_world_transform(node));

    cog_legacy_node_set_transform(node, (cog_vec3){4, 5, 6}, tilt, (cog_vec3){3, 3, 3});
    check_vec3((cog_vec3){4, 5, 6}, cog_legacy_node_get_position(node));
    check_quat(tilt, cog_legacy_node_get_rotation(node));
    check_vec3((cog_vec3){3, 3, 3}, cog_legacy_node_get_scale(node));

    cog_legacy_node_set_position(node, (cog_vec3){-7, 0, 0});
    check_vec3((cog_vec3){-7, 0, 0}, cog_legacy_node_get_position(node));
    check_quat(tilt, cog_legacy_node_get_rotation(node));
    check_vec3((cog_vec3){3, 3, 3}, cog_legacy_node_get_scale(node));
    check_mat4(cog_mat4_trs((cog_vec3){-7, 0, 0}, tilt, (cog_vec3){3, 3, 3}), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}

TEST(after_a_parent_moves_or_a_node_moves_to_another_parent_its_subtree_reads_new_world_transforms_at_once) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node a = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node b = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node moved = cog_legacy_node_create(scene, a);
    cog_legacy_node child = cog_legacy_node_create(scene, moved);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, child);
    cog_legacy_node subtree[] = {moved, child, grandchild};
    cog_legacy_node_set_transform(a, (cog_vec3){1, 0, 0}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.4f), one);
    cog_legacy_node_set_transform(b, (cog_vec3){0, -3, 2}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 1.1f),
                           (cog_vec3){2, 1, 1});
    cog_legacy_node_set_transform(moved, (cog_vec3){0, 5, 0}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, 0.2f), one);
    cog_legacy_node_set_position(child, (cog_vec3){0, 0, 1});
    cog_legacy_node_set_scale(grandchild, (cog_vec3){1, 2, 3});
    for (int i = 0; i < 3; i++) check_mat4(expected_world(subtree[i]), cog_legacy_node_get_world_transform(subtree[i]));

    // The parent moves: read deepest first, so nothing above was read since.
    cog_legacy_node_set_position(a, (cog_vec3){-2, 4, 0});
    for (int i = 2; i >= 0; i--) check_mat4(expected_world(subtree[i]), cog_legacy_node_get_world_transform(subtree[i]));
    cog_legacy_node_set_rotation(cog_scene_get_root(scene), cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, -0.6f));
    for (int i = 0; i < 3; i++) check_mat4(expected_world(subtree[i]), cog_legacy_node_get_world_transform(subtree[i]));

    // The node moves to another parent, keeping its local transform.
    cog_mat4 before = local(moved);
    cog_legacy_node_set_parent(moved, b);
    check_mat4(before, local(moved));
    check_vec3((cog_vec3){0, 5, 0}, cog_legacy_node_get_position(moved));
    for (int i = 2; i >= 0; i--) check_mat4(expected_world(subtree[i]), cog_legacy_node_get_world_transform(subtree[i]));
    check_mat4(cog_mat4_mul(cog_legacy_node_get_world_transform(b), before), cog_legacy_node_get_world_transform(moved));
    cog_scene_destroy(scene);
}

// Reads every world transform in the subtree under top, top included, returning how many were computed.
static uint64_t read_subtree(cog_legacy_node top) {
    uint64_t computed = cog_scene_world_transforms_computed();
    cog_legacy_node_get_world_transform(top);
    for (cog_legacy_node child = cog_legacy_node_get_first_child(top); child.id; child = cog_legacy_node_get_next_sibling(child))
        read_subtree(child);
    return cog_scene_world_transforms_computed() - computed;
}

TEST(reading_unchanged_world_transforms_computes_nothing_and_a_change_computes_only_the_node_and_its_subtree) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    cog_legacy_node a = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node a1 = cog_legacy_node_create(scene, a);
    cog_legacy_node a1x = cog_legacy_node_create(scene, a1);
    cog_legacy_node_create(scene, a); // a2
    cog_legacy_node b = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(6, read_subtree(root));
    CHECK_EQ_UINT(0, read_subtree(root));

    cog_legacy_node_set_position(a1, (cog_vec3){1, 0, 0});
    CHECK_EQ_UINT(2, read_subtree(root)); // a1 and a1x
    CHECK_EQ_UINT(0, read_subtree(root));

    cog_legacy_node_set_scale(a, (cog_vec3){2, 2, 2});
    cog_legacy_node_set_rotation(a1, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 1)); // already marked with a
    CHECK_EQ_UINT(4, read_subtree(root)); // a, a1, a1x and a2
    CHECK_EQ_UINT(0, read_subtree(root));

    cog_legacy_node_set_transform(b, (cog_vec3){0, 1, 0}, cog_quat_identity(), one);
    CHECK_EQ_UINT(1, read_subtree(root));

    cog_legacy_node_set_parent(a1, b);
    CHECK_EQ_UINT(2, read_subtree(root)); // a1 and a1x
    CHECK_EQ_UINT(0, read_subtree(root));

    // A read computes only the path down to its node, the rest when they are read.
    cog_legacy_node_set_position(root, (cog_vec3){0, 0, -1});
    uint64_t computed = cog_scene_world_transforms_computed();
    cog_legacy_node_get_world_transform(a1x);
    CHECK_EQ_UINT(4, cog_scene_world_transforms_computed() - computed); // root, b, a1 and a1x
    CHECK_EQ_UINT(2, read_subtree(root));                                // a and a2
    cog_scene_destroy(scene);
}

// Stale nodes, node 0 and background jobs.

static char logged[256];
static int logged_count;

static void remember(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    snprintf(logged, sizeof logged, "%s", message);
    logged_count++;
}

// Checks that the call before it logged one error naming call.
#define CHECK_LOGGED(call)                                                                                             \
    do {                                                                                                               \
        CHECK_EQ_INT(1, logged_count);                                                                                 \
        CHECK(strncmp(logged, call ": ", strlen(call ": ")) == 0);                                                     \
        logged_count = 0;                                                                                              \
    } while (0)

TEST(the_parts_setters_given_a_stale_node_change_nothing_and_log_and_the_getters_log) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node stale = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(stale);
    cog_legacy_node reused = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT((uint32_t)stale.id, (uint32_t)reused.id);
    cog_on_log(remember, nullptr);
    logged_count = 0;
    cog_legacy_node_set_position(stale, (cog_vec3){1, 2, 3});
    CHECK_LOGGED("cog_legacy_node_set_position");
    cog_legacy_node_set_rotation(stale, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 1));
    CHECK_LOGGED("cog_legacy_node_set_rotation");
    cog_legacy_node_set_scale(stale, (cog_vec3){2, 2, 2});
    CHECK_LOGGED("cog_legacy_node_set_scale");
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_position(stale));
    CHECK_LOGGED("cog_legacy_node_get_position");
    check_quat((cog_quat){}, cog_legacy_node_get_rotation(stale));
    CHECK_LOGGED("cog_legacy_node_get_rotation");
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_scale(stale));
    CHECK_LOGGED("cog_legacy_node_get_scale");
    check_mat4((cog_mat4){}, cog_legacy_node_get_world_transform(stale));
    CHECK_LOGGED("cog_legacy_node_get_world_transform");
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_position(reused));
    check_quat(cog_quat_identity(), cog_legacy_node_get_rotation(reused));
    check_vec3(one, cog_legacy_node_get_scale(reused));
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(reused));
    CHECK_EQ_INT(0, logged_count);
    cog_scene_destroy(scene);
}

TEST(the_parts_calls_ignore_node_0_silently) {
    cog_legacy_node nothing = {};
    cog_on_log(remember, nullptr);
    logged_count = 0;
    cog_legacy_node_set_position(nothing, (cog_vec3){1, 2, 3});
    cog_legacy_node_set_rotation(nothing, cog_quat_identity());
    cog_legacy_node_set_scale(nothing, one);
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_position(nothing));
    check_quat((cog_quat){}, cog_legacy_node_get_rotation(nothing));
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_scale(nothing));
    check_mat4((cog_mat4){}, cog_legacy_node_get_world_transform(nothing));
    CHECK_EQ_INT(0, logged_count);
}

static bool set_parts(void *payload, uint32_t) {
    cog_legacy_node node = *(cog_legacy_node *)payload;
    cog_legacy_node_set_position(node, (cog_vec3){1, 2, 3});
    cog_legacy_node_set_rotation(node, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 1));
    cog_legacy_node_set_scale(node, (cog_vec3){2, 2, 2});
    return true;
}

TEST(the_parts_setters_from_a_background_job_do_nothing_and_log_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_on_log(remember, nullptr);
    logged_count = 0;
    cog_job job = cog_job_run(set_parts, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK_EQ_INT(3, logged_count); // one per call, each naming its own
    CHECK(strstr(logged, "cog_legacy_node_set_scale: scene and node calls do nothing in a background job"));
    check_vec3((cog_vec3){0, 0, 0}, cog_legacy_node_get_position(node));
    check_quat(cog_quat_identity(), cog_legacy_node_get_rotation(node));
    check_vec3(one, cog_legacy_node_get_scale(node));
    check_mat4(cog_mat4_identity(), cog_legacy_node_get_world_transform(node));
    cog_scene_destroy(scene);
}
