// A terrain's patches (architecture.md, Terrain, Patches and levels): the least and the greatest height in each at every
// level, on headless; and on an offscreen target, that those out of view are left out and none that shows, and what the
// profiler tells of it. Each body is a child's.

#include "metrics.h"
#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/terrain.h"
#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"

#include <string.h>

constexpr float pi = 3.14159265f;

// Ground of 0 to 1023, with spires of 60000, some within a patch and some where four meet.
static uint16_t give_spires(uint32_t x, uint32_t z) {
    if ((x % 37 == 20 && z % 37 == 20) || (x % 48 == 0 && z % 48 == 0)) return 60000;
    return (uint16_t)((x * 7919 + z * 104729) % 1024);
}

// That with holes: one of 40 by 40 points, and single ones where patches meet, beside a spire in one of them.
static uint16_t give_holed_spires(uint32_t x, uint32_t z) {
    if (x >= 12 && x <= 51 && z >= 10 && z <= 49) return 65535;
    if (x % 64 == 0 && z % 32 == 8) return 65535;
    return x % 64 == 63 && z % 32 == 7 ? 60000 : give_spires(x, z);
}

// ---- the least and the greatest heights

constexpr uint32_t small_squares = 64;

static cog_bytes get_small_file(const char *path) {
    static const char text[] = "{\"grid_step\": 1, \"lowest\": 0, \"highest\": 60, \"heights\": \"small.r16\"}";
    static uint16_t heights[(small_squares + 1) * (small_squares + 1)];
    if (strcmp(path, "small.terrain.json") == 0) return (cog_bytes){text, strlen(text)};
    if (strcmp(path, "small.r16") != 0) return (cog_bytes){};
    for (uint32_t i = 0; i < sizeof heights / sizeof *heights; i++)
        heights[i] = give_spires(i % (small_squares + 1), i / (small_squares + 1));
    return (cog_bytes){heights, sizeof heights};
}

// Whether the patch at x, z of level has the range of its grid points, those on its edges too, but for holes' marks.
static bool has_own_range(const terrain_resource *terrain, height_fn get_height, uint32_t level, uint32_t x,
                          uint32_t z) {
    const uint32_t side = terrain->patch_squares << level;
    uint16_t least = UINT16_MAX, greatest = 0;
    for (uint32_t row = z * side; row <= (z + 1) * side; row++) {
        for (uint32_t column = x * side; column <= (x + 1) * side; column++) {
            const uint16_t height = get_height(column, row);
            if (height == 65535) continue;
            if (height < least) least = height;
            if (height > greatest) greatest = height;
        }
    }
    const terrain_height_range *range = terrain_get_patch_range(terrain, level, x, z);
    return range->least == least && range->greatest == greatest;
}

static void check_ranges_of(cog_terrain made, height_fn get_height) {
    const terrain_resource *terrain = terrain_read(made, nullptr);
    CHECK(terrain);
    CHECK_EQ_UINT(3, terrain_count_levels(terrain));
    for (uint32_t level = 0; level < 3; level++)
        for (uint32_t z = 0; z < 4u >> level; z++)
            for (uint32_t x = 0; x < 4u >> level; x++) CHECK(has_own_range(terrain, get_height, level, x, z));
}

static void check_ranges(void) {
    mount_file_bytes(get_small_file);
    cog_terrain_desc desc = {.squares = small_squares, .grid_step = 1, .lowest = 0, .highest = 60};
    check_ranges_of(create_terrain(desc, give_spires), give_spires);
    desc.holes = true;
    check_ranges_of(create_terrain(desc, give_holed_spires), give_holed_spires);
    const cog_terrain loaded = terrain_api->get("small.terrain.json");
    CHECK(settle_id("small.terrain.json"));
    check_ranges_of(loaded, give_spires);
}

BODY(check_ranges)

TEST_CHILD(measures_patches) {
    compose();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, body_check_ranges, nullptr));
    CHECK_EQ_STR("", logged);
}

TEST(a_patch_has_the_least_and_the_greatest_height_of_its_points_at_every_level_made_or_loaded) {
    CHECK_CHILD_PASSED(measures_patches);
}

// ---- after a change

// Digs through some spires, raises one, closes part of the wide hole, opens another at a corner of four patches, and
// leaves most as it was.
static float change_spires(int32_t x, int32_t z, float height) {
    if (x >= 17 && x <= 24 && z >= 17 && z <= 24) return 1;
    if (x == 60 && z == 3) return 60;
    if (x >= 30 && x <= 34 && z >= 46 && z <= 50) return COG_TERRAIN_HOLE;
    return x >= 40 && z >= 40 && x <= 51 && z <= 49 ? 2 : height;
}

