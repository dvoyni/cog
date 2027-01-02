// A camera's fog (architecture.md, Scene, Fog): its numbers brought into range, in this process; then, each in a child,
// on headless, the text that reaches the compiler without it, which has nothing of it, and by which variant a thing is
// drawn as fog comes and goes, with shadows and a fade beside it, where a variant failed, and in which passes; and by
// pixels, the three forms at known distances, each of a fog's numbers, an orthographic camera's distance, what glows,
// each way to blend on meshes, sprites, letters and icons, the fog of a sprite's and a letter's corners, and two
// cameras over one world.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "scene/linear_color.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

#include "effects.h"
#include "offscreen.h"

// ---- the numbers

static scene_fog_numbers make_numbers(cog_fog fog) {
    const cog_mat4 view = cog_mat4_identity();
    return scene_make_fog_numbers(&fog, &(cog_camera){}, &view);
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
    CHECK(isfinite(wall.rates.y) && expf(-.01f * wall.rates.y) < .01f);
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
    static const char *const functions[] = {"fn cog_fog_get(", "fn cog_fog_mix(", "fn cog_fog("};
    for (int i = 0; i < 3; i++) CHECK(cut(compiled[0], functions[i], "\n}\n"));
    CHECK(strcmp(compiled[0], compiled[1]) == 0);
    CHECK(cut(compiled[0], "fog_start: f32,", "fog_along: f32,")); // CogScene's
    CHECK(!strstr(compiled[0], "fog") && !strstr(compiled[0], "FOG"));
}

static void compiling(void) {
    compile_shader = cog_gfx_hooks.shader_compile;
    cog_gfx_hooks.shader_compile = keep_text;
    make_scene_clearing_to((cog_color){});
    check_text(lit_wgsl, "return cog_fog(");
    check_text(unlit_wgsl, "return cog_fog(");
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
static const char clear_failing_wgsl[] = WGSL "//#if IS_SHADOWED & !IS_FOGGED\nfn\n//#endif\n";

constexpr uint8_t shadowed = SCENE_SHADOWED, fogged = SCENE_FOGGED, both = SCENE_SHADOWED | SCENE_FOGGED;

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
