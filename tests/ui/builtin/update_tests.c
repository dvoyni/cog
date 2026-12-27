// What ui_api->update derives, through cog.h, each in a child stepping a headless cog_test_run of a 640 by 200 target
// (api.md, ui; architecture.md, UI): roots under an orthographic camera laid out in its viewport, inside the safe area,
// their transforms and boxes at the right pixels, +Y down from the viewport's top left, in the camera's units, the
// tree gathered depth first, a node that is no element left out and an element below it a free root; free roots at
// their own size, their positions the game's, one showing a sprite at the sprite's pivot; roots covering the screen;
// a sprite's size and ratio; a hidden element left out with all inside it; a still screen writing, stamping, uploading
// and allocating nothing in ui on its later updates; an element removed keeping its transform and losing its box;
// texts in the default font wrapped at their boxes' widths, to a ratio, and at two widths, logged; a row laid out again
// around an icon whose shape arrives, and around a prebaked atlas's sprites; and ui reaching platform, ecs and scene
// through the registry.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "ui/builtin/ui.h"
#include "cog.h"
#include "ecs_calls.h"
#include "gfx/images.h"
#include "platform_calls.h"
#include "scene_calls.h"
#include "run.h"
#include "test.h"
#include "ui/stand_ins.h"

#include <math.h>
#include <string.h>

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {640, 200}}, body, nullptr));
}

static cog_world world;
static cog_scene scene;
static cog_ui ui;

// Applies buffer to the world at once.
static void drain(cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

// The update callback: the ui's update, then the scene's where update_scene is set, as a game's update ends.
static bool update_scene;

static void update_ui(void *) {
    if (ui.id) ui_api->update(ui);
    if (update_scene) scene_api->update(scene);
}

// A node under parent with count more components of values, drained at once.
static cog_entity node_with(cog_entity parent, const cog_component *components, const void *const *values,
                            uint32_t count) {
    cog_component all[4] = {scene_api->node_component()};
    const cog_node node = {.parent = parent};
    const void *all_values[4] = {&node};
    for (uint32_t i = 0; i < count; i++) all[i + 1] = components[i], all_values[i + 1] = values[i];
    cog_entity entity = {};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, all, all_values, count + 1, &entity);
    drain(buffer);
    return entity;
}

// The world, its scene and its ui, with an orthographic camera at the origin of the given height, a node.
static cog_entity make_ui(float height) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);
    platform_api->on_update(update_ui, nullptr);
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height};
    return node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&transform, &camera}, 2);
}

// An element under parent, without a transform.
static cog_entity element(cog_entity parent, cog_ui_element e) {
    return node_with(parent, (const cog_component[]){ui_api->element_component()}, (const void *const[]){&e}, 1);
}

static void check_rect(cog_rect expected, cog_rect actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 0);
    CHECK_EQ_FLOAT(expected.y, actual.y, 0);
    CHECK_EQ_FLOAT(expected.w, actual.w, 0);
    CHECK_EQ_FLOAT(expected.h, actual.h, 0);
}

// entity's box, which it must have.
static cog_ui_box box_of(cog_entity entity) {
    const cog_ui_box *box = ecs_api->entity_read(world, entity, ui_api->box_component());
    return box ? *box : (cog_ui_box){{-1, -1, -1, -1}, {-1, -1, -1, -1}};
}

// entity's position, which it must have, and where the next scene update places it in the world.
static void check_position(cog_vec3 local, cog_vec2 in_world, cog_entity entity) {
    const cog_transform *transform = ecs_api->entity_read(world, entity, scene_api->transform_component());
    CHECK(transform);
    CHECK_EQ_FLOAT(local.x, transform->position.x, 0);
    CHECK_EQ_FLOAT(local.y, transform->position.y, 0);
    CHECK_EQ_FLOAT(local.z, transform->position.z, 0);
    CHECK_EQ_FLOAT(1, transform->scale.x, 0);
    cog_mat4 m = scene_api->entity_world_transform(world, entity);
    CHECK_EQ_FLOAT(in_world.x, m.m[12], 0);
    CHECK_EQ_FLOAT(in_world.y, m.m[13], 0);
}

// ---- ui reaching platform through the registry

// Each update reading the loop's time, for its fields' carets, through the counting platform.
static void updating_through_a_counting_platform(void) {
    cog_entity camera = make_ui(0);
    element(camera, (cog_ui_element){.width = 200, .height = 100});
    int64_t read = TEST_PLATFORM_CALLS(loop_time);
    CHECK(platform_api->test_step());
    CHECK(TEST_PLATFORM_CALLS(loop_time) > read);
}

BODY(updating_through_a_counting_platform)

TEST_CHILD(ui_updates_through_a_counting_platform) {
    test_register_headless();
    cog_api_register(COG_PLATFORM_API, test_platform_calls_platform, nullptr);
    test_compose_stand_ins();
    run_offscreen(body_updating_through_a_counting_platform);
}

TEST(a_platform_wrapped_after_the_builtins_sees_uis_reads_of_the_loops_time_reach_it) {
    struct test_child child;
    SPAWN(ui_updates_through_a_counting_platform, &child);
    check_child(&child);
}

// ---- ui reaching ecs through the registry

