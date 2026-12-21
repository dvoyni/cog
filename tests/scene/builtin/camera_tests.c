// Cameras, built from entities: a camera read back as set, the scene's camera entities sorted by order, then index,
// viewports and projections over a target, and rays and target pixels over the target size of a camera's last render,
// kept through scene's private header, in this process (api.md, scene; architecture.md, Scene, Cameras); then, each in
// a child stepping an offscreen cog_test_run, at probe pixels through the forward pipeline: projections as set, the
// camera's entity placing and aiming it, split screen, a camera drawing into its own target for a later camera's
// material, layers, order and clears of a world and a UI camera, a viewport's own clears, and keep_depth in the first
// camera drawing into a target.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "test.h"

#include <string.h>

static void check_mat4(cog_mat4 expected, cog_mat4 actual) {
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected.m[i], actual.m[i], 1e-6);
}

static const cog_vec3 one = {1, 1, 1};

// An entity of world with a transform, a node under parent where node is set, and a camera where given, drained at
// once.
static cog_entity make(cog_world world, bool node, cog_entity parent, const cog_camera *camera) {
    cog_component components[3] = {scene_api->transform_component()};
    cog_transform transform = {{}, cog_quat_identity(), one};
    cog_node links = {.parent = parent};
    const void *values[3] = {&transform};
    uint32_t count = 1;
    if (node) components[count] = scene_api->node_component(), values[count++] = &links;
    if (camera) components[count] = scene_api->camera_component(), values[count++] = camera;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    drain(world, buffer);
    return entity;
}

// A camera entity of world outside the tree, at the origin, looking down -Z.
static cog_entity camera_of(cog_world world, cog_camera camera) {
    return make(world, false, (cog_entity){}, &camera);
}

// Destroys entity, drained at once.
static void destroy(cog_world world, cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(world, buffer);
}

TEST(a_camera_on_an_entity_reads_back_as_set) {
    register_scene_components();
    cog_world world = ecs_api->world_create();
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 10, .order = 3, .keep_depth = true};
    cog_entity entity = camera_of(world, camera);
    camera.height = 20;
    const cog_camera *got = ecs_api->entity_read(world, entity, scene_api->camera_component());
    CHECK(got && got != &camera);
    CHECK_EQ_INT(COG_CAMERA_ORTHOGRAPHIC, got->projection);
    CHECK_EQ_FLOAT(10, got->height, 0);
    CHECK_EQ_INT(3, got->order);
    CHECK(got->keep_depth);
    put(world, entity, scene_api->camera_component(), nullptr);
    CHECK(!ecs_api->entity_read(world, entity, scene_api->camera_component()));
    ecs_api->world_destroy(world);
}

TEST(get_cameras_lists_the_entities_given_a_camera) {
    cog_world world = ecs_api->world_create(), other_world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world), other_scene = scene_api->create(other_world);
    cog_entity a = make(world, true, (cog_entity){}, nullptr);
    cog_entity plain = make(world, true, (cog_entity){}, nullptr);
    cog_entity b = make(world, true, a, nullptr);
    cog_entity elsewhere = make(other_world, false, (cog_entity){}, nullptr);
    uint32_t count = 7;
    CHECK(!scene_api->get_cameras(scene, &count));
    CHECK_EQ_UINT(0, count);
    cog_camera camera = {};
    put(world, a, scene_api->camera_component(), &camera);
    put(world, b, scene_api->camera_component(), &camera);
    put(other_world, elsewhere, scene_api->camera_component(), &camera);
    const cog_entity *cameras = scene_api->get_cameras(scene, &count);
    CHECK_EQ_UINT(2, count);
    CHECK(same_entity(a, cameras[0]));
    CHECK(same_entity(b, cameras[1]));
    CHECK(!ecs_api->entity_read(world, plain, scene_api->camera_component()));
    scene_api->destroy(scene);
    scene_api->destroy(other_scene);
    ecs_api->world_destroy(world);
    ecs_api->world_destroy(other_world);
}

// Checks that cameras, count of them, are entities, in order.
static void check_cameras(const cog_entity *cameras, uint32_t count, const cog_entity *entities, uint32_t expected) {
    CHECK_EQ_UINT(expected, count);
    for (uint32_t i = 0; i < expected && i < count; i++) CHECK(same_entity(entities[i], cameras[i]));
}

