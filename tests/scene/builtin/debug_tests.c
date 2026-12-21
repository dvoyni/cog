// Debug shapes (api.md, scene; architecture.md, Scene, Debug drawing): scene_api->draw_debug refused outside the render
// callback, scene 0 ignored, stale scenes logged, from a job too, and seconds and radii out of range refused, in this
// process; then, each in a child stepping an offscreen cog_test_run, a line, a box and a sphere drawn in their colours
// over the entities, the renders between updates showing the same shapes and several updates the last one's, seconds
// keeping a shape, hidden parts drawn faint, shapes from job items and another thread, the debug layers, and a game's
// own pipeline drawing them through scene_api->draw_debug, with nothing among the inspected draws.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <pthread.h>
#include <string.h>

static const cog_color white = {255, 255, 255, 255};

TEST(drawing_debug_shapes_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->draw_debug: valid only inside the render callback");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->debug_line(scene, (cog_vec3){0, 0, 0}, (cog_vec3){1, 0, 0}, white, 0);
    uint64_t draws = scene_debug_draws();
    scene_api->draw_debug(scene, &(cog_scene_pass){.name = "color"});
    CHECK_EQ_STR("scene_api->draw_debug: valid only inside the render callback", core_api->get_last_error());
    CHECK_EQ_UINT(draws, scene_debug_draws());
    scene_api->destroy(scene);
}

TEST(debug_calls_on_scene_0_log_nothing_and_keep_the_last_error) {
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    scene_api->debug_line((cog_scene){}, (cog_vec3){0, 0, 0}, (cog_vec3){1, 0, 0}, white, 0);
    scene_api->debug_box((cog_scene){}, (cog_box){{0, 0, 0}, {1, 1, 1}}, cog_mat4_identity(), white, 0);
    scene_api->debug_sphere((cog_scene){}, (cog_vec3){0, 0, 0}, 1, white, 0);
    scene_api->set_debug_layers((cog_scene){}, 2);
    scene_api->draw_debug((cog_scene){}, &(cog_scene_pass){.name = "color"});
    CHECK_EQ_STR(before, core_api->get_last_error());
}

static cog_scene stale;

// Adds each shape to the stale scene, from a job.
static bool add_to_stale(void *, uint32_t) {
    scene_api->debug_line(stale, (cog_vec3){0, 0, 0}, (cog_vec3){1, 0, 0}, white, 0);
    scene_api->debug_box(stale, (cog_box){{0, 0, 0}, {1, 1, 1}}, cog_mat4_identity(), white, 0);
    scene_api->debug_sphere(stale, (cog_vec3){0, 0, 0}, 1, white, 0);
    return true;
}

TEST(debug_shapes_on_a_stale_scene_are_logged_from_the_main_thread_and_from_jobs) {
    EXPECT_ERROR("scene_api->debug_line: scene 0x");
    EXPECT_ERROR("scene_api->debug_box: scene 0x");
    EXPECT_ERROR("scene_api->debug_sphere: scene 0x");
    EXPECT_ERROR("scene_api->set_debug_layers: scene 0x");
    stale = scene_api->create(ecs_api->world_create());
    scene_api->destroy(stale);
    scene_api->set_debug_layers(stale, 2);
    CHECK(strstr(core_api->get_last_error(), " is stale"));
    add_to_stale(nullptr, 0);
    CHECK(strstr(core_api->get_last_error(), "scene_api->debug_sphere: scene 0x"));
    // From a background item and a high-priority one, whose thread's last error is its own.
    for (int priority = 0; priority < 2; priority++) {
        cog_job job = core_api->job_run(add_to_stale, nullptr, 1, priority ? COG_JOB_BACKGROUND : COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
    }
}

TEST(debug_shapes_with_seconds_or_a_radius_not_a_finite_number_at_least_0_are_refused) {
    EXPECT_ERROR("scene_api->debug_line: seconds is -1, not a finite number at least 0");
    EXPECT_ERROR("scene_api->debug_sphere: radius is nan, not a finite number at least 0");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    scene_api->debug_line(scene, (cog_vec3){0, 0, 0}, (cog_vec3){1, 0, 0}, white, -1);
    scene_api->debug_sphere(scene, (cog_vec3){0, 0, 0}, __builtin_nanf(""), white, 0);
    CHECK_EQ_STR("scene_api->debug_sphere: radius is nan, not a finite number at least 0", core_api->get_last_error());
    scene_api->destroy(scene);
}

#include "offscreen.h"

// ---- what the children share: a scene of an orthographic camera over black, one unit a pixel, and quads or a cube in
// a colour of their own

static cog_gfx_shader colored_shader;
static cog_material colored_material;

// The shader including cog:wgsl/scene is created after scene's first call, the quad's get, which embeds it.
static void make_colored(void) {
    scene_api->mesh_get("cog:meshes/quad");
    colored_shader = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    colored_material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = colored_shader,
                                                                        .instance_component = sized_component(16)});
}

