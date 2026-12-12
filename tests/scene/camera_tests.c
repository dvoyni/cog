// Cameras: copies set and read back, the scene's camera list, the camera table through scene's private header, and
// projections over a target (api.md, scene; architecture.md, Scene).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "test.h"

static void check_mat4(cog_mat4 expected, cog_mat4 actual) {
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected.m[i], actual.m[i], 1e-6);
}

TEST(get_camera_returns_a_copy_of_what_was_set_or_null) {
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){});
    CHECK(!cog_node_get_camera(node));
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 10, .order = 3, .keep_depth = true};
    cog_node_set_camera(node, &camera);
    camera.height = 20;
    const cog_camera *got = cog_node_get_camera(node);
    CHECK(got && got != &camera);
    CHECK_EQ_INT(COG_CAMERA_ORTHOGRAPHIC, got->projection);
    CHECK_EQ_FLOAT(10, got->height, 0);
    CHECK_EQ_INT(3, got->order);
    CHECK(got->keep_depth);
    cog_node_set_camera(node, nullptr);
    CHECK(!cog_node_get_camera(node));
    cog_scene_destroy(scene);
}

TEST(get_cameras_lists_the_nodes_given_a_camera) {
    cog_scene scene = cog_scene_create(), other = cog_scene_create();
    cog_node a = cog_node_create(scene, (cog_node){});
    cog_node plain = cog_node_create(scene, (cog_node){});
    cog_node b = cog_node_create(scene, a);
    cog_node elsewhere = cog_node_create(other, (cog_node){});
    uint32_t count = 7;
    CHECK(!cog_scene_get_cameras(scene, &count));
    CHECK_EQ_UINT(0, count);
    cog_camera camera = {};
    cog_node_set_camera(a, &camera);
    cog_node_set_camera(b, &camera);
    cog_node_set_camera(elsewhere, &camera);
    const cog_node *cameras = cog_scene_get_cameras(scene, &count);
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_UINT(a.id, cameras[0].id);
    CHECK_EQ_UINT(b.id, cameras[1].id);
    CHECK(!cog_node_get_camera(plain));
    cog_scene_destroy(scene);
    cog_scene_destroy(other);
}

// The camera table, packed: its records are its nodes' cameras, in place.
static void check_table(cog_scene scene, uint32_t count) {
    const cog_scene_table *table = cog_scene_get_table(scene, COG_SCENE_CAMERA, "test");
    CHECK(table);
    CHECK_EQ_UINT(count, table->count);
    for (uint32_t i = 0; i < count; i++)
        CHECK_EQ_PTR(table->records + i * sizeof(cog_camera), cog_node_get_camera(table->nodes[i]));
}

TEST(the_camera_table_holds_a_record_only_for_nodes_with_a_camera_and_stays_packed) {
    cog_scene scene = cog_scene_create();
    cog_node nodes[4];
    for (int i = 0; i < 4; i++) nodes[i] = cog_node_create(scene, (cog_node){});
    check_table(scene, 0);
    for (int i = 0; i < 3; i++) cog_node_set_camera(nodes[i], &(cog_camera){.order = i});
    check_table(scene, 3);
    // Setting it again keeps the one record.
    cog_node_set_camera(nodes[0], &(cog_camera){.order = 10});
    check_table(scene, 3);
    cog_node_set_camera(nodes[0], nullptr);
    check_table(scene, 2);
    CHECK_EQ_INT(1, cog_node_get_camera(nodes[1])->order);
    CHECK_EQ_INT(2, cog_node_get_camera(nodes[2])->order);
    cog_node_destroy(nodes[1]);
    check_table(scene, 1);
    CHECK_EQ_INT(2, cog_node_get_camera(nodes[2])->order);
    CHECK(!cog_node_get_camera(nodes[3]));
    // A node destroyed with its parent loses its camera too.
    cog_node child = cog_node_create(scene, nodes[3]);
    cog_node_set_camera(child, &(cog_camera){.order = 5});
    check_table(scene, 2);
    cog_node_destroy(nodes[3]);
    check_table(scene, 1);
    cog_scene_destroy(scene);
}

TEST(a_zero_filled_cameras_projection_is_60_degrees_perspective_from_0_1_to_1000) {
    cog_camera camera = {};
    check_mat4(cog_mat4_perspective(cog_deg_to_rad(60), 16.0f / 9, 0.1f, 1000),
               cog_scene_camera_projection(&camera, 1280, 720));
}

TEST(a_perspective_cameras_own_field_of_view_and_planes_replace_the_defaults) {
    cog_camera camera = {.fov_y = 1.2f, .near_plane = 0.5f, .far_plane = 50};
    check_mat4(cog_mat4_perspective(1.2f, 2, 0.5f, 50), cog_scene_camera_projection(&camera, 800, 400));
}

TEST(an_orthographic_camera_of_height_0_maps_one_unit_to_one_pixel) {
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    cog_mat4 projection = cog_scene_camera_projection(&camera, 1280, 720);
    // From clip space's -1..1 to pixels across the target.
    cog_vec3 corner = cog_mat4_transform_point(projection, (cog_vec3){640, 360, 0});
    CHECK_EQ_FLOAT(1, corner.x, 1e-6);
    CHECK_EQ_FLOAT(1, corner.y, 1e-6);
    cog_vec3 unit = cog_mat4_transform_point(projection, (cog_vec3){1, 1, 0});
    CHECK_EQ_FLOAT(1, unit.x * 1280 / 2, 1e-4);
    CHECK_EQ_FLOAT(1, unit.y * 720 / 2, 1e-4);
    check_mat4(cog_mat4_ortho(-640, 640, -360, 360, -1000, 1000), projection);
}

TEST(an_orthographic_cameras_height_is_the_world_height_it_shows) {
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 10, .near_plane = -5, .far_plane = 5};
    check_mat4(cog_mat4_ortho(-10, 10, -5, 5, -5, 5), cog_scene_camera_projection(&camera, 400, 200));
}
