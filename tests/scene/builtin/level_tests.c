// Which level of detail each view draws (api.md, scene; architecture.md, Scene, Levels of detail), read by a plugin of
// the test's own from what a view tells its subscribers, in children on headless: by size, with each level's given or
// worked out, by each of two cameras, at a box's nearest point, and while a level is not ready; with which material;
// what stands under its smallest size, and is not drawn; which two while one fades into the next, in a row each, and
// which one alone while a thing goes; which keeps what at a border, where levels switch at once, as in all the others
// here, or where a shader does not fade, in each camera's picture, whatever the order of its passes; what a light's view
// takes of the camera's it serves; and by pixels, such a view, and a simpler level mirrored, clipped, tinted and ordered
// as its entity is.

#include "cog.h"
#include "metrics.h"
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
} rows[6][32];
static uint32_t row_counts[6], view_count;

static void keep_rows(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    const uint32_t view = view_count++;
    CHECK(view < 6);
    CHECK(draw->entity_count <= 32);
    row_counts[view] = draw->entity_count;
    for (uint32_t i = 0; i < draw->entity_count; i++)
        rows[view][i] = (struct told_row){draw->entities[i], draw->meshes[i], draw->materials[i]};
}

static void render_views(void *, cog_gfx_texture target) {
    view_count = 0;
    draw_scene(nullptr, target);
}

// entity's row among view's, NULL where it has none.
static const struct told_row *find_row(uint32_t view, cog_entity entity) {
    for (uint32_t i = 0; i < row_counts[view]; i++)
        if (same_entity(rows[view][i].entity, entity)) return &rows[view][i];
    return nullptr;
}

// Checks that view draws entity by mesh and material, or for a mesh of 0 does not draw it.
static void check_drawn_with(uint32_t view, cog_entity entity, cog_mesh mesh, cog_material material) {
    const struct told_row *row = find_row(view, entity);
    CHECK_EQ_UINT(mesh.id, row ? row->mesh.id : 0);
    if (mesh.id) CHECK_EQ_UINT(material.id, row->material.id);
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

// Runs body where levels switch at once, until it says otherwise.
static void run_choosing(cog_test_fn body) {
    test_register_headless();
    cog_core_metrics_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_rows, nullptr);
    test_get_apis();
    platform_api->on_render(render_views, nullptr);
    scene_api->set_detail_fade(0);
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

// ---- while one fades into the next

// Checks that view draws entity in two rows, one after the other, by first and then by second, or for 0 by first alone.
static void check_fading(uint32_t view, cog_entity entity, cog_mesh first, cog_mesh second) {
    const struct told_row *row = find_row(view, entity), *end = &rows[view][row_counts[view]];
    CHECK_EQ_UINT(first.id, row ? row->mesh.id : 0);
    if (!row) return;
    const bool has_second = row + 1 < end && same_entity(row[1].entity, entity);
    CHECK_EQ_UINT(second.id, has_second ? row[1].mesh.id : 0);
    uint32_t count = 0;
    for (const struct told_row *at = rows[view]; at < end; at++) count += same_entity(at->entity, entity);
    CHECK_EQ_UINT(1 + has_second, count);
}

static void fading_between(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false),
                   last = make_mesh(1, false), none = {}, late = {core_api->new_resource_id().id};
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}, {two, 45}, {none, 20}, {last, 10}}, 5),
                        unsorted = make_list((cog_mesh_lod[]){{full}, {one, 20}, {two, 50}}, 3),
                        loading = make_list((cog_mesh_lod[]){{full}, {late, 50}, {two, 30}}, 3);
    // A metre is a pixel, and a mesh 10 metres across.
    const struct {
        cog_mesh_lods list;
        float size;
        cog_mesh first, second;
        float smallest; // its own smallest size, 0 for the game's
    } cases[] = {
        {list, 5, full, none},
        {list, 4.95f, full, one},
        {list, 4.51f, full, one}, // a zone ends where the next begins
        {list, 4.49f, one, two},
        {list, 3.61f, one, two},
        {list, 3.59f, two, none},
        {list, 1.9f, two, none}, // alone, into nothing and out of it
        {list, 1.59f, none, none},
        {list, .95f, last, none},
        {unsorted, 4.95f, full, two},
        {unsorted, 4.01f, full, two},
        {unsorted, 1.9f, two, none},
        {loading, 4.5f, full, none}, // full stands in for late
        {loading, 2.7f, full, two},
        // What is too small goes alone, by the level it had there, and the levels have faded by then.
        {list, 4.8f, full, one, 47},
        {list, 4.65f, one, none, 47},
        {list, 4.4f, one, none, 47},
        {list, 3.7f, none, none, 47},
        {unsorted, 4.95f, full, none, 51},
        {unsorted, 4.05f, none, none, 51},
        // Into nothing by the size that comes first.
        {list, 1.75f, two, none, 18},
        {list, 1.59f, none, none, 18},
        {list, 1.75f, two, none, 21},
        {list, 1.65f, none, none, 21},
    };
    constexpr uint32_t case_count = sizeof cases / sizeof *cases;
    cog_entity entities[case_count];
    uint32_t drawn_count = 0;
    for (uint32_t i = 0; i < case_count; i++) {
        const float size = cases[i].size;
        entities[i] = make_listed(cases[i].list, (cog_vec3){}, (cog_vec3){size, size, size});
        if (cases[i].smallest)
            put(scene_world, entities[i], scene_api->smallest_size_component(),
                &(cog_smallest_size){cases[i].smallest});
        drawn_count += cases[i].first.id != 0;
    }
    const cog_material bark = make_unlit_into(core_api->new_resource_id()),
                       picture = make_unlit_into(core_api->new_resource_id());
    const cog_material_lods materials =
        scene_api->material_lods_create(core_api->new_resource_id(), (cog_material[]){bark, picture}, 2);
    put(scene_world, entities[1], scene_api->material_lods_component(), &materials);
    scene_api->set_detail_fade(.2f);
    CHECK(step_until_mesh_ready(last) && settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    // From a level kept while everything was as large, and after everything was smaller, all the same.
    for (int i = 0; i < 2; i++) {
        CHECK(platform_api->test_step());
        for (uint32_t n = 0; n < case_count; n++) check_fading(0, entities[n], cases[n].first, cases[n].second);
        check_drawn_with(0, entities[1], full, bark);
        CHECK_EQ_UINT(picture.id, find_row(0, entities[1])[1].material.id);
        CHECK_EQ_FLOAT(drawn_count, find_metric("cog.scene.drawn").value, 0);
        scene_api->set_detail(.5f);
        CHECK(platform_api->test_step());
        scene_api->set_detail(1);
    }

    const float refused[] = {-.1f, 1, NAN};
    for (int i = 0; i < 3; i++) scene_api->set_detail_fade(refused[i]);
    CHECK_EQ_STR("scene_api->set_detail_fade: part is nan, not a finite number of 0 or more and below 1",
                 core_api->get_last_error());
    scene_api->set_detail_fade(.1f);
    CHECK(platform_api->test_step());
    check_fading(0, entities[4], two, none);
    check_fading(0, entities[9], full, two);
    check_fading(0, entities[10], two, none);
    check_fading(0, entities[6], two, none);
    check_fading(0, entities[22], none, none);
}