TEST(get_cameras_sorts_them_by_order_then_index_and_drops_one_whose_camera_is_removed_or_entity_destroyed) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity entities[4];
    const int32_t orders[4] = {3, -1, 2, 0};
    for (int i = 0; i < 4; i++) entities[i] = camera_of(world, (cog_camera){.order = orders[i]});
    uint32_t count;
    const cog_entity *sorted = scene_api->get_cameras(scene, &count);
    check_cameras(sorted, count, (cog_entity[]){entities[1], entities[3], entities[2], entities[0]}, 4);
    // Asked again unchanged, the same list.
    CHECK_EQ_PTR(sorted, scene_api->get_cameras(scene, nullptr));
    put(world, entities[2], scene_api->camera_component(), nullptr);
    const cog_entity *after = scene_api->get_cameras(scene, &count);
    check_cameras(after, count, (cog_entity[]){entities[1], entities[3], entities[0]}, 3);
    // The earlier list stays as it was until the next update.
    check_cameras(sorted, 4, (cog_entity[]){entities[1], entities[3], entities[2], entities[0]}, 4);
    // A changed order sorts it again; cameras of one order go by entity index.
    ((cog_camera *)ecs_api->entity_write(world, entities[0], scene_api->camera_component()))->order = -5;
    ((cog_camera *)ecs_api->entity_write(world, entities[3], scene_api->camera_component()))->order = -1;
    after = scene_api->get_cameras(scene, &count);
    check_cameras(after, count, (cog_entity[]){entities[0], entities[1], entities[3]}, 3);
    destroy(world, entities[1]);
    after = scene_api->get_cameras(scene, &count);
    check_cameras(after, count, (cog_entity[]){entities[0], entities[3]}, 2);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(get_cameras_of_scene_0_gives_null_and_0_silently_and_of_a_stale_scene_logs_it) {
    uint32_t count = 7;
    CHECK(!scene_api->get_cameras((cog_scene){}, &count));
    CHECK_EQ_UINT(0, count);
    cog_world world = ecs_api->world_create();
    cog_scene stale = scene_api->create(world);
    scene_api->destroy(stale);
    EXPECT_ERROR("is stale");
    count = 7;
    CHECK(!scene_api->get_cameras(stale, &count));
    CHECK_EQ_UINT(0, count);
    CHECK(strstr(core_api->get_last_error(), "scene_api->get_cameras: scene 0x") && strstr(core_api->get_last_error(), "is stale"));
    ecs_api->world_destroy(world);
}

TEST(a_zero_filled_cameras_projection_is_60_degrees_perspective_from_0_1_to_1000) {
    cog_camera camera = {};
    check_mat4(cog_mat4_perspective(cog_deg_to_rad(60), 16.0f / 9, 0.1f, 1000),
               scene_camera_projection(&camera, 1280, 720));
}

TEST(a_perspective_cameras_own_field_of_view_and_planes_replace_the_defaults) {
    cog_camera camera = {.fov_y = 1.2f, .near_plane = 0.5f, .far_plane = 50};
    check_mat4(cog_mat4_perspective(1.2f, 2, 0.5f, 50), scene_camera_projection(&camera, 800, 400));
}

TEST(an_orthographic_camera_of_height_0_maps_one_unit_to_one_pixel) {
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC};
    cog_mat4 projection = scene_camera_projection(&camera, 1280, 720);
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
    check_mat4(cog_mat4_ortho(-10, 10, -5, 5, -5, 5), scene_camera_projection(&camera, 400, 200));
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

TEST(a_viewport_is_its_fractions_of_the_target_rounded_to_whole_pixels_and_clamped_and_all_zero_the_whole_target) {
    const cog_size size = {640, 201};
    check_rect((cog_rect){0, 0, 640, 201}, scene_camera_viewport(&(cog_camera){}, size));
    // Halves sharing an edge neither overlap nor leave a gap, measured from the top left.
    check_rect((cog_rect){0, 0, 640, 101}, scene_camera_viewport(&(cog_camera){.viewport = {0, 0, 1, 0.5f}}, size));
    check_rect((cog_rect){0, 101, 640, 100},
               scene_camera_viewport(&(cog_camera){.viewport = {0, 0.5f, 1, 0.5f}}, size));
    check_rect((cog_rect){320, 0, 320, 201},
               scene_camera_viewport(&(cog_camera){.viewport = {0.5f, 0, 0.5f, 1}}, size));
    // Clamped to the target, and empty where it lies outside it.
    check_rect((cog_rect){480, 0, 160, 201},
               scene_camera_viewport(&(cog_camera){.viewport = {0.75f, -1, 1, 3}}, size));
    check_rect((cog_rect){640, 0, 0, 201}, scene_camera_viewport(&(cog_camera){.viewport = {2, 0, 1, 1}}, size));
}

// ---- rays and target pixels over the target of the camera's last render, kept here through scene's private header

// The size of the target the cameras made here last rendered into.
static const cog_size rendered_size = {640, 200};

// A camera entity of scene's world at the origin with camera, as if it last rendered into a target of rendered_size.
static cog_entity rendered_camera(cog_scene scene, cog_world world, cog_camera camera) {
    cog_entity entity = camera_of(world, camera);
    scene_camera_set_rendered(scene_get_camera_list(scene, "test"), entity, rendered_size);
    return entity;
}

static void check_vec2(cog_vec2 expected, cog_vec2 actual, double tolerance) {
    CHECK_EQ_FLOAT(expected.x, actual.x, tolerance);
    CHECK_EQ_FLOAT(expected.y, actual.y, tolerance);
}

static void check_vec3(cog_vec3 expected, cog_vec3 actual, double tolerance) {
    CHECK_EQ_FLOAT(expected.x, actual.x, tolerance);
    CHECK_EQ_FLOAT(expected.y, actual.y, tolerance);
    CHECK_EQ_FLOAT(expected.z, actual.z, tolerance);
}

