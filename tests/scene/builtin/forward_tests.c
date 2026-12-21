// The forward pipeline and the default render (api.md, scene and Main loop; architecture.md, Main loop and Scene's
// Render pipelines): scene_api->render_forward refused outside the render callback and scene 0 ignored, in this
// process; then, each in a child stepping an offscreen cog_test_run, a stale scene logged inside it, every scene drawn
// in creation order with no render callback from the first frame, a callback replacing that until it is set to NULL,
// a destroyed scene dropping out, one color pass per camera in order with no group 2, a game's own pipeline giving the
// forward pipeline's pixels, and a custom and a forward pipeline drawing one frame, each scene's GPU work done once.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

TEST(rendering_forward_outside_the_render_callback_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->render_forward: valid only inside the render callback");
    cog_scene scene = scene_api->create(ecs_api->world_create());
    uint64_t prepared = scene_frames_prepared();
    scene_api->render_forward(scene, (cog_gfx_texture){});
    CHECK_EQ_STR("scene_api->render_forward: valid only inside the render callback", core_api->get_last_error());
    CHECK_EQ_UINT(prepared, scene_frames_prepared());
    scene_api->destroy(scene);
}

TEST(rendering_scene_0_forward_logs_nothing_and_keeps_the_last_error) {
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    scene_api->render_forward((cog_scene){}, (cog_gfx_texture){});
    CHECK_EQ_STR(before, core_api->get_last_error());
}

#include "offscreen.h"

// ---- what the children share: scenes of quads in their instance component's colour, seen by orthographic cameras

static cog_gfx_shader colored_shader;
static cog_material colored_material;

// The shader and the material drawing each entity in its instance component's linear colour, settling once there is
// a device: the shader, including cog:wgsl/scene, created after scene's first call, the quad's get, which embeds it.
static void make_colored(void) {
    scene_api->mesh_get("cog:meshes/quad");
    colored_shader = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    colored_material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
                                                                      .shader = colored_shader,
                                                                      .instance_component = sized_component(16),
                                                                  });
}

// An entity of in made with count components of values, through a buffer drained at once.
static cog_entity entity_of(cog_world in, const cog_component *components, const void *const *values, uint32_t count) {
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(in);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    drain(in, buffer);
    return entity;
}

// An entity of in drawing the quad in color, a colour of whole channels, w by h, at x, y, z, in layers.
static cog_entity quad(cog_world in, float x, float y, float z, float w, float h, cog_color color, uint32_t layers) {
    const cog_transform transform = {{x, y, z}, cog_quat_identity(), {w, h, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    const float linear[4] = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 1};
    const cog_visibility visibility = {true, layers};
    return entity_of(in,
                     (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(),
                                             sized_component(16), scene_api->visibility_component()},
                     (const void *const[]){&transform, &mesh, &colored_material, linear, &visibility}, 5);
}

// A camera entity of in at the origin, looking down -Z, with camera.
static cog_entity camera_of(cog_world in, cog_camera camera) {
    const cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    return entity_of(in, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                     (const void *const[]){&transform, &camera}, 2);
}

// An orthographic camera, one unit a pixel of the target.
#define PIXELS .projection = COG_CAMERA_ORTHOGRAPHIC

static const cog_color red = {255, 0, 0, 255}, green = {0, 255, 0, 255}, blue = {0, 0, 255, 255},
                       black = {0, 0, 0, 255};

// The world, in layer 1 over blue: a red entity 200 by 100 at the centre.
static void make_world(cog_world in) {
    camera_of(in, (cog_camera){PIXELS, .clear_color = blue});
    quad(in, 0, 0, -10, 200, 100, red, 1);
}

// A UI of layers, keeping the colour under it: green entities 50 by 50 behind the world's red one and beside it.
static void make_ui(cog_world in, uint32_t layers, int32_t order, bool keep_depth) {
    camera_of(in, (cog_camera){PIXELS, .layers = layers, .order = order, .keep_color = true, .keep_depth = keep_depth,
                               .clear_color = black});
    quad(in, 0, 0, -20, 50, 50, green, layers);
    quad(in, 200, 0, -20, 50, 50, green, layers);
}

// The world, then a UI scene created after it, drawn over it, and their worlds.
static cog_scene world, ui;
static cog_world world_world, ui_world;

static void make_world_then_ui(void) {
    world_world = ecs_api->world_create();
    world = scene_api->create(world_world);
    make_world(world_world);
    ui_world = ecs_api->world_create();
    ui = scene_api->create(ui_world);
    make_ui(ui_world, 1, 0, false);
}

// The update callback: both scenes' updates, as a game's ends with; the UI's while it lives.
static void update_both(void *) {
    scene_api->update(world);
    scene_api->update(ui);
}

// The UI over the world: its depth cleared, its entity behind the world's shows over it.
#define UI_OVER_WORLD {AT(0, 0), GREEN}, {AT(200, 0), GREEN}, {AT(-70, 0), RED}, {AT(-300, 0), BLUE}

// ---- with no render callback, every scene with the forward pipeline, in the order they were created

// The step's target, read once the render callback has drawn into it, whatever callback that is: the loop's hooks in
// place of the offscreen ones it set.
static cog_gfx_texture frame_target;

static cog_gfx_texture acquire_kept(void) {
    return frame_target = cog_gfx_acquire_offscreen();
}

static void present_read(void) {
    probe_read(frame_target);
    cog_gfx_present_offscreen();
}

// A game's own callback: the target cleared to yellow, then only the UI.
static void render_ui_over_yellow(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 1, 0, 1}}});
    gfx_api->pass_end();
    scene_api->render_forward(ui, target);
}

