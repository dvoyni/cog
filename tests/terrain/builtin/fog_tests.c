// Land in a camera's fog (architecture.md, Scene, Fog), each test in a child: on headless, the text of cog's terrain
// shader without fog, which has nothing of it, and by which variant land is drawn as fog, its thinning with height and
// shadows come and go; and by pixels, the fog of each with height and without, by cog's shader and by a game's own,
// and what out_of_fog and NO_FOG spare, however a material's vars are given.

#include "run.h"
#include "scene/builtin/effects.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static void set_fog(const cog_fog *fog) {
    put(scene_world, scene_camera, scene_api->fog_component(), fog);
}

// ---- the text that is compiled

static const char terrain_wgsl[] = {
#embed "../../../src/terrain/builtin/wgsl/terrain_shader.wgsl"
    , 0};

static char compiled[1 << 17]; // the last text compiled, without its blank lines
static typeof(cog_gfx_hooks.shader_compile) compile_shader;

static cog_gfx_compiled keep_text(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                  cog_gfx_refusal *refusal) {
    size_t size = 0;
    for (const char *line = text.ptr, *end = line + text.size; line < end;) {
        const char *next = memchr(line, '\n', (size_t)(end - line));
        next = next ? next + 1 : end;
        const size_t length = (size_t)(next - line);
        if (strspn(line, " \n") < length && size + length < sizeof compiled) {
            memcpy(compiled + size, line, length);
            size += length;
        }
        line = next;
    }
    compiled[size] = 0;
    return compile_shader(text, reflection, gpu, refusal);
}

// Cuts from text all from begin on, through the first end after it: false where it has none.
static bool cut(char *text, const char *begin, const char *end) {
    char *at = strstr(text, begin), *last = at ? strstr(at, end) : nullptr;
    if (!last) return false;
    last += strlen(end);
    memmove(at, last, strlen(last) + 1);
    return true;
}

// Compiles wgsl for land with all that it may have, its text then in compiled.
static void compile(const char *wgsl, bool is_fogged) {
    static const char *const defines[] = {
        "HAS_BASE_COLOR_TEXTURE", "HAS_NORMAL_TEXTURE", "HAS_METALLIC_ROUGHNESS_TEXTURE", "HAS_HEIGHT_TEXTURE",
        "OCCLUSION", "HIDE_REPEATS", "TRIPLANAR", "HAS_TWO_SPLAT_MAPS", "HAS_COLOR_PICTURE", "HAS_HOLES", "IS_FOGGED"};
    const cog_gfx_shader shader =
        gfx_api->shader_create(core_api->new_resource_id(), wgsl, defines, is_fogged ? 11 : 10);
    CHECK(step_until_shader_ready(shader));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(shader));
}

static void check_text(void) {
    make_scene_clearing_to((cog_color){});
    terrain_embed();
    compile_shader = cog_gfx_hooks.shader_compile;
    cog_gfx_hooks.shader_compile = keep_text;
    compile(terrain_wgsl, true);
    CHECK(strstr(compiled, "(1.0 - saturate(ground_material.out_of_fog))"));

    // The shader as it would be had fog never been written into it.
    static char unfogged[sizeof terrain_wgsl], without[sizeof compiled];
    strcpy(unfogged, terrain_wgsl);
    CHECK(cut(unfogged, "#include cog:wgsl/fog", "\n"));
    char *fogged = strstr(unfogged, "//#if IS_FOGGED\n");
    CHECK(fogged && cut(fogged, "//#if IS_FOGGED", "//#else\n") && cut(fogged, "//#endif", "\n"));
    compile(unfogged, false);
    strcpy(without, compiled);
    compile(terrain_wgsl, false);
    static const char *const functions[] = {"fn cog_fog_get(", "fn cog_fog_mix(", "fn cog_fog(", "fn cog_fog_far("};
    for (int i = 0; i < 4; i++) CHECK(cut(compiled, functions[i], "\n}\n"));
    CHECK(strcmp(compiled, without) == 0);
    // All there is of it then is declared alone: CogScene's numbers and the var, each by every variant.
    CHECK(cut(compiled, "fog_start: f32,", "fog_at_camera: f32,") && cut(compiled, "out_of_fog: f32", "\n"));
    CHECK(!strstr(compiled, "fog") && !strstr(compiled, "FOG"));
    cog_gfx_hooks.shader_compile = compile_shader;
}

BODY(check_text)

TEST_CHILD(compiles_land_without_fog) {
    compose();
    run_offscreen(body_check_text);
}

TEST(without_fog_lands_shader_compiles_to_the_text_that_it_would_if_there_were_none) {
    CHECK_CHILD_PASSED(compiles_land_without_fog);
}

// ---- by which variant

