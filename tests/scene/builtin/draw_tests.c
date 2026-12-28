// Meshes, materials and the forward pipeline (api.md, scene; architecture.md, Scene and Resources): creates refused,
// the embedded mesh and shader, and calls outside the render callback, in this process; then, each in a child stepping
// an offscreen cog_test_run, a quad drawn white through cog:shaders/unlit under a pixel-perfect orthographic camera and
// moved, an indexed mesh drawn beside an unindexed one, entities with no mesh or a mesh still loading drawing nothing,
// a hidden subtree and an entity outside the camera's layers left out, all read back at probe pixels; and the quad's
// mesh parts, pass, pass targets and draw reaching a gfx wrapped after the builtins, through the registry.

#include "gfx/builtin/gfx.h"
#include "gfx/resources.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx_calls.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

static const cog_mesh_layout position_only = {{COG_GFX_VERTEX_FLOAT32X3}};

static const float triangle[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};

// ---- creates refused, with no device

TEST(a_mesh_with_no_vertices_or_no_position_at_location_0_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->mesh_create: vertices is empty");
    EXPECT_ERROR("scene_api->mesh_create: layout has no position at location 0");
    CHECK_EQ_UINT(0, scene_api->mesh_create(core_api->new_resource_id(), position_only, (cog_bytes){}, (cog_bytes){}).id);
    CHECK_EQ_STR("scene_api->mesh_create: vertices is empty", core_api->get_last_error());
    cog_mesh_layout no_position = {{COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_FLOAT32X3}};
    CHECK_EQ_UINT(0, scene_api->mesh_create(core_api->new_resource_id(), no_position, COG_BYTES(triangle), (cog_bytes){}).id);
    CHECK_EQ_STR("scene_api->mesh_create: layout has no position at location 0", core_api->get_last_error());
}

TEST(a_mesh_with_indices_past_its_vertices_or_no_whole_triangles_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->mesh_create: indices[2] is 3, past the 3 vertices");
    EXPECT_ERROR("scene_api->mesh_create: indices are no whole number of triangles");
    const uint32_t past[] = {0, 1, 3}, two[] = {0, 1};
    CHECK_EQ_UINT(0, scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(triangle), COG_BYTES(past)).id);
    CHECK_EQ_STR("scene_api->mesh_create: indices[2] is 3, past the 3 vertices", core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(triangle), COG_BYTES(two)).id);
    CHECK_EQ_STR("scene_api->mesh_create: indices are no whole number of triangles", core_api->get_last_error());
}

TEST(a_mesh_into_a_handle_neither_a_loading_ids_nor_from_new_resource_id_is_0) {
    EXPECT_ERROR("which only its loader creates into");
    cog_resource id = core_api->resource_id("meshes/not_loading.mesh");
    CHECK_EQ_UINT(0, scene_api->mesh_create(id, position_only, COG_BYTES(triangle), (cog_bytes){}).id);
    CHECK(strstr(core_api->get_last_error(), "which only its loader creates into"));
}

TEST(a_mesh_and_a_material_are_created_into_new_resource_ids_and_destroyed) {
    cog_resource res = core_api->new_resource_id();
    const uint32_t indices[] = {0, 1, 2};
    cog_mesh mesh = scene_api->mesh_create(res, position_only, COG_BYTES(triangle), COG_BYTES(indices));
    CHECK_EQ_UINT(res.id, mesh.id);
    scene_api->mesh_destroy(mesh);
    res = core_api->new_resource_id();
    cog_material_desc desc = {.shader = gfx_api->shader_get("cog:shaders/unlit")};
    cog_material material = scene_api->material_create(res, &desc);
    CHECK_EQ_UINT(res.id, material.id);
    scene_api->material_destroy(material);
}

TEST(a_material_without_a_shader_or_desc_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->material_create: desc->shader is 0");
    EXPECT_ERROR("scene_api->material_create: desc is NULL");
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){}).id);
    CHECK_EQ_STR("scene_api->material_create: desc->shader is 0", core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), nullptr).id);
    CHECK_EQ_STR("scene_api->material_create: desc is NULL", core_api->get_last_error());
}