BODY(fading_between)

TEST_CHILD(fades_between) {
    run_choosing(body_fading_between);
}

TEST(an_entity_has_a_row_for_each_of_two_levels_from_ones_size_to_a_fifth_less_or_to_the_next_ones) {
    struct test_child child;
    SPAWN(fades_between, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "set_detail_fade: part is -0.1"));
    CHECK(!strstr(child.output, "level_tests.c"));
}

// ---- while what a level's material binds still loads

static void load_texel(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->texture_create(res, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8,
                                                         .size = {1, 1},
                                                         .data = {(uint8_t[4]){255}, 4}});
}

static void waiting_for_a_picture(void) {
    core_api->loader_register("held/*.tex", COG_LOADER_READ_FILE, load_texel, nullptr);
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false);
    cog_material pictured[2];
    for (int i = 0; i < 2; i++) pictured[i] = make_unlit_into(core_api->new_resource_id());
    scene_api->material_set_binding(pictured[1], "base_color_texture",
                                    (cog_gfx_bind){.texture = gfx_api->texture_get("held/card.tex")});
    const cog_mesh_lods meshes = make_list((cog_mesh_lod[]){{full}, {one, 40}}, 2);
    const cog_material_lods materials = scene_api->material_lods_create(core_api->new_resource_id(), pictured, 2);
    const cog_entity far = make_with_materials(meshes, full, 3, materials, (cog_material){}),
                     fading = make_with_materials(meshes, full, 3.8f, materials, (cog_material){}),
                     // What far shows in the place of both.
                     gone = make_with_materials(make_list((cog_mesh_lod[]){{full}, {{}, 40}}, 2), full, 3, materials,
                                                (cog_material){});
    scene_api->set_detail_fade(.2f);
    CHECK(step_until_mesh_ready(one) && settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          platform_api->test_step());
    check_drawn_with(0, far, full, pictured[0]);
    check_drawn_with(0, fading, full, pictured[0]);
    check_drawn_with(0, gone, full, pictured[0]);

    CHECK(release_read() && settle_id("held/card.tex") && platform_api->test_step());
    check_drawn_with(0, far, one, pictured[1]);
    check_fading(0, fading, full, one);
    check_drawn(0, gone, (cog_mesh){});
}

