// Which level of detail each view draws (api.md, scene; architecture.md, Scene, Levels of detail), read by a plugin of
// the test's own from what a view tells its subscribers, in children on headless: by size, with each level's given or
// worked out, by each of two cameras, at a box's nearest point, and while a level is not ready; with which material;
// and by pixels, a simpler level mirrored, clipped, tinted and ordered as its entity is.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

// ---- what the last frame's views were told

static struct told_row {
    cog_entity entity;
    cog_mesh mesh;
    cog_material material;
} rows[2][32];
static uint32_t row_counts[2], view_count;

static void keep_rows(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const uint32_t view = view_count++;
    CHECK(view < 2);
    CHECK(draw->entity_count <= 32);
    row_counts[view] = draw->entity_count;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        rows[view][i] = (struct told_row){draw->entities[i], draw->meshes[i], draw->materials[i]};
}

static void render_views(void *, cog_gfx_texture target) {
    view_count = 0;
    draw_scene(nullptr, target);
}

// Checks that view draws entity by mesh and material, or for a mesh of 0 does not draw it.
static void check_drawn_with(uint32_t view, cog_entity entity, cog_mesh mesh, cog_material material) {
    uint32_t i = 0;
    while (i < row_counts[view] && !same_entity(rows[view][i].entity, entity)) i++;
    CHECK_EQ_UINT(mesh.id, i < row_counts[view] ? rows[view][i].mesh.id : 0);
    if (mesh.id) CHECK_EQ_UINT(material.id, rows[view][i].material.id);
}

// The same, by the default material.
static void check_drawn(uint32_t view, cog_entity entity, cog_mesh mesh) {
    check_drawn_with(view, entity, mesh, scene_api->material_get("cog:materials/default"));
}

// ---- meshes and entities

// A mesh made into res of triangle_count triangles, 384 at most, each from the origin over x and y to z, indexed or not.
static cog_mesh make_mesh_into(cog_resource res, uint32_t triangle_count, cog_vec3 corner, bool is_indexed) {
    const cog_vec3 triangle[3] = {{}, {corner.x, 0, corner.z}, {0, corner.y, 0}};
    cog_vec3 positions[3 * 384];
    uint32_t indices[3 * 384];
    for (uint32_t i = 0; i < triangle_count * 3; i++) positions[i] = triangle[indices[i] = i % 3];
    return scene_api->mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                  (cog_bytes){positions, (is_indexed ? 3 : triangle_count * 3) * sizeof *positions},
                                  (cog_bytes){indices, is_indexed ? triangle_count * 3 * sizeof *indices : 0});
}

// One whose box's diagonal is 10.
static cog_mesh make_mesh(uint32_t triangle_count, bool is_indexed) {
    return make_mesh_into(core_api->new_resource_id(), triangle_count, (cog_vec3){6, 8, 0}, is_indexed);
}

static cog_mesh_lods make_list(const cog_mesh_lod *levels, uint32_t count) {
    return scene_api->mesh_lods_create(core_api->new_resource_id(), levels, count);
}

static cog_entity make_listed(cog_mesh_lods list, cog_vec3 position, cog_vec3 scale) {
    const cog_transform transform = {position, cog_quat_identity(), scale};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component()},
                       (const void *const[]){&transform, &list}, 2);
}

static void run_choosing(cog_test_fn body) {
    test_register_headless();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_rows, nullptr);
    test_get_apis();
    platform_api->on_render(render_views, nullptr);
    run_offscreen(body);
}

// ---- by size