// ui's components registered at its first create, its queries and command buffer made, and each update walking its
// queries and recording an element's box, applied at once, through the counting ecs.
static void updating_through_a_counting_ecs(void) {
    int64_t registered = TEST_ECS_CALLS(component_register), queries = TEST_ECS_CALLS(query_create);
    cog_entity camera = make_ui(0);
    CHECK(TEST_ECS_CALLS(component_register) > registered);
    CHECK(TEST_ECS_CALLS(query_create) > queries);
    element(camera, (cog_ui_element){.width = 200, .height = 100});
    int64_t walks = TEST_ECS_CALLS(query_chunks), recorded = TEST_ECS_CALLS(command_buffer_set_or_add);
    int64_t applied = TEST_ECS_CALLS(command_buffer_apply);
    CHECK(platform_api->test_step());
    CHECK(TEST_ECS_CALLS(query_chunks) > walks);
    CHECK(TEST_ECS_CALLS(command_buffer_set_or_add) > recorded);
    CHECK(TEST_ECS_CALLS(command_buffer_apply) > applied);
}

BODY(updating_through_a_counting_ecs)

TEST_CHILD(ui_updates_through_a_counting_ecs) {
    test_register_headless();
    cog_api_register(COG_ECS_API, test_ecs_calls_ecs, nullptr);
    test_compose_stand_ins();
    run_offscreen(body_updating_through_a_counting_ecs);
}

TEST(an_ecs_wrapped_after_the_builtins_sees_ui_register_its_components_make_and_walk_its_queries_and_record_and_apply_boxes) {
    struct test_child child;
    SPAWN(ui_updates_through_a_counting_ecs, &child);
    check_child(&child);
}

// ---- ui reaching scene through the registry

// ui's create finding its scene's world, and each update finding it again, bringing the scene's tree up to date, taking
// its camera's viewport, and reading the description of the material an element hands down, through the counting
// scene.
static void updating_through_a_counting_scene(void) {
    int64_t worlds = TEST_SCENE_CALLS(get_world);
    cog_entity camera = make_ui(0);
    CHECK(TEST_SCENE_CALLS(get_world) > worlds);
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/sprite"), .blend = COG_GFX_BLEND_ALPHA, .no_depth_write = true});
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100, .material = material});
    element(root, (cog_ui_element){.width = 50, .height = 20, .color = {255, 0, 0, 255}});
    worlds = TEST_SCENE_CALLS(get_world);
    int64_t trees = TEST_SCENE_CALLS(get_tree), settles = TEST_SCENE_CALLS(tree_settle);
    int64_t viewports = TEST_SCENE_CALLS(camera_viewport), descs = TEST_SCENE_CALLS(material_desc);
    CHECK(platform_api->test_step());
    CHECK(TEST_SCENE_CALLS(get_world) > worlds);
    CHECK(TEST_SCENE_CALLS(get_tree) > trees);
    CHECK(TEST_SCENE_CALLS(tree_settle) > settles);
    CHECK(TEST_SCENE_CALLS(camera_viewport) > viewports);
    CHECK(TEST_SCENE_CALLS(material_desc) > descs);
}

BODY(updating_through_a_counting_scene)

TEST_CHILD(ui_updates_through_a_counting_scene) {
    test_register_headless();
    cog_api_register(COG_SCENE_API, test_scene_calls_scene, nullptr);
    test_compose_stand_ins();
    run_offscreen(body_updating_through_a_counting_scene);
}

TEST(a_scene_wrapped_after_the_builtins_sees_ui_reach_its_world_tree_viewports_and_material_descriptions) {
    struct test_child child;
    SPAWN(ui_updates_through_a_counting_scene, &child);
    check_child(&child);
}

// ---- a root with a child of exact size, inside the safe area, at the right pixels

static void laid_out_in_the_safe_area(void) {
    platform_api->test_window_safe_area((cog_rect){10, 20, 600, 160});
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100, .padding = {4, 6, 0, 0}});
    cog_entity child = element(root, (cog_ui_element){.width = 50, .height = 20});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){10, 20, 200, 100}, box_of(root).rect);
    check_rect((cog_rect){14, 26, 196, 94}, box_of(root).content);
    check_rect((cog_rect){14, 26, 50, 20}, box_of(child).rect);
    // The viewport's top left is (-320, 100) under the camera, +Y up.
    check_position((cog_vec3){-310, 80, 0}, (cog_vec2){-310, 80}, root);
    check_position((cog_vec3){4, -6, 0}, (cog_vec2){-306, 74}, child);
}

BODY(laid_out_in_the_safe_area)

TEST_CHILD(ui_lays_out_in_the_safe_area) {
    test_compose_headless();
    run_offscreen(body_laid_out_in_the_safe_area);
}

TEST(ui_update_lays_a_root_out_in_the_safe_area) {
    struct test_child child;
    SPAWN(ui_lays_out_in_the_safe_area, &child);
    check_child(&child);
}

// ---- a camera's units and viewport: a camera of height 400 over 200 pixels makes a unit half a pixel

static void laid_out_in_camera_units(void) {
    cog_entity camera = make_ui(400);
    cog_camera *c = ecs_api->entity_write(world, camera, scene_api->camera_component());
    c->viewport = (cog_rect){0.5f, 0, 0.5f, 1};
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100});
    // A node that is no element is left out, and the element below it is a free root.
    cog_entity plain = node_with(root, nullptr, nullptr, 0);
    cog_entity below = element(plain, (cog_ui_element){.width = 5, .height = 5});
    cog_entity child = element(root, (cog_ui_element){.width = 50, .height = 20});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 200, 100}, box_of(root).rect);
    check_rect((cog_rect){0, 0, 50, 20}, box_of(child).rect);
    CHECK(!ecs_api->entity_read(world, plain, ui_api->box_component()));
    check_rect((cog_rect){0, 0, 5, 5}, box_of(below).rect);
    // The viewport is 320 by 200 pixels, so 640 by 400 units, its top left at (-320, 200).
    check_position((cog_vec3){-320, 200, 0}, (cog_vec2){-320, 200}, root);
    check_position((cog_vec3){0, 0, 0}, (cog_vec2){-320, 200}, child);
}