BODY(waiting_for_a_picture)

TEST_CHILD(waits_for_a_picture) {
    run_choosing(body_waiting_for_a_picture);
}

TEST(a_level_whose_materials_texture_still_loads_is_stood_in_for_and_nothing_fades_into_it_until_it_is_ready) {
    struct test_child child;
    SPAWN(waits_for_a_picture, &child);
    check_child(&child);
}

// ---- what is too small

// Draws the scene as the camera sees it, scale times as large, in a pass that names no camera, by detail, {} for its
// own, and by choice.
static void draw_without_camera(cog_gfx_texture target, float scale, cog_scene_detail detail,
                                cog_scene_level_choice choice) {
    const float x = target_width / scale / 2, y = target_height / scale / 2;
    const cog_scene_pass pass = {.name = "color",
                                 .view = cog_mat4_identity(),
                                 .projection = cog_mat4_ortho(-x, x, -y, y, -1000, 1000),
                                 .detail = detail,
                                 .level_choice = choice,
                                 .targets.color[0] = {.texture = target, .keep = true}};
    scene_api->draw(scene, &pass);
}

// The camera's detail, as a light's view that serves it gives it.
static cog_scene_detail get_camera_detail(void) {
    return scene_api->camera_get_detail(scene, scene_camera, (cog_size){target_width, target_height});
}

// The camera's view, then a light's, in which everything is ten times as large, and which goes by the camera's detail.
static void render_light_too(void *, cog_gfx_texture target) {
    render_views(nullptr, target);
    draw_without_camera(target, 10, get_camera_detail(), COG_SCENE_LEVEL_FADING);
}

