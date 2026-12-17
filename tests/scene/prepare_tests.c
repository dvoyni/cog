// cog_scene_prepare, the scene clock and the ambient light (api.md, scene; architecture.md, Scene, Render pipelines
// and Time and animation): calls outside the render callback, stale scenes and handle 0, in this process; then, each
// in a child stepping an offscreen cog_test_run, the clock advanced by each step's frame time times the time scale and
// kept while the scene is left out, the per-frame work and group 0's upload run once however often the scene is
// prepared or drawn, a shader reading the scene time and the ambient light through cog:wgsl/scene, and a node and its
// children moved during an update drawn where they moved to.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- calls refused, stale scenes and handle 0

TEST(a_new_scene_is_at_time_0) {
    cog_scene scene = cog_scene_create(cog_world_create());
    CHECK_EQ_FLOAT(0, cog_scene_get_time(scene), 0);
    cog_scene_destroy(scene);
}

TEST(preparing_a_scene_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("cog_scene_prepare: valid only inside the render callback");
    cog_scene scene = cog_scene_create(cog_world_create());
    uint64_t prepared = cog_scene_frames_prepared();
    cog_scene_prepare(scene);
    CHECK_EQ_STR("cog_scene_prepare: valid only inside the render callback", cog_get_last_error());
    CHECK_EQ_UINT(prepared, cog_scene_frames_prepared());
    CHECK_EQ_FLOAT(0, cog_scene_get_time(scene), 0);
    cog_scene_destroy(scene);
}

TEST(a_time_scale_that_is_not_a_finite_number_is_refused_and_keeps_the_scale) {
    EXPECT_ERROR("cog_scene_set_time_scale: scale is nan, not a finite number");
    EXPECT_ERROR("cog_scene_set_time_scale: scale is inf, not a finite number");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_scene_set_time_scale(scene, NAN);
    CHECK_EQ_STR("cog_scene_set_time_scale: scale is nan, not a finite number", cog_get_last_error());
    cog_scene_set_time_scale(scene, INFINITY);
    CHECK_EQ_STR("cog_scene_set_time_scale: scale is inf, not a finite number", cog_get_last_error());
    cog_scene_destroy(scene);
}

