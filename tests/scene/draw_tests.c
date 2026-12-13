// Meshes, materials and the forward pipeline (api.md, scene; architecture.md, Scene and Resources): creates refused,
// attachments set and read back, the embedded mesh and shader, and calls outside the render callback, in this process;
// then, each in a child stepping an offscreen cog_test_run, a quad drawn white through cog:shaders/unlit under a
// pixel-perfect orthographic camera and moved, nodes with no mesh or a mesh still loading drawing nothing, a hidden
// subtree and a node outside the camera's layers left out, all read back at probe pixels.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

static const cog_mesh_layout position_only = {{COG_GFX_VERTEX_FLOAT32X3}};

static const float triangle[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};

// ---- creates refused, with no device

TEST(a_mesh_with_no_vertices_or_no_position_at_location_0_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_mesh_create: vertices is empty");
    EXPECT_ERROR("cog_mesh_create: layout has no position at location 0");
    CHECK_EQ_UINT(0, cog_mesh_create(cog_new_resource_id(), position_only, (cog_bytes){}, (cog_bytes){}).id);
    CHECK_EQ_STR("cog_mesh_create: vertices is empty", cog_get_last_error());
    cog_mesh_layout no_position = {{COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_FLOAT32X3}};
    CHECK_EQ_UINT(0, cog_mesh_create(cog_new_resource_id(), no_position, COG_BYTES(triangle), (cog_bytes){}).id);
    CHECK_EQ_STR("cog_mesh_create: layout has no position at location 0", cog_get_last_error());
}

TEST(a_mesh_with_indices_past_its_vertices_or_no_whole_triangles_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_mesh_create: indices[2] is 3, past the 3 vertices");
    EXPECT_ERROR("cog_mesh_create: indices are no whole number of triangles");
    const uint32_t past[] = {0, 1, 3}, two[] = {0, 1};
    CHECK_EQ_UINT(0, cog_mesh_create(cog_new_resource_id(), position_only, COG_BYTES(triangle), COG_BYTES(past)).id);
    CHECK_EQ_STR("cog_mesh_create: indices[2] is 3, past the 3 vertices", cog_get_last_error());
    CHECK_EQ_UINT(0, cog_mesh_create(cog_new_resource_id(), position_only, COG_BYTES(triangle), COG_BYTES(two)).id);
    CHECK_EQ_STR("cog_mesh_create: indices are no whole number of triangles", cog_get_last_error());
}

TEST(a_mesh_into_a_handle_neither_a_loading_ids_nor_from_new_resource_id_is_0) {
    EXPECT_ERROR("which only its loader creates into");
    cog_resource id = cog_resource_id("meshes/not_loading.mesh");
    CHECK_EQ_UINT(0, cog_mesh_create(id, position_only, COG_BYTES(triangle), (cog_bytes){}).id);
    CHECK(strstr(cog_get_last_error(), "which only its loader creates into"));
}

TEST(a_mesh_and_a_material_are_created_into_new_resource_ids_and_destroyed) {
    cog_resource res = cog_new_resource_id();
    const uint32_t indices[] = {0, 1, 2};
    cog_mesh mesh = cog_mesh_create(res, position_only, COG_BYTES(triangle), COG_BYTES(indices));
    CHECK_EQ_UINT(res.id, mesh.id);
    cog_mesh_destroy(mesh);
    res = cog_new_resource_id();
    cog_material_desc desc = {.shader = cog_gfx_shader_get("cog:shaders/unlit")};
    cog_material material = cog_material_create(res, &desc);
    CHECK_EQ_UINT(res.id, material.id);
    cog_material_destroy(material);
}

TEST(a_material_without_a_shader_or_desc_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_material_create: desc->shader is 0");
    EXPECT_ERROR("cog_material_create: desc is NULL");
    CHECK_EQ_UINT(0, cog_material_create(cog_new_resource_id(), &(cog_material_desc){}).id);
    CHECK_EQ_STR("cog_material_create: desc->shader is 0", cog_get_last_error());
    CHECK_EQ_UINT(0, cog_material_create(cog_new_resource_id(), nullptr).id);
    CHECK_EQ_STR("cog_material_create: desc is NULL", cog_get_last_error());
}