static void leaving_out_the_small(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_render(render_light_too, nullptr);
    const cog_mesh mesh = make_mesh(1, false), other = make_mesh(1, false),
                   point = make_mesh_into(core_api->new_resource_id(), 1, (cog_vec3){}, false);
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{mesh}, {other, 50}}, 2);
    const cog_local_bounds wide = {{{-15, 0, 0}, {15, 0, 0}}}, narrow = {{{-2, 0, 0}, {2, 0, 0}}};
    const cog_smallest_size never = {0}, half = {.5f}, twenty = {20};
    const cog_component bounds = scene_api->local_bounds_component(), smallest = scene_api->smallest_size_component();
    // By default, at a detail of a half, with 3 pixels the game's smallest size, and with 0.
    enum { BY_DEFAULT, HALVED, UNDER_3, NONE_LEFT_OUT, SETTING_COUNT };
    // A metre is a pixel, and both meshes 10 metres across.
    const struct {
        cog_mesh mesh; // 0 for the list
        cog_vec3 scale;
        cog_component component; // one more, 0 for none
        const void *value;
        bool is_drawn[SETTING_COUNT];
    } cases[] = {
        {mesh, {.11f, .11f, .11f}, 0, nullptr, {true, false, false, true}},
        {mesh, {.09f, .09f, .09f}, 0, nullptr, {false, false, false, true}},
        {mesh, {.01f, .01f, -.5f}, 0, nullptr, {true, true, true, true}},
        {{}, {.09f, .09f, .09f}, 0, nullptr, {false, false, false, true}},
        {{}, {.25f, .25f, .25f}, 0, nullptr, {true, true, false, true}},
        {mesh, {.05f, .05f, .05f}, bounds, &wide, {true, false, false, true}},
        {mesh, {.2f, .2f, .2f}, bounds, &narrow, {false, false, false, true}},
        {mesh, {.001f, .001f, .001f}, smallest, &never, {true, true, true, true}},
        {mesh, {.06f, .06f, .06f}, smallest, &half, {true, false, true, true}},
        {mesh, {1.9f, 1.9f, 1.9f}, smallest, &twenty, {false, false, false, false}},
        {point, {1, 1, 1}, 0, nullptr, {true, true, true, true}},
    };
    constexpr uint32_t case_count = sizeof cases / sizeof *cases;
    cog_entity entities[case_count];
    for (uint32_t i = 0; i < case_count; i++) {
        const cog_transform transform = {{(float)i * 2, 0, 0}, cog_quat_identity(), cases[i].scale};
        entities[i] = make_entity(
            (const cog_component[]){scene_api->transform_component(),
                                    cases[i].mesh.id ? scene_api->mesh_component() : scene_api->mesh_lods_component()},
            (const void *const[]){&transform, cases[i].mesh.id ? (const void *)&cases[i].mesh : &list}, 2);
        if (cases[i].component) put(scene_world, entities[i], cases[i].component, cases[i].value);
    }
    // A sprite, a text and an entity with no mesh, however small.
    const cog_gfx_sprite sprite = gfx_api->atlas_insert(
        core_api->new_resource_id(),
        gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB}),
        COG_BYTES(((const uint8_t[4]){255, 255, 255, 255})), (cog_size){1, 1}, nullptr);
    const cog_gfx_text text = gfx_api->text_create(
        core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), "-", &(cog_gfx_text_style){.size = 32});
    const cog_entity always[] = {
        sprite_entity(scene_world, sprite, (cog_vec2){.01f, .01f}, 0, 0),
        text_entity(scene_world, text, (cog_color){255, 255, 255, 255}, 0, 0),
        make_entity((const cog_component[]){scene_api->transform_component(), bounds},
                    (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {.001f, .001f, .001f}}, &wide}, 2)};
    write_transform(scene_world, always[1], 0, 0, (cog_vec3){.001f, .001f, .001f});
    CHECK(step_until_mesh_ready(point) && step_until_sprite_ready(sprite));
    while (!find_row(0, always[1])) CHECK(platform_api->test_step());

    for (int setting = 0; setting < SETTING_COUNT; setting++) {
        scene_api->set_detail(setting == HALVED ? .5f : 1);
        if (setting >= UNDER_3) scene_api->set_smallest_size(setting == UNDER_3 ? 3 : 0);
        CHECK(platform_api->test_step());
        uint32_t drawn_count = 2; // the sprite and the text
        for (uint32_t i = 0; i < case_count; i++) {
            const bool is_drawn = cases[i].is_drawn[setting];
            drawn_count += is_drawn;
            for (uint32_t view = 0; view < 2; view++)
                if (!find_row(view, entities[i]) == is_drawn) {
                    printf("case %u, setting %d, view %u\n", i, setting, view);
                    CHECK(false);
                }
        }
        for (int i = 0; i < 3; i++) CHECK(find_row(0, always[i]) && find_row(1, always[i]));
        // Each view counts its own.
        CHECK_EQ_FLOAT(2 * drawn_count, find_metric("cog.scene.drawn").value, 0);
    }

    // A click hits what is not drawn, and what is refused changes nothing.
    cog_scene_hit hit;
    CHECK(scene_api->raycast(scene, (cog_ray){{28, 14, 10}, {0, 0, -1}}, UINT32_MAX, &hit));
    CHECK(same_entity(entities[9], hit.entity));
    const float refused[] = {-1, NAN, INFINITY};
    for (int i = 0; i < 3; i++) scene_api->set_smallest_size(refused[i]);
    CHECK_EQ_STR("scene_api->set_smallest_size: pixels is inf, not a finite number of 0 or more",
                 core_api->get_last_error());
    CHECK(platform_api->test_step());
    CHECK(find_row(0, entities[1]));
}

BODY(leaving_out_the_small)

TEST_CHILD(leaves_out_the_small) {
    run_choosing(body_leaving_out_the_small);
}

TEST(a_mesh_under_its_own_smallest_size_or_the_games_by_the_box_it_is_culled_by_is_left_out_of_a_view_and_its_light_s) {
    struct test_child child;
    SPAWN(leaves_out_the_small, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "set_smallest_size: pixels is -1"));
    CHECK(!strstr(child.output, "level_tests.c"));
}

// ---- at a border

// Draws a frame in which all counts as detail times as large.
static bool step_at(float detail) {
    scene_api->set_detail(detail);
    return platform_api->test_step();
}

