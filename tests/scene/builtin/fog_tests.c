// A camera's fog (architecture.md, Scene, Fog): its numbers brought into range, in this process; then, each in a child,
// on headless, the text that reaches the compiler without it, which has nothing of it, and by which variant a thing is
// drawn as fog comes and goes, with shadows and a fade beside it, where a variant failed, and in which passes; and by
// pixels, the three forms at known distances, each of a fog's numbers, an orthographic camera's distance, what glows,
// each way to blend on meshes, sprites, letters and icons, the fog of a sprite's and a letter's corners, what takes
// less or none, two cameras over one world, fog by height, its sum against an exact one, by which variant, on all that
// is drawn and behind it, and in which order that is, the background, where land meets it, over a viewport, and in
// passes of a game's own; and the page's sky, where land meets it, and its beacon, both taken from the page itself.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "scene/linear_color.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "effects.h"
#include "offscreen.h"
#include "page.h"

// ---- the numbers

static scene_fog_numbers make_numbers(cog_fog fog) {
    const cog_mat4 view = cog_mat4_identity();
    return scene_make_fog_numbers(&fog, &(cog_camera){}, &view, (cog_vec3){});
}

static bool has_same_numbers(cog_fog a, cog_fog b) {
    const scene_fog_numbers of_a = make_numbers(a), of_b = make_numbers(b);
    return !memcmp(&of_a, &of_b, sizeof of_a);
}

// Checks that field counts as the value named as where it is given.
#define CHECK_COUNTS_AS(field, given, as)                                                                              \
    do {                                                                                                               \
        cog_fog given_ = {COG_FOG_LINEAR, 100, 10, .5f, {1, 2, 3, 4}, 5, 6}, as_ = given_;                             \
        given_.field = (given);                                                                                        \
        as_.field = (as);                                                                                              \
        CHECK(has_same_numbers(given_, as_));                                                                          \
    } while (0)

TEST(a_number_of_a_fog_out_of_its_range_counts_as_the_nearest_in_it_and_one_not_finite_as_its_default) {
    const float nan = __builtin_nanf(""), infinity = __builtin_inff();
    const cog_fog defaults = scene_api->get_default_fog();
    CHECK_COUNTS_AS(form, (cog_fog_form)7, COG_FOG_LINEAR);
    CHECK_COUNTS_AS(half_distance, nan, defaults.half_distance);
    CHECK_COUNTS_AS(half_distance, infinity, defaults.half_distance);
    CHECK_COUNTS_AS(start, -5, 0);
    CHECK_COUNTS_AS(start, -infinity, defaults.start);
    CHECK_COUNTS_AS(most_cover, 3, 1);
    CHECK_COUNTS_AS(most_cover, -3, 0);
    CHECK_COUNTS_AS(most_cover, nan, defaults.most_cover);
    CHECK_COUNTS_AS(level, nan, defaults.level);
    CHECK_COUNTS_AS(thinning, -1, 0);
    CHECK_COUNTS_AS(thinning, infinity, defaults.thinning);
    CHECK_COUNTS_AS(thinning, .0001f, .01f);
    // One that is not past the start is a wall right behind it.
    CHECK_COUNTS_AS(half_distance, 9, 10);
    const scene_fog_numbers wall = make_numbers((cog_fog){COG_FOG_EXPONENTIAL, 9, 10, 1});
    CHECK(isfinite(wall.rates.y) && exp2f(-.01f * wall.rates.y) < .01f);
}

// ---- the text that is compiled

static char compiled[2][1 << 17]; // the lines of the last two texts compiled that are not blank, the last one first
static typeof(cog_gfx_hooks.shader_compile) compile_shader;

static cog_gfx_compiled keep_text(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                  cog_gfx_refusal *refusal) {
    memcpy(compiled[1], compiled[0], sizeof *compiled);
    char *out = compiled[0];
    for (const char *line = text.ptr, *end = line + text.size; line < end;) {
        const char *next = memchr(line, '\n', (size_t)(end - line));
        next = next ? next + 1 : end;
        if (strspn(line, " \n") < (size_t)(next - line) && out + (next - line) < compiled[0] + sizeof *compiled) {
            memcpy(out, line, (size_t)(next - line));
            out += next - line;
        }
        line = next;
    }
    *out = 0;
    return compile_shader(text, reflection, gpu, refusal);
}

// Cuts from text all from the first begin on, through the first end after it: false where it has none.
static bool cut(char *text, const char *begin, const char *end) {
    char *at = strstr(text, begin), *last = at ? strstr(at, end) : nullptr;
    if (!last) return false;
    last += strlen(end);
    memmove(at, last, strlen(last) + 1);
    return true;
}

// Compiles wgsl for a mesh with all that it may have, drawn with a fade: its text is then the first of compiled.
static void compile(const char *wgsl, bool is_fogged) {
    const char *const defines[] = {"HAS_NORMAL", "HAS_UV", "HAS_COLOR", "HAS_ALPHA_CUTOFF", "IS_FADING", "IS_FOGGED"};
    const cog_gfx_shader shader =
        gfx_api->shader_create(core_api->new_resource_id(), wgsl, defines, is_fogged ? 6 : 5);
    CHECK(step_until_shader_ready(shader));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(shader));
}

static const char lit_wgsl[] = {
#embed "../../../src/scene/builtin/wgsl/lit.wgsl"
, 0};

static const char unlit_wgsl[] = {
#embed "../../../src/scene/builtin/wgsl/unlit.wgsl"
, 0};

static const char sprite_wgsl[] = {
#embed "../../../src/scene/builtin/wgsl/sprite_shader.wgsl"
, 0};

static const char text_wgsl[] = {
#embed "../../../src/scene/builtin/wgsl/text_shader.wgsl"
, 0};

// Checks that wgsl compiles without fog to the text that it would if all of fog had never been written into it, and
// that this is all of it that there is, and that in fog it has call.
static void check_text(const char *wgsl, const char *call) {
    static char without[sizeof lit_wgsl + sizeof unlit_wgsl];
    strcpy(without, wgsl);
    CHECK(cut(without, "#include cog:wgsl/fog", "\n"));
    for (char *begin; (begin = strstr(without, "//#if IS_FOGGED"));) {
        char *end = strstr(begin, "//#endif");
        const char *other = strstr(begin, "//#else");
        CHECK(end);
        const bool has_other = other && other < end;
        if (has_other) CHECK(cut(end, "//#endif", "\n"));
        CHECK(cut(begin, "//#if IS_FOGGED", has_other ? "//#else\n" : "//#endif\n"));
    }
    compile(wgsl, true);
    CHECK(strstr(compiled[0], call));
    compile(without, false);
    compile(wgsl, false);
    static const char *const functions[] = {"fn cog_fog_get(", "fn cog_fog_mix(", "fn cog_fog(",
                                            "fn cog_fog_far("};
    for (int i = 0; i < 4; i++) CHECK(cut(compiled[0], functions[i], "\n}\n"));
    CHECK(strcmp(compiled[0], compiled[1]) == 0);
    CHECK(cut(compiled[0], "fog_start: f32,", "fog_at_camera: f32,")); // CogScene's
    // The var of lit and of unlit, which every variant declares.
    if (strstr(call, "out_of_fog")) CHECK(cut(compiled[0], "out_of_fog: f32", "\n"));
    CHECK(!strstr(compiled[0], "fog") && !strstr(compiled[0], "FOG"));
}

static void compiling(void) {
    compile_shader = cog_gfx_hooks.shader_compile;
    cog_gfx_hooks.shader_compile = keep_text;
    make_scene_clearing_to((cog_color){});
    check_text(lit_wgsl, "(1.0 - saturate(material.out_of_fog))");
    check_text(unlit_wgsl, "(1.0 - saturate(out_of_fog))");
    check_text(sprite_wgsl, "return cog_fog_mix(sample * in.color, in.fog);");
    check_text(text_wgsl, "return cog_fog_mix(color, glyph.fog);");
    cog_gfx_hooks.shader_compile = compile_shader;
}

BODY(compiling)

TEST_CHILD(compiles_without_fog) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_compiling);
}

TEST(without_fog_lit_unlit_sprites_and_texts_compile_to_the_text_that_they_would_if_there_were_none) {
    struct test_child child;
    SPAWN(compiles_without_fog, &child);
    check_child(&child);
}

// ---- by which variant

// Tests the flags of shadows, of fog and of fading alone.
#define WGSL                                                                                                           \
    "#include cog:wgsl/fade\n"                                                                                         \
    "#include cog:wgsl/fog\n"                                                                                          \
    "#include cog:wgsl/lighting\n"                                                                                     \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"                                                    \
    "struct Out { @builtin(position) position: vec4f, @location(0) @interpolate(flat) i: u32 }\n"                      \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"                           \
    "    return Out(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"                               \
    "}\n"                                                                                                              \
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"                                                         \
    "    cog_fade(in.i, in.position.xy);\n"                                                                            \
    "    return cog_fog(vec4f(cog_shadow(0u, vec3f(0.0), vec3f(0.0))), vec3f(0.0));\n"                                 \
    "}\n"

static const char own_wgsl[] = WGSL;
// Broken in fog, where it reads shadows in fog, and with either.
static const char foggy_failing_wgsl[] = WGSL "//#if IS_FOGGED\nfn\n//#endif\n";
static const char both_failing_wgsl[] = WGSL "//#if IS_FOGGED & IS_SHADOWED\nfn\n//#endif\n";
static const char either_failing_wgsl[] = WGSL "//#if IS_FOGGED | IS_SHADOWED\nfn\n//#endif\n";
// Broken where it reads shadows, and where it does with no fog.
static const char shadowed_failing_wgsl[] = WGSL "//#if IS_SHADOWED\nfn\n//#endif\n";
// Broken in fog by height.
static const char height_failing_wgsl[] = WGSL "//#if IS_FOGGED_BY_HEIGHT\nfn\n//#endif\n";
static const char clear_failing_wgsl[] = WGSL "//#if IS_SHADOWED & !IS_FOGGED\nfn\n//#endif\n";

constexpr uint8_t shadowed = SCENE_SHADOWED, fogged = SCENE_FOGGED, both = SCENE_SHADOWED | SCENE_FOGGED,
                  by_height = SCENE_FOGGED | SCENE_FOGGED_BY_HEIGHT;