static uint16_t lay_flat(uint32_t, uint32_t) {
    return 0;
}

// The shader by which the last frame's color pass, which is its last, drew land, 0 where it did not.
static uint64_t find_drawn_shader(cog_entity land) {
    uint32_t count;
    const scene_inspected_pass *passes = scene_inspection(&count);
    return count ? find_shader_in(&passes[count - 1], land) : 0;
}

// Checks that the next frame draws land by the variant *drawn, which it had before something changed, and, once those
// asked for are ready, by another, which is then *drawn.
static void check_change(cog_entity land, uint64_t *drawn) {
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(*drawn, find_drawn_shader(land));
    CHECK(draw_settled());
    CHECK(find_drawn_shader(land) && find_drawn_shader(land) != *drawn);
    *drawn = find_drawn_shader(land);
}

static void check_coming(void) {
    make_scene_clearing_to((cog_color){});
    look_down_at((cog_vec3){0, 10, 0}, 8);
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){-8, 0, -8},
        create_terrain((cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = 0, .highest = 1, .holes = true},
                       lay_flat));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(land));
    CHECK(draw_settled());
    const uint64_t plain = find_drawn_shader(land);
    uint64_t drawn = plain;

    cog_fog fog = scene_api->get_default_fog();
    set_fog(&fog);
    check_change(land, &drawn);
    const uint64_t fogged = drawn;
    fog.thinning = 20;
    set_fog(&fog);
    check_change(land, &drawn);
    add_asking_light(COG_LIGHT_SPOT, false);
    check_change(land, &drawn);
    fog.thinning = 0;
    set_fog(&fog);
    check_change(land, &drawn);
    CHECK(drawn != fogged); // it has shadows too
    set_fog(nullptr);
    check_change(land, &drawn);
    CHECK(drawn != plain);
}

BODY(check_coming)

TEST_CHILD(draws_as_fog_comes) {
    test_register_headless();
    cog_shadows_register();
    cog_terrain_builtin_register();
    test_get_apis();
    core_api->on_log(keep_log, nullptr);
    platform_api->on_render(draw_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_coming);
}

TEST(as_fog_thinning_and_shadows_come_and_go_land_is_drawn_as_it_was_until_its_variant_is_ready) {
    CHECK_CHILD_PASSED(draws_as_fog_comes);
}

// ---- by pixels

// Land that rises away from the camera, its squares so large that the fog of a square's middle is not that between the
// fog of its corners.
constexpr uint32_t squares = 16;
constexpr float square_side = 32;

static uint16_t rise_away(uint32_t, uint32_t z) {
    return (uint16_t)(2000 * (squares - z));
}

// Black land of a game's own shader in fog, with no grounds and with their var.
static const char own_wgsl[] =
    "#include cog:wgsl/fog\n"
    "#include cog:wgsl/terrain\n" LAND_WGSL
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f { return cog_fog(vec4f(0.0, 0.0, 0.0, 1.0), in.at); }\n";
static const char own_heeding_wgsl[] =
    "#include cog:wgsl/fog\n"
    "#include cog:wgsl/ground\n" LAND_WGSL
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let fog = cog_fog_get(in.at) * (1.0 - saturate(ground_material.out_of_fog));\n"
    "    return cog_fog_mix(vec4f(0.0, 0.0, 0.0, 1.0), fog);\n"
    "}\n";

// White, over a background that stays blue, so that land which is not drawn shows.
static const cog_fog fogs[] = {
    {COG_FOG_LINEAR, 60, 5, 1, {255, 255, 255, 255}, .keep_clear_color = true},
    {COG_FOG_LINEAR, 60, 5, 1, {255, 255, 255, 255}, 6, 8, .keep_clear_color = true},
};

// How much of place fog hides, its thickness by height added up in small steps along the way there.
static float find_hidden(const cog_fog *fog, cog_vec3 place) {
    const cog_vec3 eye = transform_of(scene_world, scene_camera)->position;
    constexpr int step_count = 2000;
    float thickness = 0;
    for (int i = 0; i < step_count; i++) {
        const float height = cog_lerp(eye.y, place.y, ((float)i + .5f) / step_count) - fog->level;
        thickness += fog->thinning > 0 ? exp2f(-fmaxf(height, 0) / fog->thinning) / step_count : 1.f / step_count;
    }
    const float metres = fmaxf(cog_vec3_length(cog_vec3_sub(place, eye)) - fog->start, 0) * thickness;
    return fminf(metres / (2 * (fog->half_distance - fog->start)), 1);
}

// Pixels of the picture from right before the camera to far away, and where each sees the land.
static const int32_t pixels[][2] = {{320, 198}, {180, 190}, {500, 170}, {320, 130}, {90, 90}, {400, 70}};
constexpr uint32_t pixel_count = sizeof pixels / sizeof *pixels;
static cog_vec3 places[pixel_count];