TEST(a_material_with_a_blend_or_culling_pipelines_cannot_draw_yet_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_material_create: a blend other than NONE and ALPHA is not supported yet");
    EXPECT_ERROR("cog_material_create: culling is not supported yet");
    cog_gfx_shader unlit = cog_gfx_shader_get("cog:shaders/unlit");
    CHECK_EQ_UINT(0, cog_material_create(cog_new_resource_id(),
                                         &(cog_material_desc){.shader = unlit, .blend = COG_GFX_BLEND_ADD})
                         .id);
    CHECK_EQ_UINT(0, cog_material_create(cog_new_resource_id(),
                                         &(cog_material_desc){.shader = unlit, .cull = COG_GFX_CULL_BACK})
                         .id);
}

TEST(the_embedded_quad_and_unlit_shader_are_there_with_nothing_loaded) {
    CHECK(cog_mesh_get("cog:meshes/quad").id != 0);
    CHECK(cog_gfx_shader_get("cog:shaders/unlit").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:meshes/quad"));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:shaders/unlit"));
}

TEST(a_nodes_mesh_and_material_read_back_what_was_set_and_0_removes_them) {
    cog_scene scene = cog_scene_create();
    cog_node node = cog_node_create(scene, (cog_node){});
    CHECK_EQ_UINT(0, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(0, cog_node_get_material(node).id);
    cog_mesh quad = cog_mesh_get("cog:meshes/quad");
    cog_material material = {cog_new_resource_id().id};
    cog_node_set_mesh(node, quad);
    cog_node_set_material(node, material);
    CHECK_EQ_UINT(quad.id, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(material.id, cog_node_get_material(node).id);
    cog_node_set_mesh(node, (cog_mesh){});
    cog_node_set_material(node, (cog_material){});
    CHECK_EQ_UINT(0, cog_node_get_mesh(node).id);
    CHECK_EQ_UINT(0, cog_node_get_material(node).id);
    CHECK(!cog_scene_get_record(node, COG_SCENE_MESH, "test"));
    CHECK(!cog_scene_get_record(node, COG_SCENE_MATERIAL, "test"));
    cog_scene_destroy(scene);
}

TEST(rendering_or_drawing_a_scene_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("cog_scene_render_forward: valid only inside the render callback");
    EXPECT_ERROR("cog_scene_draw: valid only inside the render callback");
    cog_scene scene = cog_scene_create();
    cog_scene_render_forward(scene, (cog_gfx_texture){});
    CHECK_EQ_STR("cog_scene_render_forward: valid only inside the render callback", cog_get_last_error());
    cog_scene_draw(scene, &(cog_scene_pass){.name = "color"});
    CHECK_EQ_STR("cog_scene_draw: valid only inside the render callback", cog_get_last_error());
    cog_scene_destroy(scene);
}

#if TARGET_OS_OSX

// ---- drawn offscreen, read back at probe pixels

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// The target: its centre is the world's origin under the camera, one unit a pixel, +Y up.
constexpr int32_t target_width = 640, target_height = 200;

static void run_offscreen(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {target_width, target_height}}, body,
                                 nullptr));
}

// The scene drawn by the render callback, through the forward pipeline.
static cog_scene scene;

static void render_scene(void *, cog_gfx_texture target) {
    cog_scene_render_forward(scene, target);
    probe_read(target);
}

// The scene, with a camera of height 0 at the origin clearing to blue, and the unlit material: the material.
static cog_material make_scene(void) {
    scene = cog_scene_create();
    cog_node camera = cog_node_create(scene, (cog_node){});
    cog_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 255, 255}});
    return cog_material_create(cog_new_resource_id(),
                               &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/unlit")});
}

// A node under parent drawing the quad, 100 by 100, at x, y, with material.
static cog_node square(cog_node parent, float x, float y, cog_material material) {
    cog_node node = cog_node_create(scene, parent);
    cog_node_set_mesh(node, cog_mesh_get("cog:meshes/quad"));
    cog_node_set_material(node, material);
    cog_node_set_transform(node, (cog_vec3){x, y, 0}, cog_quat_identity(), (cog_vec3){100, 100, 1});
    return node;
}

// Steps until the unlit shader is ready, then once more, so the material is too and the next render draws with it.
static bool settle(void) {
    while (cog_gfx_shader_get_state(cog_gfx_shader_get("cog:shaders/unlit")) == COG_RESOURCE_PENDING)
        if (!cog_test_step()) return false;
    return cog_test_step();
}

// White and the clear colour, blue, in BGRA order, as the target reads them.
#define WHITE {255, 255, 255, 255}
#define BLUE {255, 0, 0, 255}

// The target pixel of world position x, y.
#define AT(x, y) target_width / 2 + (x), target_height / 2 - (y)