// Checks that pass drew entity by shader's variant of effects, and the fading one where is_fading.
#define CHECK_DRAWN_IN(pass, entity, shader, is_fading_, effects_)                                                     \
    CHECK_EQ_UINT(scene_variant_get((shader), &(scene_variant_traits){.layout = &(cog_mesh_layout){},                  \
                                                                      .is_fading = (is_fading_),                       \
                                                                      .effects = (effects_)}).id,                      \
                  find_shader_in((pass), (entity)))
#define CHECK_DRAWN(entity, shader, is_fading, effects)                                                                \
    CHECK_DRAWN_IN(passes_drawn(1), entity, shader, is_fading, effects)

static cog_material make_blended(cog_gfx_shader shader, cog_gfx_blend blend) {
    return scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = shader, .blend = blend, .no_depth_write = true});
}

static void set_fog(cog_entity camera, const cog_fog *fog) {
    put(scene_world, camera, scene_api->fog_component(), fog);
}

static void changing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    cog_fog fog = scene_api->get_default_fog();
    const cog_gfx_shader shader = make_shader(own_wgsl);
    const cog_entity drawn = square((cog_entity){}, 0, 0, make_material(shader));
    CHECK(step_until_shader_ready(shader) && draw_settled());
    CHECK_DRAWN(drawn, shader, false, 0);

    // As fog comes on it is drawn without until its variant is ready.
    set_fog(scene_camera, &fog);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, 0);
    CHECK(draw_settled());
    CHECK_DRAWN(drawn, shader, false, fogged);

    // No number of it makes another, and one that hides nothing is a fog all the same.
    const uint64_t made = scene_pipelines_made();
    fog = (cog_fog){.form = COG_FOG_LINEAR, .half_distance = 3, .start = 1, .color = {1, 2, 3, 4}, .level = 5};
    set_fog(scene_camera, &fog);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, fogged);

    // As a light first asks for shadows it keeps its fog, and only what it is to end with is made.
    add_asking_light(COG_LIGHT_SPOT, false);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, fogged);
    CHECK(draw_settled());
    CHECK_DRAWN(drawn, shader, false, both);
    CHECK_EQ_UINT(made + 1, scene_pipelines_made());

    // As fog goes the one in fog stands in, which hides nothing now, so that it does not vanish.
    set_fog(scene_camera, nullptr);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, both);
    CHECK(draw_settled());
    CHECK_DRAWN(drawn, shader, false, shadowed);

    // As fog comes on again over what fades, and was never in fog, it keeps its shadow and its fade.
    const cog_gfx_shader late_shader = make_shader(own_wgsl);
    const cog_entity late = square((cog_entity){}, 100, 0, make_material(late_shader));
    CHECK(step_until_shader_ready(late_shader) && draw_settled());
    put(scene_world, late, scene_api->smallest_size_component(), &(cog_smallest_size){150});
    CHECK(platform_api->test_step() && draw_settled());
    CHECK_DRAWN(late, late_shader, true, shadowed);
    set_fog(scene_camera, &fog);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(late, late_shader, true, shadowed);
    CHECK(draw_settled());
    CHECK_DRAWN(late, late_shader, true, both);
}

BODY(changing)

TEST_CHILD(changes_fog) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_changing);
}

TEST(as_fog_comes_and_goes_beside_shadows_and_a_fade_a_thing_is_drawn_by_the_best_variant_it_has) {
    struct test_child child;
    SPAWN(changes_fog, &child);
    check_child(&child);
}

static void failing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    add_asking_light(COG_LIGHT_SPOT, false);
    const cog_gfx_shader foggy = make_shader(foggy_failing_wgsl), with_both = make_shader(both_failing_wgsl),
                         either = make_shader(either_failing_wgsl), clear = make_shader(clear_failing_wgsl);
    const cog_entity in_clear = square((cog_entity){}, 0, 50, make_material(clear));
    const cog_entity drawn[] = {square((cog_entity){}, -100, 0, make_material(foggy)),
                                square((cog_entity){}, 0, 0, make_material(with_both)),
                                square((cog_entity){}, 100, 0, make_material(either))};
    CHECK(step_until_shader_ready(foggy) && step_until_shader_ready(with_both) &&
          step_until_shader_ready(either) && step_until_shader_ready(clear));
    CHECK(draw_settled() && draw_settled());
    CHECK_DRAWN(drawn[1], with_both, false, shadowed);
    // Where there is no fog none in it is asked for, though that would not fail.
    CHECK_DRAWN(in_clear, clear, false, 0);
    const cog_fog fog = scene_api->get_default_fog();
    set_fog(scene_camera, &fog);
    // The one of both, then, as it failed, that of fog alone, then that of shadows alone and the plain one.
    for (int i = 0; i < 4; i++) {
        CHECK(platform_api->test_step() && step_until_variants_ready());
        for (int k = 0; k < 3; k++) CHECK(find_shader_in(passes_drawn(1), drawn[k]));
    }
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn[0], foggy, false, shadowed);
    CHECK_DRAWN(drawn[1], with_both, false, fogged); // though it has each alone
    CHECK_DRAWN(drawn[2], either, false, 0);

    // What was only ever drawn in fog and without shadows stands in as fog goes, until the plain one is ready.
    const cog_gfx_shader late_shader = make_shader(shadowed_failing_wgsl);
    const cog_entity late = square((cog_entity){}, 0, -50, make_material(late_shader));
    CHECK(step_until_shader_ready(late_shader));
    for (int i = 0; i < 3; i++) CHECK(draw_settled());
    CHECK_DRAWN(late, late_shader, false, fogged);
    set_fog(scene_camera, nullptr);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(late, late_shader, false, fogged);
    CHECK(draw_settled() && draw_settled());
    CHECK_DRAWN(late, late_shader, false, 0);
}

BODY(failing)

TEST_CHILD(fails_in_fog) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_failing);
}

TEST(what_fails_in_fog_is_drawn_by_the_first_that_does_not_fog_before_shadows_and_what_it_lacks_is_logged_once) {
    struct test_child child;
    SPAWN(fails_in_fog, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_UINT(1, count_lines(child.output, "with IS_SHADOWED and IS_FOGGED, so it is drawn without fog\n"));
    // The one that fails with both, and the late one.
    CHECK_EQ_UINT(2, count_lines(child.output, "with IS_SHADOWED and IS_FOGGED, so it is drawn without shadows\n"));
    // The two that failed with shadows alone before there was fog.
    CHECK_EQ_UINT(2, count_lines(child.output, "with IS_SHADOWED, so it is drawn without shadows\n"));
    CHECK_EQ_UINT(1, count_lines(child.output,
                                 "with IS_SHADOWED and IS_FOGGED, so it is drawn without shadows and fog\n"));
}

static cog_entity clear_camera; // without fog

// The scene's camera's color and depth passes, one of its matrices, and the color pass of the camera without fog.
static void draw_four_passes(void *, cog_gfx_texture target) {
    static cog_gfx_texture depth;
    if (!depth.id)
        depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {target_width, target_height},
                                                                .render_target = true});
    scene_api->update(scene);
    cog_scene_pass pass = {.name = "color", .camera = scene_camera, .targets.color[0] = {.texture = target}};
    scene_api->draw(scene, &pass);
    scene_api->draw(scene, &(cog_scene_pass){.name = "depth", .camera = scene_camera,
                                             .targets.depth = {.texture = depth, .clear = {1}}});
    pass.camera = (cog_entity){};
    pass.view = cog_mat4_identity();
    pass.projection = cog_mat4_ortho(-320, 320, -100, 100, -1000, 1000);
    scene_api->draw(scene, &pass);
    pass.camera = clear_camera;
    scene_api->draw(scene, &pass);
}

static void passing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    const cog_fog fog = scene_api->get_default_fog();
    set_fog(scene_camera, &fog);
    clear_camera = make_entity((const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                               (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {1, 1, 1}},
                                                     &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC}}, 2);
    const cog_gfx_shader shader = make_shader(own_wgsl);
    const cog_entity drawn = square((cog_entity){}, 0, 0, make_material(shader));
    cog_entity blended[COG_GFX_BLEND_MULTIPLY + 1];
    for (uint32_t i = COG_GFX_BLEND_ALPHA; i <= COG_GFX_BLEND_MULTIPLY; i++)
        blended[i] = square((cog_entity){}, 0, 0, make_blended(shader, (cog_gfx_blend)i));
    const char *const feature = "NO_FOG";
    const cog_entity unfogged = square((cog_entity){}, 0, 0, scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ADD,
                                                          .no_depth_write = true, .features = &feature,
                                                          .feature_count = 1}));
    CHECK(step_until_shader_ready(shader) && draw_settled());
    const scene_inspected_pass *passes = passes_drawn(4);
    CHECK_DRAWN_IN(&passes[0], drawn, shader, false, fogged);
    for (int i = 1; i < 4; i++) CHECK_DRAWN_IN(&passes[i], drawn, shader, false, 0);

    // How a material blends is told in fog alone, by a variant for each way but alpha's, which has that of none.
    CHECK_EQ_UINT(find_shader_in(&passes[0], drawn), find_shader_in(&passes[0], blended[COG_GFX_BLEND_ALPHA]));
    for (uint32_t i = COG_GFX_BLEND_ALPHA; i <= COG_GFX_BLEND_MULTIPLY; i++) {
        CHECK_EQ_UINT(shader.id, find_shader_in(&passes[3], blended[i]));
        for (uint32_t k = COG_GFX_BLEND_ALPHA; k < i; k++)
            CHECK(find_shader_in(&passes[0], blended[i]) != find_shader_in(&passes[0], blended[k]));
    }

    // With NO_FOG a material has one variant for every pass, which has neither fog's flags nor its blending's.
    const cog_gfx_shader plain = scene_variant_get(shader, &(scene_variant_traits){
                                                               .layout = &(cog_mesh_layout){},
                                                               .features = (const char *const[]){"NO_FOG"},
                                                               .feature_count = 1});
    for (int i = 0; i < 4; i += 3) CHECK_EQ_UINT(plain.id, find_shader_in(&passes[i], unfogged));
}

BODY(passing)