static void set_camera_layers(uint32_t layers) {
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .layers = layers, .clear_color = {0, 0, 0, 255}});
}

// The scene, its camera seeing layers.
static void make_debug_scene(uint32_t layers) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    set_camera_layers(layers);
}

// An entity of the scene drawing mesh in color, a colour of whole channels, scaled by size, at position.
static cog_entity colored(const char *mesh, cog_vec3 position, cog_vec3 size, cog_color color) {
    const cog_transform transform = {position, cog_quat_identity(), size};
    const cog_mesh drawn = scene_api->mesh_get(mesh);
    const float linear[4] = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 1};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), sized_component(16)},
                       (const void *const[]){&transform, &drawn, &colored_material, linear}, 4);
}

// Steps until the colored shader and "cog:shaders/debug" are ready, so the next render draws through both.
static bool settle_debug(void) {
    return settle_shader(colored_shader) && settle_shader(gfx_api->shader_get("cog:shaders/debug"));
}

static const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255}, blue = {0, 0, 255, 255},
                       magenta = {255, 0, 255, 255}, yellow = {255, 255, 0, 255};

// A horizontal line through the target's row AT(_, y), from x -300 to 300, in front of every entity: pixel centres sit
// half a unit off whole ones.
static void row_line(float y, cog_color color, float seconds) {
    scene_api->debug_line(scene, (cog_vec3){-300, y - 0.5f, 0}, (cog_vec3){300, y - 0.5f, 0}, color, seconds);
}

// The updates run so far, and what the next ones add: the update callbacks are the children's own.
static uint32_t updates_seen;

// ---- a line, a box with its transform and a sphere, in their colours, over the entities

static void add_shapes(void *) {
    updates_seen++;
    // Over the red quad and the black clear.
    row_line(61, green, 0);
    // 100 by 60, its edges on columns AT(150, _) and AT(250, _).
    scene_api->debug_box(scene, (cog_box){{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}},
                        cog_mat4_trs((cog_vec3){200.5f, 0.5f, 0}, cog_quat_identity(), (cog_vec3){100, 60, 2}), magenta,
                        0);
    // Seen down -Z, its circle in the XZ plane is a line on row AT(_, 1), and its circle in the YZ plane one on column
    // AT(-201, _).
    scene_api->debug_sphere(scene, (cog_vec3){-200.5f, 0.5f, 0}, 40, yellow, 0);
}

static void drawing_shapes(void) {
    make_debug_scene(0);
    colored("cog:meshes/quad", (cog_vec3){0, 0, -10}, (cog_vec3){200, 160, 1}, red);
    CHECK(settle_debug());
    PROBE({AT(0, 61), GREEN}, {AT(-280, 61), GREEN}, {AT(0, 0), RED}, {AT(150, 0), MAGENTA}, {AT(250, 10), MAGENTA},
          {AT(200, 31), MAGENTA}, {AT(200, 0), BLACK}, {AT(-220, 1), YELLOW}, {AT(-201, 20), YELLOW},
          {AT(-120, 20), BLACK});
}

