// The variants of shaders that read shadows (architecture.md, Scene, Shadows), each in a child: on headless, where a
// variant is never ready in the render that asks for it, so that what stands in for it is seen in that one step, when a
// scene takes to them, what each thing is drawn by until its own is ready or where it failed, and which pipelines are
// made for it; then by pixels, what the forward pipeline binds for them, empty maps by which all is lit, after a device
// loss too, and a pipeline of the game's own that binds nothing, drawing as it does without shadows.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <string.h>

#include "offscreen.h"

// Green where it reads shadows, each map lit as far as a point can be and no light in one, and else red, under the
// first light; it tests the flags of fading and of shadows alone. Its vertices' position is at location at.
#define WGSL(at, more)                                                                                                 \
    "#include cog:wgsl/fade\n"                                                                                         \
    "#include cog:wgsl/lighting\n"                                                                                     \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"                                                    \
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"                      \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(" at ") p: vec3f) -> Out {\n"                      \
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"                               \
    "}\n"                                                                                                              \
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"                                                         \
    "    cog_fade(in.i, in.position.xy);\n"                                                                            \
    "    let up = vec3f(0.0, 0.0, 1.0);\n"                                                                             \
    "    let surface = CogSurface(vec3f(0.0), up, vec3f(1.0), 0.0, 1.0, 1.0);\n"                                       \
    "    let light = min(max(cog_lighting(surface, 1u).r * 100.0, cog_shadow(0u, vec3f(0.0), up)), 1.0);\n"            \
    "//#if IS_SHADOWED\n"                                                                                              \
    "    let sun = textureSampleCompareLevel(cog_sun_maps, cog_shadow_sampler, vec2f(0.5), 0, 1.0);\n"                 \
    "    let spot = textureSampleCompareLevel(cog_spot_maps, cog_shadow_sampler, vec2f(0.5), 0, 1.0);\n"               \
    "    return vec4f(0.0, light * sun * spot * f32(cog_shadows.lights[0].x == 0u), 0.0, 1.0);\n"                      \
    "//#else\n"                                                                                                        \
    "    return vec4f(light, 0.0, 0.0, 1.0);\n"                                                                        \
    "//#endif\n"                                                                                                       \
    "}\n" more

static const char own_wgsl[] = WGSL("0", "");
// Broken where it reads shadows.
static const char failing_wgsl[] = WGSL("0", "//#if IS_SHADOWED\nfn\n//#endif\n");
// It reads what no mesh has.
static const char skipped_wgsl[] = WGSL("15", "");

static cog_gfx_shader make_shader(const char *wgsl) {
    return gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
}

static cog_material make_material(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
}

// A light of type that asks for shadows, shown or not.
static cog_entity add_asking_light(cog_light_type type, bool is_shown) {
    const cog_transform transform = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    const cog_light light = {.type = type, .range = 1000, .cast_shadows = true};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                               scene_api->visibility_component()},
                       (const void *const[]){&transform, &light, &(cog_visibility){is_shown, 1}}, 3);
}

// Has no sun cast, so that what reads shadows reads the empty maps.
static void leave_out_suns(void) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.distance = 0;
    scene_api->set_shadow_settings(&settings);
}

// ---- by which variant

// shader's variant of these two flags alone, which a render has asked for.
static uint64_t get_variant(cog_gfx_shader shader, bool is_fading, bool is_shadowed) {
    static const cog_mesh_layout layout;
    return scene_variant_get(shader, &(scene_variant_traits){.layout = &layout, .is_fading = is_fading,
                                                             .is_shadowed = is_shadowed}).id;
}

// The shader by which the last frame drew entity, 0 where it did not.
static uint64_t find_drawn_shader(cog_entity entity) {
    const scene_inspected_pass *pass = passes_drawn(1);
    for (uint32_t i = 0; pass && i < pass->draw_count; i++) {
        const scene_inspected_draw *draw = &pass->draws[i];
        for (uint32_t at = 0; at < draw->instance_count; at++) {
            if (!same_entity(draw->entities[at], entity)) continue;
            const cog_gfx_pipeline_object *pipeline =
                core_api->resource_object(draw->pipeline.id, &cog_gfx_pipeline_resource, "test", nullptr, nullptr);
            return pipeline->desc.shader.id;
        }
    }
    return 0;
}