TEST_CHILD(draws_passes) {
    test_register_headless();
    test_get_apis();
    platform_api->on_render(draw_four_passes, nullptr);
    run_offscreen(body_passing);
}

TEST(only_a_pass_of_a_camera_with_fog_is_fogged_not_depth_nor_one_of_its_own_matrices_and_it_alone_tells_of_blending) {
    struct test_child child;
    SPAWN(draws_passes, &child);
    check_child(&child);
}

// ---- by pixels

static cog_gfx_texture make_target(uint32_t layers, uint32_t samples) {
    return gfx_api->texture_create(core_api->new_resource_id(),
                                   &(cog_gfx_texture_desc){.type = layers > 1 ? COG_GFX_TEXTURE_2D_ARRAY
                                                                              : COG_GFX_TEXTURE_2D,
                                                           .format = COG_GFX_FORMAT_BGRA8_SRGB,
                                                           .size = {target_width, target_height},
                                                           .layers = layers,
                                                           .samples = samples,
                                                           .render_target = true});
}

static uint8_t picture[target_width * target_height * 4];

// Checks that picture holds rgb, linear, at place, in the world, as camera sees it.
static void check_color(cog_entity camera, cog_vec3 place, cog_vec3 rgb) {
    cog_vec2 pixel;
    CHECK(scene_api->camera_get_target_pixel(scene, camera, place, &pixel));
    const uint8_t *is = pixel_in(picture, (int32_t)pixel.x, (int32_t)pixel.y);
    const uint8_t expected[] = {srgb_byte(rgb.z), srgb_byte(rgb.y), srgb_byte(rgb.x), 255};
    char message[128];
    snprintf(message, sizeof message, "(%g, %g, %g) reads (%u, %u, %u), not (%u, %u, %u)", (double)place.x,
             (double)place.y, (double)place.z, is[2], is[1], is[0], expected[2], expected[1], expected[0]);
    CHECK(test_check(probe_near(is, expected, 2), __FILE__, __LINE__, message));
}

// A square that faces the world's +Z, size a side, at place.
static void add_square_at(cog_vec3 place, float size, cog_material material) {
    const cog_transform transform = {place, cog_quat_identity(), {size, size, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&transform, &mesh, &material}, 3);
}

static cog_material make_colored(const char *shader, const char *var, float value) {
    const cog_material material = make_material(gfx_api->shader_get(shader));
    scene_api->material_set_var(material, "base_color", (float[]){0, 0, 0, 1}, 4);
    if (var) scene_api->material_set_var(material, var, (float[]){value, value, value}, 3);
    return material;
}

// Draws by the variants that the next render asks for.
static bool draw_picture(void) {
    return platform_api->test_step() && settle_variants() && read_whole_target(picture);
}

// Where the camera stands, and the squares around it: to its sides, where they are 1.41 times as far as they are deep,
// and right before it. Half is hidden at 100 m.
static const cog_vec3 eye = {30, 5, 20};
static const struct {
    cog_vec3 way;
    float metres;
} squares[] = {{{-.70710678f, 0, -.70710678f}, 50}, {{0, 0, -1}, 100}, {{.70710678f, 0, -.70710678f}, 200}};

static cog_vec3 get_square_place(int i) {
    return cog_vec3_add(eye, cog_vec3_scale(squares[i].way, squares[i].metres));
}

// Checks that fog, set on the scene's camera, hides so much of each square, black in it, of the three.
static void check_hidden(cog_fog fog, float near, float middle, float far) {
    const float hidden[] = {near, middle, far};
    set_fog(scene_camera, &fog);
    CHECK(draw_picture());
    for (int i = 0; i < 3; i++)
        check_color(scene_camera, get_square_place(i), (cog_vec3){hidden[i], hidden[i], hidden[i]});
}

static void place_camera(cog_entity entity, cog_vec3 scale, cog_camera camera) {
    *transform_of(scene_world, entity) = (cog_transform){eye, cog_quat_identity(), scale};
    *(cog_camera *)ecs_api->entity_write(scene_world, entity, scene_api->camera_component()) = camera;
}

static void fogging(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    place_camera(scene_camera, (cog_vec3){1, 1, 1}, (cog_camera){});
    const cog_material black = make_colored("cog:shaders/unlit", nullptr, 0),
                       glowing = make_colored("cog:shaders/lit", "emissive", 1);
    for (int i = 0; i < 3; i++) add_square_at(get_square_place(i), squares[i].metres * .2f, black);
    const cog_vec3 glowing_place = {eye.x, eye.y + 30, eye.z - 95.393920f}; // 100 m away
    add_square_at(glowing_place, 20, glowing);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/lit")));
    const cog_color white = {255, 255, 255, 0}; // whose alpha counts for nothing
    const cog_fog squared = {.half_distance = 100, .most_cover = 1, .color = white};
    cog_fog fog = squared;
    check_hidden(fog, .1591036f, .5f, .9375f); // 1 less 2 to the power of -1/4, -1 and -4
    const uint64_t made = scene_pipelines_made();
    fog.form = COG_FOG_EXPONENTIAL;
    check_hidden(fog, .2928932f, .5f, .75f);
    fog.form = COG_FOG_LINEAR;
    check_hidden(fog, .25f, .5f, 1);
    fog.start = 60;
    check_hidden(fog, 0, .5f, 1);
    fog.most_cover = .5f;
    check_hidden(fog, 0, .25f, .5f);
    check_hidden((cog_fog){}, 0, 0, 0);

    // What glows fades too, into a fog of another colour, mixed linear.
    fog = squared;
    fog.color = (cog_color){255, 0, 0, 255};
    set_fog(scene_camera, &fog);
    CHECK(draw_picture());
    check_color(scene_camera, glowing_place, (cog_vec3){1, .5f, .5f});
    check_color(scene_camera, get_square_place(1), (cog_vec3){.5f, 0, 0});
    CHECK_EQ_UINT(made, scene_pipelines_made());

    // Along the view of an orthographic camera, whatever its scale, and from its own place, not its near plane.
    const cog_vec3 behind = {eye.x, eye.y - 60, eye.z + 50};
    add_square_at(behind, 40, make_colored("cog:shaders/lit", "emissive", .5f));
    place_camera(scene_camera, (cog_vec3){2, 2, 2}, (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC});
    fog = squared;
    fog.form = COG_FOG_LINEAR;
    check_hidden(fog, .1767767f, .5f, .7071068f);
    check_color(scene_camera, behind, (cog_vec3){.5f, .5f, .5f});
}

BODY(fogging)

TEST_CHILD(draws_in_fog) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_fogging);
}

TEST(half_is_hidden_at_half_distance_by_each_form_and_the_rest_as_its_numbers_say) {
    struct test_child child;
    SPAWN(draws_in_fog, &child);
    check_child(&child);
}

static const cog_gfx_text_style size_32 = {.size = 32, .markup = true};

// The middle of the only glyph of string, in its text's entity, in the default font.
static cog_vec2 get_glyph_middle(const char *string) {
    cog_gfx_text_glyph glyph = {};
    gfx_api->font_layout_text(gfx_api->font_get("cog:fonts/default"), string, &size_32, &glyph, 1);
    return (cog_vec2){glyph.rect.x + glyph.rect.w / 2, glyph.rect.y + glyph.rect.h / 2};
}

// A text of the one glyph of string in color, its middle at place, turned and scaled as transform says.
static cog_entity add_glyph(const char *string, cog_color color, cog_transform transform) {
    const cog_vec2 middle = get_glyph_middle(string);
    const cog_vec3 scaled = {middle.x * transform.scale.x, middle.y * transform.scale.y, 0};
    transform.position = cog_vec3_sub(transform.position, cog_quat_rotate(transform.rotation, scaled));
    const cog_text text = {gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                                string, &size_32), color};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
                       (const void *const[]){&transform, &text}, 2);
}

static cog_entity add_white_sprite(cog_vec2 size, cog_color color, cog_transform transform) {
    const cog_sprite sprite = {gfx_api->sprite_get("cog:sprites/white"), size, color};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                       (const void *const[]){&transform, &sprite}, 2);
}

// Steps until what sprites and texts are drawn with is ready.
static bool settle_sprites_and_texts(void) {
    return settle_id("cog:fonts/default") && settle_sprite(gfx_api->sprite_get("cog:sprites/white")) &&
           settle_shader(gfx_api->shader_get("cog:shaders/text"));
}

// What is drawn by each way to blend, half clear, 100 m in front of an orthographic camera, over the clear colour.
static const cog_color behind_all = {90, 140, 60, 255}, half_clear = {200, 100, 50, 128},
                       fog_color = {60, 120, 220, 255};
enum { UNLIT, LIT, SPRITE, LETTER, ICON, KIND_COUNT };

static cog_vec3 get_blended_place(int kind, int blend) {
    return (cog_vec3){-240.5f + 120 * (float)kind, 75.5f - 50 * (float)(blend - COG_GFX_BLEND_ALPHA), -100};
}

static cog_vec3 make_linear(cog_color color) {
    return (cog_vec3){scene_linear(color.r), scene_linear(color.g), scene_linear(color.b)};
}

static void add_blended(int kind, cog_gfx_blend blend) {
    const cog_transform transform = {get_blended_place(kind, blend), cog_quat_identity(), {1, 1, 1}};
    const cog_vec3 color = make_linear(half_clear);
    static const char *const shaders[] = {"cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/sprite",
                                          "cog:shaders/text", "cog:shaders/text"};
    const cog_material material = make_blended(gfx_api->shader_get(shaders[kind]), blend);
    if (kind == UNLIT || kind == LIT) {
        const float alpha = half_clear.a / 255.f;
        const bool glows = kind == LIT;
        scene_api->material_set_var(material, "base_color", glows ? (float[]){0, 0, 0, alpha}
                                                                  : (float[]){color.x, color.y, color.z, alpha}, 4);
        if (glows) scene_api->material_set_var(material, "emissive", (float[]){color.x, color.y, color.z}, 3);
        add_square_at(transform.position, 20, material);
        return;
    }
    const cog_entity entity =
        kind == SPRITE ? add_white_sprite((cog_vec2){20, 20}, half_clear, transform)
                       : add_glyph(kind == LETTER ? "H" : "\\i{white}", half_clear, transform);
    put(scene_world, entity, scene_api->material_component(), &material);
}