BODY(laid_out_in_camera_units)

TEST_CHILD(ui_lays_out_in_camera_units) {
    test_compose_headless();
    run_offscreen(body_laid_out_in_camera_units);
}

TEST(ui_update_lays_a_root_out_in_its_camera_units_and_viewport) {
    struct test_child child;
    SPAWN(ui_lays_out_in_camera_units, &child);
    check_child(&child);
}

// ---- the tree gathered depth first: a(b(d), c(e, f)), then a second root, each child at its parent's content box

static void gathering_the_tree(void) {
    cog_entity camera = make_ui(0);
    cog_entity a = element(camera, (cog_ui_element){.width = 300, .height = 150, .padding = {10, 10, 0, 0}});
    cog_entity b = element(a, (cog_ui_element){.width = 100, .height = 50, .padding = {1, 2, 0, 0}});
    cog_entity d = element(b, (cog_ui_element){.width = 10, .height = 10});
    cog_entity c = element(a, (cog_ui_element){.width = 80, .height = 40, .padding = {3, 4, 0, 0}});
    cog_entity e = element(c, (cog_ui_element){.width = 7, .height = 7});
    cog_entity f = element(c, (cog_ui_element){.width = 8, .height = 9});
    cog_entity second = element(camera, (cog_ui_element){.width = 20, .height = 30});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 300, 150}, box_of(a).rect);
    check_rect((cog_rect){10, 10, 100, 50}, box_of(b).rect);
    check_rect((cog_rect){11, 12, 10, 10}, box_of(d).rect);
    check_rect((cog_rect){10, 10, 80, 40}, box_of(c).rect);
    check_rect((cog_rect){13, 14, 7, 7}, box_of(e).rect);
    check_rect((cog_rect){13, 14, 8, 9}, box_of(f).rect);
    check_rect((cog_rect){0, 0, 20, 30}, box_of(second).rect);
    check_position((cog_vec3){3, -4, 0}, (cog_vec2){-307, 86}, f);
}

BODY(gathering_the_tree)

TEST_CHILD(ui_gathers_the_tree) {
    test_compose_headless();
    run_offscreen(body_gathering_the_tree);
}

TEST(ui_update_gathers_the_tree_depth_first) {
    struct test_child child;
    SPAWN(ui_gathers_the_tree, &child);
    check_child(&child);
}

// ---- a hidden element takes no room, a hidden free root or one under a hidden node is not laid out, and shown again
// each comes back

static void put_visibility(cog_entity entity, bool visible) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_api->visibility_component(),
                                       &(cog_visibility){.visible = visible, .layers = 1});
    drain(buffer);
}

static void hiding_elements(void) {
    cog_entity camera = make_ui(0);
    cog_entity row = element(camera, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL});
    element(row, (cog_ui_element){.width = 10, .height = 10});
    cog_entity b = element(row, (cog_ui_element){.width = 20, .height = 30});
    cog_entity inside = element(b, (cog_ui_element){.width = 5, .height = 5});
    cog_entity c = element(row, (cog_ui_element){.width = 10, .height = 10});
    put_visibility(b, false);
    cog_entity holder = node_with((cog_entity){}, nullptr, nullptr, 0);
    put_visibility(holder, false);
    cog_entity under_hidden = element(holder, (cog_ui_element){.width = 30, .height = 20});
    cog_entity free_root = element((cog_entity){}, (cog_ui_element){.width = 30, .height = 20});
    put_visibility(free_root, false);
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 20, 10}, box_of(row).rect);
    check_rect((cog_rect){10, 0, 10, 10}, box_of(c).rect);
    const cog_entity left_out[] = {b, inside, under_hidden, free_root};
    for (int i = 0; i < 4; i++) CHECK(!ecs_api->entity_read(world, left_out[i], ui_api->box_component()));
    put_visibility(b, true);
    put_visibility(holder, true);
    put_visibility(free_root, true);
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 40, 30}, box_of(row).rect);
    check_rect((cog_rect){10, 0, 20, 30}, box_of(b).rect);
    check_rect((cog_rect){10, 0, 5, 5}, box_of(inside).rect);
    check_rect((cog_rect){30, 0, 10, 10}, box_of(c).rect);
    check_rect((cog_rect){0, 0, 30, 20}, box_of(under_hidden).rect);
    check_rect((cog_rect){0, 0, 30, 20}, box_of(free_root).rect);
}

BODY(hiding_elements)

TEST_CHILD(ui_hides_elements) {
    test_compose_headless();
    run_offscreen(body_hiding_elements);
}

TEST(ui_update_leaves_out_a_hidden_element_with_all_inside_it_and_brings_it_back_shown) {
    struct test_child child;
    SPAWN(ui_hides_elements, &child);
    check_child(&child);
}

// ---- a free root under a perspective camera: at its size times its transform's scale, its position the game's