// Each is read through its handle, since a cog: id reads READY by its id alone: held, and pending, as this process has
// no device to make them on.
TEST(the_embedded_quad_and_unlit_shader_are_there_with_nothing_loaded) {
    CHECK(scene_api->mesh_get("cog:meshes/quad").id != 0);
    CHECK(gfx_api->shader_get("cog:shaders/unlit").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(core_api->resource_id("cog:meshes/quad").id, &scene_mesh_resource));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(gfx_api->shader_get("cog:shaders/unlit")));
}

TEST(rendering_or_drawing_a_scene_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->render_forward: valid only inside the render callback");
    EXPECT_ERROR("scene_api->draw: valid only inside the render callback");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->render_forward(scene, (cog_gfx_texture){});
    CHECK_EQ_STR("scene_api->render_forward: valid only inside the render callback", core_api->get_last_error());
    scene_api->draw(scene, &(cog_scene_pass){.name = "color"});
    CHECK_EQ_STR("scene_api->draw: valid only inside the render callback", core_api->get_last_error());
    scene_api->destroy(scene);
}

// ---- drawn offscreen, read back at probe pixels

#include "offscreen.h"

// The scene, with a camera clearing to blue, and the unlit material: the material.
static cog_material make_scene(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    return scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

// Steps until the unlit shader is ready, then once more, so the material is too and the next render draws with it.
static bool settle(void) {
    return settle_shader(gfx_api->shader_get("cog:shaders/unlit"));
}

// ---- a game's own scene shader, created after scene's first call, declaring what unlit does of group 0

#include "gfx/builtin/gpu.h"

// A scene shader of the game's: cog:wgsl/scene, cog:wgsl/skin, and its own instance data, read.
static const char tinted_wgsl[] = "#include cog:wgsl/scene\n"
                                  "#include cog:wgsl/skin\n"
                                  "struct Tint { color: vec4f, strength: f32 }\n"
                                  "@group(0) @binding(2) var<storage> instances: array<Tint>;\n"
                                  "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f)\n"
                                  "    -> @builtin(position) vec4f {\n"
                                  "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
                                  "}\n"
                                  "@fragment fn fs_color() -> @location(0) vec4f { return instances[0].color; }\n";

static void sharing_group_0(void) {
    // The first scene call, the material's, embeds unlit and scene's WGSL sources, which the game's shader includes.
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    CHECK(scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit}).id != 0);
    cog_gfx_shader tinted = gfx_api->shader_create(core_api->new_resource_id(), tinted_wgsl, nullptr, 0);
    while (gfx_api->shader_get_state(tinted) == COG_RESOURCE_PENDING ||
           gfx_api->shader_get_state(unlit) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    const cog_gfx_shader_gpu *of_tinted = cog_gfx_shader_get_gpu(tinted), *of_unlit = cog_gfx_shader_get_gpu(unlit);
    CHECK(of_tinted && of_unlit);
    CHECK_EQ_UINT(1, of_tinted->group_count);
    // Unlit also declares its material's group 1.
    CHECK_EQ_UINT(2, of_unlit->group_count);
    CHECK_EQ_PTR(of_unlit->groups[0], of_tinted->groups[0]);
}

BODY(sharing_group_0)

TEST_CHILD(shares_group_0) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_sharing_group_0);
}

TEST(a_scene_shader_of_the_games_created_after_scenes_first_call_compiles_and_shares_unlits_group_0_layout) {
    struct test_child child;
    SPAWN(shares_group_0, &child);
    check_child(&child);
}

// ---- a quad in white at its centre, the clear colour 60 pixels away, and moved

static void drawing_a_quad(void) {
    cog_material unlit = make_scene();
    cog_entity entity = square((cog_entity){}, 0, 0, unlit);
    CHECK(settle());
    PROBE({AT(0, 0), WHITE}, {AT(49, 0), WHITE}, {AT(0, -49), WHITE}, {AT(60, 0), BLUE}, {AT(0, 60), BLUE},
          {AT(-60, 0), BLUE}, {AT(200, 0), BLUE});
    move_to(scene_world, entity, (cog_vec3){200, 0, 0});
    PROBE({AT(200, 0), WHITE}, {AT(249, 0), WHITE}, {AT(260, 0), BLUE}, {AT(0, 0), BLUE}, {AT(140, 0), BLUE});
}