// Shows land in material in each of fogs, and checks that they hide of it what they do but for so much of it.
static void check_land(cog_entity land, cog_material material, float spared) {
    static uint8_t picture[target_width * target_height * 4];
    put(scene_world, land, scene_api->material_component(), &material);
    for (uint32_t k = 0; k < sizeof fogs / sizeof *fogs; k++) {
        set_fog(&fogs[k]);
        CHECK(platform_api->test_step() && settle_variants() && read_whole_target(picture));
        for (uint32_t i = 0; i < pixel_count; i++) {
            const uint8_t *is = pixel_in(picture, pixels[i][0], pixels[i][1]),
                          hidden = srgb_byte((double)(find_hidden(&fogs[k], places[i]) * (1 - spared)));
            char message[96];
            snprintf(message, sizeof message, "in fog %u place %u is (%u, %u, %u), not %u", k, i, is[2], is[1], is[0],
                     hidden);
            CHECK(test_check(probe_near(is, (const uint8_t[]){hidden, hidden, hidden, 255}, 2), __FILE__, __LINE__,
                             message));
        }
    }
}

static void check_fogged_land(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    put(scene_world, scene_camera, scene_api->camera_component(),
        &(cog_camera){.fov_y = pi / 3, .clear_color = {0, 0, 255, 255}});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{3, 14, -5}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -.35f), {1, 1, 1}};
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){-256, 0, -512},
        create_terrain((cog_terrain_desc){.squares = squares, .grid_step = square_side, .lowest = 0,
                                          .highest = 65.535f}, rise_away));
    const cog_gfx_shader cogs = gfx_api->shader_get("cog:shaders/terrain");
    CHECK(settle_shader(cogs) && step_until_drawn(land));
    for (uint32_t i = 0; i < pixel_count; i++) {
        cog_ray ray;
        cog_terrain_hit hit;
        CHECK(scene_api->camera_get_ray(scene, scene_camera,
                                        (cog_vec2){(float)pixels[i][0] + .5f, (float)pixels[i][1] + .5f}, &ray));
        CHECK(terrain_api->raycast(scene_world, ray, &hit));
        places[i] = hit.point.position;
    }

    // As a game gives the vars that knows of no fog: one at a time, or all 1040 bytes at once, as data or in a buffer.
    static const float vars[260] = {[256] = 12, [257] = 4};
    const cog_material by_var = make_material(cogs), by_data = make_material(cogs), by_buffer = make_material(cogs);
    scene_api->material_set_var(by_var, "height_blend", &(float){5}, 1);
    scene_api->material_set_binding(by_data, "ground_material", (cog_gfx_bind){.data = COG_BYTES(vars)});
    const cog_gfx_buffer buffer =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, COG_BYTES(vars));
    scene_api->material_set_binding(by_buffer, "ground_material", (cog_gfx_bind){.buffer = buffer});
    check_land(land, by_var, 0);
    check_land(land, by_data, 0);
    check_land(land, by_buffer, 0);

    // It changes as the game runs, compiling nothing, and outside its range it is the nearest in it.
    const uint64_t made = scene_pipelines_made();
    static const float given[] = {.5f, 1, 7, -1}, spared[] = {.5f, 1, 1, 0};
    for (uint32_t i = 0; i < 4; i++) {
        scene_api->material_set_var(i & 1 ? by_data : by_var, "out_of_fog", &given[i], 1);
        check_land(land, i & 1 ? by_data : by_var, spared[i]);
    }
    CHECK_EQ_UINT(made, scene_pipelines_made());

    check_land(land, scene_api->material_create(core_api->new_resource_id(),
                                                &(cog_material_desc){.shader = cogs,
                                                                     .features = (const char *const[]){"NO_FOG"},
                                                                     .feature_count = 1}), 1);

    const cog_gfx_shader own = make_shader(own_wgsl), heeding = make_shader(own_heeding_wgsl);
    const cog_material of_own = make_material(own), of_heeding = make_material(heeding);
    scene_api->material_set_var(of_heeding, "out_of_fog", &(float){.25f}, 1);
    CHECK(settle_shader(own) && settle_shader(heeding));
    check_land(land, of_own, 0);
    check_land(land, of_heeding, .25f);
    CHECK_EQ_STR("", logged);
}

BODY(check_fogged_land)

TEST_CHILD(draws_land_in_fog) {
    compose_drawn();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_fogged_land);
}

TEST(each_pixel_of_land_has_its_own_fog_with_height_and_without_by_a_games_own_shader_too_less_what_out_of_fog_spares) {
    CHECK_CHILD_PASSED(draws_land_in_fog);
}