BODY(drawing_shapes)

TEST_CHILD(draws_shapes) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_update(add_shapes, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_shapes);
}

TEST(a_line_a_box_with_its_transform_and_a_sphere_added_in_an_update_draw_in_their_colours_over_the_entities) {
    struct test_child child;
    SPAWN(draws_shapes, &child);
    check_child(&child);
}

// ---- the renders between two updates show the same shapes, the next update clears them, and seconds keep one

// What the next update adds: a green line on row AT(_, 20), and a blue one on row AT(_, -20) for seconds, once each.
static bool add_green;
static float blue_seconds = -1;

static void add_once(void *) {
    updates_seen++;
    if (add_green) row_line(20, green, 0);
    if (blue_seconds >= 0) row_line(-20, blue, blue_seconds);
    add_green = false;
    blue_seconds = -1;
}

// Steps until a step runs an update, so the steps from then on run one every other step, from the second.
static bool align_to_updates(void) {
    uint32_t before = updates_seen;
    while (updates_seen == before)
        if (!platform_api->test_step()) return false;
    return true;
}

#define GREEN_SHOWN {AT(0, 20), GREEN}
#define GREEN_GONE {AT(0, 20), BLACK}
#define BLUE_SHOWN {AT(0, -20), BLUE}
#define BLUE_GONE {AT(0, -20), BLACK}

static void keeping_between_updates(void) {
    make_debug_scene(0);
    CHECK(settle_debug());
    // A line drawn first makes the pipeline the shapes draw with, which the web's device answers some frames later.
    add_green = true;
    CHECK(align_to_updates());
    CHECK(settle_answers());
    CHECK(align_to_updates());
    CHECK(platform_api->test_step());
    uint32_t first = updates_seen;
    // At 30 updates on 60 steps a second, an update runs every other step: both renders after it show its shapes, and
    // the next clears them. A shape given 0.1 seconds stays through the next two updates, until the third.
    add_green = true;
    blue_seconds = 0.1f;
    PROBE(GREEN_SHOWN, BLUE_SHOWN);
    CHECK_EQ_UINT(first + 1, updates_seen);
    PROBE(GREEN_SHOWN, BLUE_SHOWN);
    CHECK_EQ_UINT(first + 1, updates_seen);
    PROBE(GREEN_GONE, BLUE_SHOWN);
    CHECK_EQ_UINT(first + 2, updates_seen);
    PROBE(GREEN_GONE, BLUE_SHOWN);
    PROBE(GREEN_GONE, BLUE_SHOWN);
    CHECK_EQ_UINT(first + 3, updates_seen);
    PROBE(GREEN_GONE, BLUE_SHOWN);
    PROBE(GREEN_GONE, BLUE_GONE);
    CHECK_EQ_UINT(first + 4, updates_seen);
}

BODY(keeping_between_updates)

TEST_CHILD(keeps_between_updates) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_update_rate(30, 0);
    make_colored();
    platform_api->on_update(add_once, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_keeping_between_updates);
}

TEST(at_30_updates_on_60_steps_both_renders_of_an_update_show_its_shapes_the_next_clears_them_and_seconds_keep_one) {
    struct test_child child;
    SPAWN(keeps_between_updates, &child);
    check_child(&child);
}

// ---- several updates before a render: only the last one's shapes

// Even updates add a green line on row AT(_, 20), odd ones a blue line on row AT(_, -20).
static void add_by_parity(void *) {
    updates_seen++;
    if (updates_seen % 2)
        row_line(-20, blue, 0);
    else
        row_line(20, green, 0);
}

static void showing_the_last_update(void) {
    make_debug_scene(0);
    CHECK(settle_debug());
    for (int i = 0; i < 2; i++) {
        uint32_t before = updates_seen;
        bool even = updates_seen % 2 == 0;
        // Two updates per step at 120 a second, the second of the pair adding the line of the other parity.
        if (even) {
            PROBE(BLUE_GONE, GREEN_SHOWN);
        } else {
            PROBE(BLUE_SHOWN, GREEN_GONE);
        }
        CHECK_EQ_UINT(before + 2, updates_seen);
    }
}