// ---- a game's own scene shader, created before any scene call, sharing unlit's group 0 layout

#include "gfx/native/native.h"

// A scene shader of the game's: cog:wgsl/scene, and its own instance data, read.
static const char tinted_wgsl[] = "#include cog:wgsl/scene\n"
                                  "struct Tint { color: vec4f, strength: f32 }\n"
                                  "@group(0) @binding(2) var<storage> instances: array<Tint>;\n"
                                  "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f)\n"
                                  "    -> @builtin(position) vec4f {\n"
                                  "    return scene.projection * scene.view * nodes[i].world * vec4f(p, 1.0);\n"
                                  "}\n"
                                  "@fragment fn fs_color() -> @location(0) vec4f { return instances[0].color; }\n";

static void sharing_group_0(void) {
    cog_gfx_shader tinted = cog_gfx_shader_create(cog_new_resource_id(), tinted_wgsl, nullptr, 0);
    // Its first scene call: the material embeds unlit.
    cog_gfx_shader unlit = cog_gfx_shader_get("cog:shaders/unlit");
    CHECK(cog_material_create(cog_new_resource_id(), &(cog_material_desc){.shader = unlit}).id != 0);
    while (cog_gfx_shader_get_state(tinted) == COG_RESOURCE_PENDING ||
           cog_gfx_shader_get_state(unlit) == COG_RESOURCE_PENDING)
        CHECK(cog_test_step());
    const cog_gfx_shader_gpu *of_tinted = cog_gfx_shader_get_gpu(tinted), *of_unlit = cog_gfx_shader_get_gpu(unlit);
    CHECK(of_tinted && of_unlit);
    CHECK_EQ_UINT(1, of_tinted->group_count);
    CHECK_EQ_UINT(1, of_unlit->group_count);
    CHECK_EQ_PTR(of_unlit->groups[0], of_tinted->groups[0]);
}

BODY(sharing_group_0)

TEST_CHILD(shares_group_0) {
    run_offscreen(body_sharing_group_0);
}

TEST(a_scene_shader_of_the_games_created_before_any_scene_call_compiles_and_shares_unlits_group_0_layout) {
    struct test_child child;
    SPAWN(shares_group_0, &child);
    check_child(&child);
}

// ---- a quad in white at its centre, the clear colour 60 pixels away, and moved

static void drawing_a_quad(void) {
    cog_material unlit = make_scene();
    cog_node node = square((cog_node){}, 0, 0, unlit);
    CHECK(settle());
    PROBE({AT(0, 0), WHITE}, {AT(49, 0), WHITE}, {AT(0, -49), WHITE}, {AT(60, 0), BLUE}, {AT(0, 60), BLUE},
          {AT(-60, 0), BLUE}, {AT(200, 0), BLUE});
    cog_node_set_position(node, (cog_vec3){200, 0, 0});
    PROBE({AT(200, 0), WHITE}, {AT(249, 0), WHITE}, {AT(260, 0), BLUE}, {AT(0, 0), BLUE}, {AT(140, 0), BLUE});
}

BODY(drawing_a_quad)

TEST_CHILD(draws_a_quad) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_quad);
}

TEST(a_quad_scaled_to_100_under_a_pixel_camera_reads_white_at_its_centre_and_clear_60_pixels_away_and_moves_with_it) {
    struct test_child child;
    SPAWN(draws_a_quad, &child);
    check_child(&child);
}

// ---- a node with no mesh, or a mesh whose id still loads, draws nothing and logs nothing

static const char held_mesh[] = "held/square.mesh";

// The read of held_mesh, held until completed.
static struct {
    cog_mutex lock;
    bool asked;
    cog_fs_request request;
} held;

static void hold_read(void *, cog_fs_request request, const char *) {
    cog_mutex_lock(&held.lock);
    held.asked = true;
    held.request = request;
    cog_mutex_unlock(&held.lock);
}

static void answer_none(void *, cog_fs_request request, const char *) {
    cog_fs_complete(request, COG_FS_NOT_FOUND);
}

// A square of side 1 in the XY plane, centred: two triangles of positions.
static const float square_positions[] = {
    -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0,
};

static void load_mesh(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_mesh_create(res, position_only, COG_BYTES(square_positions), (cog_bytes){});
}

// Steps until the read of held_mesh is asked, then completes it.
static bool release_read(void) {
    for (;;) {
        cog_mutex_lock(&held.lock);
        bool asked = held.asked;
        cog_mutex_unlock(&held.lock);
        if (asked) break;
        if (!cog_test_step()) return false;
    }
    cog_fs_complete_read(held.request, COG_FS_OK, (cog_bytes){"held", 4});
    return true;
}

