// Picking, built from entities (api.md, scene; architecture.md, Scene, Picking, and Errors): world bounds as Arvo's
// method gives them, and a scene {0}, a stale scene and NULL hits, in this process; then, in a child stepping an
// offscreen cog_test_run so meshes are ready, rays through cubes in a row, nearest first and cut at max, entities behind
// the origin or holding it, hidden entities and their children, entities without a mesh or one not ready, layers,
// entities moved, scaled and turned, hit where the last update left them, and misses, the child logging nothing.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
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
    cog_box moved = scene_box_transform(box, m);
    check_vec3(low, moved.min, 1e-5f);
    check_vec3(high, moved.max, 1e-5f);
}

// The thread's last error as it stands, for checking calls after it leave it.
#define LAST_ERROR(name)                                                                                               \
    char name[256];                                                                                                    \
    snprintf(name, sizeof name, "%s", core_api->get_last_error())

static const cog_ray along_x = {{0, 0, 0}, {1, 0, 0}};

TEST(scene_0_hits_nothing_silently_and_a_stale_scene_is_logged) {
    EXPECT_ERROR("scene_api->raycast: scene 0x");
    EXPECT_ERROR("scene_api->raycast_all: scene 0x");
    cog_scene_hit hits[2];
    LAST_ERROR(last);
    CHECK(!scene_api->raycast((cog_scene){}, along_x, UINT32_MAX, hits));
    CHECK_EQ_UINT(0, scene_api->raycast_all((cog_scene){}, along_x, UINT32_MAX, hits, 2));
    CHECK_EQ_STR(last, core_api->get_last_error());
    cog_scene stale = scene_api->create(ecs_api->world_create());
    scene_api->destroy(stale);
    CHECK(!scene_api->raycast(stale, along_x, UINT32_MAX, hits));
    CHECK(strstr(core_api->get_last_error(), "scene_api->raycast: scene 0x") && strstr(core_api->get_last_error(), " is stale"));
    CHECK_EQ_UINT(0, scene_api->raycast_all(stale, along_x, UINT32_MAX, hits, 2));
    CHECK(strstr(core_api->get_last_error(), "scene_api->raycast_all: scene 0x") &&
          strstr(core_api->get_last_error(), " is stale"));
}

TEST(null_hits_with_a_max_above_0_is_0_and_sets_the_last_error_and_with_max_0_is_0_silently) {
    EXPECT_ERROR("scene_api->raycast_all: hits is NULL");
    EXPECT_ERROR("scene_api->raycast: hit is NULL");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    LAST_ERROR(last);
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, along_x, UINT32_MAX, nullptr, 0));
    CHECK_EQ_STR(last, core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, along_x, UINT32_MAX, nullptr, 3));
    CHECK_EQ_STR("scene_api->raycast_all: hits is NULL", core_api->get_last_error());
    CHECK(!scene_api->raycast(scene, along_x, UINT32_MAX, nullptr));
    CHECK_EQ_STR("scene_api->raycast: hit is NULL", core_api->get_last_error());
    scene_api->destroy(scene);
}

// ---- with ready meshes, in an offscreen cog_test_run

static cog_scene scene;
static cog_world world;

static const cog_vec3 one = {1, 1, 1};

// A node under parent, {0} for a root, at transform, drawing mesh where it is not {0}, drained at once.
static cog_entity make(cog_entity parent, cog_transform transform, cog_mesh mesh) {
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(), scene_api->mesh_component()};
    cog_node links = {.parent = parent};
    const void *values[] = {&links, &transform, &mesh};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, mesh.id ? 3 : 2, &entity);
    drain(world, buffer);
    return entity;
}

// A node under parent drawing "cog:meshes/cube", whose bounds are -0.5 to 0.5, 2 units wide, at position.
static cog_entity cube(cog_entity parent, cog_vec3 position) {
    return make(parent, (cog_transform){position, cog_quat_identity(), {2, 2, 2}}, scene_api->mesh_get("cog:meshes/cube"));
}

// Steps until mesh is ready to pick: false if the engine quits first.
static bool step_until_ready(cog_mesh mesh) {
    while (!scene_mesh_ready(mesh, "test"))
        if (!platform_api->test_step()) return false;
    return true;
}

// The scene over a world of its own, with "cog:meshes/cube" ready: false if the engine quits first.
static bool make_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    return step_until_ready(scene_api->mesh_get("cog:meshes/cube"));
}

static void check_hit(cog_scene_hit hit, cog_entity entity, float distance, cog_vec3 position) {
    CHECK_EQ_UINT(entity.index, hit.entity.index);
    CHECK_EQ_UINT(entity.generation, hit.entity.generation);
    CHECK_EQ_FLOAT(distance, hit.distance, 1e-5f);
    check_vec3(position, hit.position, 1e-5f);
}

