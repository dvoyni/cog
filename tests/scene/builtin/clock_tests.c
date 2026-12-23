// The scene clock and the ambient light (api.md, scene; architecture.md, Scene, Render pipelines and Time and
// animation): time scales refused, stale scenes and handle 0, in this process; then, each in a child stepping an
// offscreen cog_test_run, the clock advanced at each update by the real time since the last times the time scale, and
// kept while the scene is not updated, however often it is updated a frame; the frame's GPU work and group 0's upload
// run once however often the scene is drawn, a shader reading the scene time and the ambient light through
// cog:wgsl/scene, and an entity and its children moved during an update drawn where they moved to.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "platform_calls.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- calls refused, stale scenes and handle 0

TEST(a_new_scene_is_at_time_0) {
    cog_scene scene = scene_api->create(ecs_api->world_create());
    CHECK_EQ_FLOAT(0, scene_api->get_time(scene), 0);
    scene_api->destroy(scene);
}

TEST(a_time_scale_that_is_not_a_finite_number_is_refused_and_keeps_the_scale) {
    EXPECT_ERROR("scene_api->set_time_scale: scale is nan, not a finite number");
    EXPECT_ERROR("scene_api->set_time_scale: scale is inf, not a finite number");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->set_time_scale(scene, NAN);
    CHECK_EQ_STR("scene_api->set_time_scale: scale is nan, not a finite number", core_api->get_last_error());
    scene_api->set_time_scale(scene, INFINITY);
    CHECK_EQ_STR("scene_api->set_time_scale: scale is inf, not a finite number", core_api->get_last_error());
    scene_api->destroy(scene);
}

TEST(a_stale_scene_is_logged_by_the_clock_and_ambient_calls_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("scene_api->set_time_scale: scene 0x");
    EXPECT_ERROR("scene_api->get_time: scene 0x");
    EXPECT_ERROR("scene_api->set_ambient_light: scene 0x");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->destroy(scene);
    char expected[96];
    snprintf(expected, sizeof expected, "scene_api->set_time_scale: scene 0x%016llx is stale",
             (unsigned long long)scene.id);
    scene_api->set_time_scale(scene, 2);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK_EQ_FLOAT(0, scene_api->get_time(scene), 0);
    snprintf(expected, sizeof expected, "scene_api->get_time: scene 0x%016llx is stale", (unsigned long long)scene.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    snprintf(expected, sizeof expected, "scene_api->set_ambient_light: scene 0x%016llx is stale",
             (unsigned long long)scene.id);
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    CHECK_EQ_STR(expected, core_api->get_last_error());
    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    scene_api->set_time_scale((cog_scene){}, 2);
    CHECK_EQ_FLOAT(0, scene_api->get_time((cog_scene){}), 0);
    scene_api->set_ambient_light((cog_scene){}, (cog_vec3){1, 1, 1});
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

#include "offscreen.h"

// What the render callback does with the scene: left out, updated and drawn by the forward pipeline, or updated
// twice and drawn by two.
static enum { left_out, forward, twice } rendering = forward;

static void render(void *, cog_gfx_texture target) {
    for (int i = 0; i < (rendering == twice ? 2 : rendering == forward); i++) {
        scene_api->update(scene);
        scene_api->render_forward(scene, target);
    }
    probe_read(target);
}

// A cog_test_run of the offscreen target stepping a quarter of a second, exact in a float and a double, at a time.
static void run_in_quarters(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
                                                  .frame_time = 0.25f},
                                 body, nullptr));
}

// ---- the clock: the real time since the last update times the time scale, kept while the scene is not updated

// Steps once, then checks the scene's time.
#define STEP_TO(time)                                                                                                  \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        CHECK_EQ_FLOAT(time, scene_api->get_time(scene), 0);                                                           \
    } while (0)

static void clocking(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    CHECK_EQ_FLOAT(0, scene_api->get_time(scene), 0);
    STEP_TO(0.25);
    STEP_TO(0.5);
    // A new scale applies from the next frame, from the time reached.
    scene_api->set_time_scale(scene, 2);
    CHECK_EQ_FLOAT(0.5, scene_api->get_time(scene), 0);
    STEP_TO(1);
    STEP_TO(1.5);
    scene_api->set_time_scale(scene, 0);
    STEP_TO(1.5);
    STEP_TO(1.5);
    scene_api->set_time_scale(scene, 0.5f);
    STEP_TO(1.625);
    // Not updated for some steps, the scene keeps its time; its next update counts the real time since its last.
    rendering = left_out;
    STEP_TO(1.625);
    STEP_TO(1.625);
    STEP_TO(1.625);
    rendering = forward;
    STEP_TO(2.125);
}

BODY(clocking)