// What color, linear, drawn by blend in so much fog, leaves of behind, by what each way does: covers it by alpha, adds
// to it or multiplies it.
static float blend_channel(cog_gfx_blend blend, float color, float fog_channel, float fog, float behind) {
    const float alpha = half_clear.a / 255.f, clear = 1 - fog;
    switch (blend) {
    case COG_GFX_BLEND_PREMULTIPLIED:
        return fminf(color * clear + fog_channel * alpha * fog + behind * (1 - alpha), 1);
    case COG_GFX_BLEND_ADD: return fminf(color * clear * alpha + behind, 1);
    case COG_GFX_BLEND_MULTIPLY: return (color * clear + fog) * behind;
    default: return (color * clear + fog_channel * fog) * alpha + behind * (1 - alpha);
    }
}

static void check_blended(float fog) {
    CHECK(draw_picture());
    const cog_vec3 behind = make_linear(behind_all), of_fog = make_linear(fog_color);
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        // An icon is in its own colours, white, at its text's alpha.
        const cog_vec3 color = kind == ICON ? (cog_vec3){1, 1, 1} : make_linear(half_clear);
        for (int i = COG_GFX_BLEND_ALPHA; i <= COG_GFX_BLEND_MULTIPLY; i++) {
            const cog_gfx_blend blend = (cog_gfx_blend)i;
            check_color(scene_camera, get_blended_place(kind, i),
                        (cog_vec3){blend_channel(blend, color.x, of_fog.x, fog, behind.x),
                                   blend_channel(blend, color.y, of_fog.y, fog, behind.y),
                                   blend_channel(blend, color.z, of_fog.z, fog, behind.z)});
        }
    }
}

static void blending(void) {
    make_scene_clearing_to(behind_all);
    gfx_api->icon_register("white", gfx_api->sprite_get("cog:sprites/white"));
    for (int kind = 0; kind < KIND_COUNT; kind++)
        for (int i = COG_GFX_BLEND_ALPHA; i <= COG_GFX_BLEND_MULTIPLY; i++) add_blended(kind, (cog_gfx_blend)i);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/lit")) && settle_sprites_and_texts());
    check_blended(0);
    cog_fog fog = {.form = COG_FOG_LINEAR, .half_distance = 100, .most_cover = 1, .color = fog_color,
                   .keep_clear_color = true};
    set_fog(scene_camera, &fog);
    check_blended(.5f);
    fog.half_distance = 50;
    set_fog(scene_camera, &fog);
    check_blended(1);
}

BODY(blending)

TEST_CHILD(blends_in_fog) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_blending);
}

TEST(in_fog_what_covers_goes_to_its_colour_what_adds_to_nothing_and_what_multiplies_to_white_on_all_that_is_drawn) {
    struct test_child child;
    SPAWN(blends_in_fog, &child);
    check_child(&child);
}

static void leaning(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Each leans far back, its lower edge before the camera and its upper one past 200 m, where all is hidden.
    const cog_quat lean = cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -1.4f);
    const cog_vec3 sprite_place = {-100.5f, .5f, -150}, letter_place = {100.5f, .5f, -150};
    const cog_color black = {0, 0, 0, 255};
    add_white_sprite((cog_vec2){100, 400}, black, (cog_transform){sprite_place, lean, {1, 1, 1}});
    add_glyph("H", black, (cog_transform){letter_place, lean, {4, 20, 1}});
    set_fog(scene_camera, &(cog_fog){.form = COG_FOG_LINEAR, .half_distance = 100, .most_cover = 1,
                                     .color = {255, 255, 255, 255}, .keep_clear_color = true});
    CHECK(settle_sprites_and_texts() && draw_picture());
    // Half way from none to all, where by its own 150 m it would be 3 quarters.
    check_color(scene_camera, sprite_place, (cog_vec3){.5f, .5f, .5f});
    check_color(scene_camera, letter_place, (cog_vec3){.5f, .5f, .5f});
}

BODY(leaning)

TEST_CHILD(draws_leaning) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_leaning);
}

TEST(a_sprite_and_a_letter_take_the_fog_of_their_corners) {
    struct test_child child;
    SPAWN(draws_leaning, &child);
    check_child(&child);
}

// A material of shader with the feature NO_FOG, drawn by alpha and writing no depth, as sprites and texts are.
static cog_material make_unfogged(cog_gfx_shader shader) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA,
                                                           .no_depth_write = true,
                                                           .features = (const char *const[]){"NO_FOG"},
                                                           .feature_count = 1});
}

// Squares in rows of unlit and of lit, green, each given its colour in a way of its own, then a sprite and a letter.
enum { BY_VAR, BY_DATA, BY_BUFFER, WAY_COUNT };

static cog_vec3 get_sparing_place(int row, int column) {
    return (cog_vec3){-100.5f + 60 * (float)column, 60.5f - 40 * (float)row, -100};
}

// Checks that so much of each way's square is hidden, in both rows, by a white fog.
static void check_spared(const float hidden[WAY_COUNT]) {
    CHECK(draw_picture());
    for (int row = 0; row < 2; row++)
        for (int way = 0; way < WAY_COUNT; way++)
            check_color(scene_camera, get_sparing_place(row, way), (cog_vec3){hidden[way], 1, hidden[way]});
}

static void sparing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // As a game has them that knows of no fog: unlit's 16 bytes, and lit's 48 with zeros at their end.
    const float unlit_green[4] = {0, 1, 0, 1}, lit_green[12] = {0, 0, 0, 1, 0, 1, 0, 0, 1};
    const cog_bytes data[] = {COG_BYTES(unlit_green), COG_BYTES(lit_green)};
    const cog_gfx_shader shaders[] = {gfx_api->shader_get("cog:shaders/unlit"), gfx_api->shader_get("cog:shaders/lit")};
    cog_material materials[2][WAY_COUNT];
    for (int row = 0; row < 2; row++) {
        for (int way = 0; way < WAY_COUNT; way++) {
            materials[row][way] = make_material(shaders[row]);
            add_square_at(get_sparing_place(row, way), 20, materials[row][way]);
        }
        scene_api->material_set_var(materials[row][BY_VAR], "base_color", row ? lit_green : unlit_green, 4);
        if (row) scene_api->material_set_var(materials[row][BY_VAR], "emissive", &lit_green[4], 3);
        scene_api->material_set_binding(materials[row][BY_DATA], "material", (cog_gfx_bind){.data = data[row]});
        const cog_gfx_buffer buffer =
            gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, data[row]);
        scene_api->material_set_binding(materials[row][BY_BUFFER], "material", (cog_gfx_bind){.buffer = buffer});
    }
    const cog_color green = {0, 255, 0, 255};
    const cog_material no_fog[] = {make_unfogged(gfx_api->shader_get("cog:shaders/sprite")),
                                   make_unfogged(gfx_api->shader_get("cog:shaders/text"))};
    const cog_vec3 places[] = {get_sparing_place(2, 0), get_sparing_place(2, 1)};
    const cog_entity unfogged[] = {
        add_white_sprite((cog_vec2){20, 20}, green, (cog_transform){places[0], cog_quat_identity(), {1, 1, 1}}),
        add_glyph("H", green, (cog_transform){places[1], cog_quat_identity(), {1, 1, 1}})};
    for (int i = 0; i < 2; i++) put(scene_world, unfogged[i], scene_api->material_component(), &no_fog[i]);
    CHECK(settle_shader(shaders[0]) && settle_shader(shaders[1]) && settle_sprites_and_texts());
    check_spared((const float[WAY_COUNT]){});

    // What never set it takes all.
    set_fog(scene_camera, &(cog_fog){.form = COG_FOG_LINEAR, .half_distance = 50, .most_cover = 1,
                                     .color = {255, 255, 255, 255}});
    check_spared((const float[WAY_COUNT]){1, 1, 1});
    for (int i = 0; i < 2; i++) check_color(scene_camera, places[i], (cog_vec3){0, 1, 0});

    // It changes as the game runs, outside its range it is the nearest in it, and nothing is made for it.
    const uint64_t made = scene_pipelines_made();
    const struct {
        float value, hidden;
    } steps[] = {{.5f, .5f}, {1, 0}, {7, 0}, {-1, 1}};
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        for (int row = 0; row < 2; row++)
            for (int way = BY_VAR; way <= BY_DATA; way++)
                scene_api->material_set_var(materials[row][way], "out_of_fog", &steps[i].value, 1);
        check_spared((const float[WAY_COUNT]){steps[i].hidden, steps[i].hidden, 1});
    }
    CHECK_EQ_UINT(made, scene_pipelines_made());
}

BODY(sparing)

TEST_CHILD(draws_spared) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sparing);
}

TEST(out_of_fog_spares_lit_and_unlit_by_so_much_none_where_it_was_never_set_and_no_fog_spares_a_sprite_and_a_letter) {
    struct test_child child;
    SPAWN(draws_spared, &child);
    check_child(&child);
}

static void sharing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_entity left = scene_camera,
                     right = make_entity((const cog_component[]){scene_api->transform_component(),
                                                                 scene_api->camera_component()},
                                         (const void *const[]){&(cog_transform){}, &(cog_camera){}}, 2);
    place_camera(left, (cog_vec3){1, 1, 1},
                 (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .viewport = {0, 0, .5f, 1}});
    place_camera(right, (cog_vec3){1, 1, 1},
                 (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .viewport = {.5f, 0, .5f, 1}, .order = 1});
    const cog_vec3 place = {eye.x, eye.y, eye.z - 100};
    add_square_at(place, 50, make_colored("cog:shaders/lit", "emissive", .5f));
    const cog_color blue = {0, 0, 255, 255};
    scene_api->debug_line(scene, (cog_vec3){eye.x - 50, eye.y + 40.5f, place.z},
                          (cog_vec3){eye.x + 50, eye.y + 40.5f, place.z}, blue, 1000);
    set_fog(left, &(cog_fog){.half_distance = 100, .most_cover = 1, .color = {255, 255, 255, 255}});
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/lit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/debug")) && draw_picture());
    check_color(left, place, (cog_vec3){.75f, .75f, .75f});
    check_color(right, place, (cog_vec3){.5f, .5f, .5f});
    check_color(left, (cog_vec3){eye.x, eye.y + 40.5f, place.z}, (cog_vec3){0, 0, 1});
}