// Whether terrain's patches have the ranges of one made with the heights it has now.
static bool has_ranges_of_new(const terrain_resource *terrain) {
    const terrain_resource *made = terrain_read(terrain_api->create(core_api->new_resource_id(), &(cog_terrain_desc){
        .squares = terrain->squares, .grid_step = terrain->grid_step, .lowest = terrain->lowest,
        .highest = terrain->highest, .heights = terrain->heights, .holes = terrain->has_holes}), nullptr);
    return memcmp(made->patch_ranges, terrain->patch_ranges,
                  terrain_count_finer_patches(made, terrain_count_levels(made)) * sizeof *made->patch_ranges) == 0;
}

TEST_CHILD(measures_changes) {
    test_register_headless();
    cog_core_metrics_register();
    register_stepped_clock();
    cog_terrain_builtin_register();
    test_get_apis();
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_terrain land = create_terrain(
        (cog_terrain_desc){.squares = small_squares, .grid_step = 1, .lowest = 0, .highest = 60, .holes = true},
        give_holed_spires);
    show_terrain(world, (cog_entity){}, (cog_vec3){}, land);
    scene_api->update(scene);
    core_api->metrics_end_frame();
    scene_api->update(scene);
    core_api->metrics_end_frame();
    CHECK(find_metric("cog.terrain.update").value == 0);

    // One write of all, and then a row of small ones, more than the areas that are kept.
    const terrain_resource *terrain = terrain_read(land, nullptr);
    change_area(world, (cog_terrain_area){0, 0, small_squares + 1, small_squares + 1}, change_spires);
    CHECK(!has_ranges_of_new(terrain));
    scene_api->update(scene);
    core_api->metrics_end_frame();
    CHECK(find_metric("cog.terrain.update").value > 0);
    CHECK(has_ranges_of_new(terrain));
    for (int32_t i = 0; i < 40; i++) write_height(world, i % 8 * 9, i / 8 * 13, 0.5f * (float)i);
    scene_api->update(scene);
    CHECK(has_ranges_of_new(terrain));
    core_api->metrics_end_frame();

    // The same heights once more are no change.
    write_height(world, 9, 0, 0.5f);
    scene_api->update(scene);
    core_api->metrics_end_frame();
    CHECK(find_metric("cog.terrain.update").value == 0);
}

TEST(a_patchs_least_and_greatest_height_follow_a_change_at_every_level_and_nothing_runs_without_one) {
    CHECK_CHILD_PASSED(measures_changes);
}

// ---- what stands in for a hole's mark

static uint32_t part_x; // where the terrain being made has its corner in the spires' land

static uint16_t give_part(uint32_t x, uint32_t z) {
    const uint32_t place = part_x + x;
    const bool is_mark = (place >= 58 && place <= 70 && z >= 20 && z <= 45) || (place == 64 && z == 8);
    return is_mark ? 65535 : give_spires(place, z);
}

TEST_CHILD(finds_land_on_an_edge) {
    compose();
    const terrain_resource *terrains[2];
    for (uint32_t i = 0; i < 2; i++) {
        part_x = i * small_squares;
        terrains[i] = terrain_read(create_terrain((cog_terrain_desc){.squares = small_squares, .grid_step = 1,
                                                                     .lowest = 0, .highest = 60, .holes = true},
                                                  give_part), nullptr);
    }
    // Wherever land of the edge can be seen by a square of the level, it stands in on both sides.
    uint32_t mark_count = 0;
    for (uint32_t level = 0; level < 3; level++) {
        for (uint32_t z = 0; z <= small_squares; z += 1u << level) {
            uint32_t left_x = small_squares, left_z = z, right_x = 0, right_z = z;
            const bool is_left = terrain_find_land(terrains[0], level, &left_x, &left_z);
            const bool is_right = terrain_find_land(terrains[1], level, &right_x, &right_z);
            const uint32_t reach = terrain_get_land_reach(level);
            const bool is_near_land = z < 20 + reach || z + reach > 45;
            mark_count += left_z != z;
            if (is_near_land) CHECK(is_left && is_right && left_x == small_squares && !right_x && left_z == right_z);
        }
    }
    CHECK(mark_count > 8);
    CHECK_EQ_STR("", logged);
}

TEST(a_mark_on_the_edge_of_two_terrains_has_the_same_land_stand_in_for_it_on_both_sides) {
    CHECK_CHILD_PASSED(finds_land_on_an_edge);
}

// ---- out of view

// Whether terrain is told of a view that shows everything, and of one that shows all to x = 100 by its ninth plane
// alone, by the hook's subscriber below.
static bool is_all_shown, is_cut;