// Checks that both calls on camera give false and write zeros over what their outputs held.
static void check_false_and_zeros(cog_scene scene, cog_entity camera) {
    cog_ray ray = {{1, 1, 1}, {1, 0, 0}};
    cog_vec2 pixel = {7, 7};
    CHECK(!scene_api->camera_get_ray(scene, camera, (cog_vec2){10, 10}, &ray));
    check_vec3((cog_vec3){}, ray.origin, 0);
    check_vec3((cog_vec3){}, ray.direction, 0);
    CHECK(!scene_api->camera_get_target_pixel(scene, camera, (cog_vec3){0, 0, -10}, &pixel));
    check_vec2((cog_vec2){}, pixel, 0);
}

TEST(before_the_cameras_first_render_both_give_false_and_zeros_silently) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity eye = camera_of(world, (cog_camera){});
    check_false_and_zeros(scene, eye);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(camera_0_gives_false_silently_and_an_entity_without_a_camera_stale_or_not_sets_the_last_error) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity plain = make(world, false, (cog_entity){}, nullptr);
    cog_entity stale = camera_of(world, (cog_camera){});
    destroy(world, stale);
    check_false_and_zeros(scene, (cog_entity){});
    check_false_and_zeros((cog_scene){}, plain);
    EXPECT_ERROR("camera has no camera");
    check_false_and_zeros(scene, plain);
    CHECK_EQ_STR("scene_api->camera_get_target_pixel: camera has no camera", core_api->get_last_error());
    cog_ray ray;
    CHECK(!scene_api->camera_get_ray(scene, plain, (cog_vec2){}, &ray));
    CHECK_EQ_STR("scene_api->camera_get_ray: camera has no camera", core_api->get_last_error());
    cog_vec2 pixel;
    CHECK(!scene_api->camera_get_target_pixel(scene, stale, (cog_vec3){}, &pixel));
    CHECK_EQ_STR("scene_api->camera_get_target_pixel: camera has no camera", core_api->get_last_error());
    CHECK(!scene_api->camera_get_ray(scene, stale, (cog_vec2){}, &ray));
    CHECK_EQ_STR("scene_api->camera_get_ray: camera has no camera", core_api->get_last_error());
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// Checks that eye's ray through pixel, inside its viewport, is true, and that points along it map back to pixel,
// shown from 1 unit along it.
static void check_round_trip(cog_scene scene, cog_entity eye, cog_vec2 pixel) {
    cog_ray ray;
    CHECK(scene_api->camera_get_ray(scene, eye, pixel, &ray));
    CHECK_EQ_FLOAT(1, cog_vec3_length(ray.direction), 1e-5);
    const float along[] = {0, 1, 10, 100, 500};
    for (size_t i = 0; i < sizeof along / sizeof *along; i++) {
        cog_vec2 back;
        bool shown = scene_api->camera_get_target_pixel(
            scene, eye, cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, along[i])), &back);
        CHECK(shown || !along[i]);
        check_vec2(pixel, back, 0.02);
    }
}