BODY(sharing)

TEST_CHILD(draws_two_cameras) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sharing);
}

TEST(of_two_cameras_over_one_world_the_one_with_fog_alone_shows_it_and_its_debug_shapes_have_none) {
    struct test_child child;
    SPAWN(draws_two_cameras, &child);
    check_child(&child);
}

// ---- by height

// How thick fog that halves every thinning metres above its level is in the mean, of full, on a way from height start
// to height end above that, exactly: the integral of it over what the way climbs.
static double find_mean_thickness(double start, double end, double thinning) {
    const double fall = log(2) / thinning;
    if (fabs(end - start) < 1e-6) return exp(-fall * fmax((start + end) / 2, 0));
    const double below = fmin(end, 0) - fmin(start, 0),
                 above = expm1(-fall * fmax(start, 0)) - expm1(-fall * fmax(end, 0));
    return (below + above / fall) / (end - start);
}

TEST(the_sum_of_fog_by_height_is_exact_for_every_way_and_has_no_step_as_it_turns_level_or_passes_the_level) {
    static const float heights[] = {-3000, -40, -1, -.001f, 0, .001f, 1, 40, 3000}, thinnings[] = {1, 25, 1000},
                       slopes[] = {-1.5707963f, -.5f, -.01f, -1e-4f, -1e-6f, 0, 1e-6f, 1e-4f, .01f, .5f, 1.5707963f},
                       fars[] = {1, 100, 3000}, levels[] = {0, -50, 800};
    for (int i = 0; i < 9 * 3 * 11 * 3 * 3; i++) {
        const float above = heights[i % 9], thinning = thinnings[i / 9 % 3], slope = slopes[i / 27 % 11],
                    far = fars[i / 297 % 3], level = levels[i / 891];
        const cog_vec3 place = {7, level + above, -3};
        const cog_mat4 view = cog_mat4_invert(
            cog_mat4_trs(place, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, slope), (cog_vec3){1, 1, 1}));
        // Hides so much of the far plane as the fog is thick on the way there.
        const cog_fog fog = {COG_FOG_LINEAR, far / 2, 0, 1, {255, 255, 255, 255}, level, thinning};
        const scene_fog_numbers numbers = scene_make_fog_numbers(&fog, &(cog_camera){.far_plane = far}, &view, place);
        const double start = (double)place.y - (double)level, end = start + (double)far * sin((double)slope);
        const float hidden = scene_make_fogged_background(&numbers, &view, place, (cog_vec4){}).x;
        if (fabs((double)hidden - find_mean_thickness(start, end, (double)thinning)) > .001)
            CHECK_EQ_FLOAT(find_mean_thickness(start, end, (double)thinning), (double)hidden, .001);
    }
}

// As fog comes to thin with height and back a thing is drawn by the other kind until its own is ready, and by neither
// where there is no fog.
static void thinning(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    cog_fog fog = scene_api->get_default_fog();
    set_fog(scene_camera, &fog);
    const cog_gfx_shader shader = make_shader(own_wgsl);
    const cog_entity drawn = square((cog_entity){}, 0, 0, make_material(shader));
    CHECK(step_until_shader_ready(shader) && draw_settled());
    fog.thinning = 25;
    set_fog(scene_camera, &fog);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, fogged);
    CHECK(draw_settled());
    CHECK_DRAWN(drawn, shader, false, by_height);
    // No change of a number makes another.
    const uint64_t made = scene_pipelines_made();
    fog.thinning = 2;
    fog.level = -30;
    set_fog(scene_camera, &fog);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, by_height);
    CHECK_EQ_UINT(made, scene_pipelines_made());

    // As a light first asks for shadows it keeps its fog by height.
    add_asking_light(COG_LIGHT_SPOT, false);
    CHECK(platform_api->test_step());
    CHECK_DRAWN(drawn, shader, false, by_height);
    CHECK(draw_settled());
    CHECK_DRAWN(drawn, shader, false, by_height | SCENE_SHADOWED);

    // What was only ever drawn in fog by height is drawn by that as its fall goes, and as all the fog does.
    for (int i = 0; i < 2; i++) {
        fog.thinning = 25;
        set_fog(scene_camera, &fog);
        const cog_gfx_shader late_shader = make_shader(own_wgsl);
        const cog_entity late = square((cog_entity){}, 100, 0, make_material(late_shader));
        CHECK(step_until_shader_ready(late_shader) && draw_settled() && draw_settled());
        CHECK_DRAWN(late, late_shader, false, by_height | SCENE_SHADOWED);
        fog.thinning = 0;
        set_fog(scene_camera, i ? nullptr : &fog);
        CHECK(platform_api->test_step());
        CHECK_DRAWN(late, late_shader, false, by_height | SCENE_SHADOWED);
        CHECK(draw_settled());
        CHECK_DRAWN(late, late_shader, false, i ? shadowed : both);
    }

    // One that fails by height is drawn in fog without.
    fog.thinning = 25;
    set_fog(scene_camera, &fog);
    const cog_gfx_shader failing_shader = make_shader(height_failing_wgsl);
    const cog_entity failing_one = square((cog_entity){}, -100, 0, make_material(failing_shader));
    CHECK(step_until_shader_ready(failing_shader));
    for (int i = 0; i < 3; i++) CHECK(draw_settled());
    CHECK_DRAWN(failing_one, failing_shader, false, both);
}

BODY(thinning)

TEST_CHILD(thins_fog) {
    test_register_headless();
    cog_shadows_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_thinning);
}

TEST(as_fog_comes_to_thin_with_height_and_back_a_thing_keeps_the_fog_it_had_until_its_variant_is_ready) {
    struct test_child child;
    SPAWN(thins_fog, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_UINT(1, count_lines(child.output, "so it is drawn without fog by height\n"));
}

// The camera that looks at fog by height: how high it is, how far up it looks, and its projection, scale and far plane.
typedef struct height_view {
    float height, slope;
    cog_camera_projection projection;
    float scale;
} height_view;

constexpr float height_far = 400;
// Half is hidden by 95 m of full fog past its start.
static const cog_fog height_fog = {COG_FOG_LINEAR, 100, 5, 1, {255, 255, 255, 255}, 10, 15};

static cog_quat get_turn(const height_view *view) {
    return cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, view->slope);
}

// How much of place view's camera has hidden in height_fog, by the exact sum from it, or, where it is orthographic,
// from right behind place on the camera's plane.
static float find_hidden(const height_view *view, cog_vec3 place) {
    const cog_vec3 ahead = cog_quat_rotate(get_turn(view), (cog_vec3){0, 0, -1}),
                   way = cog_vec3_sub(place, (cog_vec3){0, view->height, 0});
    const bool is_flat = view->projection == COG_CAMERA_ORTHOGRAPHIC;
    const float metres = is_flat ? cog_vec3_dot(way, ahead) : cog_vec3_length(way),
                climb = is_flat ? ahead.y * metres : way.y;
    const double mean = find_mean_thickness((double)(place.y - climb - height_fog.level),
                                            (double)(place.y - height_fog.level), (double)height_fog.thinning);
    const float all = 2 * (height_fog.half_distance - height_fog.start); // the metres of full fog that hide all
    return fminf(fmaxf(metres - height_fog.start, 0) * (float)mean / all, 1);
}

// Where on the far plane pixel x, y of the picture is.
static cog_vec3 find_far_place(const height_view *view, int32_t x, int32_t y) {
    const bool is_flat = view->projection == COG_CAMERA_ORTHOGRAPHIC;
    const float half = is_flat ? target_height / 2.f : height_far * tanf(cog_deg_to_rad(30)),
                metre = 2 * half / target_height * view->scale;
    const cog_vec3 place = {((float)x + .5f - target_width / 2.f) * metre,
                            (target_height / 2.f - (float)y - .5f) * metre, -height_far * view->scale};
    return cog_vec3_add(cog_quat_rotate(get_turn(view), place), (cog_vec3){0, view->height, 0});
}

// Checks each of count places, and the background at a few pixels of it, as view's camera sees them.
static void check_height_view(const height_view *view, const cog_vec3 *places, uint32_t count) {
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, view->height, 0}, get_turn(view), {view->scale, view->scale, view->scale}};
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) =
        (cog_camera){.projection = view->projection, .far_plane = height_far, .clear_color = {0, 0, 0, 255}};
    CHECK(draw_picture());
    for (uint32_t i = 0; i < count; i++) {
        const float hidden = find_hidden(view, places[i]);
        check_color(scene_camera, places[i], (cog_vec3){hidden, hidden, hidden});
    }
    static const int32_t pixels[][2] = {{3, 3}, {320, 20}, {3, 180}, {636, 196}};
    for (int i = 0; i < 4; i++) {
        const uint8_t is = pixel_in(picture, pixels[i][0], pixels[i][1])[0],
                      expected = srgb_byte(find_hidden(view, find_far_place(view, pixels[i][0], pixels[i][1])));
        if (abs(is - expected) > 2) CHECK_EQ_INT(expected, is);
    }
}

// A game's own shader, of a colour in fog, for passes of one colour target and of two, since a browser refuses a shader
// that writes fewer than its pass has, as cog's would there. Where it stands at is placed, a line of WGSL.
#define OWN_WGSL(placed, color)                                                                                        \
    "#include cog:wgsl/fog\n"                                                                                          \
    "struct Out { @builtin(position) position: vec4f, @location(0) place: vec3f }\n"                                   \
    "struct Colors { @location(0) first: vec4f, @location(1) second: vec4f }\n"                                        \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Out {\n"                           \
    "    let place = (cog_world(i) * vec4f(p, 1.0)).xyz;\n"                                                            \
    "    var position = scene.projection * scene.view * vec4f(place, 1.0);\n"                                          \
    "    " placed "\n"                                                                                                 \
    "    return Out(position, place);\n"                                                                               \
    "}\n"                                                                                                              \
    "@fragment fn fs_color(in: Out) -> Colors {\n"                                                                     \
    "    let color = " color ";\n"                                                                                     \
    "    return Colors(color, color);\n"                                                                               \
    "}\n"