static void laying_out_a_free_root(void) {
    make_ui(0);
    const cog_transform eye = {{0, 0, 100}, cog_quat_identity(), {1, 1, 1}};
    const cog_camera perspective = {.projection = COG_CAMERA_PERSPECTIVE};
    cog_entity camera = node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                  (const void *const[]){&eye, &perspective}, 2);
    const cog_transform placed = {{5, 6, -10}, cog_quat_identity(), {2, 2, 2}};
    // Its pivot is its centre, and its edges and shares do nothing.
    const cog_ui_element panel = {.flags = COG_UI_RIGHT, .width = 100, .height = 50, .width_share = 1,
                                  .edges.right = 30, .pivot = {0.5f, 0.5f}};
    cog_entity root = node_with(camera, (const cog_component[]){scene_api->transform_component(), ui_api->element_component()},
                                (const void *const[]){&placed, &panel}, 2);
    cog_entity child = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 10, .height = 10,
                                                      .edges = {.left = 10, .top = 20}});
    // One with no transform is given one at the origin.
    cog_entity bare = element((cog_entity){}, (cog_ui_element){.width = 30, .height = 20});
    update_scene = true;
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 100, 50}, box_of(root).rect);
    check_rect((cog_rect){10, 20, 10, 10}, box_of(child).rect);
    const cog_transform *transform = ecs_api->entity_read(world, root, scene_api->transform_component());
    CHECK_EQ_FLOAT(5, transform->position.x, 0);
    CHECK_EQ_FLOAT(6, transform->position.y, 0);
    CHECK_EQ_FLOAT(-10, transform->position.z, 0);
    CHECK_EQ_FLOAT(2, transform->scale.x, 0);
    // The child lies 40 left of the root's centre and 5 above it, in units the root's scale makes twice as large.
    transform = ecs_api->entity_read(world, child, scene_api->transform_component());
    CHECK_EQ_FLOAT(-40, transform->position.x, 0);
    CHECK_EQ_FLOAT(5, transform->position.y, 0);
    cog_mat4 m = scene_api->entity_world_transform(world, child);
    CHECK_EQ_FLOAT(-75, m.m[12], 0);
    CHECK_EQ_FLOAT(16, m.m[13], 0);
    check_rect((cog_rect){0, 0, 30, 20}, box_of(bare).rect);
    check_position((cog_vec3){0, 0, 0}, (cog_vec2){0, 0}, bare);
    // The game moves it, and ui leaves it where the game put it.
    cog_transform *moved = ecs_api->entity_write(world, root, scene_api->transform_component());
    moved->position = (cog_vec3){-3, 4, 0};
    CHECK(platform_api->test_step());
    transform = ecs_api->entity_read(world, root, scene_api->transform_component());
    CHECK_EQ_FLOAT(-3, transform->position.x, 0);
    CHECK_EQ_FLOAT(4, transform->position.y, 0);
}

BODY(laying_out_a_free_root)

TEST_CHILD(ui_lays_out_a_free_root) {
    test_compose_headless();
    run_offscreen(body_laying_out_a_free_root);
}

TEST(ui_update_lays_a_free_root_out_at_its_size_leaving_its_position) {
    struct test_child child;
    SPAWN(ui_lays_out_a_free_root, &child);
    check_child(&child);
}

// ---- a free root showing a sprite lies at its sprite's pivot, the game's position, and its children around that point

static void showing_a_sprite_on_a_free_root(void) {
    make_ui(0);
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                                &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    uint8_t pixels[8 * 4][4] = {};
    // Pivoted at its bottom left.
    cog_gfx_sprite sprite = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 4},
                                                  &(cog_gfx_sprite_desc){.pivot = {-0.5f, -0.5f}});
    const cog_transform placed = {{5, 6, 0}, cog_quat_identity(), {1, 1, 1}};
    // Its own pivot is for a free root showing nothing: the sprite's names the point it lies at.
    const cog_ui_element shape = {.sprite = sprite, .flags = COG_UI_AUTO_SIZE, .padding = {1, 2, 3, 4},
                                  .pivot = {0.5f, 0.5f}};
    cog_entity root =
        node_with((cog_entity){}, (const cog_component[]){scene_api->transform_component(), ui_api->element_component()},
                  (const void *const[]){&placed, &shape}, 2);
    cog_entity child = element(root, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_TOP, .width = 2, .height = 2});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 12, 10}, box_of(root).rect);
    const cog_sprite *shown = ecs_api->entity_read(world, root, scene_api->sprite_component());
    CHECK(shown);
    CHECK_EQ_FLOAT(8, shown->size.x, 0);
    CHECK_EQ_FLOAT(4, shown->size.y, 0);
    const cog_transform *transform = ecs_api->entity_read(world, root, scene_api->transform_component());
    CHECK_EQ_FLOAT(5, transform->position.x, 0);
    CHECK_EQ_FLOAT(6, transform->position.y, 0);
    // The sprite's bottom left is its content box's, 1 in and 6 down; the child's top left is 1 in and 2 down, so 4
    // above it.
    check_rect((cog_rect){1, 2, 2, 2}, box_of(child).rect);
    transform = ecs_api->entity_read(world, child, scene_api->transform_component());
    CHECK_EQ_FLOAT(0, transform->position.x, 0);
    CHECK_EQ_FLOAT(4, transform->position.y, 0);
    gfx_api->atlas_destroy(atlas);
}

BODY(showing_a_sprite_on_a_free_root)

TEST_CHILD(ui_shows_a_sprite_on_a_free_root) {
    test_compose_headless();
    run_offscreen(body_showing_a_sprite_on_a_free_root);
}

TEST(ui_update_places_a_free_root_showing_a_sprite_by_the_sprites_pivot) {
    struct test_child child;
    SPAWN(ui_shows_a_sprite_on_a_free_root, &child);
    check_child(&child);
}

// ---- a root that covers the screen ignores the safe area, and what stays on screen stays in its root's area