static void choosing_by_size(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false),
                   last = make_mesh(1, false), many = make_mesh(100, false), few = make_mesh(16, true),
                   fewer = make_mesh(4, false), dense = make_mesh(384, false), none = {};
    const cog_mesh_lods given = make_list((cog_mesh_lod[]){{full}, {one, 50}, {two, 20}, {none, 10}, {last, 5}}, 5),
                        unsorted = make_list((cog_mesh_lod[]){{full}, {one, 20}, {two, 50}}, 3),
                        // Under 35 by 100 triangles, 14 by 16, 7 by 4 and half of the level before by 384.
                        worked_out = make_list((cog_mesh_lod[]){{many}, {few}, {fewer}, {none}, {last}}, 5),
                        denser = make_list((cog_mesh_lod[]){{many}, {dense, 20}, {few}}, 3);
    // A metre is a pixel, and a mesh 10 metres across.
    const struct {
        cog_mesh_lods list;
        cog_vec3 scale;
        cog_mesh expected;
    } cases[] = {
        {given, {5, 5, 5}, full}, // 50 pixels is not under 50
        {given, {4.9f, 4.9f, 4.9f}, one},
        {given, {.1f, -4.9f, .1f}, one}, // by the largest
        {given, {.1f, .1f, 5.1f}, full},
        {given, {2.1f, 2.1f, 2.1f}, one},
        {given, {1.9f, 1.9f, 1.9f}, two},
        {given, {.9f, .9f, .9f}, none},
        {given, {.4f, .4f, .4f}, last},
        {unsorted, {5.1f, 1, 1}, full},
        {unsorted, {3, 3, 3}, two},
        {unsorted, {1, 1, 1}, two},
        {worked_out, {3.6f, 1, 1}, many},
        {worked_out, {3.4f, 1, 1}, few},
        {worked_out, {1.5f, 1, 1}, few},
        {worked_out, {1.3f, 1, 1}, fewer},
        {worked_out, {.71f, .1f, .1f}, fewer},
        {worked_out, {.6f, .1f, .1f}, none},
        {worked_out, {.3f, .1f, .1f}, last},
        {denser, {1.1f, 1, 1}, dense},
        {denser, {.9f, .9f, .9f}, few},
    };
    constexpr uint32_t case_count = sizeof cases / sizeof *cases;
    cog_entity entities[case_count];
    for (uint32_t i = 0; i < case_count; i++) entities[i] = make_listed(cases[i].list, (cog_vec3){}, cases[i].scale);
    CHECK(step_until_mesh_ready(dense) && platform_api->test_step());
    for (uint32_t i = 0; i < case_count; i++) check_drawn(0, entities[i], cases[i].expected);
    // Each level's look is found once, whatever lists share it: 8 meshes, and the 4 of the mirrored entity's list again.
    CHECK_EQ_UINT(12, scene_get_look_count(scene));

    // Everything half as large.
    scene_api->set_detail(0.5f);
    CHECK(platform_api->test_step());
    check_drawn(0, entities[0], one);
    check_drawn(0, entities[4], two);
    check_drawn(0, entities[11], few);
    scene_api->set_detail(1);
}

BODY(choosing_by_size)

TEST_CHILD(chooses_by_size) {
    run_choosing(body_choosing_by_size);
}

TEST(a_level_is_drawn_under_its_own_size_or_under_one_by_the_triangles_before_it) {
    struct test_child child;
    SPAWN(chooses_by_size, &child);
    check_child(&child);
}

// ---- each view

static void choosing_in_views(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // A metre covers 100 pixels a metre away, and a quarter of that in the small picture.
    cog_camera camera = {.fov_y = 1.57079632679489661923f};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    camera.viewport = (cog_rect){0, 0, .25f, .25f};
    camera.order = 1;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {1, 1, 1}}, &camera}, 2);
    const cog_mesh full = make_mesh(1, false), simpler = make_mesh(1, false),
                   wall = make_mesh_into(core_api->new_resource_id(), 1, (cog_vec3){1, 1, -100}, false);
    // 100 pixels large, and 25 in the small picture.
    const cog_entity prop =
        make_listed(make_list((cog_mesh_lod[]){{full}, {simpler, 60}}, 2), (cog_vec3){0, 0, -10}, (cog_vec3){1, 1, 1});
    // From 2 metres away to 102: 5000 pixels large at its near end and under 200 in its middle.
    const cog_entity long_one =
        make_listed(make_list((cog_mesh_lod[]){{wall}, {simpler, 1000}}, 2), (cog_vec3){0, 0, -2}, (cog_vec3){1, 1, 1});
    CHECK(step_until_mesh_ready(wall) && platform_api->test_step());
    CHECK_EQ_UINT(2, view_count);
    check_drawn(0, prop, full);
    check_drawn(1, prop, simpler);
    check_drawn(0, long_one, wall);
    check_drawn(1, long_one, wall);
}

BODY(choosing_in_views)