static void keeping_at_borders(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false),
                   last = make_mesh(1, false), none = {};
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}, {two, 20}, {none, 10}, {last, 5}}, 5);
    // At a detail of 1 the first two are 50 pixels large, and the others 1, the smallest size of all but the second.
    const cog_entity listed = make_listed(list, (cog_vec3){}, (cog_vec3){5, 5, 5}),
                     sized = make_with_materials((cog_mesh_lods){}, full, 5, (cog_material_lods){}, (cog_material){}),
                     plain = make_with_materials((cog_mesh_lods){}, full, .1f, (cog_material_lods){}, (cog_material){}),
                     tiny = make_listed(list, (cog_vec3){}, (cog_vec3){.1f, .1f, .1f});
    put(scene_world, sized, scene_api->smallest_size_component(), &(cog_smallest_size){50});
    CHECK(step_until_mesh_ready(last) && step_at(1.05f));
    const struct {
        float detail;
        cog_mesh listed, sized, plain, tiny;
    } steps[] = {
        {1.05f, full, full, full, last}, {.95f, full, full, none, last}, {.91f, full, full, none, last},
        {.89f, one, none, none, none},   {.99f, one, none, none, none},  {1.01f, full, full, full, last},
        {.38f, one, none, none, none},   {.35f, two, none, none, none},  {.39f, two, none, none, none},
        {.41f, one, none, none, none},   {.17f, none, none, none, none}, {.095f, none, none, none, none},
        {.089f, last, none, none, none}, {.099f, last, none, none, none}, {.11f, none, none, none, none},
        {1.01f, full, full, full, last},
    };
    for (uint32_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        CHECK(step_at(steps[i].detail));
        check_drawn(0, listed, steps[i].listed);
        check_drawn(0, sized, steps[i].sized);
        check_drawn(0, plain, steps[i].plain);
        check_drawn(0, tiny, steps[i].tiny);
    }

    // With the game's own set, what has no list keeps by the margin too.
    scene_api->set_smallest_size(.5f);
    CHECK(step_at(.55f));
    check_drawn(0, plain, full);
    CHECK(step_at(.48f));
    check_drawn(0, plain, full);
    CHECK(step_at(.44f));
    check_drawn(0, plain, none);
}

BODY(keeping_at_borders)

TEST_CHILD(keeps_at_borders) {
    run_choosing(body_keeping_at_borders);
}

TEST(a_level_and_a_smallest_size_that_was_set_hold_to_a_tenth_below_and_come_back_at_the_size_itself) {
    struct test_child child;
    SPAWN(keeps_at_borders, &child);
    check_child(&child);
}

// ---- by a shader that does not fade

#define DRAWN_WGSL                                                                                                     \
    "#include cog:wgsl/scene\n"                                                                                        \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"      \
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"                                       \
    "}\n"                                                                                                              \
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(1.0); }\n"

static void switching_by_shader(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false), none = {};
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}, {two, 20}}, 3);
    // One that fades, one that does not and one that fails to.
    static const char *const sources[] = {DRAWN_WGSL "//#if IS_FADING\nconst on = 1;\n//#endif\n", DRAWN_WGSL,
                                          DRAWN_WGSL "//#if IS_FADING\nstruct Broken;\n//#endif\n"};
    cog_gfx_shader shaders[3];
    cog_material materials[3];
    for (int i = 0; i < 3; i++) {
        shaders[i] = gfx_api->shader_create(core_api->new_resource_id(), sources[i], nullptr, 0);
        materials[i] =
            scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shaders[i]});
    }
    const cog_material fading = materials[0], plain = materials[1], broken = materials[2];
    const cog_material_lods mixed =
        scene_api->material_lods_create(core_api->new_resource_id(), (cog_material[]){plain, fading}, 2);
    // At a detail of 1 all are 50 pixels large, the smallest size of the last two, which have no levels.
    cog_entity entities[] = {
        make_with_materials(list, none, 5, (cog_material_lods){}, broken),
        make_with_materials(list, none, 5, (cog_material_lods){}, plain),
        make_with_materials(list, none, 5, mixed, (cog_material){}),
        make_with_materials((cog_mesh_lods){}, full, 5, (cog_material_lods){}, plain),
        make_with_materials((cog_mesh_lods){}, full, 5, (cog_material_lods){}, fading),
    };
    for (int i = 3; i < 5; i++)
        put(scene_world, entities[i], scene_api->smallest_size_component(), &(cog_smallest_size){50});
    scene_api->set_detail_fade(.2f);
    scene_api->set_detail(.95f);
    while (!find_row(0, entities[0]))
        CHECK(platform_api->test_step() && gfx_api->shader_get_state(shaders[2]) != COG_RESOURCE_FAILED);
    // Until its variant has failed.
    check_fading(0, entities[0], full, one);
    CHECK(step_until_variants_ready() && platform_api->test_step());
    check_fading(0, entities[0], one, none);

    // What the first two and the third draw, the third in two rows where it has a second, and then the last two.
    const struct {
        float detail;
        cog_mesh switching, mixed, second, plain, fading;
    } steps[] = {
        {1.05f, full, full, none, full, full}, {.95f, full, full, none, full, full},
        {.89f, one, one, none, none, full},    {.99f, one, one, none, none, full},
        {1.01f, full, full, none, full, full}, {.38f, one, one, two, none, none},
        {.35f, two, one, two, none, none},     {.39f, two, one, two, none, none},
        {.41f, one, one, none, none, none},
    };
    for (uint32_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        CHECK(step_at(steps[i].detail));
        for (int n = 0; n < 2; n++) check_fading(0, entities[n], steps[i].switching, none);
        check_fading(0, entities[2], steps[i].mixed, steps[i].second);
        check_fading(0, entities[3], steps[i].plain, none);
        check_fading(0, entities[4], steps[i].fading, none);
    }
}