TEST(a_stale_scene_is_logged_by_the_clock_and_ambient_calls_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_scene_set_time_scale: scene 0x");
    EXPECT_ERROR("cog_scene_get_time: scene 0x");
    EXPECT_ERROR("cog_scene_set_ambient_light: scene 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_scene_destroy(scene);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_scene_set_time_scale: scene 0x%016llx is stale",
             (unsigned long long)scene.id);
    cog_scene_set_time_scale(scene, 2);
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK_EQ_FLOAT(0, cog_scene_get_time(scene), 0);
    snprintf(expected, sizeof expected, "cog_scene_get_time: scene 0x%016llx is stale", (unsigned long long)scene.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    snprintf(expected, sizeof expected, "cog_scene_set_ambient_light: scene 0x%016llx is stale",
             (unsigned long long)scene.id);
    cog_scene_set_ambient_light(scene, (cog_vec3){1, 1, 1});
    CHECK_EQ_STR(expected, cog_get_last_error());
    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_scene_set_time_scale((cog_scene){}, 2);
    CHECK_EQ_FLOAT(0, cog_scene_get_time((cog_scene){}), 0);
    cog_scene_set_ambient_light((cog_scene){}, (cog_vec3){1, 1, 1});
    cog_scene_prepare((cog_scene){});
    CHECK_EQ_STR(expected, cog_get_last_error());
}

#include "offscreen.h"

// What the render callback does with the scene: left out, prepared by the forward pipeline, or also prepared first
// and drawn by a second pipeline.
static enum { left_out, forward, twice } rendering = forward;

static void render(void *, cog_gfx_texture target) {
    if (rendering == twice) cog_scene_prepare(scene);
    if (rendering != left_out) cog_scene_render_forward(scene, target);
    if (rendering == twice) {
        cog_scene_prepare(scene);
        cog_scene_render_forward(scene, target);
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

// ---- the clock: each step's frame time times the time scale, kept while the scene is left out

// Steps once, then checks the scene's time.
#define STEP_TO(time)                                                                                                  \
    do {                                                                                                               \
        CHECK(cog_test_step());                                                                                        \
        CHECK_EQ_FLOAT(time, cog_scene_get_time(scene), 0);                                                            \
    } while (0)

static void clocking(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    CHECK_EQ_FLOAT(0, cog_scene_get_time(scene), 0);
    STEP_TO(0.25);
    STEP_TO(0.5);
    // A new scale applies from the next frame, from the time reached.
    cog_scene_set_time_scale(scene, 2);
    CHECK_EQ_FLOAT(0.5, cog_scene_get_time(scene), 0);
    STEP_TO(1);
    STEP_TO(1.5);
    cog_scene_set_time_scale(scene, 0);
    STEP_TO(1.5);
    STEP_TO(1.5);
    cog_scene_set_time_scale(scene, 0.5f);
    STEP_TO(1.625);
    // Left out of the render for some steps, the scene keeps its time, and resumes from it by one step's.
    rendering = left_out;
    STEP_TO(1.625);
    STEP_TO(1.625);
    STEP_TO(1.625);
    rendering = forward;
    STEP_TO(1.75);
}

BODY(clocking)

TEST_CHILD(clocks) {
    cog_on_render(render, nullptr);
    run_in_quarters(body_clocking);
}

TEST(each_step_rendering_a_scene_advances_its_time_by_the_frame_time_times_its_scale_and_a_scene_left_out_keeps_it) {
    struct test_child child;
    SPAWN(clocks, &child);
    check_child(&child);
}

// ---- prepared, then drawn by two pipelines: the clock, the per-frame work and the upload once a frame

static void preparing_once(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader unlit = cog_gfx_shader_get("cog:shaders/unlit");
    square((cog_legacy_node){}, 0, 0, cog_material_create(cog_new_resource_id(), &(cog_material_desc){.shader = unlit}));
    CHECK(settle_shader(unlit));
    rendering = twice;
    double time = cog_scene_get_time(scene);
    uint64_t prepared = cog_scene_frames_prepared(), uploads = cog_scene_group_0_uploads();
    STEP_TO(time + 0.25);
    CHECK_EQ_UINT(prepared + 1, cog_scene_frames_prepared());
    CHECK_EQ_UINT(uploads + 1, cog_scene_group_0_uploads());
    // Both pipelines drew the quad.
    PROBE({AT(0, 0), WHITE}, {AT(60, 0), BLUE});
    CHECK_EQ_FLOAT(time + 0.5, cog_scene_get_time(scene), 0);
    CHECK_EQ_UINT(prepared + 2, cog_scene_frames_prepared());
    CHECK_EQ_UINT(uploads + 2, cog_scene_group_0_uploads());
}

BODY(preparing_once)

TEST_CHILD(prepares_once) {
    cog_on_render(render, nullptr);
    run_in_quarters(body_preparing_once);
}

TEST(a_scene_prepared_twice_and_drawn_by_two_pipelines_in_a_frame_advances_its_clock_and_uploads_group_0_once) {
    struct test_child child;
    SPAWN(prepares_once, &child);
    check_child(&child);
}

// ---- updated by the game in each update: the clock advanced once a frame, the prepare running no update of its
// own

static uint32_t scene_updates;

static void update_scene(void *) {
    cog_scene_update(scene);
    scene_updates++;
}

static void updating(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_on_update(update_scene, nullptr);
    double time = cog_scene_get_time(scene);
    uint64_t prepared = cog_scene_frames_prepared();
    STEP_TO(time + 0.25);
    STEP_TO(time + 0.5);
    // Each step ran several updates at the default rate, each updating the scene, and one prepare.
    CHECK(scene_updates > 2);
    CHECK_EQ_UINT(prepared + 2, cog_scene_frames_prepared());
    cog_on_update(nullptr, nullptr);
    // With the updates stopped, the prepare updates the scene itself.
    STEP_TO(time + 0.75);
}

BODY(updating)

TEST_CHILD(updates_once) {
    cog_on_render(render, nullptr);
    run_in_quarters(body_updating);
}

TEST(a_scene_updated_in_each_of_a_frames_updates_advances_its_clock_once_a_frame_and_a_prepare_updates_one_left_alone) {
    struct test_child child;
    SPAWN(updates_once, &child);
    check_child(&child);
}

// ---- a stale scene prepared in the render callback is logged

static cog_scene stale;

static void render_stale(void *, cog_gfx_texture) {
    cog_scene_prepare(stale);
}

static int preparing_stale(void *) {
    stale = cog_scene_create(cog_world_create());
    cog_scene_destroy(stale);
    return cog_test_step() ? 0 : 1;
}

TEST_CHILD(prepares_stale) {
    cog_on_render(render_stale, nullptr);
    run_offscreen(preparing_stale);
}

TEST(a_stale_scene_prepared_in_the_render_callback_is_logged) {
    struct test_child child;
    SPAWN(prepares_stale, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "cog_scene_prepare: scene 0x") && strstr(child.output, " is stale"));
}

// ---- the scene time and the ambient light, read by a shader through cog:wgsl/scene

// Draws the ambient light where its node's instance data's x is 1, and the scene time as grey elsewhere.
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
    cog_legacy_node second = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(second, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .layers = 2, .order = 1,
                                              .keep_color = true});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), scene_wgsl, nullptr, 0);
    cog_material material = cog_material_create(cog_new_resource_id(),
                                                &(cog_material_desc){.shader = shader,
                                                                     .instance_component = cog_scene_legacy_instance_component(16)});
    // The time in each pass, and the ambient light in the first.
    square((cog_legacy_node){}, -150, 0, material);
    cog_legacy_node_set_layers(square((cog_legacy_node){}, 150, 0, material), 2);
    const float ambient_mode[] = {1, 0, 0, 0};
    cog_legacy_node_set_material_instance_data(square((cog_legacy_node){}, 0, 0, material), 0, COG_BYTES(ambient_mode));
    // Held at 0 while the shader settles.
    cog_scene_set_time_scale(scene, 0);
    CHECK(settle_shader(shader));
    CHECK_EQ_FLOAT(0, cog_scene_get_time(scene), 0);
    cog_scene_set_time_scale(scene, 1);
    // Both passes read the frame's one time; the ambient light is black by default.
    PROBE({AT(-150, 0), GREY(0.25)}, {AT(150, 0), GREY(0.25)}, {AT(0, 0), BLACK}, {AT(-250, 0), BLUE});
    cog_scene_set_ambient_light(scene, (cog_vec3){0.25f, 0.5f, 1});
    PROBE({AT(-150, 0), GREY(0.5)}, {AT(150, 0), GREY(0.5)}, {AT(0, 0), {255, srgb_byte(0.5), srgb_byte(0.25), 255}, 1});
}