// What stands in the world, and a sky on the far plane, as architecture.md has it.
#define FLAT_WGSL(color)                                                                                               \
    OWN_WGSL("", "cog_fog(vec4f(" color "), in.place)")
#define SKY_WGSL(color)                                                                                                \
    OWN_WGSL("position.z = position.w;", "cog_fog_far(vec4f(" color "), in.place - scene.camera_position)")

static void climbing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_vec3 places[] = {{-80.5f, -10, -100}, {-40.5f, 10, -100}, {.5f, 28, -100}, {40.5f, 2, -100},
                               {80.5f, 20, -100}};
    const cog_color black = {0, 0, 0, 255};
    const cog_transform upright = {{}, cog_quat_identity(), {1, 1, 1}};
    for (int i = 0; i < 3; i++)
        add_square_at(places[i], 8, make_colored(i ? "cog:shaders/unlit" : "cog:shaders/lit", nullptr, 0));
    cog_transform transform = upright;
    transform.position = places[3];
    add_white_sprite((cog_vec2){4, 4}, black, transform);
    transform.position = places[4];
    transform.scale = (cog_vec3){2, .2f, 1}; // little enough for the fog of its corners to be its middle's
    add_glyph("I", black, transform);
    set_fog(scene_camera, &height_fog);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/lit")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/fog_background")) && settle_sprites_and_texts());
    static const height_view views[] = {
        {60, -.4f, COG_CAMERA_PERSPECTIVE, 1},    // from above
        {-40, .4f, COG_CAMERA_PERSPECTIVE, 1},    // from below
        {5, 0, COG_CAMERA_PERSPECTIVE, 1},        // from inside, level
        {9.99f, -.001f, COG_CAMERA_PERSPECTIVE, 1},   // on either side of its level
        {10.01f, .001f, COG_CAMERA_PERSPECTIVE, 1},
        {60, -.4f, COG_CAMERA_ORTHOGRAPHIC, 1},
        {5, 0, COG_CAMERA_ORTHOGRAPHIC, 2},
        {60, -.4f, COG_CAMERA_PERSPECTIVE, 2},
    };
    for (uint32_t i = 0; i < sizeof views / sizeof *views; i++) check_height_view(&views[i], places, 5);

    // A sky by cog_fog_far over all of the background changes nothing, though its camera is twice as large.
    static uint8_t without[sizeof picture];
    memcpy(without, picture, sizeof without);
    const cog_gfx_shader shader = make_shader(SKY_WGSL("0.0, 0.0, 0.0, 1.0"));
    add_square_at((cog_vec3){0, -20, -150}, 2000,
                  scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = shader,
                                                                  .depth_compare = COG_GFX_COMPARE_LESS_EQUAL,
                                                                  .no_depth_write = true}));
    CHECK(settle_shader(shader) && draw_picture());
    CHECK(has_same_pixels(picture, without, 1));
}

BODY(climbing)

TEST_CHILD(draws_by_height) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_climbing);
}

TEST(fog_by_height_is_the_same_sum_on_all_that_is_drawn_and_behind_it_from_above_below_inside_and_orthographic) {
    struct test_child child;
    SPAWN(draws_by_height, &child);
    check_child(&child);
}

// Has the device refuse the background's shader.
static cog_gfx_compiled refuse_background(cog_bytes text, const cog_wgsl_reflection *reflection,
                                          cog_gfx_shader_gpu **gpu, cog_gfx_refusal *refusal) {
    if (!strstr(text.ptr, "fn vs_background(")) return compile_shader(text, reflection, gpu, refusal);
    *refusal = (cog_gfx_refusal){.why = "refused by the test"};
    *gpu = nullptr;
    return COG_GFX_COMPILE_FAILED;
}

static void standing_in(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    compile_shader = cog_gfx_hooks.shader_compile;
    cog_gfx_hooks.shader_compile = refuse_background;
    static const height_view view = {60, -.4f, COG_CAMERA_PERSPECTIVE, 2};
    set_fog(scene_camera, &height_fog);
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, view.height, 0}, get_turn(&view), {view.scale, view.scale, view.scale}};
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) =
        (cog_camera){.far_plane = height_far, .clear_color = {0, 0, 0, 255}};
    while (gfx_api->shader_get_state(gfx_api->shader_get("cog:shaders/fog_background")) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK(draw_picture());
    // As the far plane straight ahead.
    const cog_vec3 place = cog_vec3_add(
        cog_quat_rotate(get_turn(&view), (cog_vec3){0, 0, -height_far * view.scale}), (cog_vec3){0, view.height, 0});
    const uint8_t expected = srgb_byte(find_hidden(&view, place));
    CHECK(abs(pixel_in(picture, 3, 3)[0] - expected) <= 1 && abs(pixel_in(picture, 636, 196)[0] - expected) <= 1);
    cog_gfx_hooks.shader_compile = compile_shader;
}

BODY(standing_in)

TEST_CHILD(stands_in) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_standing_in);
}

TEST(where_the_background_by_height_fails_the_plain_clear_shows_in_the_fog_straight_ahead) {
    struct test_child child;
    SPAWN(stands_in, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_UINT(1, count_lines(child.output, "refused by the test"));
}

// How a pass of the camera's has its background: after what hides it, before all in a depth that it keeps, and in a
// pass of its own where there are two targets.
typedef enum background_order { AFTER_SOLID, OVER_KEPT_DEPTH, IN_ITS_OWN_PASS, ORDER_COUNT } background_order;

static background_order order;
static float kept_depth = 1; // all over the depth that is kept

static void draw_in_order(void *, cog_gfx_texture target) {
    static cog_gfx_texture second, depth;
    if (!second.id) {
        second = make_target(1, 1);
        depth = gfx_api->texture_create(core_api->new_resource_id(),
                                        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                                .size = {target_width, target_height},
                                                                .render_target = true});
    }
    scene_api->update(scene);
    cog_scene_pass pass = {.name = "color", .camera = scene_camera, .fogs_background = true,
                           .targets.color[0] = {.texture = target, .clear = {0, 0, 0, 1}},
                           .targets.depth = {.texture = depth, .clear = {1}}};
    if (order == OVER_KEPT_DEPTH) {
        pass.targets.depth.clear.x = kept_depth;
        gfx_api->pass_begin(&(cog_gfx_pass){.depth = pass.targets.depth});
        gfx_api->pass_end();
        pass.targets.depth.keep = true;
    }
    if (order == IN_ITS_OWN_PASS) pass.targets.color[1] = (cog_gfx_attachment){.texture = second};
    scene_api->draw(scene, &pass);
    probe_read(target);
}

static void ordering(void) {
    scene_inspect(true);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    *transform_of(scene_world, scene_camera) = (cog_transform){{0, 12, 0}, cog_quat_identity(), {1, 1, 1}};
    set_fog(scene_camera, &height_fog);
    // A hill, over part of all the rest; what writes its depth alone, over nothing but the background; the docs' sky,
    // and one that writes its depth, which is the far plane's; what writes none and blends none; and what blends.
    const cog_gfx_shader black = make_shader(FLAT_WGSL("0.0, 0.0, 0.0, 1.0")),
                         red = make_shader(FLAT_WGSL("1.0, 0.0, 0.0, 1.0")),
                         green = make_shader(FLAT_WGSL("0.0, 1.0, 0.0, 0.5")),
                         sky = make_shader(SKY_WGSL("0.0, 0.0, 1.0, 1.0"));
    add_square_at((cog_vec3){0, 2, -60}, 24, make_material(black));
    const cog_gfx_shader hole = make_shader("#include cog:wgsl/scene\n"
                                            "@vertex fn vs_color(@builtin(instance_index) i: u32, "
                                            "@location(0) p: vec3f) -> @builtin(position) vec4f {\n"
                                            "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
                                            "}\n");
    add_square_at((cog_vec3){-18.5f, 42, -65}, 8, make_material(hole));
    for (int i = 0; i < 2; i++)
        add_square_at(i ? (cog_vec3){45, 44, -70} : (cog_vec3){-50, 50, -80}, 40,
                      scene_api->material_create(core_api->new_resource_id(),
                                                 &(cog_material_desc){.shader = sky,
                                                                      .depth_compare = COG_GFX_COMPARE_LESS_EQUAL,
                                                                      .no_depth_write = !i}));
    add_square_at((cog_vec3){0, 30, -100}, 40,
                  scene_api->material_create(core_api->new_resource_id(),
                                             &(cog_material_desc){.shader = red, .no_depth_write = true}));
    add_square_at((cog_vec3){40, 10, -70}, 30, make_blended(green, COG_GFX_BLEND_ALPHA));
    CHECK(settle_shader(black) && settle_shader(red) && settle_shader(green) && settle_shader(sky) &&
          settle_shader(hole) &&
          settle_shader(gfx_api->shader_get("cog:shaders/fog_background")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/clear")));
    static uint8_t after[sizeof picture];
    for (int half = 0; half < 2; half++) {
        cog_camera *camera = ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component());
        *camera = (cog_camera){.far_plane = height_far, .viewport = {half * .5f, 0, half ? .5f : 1, 1}};
        for (order = AFTER_SOLID; order < ORDER_COUNT; order++) {
            CHECK(draw_picture() && draw_picture());
            // Only the hill is before it, and only where depth can tell.
            uint32_t pass_count;
            const scene_inspected_pass *passes = scene_inspection(&pass_count);
            CHECK(pass_count == 1 && passes->draw_count >= 4);
            CHECK_EQ_UINT(order == AFTER_SOLID, passes->solid_count);
            if (order == AFTER_SOLID) memcpy(after, picture, sizeof after);
            CHECK(has_same_pixels(picture, after, 0));
        }
        // All of them are there, the background thick at its foot and thin at its top.
        CHECK(pixel_in(after, 330, 198)[0] > 250 && pixel_in(after, half ? 480 : 320, 1)[0] < 200);
        for (int i = half; i < 2; i++) {
            const uint8_t *sky_pixel = pixel_in(after, half ? 588 : 212 + i * 216, 15);
            CHECK(sky_pixel[0] > sky_pixel[2] + 20);
        }
        CHECK(half == 0 || !pixel_in(after, 318, 198)[0]);
    }
    // And where the depth that is kept is before all of it.
    order = OVER_KEPT_DEPTH;
    kept_depth = .5f;
    CHECK(draw_picture());
    CHECK(pixel_in(picture, 480, 198)[0] > 250 && pixel_in(picture, 480, 1)[0] < 200);
}

BODY(ordering)

TEST_CHILD(orders_background) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(draw_in_order, nullptr);
    run_offscreen(body_ordering);
}