BODY(switching_by_shader)

TEST_CHILD(switches_by_shader) {
    run_choosing(body_switching_by_shader);
}

TEST(what_cannot_fade_by_its_shader_its_neighbours_or_a_failed_variant_switches_by_the_margin_and_the_rest_fades) {
    struct test_child child;
    SPAWN(switches_by_shader, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // Logged once.
    const char *logged = strstr(after_version(&child), "struct Broken");
    CHECK(logged && strchr(logged, '\n') && !strchr(logged, '\n')[1]);
}

// ---- what keeps nothing

static void render_without_camera_too(void *, cog_gfx_texture target) {
    render_views(nullptr, target);
    draw_without_camera(target, 1, (cog_scene_detail){}, COG_SCENE_LEVEL_FADING);
}

static void render_without_camera(void *, cog_gfx_texture target) {
    view_count = 0;
    scene_api->update(scene);
    draw_without_camera(target, 1, (cog_scene_detail){}, COG_SCENE_LEVEL_FADING);
}

static void render_nothing(void *, cog_gfx_texture) {}

static void forgetting(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_render(render_without_camera_too, nullptr);
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false);
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}}, 2);
    cog_entity listed = make_listed(list, (cog_vec3){}, (cog_vec3){5, 5, 5});
    CHECK(step_until_mesh_ready(one) && step_at(1.05f) && step_at(.95f));
    check_drawn(0, listed, full);
    check_drawn(1, listed, one); // a view with no camera keeps nothing

    // Another entity at its index.
    const uint32_t index = listed.index;
    destroy_entity(scene_world, listed);
    listed = make_listed(list, (cog_vec3){}, (cog_vec3){5, 5, 5});
    CHECK_EQ_UINT(index, listed.index);
    CHECK(platform_api->test_step());
    check_drawn(0, listed, one);

    // One out of view for a frame.
    CHECK(step_at(1.05f) && step_at(.95f));
    check_drawn(0, listed, full);
    write_transform(scene_world, listed, 10000, 0, (cog_vec3){5, 5, 5});
    CHECK(platform_api->test_step());
    check_drawn(0, listed, (cog_mesh){});
    write_transform(scene_world, listed, 0, 0, (cog_vec3){5, 5, 5});
    CHECK(platform_api->test_step());
    check_drawn(0, listed, one);

    // A camera not drawn for a frame, and a scene not drawn at all.
    const cog_render_fn others[] = {render_without_camera, render_nothing};
    for (int i = 0; i < 2; i++) {
        CHECK(step_at(1.05f) && step_at(.95f));
        check_drawn(0, listed, full);
        platform_api->on_render(others[i], nullptr);
        CHECK(platform_api->test_step());
        platform_api->on_render(render_without_camera_too, nullptr);
        CHECK(platform_api->test_step());
        check_drawn(0, listed, one);
    }
}

BODY(forgetting)

TEST_CHILD(forgets) {
    run_choosing(body_forgetting);
}

TEST(an_entity_new_out_of_view_or_of_a_camera_not_drawn_takes_its_level_at_once) {
    struct test_child child;
    SPAWN(forgets, &child);
    check_child(&child);
}

// A texture of size to draw a picture into.
static cog_gfx_texture make_picture(cog_size size) {
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_BGRA8_SRGB, .size = size, .render_target = true});
}

// The camera's picture, and one half as large of the same camera's, drawn first or last.
static cog_gfx_texture half_target;
static bool is_half_first;