static void covering_the_screen(void) {
    platform_api->test_window_safe_area((cog_rect){10, 20, 600, 160});
    cog_entity camera = make_ui(0);
    cog_entity safe = element(camera, (cog_ui_element){.flags = COG_UI_FILL});
    cog_entity whole = element(camera, (cog_ui_element){.flags = COG_UI_FILL | COG_UI_COVER_SCREEN});
    // Go's TestAnElementStaysInsideTheSafeAreaUnlessItsRootCoversTheScreen.
    const cog_ui_element popup = {.flags = COG_UI_LEFT | COG_UI_TOP | COG_UI_STAY_ON_SCREEN, .width = 40, .height = 20,
                                  .edges = {.left = -100, .top = -100}};
    cog_entity in_safe = element(safe, popup);
    cog_entity in_whole = element(whole, popup);
    // A popup near the right edge slides back inside.
    cog_entity near_edge = element(safe, (cog_ui_element){.flags = COG_UI_LEFT | COG_UI_STAY_ON_SCREEN, .width = 40,
                                                          .height = 20, .edges.left = 590});
    // COG_UI_COVER_SCREEN on what is not a root does nothing.
    cog_entity inner = element(safe, (cog_ui_element){.flags = COG_UI_FILL | COG_UI_COVER_SCREEN});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){10, 20, 600, 160}, box_of(safe).rect);
    check_rect((cog_rect){0, 0, 640, 200}, box_of(whole).rect);
    check_rect((cog_rect){10, 20, 40, 20}, box_of(in_safe).rect);
    check_rect((cog_rect){0, 0, 40, 20}, box_of(in_whole).rect);
    check_rect((cog_rect){570, 20, 40, 20}, box_of(near_edge).rect);
    check_rect((cog_rect){10, 20, 600, 160}, box_of(inner).rect);
}

BODY(covering_the_screen)

TEST_CHILD(ui_covers_the_screen) {
    test_compose_headless();
    run_offscreen(body_covering_the_screen);
}

TEST(ui_update_lays_a_root_covering_the_screen_out_past_the_safe_area) {
    struct test_child child;
    SPAWN(ui_covers_the_screen, &child);
    check_child(&child);
}

// ---- a sprite's size is its element's content, and its ratio is kept but with a 9-slice

static void sizing_by_a_sprite(void) {
    cog_entity camera = make_ui(0);
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(),
                                                &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 64});
    uint8_t pixels[8 * 4][4] = {};
    cog_gfx_sprite plain = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 4}, nullptr);
    cog_gfx_sprite sliced = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){8, 4},
                                                  &(cog_gfx_sprite_desc){.nine_slice = {1, 1, 1, 1}});
    // An image three times as wide as tall whose design size, 1.5 by 0.5 rounded, is 2 by 1.
    static const uint8_t strip[3 * 1 * 4];
    cog_gfx_sprite designed = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(strip), (cog_size){3, 1},
                                                    &(cog_gfx_sprite_desc){.scale = 0.5f});
    cog_entity column = element(camera, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    cog_entity natural = element(column, (cog_ui_element){.sprite = plain, .flags = COG_UI_AUTO_SIZE});
    cog_entity icon = element(column, (cog_ui_element){.sprite = plain, .flags = COG_UI_AUTO_HEIGHT, .width = 32});
    cog_entity panel = element(column, (cog_ui_element){.sprite = sliced, .flags = COG_UI_AUTO_HEIGHT, .width = 32});
    cog_entity ignored = element(column, (cog_ui_element){.sprite = plain, .flags = COG_UI_AUTO_SIZE | COG_UI_IGNORE_SPRITE});
    cog_entity by_design = element(column, (cog_ui_element){.sprite = designed, .flags = COG_UI_AUTO_SIZE});
    cog_entity by_ratio = element(column, (cog_ui_element){.sprite = designed, .flags = COG_UI_AUTO_HEIGHT, .width = 10});
    cog_entity contained = element(
        column, (cog_ui_element){.sprite = designed, .width = 40, .height = 30, .fit = COG_UI_FIT_CONTAIN});
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 24, 2, 1}, box_of(by_design).rect);
    check_rect((cog_rect){0, 25, 10, 5}, box_of(by_ratio).rect);
    check_rect((cog_rect){0, 30, 40, 30}, box_of(contained).rect);
    const cog_sprite *fitted = ecs_api->entity_read(world, contained, scene_api->sprite_component());
    CHECK(fitted);
    CHECK_EQ_FLOAT(40, fitted->size.x, 0);
    CHECK_EQ_FLOAT(20, fitted->size.y, 0);
    check_rect((cog_rect){0, 0, 8, 4}, box_of(natural).rect);
    check_rect((cog_rect){0, 4, 32, 16}, box_of(icon).rect);
    check_rect((cog_rect){0, 20, 32, 4}, box_of(panel).rect);
    check_rect((cog_rect){0, 24, 0, 0}, box_of(ignored).rect);
    gfx_api->atlas_destroy(atlas);
}

BODY(sizing_by_a_sprite)

TEST_CHILD(ui_sizes_by_a_sprite) {
    test_compose_headless();
    run_offscreen(body_sizing_by_a_sprite);
}

TEST(ui_update_sizes_an_element_by_its_sprite_keeping_its_ratio) {
    struct test_child child;
    SPAWN(ui_sizes_by_a_sprite, &child);
    check_child(&child);
}

// ---- a still screen writes, stamps, uploads and allocates nothing in ui after its first update

// What every render uploaded since the last reset, summed over the columns.
static uint64_t uploaded;

static void render_counting(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
    const scene_upload *uploads = scene_uploads(scene);
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) uploaded += uploads[i].entities;
}

// The version of component in entity's chunk, read through ecs's readers, the world's pending stamps landed.
static uint64_t version_of(cog_entity entity, cog_component component) {
    const cog_record *record = cog_world_record(ecs_api->world_head(world, "test"), entity);
    return cog_table_find(record->table, component) == UINT32_MAX ? UINT64_MAX : cog_record_version(record, component);
}