TEST(the_background_by_height_is_behind_all_that_is_drawn_after_what_hides_it_over_a_kept_depth_and_for_two_targets) {
    struct test_child child;
    SPAWN(orders_background, &child);
    check_child(&child);
}

// ---- the background

TEST(a_background_keeps_its_alpha_takes_most_cover_at_most_and_is_finite_for_a_camera_with_a_scale_of_0) {
    const cog_mat4 flat = {};
    // By height too, where there is none to tell, and with a far plane past all that can be squared.
    const cog_fog mist = {COG_FOG_SQUARED, 10, 0, 1, {0, 0, 255, 255}, 0, .1f};
    const cog_camera wide = {.projection = COG_CAMERA_ORTHOGRAPHIC}, deep = {.far_plane = FLT_MAX};
    CHECK_EQ_FLOAT(0, scene_make_fog_numbers(&mist, &wide, &flat, (cog_vec3){}).fall, 0);
    const cog_mat4 down = cog_mat4_invert(cog_mat4_trs(
        (cog_vec3){}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -1.5707963f), (cog_vec3){1, 1, 1}));
    const scene_fog_numbers numbers = scene_make_fog_numbers(&mist, &deep, &down, (cog_vec3){});
    CHECK(numbers.far * numbers.far < FLT_MAX);
    CHECK_EQ_FLOAT(1, scene_make_fogged_background(&numbers, &down, (cog_vec3){}, (cog_vec4){}).z, 1e-6);
    for (int form = COG_FOG_SQUARED; form <= COG_FOG_LINEAR; form++) {
        const scene_fog_numbers fog = make_numbers(
            (cog_fog){.form = (cog_fog_form)form, .half_distance = 10, .most_cover = .5f, .color = {0, 0, 255, 255}});
        const cog_vec4 color = scene_make_fogged_background(&fog, &flat, (cog_vec3){}, (cog_vec4){1, 0, 0, .25f});
        CHECK_EQ_FLOAT(.5, color.x, 1e-6);
        CHECK_EQ_FLOAT(0, color.y, 1e-6);
        CHECK_EQ_FLOAT(.5, color.z, 1e-6);
        CHECK_EQ_FLOAT(.25, color.w, 1e-6);
    }
}

static uint8_t expected_byte(float clear, float fog, float hidden) {
    return srgb_byte(clear + (fog - clear) * hidden);
}

// The colours, linear, that every background here is cleared to and that its fog has.
static const cog_color background_clear = {255, 0, 0, 255}, background_fog = {0, 0, 255, 255};

// Checks that pixel x, y of picture is that clear with so much of it hidden by that fog.
static void check_background(int32_t x, int32_t y, float hidden) {
    const uint8_t *is = pixel_in(picture, x, y);
    const uint8_t expected[] = {expected_byte(0, 1, hidden), 0, expected_byte(1, 0, hidden), 255};
    char message[128];
    snprintf(message, sizeof message, "background (%d, %d) reads (%u, %u, %u), not (%u, 0, %u)", x, y, is[2], is[1],
             is[0], expected[2], expected[0]);
    CHECK(test_check(probe_near(is, expected, 2), __FILE__, __LINE__, message));
}

constexpr float background_far = 400, slope = .5235988f; // the far plane, and how far down the camera looks, 30 degrees

// Lays the camera, scale times as large, over the land, which then runs into its far plane at the picture's middle, and
// checks that there is no line there: so much is hidden in the last row of the background and the first of the land.
static void check_horizon(float scale, cog_camera camera, cog_fog fog, float hidden) {
    camera.far_plane = background_far;
    camera.clear_color = background_clear;
    fog.most_cover = 1;
    fog.color = background_fog;
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, background_far * scale * sinf(slope), 0},
                        cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -slope), {scale, scale, scale}};
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) = camera;
    set_fog(scene_camera, &fog);
    CHECK(draw_picture());
    check_background(target_width / 2, target_height / 2 - 1, hidden);
    check_background(target_width / 2, target_height / 2, hidden);
}

static void meeting(void) {
    make_scene_clearing_to(background_clear);
    const cog_material material = make_material(gfx_api->shader_get("cog:shaders/unlit"));
    scene_api->material_set_var(material, "base_color", (float[]){1, 0, 0, 1}, 4);
    const cog_transform transform = {{}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -3.14159265f / 2),
                                     {10000, 10000, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&transform, &mesh, &material}, 3);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    // Thick, where nothing is left of either, and thin, by each form.
    check_horizon(1, (cog_camera){}, (cog_fog){.half_distance = 80}, 1);
    check_horizon(1, (cog_camera){}, (cog_fog){.half_distance = 800}, .1591036f);
    check_horizon(1, (cog_camera){}, (cog_fog){.form = COG_FOG_EXPONENTIAL, .half_distance = 800}, .2928932f);
    check_horizon(1, (cog_camera){}, (cog_fog){.form = COG_FOG_LINEAR, .half_distance = 600, .start = 200}, .25f);
    // Of a camera twice as large the far plane is twice as far, and of an orthographic one too.
    const cog_fog linear = {.form = COG_FOG_LINEAR, .half_distance = 1600};
    check_horizon(2, (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC}, linear, .25f);
    check_horizon(2, (cog_camera){}, linear, .25f);
    // The land is there, paler as it comes nearer: 462 m away in the lowest row.
    check_background(target_width / 2, target_height - 1, .1445f);
}

BODY(meeting)

TEST_CHILD(meets_background) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_meeting);
}

TEST(land_that_runs_to_the_far_plane_meets_the_background_with_no_line_in_thick_fog_and_in_thin) {
    struct test_child child;
    SPAWN(meets_background, &child);
    check_child(&child);
}

// Hides a quarter at the far plane.
static const cog_fog thin_fog = {COG_FOG_LINEAR, 2 * background_far, 0, 1, background_fog, 0, 0, false};

// Checks the pixels beside the edges of the picture's right half, and the left one's: so much hidden in each.
static void check_halves(float left, float right) {
    check_background(1, 1, left);
    check_background(target_width / 2 - 1, target_height / 2, left);
    check_background(target_width / 2, target_height / 2, right);
    check_background(target_width - 1, target_height - 1, right);
}

static void covering(void) {
    make_scene_clearing_to(background_clear);
    cog_camera half = {.far_plane = background_far, .viewport = {.5f, 0, .5f, 1}, .order = 1,
                       .clear_color = background_clear};
    const cog_entity right = make_entity((const cog_component[]){scene_api->transform_component(),
                                                                 scene_api->camera_component()},
                                         (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {1, 1, 1}},
                                                               &half}, 2);
    cog_fog fog = thin_fog;
    set_fog(right, &fog);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/clear")) && draw_picture());
    check_halves(0, .25f);
    fog.keep_clear_color = true;
    set_fog(right, &fog);
    CHECK(draw_picture());
    check_halves(0, 0);
    // One that keeps the colour that is there keeps the fog of the camera before it, and adds none.
    set_fog(right, &thin_fog);
    half.keep_color = true;
    *(cog_camera *)ecs_api->entity_write(scene_world, right, scene_api->camera_component()) = half;
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) =
        (cog_camera){.far_plane = 2 * background_far, .clear_color = background_clear};
    set_fog(scene_camera, &thin_fog);
    CHECK(draw_picture());
    check_halves(.5f, .5f);
}

BODY(covering)

TEST_CHILD(covers_viewport) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_covering);
}

TEST(the_background_takes_fog_over_its_cameras_viewport_alone_and_none_with_keep_clear_color_or_a_colour_kept) {
    struct test_child child;
    SPAWN(covers_viewport, &child);
    check_child(&child);
}

// The pass of a game's own that is drawn, its second target where it has one, and which of them is read.
static cog_scene_pass own_pass;
static bool has_second, reads_second;

// own_pass into two multisampled targets, the first of which resolves into the second layer of what is read.
static void draw_resolving(void *, cog_gfx_texture) {
    static cog_gfx_texture first, second, resolved;
    if (!first.id) {
        first = make_target(1, 4);
        second = make_target(1, 4);
        resolved = make_target(2, 1);
    }
    scene_api->update(scene);
    cog_scene_pass pass = own_pass;
    pass.targets.color[0].texture = first;
    pass.targets.color[0].resolve = resolved;
    pass.targets.color[0].layer = 1;
    pass.targets.color[1] = (cog_gfx_attachment){.texture = second};
    scene_api->draw(scene, &pass);
    if (!probe.wanted || probe.readback.id) return;
#if defined(__wasm__)
    if (cog_gfx_unread_answer_count()) return;
#endif
    probe.readback = gfx_api->read_texture(resolved, &(cog_gfx_texture_region){.layer = 1});
    probe.size = cog_gfx_target_size();
}

static void draw_own_pass(void *, cog_gfx_texture target) {
    static cog_gfx_texture second;
    if (!second.id) second = make_target(1, 1);
    scene_api->update(scene);
    own_pass.targets.color[0].texture = target;
    own_pass.targets.color[1] = (cog_gfx_attachment){.texture = has_second ? second : (cog_gfx_texture){},
                                                     .clear = {1, 0, 0, 1}};
    scene_api->draw(scene, &own_pass);
    probe_read(reads_second ? second : target);
}