static void show_all(void *, void *data) {
    cog_scene_draw_data *draw = data;
    if (is_all_shown) draw->plane_count = 0;
    static const cog_vec4 cutting[9] = {[8] = {-1, 0, 0, 100}};
    if (is_cut) {
        draw->planes = cutting;
        draw->plane_count = 9;
    }
}

// Reads the target, and gives how many patches were drawn in it.
static bool draw_patches(uint8_t target[target_width * target_height * 4], uint32_t *count) {
    if (!read_whole_target(target)) return false;
    const scene_inspected_pass *pass = passes_drawn(1);
    *count = pass && pass->draw_count ? pass->draws[0].instance_count : 0;
    return pass;
}

static void check_culled(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_camera camera = {.fov_y = pi / 3, .clear_color = {0, 0, 255, 255}};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    put(scene_world, scene_camera, scene_api->transform_component(),
        &(cog_transform){{256, 300, 256}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2), {1, 1, 1}});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -1), {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = 3}},
                2);
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){},
        create_terrain((cog_terrain_desc){.squares = 512, .grid_step = 1, .lowest = 0, .highest = 200, .holes = true},
                       give_holed_spires));
    CHECK(platform_api->test_step());
    CHECK(find_metric("cog.terrain.update").value > 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")));
    while (!was_drawn(land)) CHECK(platform_api->test_step());

    // The corner from above, first; then along the ground, tilted, at the spires' tops from below, from outside, and in
    // an orthographic view.
    static const struct {
        cog_vec3 place, axis;
        float angle, detail;
        float fov_y; // 0 = orthographic
    } looks[] = {
        {{12, 40, 12}, {1, 0, 0}, -pi / 2, 8, pi / 3},
        {{250.3f, 5, 260.7f}, {0, 1, 0}, 0.7f, 1, pi / 3},
        {{400.2f, 30, 90.4f}, {0.6f, 0.5f, 0.6f}, 2, 0.3f, pi / 3},
        {{130.6f, 4, 330.1f}, {1, 0, 0}, 1.1f, 1, pi / 3},
        {{-60, 90, 256}, {0, 1, 0}, -pi / 2, 0.5f, pi / 3},
        {{300, 400, 200}, {1, 0, 0}, -1, 4, 0},
        // With squares so large that vertices slide out of their patches.
        {{290.1f, 108.3f, 451.3f}, {-0.211f, -0.511f, -0.348f}, 4.376f, 0.359f, 1.97f},
        {{304.8f, 10.8f, 355.6f}, {0.058f, -0.375f, 0.886f}, 4.609f, 0.003f, 0.27f},
        // Above the low land, of the finest squares, nearly slid onto the next: there only what stands on a hole's mark
        // rises into view, as high as the spire in the patch beside it.
        {{256, 60, -20}, {0, 1, 0}, pi, 1.83f, 0},
    };
    static uint8_t target[target_width * target_height * 4], all[sizeof target];
    for (uint32_t i = 0; i < sizeof looks / sizeof *looks; i++) {
        put(scene_world, scene_camera, scene_api->transform_component(),
            &(cog_transform){looks[i].place, cog_quat_from_axis_angle(looks[i].axis, looks[i].angle), {1, 1, 1}});
        camera.projection = looks[i].fov_y ? COG_CAMERA_PERSPECTIVE : COG_CAMERA_ORTHOGRAPHIC;
        camera.fov_y = looks[i].fov_y;
        camera.height = 60;
        put(scene_world, scene_camera, scene_api->camera_component(), &camera);
        scene_api->set_detail(looks[i].detail);
        uint32_t count, all_count;
        is_all_shown = false;
        CHECK(draw_patches(target, &count));
        CHECK_EQ_FLOAT(count, find_metric("cog.terrain.patches").value, 0);
        CHECK(find_metric("cog.terrain.draw").value > 0);
        is_all_shown = true;
        CHECK(draw_patches(all, &all_count));
        CHECK(has_same_pixels(target, all, 0));
        if (!i) CHECK(count && count < all_count / 10);
        // All but those that are nothing but a hole.
        if (i == sizeof looks / sizeof *looks - 1) CHECK_EQ_UINT(32 * 32 - 4, all_count);
    }
    is_all_shown = false;
    is_cut = true;
    uint32_t count;
    CHECK(draw_patches(target, &count));
    CHECK(count > 32 && count <= 32 * 7); // 7 columns of 16 m begin before it
}

BODY(check_culled)

TEST_CHILD(leaves_patches_out) {
    test_register_builtins();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, show_all, nullptr); // before terrain's own
    cog_terrain_builtin_register();
    cog_core_metrics_register();
    register_stepped_clock();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_culled);
}

TEST(patches_out_of_view_are_left_out_none_that_shows_is_and_the_profiler_counts_those_drawn) {
    struct test_child child;
    SPAWN(leaves_patches_out, &child);
    check_child(&child);
}