static void rendering_by_default(void) {
    cog_hooks.acquire = acquire_kept;
    cog_hooks.present = present_read;
    scene_inspect(true);
    // The first frame draws both scenes' passes, the world's first, though their shader has not settled yet.
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, platform_loop_frames());
    const scene_inspected_pass *p = passes_drawn(2);
    if (!p) return;
    CHECK_EQ_UINT(world.id, p[0].scene.id);
    CHECK_EQ_UINT(ui.id, p[1].scene.id);
    CHECK(settle_shader(colored_shader));
    PROBE(UI_OVER_WORLD);
    // A callback of the game's own replaces the default: only what it draws appears.
    platform_api->on_render(render_ui_over_yellow, nullptr);
    PROBE({AT(0, 0), GREEN}, {AT(200, 0), GREEN}, {AT(-70, 0), YELLOW}, {AT(-300, 0), YELLOW});
    // NULL restores the default.
    platform_api->on_render(nullptr, nullptr);
    PROBE(UI_OVER_WORLD);
    // A destroyed scene drops out.
    scene_api->destroy(ui);
    ui = (cog_scene){};
    PROBE({AT(0, 0), RED}, {AT(200, 0), BLUE}, {AT(-70, 0), RED}, {AT(-300, 0), BLUE});
}

BODY(rendering_by_default)

TEST_CHILD(renders_by_default) {
    cog_plugin_register_builtins();
    test_get_apis();
    // Set up as a game's main() does before cog_run: the world, then a UI scene created after it, updated each update.
    make_colored();
    make_world_then_ui();
    platform_api->on_update(update_both, nullptr);
    run_offscreen(body_rendering_by_default);
}

TEST(with_no_render_callback_scenes_made_before_the_loop_draw_in_creation_order_from_the_first_frame_until_one_is_set) {
    struct test_child child;
    SPAWN(renders_by_default, &child);
    check_child(&child);
}

// ---- one color pass per camera, in order, with no group 2; a scene with no camera draws none

static cog_scene cameraless;

static void render_with_cameraless(void *, cog_gfx_texture target) {
    scene_api->update(cameraless);
    scene_api->update(scene);
    scene_api->render_forward(cameraless, target);
    scene_api->render_forward(scene, target);
}

static void passing_per_camera(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    cog_world cameraless_world = ecs_api->world_create();
    cameraless = scene_api->create(cameraless_world);
    quad(cameraless_world, 0, 0, -10, 100, 100, red, 1);
    // Made in another order than they draw in.
    cog_entity third = camera_of(scene_world, (cog_camera){PIXELS, .order = 2, .keep_color = true});
    cog_entity first = camera_of(scene_world, (cog_camera){PIXELS, .order = -1});
    cog_entity second = camera_of(scene_world, (cog_camera){PIXELS, .order = 1, .keep_color = true});
    scene_inspect(true);
    CHECK(platform_api->test_step());
    const scene_inspected_pass *p = passes_drawn(3);
    if (!p) return;
    const cog_entity expected[] = {first, second, third};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_STR("color", p[i].name);
        CHECK_EQ_UINT(scene.id, p[i].scene.id);
        CHECK(same_entity(expected[i], p[i].camera));
        CHECK_EQ_UINT(0, p[i].binding_count);
    }
}

BODY(passing_per_camera)

TEST_CHILD(passes_per_camera) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_render(render_with_cameraless, nullptr);
    run_offscreen(body_passing_per_camera);
}

TEST(the_forward_pipeline_draws_one_color_pass_per_camera_in_order_with_no_group_2_and_none_for_a_scene_without_one) {
    struct test_child child;
    SPAWN(passes_per_camera, &child);
    check_child(&child);
}

// ---- a game's own pipeline, made of the public calls, gives the forward pipeline's pixels

// The game's own depth texture, the target's size.
static cog_gfx_texture own_depth;