static void staying_still(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100});
    const cog_ui_element shown = {.width = 50, .height = 20};
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    // An element that shows nothing, with a mesh of the game's own, which draws.
    cog_entity child = node_with(root, (const cog_component[]){ui_api->element_component(), scene_api->mesh_component()},
                                 (const void *const[]){&shown, &quad}, 2);
    // And one hidden, which costs nothing either.
    const cog_visibility hidden = {.visible = false, .layers = 1};
    node_with(root, (const cog_component[]){ui_api->element_component(), scene_api->visibility_component()},
              (const void *const[]){&shown, &hidden}, 2);
    update_scene = true;
    platform_api->on_render(render_counting, nullptr);
    // Until the quad is ready and has bounds, then a frame more.
    while (!ecs_api->entity_read(world, child, scene_api->bounds_component())) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    uint64_t allocated = ui_allocations();
    const cog_entity entities[] = {root, child};
    uint64_t versions[2][2];
    for (int i = 0; i < 2; i++) {
        versions[i][0] = version_of(entities[i], scene_api->transform_component());
        versions[i][1] = version_of(entities[i], ui_api->box_component());
    }
    uploaded = 0;
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, uploaded);
    CHECK_EQ_UINT(allocated, ui_allocations());
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_UINT(versions[i][0], version_of(entities[i], scene_api->transform_component()));
        CHECK_EQ_UINT(versions[i][1], version_of(entities[i], ui_api->box_component()));
    }
    check_rect((cog_rect){0, 0, 50, 20}, box_of(child).rect);
}

BODY(staying_still)

TEST_CHILD(ui_stays_still) {
    test_compose_headless();
    run_offscreen(body_staying_still);
}

TEST(ui_update_of_a_still_screen_writes_stamps_uploads_and_allocates_nothing) {
    struct test_child child;
    SPAWN(ui_stays_still, &child);
    check_child(&child);
}

// ---- removing the element leaves the transform and takes away the box

static void removing_an_element(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100});
    cog_entity child = element(root, (cog_ui_element){.width = 50, .height = 20});
    CHECK(platform_api->test_step());
    CHECK(ecs_api->entity_read(world, child, ui_api->box_component()));
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &child, 1, ui_api->element_component());
    drain(buffer);
    CHECK(platform_api->test_step());
    CHECK(!ecs_api->entity_read(world, child, ui_api->box_component()));
    check_position((cog_vec3){0, 0, 0}, (cog_vec2){-320, 100}, child);
    check_rect((cog_rect){0, 0, 200, 100}, box_of(root).rect);
    // An element given back gets its box again.
    const cog_ui_element again = {.width = 30, .height = 10};
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &child, 1, ui_api->element_component(), &again);
    drain(buffer);
    CHECK(platform_api->test_step());
    check_rect((cog_rect){0, 0, 30, 10}, box_of(child).rect);
    ui_api->destroy(ui);
    ui = (cog_ui){};
    // Destroying the ui leaves the entities as they are.
    check_rect((cog_rect){0, 0, 30, 10}, box_of(child).rect);
}

BODY(removing_an_element)

TEST_CHILD(ui_removes_an_element) {
    test_compose_headless();
    run_offscreen(body_removing_an_element);
}

TEST(ui_update_of_a_removed_element_keeps_its_transform_and_takes_its_box) {
    struct test_child child;
    SPAWN(ui_removes_an_element, &child);
    check_child(&child);
}

// ---- a value not finite counts as 0, and the ui object logs only the first, with its entity, however many updates

static uint32_t errors_heard;
static char error_heard[256];

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    errors_heard++;
    snprintf(error_heard, sizeof error_heard, "%s", message);
}

static void logging_a_mistake_once(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 200, .height = 100});
    cog_entity child = element(root, (cog_ui_element){.width = NAN, .height = 20});
    core_api->on_log(hear, nullptr);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    core_api->on_log(nullptr, nullptr);
    check_rect((cog_rect){0, 0, 0, 20}, box_of(child).rect);
    CHECK_EQ_UINT(1, errors_heard);
    char expected[64];
    snprintf(expected, sizeof expected, "entity %u: width", child.index);
    CHECK(strstr(error_heard, expected));
}

BODY(logging_a_mistake_once)

TEST_CHILD(ui_logs_a_mistake_once) {
    test_compose_headless();
    run_offscreen(body_logging_a_mistake_once);
}

TEST(ui_update_counts_a_size_not_finite_as_zero_and_logs_it_once_with_its_entity) {
    struct test_child child;
    SPAWN(ui_logs_a_mistake_once, &child);
    check_child(&child);
}

// ---- text in layout, with the default font: wrapping, and wrapping to a ratio

// A text of string in the default font at 20 units an em, the game's own.
static cog_gfx_text default_text(const char *string) {
    return gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
                                &(cog_gfx_text_style){.size = 20});
}

static const char paragraph[] = "A paragraph of words long enough to wrap onto several lines in a narrow box";

// Steps until text is measured, its font ready, then once more for a layout of the measures.
static void step_until_measured(cog_gfx_text text) {
    while (gfx_api->text_get_info(text).unwrapped_size.x == 0) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
}