// Steps until the variants asked for are ready, then once more, which draws by them.
static bool draw_settled(void) {
    return step_until_variants_ready() && platform_api->test_step();
}

static void asking(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    const cog_gfx_shader shader = make_shader(own_wgsl);
    const cog_entity drawn = square((cog_entity){}, 0, 0, make_material(shader));
    // A point light casts none, so its asking is none.
    add_asking_light(COG_LIGHT_POINT, true);
    CHECK(step_until_shader_ready(shader) && platform_api->test_step());
    CHECK_EQ_UINT(shader.id, find_drawn_shader(drawn));
    CHECK_EQ_UINT(0, passes_drawn(1)->binding_count);

    // One not shown asks, and what was drawn before stays as it is until the variant is ready.
    const cog_entity light = add_asking_light(COG_LIGHT_SPOT, false);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(shader.id, find_drawn_shader(drawn));
    CHECK_EQ_UINT(8, passes_drawn(1)->binding_count);
    CHECK(draw_settled());
    const uint64_t shadowed = get_variant(shader, false, true);
    CHECK(shadowed != shader.id);
    CHECK_EQ_UINT(shadowed, find_drawn_shader(drawn));

    // What was never drawn is not drawn until then, and no pipeline without shadows is made for it. The light is gone,
    // and the scene keeps to them.
    destroy_entity(scene_world, light);
    const uint64_t made = scene_pipelines_made();
    const cog_gfx_shader late_shader = make_shader(own_wgsl);
    const cog_entity late = square((cog_entity){}, 100, 0, make_material(late_shader));
    while (gfx_api->shader_get_state(late_shader) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    if (!scene_variants_pending()) CHECK(platform_api->test_step());
    CHECK(scene_variants_pending());
    CHECK_EQ_UINT(0, find_drawn_shader(late));
    CHECK(draw_settled());
    CHECK_EQ_UINT(get_variant(late_shader, false, true), find_drawn_shader(late));
    CHECK_EQ_UINT(shadowed, find_drawn_shader(drawn));
    CHECK_EQ_UINT(made + 1, scene_pipelines_made());

    // What first fades is drawn whole with its shadow, and not without, until its variant of both is ready.
    put(scene_world, late, scene_api->smallest_size_component(), &(cog_smallest_size){150});
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(get_variant(late_shader, false, true), find_drawn_shader(late));
    CHECK(draw_settled());
    CHECK_EQ_UINT(get_variant(late_shader, true, true), find_drawn_shader(late));
    CHECK_EQ_UINT(made + 2, scene_pipelines_made());
}

BODY(asking)

TEST_CHILD(asks_for_shadows) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_asking);
}

TEST(a_scene_takes_to_shadowed_variants_once_a_light_asks_and_draws_what_it_drew_before_by_the_others_until_they_are_ready) {
    struct test_child child;
    SPAWN(asks_for_shadows, &child);
    check_child(&child);
}

static void failing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    leave_out_suns();
    add_asking_light(COG_LIGHT_DIRECTIONAL, true);
    const cog_gfx_shader shader = make_shader(failing_wgsl);
    const cog_entity whole = square((cog_entity){}, 0, 0, make_material(shader)),
                     fading = square((cog_entity){}, 100, 0, make_material(shader));
    put(scene_world, fading, scene_api->smallest_size_component(), &(cog_smallest_size){150});
    const cog_gfx_shader skipped = make_shader(skipped_wgsl);
    square((cog_entity){}, -100, 0, make_material(skipped));
    CHECK(step_until_shader_ready(shader) && step_until_shader_ready(skipped) && draw_settled());
    CHECK_EQ_UINT(shader.id, find_drawn_shader(whole));
    CHECK_EQ_UINT(get_variant(shader, true, false), find_drawn_shader(fading));
    CHECK(platform_api->test_step());
}

BODY(failing)

TEST_CHILD(fails_with_shadows) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_failing);
}