BODY(showing_the_last_update)

TEST_CHILD(shows_the_last_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_update_rate(120, 0);
    make_colored();
    platform_api->on_update(add_by_parity, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_showing_the_last_update);
}

TEST(at_120_updates_on_60_steps_a_render_shows_only_the_last_updates_shapes) {
    struct test_child child;
    SPAWN(shows_the_last_update, &child);
    check_child(&child);
}

// ---- a line passing behind an opaque cube: faint where hidden, still drawn

static void add_line_behind(void *) {
    // Behind the cube, whose faces span z -55 to -45.
    scene_api->debug_line(scene, (cog_vec3){-300, 0.5f, -80}, (cog_vec3){300, 0.5f, -80}, white, 0);
}

static void drawing_hidden_parts(void) {
    make_debug_scene(0);
    colored("cog:meshes/cube", (cog_vec3){0, 0, -50}, (cog_vec3){100, 100, 10}, (cog_color){0, 0, 0, 255});
    CHECK(settle_debug());
    // A share of 0.3 of white over the black cube, in front of black where it is not hidden.
    uint8_t faint = srgb_byte(0.3);
    PROBE({AT(0, 1), {faint, faint, faint, 255}, 2}, {AT(150, 1), WHITE}, {AT(0, 10), BLACK});
}

BODY(drawing_hidden_parts)

TEST_CHILD(draws_hidden_parts) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_update(add_line_behind, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_hidden_parts);
}

TEST(a_line_passing_behind_an_opaque_cube_is_drawn_fainter_where_hidden_than_where_in_front) {
    struct test_child child;
    SPAWN(draws_hidden_parts, &child);
    check_child(&child);
}

// ---- shapes from high-priority job items and from another thread during the update

// Item i adds a line on row AT(_, 20 + 20 * i).
static bool add_from_item(void *, uint32_t index) {
    row_line(20 + 20 * (float)index, green, 0);
    return true;
}

// Single-thread mode has no thread beside the main one, and its mutex does nothing (architecture.md, Jobs), so only
// job items add lines there.
#ifndef COG_SINGLE_THREAD
static void *add_from_thread(void *) {
    row_line(-20, blue, 0);
    return nullptr;
}
#endif

static void add_from_elsewhere(void *) {
    cog_job job = core_api->job_run(add_from_item, nullptr, 2, COG_JOB_HIGH);
#ifndef COG_SINGLE_THREAD
    pthread_t thread;
    pthread_create(&thread, nullptr, add_from_thread, nullptr);
#endif
    core_api->job_wait(job);
    core_api->job_release(job);
#ifndef COG_SINGLE_THREAD
    pthread_join(thread, nullptr);
#endif
}

static void drawing_from_elsewhere(void) {
    make_debug_scene(0);
    CHECK(settle_debug());
#ifdef COG_SINGLE_THREAD
    PROBE({AT(0, 20), GREEN}, {AT(0, 40), GREEN});
#else
    PROBE({AT(0, 20), GREEN}, {AT(0, 40), GREEN}, {AT(0, -20), BLUE});
#endif
}

BODY(drawing_from_elsewhere)

TEST_CHILD(draws_from_elsewhere) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_update(add_from_elsewhere, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_from_elsewhere);
}

TEST(shapes_added_from_high_priority_job_items_and_another_thread_during_the_update_all_draw) {
    struct test_child child;
    SPAWN(draws_from_elsewhere, &child);
    check_child(&child);
}

// ---- the debug layers: all by default; a camera sharing no bit with them draws none

static void add_green_line(void *) {
    row_line(20, green, 0);
}

