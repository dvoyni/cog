// Picking (api.md, scene; architecture.md, Scene, Picking, and Errors): world bounds as Arvo's method gives them, and a
// scene {0}, a stale scene and NULL hits, in this process; then, in a child stepping an offscreen cog_test_run so meshes
// are ready, rays through cubes in a row, nearest first and cut at max, nodes behind the origin or holding it, hidden
// nodes and their children, nodes without a mesh or one not ready, layers, nodes moved and scaled in the same update,
// and misses, the child logging nothing.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static void check_vec3(cog_vec3 expected, cog_vec3 actual, float within) {
    CHECK_EQ_FLOAT(expected.x, actual.x, within);
    CHECK_EQ_FLOAT(expected.y, actual.y, within);
    CHECK_EQ_FLOAT(expected.z, actual.z, within);
}

TEST(a_box_under_a_transform_becomes_the_box_around_its_eight_corners_under_it) {
    cog_box box = {{-1, 0, 2}, {3, 1, 5}};
    cog_mat4 m = cog_mat4_trs((cog_vec3){4, -2, 7}, cog_quat_from_euler(0.3f, 1.1f, -0.6f), (cog_vec3){2, 0.5f, -3});
    cog_vec3 low = {INFINITY, INFINITY, INFINITY}, high = {-INFINITY, -INFINITY, -INFINITY};
    for (int corner = 0; corner < 8; corner++) {
        cog_vec3 p = cog_mat4_transform_point(m, (cog_vec3){corner & 1 ? box.max.x : box.min.x,
                                                            corner & 2 ? box.max.y : box.min.y,
                                                            corner & 4 ? box.max.z : box.min.z});
        low = (cog_vec3){fminf(low.x, p.x), fminf(low.y, p.y), fminf(low.z, p.z)};
        high = (cog_vec3){fmaxf(high.x, p.x), fmaxf(high.y, p.y), fmaxf(high.z, p.z)};
    }
    cog_box moved = cog_scene_box_transform(box, m);
    check_vec3(low, moved.min, 1e-5f);
    check_vec3(high, moved.max, 1e-5f);
}

// The thread's last error as it stands, for checking calls after it leave it.
#define LAST_ERROR(name)                                                                                               \
    char name[256];                                                                                                    \
    snprintf(name, sizeof name, "%s", cog_get_last_error())

static const cog_ray along_x = {{0, 0, 0}, {1, 0, 0}};

TEST(scene_0_hits_nothing_silently_and_a_stale_scene_is_logged) {
    EXPECT_ERROR("cog_scene_raycast: scene 0x");
    EXPECT_ERROR("cog_scene_raycast_all: scene 0x");
    cog_scene_hit hits[2];
    LAST_ERROR(last);
    CHECK(!cog_scene_raycast((cog_scene){}, along_x, UINT32_MAX, hits));
    CHECK_EQ_UINT(0, cog_scene_raycast_all((cog_scene){}, along_x, UINT32_MAX, hits, 2));
    CHECK_EQ_STR(last, cog_get_last_error());
    cog_scene stale = cog_scene_create(cog_world_create());
    cog_scene_destroy(stale);
    CHECK(!cog_scene_raycast(stale, along_x, UINT32_MAX, hits));
    CHECK(strstr(cog_get_last_error(), "cog_scene_raycast: scene 0x") && strstr(cog_get_last_error(), " is stale"));
    CHECK_EQ_UINT(0, cog_scene_raycast_all(stale, along_x, UINT32_MAX, hits, 2));
    CHECK(strstr(cog_get_last_error(), "cog_scene_raycast_all: scene 0x") &&
          strstr(cog_get_last_error(), " is stale"));
}

TEST(null_hits_with_a_max_above_0_is_0_and_sets_the_last_error_and_with_max_0_is_0_silently) {
    EXPECT_ERROR("cog_scene_raycast_all: hits is NULL");
    EXPECT_ERROR("cog_scene_raycast: hit is NULL");
    cog_scene scene = cog_scene_create(cog_world_create());
    LAST_ERROR(last);
    CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, along_x, UINT32_MAX, nullptr, 0));
    CHECK_EQ_STR(last, cog_get_last_error());
    CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, along_x, UINT32_MAX, nullptr, 3));
    CHECK_EQ_STR("cog_scene_raycast_all: hits is NULL", cog_get_last_error());
    CHECK(!cog_scene_raycast(scene, along_x, UINT32_MAX, nullptr));
    CHECK_EQ_STR("cog_scene_raycast: hit is NULL", cog_get_last_error());
    cog_scene_destroy(scene);
}

// ---- with ready meshes, in an offscreen cog_test_run

static cog_scene scene;