static void rewrapping(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 300, .flags = COG_UI_AUTO_HEIGHT});
    cog_gfx_text text = default_text(paragraph);
    cog_entity label = element(root, (cog_ui_element){.text = text, .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
    step_until_measured(text);
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    CHECK_EQ_FLOAT(300, info.style.max_width, 0);
    CHECK(info.size.y > info.unwrapped_size.y);
    // The box lies on whole pixels, the text's height rounded up.
    check_rect((cog_rect){0, 0, 300, ceilf(info.size.y)}, box_of(label).rect);
    // A still screen writes nothing, so the text's revision stays.
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(info.revision, gfx_api->text_get_info(text).revision);
    // The box narrows, and the text wraps again at its width, taller.
    cog_ui_element *narrowed = ecs_api->entity_write(world, root, ui_api->element_component());
    narrowed->width = 150;
    CHECK(platform_api->test_step());
    cog_gfx_text_info rewrapped = gfx_api->text_get_info(text);
    CHECK_EQ_FLOAT(150, rewrapped.style.max_width, 0);
    CHECK(rewrapped.size.y > info.size.y);
    check_rect((cog_rect){0, 0, 150, ceilf(rewrapped.size.y)}, box_of(label).rect);
    check_rect((cog_rect){0, 0, 150, ceilf(rewrapped.size.y)}, box_of(root).rect);
    gfx_api->text_destroy(text);
}

BODY(rewrapping)

TEST_CHILD(ui_rewraps_a_label) {
    test_compose_headless();
    run_offscreen(body_rewrapping);
}

TEST(ui_update_wraps_a_label_again_as_its_box_narrows_and_writes_nothing_while_still) {
    struct test_child child;
    SPAWN(ui_rewraps_a_label, &child);
    check_child(&child);
}

static void wrapping_to_a_ratio(void) {
    cog_entity camera = make_ui(0);
    cog_entity root =
        element(camera, (cog_ui_element){.flags = COG_UI_AUTO_SIZE, .layout = COG_UI_VERTICAL});
    cog_gfx_text text = default_text(paragraph);
    cog_entity label = element(root, (cog_ui_element){.text = text, .aspect = 3,
                                                      .flags = COG_UI_AUTO_SIZE | COG_UI_WRAP});
    step_until_measured(text);
    cog_gfx_text_info info = gfx_api->text_get_info(text);
    cog_rect chosen = box_of(label).rect;
    CHECK(chosen.w < info.unwrapped_size.x);
    CHECK(chosen.w >= 3 * chosen.h);
    CHECK_EQ_FLOAT(chosen.w, info.style.max_width, 0);
    // The width chosen is kept: a still screen searches nothing, so the revision stays.
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(info.revision, gfx_api->text_get_info(text).revision);
    check_rect(chosen, box_of(label).rect);
    // A shorter string, written with a NULL style, is searched again.
    gfx_api->text_update(text, "A shorter paragraph of words", nullptr);
    CHECK(platform_api->test_step());
    cog_rect again = box_of(label).rect;
    CHECK(again.w < chosen.w);
    CHECK(again.w >= 3 * again.h);
    CHECK_EQ_FLOAT(again.w, gfx_api->text_get_info(text).style.max_width, 0);
    gfx_api->text_destroy(text);
}

BODY(wrapping_to_a_ratio)

TEST_CHILD(ui_wraps_to_a_ratio) {
    test_compose_headless();
    run_offscreen(body_wrapping_to_a_ratio);
}

TEST(ui_update_wraps_a_paragraph_to_its_aspect_and_searches_again_only_once_its_string_changes) {
    struct test_child child;
    SPAWN(ui_wraps_to_a_ratio, &child);
    check_child(&child);
}

// An icon's picture, twice as wide as tall, decodes only once let go, in a row that is then laid out around it with no
// call from the game.
static void following_an_icon(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 400, .height = 100, .layout = COG_UI_HORIZONTAL});
    cog_gfx_atlas atlas = gfx_api->atlas_create(
        core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 128});
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_sprite sprite =
        gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(grey_4x2_png), nullptr);
    gfx_api->icon_register("food", sprite);
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "\\i{food}",
                                             &(cog_gfx_text_style){.size = 20, .markup = true});
    cog_entity label = element(root, (cog_ui_element){.text = text, .flags = COG_UI_AUTO_SIZE});
    cog_entity after = element(root, (cog_ui_element){.width = 10, .height = 10});
    step_until_measured(text);
    const float high = gfx_api->font_get_metrics(font).line_height * 20;
    CHECK_EQ_FLOAT(high, box_of(label).rect.w, 1);
    CHECK_EQ_FLOAT(high, box_of(after).rect.x, 1);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    while (gfx_api->sprite_get_state(sprite) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(2 * high, box_of(label).rect.w, 1);
    CHECK_EQ_FLOAT(2 * high, box_of(after).rect.x, 1);
}

BODY(following_an_icon)

TEST_CHILD(ui_follows_an_icon) {
    test_compose_headless();
    run_offscreen(body_following_an_icon);
}

TEST(ui_update_lays_a_row_out_again_around_an_icon_whose_shape_arrives) {
    struct test_child child;
    SPAWN(ui_follows_an_icon, &child);
    check_child(&child);
}

// A region of a prebaked atlas is a text's icon, and another an element's sprite, before their image has decoded.
static void following_regions(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 400, .height = 100, .layout = COG_UI_HORIZONTAL});
    __atomic_store_n(&cog_gfx_image_decodes_held, true, __ATOMIC_RELEASE);
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(rgba_png), nullptr);
    cog_gfx_sprite wide = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, (cog_rect){0, 1, 4, 2}, nullptr),
                   tall = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, (cog_rect){1, 0, 1, 3}, nullptr);
    gfx_api->icon_register("region", wide);
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), font, "\\i{region}",
                                             &(cog_gfx_text_style){.size = 20, .markup = true});
    cog_entity label = element(root, (cog_ui_element){.text = text, .flags = COG_UI_AUTO_SIZE});
    cog_entity picture = element(root, (cog_ui_element){.sprite = tall, .flags = COG_UI_AUTO_SIZE});
    step_until_measured(text);
    const float high = gfx_api->font_get_metrics(font).line_height * 20;
    CHECK_EQ_FLOAT(high, box_of(label).rect.w, 1);
    CHECK_EQ_FLOAT(0, box_of(picture).rect.w, 0);
    __atomic_store_n(&cog_gfx_image_decodes_held, false, __ATOMIC_RELEASE);
    while (gfx_api->sprite_get_state(wide) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(2 * high, box_of(label).rect.w, 1);
    CHECK_EQ_FLOAT(2 * high, box_of(picture).rect.x, 1);
    CHECK_EQ_FLOAT(1, box_of(picture).rect.w, 0);
    CHECK_EQ_FLOAT(3, box_of(picture).rect.h, 0);
}