static void render_half_too(void *, cog_gfx_texture target) {
    view_count = 0;
    scene_api->update(scene);
    for (int i = 0; i < 2; i++)
        scene_api->draw(scene, &(cog_scene_pass){
                                   .name = "color",
                                   .camera = scene_camera,
                                   .targets.color[0] = {.texture = (i == 0) == is_half_first ? half_target : target},
                               });
}

static void keeping_in_any_order(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = target_height});
    half_target = make_picture((cog_size){target_width / 2, target_height / 2});
    platform_api->on_render(render_half_too, nullptr);
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false);
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}}, 2);
    const cog_entity listed = make_listed(list, (cog_vec3){}, (cog_vec3){5, 5, 5});
    CHECK(step_until_mesh_ready(one));
    for (int i = 0; i < 2; i++) {
        is_half_first = i;
        CHECK(step_at(1.05f));
        for (int frame = 0; frame < 2; frame++) {
            CHECK(step_at(.95f));
            CHECK_EQ_UINT(2, view_count);
            check_drawn(is_half_first, listed, full);
            check_drawn(!is_half_first, listed, one);
        }
    }
}

BODY(keeping_in_any_order)

TEST_CHILD(keeps_in_any_order) {
    run_choosing(body_keeping_in_any_order);
}

TEST(a_cameras_larger_picture_keeps_its_levels_whether_a_smaller_one_is_drawn_before_it_or_after) {
    struct test_child child;
    SPAWN(keeps_in_any_order, &child);
    check_child(&child);
}

// ---- in a light's view

// The frame's views: the camera's; a light's that serves none, in which, as in each light's, everything is half as
// large and twice as much is in view; the camera's again, by the simplest levels; and lights' that serve the camera, in
// each way to choose. Reversed, the last is drawn first.
enum { BY_CAMERA, LIGHT_ALONE, CAMERA_SIMPLEST, LIGHT_FADING, LIGHT_SWITCHING, LIGHT_SIMPLEST, LIGHT_VIEW_COUNT };
static bool is_reversed;

static void render_lights(void *, cog_gfx_texture target) {
    memset(row_counts, 0, sizeof row_counts);
    scene_api->update(scene);
    for (uint32_t i = 0; i < LIGHT_VIEW_COUNT; i++) {
        const uint32_t which = is_reversed ? LIGHT_VIEW_COUNT - 1 - i : i;
        view_count = which; // so that its rows are at its name's place
        if (which == BY_CAMERA || which == CAMERA_SIMPLEST)
            scene_api->draw(scene, &(cog_scene_pass){.name = "color",
                                                     .camera = scene_camera,
                                                     .level_choice = which == BY_CAMERA ? COG_SCENE_LEVEL_FADING
                                                                                        : COG_SCENE_LEVEL_SIMPLEST,
                                                     .targets.color[0] = {.texture = target}});
        else if (which == LIGHT_ALONE)
            draw_without_camera(target, .5f, (cog_scene_detail){}, COG_SCENE_LEVEL_FADING);
        else
            draw_without_camera(target, .5f, get_camera_detail(), (cog_scene_level_choice)(which - LIGHT_FADING));
    }
}