static void skipping_what_is_not_there(void) {
    cog_fs fs = cog_fs_create(&(cog_fs_reader){.read = hold_read, .stat = answer_none, .list = answer_none}, nullptr);
    cog_fs_mount_read_only(fs, "held", 10);
    cog_material unlit = make_scene();
    // A material and no mesh.
    cog_node bare = cog_node_create(scene, (cog_node){});
    cog_node_set_material(bare, unlit);
    cog_node_set_scale(bare, (cog_vec3){100, 100, 1});
    // A mesh whose id still loads, at the right.
    cog_node loading = cog_node_create(scene, (cog_node){});
    cog_node_set_mesh(loading, cog_mesh_get(held_mesh));
    cog_node_set_material(loading, unlit);
    cog_node_set_transform(loading, (cog_vec3){150, 0, 0}, cog_quat_identity(), (cog_vec3){100, 100, 1});
    // A quad at the left shows the material draws.
    square((cog_node){}, -150, 0, unlit);
    CHECK(settle());
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_get_resource_state(held_mesh));
    CHECK(release_read());
    while (cog_get_resource_state(held_mesh) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(held_mesh));
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), WHITE});
}

BODY(skipping_what_is_not_there)

TEST_CHILD(skips_what_is_not_there) {
    cog_on_resource_request("held/*.mesh", true, load_mesh, nullptr);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_skipping_what_is_not_there);
}

TEST(a_node_with_a_material_and_no_mesh_or_a_mesh_whose_id_still_loads_draws_nothing_and_logs_nothing) {
    struct test_child child;
    SPAWN(skips_what_is_not_there, &child);
    check_child(&child);
}

// ---- a hidden subtree left out, its children still visible themselves, and shown again

static void hiding_a_subtree(void) {
    cog_material unlit = make_scene();
    cog_node top = square((cog_node){}, -150, 0, unlit);
    // Children of a 100 by 100 node, placed in its units.
    cog_node child = square(top, 1.5f, 0, unlit), grandchild = square(child, 1.5f, 0, unlit);
    cog_node_set_scale(child, (cog_vec3){1, 1, 1});
    cog_node_set_scale(grandchild, (cog_vec3){1, 1, 1});
    CHECK(settle());
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
    cog_node_set_visible(top, false);
    CHECK(cog_node_is_visible(child));
    CHECK(cog_node_is_visible(grandchild));
    PROBE({AT(-150, 0), BLUE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    cog_node_set_visible(child, false);
    cog_node_set_visible(top, true);
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), BLUE});
    cog_node_set_visible(child, true);
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
}

BODY(hiding_a_subtree)

TEST_CHILD(hides_a_subtree) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_hiding_a_subtree);
}

TEST(a_hidden_nodes_whole_subtree_is_not_drawn_while_its_children_read_visible_and_shown_again_they_all_draw) {
    struct test_child child;
    SPAWN(hides_a_subtree, &child);
    check_child(&child);
}

// ---- a node sharing no layer with the camera's left out

static void leaving_out_layers(void) {
    cog_material unlit = make_scene();
    cog_node first = square((cog_node){}, -150, 0, unlit), second = square((cog_node){}, 0, 0, unlit),
             both = square((cog_node){}, 150, 0, unlit);
    cog_node_set_layers(second, 2);
    cog_node_set_layers(both, 3);
    CHECK(settle());
    // The camera's layers 0 mean 1.
    PROBE({AT(-150, 0), WHITE}, {AT(0, 0), BLUE}, {AT(150, 0), WHITE});
    CHECK_EQ_UINT(1, cog_node_get_layers(first));
    uint32_t count;
    cog_node camera = cog_scene_get_cameras(scene, &count)[0];
    cog_camera desc = *cog_node_get_camera(camera);
    desc.layers = 2;
    cog_node_set_camera(camera, &desc);
    PROBE({AT(-150, 0), BLUE}, {AT(0, 0), WHITE}, {AT(150, 0), WHITE});
}

BODY(leaving_out_layers)

TEST_CHILD(leaves_out_layers) {
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_leaving_out_layers);
}

TEST(a_node_sharing_no_bit_with_the_cameras_layers_0_meaning_1_is_not_drawn) {
    struct test_child child;
    SPAWN(leaves_out_layers, &child);
    check_child(&child);
}

#endif