TEST(points_along_a_pixels_ray_map_back_to_it_for_perspective_and_orthographic_cameras_with_and_without_a_viewport) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    const cog_quat turned = cog_quat_from_euler(0.3f, 1.1f, -0.2f);
    const cog_camera cameras[] = {
        {},
        {.fov_y = 1.2f, .near_plane = 0.5f, .far_plane = 2000, .viewport = {0.25f, 0.5f, 0.5f, 0.5f}},
        {.projection = COG_CAMERA_ORTHOGRAPHIC},
        {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 30, .viewport = {0.5f, 0, 0.5f, 1}},
    };
    for (size_t i = 0; i < sizeof cameras / sizeof *cameras; i++) {
        cog_entity eye = rendered_camera(scene, world, cameras[i]);
        *transform_of(world, eye) = (cog_transform){{3, -2, 7}, turned, one};
        cog_rect v = scene_camera_viewport(&cameras[i], rendered_size);
        const cog_vec2 pixels[] = {{v.x + 0.5f, v.y + 0.5f},
                                   {v.x + v.w / 2, v.y + v.h / 2},
                                   {v.x + v.w - 0.5f, v.y + 10},
                                   {v.x + 3, v.y + v.h - 0.5f}};
        for (size_t j = 0; j < sizeof pixels / sizeof *pixels; j++) check_round_trip(scene, eye, pixels[j]);
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(a_ray_starts_on_the_near_plane_and_runs_down_minus_z_through_the_viewports_centre) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity eye = rendered_camera(scene, world, (cog_camera){.near_plane = 0.5f, .viewport = {0.5f, 0, 0.5f, 1}});
    // Moved by a write, with no update: the ray starts where the entity is now.
    transform_of(world, eye)->position = (cog_vec3){1, 2, 3};
    cog_ray ray;
    CHECK(scene_api->camera_get_ray(scene, eye, (cog_vec2){480, 100}, &ray));
    check_vec3((cog_vec3){1, 2, 2.5f}, ray.origin, 1e-5);
    check_vec3((cog_vec3){0, 0, -1}, ray.direction, 1e-6);
    // Orthographic, one unit a pixel, every ray runs down -Z from its own point of the near plane.
    eye = rendered_camera(scene, world, (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC});
    CHECK(scene_api->camera_get_ray(scene, eye, (cog_vec2){320 + 40, 100 - 30}, &ray));
    check_vec3((cog_vec3){40, 30, 1000}, ray.origin, 1e-3);
    check_vec3((cog_vec3){0, 0, -1}, ray.direction, 1e-6);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(in_split_screen_a_pixel_of_the_left_viewport_is_the_left_cameras_and_the_right_ones_ray_runs_past_its_edge) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity left = rendered_camera(scene, world, (cog_camera){.viewport = {0, 0, 0.5f, 1}});
    cog_entity right = rendered_camera(scene, world, (cog_camera){.viewport = {0.5f, 0, 0.5f, 1}, .order = 1});
    const cog_vec2 pixel = {100, 60};
    cog_ray ray;
    CHECK(scene_api->camera_get_ray(scene, left, pixel, &ray));
    CHECK(!scene_api->camera_get_ray(scene, right, pixel, &ray));
    CHECK_EQ_FLOAT(1, cog_vec3_length(ray.direction), 1e-5);
    // 380 pixels left of the right camera's centre, past its viewport's edge, the ray leans left of -Z and up, and its
    // points map back to the pixel, though that camera does not show them.
    CHECK(ray.direction.x < 0 && ray.direction.y > 0);
    cog_vec2 back;
    CHECK(!scene_api->camera_get_target_pixel(scene, right, cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, 50)),
                                       &back));
    check_vec2(pixel, back, 0.02);
    // The edge between them is the right camera's.
    CHECK(!scene_api->camera_get_ray(scene, left, (cog_vec2){320, 60}, &ray));
    CHECK(scene_api->camera_get_ray(scene, right, (cog_vec2){320, 60}, &ray));
    CHECK(scene_api->camera_get_ray(scene, left, (cog_vec2){319.5f, 60}, &ray));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(a_position_outside_the_viewport_or_nearer_than_near_or_past_far_is_not_shown_but_one_hidden_or_off_its_layers_is) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    // A right angle across 200 pixels: at 100 units, a unit a pixel.
    cog_entity eye = rendered_camera(scene, world,
                                     (cog_camera){.fov_y = 3.14159265f / 2,
                                                  .near_plane = 10,
                                                  .far_plane = 200,
                                                  .viewport = {0.25f, 0, 0.5f, 1},
                                                  .layers = 2});
    cog_vec2 pixel;
    CHECK(scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){30, 40, -100}, &pixel));
    check_vec2((cog_vec2){320 + 30, 100 - 40}, pixel, 1e-3);
    // Outside the viewport, 160 pixels either side of its centre.
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){170, 0, -100}, &pixel));
    check_vec2((cog_vec2){490, 100}, pixel, 1e-3);
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){0, -120, -100}, &pixel));
    check_vec2((cog_vec2){320, 220}, pixel, 1e-3);
    // Nearer than near, and past far.
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){3, 0, -5}, &pixel));
    check_vec2((cog_vec2){320 + 60, 100}, pixel, 1e-3);
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){0, 300, -300}, &pixel));
    check_vec2((cog_vec2){320, 0}, pixel, 1e-3);
    // Behind an entity in front of it, and in no layer of the camera's: geometry and layers do not apply to a position.
    cog_entity wall = make(world, false, (cog_entity){}, nullptr);
    put(world, wall, scene_api->mesh_component(), &(cog_mesh){scene_api->mesh_get("cog:meshes/quad").id});
    *transform_of(world, wall) = (cog_transform){{0, 0, -50}, cog_quat_identity(), {500, 500, 1}};
    put(world, wall, scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 2});
    cog_entity hidden = make(world, false, (cog_entity){}, nullptr);
    transform_of(world, hidden)->position = (cog_vec3){10, 10, -150};
    put(world, hidden, scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 1});
    cog_mat4 at = scene_api->entity_world_transform(world, hidden);
    CHECK(scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){at.m[12], at.m[13], at.m[14]}, &pixel));
    check_vec2((cog_vec2){320 + 10 * 100 / 150.0f, 100 - 10 * 100 / 150.0f}, pixel, 1e-3);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(behind_a_perspective_camera_the_pixel_is_mirrored_back_in_its_plane_far_outside_and_orthographic_not_mirrored) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity eye = rendered_camera(scene, world, (cog_camera){.fov_y = 3.14159265f / 2});
    // Behind and to the left, and below: left of the centre and below it, as an off-screen marker points.
    cog_vec2 pixel;
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){-30, -10, 100}, &pixel));
    check_vec2((cog_vec2){320 - 30, 100 + 10}, pixel, 1e-3);
    // In the camera's own plane, far outside the target on its side.
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){-5, 0, 0}, &pixel));
    CHECK(pixel.x < -1e5f);
    CHECK_EQ_FLOAT(100, pixel.y, 1e-3);
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){0, 5, 0}, &pixel));
    CHECK(pixel.y < -1e5f);
    // Orthographic, behind it but past its near plane of -1000, at its own pixel: nothing to mirror.
    eye = rendered_camera(scene, world, (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC});
    CHECK(scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){-30, -10, 100}, &pixel));
    check_vec2((cog_vec2){320 - 30, 100 + 10}, pixel, 1e-3);
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, (cog_vec3){-30, -10, 1500}, &pixel));
    check_vec2((cog_vec2){320 - 30, 100 + 10}, pixel, 1e-3);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

