// The settings of shadows (architecture.md, Scene, Shadows), in children and with no GPU: what a camera's own count
// as out of their range, what the setter takes and refuses, by the api alone, and in a game that registers no
// shadows, that what is read is whole while another thread sets, and, on headless, that each setting changes the
// map of the next frame drawn. How an edge looks by them is in shadow_tests.c.

#include "cog.h"
#include "run.h"
#include "scene/builtin/shadows.h"
#include "scene_run.h"
#include "test.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

TEST(a_cameras_own_number_out_of_its_range_counts_as_the_nearest_in_it) {
    const cog_camera_shadows high = scene_clamp_camera_shadows(
        (cog_camera_shadows){9, INFINITY, 2, {INFINITY, 1, 2}, 1.5f, 7, INFINITY, 5});
    CHECK(high.cascades == 4 && high.suns == 4);
    CHECK(isfinite(high.distance) && high.distance > 1e30f && isfinite(high.caster_distance));
    CHECK(high.cascade_split < 1 && high.cascade_split > .99f);
    CHECK(isfinite(high.cascade_ends[0]) && high.cascade_ends[1] == 1 && high.cascade_ends[2] == 2);
    CHECK(high.cascade_blend == 1 && high.distance_fade == 1);
    const cog_camera_shadows low = scene_clamp_camera_shadows(
        (cog_camera_shadows){0, NAN, -1, {NAN, -1, -INFINITY}, -1, NAN, -5});
    CHECK(low.cascades == 0 && low.distance == 0 && low.caster_distance == 0);
    CHECK(low.cascade_split > 0 && low.cascade_split < .01f);
    for (int i = 0; i < 3; i++) CHECK_EQ_FLOAT(0, low.cascade_ends[i], 0);
    CHECK(low.cascade_blend == 0 && low.distance_fade == 0);
}

static bool is_same(const cog_shadow_settings *a, const cog_shadow_settings *b) {
    // All of their bytes but the padding after the last of the camera's.
    constexpr size_t last = offsetof(cog_shadow_settings, camera.spot_lights),
                     next = offsetof(cog_shadow_settings, sun_edge);
    return !memcmp(a, b, last) && a->camera.spot_lights == b->camera.spot_lights &&
           !memcmp((const char *)a + next, (const char *)b + next, sizeof *a - next);
}

// Checks that given is refused, by an error that ends with error, and changes nothing.
static void check_refused(const cog_shadow_settings *given, const char *error) {
    static const char call[] = "scene_api->set_shadow_settings: ";
    const cog_shadow_settings before = scene_api->get_shadow_settings();
    scene_api->set_shadow_settings(given);
    const char *last = core_api->get_last_error();
    CHECK(!strncmp(last, call, sizeof call - 1));
    CHECK_EQ_STR(error, last + sizeof call - 1);
    const cog_shadow_settings after = scene_api->get_shadow_settings();
    CHECK(is_same(&before, &after));
}

// Checks that given is taken, whole.
static void check_taken(cog_shadow_settings given) {
    scene_api->set_shadow_settings(&given);
    const cog_shadow_settings read = scene_api->get_shadow_settings();
    CHECK(is_same(&given, &read));
}