TEST_CHILD(chooses_in_each_view) {
    run_choosing(body_choosing_in_views);
}

TEST(each_camera_chooses_by_how_large_a_things_nearest_point_stands_in_its_own_picture) {
    struct test_child child;
    SPAWN(chooses_in_each_view, &child);
    check_child(&child);
}

// ---- levels that are not ready

static void fail_mesh(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_fail(res, "broken");
}

static void choosing_ready_ones(void) {
    core_api->loader_register("*.mesh", 0, fail_mesh, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_resource late_res = core_api->new_resource_id(); // nothing is made into it yet
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), late = {late_res.id}, none = {};
    const cog_mesh broken = scene_api->mesh_get("broken.mesh");
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {late, 60}, {one, 40}, {broken, 20}}, 4),
                        emptied = make_list((cog_mesh_lod[]){{full}, {none, 60}, {late, 40}}, 3);
    const float sizes[] = {7, 5, 3, 1};
    cog_entity entities[4];
    for (int i = 0; i < 4; i++) entities[i] = make_listed(list, (cog_vec3){}, (cog_vec3){sizes[i], sizes[i], sizes[i]});
    const cog_entity empty = make_listed(emptied, (cog_vec3){}, (cog_vec3){3, 3, 3});
    CHECK(step_until_mesh_ready(one) && settle_id("broken.mesh") && platform_api->test_step());
    const cog_mesh standing_in[] = {full, full, one, one};
    for (int i = 0; i < 4; i++) check_drawn(0, entities[i], standing_in[i]);
    check_drawn(0, empty, none);

    make_mesh_into(late_res, 1, (cog_vec3){6, 8, 0}, false);
    CHECK(step_until_mesh_ready(late) && platform_api->test_step());
    check_drawn(0, entities[1], late);
    check_drawn(0, empty, late);
}

BODY(choosing_ready_ones)

TEST_CHILD(chooses_ready_levels) {
    run_choosing(body_choosing_ready_ones);
}

TEST(a_level_that_is_not_ready_or_failed_is_stood_in_for_by_the_one_before_it_and_logged_once) {
    struct test_child child;
    SPAWN(chooses_ready_levels, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logged = strstr(child.output, "broken.mesh");
    CHECK(logged && strchr(logged, '\n') && !strchr(logged, '\n')[1]);
}

// ---- by which material

// An entity with list, or for 0 mesh, as large as size makes it, and with the materials of materials, and own beside it
// where it is given.
static cog_entity make_with_materials(cog_mesh_lods list, cog_mesh mesh, float size, cog_material_lods materials,
                                      cog_material own) {
    const cog_entity made = make_listed(list, (cog_vec3){}, (cog_vec3){size, size, size});
    if (!list.id) put(scene_world, made, scene_api->mesh_component(), &mesh);
    if (materials.id) put(scene_world, made, scene_api->material_lods_component(), &materials);
    if (own.id) put(scene_world, made, scene_api->material_component(), &own);
    return made;
}

static void choosing_materials(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_resource late_res = core_api->new_resource_id(), late_list = core_api->new_resource_id();
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false);
    const cog_material bark = make_unlit_into(core_api->new_resource_id()), late = {late_res.id},
                       picture = make_unlit_into(core_api->new_resource_id()), none = {},
                       standard = scene_api->material_get("cog:materials/default");
    const cog_mesh_lods meshes = make_list((cog_mesh_lod[]){{full}, {one, 40}, {two, 20}}, 3);
    const cog_material_lods
        pair = scene_api->material_lods_create(core_api->new_resource_id(), (cog_material[]){bark, picture}, 2),
        mixed = scene_api->material_lods_create(core_api->new_resource_id(), (cog_material[]){none, bark, late}, 3);
    const struct {
        cog_mesh_lods list; // 0 = full alone
        float size;
        cog_material_lods materials;
        cog_material own;
        cog_mesh mesh; // what is expected
        cog_material material;
    } cases[] = {
        {meshes, 5, pair, none, full, bark},
        {meshes, 3, pair, none, one, picture},
        {meshes, 1, pair, none, two, picture}, // the last stays
        {meshes, 1, {}, bark, two, bark},      // one serves all
        {{}, 1, pair, none, full, bark},       // the first alone
        {meshes, 5, mixed, none, full, standard},
        {meshes, 1, mixed, none, one, bark}, // two's material is not ready
        {meshes, 1, {late_list.id}, none, {}, none},
        {{}, 1, {late_list.id}, none, {}, none},
    };
    constexpr uint32_t case_count = sizeof cases / sizeof *cases;
    cog_entity entities[case_count];
    for (uint32_t i = 0; i < case_count; i++)
        entities[i] = make_with_materials(cases[i].list, full, cases[i].size, cases[i].materials, cases[i].own);
    CHECK(step_until_mesh_ready(two) && settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          platform_api->test_step());
    for (uint32_t i = 0; i < case_count; i++)
        check_drawn_with(0, entities[i], cases[i].mesh, cases[i].material);

    make_unlit_into(late_res);
    scene_api->material_lods_create((cog_resource){late_list.id}, &picture, 1);
    CHECK(platform_api->test_step());
    check_drawn_with(0, entities[6], two, late);
    check_drawn_with(0, entities[7], two, picture);
    check_drawn_with(0, entities[8], full, picture);
}