BODY(drawing_a_quad)

TEST_CHILD(draws_a_quad) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_quad);
}

TEST(a_quad_scaled_to_100_under_a_pixel_camera_reads_white_at_its_centre_and_clear_60_pixels_away_and_moves_with_it) {
    struct test_child child;
    SPAWN(draws_a_quad, &child);
    check_child(&child);
}

// ---- scene reaching gfx through the registry

// The quad drawn, its pass begun, its pipeline matched to the pass's targets and its draw made through the counting
// gfx, and its mesh's buffers made as parts of it there: the render callback's only passes and draws are scene's.
static void drawing_through_a_counting_gfx(void) {
    cog_material unlit = make_scene();
    square((cog_entity){}, 0, 0, unlit);
    CHECK(settle());
    CHECK(TEST_GFX_CALLS(buffer_create_part) > 0);
    int64_t passes = TEST_GFX_CALLS(pass_begin), draws = TEST_GFX_CALLS(draws);
    int64_t targets = TEST_GFX_CALLS(pass_targets);
    PROBE({AT(0, 0), WHITE}, {AT(60, 0), BLUE});
    CHECK(TEST_GFX_CALLS(pass_begin) > passes);
    CHECK(TEST_GFX_CALLS(pass_targets) > targets);
    CHECK(TEST_GFX_CALLS(draws) > draws);
}

BODY(drawing_through_a_counting_gfx)

TEST_CHILD(draws_through_a_counting_gfx) {
    test_compose_counting_gfx();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_through_a_counting_gfx);
}

TEST(a_gfx_wrapped_after_the_builtins_sees_scenes_mesh_parts_passes_targets_and_draws_reach_it) {
    struct test_child child;
    SPAWN(draws_through_a_counting_gfx, &child);
    check_child(&child);
}

// ---- an entity with no mesh, or a mesh whose id still loads, draws nothing and logs nothing

static const char held_mesh[] = "held/square.mesh";

// A square of side 1 in the XY plane, centred: two triangles of positions.
static const float square_positions[] = {
    -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0,
};

static void load_mesh(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->mesh_create(res, position_only, COG_BYTES(square_positions), (cog_bytes){});
}

// An entity outside the tree drawing mesh, 100 by 100, at x, with material.
static void place(cog_mesh mesh, float x, cog_material material) {
    const cog_transform transform = {{x, 0, 0}, cog_quat_identity(), {100, 100, 1}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()},
                (const void *const[]){&transform, &mesh, &material}, 3);
}

static void skipping_what_is_not_there(void) {
    mount_held();
    cog_material unlit = make_scene();
    // A material and no mesh.
    put(scene_world, square((cog_entity){}, 0, 0, unlit), scene_api->mesh_component(), nullptr);
    // A mesh whose id still loads, at the right.
    place(scene_api->mesh_get(held_mesh), 150, unlit);
    // A quad at the left shows the material draws.
    square((cog_entity){}, -150, 0, unlit);
    CHECK(settle());
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(held_mesh));
    CHECK(release_read());
    CHECK(settle_id(held_mesh));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(held_mesh));
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), WHITE});
}

BODY(skipping_what_is_not_there)

TEST_CHILD(skips_what_is_not_there) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("held/*.mesh", COG_LOADER_READ_FILE, load_mesh, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_skipping_what_is_not_there);
}

TEST(an_entity_with_a_material_and_no_mesh_or_a_mesh_whose_id_still_loads_draws_nothing_and_logs_nothing) {
    struct test_child child;
    SPAWN(skips_what_is_not_there, &child);
    check_child(&child);
}

// ---- an indexed mesh of the game's drawn beside an unindexed one

// The square's four corners, indexed as its two triangles.
static const float square_corners[] = {-0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0};
static const uint32_t square_indices[] = {0, 1, 2, 0, 2, 3};

static void drawing_indexed(void) {
    cog_material unlit = make_scene();
    place(scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(square_corners), COG_BYTES(square_indices)),
          -150, unlit);
    place(scene_api->mesh_create(core_api->new_resource_id(), position_only, COG_BYTES(square_positions), (cog_bytes){}), 150,
          unlit);
    CHECK(settle());
    // Each square's centre, and a corner in each of its triangles.
    PROBE({AT(-150, 0), WHITE}, {AT(-110, 40), WHITE}, {AT(-190, -40), WHITE}, {AT(150, 0), WHITE},
          {AT(190, 40), WHITE}, {AT(110, -40), WHITE}, {AT(0, 0), BLUE}, {AT(-150, 60), BLUE});
}

