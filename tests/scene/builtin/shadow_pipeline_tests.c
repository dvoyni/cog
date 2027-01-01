// Shadows in a pipeline and in a shader of the game's own (api.md, scene; architecture.md, Scene, Shadows), each in a
// child: on headless, what scene_api->draw_shadows refuses, and what it leaves of a pass and fills in. Then by pixels, a
// pipeline of the test's own that binds data of its own and draws between the call and its pass, with the call and
// without, in the sun and under a lamp; and the guide's surface that shows a shadow alone, taken from the page itself,
// through both pipelines, with a second light, in a pipeline that asks for no shadows, and in a game that registers none.

#include "cog.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"

#include <string.h>

// A sun toward +x and -z, half each.
static cog_entity add_sun(bool is_casting) {
    const cog_transform transform = {{}, cog_quat_from_euler(0, -.78539816f, 0), {1, 1, 1}};
    const cog_light light = {.type = COG_LIGHT_DIRECTIONAL, .intensity = 2, .layers = 3, .cast_shadows = is_casting};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                       (const void *const[]){&transform, &light}, 2);
}

// A quad facing the camera.
static cog_entity add_quad(cog_vec3 position, float width, float height, cog_material material, uint32_t layers) {
    const cog_transform transform = {position, cog_quat_identity(), {width, height, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                               scene_api->material_component(), scene_api->visibility_component()},
                       (const void *const[]){&transform, &mesh, &material, &(cog_visibility){true, layers}}, 4);
}

static const cog_size whole = {target_width, target_height};

static cog_scene_pass make_pass(cog_gfx_texture target) {
    return (cog_scene_pass){.name = "color", .camera = scene_camera,
                            .targets.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}};
}

// ---- what is refused, and what is filled in

static cog_entity other_camera, sun;
static uint32_t checked_frames;

// Checks that the call for pass fails with error, and leaves it as it is.
static void check_refused(cog_entity camera, cog_size size, cog_scene_pass pass, const char *error) {
    const cog_scene_pass before = pass;
    scene_api->draw_shadows(scene, camera, size, &pass);
    CHECK_EQ_STR(error, core_api->get_last_error());
    CHECK(!memcmp(&before, &pass, sizeof pass));
}

static void render_refused(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = make_pass(target);
    const cog_scene_pass before = pass;
    if (!checked_frames++) {
        // No light of the scene's has asked yet.
        scene_api->draw_shadows(scene, scene_camera, whole, &pass);
        CHECK(!memcmp(&before, &pass, sizeof pass));
        return;
    }
    check_refused(sun, whole, pass, "scene_api->draw_shadows: camera has no camera");
    scene_api->draw_shadows(scene, scene_camera, whole, nullptr);
    CHECK_EQ_STR("scene_api->draw_shadows: pass is NULL", core_api->get_last_error());
    check_refused(other_camera, whole, pass,
                  "scene_api->draw_shadows: pass->camera is not camera, whose shadows are drawn");
    pass.camera = (cog_entity){};
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: pass->camera is not camera, whose shadows are drawn");
    pass = before;
    check_refused(scene_camera, (cog_size){target_width, 100}, pass,
                  "scene_api->draw_shadows: size is 640 by 100, and that of pass->targets 640 by 200");
    pass.targets = (cog_gfx_pass){};
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: size is 640 by 200, and that of pass->targets 0 by 0");
    pass = before;
    pass.binding_count = 9;
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: pass->binding_count is 9, more than its 8 bindings");
    static const float number[4];
    pass.binding_count = 7;
    pass.bindings[6].data = COG_BYTES(number);
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: pass->bindings[6] is set, and 4 to 7 are for the shadows: make a pass anew "
                  "for each call");
    pass = before;
    gfx_api->pass_begin(&pass.targets);
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: valid only outside passes: end the pass first");
    gfx_api->pass_end();

    // Its own stay, and a place past them that was never one of them is empty.
    pass.binding_count = 2;
    pass.bindings[1].data = pass.bindings[3].data = COG_BYTES(number);
    scene_api->draw_shadows(scene, scene_camera, whole, &pass);
    CHECK(pass.is_shadowed);
    CHECK_EQ_UINT(8, pass.binding_count);
    CHECK_EQ_PTR(number, pass.bindings[1].data.ptr);
    CHECK(!pass.bindings[3].data.ptr);
    CHECK(pass.bindings[4].data.ptr && pass.bindings[5].texture.id && pass.bindings[6].texture.id &&
          pass.bindings[7].sampler.id);
    check_refused(scene_camera, whole, pass,
                  "scene_api->draw_shadows: pass->bindings[4] is set, and 4 to 7 are for the shadows: make a pass anew "
                  "for each call");
    checked_frames = 100;
}

static void refusing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    other_camera = make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                               (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {1, 1, 1}},
                                                     &(cog_camera){}}, 2);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, checked_frames);
    sun = add_sun(true);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(100, checked_frames);
    cog_scene_pass pass = {};
    scene_api->draw_shadows(scene, scene_camera, whole, &pass);
    CHECK_EQ_STR("scene_api->draw_shadows: valid only inside the render callback", core_api->get_last_error());
}