BODY(following_regions)

TEST_CHILD(ui_follows_regions) {
    test_compose_headless();
    run_offscreen(body_following_regions);
}

TEST(ui_update_lays_a_row_out_again_around_a_prebaked_atlass_icon_and_sprite_once_its_image_decodes) {
    struct test_child child;
    SPAWN(ui_follows_regions, &child);
    check_child(&child);
}

// Two elements wrapping one text at two widths overwrite each other each update, logged once.
static void wrapping_at_two_widths(void) {
    cog_entity camera = make_ui(0);
    cog_entity root = element(camera, (cog_ui_element){.width = 400, .height = 200});
    cog_gfx_text text = default_text(paragraph);
    element(root, (cog_ui_element){.text = text, .width = 100, .flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP});
    element(root, (cog_ui_element){.text = text, .width = 200, .flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP});
    core_api->on_log(hear, nullptr);
    step_until_measured(text);
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_UINT(1, errors_heard);
    CHECK(strstr(error_heard, "two widths need two texts"));
    gfx_api->text_destroy(text);
}

BODY(wrapping_at_two_widths)

TEST_CHILD(ui_logs_two_widths) {
    test_compose_headless();
    run_offscreen(body_wrapping_at_two_widths);
}

TEST(ui_update_logs_one_text_wrapped_at_two_widths_once) {
    struct test_child child;
    SPAWN(ui_logs_two_widths, &child);
    check_child(&child);
}

// ---- the components: registered at the first ui_api->create in the process, their ids 0 before

TEST_CHILD(ui_registers_its_components_at_its_first_create) {
    test_compose_headless();
    CHECK_EQ_UINT(0, ui_api->element_component());
    CHECK_EQ_UINT(0, ui_api->box_component());
    cog_world w = ecs_api->world_create();
    cog_scene s = scene_api->create(w);
    ui_api->destroy(ui_api->create(s));
    const char *name = nullptr;
    uint32_t size = 0;
    CHECK(ecs_api->component_info(ui_api->element_component(), &name, &size));
    CHECK_EQ_STR("cog_ui_element", name);
    CHECK_EQ_UINT(sizeof(cog_ui_element), size);
    CHECK(ecs_api->component_info(ui_api->box_component(), &name, &size));
    CHECK_EQ_STR("cog_ui_box", name);
    CHECK_EQ_UINT(sizeof(cog_ui_box), size);
    CHECK(ecs_api->component_info(ui_api->name_component(), &name, &size));
    CHECK_EQ_STR("cog_ui_name", name);
    CHECK_EQ_UINT(sizeof(cog_ui_name), size);
    // A second ui takes the same ids.
    cog_component element = ui_api->element_component();
    ui_api->destroy(ui_api->create(s));
    CHECK_EQ_UINT(element, ui_api->element_component());
}

TEST(ui_components_are_registered_at_the_first_create) {
    struct test_child child;
    SPAWN(ui_registers_its_components_at_its_first_create, &child);
    check_child(&child);
}

// ---- the object: one per scene, the list of them, and the calls on a stale one

TEST(ui_create_refuses_a_second_ui_over_a_scene) {
    cog_world w = ecs_api->world_create();
    cog_scene s = scene_api->create(w);
    cog_ui first = ui_api->create(s);
    CHECK(first.id);
    EXPECT_ERROR("ui_api->create: scene");
    CHECK_EQ_UINT(0, ui_api->create(s).id);
    ui_api->destroy(first);
    EXPECT_ERROR("ui_api->update: ");
    ui_api->update(first);
    cog_ui second = ui_api->create(s);
    CHECK(second.id);
    ui_api->destroy(second);
    scene_api->destroy(s);
    ecs_api->world_destroy(w);
}

TEST(ui_lists_the_uis_there_are_in_the_order_made_each_with_its_scene) {
    uint32_t others, count;
    ui_api->get_uis(&others); // another test's, where one was left
    cog_world worlds[3];
    cog_scene scenes[3];
    cog_ui uis[3];
    for (int i = 0; i < 3; i++) {
        worlds[i] = ecs_api->world_create();
        scenes[i] = scene_api->create(worlds[i]);
        uis[i] = ui_api->create(scenes[i]);
    }
    const cog_ui *listed = ui_api->get_uis(&count);
    CHECK_EQ_UINT(others + 3, count);
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_UINT(uis[i].id, listed[others + i].id);
        CHECK_EQ_UINT(scenes[i].id, ui_api->get_scene(uis[i]).id);
    }
    ui_api->destroy(uis[1]);
    listed = ui_api->get_uis(&count);
    CHECK_EQ_UINT(others + 2, count);
    CHECK_EQ_UINT(uis[0].id, listed[others].id);
    CHECK_EQ_UINT(uis[2].id, listed[others + 1].id);
    EXPECT_ERROR("ui_api->get_scene: ");
    CHECK_EQ_UINT(0, ui_api->get_scene(uis[1]).id);
    for (int i = 0; i < 3; i++) {
        if (i != 1) ui_api->destroy(uis[i]);
        scene_api->destroy(scenes[i]);
        ecs_api->world_destroy(worlds[i]);
    }
}