TEST_CHILD(clocks) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_in_quarters(body_clocking);
}

TEST(each_update_advances_a_scenes_time_by_the_real_time_since_the_last_times_its_scale_and_one_not_updated_keeps_it) {
    struct test_child child;
    SPAWN(clocks, &child);
    check_child(&child);
}

// ---- the clock while the loop is paused and the app suspended

static void update_nothing(void *) {}

static void clocking_across_a_pause_and_a_suspend(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // An update a step, of its length.
    platform_api->set_update_rate(4, 0);
    platform_api->on_update(update_nothing, nullptr);
    STEP_TO(0.25);
    platform_api->loop_pause();
    STEP_TO(0.25);
    STEP_TO(0.25);
    platform_api->loop_step(2);
    STEP_TO(0.5);
    STEP_TO(0.75);
    STEP_TO(0.75);
    platform_api->loop_resume();
    STEP_TO(1);
    // The suspend's own step passes, drawing nothing, and none after it.
    platform_api->test_app_suspend();
    for (int i = 0; i < 3; i++) STEP_TO(1);
    platform_api->test_app_resume();
    STEP_TO(1.5);
}

BODY(clocking_across_a_pause_and_a_suspend)

TEST_CHILD(clocks_across_a_pause_and_a_suspend) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_in_quarters(body_clocking_across_a_pause_and_a_suspend);
}

TEST(a_scenes_time_stands_still_while_the_loop_is_paused_moves_by_a_step_s_updates_and_jumps_at_no_resume) {
    struct test_child child;
    SPAWN(clocks_across_a_pause_and_a_suspend, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- scene reaching platform through the registry

// The clock advanced by the loop's time, and the frame's work done once, by the loop's frames, through the counting
// platform.
static void clocking_through_a_counting_platform(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    int64_t times = TEST_PLATFORM_CALLS(loop_time), frames = TEST_PLATFORM_CALLS(loop_frames);
    STEP_TO(0.25);
    CHECK(TEST_PLATFORM_CALLS(loop_time) > times);
    CHECK(TEST_PLATFORM_CALLS(loop_frames) > frames);
}

BODY(clocking_through_a_counting_platform)

TEST_CHILD(clocks_through_a_counting_platform) {
    test_compose_counting_platform();
    platform_api->on_render(render, nullptr);
    run_in_quarters(body_clocking_through_a_counting_platform);
}

TEST(a_platform_wrapped_after_the_builtins_sees_scenes_clock_and_frame_reads_reach_it) {
    struct test_child child;
    SPAWN(clocks_through_a_counting_platform, &child);
    check_child(&child);
}

// ---- updated and drawn twice a frame: the clock by the real time, the GPU work and the upload once a frame

static void drawing_twice(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    square((cog_entity){}, 0, 0, scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit}));
    CHECK(settle_shader(unlit));
    rendering = twice;
    double time = scene_api->get_time(scene);
    uint64_t prepared = scene_frames_prepared(), uploads = scene_group_0_uploads();
    STEP_TO(time + 0.25);
    CHECK_EQ_UINT(prepared + 1, scene_frames_prepared());
    CHECK_EQ_UINT(uploads + 1, scene_group_0_uploads());
    // Both draws drew the quad.
    PROBE({AT(0, 0), WHITE}, {AT(60, 0), BLUE});
    CHECK_EQ_FLOAT(time + 0.5, scene_api->get_time(scene), 0);
    CHECK_EQ_UINT(prepared + 2, scene_frames_prepared());
    CHECK_EQ_UINT(uploads + 2, scene_group_0_uploads());
}

BODY(drawing_twice)

TEST_CHILD(draws_twice) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_in_quarters(body_drawing_twice);
}

TEST(a_scene_updated_and_drawn_twice_in_a_frame_advances_its_clock_by_the_frame_time_and_uploads_group_0_once) {
    struct test_child child;
    SPAWN(draws_twice, &child);
    check_child(&child);
}

// ---- updated by the game in each update and by the render: the clock advanced by the real time alone

static uint32_t scene_updates;

static void update_scene(void *) {
    scene_api->update(scene);
    scene_updates++;
}

static void updating(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    platform_api->on_update(update_scene, nullptr);
    double time = scene_api->get_time(scene);
    uint64_t prepared = scene_frames_prepared();
    STEP_TO(time + 0.25);
    STEP_TO(time + 0.5);
    // Each step ran several updates at the default rate, each updating the scene, then the render, updating it again
    // and doing the GPU work once.
    CHECK(scene_updates > 2);
    CHECK_EQ_UINT(prepared + 2, scene_frames_prepared());
    platform_api->on_update(nullptr, nullptr);
    STEP_TO(time + 0.75);
}

BODY(updating)