#include "offscreen.h"

static cog_gfx_shader colored_shader;
static cog_material colored_material;

// The shader and material drawing each entity in the linear colour of its instance component, settled.
static bool make_colored(void) {
    colored_shader = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    colored_material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = colored_shader,
                                                                        .instance_component = sized_component(16)});
    return settle_shader(colored_shader) && settle_shader(gfx_api->shader_get("cog:shaders/clear"));
}

// An entity outside the tree drawing the quad in colour, w by h, at x, y, z, in layers.
static cog_entity quad(float x, float y, float z, float w, float h, cog_color color, uint32_t layers) {
    const cog_transform transform = {{x, y, z}, cog_quat_identity(), {w, h, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    const float linear[4] = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 1};
    const cog_visibility visibility = {true, layers};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), sized_component(16),
                                               scene_api->visibility_component()},
                       (const void *const[]){&transform, &mesh, &colored_material, linear, &visibility}, 5);
}

// A cameran entity of the scene's world at the origin, looking down -Z, with camera.
static cog_entity camera(cog_camera camera) {
    return camera_of(scene_world, camera);
}

// Sets eye's camera to camera.
static void set_camera(cog_entity eye, cog_camera camera) {
    *(cog_camera *)ecs_api->entity_write(scene_world, eye, scene_api->camera_component()) = camera;
}

// The scene over a world of its own, with the colored material settled: false if the engine quits first.
static bool make_colored_scene(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    return make_colored();
}

static const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255}, blue = {0, 0, 255, 255},
                       yellow = {255, 255, 0, 255}, white = {255, 255, 255, 255}, black = {0, 0, 0, 255};

// An orthographic camera, one unit a pixel of its viewport.
#define PIXELS .projection = COG_CAMERA_ORTHOGRAPHIC

static const float right_angle = 3.14159265f / 2;

// ---- fov_y, near, far and height as set; a square stays square in a 2:1 viewport

static void projecting(void) {
    CHECK(make_colored_scene());
    // At 100 units, a 90 degree field of view shows 200 units across the target's 200 pixels.
    cog_entity eye = camera((cog_camera){.fov_y = right_angle, .clear_color = blue});
    quad(0, 0, -100, 100, 100, white, 1);
    PROBE({320, 100, WHITE}, {274, 100, WHITE}, {266, 100, BLUE}, {320, 54, WHITE}, {320, 46, BLUE}, {320, 20, BLUE});
    // The default 60 degrees shows less, so the square is larger.
    set_camera(eye, (cog_camera){.clear_color = blue});
    PROBE({320, 20, WHITE}, {240, 100, WHITE}, {220, 100, BLUE});
    // Past the far plane, or nearer than the near one, it is not drawn.
    set_camera(eye, (cog_camera){.fov_y = right_angle, .far_plane = 50, .clear_color = blue});
    PROBE({320, 100, BLUE});
    set_camera(eye, (cog_camera){.fov_y = right_angle, .near_plane = 150, .clear_color = blue});
    PROBE({320, 100, BLUE});
    set_camera(eye, (cog_camera){.fov_y = right_angle, .near_plane = 50, .far_plane = 150, .clear_color = blue});
    PROBE({320, 100, WHITE});
    // Orthographic, 100 units high on 200 pixels: two pixels a unit.
    set_camera(eye, (cog_camera){PIXELS, .height = 100, .clear_color = blue});
    PROBE({224, 100, WHITE}, {216, 100, BLUE}, {416, 100, WHITE}, {424, 100, BLUE}, {320, 2, WHITE});
    // Height 0: a pixel a unit.
    set_camera(eye, (cog_camera){PIXELS, .clear_color = blue});
    PROBE({274, 100, WHITE}, {266, 100, BLUE}, {320, 46, BLUE});
    // In a viewport of 400 by 200, at 2:1, the square is still 100 by 100 pixels, around the viewport's centre.
    set_camera(eye, (cog_camera){.fov_y = right_angle, .viewport = {0, 0, 0.625f, 1}, .clear_color = blue});
    PROBE({200, 100, WHITE}, {154, 100, WHITE}, {146, 100, BLUE}, {246, 100, WHITE}, {254, 100, BLUE},
          {200, 54, WHITE}, {200, 46, BLUE}, {200, 146, WHITE}, {200, 154, BLUE});
}