static void in_a_row(void) {
    CHECK(make_scene());
    // Made out of order, so the order hits come in is the distance's.
    cog_entity farthest = cube((cog_entity){}, (cog_vec3){30, 0, 0});
    cog_entity nearest = cube((cog_entity){}, (cog_vec3){10, 0, 0});
    cog_entity middle = cube((cog_entity){}, (cog_vec3){20, 0, 0});
    // Bounds come with the update.
    cog_ray ray = {{0, 0.5f, 0.25f}, {1, 0, 0}};
    cog_scene_hit hit;
    CHECK(!scene_api->raycast(scene, ray, UINT32_MAX, &hit));
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    cog_scene_hit hits[4];
    CHECK_EQ_UINT(3, scene_api->raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    check_hit(hits[1], middle, 19, (cog_vec3){19, 0.5f, 0.25f});
    check_hit(hits[2], farthest, 29, (cog_vec3){29, 0.5f, 0.25f});
    // Cut at max: the nearest.
    memset(hits, 0, sizeof hits);
    CHECK_EQ_UINT(2, scene_api->raycast_all(scene, ray, UINT32_MAX, hits, 2));
    check_hit(hits[0], nearest, 9, (cog_vec3){9, 0.5f, 0.25f});
    check_hit(hits[1], middle, 19, (cog_vec3){19, 0.5f, 0.25f});
    CHECK_EQ_UINT(0, hits[2].entity.index);
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, ray, UINT32_MAX, hits, 0));
    // From between them: the entity behind is skipped.
    ray.origin.x = 15;
    CHECK_EQ_UINT(2, scene_api->raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], middle, 4, (cog_vec3){19, 0.5f, 0.25f});
    check_hit(hits[1], farthest, 14, (cog_vec3){29, 0.5f, 0.25f});
    // From inside the middle one, which the ray leaves without entering; from its face, entered at once.
    ray.origin.x = 20;
    CHECK(scene_api->raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, farthest, 9, (cog_vec3){29, 0.5f, 0.25f});
    ray.origin.x = 19;
    CHECK(scene_api->raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, middle, 0, (cog_vec3){19, 0.5f, 0.25f});
    // Backwards from past the far one, and from any slant.
    ray = (cog_ray){{40, 0, 0}, {-1, 0, 0}};
    CHECK_EQ_UINT(3, scene_api->raycast_all(scene, ray, UINT32_MAX, hits, 4));
    check_hit(hits[0], farthest, 9, (cog_vec3){31, 0, 0});
    check_hit(hits[2], nearest, 29, (cog_vec3){11, 0, 0});
    ray = (cog_ray){{10, 10, 9.5f}, cog_vec3_normalize((cog_vec3){0, -1, -1})};
    CHECK(scene_api->raycast(scene, ray, UINT32_MAX, &hit));
    check_hit(hit, nearest, 9 * sqrtf(2), (cog_vec3){10, 1, 0.5f});
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static void left_out(void) {
    CHECK(make_scene());
    cog_ray ray = {{0, 0, 0}, {1, 0, 0}};
    cog_scene_hit hits[4];
    // Hidden, and under a hidden parent whose own bounds lie off the ray.
    cog_entity hidden = cube((cog_entity){}, (cog_vec3){10, 0, 0});
    put(world, hidden, scene_api->visibility_component(), &(cog_visibility){.visible = false, .layers = 1});
    cog_entity parent = cube((cog_entity){}, (cog_vec3){0, 50, 0});
    put(world, parent, scene_api->visibility_component(), &(cog_visibility){.visible = false, .layers = 1});
    cog_entity child = cube(parent, (cog_vec3){10, -25, 0}); // at 20, 0, 0 in the world, its parent scaling it by 2
    // A mesh taken away, and layers sharing no bit.
    cog_entity meshless = cube((cog_entity){}, (cog_vec3){30, 0, 0});
    put(world, meshless, scene_api->mesh_component(), nullptr);
    cog_entity layered = cube((cog_entity){}, (cog_vec3){40, 0, 0});
    put(world, layered, scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 6});
    scene_api->update(scene);
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, ray, 1, hits, 4));
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, ray, 0, hits, 4));
    // Each counts once what it was left out for is gone, and the scene updated.
    CHECK_EQ_UINT(1, scene_api->raycast_all(scene, ray, 4, hits, 4));
    check_hit(hits[0], layered, 39, (cog_vec3){39, 0, 0});
    put(world, parent, scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 1});
    CHECK_EQ_UINT(0, scene_api->raycast_all(scene, ray, 1, hits, 4));
    scene_api->update(scene);
    CHECK_EQ_UINT(1, scene_api->raycast_all(scene, ray, 1, hits, 4));
    check_hit(hits[0], child, 18, (cog_vec3){18, 0, 0});
    put(world, hidden, scene_api->visibility_component(), nullptr);
    put(world, meshless, scene_api->mesh_component(), &(cog_mesh){scene_api->mesh_get("cog:meshes/cube").id});
    scene_api->update(scene);
    CHECK_EQ_UINT(4, scene_api->raycast_all(scene, ray, 3, hits, 4));
    check_hit(hits[0], hidden, 9, (cog_vec3){9, 0, 0});
    check_hit(hits[1], child, 18, (cog_vec3){18, 0, 0});
    check_hit(hits[2], meshless, 29, (cog_vec3){29, 0, 0});
    check_hit(hits[3], layered, 39, (cog_vec3){39, 0, 0});
    // A mesh not ready yet has no bounds: its entity counts once it is, and the scene updated.
    static const float corners[] = {-1, -1, -1, 1, 1, 1, 1, -1, 1};
    cog_mesh fresh = scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                     COG_BYTES(corners), (cog_bytes){});
    cog_entity waiting = make((cog_entity){}, (cog_transform){{5, 0, 0}, cog_quat_identity(), one}, fresh);
    scene_api->update(scene);
    cog_scene_hit hit;
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    CHECK_EQ_UINT(hidden.index, hit.entity.index);
    CHECK(step_until_ready(fresh));
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, waiting, 4, (cog_vec3){4, 0, 0});
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    scene_api->mesh_destroy(fresh);
}