// A node under parent drawing "cog:meshes/cube", whose bounds are -0.5 to 0.5, 2 units wide, at position.
static cog_legacy_node cube(cog_legacy_node parent, cog_vec3 position) {
    cog_legacy_node node = cog_legacy_node_create(scene, parent);
    cog_legacy_node_set_mesh(node, cog_mesh_get("cog:meshes/cube"));
    cog_legacy_node_set_transform(node, position, cog_quat_identity(), (cog_vec3){2, 2, 2});
    return node;
}

// Steps until mesh is ready to pick: false if the engine quits first.
static bool step_until_ready(cog_mesh mesh) {
    while (!cog_scene_mesh_ready(mesh, "test"))
        if (!cog_test_step()) return false;
    return true;
}

static void check_hit(cog_scene_hit hit, cog_legacy_node node, float distance, cog_vec3 position) {
    CHECK_EQ_UINT(node.id, hit.node.id);
    CHECK_EQ_FLOAT(distance, hit.distance, 1e-5f);
    check_vec3(position, hit.position, 1e-5f);
}

static void in_a_row(void) {
    scene = cog_scene_create(cog_world_create());
    CHECK(step_until_ready(cog_mesh_get("cog:meshes/cube")));
    // Made out of order, so the order hits come in is the distance's.
    cog_legacy_node farthest = cube((cog_legacy_node){}, (cog_vec3){30, 0, 0});
    cog_legacy_node nearest = cube((cog_legacy_node){}, (cog_vec3){10, 0, 0});
    cog_legacy_node middle = cube((cog_legacy_node){}, (cog_vec3){20, 0, 0});
    cog_ray ray = {{0, 0.5f, 0.25f}, {1, 0, 0}};
    cog_scene_hit hit;
    CHECK(cog_scene_raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    cog_scene_hit hits[4];
    CHECK_EQ_UINT(3, cog_scene_raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    check_hit(hits[1], middle, 19, (cog_vec3){19, 0.5f, 0.25f});
    check_hit(hits[2], farthest, 29, (cog_vec3){29, 0.5f, 0.25f});
    // Cut at max: the nearest.
    memset(hits, 0, sizeof hits);
    CHECK_EQ_UINT(2, cog_scene_raycast_all(scene, ray, UINT32_MAX, hits, 2));
    check_hit(hits[0], nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    check_hit(hits[1], middle, 19, (cog_vec3){19, 0.5f, 0.25f});
    CHECK_EQ_UINT(0, hits[2].node.id);
    CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, ray, UINT32_MAX, hits, 0));
    // From between them: the node behind is skipped.
    ray.origin.x = 15;
    CHECK_EQ_UINT(2, cog_scene_raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], middle, 4, (cog_vec3){19, 0.5f, 0.25f});
    check_hit(hits[1], farthest, 14, (cog_vec3){29, 0.5f, 0.25f});
    // From inside the middle one, which the ray leaves without entering; from its face, entered at once.
    ray.origin.x = 20;
    CHECK(cog_scene_raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, farthest, 9, (cog_vec3){29, 0.5f, 0.25f});
    ray.origin.x = 19;
    CHECK(cog_scene_raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, middle, 0, (cog_vec3){19, 0.5f, 0.25f});
    // Backwards from past the far one, and from any slant.
    ray = (cog_ray){{40, 0, 0}, {-1, 0, 0}};
    CHECK_EQ_UINT(3, cog_scene_raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], farthest, 9, (cog_vec3){31, 0, 0});
    check_hit(hits[2], nearest, 29, (cog_vec3){11, 0, 0});
    ray = (cog_ray){{10, 10, 9.5f}, cog_vec3_normalize((cog_vec3){0, -1, -1})};
    CHECK(cog_scene_raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, nearest, 9 * sqrtf(2), (cog_vec3){10, 1, 0.5f});
    cog_scene_destroy(scene);
}