BODY(projecting)

TEST_CHILD(projects) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_projecting);
}

TEST(fov_y_near_far_and_an_orthographic_height_change_the_image_as_set_and_a_square_stays_square_in_a_2_to_1_viewport) {
    struct test_child child;
    SPAWN(projects, &child);
    check_child(&child);
}

// ---- the camera's entity places and aims it

static void following_the_entity(void) {
    CHECK(make_colored_scene());
    cog_entity eye = camera((cog_camera){.fov_y = right_angle, .clear_color = blue});
    // An entity above the camera, along +Y, shows in the target's upper half.
    quad(0, 50, -100, 20, 20, white, 1);
    PROBE({320, 50, WHITE}, {320, 150, BLUE});
    // Moved up past it, the camera sees it below its centre.
    transform_of(scene_world, eye)->position = (cog_vec3){0, 100, 0};
    PROBE({320, 150, WHITE}, {320, 50, BLUE});
    // Turned a quarter to the left, toward -X, it sees an entity there at its centre, and the first one no more.
    *transform_of(scene_world, eye) =
        (cog_transform){{}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, right_angle), one};
    cog_entity side = quad(-100, 0, 0, 20, 20, red, 1);
    transform_of(scene_world, side)->rotation = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, right_angle);
    PROBE({320, 100, RED}, {320, 50, BLUE});
}

BODY(following_the_entity)

TEST_CHILD(follows_the_entity) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_following_the_entity);
}

TEST(moving_and_turning_the_cameras_entity_moves_the_image_and_an_entity_along_plus_y_shows_in_the_upper_half) {
    struct test_child child;
    SPAWN(follows_the_entity, &child);
    check_child(&child);
}

// ---- split screen, and all zero covering the whole target

static void splitting(void) {
    CHECK(make_colored_scene());
    cog_entity left = camera((cog_camera){PIXELS, .viewport = {0, 0, 0.5f, 1}, .clear_color = red});
    cog_entity right = camera((cog_camera){PIXELS, .viewport = {0.5f, 0, 0.5f, 1}, .order = 1, .clear_color = green});
    quad(0, 0, -10, 50, 50, white, 1);
    // Each half shows the entity at its centre, on its own camera's clear, the later one leaving the earlier's half.
    PROBE({160, 100, WHITE}, {480, 100, WHITE}, {20, 100, RED}, {300, 100, RED}, {340, 100, GREEN},
          {620, 100, GREEN}, {320, 100, GREEN}, {319, 100, RED});
    // All zero, the one camera left covers the whole target.
    put(scene_world, right, scene_api->camera_component(), nullptr);
    set_camera(left, (cog_camera){PIXELS, .clear_color = red});
    PROBE({320, 100, WHITE}, {20, 100, RED}, {620, 100, RED}, {300, 100, WHITE}, {290, 100, RED});
}

BODY(splitting)

TEST_CHILD(splits) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_splitting);
}

TEST(two_cameras_with_viewports_on_each_half_draw_split_screen_and_all_zero_covers_the_whole_target) {
    struct test_child child;
    SPAWN(splits, &child);
    check_child(&child);
}

// ---- a camera drawing into its own target, which a later camera's material shows

// Draws the quad with the material's image at its UVs.
static const char imaged_wgsl[] = "#include cog:wgsl/scene\n"
                                  "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
                                  "@group(1) @binding(0) var image: texture_2d<f32>;\n"
                                  "@group(1) @binding(1) var image_sampler: sampler;\n"
                                  "struct Out { @builtin(position) position: vec4f, @location(0) uv: vec2f }\n"
                                  "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f,\n"
                                  "                    @location(2) uv: vec2f) -> Out {\n"
                                  "    let world = cog_world(i) * vec4f(p, 1.0);\n"
                                  "    return Out(scene.projection * scene.view * world, uv);\n"
                                  "}\n"
                                  "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
                                  "    return textureSample(image, image_sampler, in.uv);\n"
                                  "}\n";

static void drawing_into_a_texture(void) {
    CHECK(make_colored_scene());
    cog_gfx_texture image = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 64}, .render_target = true});
    // The first camera draws a green entity in its layers on red into the image.
    camera((cog_camera){PIXELS, .target = image, .layers = 2, .clear_color = red});
    quad(0, 0, -10, 20, 20, green, 2);
    // The second, keeping what the target holds, draws a quad showing the image, 200 pixels wide.
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), imaged_wgsl, nullptr, 0);
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    scene_api->material_set_binding(material, "image", (cog_gfx_bind){.texture = image});
    cog_gfx_sampler_desc nearest = {.filter = COG_GFX_FILTER_NEAREST, .address = COG_GFX_ADDRESS_CLAMP};
    scene_api->material_set_binding(material, "image_sampler",
                             (cog_gfx_bind){.sampler = gfx_api->sampler_create(core_api->new_resource_id(), &nearest)});
    camera((cog_camera){PIXELS, .order = 1, .keep_color = true});
    cog_entity shown = square((cog_entity){}, 0, 0, material);
    transform_of(scene_world, shown)->scale = (cog_vec3){200, 200, 1};
    CHECK(settle_shader(shader));
    // The image's centre is green, its edges red; around the quad, the target holds nothing the first camera drew.
    PROBE({320, 100, GREEN}, {320 - 90, 100, RED}, {320 + 90, 100, RED}, {320, 5, RED}, {20, 100, {0, 0, 0, 0}},
          {620, 100, {0, 0, 0, 0}});
}