static void keeping_to_layers(void) {
    make_debug_scene(4);
    CHECK(settle_debug());
    PROBE(GREEN_SHOWN);
    scene_api->set_debug_layers(scene, 2);
    uint64_t draws = scene_debug_draws();
    PROBE(GREEN_GONE);
    CHECK_EQ_UINT(draws, scene_debug_draws());
    set_camera_layers(2 | 4);
    PROBE(GREEN_SHOWN);
    // A camera of layers 0 sees layer 1.
    scene_api->set_debug_layers(scene, 1);
    set_camera_layers(0);
    PROBE(GREEN_SHOWN);
}

BODY(keeping_to_layers)

TEST_CHILD(keeps_to_layers) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_update(add_green_line, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_keeping_to_layers);
}

TEST(a_camera_whose_layers_share_no_bit_with_the_debug_layers_draws_no_shapes_and_by_default_every_camera_does) {
    struct test_child child;
    SPAWN(keeps_to_layers, &child);
    check_child(&child);
}

// ---- a game's own pipeline: scene_api->draw_debug after its color pass, the shapes among no inspected draws

static cog_gfx_texture own_depth;
static bool with_shapes;

static void add_when_asked(void *) {
    if (!with_shapes) return;
    row_line(20, green, 0);
    // Outside the camera's view, where an entity would be culled.
    scene_api->debug_sphere(scene, (cog_vec3){5000, 0, 0}, 10, green, 0);
}

static void render_own_with_debug(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {
        .name = "color",
        .camera = scene_camera,
        .targets.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
        .targets.depth = {.texture = own_depth, .clear = {1}},
    };
    scene_api->draw(scene, &pass);
    scene_api->draw_debug(scene, &pass);
    probe_read(target);
}

static void drawing_own_pipeline(void) {
    make_debug_scene(0);
    colored("cog:meshes/quad", (cog_vec3){0, 0, -10}, (cog_vec3){200, 100, 1}, red);
    own_depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {target_width, target_height},
                                                                .render_target = true});
    scene_inspect(true);
    CHECK(settle_debug());
    // Without shapes, no draw.
    uint64_t draws = scene_debug_draws();
    PROBE({AT(0, 20), RED}, {AT(-200, 20), BLACK});
    CHECK_EQ_UINT(draws, scene_debug_draws());
    with_shapes = true;
    PROBE({AT(0, 20), GREEN}, {AT(-200, 20), GREEN}, {AT(0, 0), RED});
    CHECK(scene_debug_draws() > draws);
    // The quad's one draw, nothing culled.
    const scene_inspected_pass *p = passes_drawn(1);
    if (!p) return;
    CHECK_EQ_UINT(1, p[0].draw_count);
    CHECK_EQ_UINT(1, p[0].draws[0].instance_count);
    CHECK_EQ_UINT(0, p[0].culled_count);
}

BODY(drawing_own_pipeline)

TEST_CHILD(debug_draws_own_pipeline) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_update(add_when_asked, nullptr);
    platform_api->on_render(render_own_with_debug, nullptr);
    run_offscreen(body_drawing_own_pipeline);
}

TEST(cog_scene_draw_debug_in_a_games_own_color_pass_draws_the_shapes_among_no_inspected_draws_and_none_adds_no_draw) {
    struct test_child child;
    SPAWN(debug_draws_own_pipeline, &child);
    check_child(&child);
}

// ---- a stale scene in the render callback is logged

static void render_stale(void *, cog_gfx_texture) {
    scene_api->draw_debug(stale, &(cog_scene_pass){.name = "color"});
}

static int drawing_stale(void *) {
    stale = scene_api->create(ecs_api->world_create());
    scene_api->destroy(stale);
    return platform_api->test_step() ? 0 : 1;
}

TEST_CHILD(draws_stale) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_stale, nullptr);
    run_offscreen(drawing_stale);
}

TEST(a_stale_scene_given_to_cog_scene_draw_debug_in_the_render_callback_is_logged) {
    struct test_child child;
    SPAWN(draws_stale, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    const char *logged = strstr(output, "ERROR: scene_api->draw_debug: scene 0x");
    CHECK(logged && strstr(logged, " is stale\n"));
}
