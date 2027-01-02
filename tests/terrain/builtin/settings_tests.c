// The settings of terrain (architecture.md, Terrain, Patches and levels), each test in a child: on headless, what the
// setter takes and refuses, and that the next frame's land is of fewer patches by them while a mesh keeps its level;
// and on an offscreen target, by pixels, that the colour picture begins and is alone where they say, with nothing
// compiled for it. That they open no crack is in draw_tests.c, that a shadow's map follows them in shadow_tests.c, and
// that they stay after a device loss in ground_tests.c.

#include "metrics.h"
#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static bool is_same(cog_terrain_settings a, cog_terrain_settings b) {
    return memcmp(&a, &b, sizeof a) == 0;
}

// Checks that given is refused, by an error that ends with error, and changes nothing.
static void check_refused(const cog_terrain_settings *given, const char *error) {
    static const char call[] = "terrain_api->set_settings: ";
    const cog_terrain_settings before = terrain_api->get_settings();
    terrain_api->set_settings(given);
    const char *last = core_api->get_last_error();
    CHECK(!strncmp(last, call, sizeof call - 1));
    CHECK_EQ_STR(error, last + sizeof call - 1);
    CHECK(is_same(before, terrain_api->get_settings()));
}

static void check_taken(cog_terrain_settings given) {
    terrain_api->set_settings(&given);
    CHECK(is_same(given, terrain_api->get_settings()));
}

TEST_CHILD(takes_and_refuses_settings) {
    test_register_headless();
    cog_terrain_builtin_register();
    test_get_apis();
    const cog_terrain_settings defaults = terrain_api->get_settings();
    CHECK(is_same((cog_terrain_settings){200, 300, 6, 0.15f}, defaults));
    check_taken((cog_terrain_settings){0, 1e-6f, 1e-6f, 1e-6f});
    check_taken((cog_terrain_settings){1e30f, 1e31f, 1e30f, 0.5f});
    check_taken(defaults);

    static const struct {
        cog_terrain_settings given;
        const char *error;
    } refused[] = {
        {{-1, 300, 6, 0.15f}, "settings->picture_start is -1, not a finite number of 0 or more"},
        {{NAN, 300, 6, 0.15f}, "settings->picture_start is nan, not a finite number of 0 or more"},
        {{200, INFINITY, 6, 0.15f}, "settings->picture_end is inf, not a finite number above picture_start"},
        {{200, 200, 6, 0.15f}, "settings->picture_end is 200, not above picture_start, 200"},
        {{200, 300, 0, 0.15f}, "settings->square_pixels is 0, not a finite number above 0"},
        {{200, 300, INFINITY, 0.15f}, "settings->square_pixels is inf, not a finite number above 0"},
        {{200, 300, 6, 0}, "settings->slide is 0, not a finite number above 0 and up to 0.5"},
        {{200, 300, 6, 0.51f}, "settings->slide is 0.51, not a finite number above 0 and up to 0.5"},
        {{200, 300, 6, NAN}, "settings->slide is nan, not a finite number above 0 and up to 0.5"},
    };
    for (size_t i = 0; i < sizeof refused / sizeof *refused; i++) check_refused(&refused[i].given, refused[i].error);
    check_refused(nullptr, "settings is NULL");
}

TEST(terrains_settings_are_the_defaults_or_what_was_last_set_and_a_field_out_of_its_range_has_all_refused) {
    struct test_child child;
    SPAWN(takes_and_refuses_settings, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "settings_tests.c"));
}

static uint16_t give_level(uint32_t, uint32_t) {
    return 0;
}

// ---- finer and coarser land

static bool is_setting_within; // whether the next view drawn sets squares of twice the pixels, once

static void set_within_frame(void *, void *) {
    if (!is_setting_within) return;
    is_setting_within = false;
    cog_terrain_settings settings = terrain_api->get_settings();
    settings.square_pixels *= 2;
    terrain_api->set_settings(&settings);
}

// How many patches the last frame's pass at index drew of the land.
static uint32_t count_patches(uint32_t index, cog_entity land) {
    const scene_inspected_pass *pass = &passes_drawn(2)[index];
    for (uint32_t i = 0; i < pass->draw_count; i++)
        if (same_entity(pass->draws[i].entities[0], land)) return pass->draws[i].instance_count;
    return 0;
}