BODY(drawing_into_a_texture)

TEST_CHILD(draws_into_a_texture) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_into_a_texture);
}

TEST(a_camera_with_its_own_target_draws_into_it_not_the_pipelines_and_a_later_cameras_material_binding_it_shows_it) {
    struct test_child child;
    SPAWN(draws_into_a_texture, &child);
    check_child(&child);
}

// ---- a world camera and a UI camera: layers, order, keep_color and keep_depth

static void layering(void) {
    CHECK(make_colored_scene());
    // Made first, the UI camera draws later by its order.
    cog_entity ui = camera((cog_camera){PIXELS, .layers = 2, .order = 1, .keep_color = true, .clear_color = black});
    cog_entity world = camera((cog_camera){PIXELS, .clear_color = blue});
    // The world's wide red entity, and the UI's green ones: one behind the red entity, one beside it.
    cog_entity wide = quad(0, 0, -10, 200, 100, red, 1);
    cog_entity behind = quad(0, 0, -20, 50, 50, green, 2), beside = quad(200, 0, -20, 50, 50, green, 2);
    scene_inspect(true);
    // Each camera draws only its layers' entities, and the UI, its depth cleared, over the world.
    PROBE({320, 100, GREEN}, {520, 100, GREEN}, {250, 100, RED}, {20, 100, BLUE});
    const scene_inspected_pass *p = passes_drawn(2);
    if (p) {
        CHECK(same_entity(world, p[0].camera));
        CHECK_EQ_UINT(1, p[0].layers);
        CHECK_EQ_UINT(1, p[0].draw_count);
        CHECK_EQ_UINT(1, p[0].draws[0].instance_count);
        CHECK(same_entity(wide, p[0].draws[0].entities[0]));
        CHECK(same_entity(ui, p[1].camera));
        CHECK_EQ_UINT(2, p[1].layers);
        CHECK_EQ_UINT(1, p[1].draw_count);
        CHECK_EQ_UINT(2, p[1].draws[0].instance_count);
        CHECK(same_entity(behind, p[1].draws[0].entities[0]));
        CHECK(same_entity(beside, p[1].draws[0].entities[1]));
    }
    // Keeping depth too, the UI tests against the world's: the red entity hides the green one behind it.
    cog_camera kept = *(const cog_camera *)ecs_api->entity_read(scene_world, ui, scene_api->camera_component());
    kept.keep_depth = true;
    set_camera(ui, kept);
    PROBE({320, 100, RED}, {520, 100, GREEN}, {20, 100, BLUE});
    // Without keep_color, the UI camera clears to its own colour.
    kept.keep_color = kept.keep_depth = false;
    set_camera(ui, kept);
    PROBE({320, 100, GREEN}, {520, 100, GREEN}, {250, 100, BLACK}, {20, 100, BLACK});
}

BODY(layering)

TEST_CHILD(camera_layers) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_layering);
}

TEST(a_ui_camera_of_layers_2_with_a_later_order_and_keep_color_draws_over_the_world_and_keep_depth_tests_its_depth) {
    struct test_child child;
    SPAWN(camera_layers, &child);
    check_child(&child);
}

// ---- a camera whose viewport leaves part of the target out clears only its viewport, colour and depth

static void clearing_a_viewport(void) {
    CHECK(make_colored_scene());
    // The whole target's camera draws a near red entity where the right half's centre is.
    camera((cog_camera){PIXELS, .clear_color = blue});
    quad(160, 0, -10, 100, 100, red, 1);
    // The right half's camera draws a farther yellow entity at its centre, in its own layers.
    cog_camera half = {PIXELS, .viewport = {0.5f, 0, 0.5f, 1}, .layers = 2, .order = 1, .clear_color = green};
    cog_entity right = camera(half);
    quad(0, 0, -50, 50, 50, yellow, 2);
    // Its clear covers its half alone: colour and depth, so its farther entity shows where the red one was.
    PROBE({480, 100, YELLOW}, {440, 100, GREEN}, {620, 100, GREEN}, {160, 100, BLUE}, {319, 100, BLUE});
    // Keeping depth, it clears colour alone, and the red entity's depth hides its own.
    half.keep_depth = true;
    set_camera(right, half);
    PROBE({480, 100, GREEN}, {440, 100, GREEN}, {160, 100, BLUE});
    // Keeping colour, it clears depth alone, over the red entity and the blue.
    half.keep_depth = false;
    half.keep_color = true;
    set_camera(right, half);
    PROBE({480, 100, YELLOW}, {440, 100, RED}, {620, 100, BLUE}, {160, 100, BLUE});
}