BODY(refusing)

TEST_CHILD(refuses_shadows) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(render_refused, nullptr);
    run_offscreen(body_refusing);
}

TEST(a_pass_is_given_shadows_beside_its_own_bindings_and_one_that_cannot_have_them_is_refused_as_it_is) {
    struct test_child child;
    SPAWN(refuses_shadows, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- by pixels

static enum { WITHOUT_SHADOWS, WITH_SHADOWS, FORWARD } pipeline;
static cog_gfx_texture own_depth;
static bool is_any_registered;

// The test's own pipeline's measure of detail, and how many views of it, a light's among them, had another.
static const cog_scene_detail own_detail = {.position = {0, 0, 300}, .pixels = 3000};
static uint32_t other_detail_count;

static void compare_detail(void *, void *data) {
    other_detail_count += ((const cog_scene_draw_data *)data)->detail.pixels != own_detail.pixels;
}

static const float tint[4] = {1, .5f, 0, 1};

// The forward pipeline, or the test's own, which draws a pass of its own after the shadows are drawn.
static void render_by_pipeline(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    if (pipeline == FORWARD) {
        scene_api->render_forward(scene, target);
    } else {
        cog_scene_pass pass = make_pass(target);
        pass.bindings[0].data = COG_BYTES(tint);
        pass.binding_count = 1;
        pass.detail = own_detail;
        const cog_scene_pass before = pass;
        if (pipeline == WITH_SHADOWS) scene_api->draw_shadows(scene, scene_camera, whole, &pass);
        if (!is_any_registered) CHECK(!memcmp(&before, &pass, sizeof pass));
        scene_api->draw(scene, &(cog_scene_pass){.name = "depth", .camera = scene_camera,
                                                 .targets.depth = {.texture = own_depth, .clear = {1}},
                                                 .bindings[0].data = COG_BYTES(tint), .binding_count = 1,
                                                 .detail = own_detail,
                                                 .level_choice = COG_SCENE_LEVEL_SIMPLEST});
        scene_api->draw(scene, &pass);
    }
    probe_read(target);
}

// Lights its quad in the pipeline's tint.
static const char tinted_wgsl[] =
    "#include cog:wgsl/lighting\n"
    "@group(2) @binding(0) var<uniform> tint: vec4f;\n"
    "struct Out { @builtin(position) position: vec4f, @location(0) at: vec3f, @location(1) @interpolate(flat) i: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"
    "    let at = cog_world(i) * vec4f(p, 1.0);\n"
    "    return Out(scene.projection * scene.view * at, at.xyz, i);\n"
    "}\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let surface = CogSurface(in.at, vec3f(0.0, 0.0, 1.0), vec3f(1.0), 0.0, 1.0, 1.0);\n"
    "    return vec4f(cog_lighting(surface, cog_layers(in.i)) * tint.rgb, 1.0);\n"
    "}\n";

static char guide[] = {
#embed "../../../docs/architecture.md"
    , 0};

// The guide's shader, the first WGSL after where it tells of such a surface, ended there; NULL for none.
static const char *find_guides_shader(void) {
    static const char fence[] = "\n```wgsl\n";
    char *told = strstr(guide, "\n**A surface that shows a shadow alone** ");
    char *start = told ? strstr(told, fence) : nullptr;
    char *end = start ? strstr(start + strlen(fence), "\n```\n") : nullptr;
    if (!end) return nullptr;
    end[1] = '\0';
    return start + strlen(fence);
}

typedef uint8_t picture[target_width * target_height * 4];

static bool read_by(typeof(pipeline) drawn_by, cog_gfx_shader shader, picture pixels) {
    pipeline = drawn_by;
    // The second time for the variants that the maps ask for.
    return platform_api->test_step() && settle_shader(shader) && platform_api->test_step() && settle_shader(shader) &&
           read_whole_target(pixels);
}

// A camera that shows a pixel a metre, from 300 m before the world's origin, and a square of 50 m before the quad that
// is to show its shadow, which falls on the middle, on a layer of the sun's alone.
static void make_stage(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    transform_of(scene_world, scene_camera)->position.z = 300;
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .near_plane = 1, .far_plane = 1000,
                      .clear_color = {0, 0, 255, 255}});
    own_depth = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F, .size = whole, .render_target = true});
    add_quad((cog_vec3){-100, 0, 0}, 50, 50, (cog_material){}, 2);
}