static void check_coarser(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_camera camera = {.fov_y = pi / 3, .far_plane = 2000, .order = 1};
    const cog_transform place = {{128, 30, 250}, cog_quat_identity(), {1, 1, 1}};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    *transform_of(scene_world, scene_camera) = place;
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&place, &(cog_camera){.fov_y = pi / 3, .far_plane = 2000}}, 2);
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){},
        create_terrain((cog_terrain_desc){.squares = 1024, .grid_step = 0.25f, .lowest = 0, .highest = 1}, give_level));
    // A patch is 16 pixels wide at least, and many are in view.
    cog_terrain_settings settings = terrain_api->get_settings();
    settings.square_pixels = 1;
    terrain_api->set_settings(&settings);
    // 75 pixels across its diagonal, and simpler under 50: so at half the detail, and not by the land's settings.
    const cog_mesh full = scene_api->mesh_get("cog:meshes/cube");
    const cog_mesh_lods list = scene_api->mesh_lods_create(
        core_api->new_resource_id(), (cog_mesh_lod[]){{full}, {scene_api->mesh_get("cog:meshes/quad"), 50}}, 2);
    const cog_entity thing = make_entity(
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component()},
        (const void *const[]){&(cog_transform){{128, 30, 210}, cog_quat_identity(), {10, 10, 10}}, &list}, 2);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/terrain")) &&
          step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));
    while (!was_drawn(land)) CHECK(platform_api->test_step());
    CHECK(passes_drawn(2));
    const uint32_t count = count_patches(0, land);
    CHECK(count == count_patches(1, land) && find_drawn_mesh(&passes_drawn(2)[0], thing) == full.id);

    // Set as the first of two views is drawn, it counts from the next frame.
    is_setting_within = true;
    CHECK(platform_api->test_step());
    CHECK(!is_setting_within && passes_drawn(2));
    CHECK_EQ_UINT(count, count_patches(0, land));
    CHECK_EQ_UINT(count, count_patches(1, land));
    CHECK(platform_api->test_step());
    CHECK(passes_drawn(2));
    CHECK(count_patches(0, land) && count_patches(0, land) * 5 < count * 2);
    CHECK_EQ_UINT(count_patches(0, land), count_patches(1, land));
    CHECK(find_drawn_mesh(&passes_drawn(2)[0], thing) == full.id);
}

BODY(check_coarser)

TEST_CHILD(draws_coarser) {
    test_register_headless();
    cog_terrain_builtin_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, set_within_frame, nullptr); // after terrain's own
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_coarser);
}

TEST(at_twice_the_pixels_a_square_the_next_frames_land_is_of_far_fewer_patches_and_meshes_are_as_before) {
    struct test_child child;
    SPAWN(draws_coarser, &child);
    check_child(&child);
}

// ---- where the colour picture begins

// Whether target has the ground, red, nearer to its middle than start metres and the picture, green, past end, at a
// pixel a metre from 10 metres up, and in between never less of it than nearer, and half of it half way.
static bool has_picture_from(const uint8_t *target, float start, float end) {
    bool is_so = true;
    const uint8_t *last = pixel_in(target, AT(0, 0));
    for (int32_t x = 0; x < target_width / 2; x++) {
        const uint8_t *pixel = pixel_in(target, AT(x, 0));
        const float distance = hypotf((float)x + 0.5f, 10);
        if (distance < start) is_so &= pixel[2] == 255 && !pixel[1];
        else if (distance > end) is_so &= !pixel[2] && pixel[1] == 255;
        else is_so &= pixel[2] <= last[2] && pixel[1] >= last[1];
        // Half the light of each is 188 of 255 as it is stored.
        if (fabsf(distance - (start + end) / 2) < 0.5f) is_so &= abs(pixel[2] - 188) < 6 && abs(pixel[1] - 188) < 6;
        last = pixel;
    }
    return is_so;
}

static void check_picture(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    look_down_at((cog_vec3){0, 10, 0}, 1);
    static const uint8_t red[4] = {255, 0, 0, 255}, green[4] = {0, 255, 0, 255};
    const cog_material look = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/terrain"), .texture_count = 1,
                             .textures = &(cog_material_texture){
                                 "base_color_texture", create_set(COG_BYTES(red), (cog_size){1, 1}, 1, true)}});
    const cog_gfx_texture picture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {1, 1}, .data = COG_BYTES(green)});
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){-512, 0, -512},
        create_terrain((cog_terrain_desc){.squares = 64, .grid_step = 16, .lowest = 0, .highest = 1,
                                          .color_picture = picture}, give_level));
    put(scene_world, land, scene_api->material_component(), &look);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(land));

    static const float distances[][2] = {{40, 90}, {100, 300}, {1000, 1001}};
    static uint8_t target[target_width * target_height * 4];
    for (uint32_t i = 0; i < sizeof distances / sizeof *distances; i++) {
        cog_terrain_settings settings = terrain_api->get_settings();
        settings.picture_start = distances[i][0];
        settings.picture_end = distances[i][1];
        terrain_api->set_settings(&settings);
        CHECK(read_whole_target(target));
        CHECK(has_picture_from(target, distances[i][0], distances[i][1]));
        CHECK(find_metric("cog.gfx.pipelines_made").value == 0 && !scene_variants_pending());
    }
}

BODY(check_picture)

TEST_CHILD(draws_picture_from) {
    test_register_builtins();
    cog_terrain_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_picture);
}

TEST(the_colour_picture_begins_and_is_alone_at_the_distances_set_with_nothing_compiled_for_them) {
    struct test_child child;
    SPAWN(draws_picture_from, &child);
    check_child(&child);
}