BODY(clearing_a_viewport)

TEST_CHILD(clears_a_viewport) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_clearing_a_viewport);
}

TEST(a_camera_whose_viewport_leaves_part_of_the_target_out_clears_only_its_viewport_colour_and_depth_as_it_keeps_them) {
    struct test_child child;
    SPAWN(clears_a_viewport, &child);
    check_child(&child);
}

// ---- keep_depth in the first camera drawing into a target clears it still

static void keeping_depth_alone(void) {
    CHECK(make_colored_scene());
    cog_entity first = camera((cog_camera){PIXELS, .keep_depth = true, .clear_color = blue});
    quad(0, 0, -10, 50, 50, white, 1);
    // Its depth buffer, new, and then the last frame's, would hide the entity at its own depth.
    PROBE({320, 100, WHITE}, {20, 100, BLUE});
    PROBE({320, 100, WHITE}, {20, 100, BLUE});
    // Split screen: the first camera, on the left half, clears the whole of the depth, so the right half's keeping it
    // finds no last frame's depth there either.
    set_camera(first, (cog_camera){PIXELS, .viewport = {0, 0, 0.5f, 1}, .clear_color = blue});
    camera((cog_camera){PIXELS, .viewport = {0.5f, 0, 0.5f, 1}, .order = 1, .keep_depth = true, .clear_color = blue});
    PROBE({160, 100, WHITE}, {480, 100, WHITE}, {620, 100, BLUE});
    PROBE({160, 100, WHITE}, {480, 100, WHITE}, {620, 100, BLUE});
}

BODY(keeping_depth_alone)

TEST_CHILD(keeps_depth_alone) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_keeping_depth_alone);
}

TEST(the_first_camera_drawing_into_a_target_in_a_frame_clears_all_its_depth_even_with_keep_depth_or_a_viewport) {
    struct test_child child;
    SPAWN(keeps_depth_alone, &child);
    check_child(&child);
}

// ---- rays and target pixels after a render: a quad at a world position draws at the pixel given for it, and a camera
// with its own target reads that target's size

static void anchoring(void) {
    CHECK(make_colored_scene());
    const cog_quat turned = cog_quat_from_euler(0.2f, -0.4f, 0.1f);
    cog_entity eye = camera((cog_camera){.fov_y = right_angle, .viewport = {0.25f, 0, 0.75f, 1}, .clear_color = blue});
    *transform_of(scene_world, eye) = (cog_transform){{5, -3, 20}, turned, one};
    // 80 units ahead of the camera, up and to the left, a quad facing it, 10 pixels across.
    cog_vec3 position =
        cog_mat4_transform_point(scene_api->entity_world_transform(scene_world, eye), (cog_vec3){-25, 10, -80});
    cog_entity marker = quad(position.x, position.y, position.z, 8, 8, red, 1);
    transform_of(scene_world, marker)->rotation = turned;
    cog_gfx_texture image = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {64, 48}, .render_target = true});
    cog_entity own = camera((cog_camera){PIXELS, .target = image, .layers = 2});
    // Before their first render, neither has target pixels.
    cog_vec2 pixel;
    CHECK(!scene_api->camera_get_target_pixel(scene, eye, position, &pixel));
    CHECK(!scene_api->camera_get_target_pixel(scene, own, (cog_vec3){}, &pixel));
    PROBE({480, 20, BLUE});
    CHECK(scene_api->camera_get_target_pixel(scene, eye, position, &pixel));
    CHECK(pixel.x > 160 + 15 && pixel.x < 400 && pixel.y > 15 && pixel.y < 100);
    int32_t x = (int32_t)pixel.x, y = (int32_t)pixel.y;
    PROBE({x, y, RED}, {x - 15, y, BLUE}, {x + 15, y, BLUE}, {x, y - 15, BLUE}, {x, y + 15, BLUE});
    // The pixel's ray runs through the position.
    cog_ray ray;
    CHECK(scene_api->camera_get_ray(scene, eye, pixel, &ray));
    cog_vec3 to = cog_vec3_sub(position, ray.origin);
    CHECK_EQ_FLOAT(0, cog_vec3_length(cog_vec3_sub(to, cog_vec3_scale(ray.direction, cog_vec3_dot(to, ray.direction)))),
                   1e-2);
    // The camera drawing into its own target reads its size: one unit a pixel, about its centre.
    CHECK(scene_api->camera_get_target_pixel(scene, own, (cog_vec3){3, 4, -10}, &pixel));
    CHECK_EQ_FLOAT(32 + 3, pixel.x, 1e-3);
    CHECK_EQ_FLOAT(24 - 4, pixel.y, 1e-3);
    CHECK(!scene_api->camera_get_ray(scene, own, (cog_vec2){100, 20}, &ray));
}

BODY(anchoring)

TEST_CHILD(anchors) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_anchoring);
}

TEST(after_a_render_a_quad_at_a_world_position_draws_at_its_target_pixel_and_an_own_target_gives_its_own_size) {
    struct test_child child;
    SPAWN(anchors, &child);
    check_child(&child);
}