BODY(drawing_indexed)

TEST_CHILD(draws_indexed_meshes) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_indexed);
}

TEST(a_games_mesh_of_four_corners_indexed_as_two_triangles_draws_whole_beside_an_unindexed_square) {
    struct test_child child;
    SPAWN(draws_indexed_meshes, &child);
    check_child(&child);
}

// ---- a hidden subtree left out, its children still visible themselves, and shown again

// Sets entity's cog_visibility's visible flag, on layer 1.
static void set_visible(cog_entity entity, bool visible) {
    put(scene_world, entity, scene_api->visibility_component(), &(cog_visibility){visible, 1});
}

static bool is_visible(cog_entity entity) {
    return ((const cog_visibility *)ecs_api->entity_read(scene_world, entity, scene_api->visibility_component()))->visible;
}

static void hiding_a_subtree(void) {
    cog_material unlit = make_scene();
    cog_entity top = square((cog_entity){}, -150, 0, unlit);
    // Children of a 100 by 100 entity, placed in its units.
    cog_entity child = square(top, 1.5f, 0, unlit), grandchild = square(child, 1.5f, 0, unlit);
    transform_of(scene_world, child)->scale = (cog_vec3){1, 1, 1};
    transform_of(scene_world, grandchild)->scale = (cog_vec3){1, 1, 1};
    set_visible(child, true);
    set_visible(grandchild, true);
    CHECK(settle());
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
    set_visible(top, false);
    CHECK(is_visible(child));
    CHECK(is_visible(grandchild));
    PROBE({AT(-150, 0), BLUE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    set_visible(child, false);
    set_visible(top, true);
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    set_visible(child, true);
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
}

BODY(hiding_a_subtree)

TEST_CHILD(hides_a_subtree) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_hiding_a_subtree);
}

TEST(a_hidden_entitys_whole_subtree_is_not_drawn_while_its_children_read_visible_and_shown_again_they_all_draw) {
    struct test_child child;
    SPAWN(hides_a_subtree, &child);
    check_child(&child);
}

// ---- an entity sharing no layer with the camera's left out

static void leaving_out_layers(void) {
    cog_material unlit = make_scene();
    // The first without cog_visibility: on layer 1.
    square((cog_entity){}, -150, 0, unlit);
    cog_entity second = square((cog_entity){}, 0, 0, unlit), both = square((cog_entity){}, 150, 0, unlit);
    put(scene_world, second, scene_api->visibility_component(), &(cog_visibility){true, 2});
    put(scene_world, both, scene_api->visibility_component(), &(cog_visibility){true, 3});
    CHECK(settle());
    // The camera's layers 0 mean 1.
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), WHITE});
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->layers = 2;
    PROBE({AT(-150, 0), BLUE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
}

BODY(leaving_out_layers)

TEST_CHILD(leaves_out_layers) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_leaving_out_layers);
}

TEST(an_entity_sharing_no_bit_with_the_cameras_layers_0_meaning_1_is_not_drawn) {
    struct test_child child;
    SPAWN(leaves_out_layers, &child);
    check_child(&child);
}

// ---- a render with no update since a drain

static void render_with_no_update(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
    probe_read(target);
}

static void destroying_between_updates(void) {
    cog_material unlit = make_scene();
    square((cog_entity){}, -150, 0, unlit);
    cog_entity middle = square((cog_entity){}, 0, 0, unlit);
    square((cog_entity){}, 150, 0, unlit);
    CHECK(settle());
    platform_api->on_render(render_with_no_update, nullptr);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &middle, 1);
    drain(scene_world, buffer);
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), WHITE});
}

BODY(destroying_between_updates)

TEST_CHILD(destroys_between_updates) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_destroying_between_updates);
}

TEST(a_node_destroyed_since_the_last_update_as_in_a_paused_game_is_not_drawn_and_its_siblings_are) {
    struct test_child child;
    SPAWN(destroys_between_updates, &child);
    check_child(&child);
}