// The forward pipeline as a game would write it: a color pass per camera of drawn, over in, in order, into the
// camera's own target or the one given, through own_depth.
static void render_own_pipeline(cog_scene drawn, cog_world in, cog_gfx_texture target) {
    uint32_t count;
    const cog_entity *cameras = scene_api->get_cameras(drawn, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_camera *camera = ecs_api->entity_read(in, cameras[i], scene_api->camera_component());
        cog_color clear = camera->clear_color;
        cog_scene_pass pass = {
            .name = "color",
            .camera = cameras[i],
            .targets.color[0] = {.texture = camera->target.id ? camera->target : target,
                                 .keep = camera->keep_color,
                                 .clear = {scene_linear(clear.r), scene_linear(clear.g),
                                           scene_linear(clear.b), clear.a / 255.0f}},
            .targets.depth = {.texture = own_depth, .keep = camera->keep_depth, .clear = {1}},
        };
        scene_api->draw(drawn, &pass);
    }
}

static bool own_pipeline;

static void render_forward_or_own(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    if (own_pipeline)
        render_own_pipeline(scene, scene_world, target);
    else
        scene_api->render_forward(scene, target);
    probe_read(target);
}

static void make_own_depth(void) {
    own_depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {target_width, target_height},
                                                                .render_target = true});
}

// The world and a UI in layer 2 of one scene, the UI keeping the world's depth, so its entity behind the red one
// hides.
#define WORLD_UNDER_UI {AT(0, 0), RED}, {AT(200, 0), GREEN}, {AT(-70, 0), RED}, {AT(-300, 0), BLUE}

static void drawing_own_pipeline(void) {
    scene_world = ecs_api->world_create();
    scene = scene_api->create(scene_world);
    make_world(scene_world);
    make_ui(scene_world, 2, 1, true);
    make_own_depth();
    CHECK(settle_shader(colored_shader));
    PROBE(WORLD_UNDER_UI);
    own_pipeline = true;
    PROBE(WORLD_UNDER_UI);
}

BODY(drawing_own_pipeline)

TEST_CHILD(forward_draws_own_pipeline) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_render(render_forward_or_own, nullptr);
    run_offscreen(body_drawing_own_pipeline);
}

TEST(a_games_own_pipeline_of_get_cameras_its_cameras_and_draw_with_its_own_depth_gives_the_forward_pipelines_pixels) {
    struct test_child child;
    SPAWN(forward_draws_own_pipeline, &child);
    check_child(&child);
}

// ---- one frame: a scene drawn by a game's own pipeline and another by the forward one, each's GPU work done once

static void render_own_then_forward(void *, cog_gfx_texture target) {
    scene_api->update(world);
    scene_api->update(ui);
    render_own_pipeline(world, world_world, target);
    scene_api->render_forward(ui, target);
    probe_read(target);
}

static void mixing_pipelines(void) {
    make_world_then_ui();
    make_own_depth();
    CHECK(settle_shader(colored_shader));
    PROBE(UI_OVER_WORLD);
    // A step's frame does each scene's GPU work once, and uploads group 0 once for each one's camera.
    uint64_t prepared = scene_frames_prepared(), uploads = scene_group_0_uploads();
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(prepared + 2, scene_frames_prepared());
    CHECK_EQ_UINT(uploads + 2, scene_group_0_uploads());
}

BODY(mixing_pipelines)

TEST_CHILD(mixes_pipelines) {
    cog_plugin_register_builtins();
    test_get_apis();
    make_colored();
    platform_api->on_render(render_own_then_forward, nullptr);
    run_offscreen(body_mixing_pipelines);
}

TEST(in_one_frame_a_scene_drawn_by_a_games_own_pipeline_and_another_by_the_forward_one_both_appear_each_done_once) {
    struct test_child child;
    SPAWN(mixes_pipelines, &child);
    check_child(&child);
}

// ---- a stale scene is logged inside the render callback, and scene 0 ignored

static cog_scene stale;

static void render_stale_and_0(void *, cog_gfx_texture target) {
    scene_api->render_forward(stale, target);
    scene_api->render_forward((cog_scene){}, target);
}

static int rendering_stale(void *) {
    stale = scene_api->create(ecs_api->world_create());
    scene_api->destroy(stale);
    return platform_api->test_step() ? 0 : 1;
}

TEST_CHILD(renders_stale) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_stale_and_0, nullptr);
    run_offscreen(rendering_stale);
}

TEST(a_stale_scene_rendered_forward_in_the_render_callback_is_logged_once_and_scene_0_is_ignored_silently) {
    struct test_child child;
    SPAWN(renders_stale, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *output = after_version(&child);
    const char *logged = strstr(output, "ERROR: scene_api->render_forward: scene 0x");
    CHECK(logged && strstr(logged, " is stale\n"));
    // Nothing else: the stale scene's line alone.
    CHECK(logged == output && !strchr(logged, '\n')[1]);
}