static void drawing_own(void) {
    make_stage();
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.spot_fade_time = 0;
    scene_api->set_shadow_settings(&settings);
    sun = add_sun(true);
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tinted_wgsl, nullptr, 0);
    add_quad((cog_vec3){0, 0, -100}, target_width, target_height,
             scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader}), 1);
    static picture with, without;
    CHECK(read_by(WITH_SHADOWS, shader, with) && read_by(WITHOUT_SHADOWS, shader, without));
    CHECK(probe_near(pixel_in(with, AT(0, 0)), (const uint8_t[])BLACK, 1));
    const uint8_t *lit = pixel_in(without, AT(0, 0));
    CHECK(!lit[0] && lit[1] > 50 && lit[2] > lit[1] + 20 && lit[2] < 250);
    CHECK(probe_near(pixel_in(with, AT(200, 0)), lit, 1));
    // The square's 2500, and its edge.
    const uint32_t count = count_other_pixels(with, without, 1);
    CHECK(count >= 2300 && count <= 3000);

    // In the sun's place a lamp before the middle, by which the shadow falls half as far again to the left.
    put(scene_world, sun, scene_api->light_component(),
        &(cog_light){.type = COG_LIGHT_SPOT, .intensity = 2e5f, .range = 1000, .outer_angle = .9f, .inner_angle = .8f,
                     .layers = 3, .cast_shadows = true});
    *transform_of(scene_world, sun) = (cog_transform){{0, 0, 200}, cog_quat_identity(), {1, 1, 1}};
    CHECK(read_by(WITH_SHADOWS, shader, with));
    CHECK(probe_near(pixel_in(with, AT(-150, 0)), (const uint8_t[])BLACK, 1));
    CHECK(pixel_in(with, AT(150, 0))[2] > 50);
    CHECK_EQ_UINT(0, other_detail_count);
}

BODY(drawing_own)

TEST_CHILD(draws_own) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    is_any_registered = true;
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, compare_detail, nullptr);
    platform_api->on_render(render_by_pipeline, nullptr);
    run_offscreen(body_drawing_own);
}

TEST(a_pipeline_of_the_games_own_has_shadows_by_one_call_and_none_without_it_and_keeps_its_own_binding) {
    struct test_child child;
    SPAWN(draws_own, &child);
    check_child(&child);
}

// Lays the guide's surface, with a shadow in red that hides all, over the blue of what is cleared.
static cog_gfx_shader lay_guides_surface(void) {
    make_stage();
    const char *source = find_guides_shader();
    if (!test_check(source, __FILE__, __LINE__, "the guide has the shader")) return (cog_gfx_shader){};
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), source, nullptr, 0);
    const cog_material material = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA,
                             .vars = (cog_material_var[]){{"shadow_color", (float[]){1, 0, 0, 1}, 4}}, .var_count = 1});
    add_quad((cog_vec3){0, 0, -100}, target_width, target_height, material, 1);
    return shader;
}

static void showing_alone(void) {
    const cog_gfx_shader shader = lay_guides_surface();
    add_sun(true);
    static picture own, pixels;
    CHECK(read_by(WITH_SHADOWS, shader, own));
    CHECK(probe_near(pixel_in(own, AT(0, 0)), (const uint8_t[])RED, 0));
    static picture clear;
    for (uint32_t i = 0; i < sizeof clear; i++) clear[i] = ((const uint8_t[])BLUE)[i % 4];
    const uint32_t count = count_other_pixels(own, clear, 0);
    CHECK(count >= 2300 && count <= 3000);
    CHECK(read_by(FORWARD, shader, pixels));
    CHECK(has_same_pixels(pixels, own, 1));
    CHECK(read_by(WITHOUT_SHADOWS, shader, pixels));
    CHECK(has_same_pixels(pixels, clear, 0));

    // As much light again that nothing keeps out, so half of the shadow.
    add_sun(false);
    CHECK(read_by(WITH_SHADOWS, shader, pixels));
    const uint8_t *half = pixel_in(pixels, AT(0, 0));
    CHECK(half[0] > 100 && half[0] < 200 && !half[1]);
    CHECK(probe_near(half, (const uint8_t[]){half[2], 0, half[0], 255}, 2));
}

BODY(showing_alone)

TEST_CHILD(shows_alone) {
    test_register_builtins();
    cog_shadows_register();
    test_get_apis();
    is_any_registered = true;
    platform_api->on_render(render_by_pipeline, nullptr);
    run_offscreen(body_showing_alone);
}

TEST(the_guides_surface_shows_a_shadow_alone_through_both_pipelines_as_it_stands_on_the_page) {
    struct test_child child;
    SPAWN(shows_alone, &child);
    check_child(&child);
}

static void showing_none(void) {
    const cog_gfx_shader shader = lay_guides_surface();
    add_sun(true);
    static picture pixels;
    CHECK(read_by(WITH_SHADOWS, shader, pixels));
    CHECK(gfx_api->shader_get_state(shader) == COG_RESOURCE_READY);
    for (int32_t x = -300; x <= 300; x += 50)
        CHECK(probe_near(pixel_in(pixels, AT(x, 0)), (const uint8_t[])BLUE, 0));
}

BODY(showing_none)

TEST_CHILD(shows_none) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_by_pipeline, nullptr);
    run_offscreen(body_showing_none);
}

TEST(where_no_shadows_are_registered_the_call_leaves_the_pass_as_it_is_and_the_shader_finds_all_lit) {
    struct test_child child;
    SPAWN(shows_none, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "a light asks for shadows, and none are registered"));
}