static void choosing_for_lights(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_render(render_lights, nullptr);
    const cog_mesh full = make_mesh(1, false), one = make_mesh(1, false), two = make_mesh(1, false), none = {};
    const cog_mesh_lods list = make_list((cog_mesh_lod[]){{full}, {one, 50}, {two, 20}, {none, 10}}, 4);
    // Two that are 50 pixels large, the second past the camera's picture, and two under a pixel.
    const cog_entity seen = make_listed(list, (cog_vec3){}, (cog_vec3){5, 5, 5}),
                     unseen = make_listed(list, (cog_vec3){target_width * .75f, 0, 0}, (cog_vec3){5, 5, 5}),
                     tiny = make_listed(list, (cog_vec3){}, (cog_vec3){.09f, .09f, .09f}),
                     plain = make_with_materials((cog_mesh_lods){}, full, .09f, (cog_material_lods){},
                                                 (cog_material){});
    CHECK(step_until_mesh_ready(two));
    for (int i = 0; i < 2; i++) {
        is_reversed = i;
        CHECK(step_at(1.05f));
        check_drawn(LIGHT_FADING, unseen, full);
        // By the margin from what the camera kept, which it did of what it showed alone, and by its own choice.
        for (int frame = 0; frame < 2; frame++) {
            CHECK(step_at(.95f));
            check_drawn(BY_CAMERA, seen, full);
            check_drawn(BY_CAMERA, unseen, none);
            for (uint32_t which = LIGHT_FADING; which <= LIGHT_SWITCHING; which++) {
                check_drawn(which, seen, full);
                check_drawn(which, unseen, one);
            }
            check_drawn(LIGHT_SIMPLEST, seen, two);
            check_drawn(LIGHT_SIMPLEST, unseen, two);
            check_drawn(LIGHT_ALONE, seen, one);
            check_drawn(CAMERA_SIMPLEST, seen, two);
            for (uint32_t view = 0; view < LIGHT_VIEW_COUNT; view++) {
                check_drawn(view, tiny, none);
                check_drawn(view, plain, none);
            }
        }
    }

    scene_api->set_detail_fade(.2f);
    CHECK(platform_api->test_step());
    check_fading(BY_CAMERA, seen, full, one);
    check_fading(LIGHT_FADING, seen, full, one);
    check_fading(LIGHT_FADING, unseen, full, one);
    check_fading(LIGHT_SWITCHING, seen, one, none);
    check_fading(LIGHT_SIMPLEST, seen, two, none);
    // What goes alone, by its smallest size and into a level with no mesh, goes at once where nothing fades.
    CHECK(step_at(1));
    check_fading(BY_CAMERA, plain, full, none);
    check_fading(LIGHT_FADING, plain, full, none);
    check_fading(LIGHT_SWITCHING, plain, none, none);
    check_fading(LIGHT_SIMPLEST, plain, none, none);
    CHECK(step_at(.18f));
    check_fading(LIGHT_FADING, seen, two, none);
    check_fading(LIGHT_SWITCHING, seen, none, none);
    // So small that the camera draws none of its levels, but for the simplest.
    CHECK(step_at(.15f));
    check_drawn(LIGHT_FADING, seen, none);
    check_drawn(LIGHT_SIMPLEST, seen, two);
}

BODY(choosing_for_lights)

TEST_CHILD(chooses_for_lights) {
    run_choosing(body_choosing_for_lights);
}

TEST(a_lights_view_takes_its_cameras_very_choice_whichever_is_drawn_first_or_that_with_no_fade_or_the_simplest) {
    struct test_child child;
    SPAWN(chooses_for_lights, &child);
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

// The quad, and its lower half under 200 pixels.
static cog_mesh_lods make_halved_list(void) {
    return make_list((cog_mesh_lod[]){{scene_api->mesh_get("cog:meshes/quad")}, {make_lower_half(), 200}}, 2);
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
    const cog_mesh_lods list = make_halved_list();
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

// The camera's picture, into a texture of its own, then a light's view that serves it, in which everything is half as
// large, for PROBE.
static cog_gfx_texture camera_picture;

static void render_light_alone(void *, cog_gfx_texture target) {
    draw_scene(nullptr, camera_picture);
    draw_without_camera(target, .5f, get_camera_detail(), COG_SCENE_LEVEL_FADING);
    probe_read(target);
}

static void drawing_for_a_light(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    camera_picture = make_picture((cog_size){target_width, target_height});
    platform_api->on_render(render_light_alone, nullptr);
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), shown_wgsl, nullptr, 0);
    const cog_component color = sized_component(16);
    const cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = shader, .instance_component = color});
    const cog_mesh_lods list = make_halved_list();
    // Two of 226 pixels, one past the camera's picture, so each is the whole quad, and one of 113, the lower half.
    const struct {
        float x, side;
    } things[] = {{0, 160}, {target_width * .75f, 160}, {-200, 80}};
    for (int i = 0; i < 3; i++) {
        const cog_entity thing =
            make_listed(list, (cog_vec3){things[i].x, 0, 0}, (cog_vec3){things[i].side, things[i].side, 1});
        put(scene_world, thing, scene_api->material_component(), &material);
        put(scene_world, thing, color, (float[4]){0, 1, 0, 1});
    }
    CHECK(settle_shader(shader));
    const int32_t past = target_width * 3 / 8;
    PROBE({AT(0, 20), GREEN}, {AT(0, -20), GREEN}, {AT(past, 20), GREEN}, {AT(past, -20), GREEN},
          {AT(-100, 10), {0, 0, 0, 0}}, {AT(-100, -10), GREEN});
}

BODY(drawing_for_a_light)

TEST_CHILD(draws_for_a_light) {
    test_register_builtins();
    test_get_apis();
    run_offscreen(body_drawing_for_a_light);
}

TEST(a_lights_view_shows_the_level_its_camera_does) {
    struct test_child child;
    SPAWN(draws_for_a_light, &child);
    check_child(&child);
}