BODY(choosing_materials)

TEST_CHILD(chooses_materials) {
    run_choosing(body_choosing_materials);
}

TEST(a_level_is_drawn_with_the_material_at_its_place_or_the_last_once_both_are_ready) {
    struct test_child child;
    SPAWN(chooses_materials, &child);
    check_child(&child);
}

// ---- by pixels

// Each entity in the colour of its instance component, times its tint, within its clip.
static const char shown_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32, @location(1) at: vec2f }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i, p.xy);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    cog_clip(in.i, in.at);\n"
    "    return instances[cog_slot(in.i)] * cog_tint_get(in.i);\n"
    "}\n";

// The lower half of the quad.
static cog_mesh make_lower_half(void) {
    static const float positions[4][3] = {{-.5f, -.5f, 0}, {.5f, -.5f, 0}, {.5f, 0, 0}, {-.5f, 0, 0}};
    static const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    return scene_api->mesh_create(core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}},
                                  COG_BYTES(positions), COG_BYTES(indices));
}

static void drawing_a_level(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), shown_wgsl, nullptr, 0);
    const cog_component color = sized_component(16);
    // Blended and with its back faces culled.
    const cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA,
                                                          .cull = COG_GFX_CULL_BACK, .no_depth_write = true,
                                                          .instance_component = color});
    const cog_mesh_lods list =
        make_list((cog_mesh_lod[]){{scene_api->mesh_get("cog:meshes/quad")}, {make_lower_half(), 200}}, 2);
    // Two entities 141 pixels large, mirrored, that draw the left half of the lower half of the quad, so its right one,
    // in green; the second in layer 2. Over the first's place a red quad comes before it by its order alone.
    cog_entity listed[2];
    for (int i = 0; i < 2; i++) {
        listed[i] = make_listed(list, (cog_vec3){200.0f * (float)i, 0, 0}, (cog_vec3){-100, 100, 1});
        put(scene_world, listed[i], scene_api->material_component(), &material);
        put(scene_world, listed[i], color, (float[4]){1, 1, 0, 1});
        put(scene_world, listed[i], scene_api->tint_component(), &(cog_tint){{0, 255, 255, 255}});
        put(scene_world, listed[i], scene_api->clip_component(), &(cog_clip){{-.5f, -.5f, .5f, 1}});
        set_draw_order(listed[i], 1);
    }
    put(scene_world, listed[1], scene_api->visibility_component(), &(cog_visibility){.visible = true, .layers = 2});
    put(scene_world, square((cog_entity){}, 0, 0, material), color, (float[4]){1, 0, 0, 1});
    CHECK(settle_shader(shader));
    PROBE({AT(25, -25), GREEN}, {AT(-25, -25), RED}, {AT(25, 25), RED}, {AT(-25, 25), RED}, {AT(225, -25), BLACK});
}

BODY(drawing_a_level)

TEST_CHILD(draws_a_level) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_level);
}

TEST(a_simpler_level_is_mirrored_clipped_tinted_ordered_and_in_the_layers_of_its_entity) {
    struct test_child child;
    SPAWN(draws_a_level, &child);
    check_child(&child);
}