// Checks that the defaults with field changed to value are refused.
#define CHECK_FIELD_REFUSED(field, value, error)                                                                       \
    do {                                                                                                               \
        cog_shadow_settings changed_ = defaults;                                                                       \
        changed_.field = (value);                                                                                      \
        check_refused(&changed_, "settings->" #field " is " error);                                                    \
    } while (0)

TEST_CHILD(takes_and_refuses_settings) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    const cog_shadow_settings defaults = scene_api->get_shadow_settings();
    // All at the least of their ranges, and then at the most.
    check_taken((cog_shadow_settings){.camera = {.cascades = 1, .cascade_split = 1e-6f}, .sun_edge = {.samples = 1},
                                      .spot_edge = {.samples = 1}, .sun_size = 1, .spot_size = 1, .depth_bits = 16,
                                      .spot_takeover = 1, .spot_near = 1e-6f, .spot_widest_angle = 1e-6f,
                                      .normal_bias = -3, .slope_bias = -2, .constant_bias = -1});
    check_taken((cog_shadow_settings){.camera = {4, 1e9f, .999999f, {1, 2, 9e8f}, 1, 1, 1e9f, 4, true},
                                      .sun_edge = {9, 16}, .spot_edge = {9, 16}, .sun_size = 8192, .spot_size = 8192,
                                      .depth_bits = 32, .most_spots = 64, .spot_takeover = 1e9f, .spot_fade_time = 1e9f,
                                      .spot_near = .999f, .spot_widest_angle = 1.57f, .normal_bias = 50, .slope_bias = 50,
                                      .constant_bias = 0x1p24f, .level_choice = COG_SCENE_LEVEL_SIMPLEST,
                                      .smallest_size = 1e9f});
    // No sun casts, so nothing else of it is looked at, nor the ends past those that are used.
    check_taken((cog_shadow_settings){.camera = {.distance = -1, .cascade_blend = NAN, .suns = 5}, .sun_edge = {3, 1},
                                      .spot_edge = {3, 1}, .sun_size = 1, .spot_size = 1, .depth_bits = 16,
                                      .spot_takeover = 1, .spot_near = .5f, .spot_widest_angle = 1});
    cog_shadow_settings ends = defaults;
    ends.camera.cascades = 2;
    ends.camera.cascade_ends[0] = 30;
    check_taken(ends);
    ends.camera.cascades = 3;
    check_refused(&ends, "settings->camera.cascade_ends[1] is 0, not between 30, where the cascade begins, and the "
                         "distance, 500");
    ends.camera.cascade_ends[1] = 500;
    check_refused(&ends, "settings->camera.cascade_ends[1] is 500, not between 30, where the cascade begins, and the "
                         "distance, 500");
    ends.camera.distance = 0;
    check_taken(ends);
    check_taken(defaults);

    CHECK_FIELD_REFUSED(camera.cascades, 5, "5, not from 0 to 4");
    CHECK_FIELD_REFUSED(camera.cascade_split, 0, "0, not a finite number above 0 and below 1");
    CHECK_FIELD_REFUSED(camera.cascade_split, 1, "1, not a finite number above 0 and below 1");
    CHECK_FIELD_REFUSED(camera.cascade_ends[2], NAN, "nan, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(camera.cascade_blend, 1.5f, "1.5, not a finite number from 0 to 1");
    CHECK_FIELD_REFUSED(camera.distance, -1, "-1, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(camera.distance, INFINITY, "inf, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(camera.distance, NAN, "nan, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(camera.distance_fade, 1.5f, "1.5, not a finite number from 0 to 1");
    CHECK_FIELD_REFUSED(camera.caster_distance, -1, "-1, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(camera.suns, 5, "5, not from 0 to 4");
    CHECK_FIELD_REFUSED(sun_edge.samples, 0, "0, not from 1 to 9");
    CHECK_FIELD_REFUSED(sun_edge.samples, 10, "10, not from 1 to 9");
    CHECK_FIELD_REFUSED(sun_edge.spacing, 17, "17, not a finite number from 0 to 16");
    CHECK_FIELD_REFUSED(sun_size, 0, "0, not from 1 to 8192");
    CHECK_FIELD_REFUSED(sun_size, 8193, "8193, not from 1 to 8192");
    CHECK_FIELD_REFUSED(spot_edge.samples, 0, "0, not from 1 to 9");
    CHECK_FIELD_REFUSED(spot_edge.spacing, 17, "17, not a finite number from 0 to 16");
    CHECK_FIELD_REFUSED(spot_size, 8193, "8193, not from 1 to 8192");
    CHECK_FIELD_REFUSED(most_spots, 65, "65, not from 0 to 64");
    CHECK_FIELD_REFUSED(spot_takeover, .9f, "0.9, not a finite number of 1 or more");
    CHECK_FIELD_REFUSED(spot_fade_time, -1, "-1, not a finite number of 0 or more");
    CHECK_FIELD_REFUSED(spot_near, 0, "0, not a finite number above 0 and below 1");
    CHECK_FIELD_REFUSED(spot_near, 1, "1, not a finite number above 0 and below 1");
    CHECK_FIELD_REFUSED(spot_widest_angle, 0, "0, not a finite number above 0 and below 1.5707963");
    CHECK_FIELD_REFUSED(spot_widest_angle, 1.5707964f, "1.5708, not a finite number above 0 and below 1.5707963");
    CHECK_FIELD_REFUSED(depth_bits, 24, "24, not 16 or 32");
    CHECK_FIELD_REFUSED(normal_bias, INFINITY, "inf, not a finite number");
    CHECK_FIELD_REFUSED(slope_bias, INFINITY, "inf, not a finite number");
    CHECK_FIELD_REFUSED(constant_bias, -3e7f, "-3e+07, not a finite number from -16777216 to 16777216");
    CHECK_FIELD_REFUSED(level_choice, (cog_scene_level_choice)3, "3, not from 0 to 2");
    CHECK_FIELD_REFUSED(smallest_size, -1, "-1, not a finite number of 0 or more");
    check_refused(nullptr, "settings is NULL");
}

TEST(a_games_shadows_are_what_was_last_set_and_a_field_out_of_its_range_has_all_refused) {
    struct test_child child;
    SPAWN(takes_and_refuses_settings, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "shadow_settings_tests.c"));
}

TEST_CHILD(sets_without_shadows) {
    test_register_headless();
    test_get_apis();
    const cog_shadow_settings read = scene_api->get_shadow_settings();
    CHECK(is_same(&read, &(cog_shadow_settings){}));
    check_refused(&(cog_shadow_settings){.sun_edge = {3, 1}, .sun_size = 2048, .depth_bits = 32},
                  "no shadows are registered: call cog_shadows_register in main()");
}

TEST(without_shadows_registered_the_settings_read_as_zeros_and_none_are_taken) {
    struct test_child child;
    SPAWN(sets_without_shadows, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "shadow_settings_tests.c"));
}

// ---- from another thread

// Two settings with no number alike, for which every mix of them is neither.
static const cog_shadow_settings low = {{3, 10, .1f, {1, 2}, .1f, .1f, 1, 1}, {1, 1}, {1, 1}, 1, 1, 16, 1, 1, 1,
                                         .1f, .1f, 1, 1, 1, COG_SCENE_LEVEL_SWITCHING, 1, 1},
                                 high = {{4, 20, .2f, {2, 3, 4}, .2f, .2f, 2, 2, true}, {2, 2}, {2, 2}, 2, 2, 32, 2, 2, 2,
                                         .2f, .2f, 2, 2, 2, COG_SCENE_LEVEL_SIMPLEST, 2, 2};

static uint32_t torn_count; // atomically

// Each even item sets, and each odd one reads.
static bool set_or_read(void *, uint32_t index) {
    for (int i = 0; i < 20000; i++) {
        if (index % 2 == 0) {
            scene_api->set_shadow_settings(i % 2 ? &low : &high);
            continue;
        }
        const cog_shadow_settings read = scene_api->get_shadow_settings();
        if (!is_same(&read, &low) && !is_same(&read, &high)) __atomic_add_fetch(&torn_count, 1, __ATOMIC_RELAXED);
    }
    return true;
}

static void setting_from_a_job(void) {
    scene_api->set_shadow_settings(&low);
    const cog_job job = core_api->job_run(set_or_read, nullptr, 4, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK_EQ_UINT(0, torn_count);
}

BODY(setting_from_a_job)

TEST_CHILD(sets_from_a_job) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    run_offscreen(body_setting_from_a_job);
}

TEST(the_settings_read_are_whole_while_another_thread_sets_them) {
    struct test_child child;
    SPAWN(sets_from_a_job, &child);
    check_child(&child);
}

// ---- in the next frame drawn

static cog_shadow_settings settings;

// Sets settings once the next view is drawn, and then no more.
static bool is_setting_within;

static void set_within_frame(void *, void *) {
    if (is_setting_within) scene_api->set_shadow_settings(&settings);
    is_setting_within = false;
}

// The last frame's pass into a map, and its camera's picture after it: NULL where it drew none.
static const scene_inspected_pass *step_to_map(void) {
    if (!platform_api->test_step() || !step_until_variants_ready() || !platform_api->test_step()) return nullptr;
    const scene_inspected_pass *passes = passes_drawn(4);
    return passes && !strcmp(passes[0].name, "depth") ? passes : nullptr;
}

static float get_width(const scene_inspected_pass *map) {
    return 2 / map->projection.m[0];
}

// 10 m a side, which a picture 200 pixels high shows from 400 m.
static cog_entity add_cube(cog_vec3 position) {
    const cog_transform transform = {position, cog_quat_identity(), {10, 10, 10}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/cube");
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                       (const void *const[]){&transform, &mesh}, 2);
}

// Checks by what the last frame's first map was drawn, and that something was.
static void check_drawn_by(cog_gfx_format depth, float constant_bias, float slope_bias) {
    const scene_inspected_pass *map = passes_drawn(4);
    CHECK(map && map->draw_count);
    const cog_gfx_pipeline_object *pipeline = cog_gfx_pipeline_ready(map->draws[0].pipeline, nullptr);
    CHECK(pipeline);
    CHECK_EQ_INT(depth, pipeline->desc.depth);
    CHECK_EQ_FLOAT(constant_bias, pipeline->desc.depth_bias, 0);
    CHECK_EQ_FLOAT(slope_bias, pipeline->desc.depth_bias_slope, 0);
}

static void changing_maps(void) {
    redraw_every_map();
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    const cog_camera camera = {.fov_y = 1, .far_plane = 400};
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
    const cog_transform down = {{}, cog_quat_from_euler(-1.57079633f, 0, 0), {1, 1, 1}};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&(cog_transform){.rotation = cog_quat_identity(), .scale = {1, 1, 1}},
                                      &(cog_camera){.fov_y = 1, .far_plane = 400, .order = 1}}, 2);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&down, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .cast_shadows = true}}, 2);
    add_cube((cog_vec3){0, 0, -20});
    // What is seen to 100 m rises 55 m at its end, and things are 10 m high.
    const cog_entity near = add_cube((cog_vec3){0, 240, -50}), far = add_cube((cog_vec3){0, 270, -50});
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));
    settings = scene_api->get_shadow_settings();
    settings.camera.distance = 200;
    settings.camera.cascades = 1;
    scene_api->set_shadow_settings(&settings);
    const scene_inspected_pass *map = step_to_map();
    CHECK(map);
    const float width = get_width(map);

    // Within a frame it counts from the next one.
    settings.camera.distance = 100;
    is_setting_within = true;
    CHECK(platform_api->test_step());
    map = passes_drawn(4);
    CHECK(map && !is_setting_within);
    CHECK_EQ_FLOAT(1, get_width(&map[0]) / width, 1e-4f);
    CHECK_EQ_FLOAT(1, get_width(&map[2]) / width, 1e-4f);
    CHECK(platform_api->test_step());
    map = passes_drawn(4);
    CHECK(map);
    CHECK_EQ_FLOAT(.5f, get_width(map) / width, 1e-3f);
    CHECK(find_drawn_mesh(map, near) && find_drawn_mesh(map, far));

    settings.camera.caster_distance = 200;
    settings.sun_size = 256;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    settings.depth_bits = 16; // of a map that is there already
    settings.constant_bias = 3;
    settings.slope_bias = 2;
    settings.normal_bias = 4;
    settings.camera.distance_fade = .5f;
    scene_api->set_shadow_settings(&settings);
    // By the old pipelines in the frame in which the new ones are made.
    CHECK(platform_api->test_step());
    check_drawn_by(COG_GFX_FORMAT_DEPTH32F, 0, 1);
    map = step_to_map();
    CHECK(map);
    check_drawn_by(COG_GFX_FORMAT_DEPTH16, 3, 2);
    CHECK(find_drawn_mesh(map, near) && !find_drawn_mesh(map, far));
    cog_size size;
    uint32_t samples;
    CHECK(gfx_api->texture_ready(map[1].bindings[5].texture, 0, nullptr, &size, &samples));
    CHECK_EQ_INT(256, size.w);
    CHECK_EQ_INT(256, size.h);
    // The buffer ends with, among others, the fade, the bias along the normal and the two edges.
    const cog_bytes data = map[1].bindings[4].data;
    const float *last = (const float *)((const char *)data.ptr + data.size) - 6;
    CHECK_EQ_FLOAT(.5f, last[0], 0);
    CHECK_EQ_FLOAT(4, last[1], 0);

    // Each camera's picture alone.
    settings.camera.distance = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK(platform_api->test_step());
    CHECK(passes_drawn(2));
}

BODY(changing_maps)

TEST_CHILD(changes_maps) {
    test_register_headless();
    cog_shadows_register();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, set_within_frame, nullptr);
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_changing_maps);
}

TEST(the_next_frames_map_is_as_far_as_fine_as_deep_as_biased_and_as_high_toward_the_sun_as_was_set) {
    struct test_child child;
    SPAWN(changes_maps, &child);
    check_child(&child);
}