static void asking(void) {
    make_scene_clearing_to((cog_color){0, 255, 0, 255}); // which a pass's own clear is not
    cog_camera *camera = ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component());
    camera->far_plane = background_far;
    set_fog(scene_camera, &thin_fog);
    own_pass = (cog_scene_pass){.name = "color", .camera = scene_camera, .targets.color[0].clear = {1, 0, 0, 1}};
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/clear")) && draw_picture());
    check_halves(0, 0);
    own_pass.fogs_background = true;
    CHECK(draw_picture());
    check_halves(.25f, .25f);

    // A pass of matrices of its own has no fog, nor a camera without one.
    own_pass.camera = (cog_entity){};
    own_pass.view = own_pass.projection = cog_mat4_identity();
    CHECK(draw_picture());
    check_halves(0, 0);
    own_pass.camera = scene_camera;
    set_fog(scene_camera, nullptr);
    CHECK(draw_picture());
    check_halves(0, 0);

    // With a viewport the rest has the pass's own clear, and so has a second target, all of it.
    set_fog(scene_camera, &thin_fog);
    camera = ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component());
    camera->viewport = (cog_rect){.5f, 0, .5f, 1};
    CHECK(draw_picture() && draw_picture());
    check_halves(0, .25f);
    has_second = true;
    CHECK(draw_picture() && draw_picture());
    check_halves(0, .25f);
    reads_second = true;
    CHECK(draw_picture());
    check_halves(0, 0);
    reads_second = false;
    platform_api->on_render(draw_resolving, nullptr);
    CHECK(draw_picture() && draw_picture());
    check_halves(0, .25f);
    platform_api->on_render(draw_own_pass, nullptr);
    CHECK(draw_picture()); // which fills the target that the next keeps
    own_pass.targets.color[0].clear = (cog_vec4){0, 1, 0, 1};
    own_pass.targets.color[0].keep = true;
    CHECK(draw_picture());
    check_halves(0, .25f);
}

BODY(asking)

TEST_CHILD(asks_for_background) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(draw_own_pass, nullptr);
    run_offscreen(body_asking);
}

TEST(a_pass_of_a_games_own_asks_for_the_background_in_fog_by_its_own_clear_over_the_viewport_in_its_first_target) {
    struct test_child child;
    SPAWN(asks_for_background, &child);
    check_child(&child);
}

// ---- the page's two shaders

// The page's sky and its material, as the files that the page says they are.
static const char *get_sky_file(const char *path) {
    static char shader[2048], material[2048];
    const bool is_shader = !strcmp(path, "shaders/sky.wgsl");
    if (!is_shader && strcmp(path, "sky.material.json") != 0) return nullptr;
    char *text = is_shader ? shader : material;
    copy_from_page("\n**A sky** is ", is_shader ? "wgsl" : "json", text);
    return text;
}

// The sky's colours on the page, and a fog of another.
static const cog_color horizon_color = {0xbc, 0xd0, 0xe4, 255}, zenith_color = {0x3f, 0x78, 0xc0, 255},
                       sky_fog_color = {250, 120, 110, 255};

// Checks that pixel x, y of picture is color, linear, with so much of it hidden by the sky's fog.
static void check_in_sky_fog(int32_t x, int32_t y, cog_vec3 color, float hidden) {
    const cog_vec3 rgb = cog_vec3_lerp(color, make_linear(sky_fog_color), hidden);
    const uint8_t *is = pixel_in(picture, x, y);
    const uint8_t expected[] = {srgb_byte(rgb.z), srgb_byte(rgb.y), srgb_byte(rgb.x), 255};
    char message[128];
    snprintf(message, sizeof message, "(%d, %d) reads (%u, %u, %u), not (%u, %u, %u)", x, y, is[2], is[1], is[0],
             expected[2], expected[1], expected[0]);
    CHECK(test_check(probe_near(is, expected, 2), __FILE__, __LINE__, message));
}

// Places the camera and the sky round it, size across, as view says, and draws.
static bool draw_under_sky(const height_view *view, cog_entity sky, float size) {
    const cog_vec3 place = {0, view->height, 0};
    *transform_of(scene_world, scene_camera) = (cog_transform){place, get_turn(view), {1, 1, 1}};
    *transform_of(scene_world, sky) = (cog_transform){place, cog_quat_identity(), {size, size, size}};
    *(cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()) =
        (cog_camera){.projection = view->projection, .far_plane = height_far, .clear_color = {0, 255, 0, 255}};
    return draw_picture();
}

// Checks the sky at the picture's top, and on either side of the line where the land runs into the far plane, at the
// picture's middle and at its sides: each has the exact sum of the fog on its own way, by which the two are alike.
static void check_sky_meets_land(const height_view *view) {
    int32_t edge = 0; // the land's first row
    while (find_far_place(view, 0, edge).y > 0) edge++;
    CHECK(edge > 20 && edge < target_height);
    static const int32_t columns[] = {3, target_width / 2, target_width - 4};
    for (int i = 0; i < 3; i++) {
        const int32_t x = columns[i];
        const cog_vec3 top = find_far_place(view, x, 3), last = find_far_place(view, x, edge);
        const float up = cog_vec3_normalize(cog_vec3_sub(top, (cog_vec3){0, view->height, 0})).y;
        check_in_sky_fog(x, 3, cog_vec3_lerp(make_linear(horizon_color), make_linear(zenith_color), sqrtf(up)),
                         find_hidden(view, top));
        check_in_sky_fog(x, edge - 1, make_linear(horizon_color), find_hidden(view, find_far_place(view, x, edge - 1)));
        const float on_way = view->height / (view->height - last.y); // where it comes down on the land
        check_in_sky_fog(x, edge, make_linear(horizon_color),
                         find_hidden(view, (cog_vec3){last.x * on_way, 0, last.z * on_way}));
        // No line: the picture changes there by no more than it does from the row above to the sky's last.
        const uint8_t *above = pixel_in(picture, x, edge - 2), *sky = pixel_in(picture, x, edge - 1),
                      *land = pixel_in(picture, x, edge);
        for (int channel = 0; channel < 3; channel++)
            CHECK(abs(land[channel] - sky[channel]) <= abs(sky[channel] - above[channel]) + 1);
    }
}

static void meeting_sky(void) {
    mount_text_files(get_sky_file);
    make_scene_clearing_to((cog_color){});
    cog_fog fog = height_fog;
    fog.color = sky_fog_color;
    fog.keep_clear_color = true;
    set_fog(scene_camera, &fog);
    const cog_transform flat = {{}, cog_quat_identity(), {3000, 1, 3000}};
    const cog_mesh plane = scene_api->mesh_get("cog:meshes/plane"), sphere = scene_api->mesh_get("cog:meshes/sphere");
    const cog_material land = make_material(gfx_api->shader_get("cog:shaders/unlit")),
                       sky = scene_api->material_get("sky.material.json");
    const cog_vec3 color = make_linear(horizon_color); // so that only the fog could tell it from the sky beside it
    scene_api->material_set_var(land, "base_color", (float[]){color.x, color.y, color.z, 1}, 4);
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    make_entity(components, (const void *const[]){&flat, &plane, &land}, 3);
    const cog_entity dome = make_entity(components, (const void *const[]){&flat, &sphere, &sky}, 3);
    CHECK(settle_id("sky.material.json") && settle_shader(gfx_api->shader_get("shaders/sky.wgsl")) &&
          settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("sky.material.json"));
    static const height_view level = {180, 0, COG_CAMERA_PERSPECTIVE, 1}, down = {180, -.2f, COG_CAMERA_PERSPECTIVE, 1},
                             flat_level = {60, 0, COG_CAMERA_ORTHOGRAPHIC, 1};
    CHECK(draw_under_sky(&level, dome, 10));
    check_sky_meets_land(&level);
    CHECK(draw_under_sky(&down, dome, 10));
    check_sky_meets_land(&down);

    // Under an orthographic camera it is as large as its mesh, all of it in the fog straight ahead.
    CHECK(draw_under_sky(&flat_level, dome, 100));
    const float ahead = find_hidden(&flat_level, (cog_vec3){0, flat_level.height, -height_far});
    check_in_sky_fog(target_width / 2, target_height / 2 + 2, make_linear(horizon_color), ahead);
    check_in_sky_fog(target_width / 2, target_height / 2 + 45, make_linear(horizon_color), ahead);
    CHECK(probe_near(pixel_in(picture, 3, 3), (const uint8_t[])GREEN, 0));
}

BODY(meeting_sky)

TEST_CHILD(meets_sky) {
    test_register_builtins();
    cog_material_loader_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_meeting_sky);
}

TEST(the_pages_sky_meets_the_land_at_the_far_plane_with_no_line_in_fog_by_height_as_it_stands_on_the_page) {
    struct test_child child;
    SPAWN(meets_sky, &child);
    check_child(&child);
}

static void shining(void) {
    static char source[2048];
    copy_from_page("\n**A shader of the game's own** takes no fog ", "wgsl", source);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_time_scale(scene, 0);
    place_camera(scene_camera, (cog_vec3){1, 1, 1}, (cog_camera){});
    set_fog(scene_camera, &(cog_fog){COG_FOG_LINEAR, 100, 0, 1, {0, 0, 255, 255}});
    const cog_gfx_shader shader = make_shader(source);
    static const float spared[] = {0, .5f, 1}; // of the fog, in which a quarter, half and all of each is hidden
    for (int i = 0; i < 3; i++) {
        const cog_material material = make_material(shader);
        scene_api->material_set_var(material, "beacon_color", (float[]){.8f, .4f, 0, 1}, 4);
        if (i) scene_api->material_set_var(material, "out_of_fog", &spared[i], 1);
        add_square_at(get_square_place(i), squares[i].metres * .2f, material);
    }
    CHECK(settle_shader(shader));
    for (int pulse = 0; pulse < 2; pulse++) {
        if (pulse) { // on by a frame's time, many times over, and still again
            scene_api->set_time_scale(scene, 20);
            CHECK(platform_api->test_step());
            scene_api->set_time_scale(scene, 0);
            CHECK(scene_api->get_time(scene) > 0);
        }
        CHECK(draw_picture());
        const float glow = .75f + .25f * sinf((float)scene_api->get_time(scene) * 3);
        static const float hidden[] = {.25f, .25f, 0};
        for (int i = 0; i < 3; i++)
            check_color(scene_camera, get_square_place(i),
                        cog_vec3_lerp((cog_vec3){.8f * glow, .4f * glow, 0}, (cog_vec3){0, 0, 1}, hidden[i]));
    }
}

BODY(shining)

TEST_CHILD(shines) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_shining);
}

TEST(the_pages_beacon_pulses_and_takes_less_fog_by_a_var_of_its_own_as_it_stands_on_the_page) {
    struct test_child child;
    SPAWN(shines, &child);
    check_child(&child);
}