static uint32_t count_lines(const char *output, const char *with) {
    uint32_t count = 0;
    for (const char *at = output; (at = strstr(at, with)); at++) count++;
    return count;
}

TEST(what_fails_with_shadows_is_drawn_without_them_and_fades_still_and_this_and_what_a_mesh_lacks_are_logged_once) {
    struct test_child child;
    SPAWN(fails_with_shadows, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_UINT(2, count_lines(child.output, "drawn without shadows")); // once for each material
    CHECK_EQ_UINT(1, count_lines(child.output, "reads location 15"));
}

TEST_CHILD(registers_shadows_late) {
    test_register_headless();
    test_get_apis();
    scene_api->mesh_get("cog:meshes/quad");
    cog_shadows_register();
}

TEST(shadows_registered_after_scene_embedded_its_shaders_end_the_process) {
    struct test_child child;
    SPAWN(registers_shadows_late, &child);
    CHECK(child.aborted);
    CHECK(strstr(child.output, "FATAL: cog_shadows_register: scene's shaders are embedded already"));
}

// ---- by pixels

static bool is_pipeline_own;

// Through the forward pipeline, or one of the game's own that binds nothing.
static void render_either(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    if (is_pipeline_own)
        scene_api->draw(scene, &(cog_scene_pass){
                                   .name = "color",
                                   .camera = scene_camera,
                                   .targets.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                               });
    else
        scene_api->render_forward(scene, target);
    probe_read(target);
}

static const char own_id[] = "own.wgsl";

static void load_own(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, own_wgsl, nullptr, 0);
}

static bool settle_shaders(void) {
    return settle_shader(gfx_api->shader_get(own_id)) && settle_shader(gfx_api->shader_get("cog:shaders/lit"));
}

static uint8_t plain[target_width * target_height * 4]; // what is drawn before a light asks

// Checks that the forward pipeline has own read its maps, lit as far as can be, and lit draw as plain has it, and that
// a pipeline of the game's own draws all as plain has it.
static void check_both_pipelines(void) {
    static uint8_t picture[target_width * target_height * 4];
    CHECK(settle_shaders() && read_whole_target(picture));
    CHECK(probe_near(pixel_in(picture, AT(-150, 0)), (const uint8_t[])GREEN, 0));
    CHECK(probe_near(pixel_in(picture, AT(150, 0)), pixel_in(plain, AT(150, 0)), 1));
    is_pipeline_own = true;
    CHECK(settle_shaders() && read_whole_target(picture));
    CHECK(has_same_pixels(picture, plain, 1));
    is_pipeline_own = false;
}

static void binding(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    leave_out_suns();
    square((cog_entity){}, -150, 0, make_material(gfx_api->shader_get(own_id)));
    square((cog_entity){}, 150, 0, (cog_material){});
    const cog_entity light = add_asking_light(COG_LIGHT_DIRECTIONAL, true);
    cog_light *asking = ecs_api->entity_write(scene_world, light, scene_api->light_component());
    asking->cast_shadows = false;
    CHECK(settle_shaders() && read_whole_target(plain));
    CHECK(probe_near(pixel_in(plain, AT(-150, 0)), (const uint8_t[])RED, 0));
    const uint8_t *lit_pixel = pixel_in(plain, AT(150, 0));
    CHECK(lit_pixel[0] > 100 && lit_pixel[0] < 250);

    ((cog_light *)ecs_api->entity_write(scene_world, light, scene_api->light_component()))->cast_shadows = true;
    CHECK(platform_api->test_step());
    check_both_pipelines();
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(gfx_api->shader_get(own_id)) == COG_RESOURCE_READY)
        CHECK(platform_api->test_step());
    check_both_pipelines();
}

BODY(binding)

TEST_CHILD(binds_for_shadows) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->loader_register(own_id, 0, load_own, nullptr);
    platform_api->on_render(render_either, nullptr);
    run_offscreen(body_binding);
}

TEST(a_shadowed_variant_reads_empty_maps_by_which_all_is_lit_and_a_pipeline_that_binds_nothing_draws_as_before) {
    struct test_child child;
    SPAWN(binds_for_shadows, &child);
    check_child(&child);
}