BODY(reading_the_scene)

TEST_CHILD(reads_the_scene) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_reading_the_scene);
}

TEST(a_shader_reads_the_frames_scene_time_in_both_passes_and_the_ambient_light_black_by_default) {
    struct test_child child;
    SPAWN(reads_the_scene, &child);
    check_child(&child);
}

// ---- a node and its children moved during an update, drawn where they moved to by the next render

// The node the update moves, and where to, once asked.
static cog_legacy_node moved;
static bool move_asked;

static void update(void *) {
    if (!move_asked) return;
    cog_legacy_node_set_position(moved, (cog_vec3){150, 0, 0});
    move_asked = false;
}

static void moving(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader unlit = cog_gfx_shader_get("cog:shaders/unlit");
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){.shader = unlit});
    // 40 pixels across, a child 80 pixels to its right and a grandchild 80 pixels to its left, in the parent's units.
    moved = square((cog_legacy_node){}, -150, 0, material);
    cog_legacy_node_set_scale(moved, (cog_vec3){40, 40, 1});
    cog_legacy_node child = square(moved, 2, 0, material);
    cog_legacy_node_set_scale(child, (cog_vec3){1, 1, 1});
    cog_legacy_node grandchild = square(child, -4, 0, material);
    cog_legacy_node_set_scale(grandchild, (cog_vec3){1, 1, 1});
    CHECK(settle_shader(unlit));
    PROBE({AT(-150, 0), WHITE}, {AT(-70, 0), WHITE}, {AT(-230, 0), WHITE}, {AT(-110, 0), BLUE}, {AT(150, 0), BLUE});
    move_asked = true;
    PROBE({AT(150, 0), WHITE}, {AT(230, 0), WHITE}, {AT(70, 0), WHITE}, {AT(-150, 0), BLUE}, {AT(-70, 0), BLUE},
          {AT(-230, 0), BLUE});
    CHECK(!move_asked);
}

BODY(moving)

TEST_CHILD(moves) {
    cog_on_update(update, nullptr);
    cog_on_render(render_scene, nullptr);
    run_offscreen(body_moving);
}

TEST(a_node_and_its_children_moved_during_an_update_draw_at_their_new_world_transforms_in_the_next_render) {
    struct test_child child;
    SPAWN(moves, &child);
    check_child(&child);
}