static void left_out(void) {
    scene = cog_scene_create(cog_world_create());
    CHECK(step_until_ready(cog_mesh_get("cog:meshes/cube")));
    cog_ray ray = {{0, 0, 0}, {1, 0, 0}};
    cog_scene_hit hits[4];
    // Hidden, and under a hidden parent whose own bounds lie off the ray.
    cog_legacy_node hidden = cube((cog_legacy_node){}, (cog_vec3){10, 0, 0});
    cog_legacy_node_set_visible(hidden, false);
    cog_legacy_node parent = cube((cog_legacy_node){}, (cog_vec3){0, 50, 0});
    cog_legacy_node_set_visible(parent, false);
    cog_legacy_node child = cube(parent, (cog_vec3){10, -25, 0}); // at 20, 0, 0 in the world, its parent scaling it by 2
    // A mesh taken away, and layers sharing no bit.
    cog_legacy_node meshless = cube((cog_legacy_node){}, (cog_vec3){30, 0, 0});
    cog_legacy_node_set_mesh(meshless, (cog_mesh){});
    cog_legacy_node layered = cube((cog_legacy_node){}, (cog_vec3){40, 0, 0});
    cog_legacy_node_set_layers(layered, 6);
    CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, ray, 1, hits, 4));
    CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, ray, 0, hits, 4));
    // Each counts once what it was left out for is gone.
    CHECK_EQ_UINT(1, cog_scene_raycast_all(scene, ray, 4, hits, 4));
    check_hit(hits[0], layered, 39, (cog_vec3){39, 0, 0});
    cog_legacy_node_set_visible(parent, true);
    CHECK_EQ_UINT(1, cog_scene_raycast_all(scene, ray, 1, hits, 4));
    check_hit(hits[0], child, 18, (cog_vec3){18, 0, 0});
    cog_legacy_node_set_visible(hidden, true);
    cog_legacy_node_set_mesh(meshless, cog_mesh_get("cog:meshes/cube"));
    CHECK_EQ_UINT(4, cog_scene_raycast_all(scene, ray, 3, hits, 4));
    check_hit(hits[0], hidden, 9, (cog_vec3){9, 0, 0});
    check_hit(hits[1], child, 18, (cog_vec3){18, 0, 0});
    check_hit(hits[2], meshless, 29, (cog_vec3){29, 0, 0});
    check_hit(hits[3], layered, 39, (cog_vec3){39, 0, 0});
    // A mesh not ready yet has no bounds: its node counts once it is.
    static const float corners[] = {-1, -1, -1, 1, 1, 1, 1, -1, 1};
    cog_mesh fresh = cog_mesh_create(cog_new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                     COG_BYTES(corners), (cog_bytes){});
    cog_legacy_node waiting = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_mesh(waiting, fresh);
    cog_legacy_node_set_position(waiting, (cog_vec3){5, 0, 0});
    cog_scene_hit hit;
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    CHECK_EQ_UINT(hidden.id, hit.node.id);
    CHECK(step_until_ready(fresh));
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, waiting, 4, (cog_vec3){4, 0, 0});
    cog_scene_destroy(scene);
    cog_mesh_destroy(fresh);
}

static void moved(void) {
    scene = cog_scene_create(cog_world_create());
    CHECK(step_until_ready(cog_mesh_get("cog:meshes/cube")));
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node node = cube(parent, (cog_vec3){10, 0, 0});
    cog_ray ray = {{0, 0, 0}, {1, 0, 0}};
    cog_scene_hit hit;
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, node, 9, (cog_vec3){9, 0, 0});
    // Moved, scaled and rotated, then its parent moved, with no step between: each seen by the next ray.
    cog_legacy_node_set_position(node, (cog_vec3){20, 0, 0});
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, node, 19, (cog_vec3){19, 0, 0});
    cog_legacy_node_set_scale(node, (cog_vec3){8, 8, 8});
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, node, 16, (cog_vec3){16, 0, 0});
    cog_legacy_node_set_scale(node, (cog_vec3){2, 2, 2});
    cog_legacy_node_set_rotation(node, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 3.14159265f / 4));
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, node, 20 - sqrtf(2), (cog_vec3){20 - sqrtf(2), 0, 0});
    cog_legacy_node_set_position(parent, (cog_vec3){0, 0, 5});
    CHECK(!cog_scene_raycast(scene, ray, 1, &hit));
    ray.origin.z = 5;
    CHECK(cog_scene_raycast(scene, ray, 1, &hit));
    check_hit(hit, node, 20 - sqrtf(2), (cog_vec3){20 - sqrtf(2), 0, 5});
    cog_scene_destroy(scene);
}

static void missing(void) {
    scene = cog_scene_create(cog_world_create());
    CHECK(step_until_ready(cog_mesh_get("cog:meshes/cube")));
    cube((cog_legacy_node){}, (cog_vec3){10, 0, 0});
    cog_scene_hit hits[2];
    LAST_ERROR(last);
    static const cog_ray misses[] = {
        {{0, 0, 0}, {-1, 0, 0}},  // away from it
        {{0, 1.5f, 0}, {1, 0, 0}}, // past its top
        {{0, 0, 0}, {0, 0, 1}},    // along its side, in no slab
        {{0, 0, 0}, {0, 0, 0}},    // nowhere
    };
    for (size_t i = 0; i < sizeof misses / sizeof *misses; i++) {
        CHECK(!cog_scene_raycast(scene, misses[i], UINT32_MAX, hits));
        CHECK_EQ_UINT(0, cog_scene_raycast_all(scene, misses[i], UINT32_MAX, hits, 2));
    }
    CHECK_EQ_STR(last, cog_get_last_error());
    cog_scene_destroy(scene);
}

static void picking(void) {
    in_a_row();
    left_out();
    moved();
    missing();
}

static int body(void *) {
    picking();
    return 0;
}

TEST_CHILD(picks) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body, nullptr));
}

TEST(rays_hit_the_visible_meshed_nodes_of_their_layers_at_their_current_bounds_nearest_first_and_misses_log_nothing) {
    struct test_child child;
    SPAWN(picks, &child);
    check_child(&child);
}