TEST_CHILD(updates_once) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render, nullptr);
    run_in_quarters(body_updating);
}

TEST(a_scene_updated_in_each_of_a_frames_updates_and_by_the_render_advances_its_clock_by_the_frame_time) {
    struct test_child child;
    SPAWN(updates_once, &child);
    check_child(&child);
}

// ---- the scene time and the ambient light, read by a shader through cog:wgsl/scene

// Draws the ambient light where its entity's instance component's x is 1, and the scene time as grey elsewhere.
static const char scene_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    if instances[cog_slot(in.i)].x == 1.0 { return vec4f(scene.ambient_light, 1.0); }\n"
    "    return vec4f(vec3f(scene.time), 1.0);\n"
    "}\n";

// The time, linear, as the target stores grey, within one step of rounding.
#define GREY(time) {srgb_byte(time), srgb_byte(time), srgb_byte(time), 255}, 1

static void reading_the_scene(void) {
    // Two cameras, each a pass: the first draws layer 1 over blue, the second layer 2 over it.
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                (const void *const[]){&(cog_transform){.rotation.w = 1, .scale = {1, 1, 1}},
                                      &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .layers = 2, .order = 1,
                                                    .keep_color = true}},
                2);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), scene_wgsl, nullptr, 0);
    cog_material material = scene_api->material_create(core_api->new_resource_id(),
                                                &(cog_material_desc){.shader = shader,
                                                                     .instance_component = sized_component(16)});
    // The time in each pass, and the ambient light in the first.
    square((cog_entity){}, -150, 0, material);
    put(scene_world, square((cog_entity){}, 150, 0, material), scene_api->visibility_component(),
        &(cog_visibility){.visible = true, .layers = 2});
    const float ambient_mode[] = {1, 0, 0, 0};
    put(scene_world, square((cog_entity){}, 0, 0, material), sized_component(16), ambient_mode);
    // Held at 0 while the shader settles.
    scene_api->set_time_scale(scene, 0);
    CHECK(settle_shader(shader));
    CHECK_EQ_FLOAT(0, scene_api->get_time(scene), 0);
    scene_api->set_time_scale(scene, 1);
    // Both passes read the frame's one time; the ambient light is black by default.
    PROBE({AT(-150, 0), GREY(0.25)}, {AT(150, 0), GREY(0.25)}, {AT(0, 0), BLACK}, {AT(-250, 0), BLUE});
    scene_api->set_ambient_light(scene, (cog_vec3){0.25f, 0.5f, 1});
    PROBE({AT(-150, 0), GREY(0.5)}, {AT(150, 0), GREY(0.5)}, {AT(0, 0), {255, srgb_byte(0.5), srgb_byte(0.25), 255}, 1});
}

BODY(reading_the_scene)

TEST_CHILD(reads_the_scene) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body_reading_the_scene);
}

TEST(a_shader_reads_the_frames_scene_time_in_both_passes_and_the_ambient_light_black_by_default) {
    struct test_child child;
    SPAWN(reads_the_scene, &child);
    check_child(&child);
}

// ---- an entity and its children moved during an update, drawn where they moved to by the next render

// The entity the update moves, and where to, once asked.
static cog_entity moved;
static bool move_asked;

static void update(void *) {
    if (!move_asked) return;
    move_to(scene_world, moved, (cog_vec3){150, 0, 0});
    move_asked = false;
}

static void moving(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = unlit});
    // 40 pixels across, a child 80 pixels to its right and a grandchild 80 pixels to its left, in the parent's units.
    moved = square((cog_entity){}, -150, 0, material);
    transform_of(scene_world, moved)->scale = (cog_vec3){40, 40, 1};
    cog_entity child = square(moved, 2, 0, material);
    transform_of(scene_world, child)->scale = (cog_vec3){1, 1, 1};
    transform_of(scene_world, square(child, -4, 0, material))->scale = (cog_vec3){1, 1, 1};
    CHECK(settle_shader(unlit));
    PROBE({AT(-150, 0), WHITE}, {AT(-70, 0), WHITE}, {AT(-230, 0), WHITE}, {AT(-110, 0), BLUE}, {AT(150, 0), BLUE});
    move_asked = true;
    PROBE({AT(150, 0), WHITE}, {AT(230, 0), WHITE}, {AT(70, 0), WHITE}, {AT(-150, 0), BLUE}, {AT(-70, 0), BLUE},
          {AT(-230, 0), BLUE});
    CHECK(!move_asked);
}

BODY(moving)

TEST_CHILD(moves) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_moving);
}

TEST(an_entity_and_its_children_moved_during_an_update_draw_at_their_new_world_transforms_in_the_next_render) {
    struct test_child child;
    SPAWN(moves, &child);
    check_child(&child);
}