static void moved(void) {
    CHECK(make_scene());
    cog_entity parent = make((cog_entity){}, (cog_transform){{}, cog_quat_identity(), one}, (cog_mesh){});
    cog_entity entity = cube(parent, (cog_vec3){10, 0, 0});
    cog_ray ray = {{0, 0, 0}, {1, 0, 0}};
    cog_scene_hit hit;
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 9, (cog_vec3){9, 0, 0});
    // Moved, scaled and turned, then its parent moved: each hit where it was until the next update, then where it is.
    transform_of(world, entity)->position = (cog_vec3){20, 0, 0};
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 9, (cog_vec3){9, 0, 0});
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 19, (cog_vec3){19, 0, 0});
    transform_of(world, entity)->scale = (cog_vec3){8, 8, 8};
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 16, (cog_vec3){16, 0, 0});
    *transform_of(world, entity) = (cog_transform){
        {20, 0, 0}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 3.14159265f / 4), {2, 2, 2}};
    scene_api->update(scene);
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 20 - sqrtf(2), (cog_vec3){20 - sqrtf(2), 0, 0});
    transform_of(world, parent)->position = (cog_vec3){0, 0, 5};
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 20 - sqrtf(2), (cog_vec3){20 - sqrtf(2), 0, 0});
    scene_api->update(scene);
    CHECK(!scene_api->raycast(scene, ray, 1, &hit));
    ray.origin.z = 5;
    CHECK(scene_api->raycast(scene, ray, 1, &hit));
    check_hit(hit, entity, 20 - sqrtf(2), (cog_vec3){20 - sqrtf(2), 0, 5});
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static void missing(void) {
    CHECK(make_scene());
    cube((cog_entity){}, (cog_vec3){10, 0, 0});
    scene_api->update(scene);
    cog_scene_hit hits[2];
    LAST_ERROR(last);
    static const cog_ray misses[] = {
        {{0, 0, 0}, {-1, 0, 0}},  // away from it
        {{0, 1.5f, 0}, {1, 0, 0}}, // past its top
        {{0, 0, 0}, {0, 0, 1}},    // along its side, in no slab
        {{0, 0, 0}, {0, 0, 0}},    // nowhere
    };
    for (size_t i = 0; i < sizeof misses / sizeof *misses; i++) {
        CHECK(!scene_api->raycast(scene, misses[i], UINT32_MAX, hits));
        CHECK_EQ_UINT(0, scene_api->raycast_all(scene, misses[i], UINT32_MAX, hits, 2));
    }
    CHECK_EQ_STR(last, core_api->get_last_error());
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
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
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 64}}, body, nullptr));
}

TEST(rays_hit_the_shown_meshed_entities_of_their_layers_where_the_last_update_left_their_bounds_nearest_first) {
    struct test_child child;
    SPAWN(picks, &child);
    check_child(&child);
}
