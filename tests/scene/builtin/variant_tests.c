// Shaders' variants (architecture.md, Scene, Materials), each in a child: on headless, which variant a mesh and a
// material get of a shader, by each kind of flag, and that one testing none has no other than itself; then, stepping an
// offscreen cog_test_run, a shader of the game's own drawn through its variants, read back at probe pixels: a texture
// set and those not set, of each shape, an alpha cutoff with a shader that tests it and one that does not, the same
// after a device loss, materials of one shader with features of their own, and the new source of a shader loaded again.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "offscreen.h"

// ---- which variant is chosen

// A shader whose source tests flag alone, ready.
static cog_gfx_shader make_testing(const char *flag) {
    char wgsl[128];
    snprintf(wgsl, sizeof wgsl, "//#if %s\nconst on = 1;\n//#endif\n", flag);
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wgsl, nullptr, 0);
    step_until_shader_ready(shader);
    test_check(gfx_api->shader_get_state(shader) == COG_RESOURCE_READY, __FILE__, __LINE__, flag);
    return shader;
}

static const cog_mesh_layout everything = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM8X4,
                                            COG_GFX_VERTEX_FLOAT16X2, COG_GFX_VERTEX_FLOAT32X4, COG_GFX_VERTEX_UNORM8X4,
                                            COG_GFX_VERTEX_UINT16X4, COG_GFX_VERTEX_UNORM8X4}};

static void choosing(void) {
    static const struct {
        const char *flag;
        uint32_t location;
        cog_gfx_vertex_format unread; // one that no shader reads as this attribute
    } attributes[] = {
        {"HAS_NORMAL", 1, COG_GFX_VERTEX_UINT32X3}, {"HAS_UV", 2, COG_GFX_VERTEX_UINT16X2},
        {"HAS_TANGENT", 3, COG_GFX_VERTEX_SINT32X4}, {"HAS_COLOR", 4, COG_GFX_VERTEX_UINT8X4},
        {"HAS_JOINTS", 5, COG_GFX_VERTEX_FLOAT32X4}, {"HAS_WEIGHTS", 6, COG_GFX_VERTEX_FLOAT32X2},
    };
    for (size_t i = 0; i < sizeof attributes / sizeof *attributes; i++) {
        cog_gfx_shader shader = make_testing(attributes[i].flag);
        cog_mesh_layout layout = everything;
        cog_gfx_shader variant = scene_variant_get(shader, &(scene_variant_traits){.layout = &layout});
        CHECK(variant.id && variant.id != shader.id);
        layout = (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}};
        layout.formats[attributes[i].location] = everything.formats[attributes[i].location];
        CHECK_EQ_UINT(variant.id, scene_variant_get(shader, &(scene_variant_traits){.layout = &layout}).id);
        layout = everything;
        layout.formats[attributes[i].location] = attributes[i].unread;
        CHECK_EQ_UINT(shader.id, scene_variant_get(shader, &(scene_variant_traits){.layout = &layout}).id);
    }

    // What a shader does not test makes no variant, and a value makes one of its own.
    const char *const textures[] = {"noise_2", "paint"};
    const scene_variant_traits all = {&everything, textures, 2, 0.5f};
    scene_variant_traits other = all;
    cog_gfx_shader painted = make_testing("HAS_PAINT");
    CHECK(scene_variant_get(painted, &all).id != painted.id);
    other.texture_count = 1;
    CHECK_EQ_UINT(painted.id, scene_variant_get(painted, &other).id);
    CHECK(scene_variant_get(make_testing("HAS_NOISE_2"), &other).id != painted.id);
    cog_gfx_shader untested = make_testing("OTHER");
    CHECK_EQ_UINT(untested.id, scene_variant_get(untested, &all).id);
    scene_api->mesh_get("cog:meshes/quad"); // a call of scene's, which embeds its shaders
    cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    CHECK(step_until_shader_ready(unlit));
    cog_gfx_shader cut = scene_variant_get(unlit, &all);
    CHECK(cut.id != unlit.id);
    CHECK_EQ_UINT(cut.id, scene_variant_get(unlit, &other).id);
    other.alpha_cutoff = 0.25f;
    CHECK(scene_variant_get(unlit, &other).id != cut.id);
}

BODY(choosing)

TEST_CHILD(chooses) {
    test_register_headless();
    test_get_apis();
    run_offscreen(body_choosing);
}

TEST(a_mesh_and_a_material_get_the_variant_of_the_flags_a_shader_tests_and_the_shader_itself_where_it_tests_none) {
    struct test_child child;
    SPAWN(chooses, &child);
    check_child(&child);
}

// ---- drawn through a shader of the game's own

#define VERTEX                                                                                                         \
    "#include cog:wgsl/scene\n"                                                                                        \
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"                                                    \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"      \
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"                                       \
    "}\n"                                                                                                              \
    "@group(1) @binding(0) var<uniform> tint: vec4f;\n"

// Its tint times each of its textures, sampled whether set or not, and magenta added where paint is set.
static const char painted_wgsl[] = VERTEX
    "#const ALPHA_CUTOFF_BITS=0u\n"
    "@group(1) @binding(1) var linear: sampler;\n"
    "@group(1) @binding(2) var paint: texture_2d<f32>;\n"
    "@group(1) @binding(3) var layers: texture_2d_array<f32>;\n"
    "@group(1) @binding(4) var sky: texture_cube<f32>;\n"
    "@group(1) @binding(5) var fog: texture_3d<f32>;\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "    var color = tint * textureSample(paint, linear, vec2f(0.5)) * textureSample(layers, linear, vec2f(0.5), 0) *\n"
    "                textureSample(sky, linear, vec3f(0.0, 0.0, 1.0)) * textureSample(fog, linear, vec3f(0.5));\n"
    "//#if HAS_PAINT\n"
    "    color += vec4f(1.0, 0.0, 1.0, 0.0);\n"
    "//#endif\n"
    "//#if HAS_LAYERS | HAS_SKY | HAS_FOG\n"
    "    color = vec4f(1.0);\n"
    "//#endif\n"
    "//#if HAS_ALPHA_CUTOFF\n"
    "    if color.a < bitcast<f32>(ALPHA_CUTOFF_BITS) { discard; }\n"
    "//#endif\n"
    "    return color;\n"
    "}\n";

static const char plain_wgsl[] = VERTEX "@fragment fn fs_color() -> @location(0) vec4f { return tint; }\n";

// Tests nothing of its texture.
static const char untested_wgsl[] = VERTEX "@group(1) @binding(1) var paint: texture_2d<f32>;\n"
                                           "@fragment fn fs_color() -> @location(0) vec4f {\n"
                                           "    return tint * textureLoad(paint, vec2u(0), 0);\n"
                                           "}\n";

static const char red_wgsl[] = VERTEX "@fragment fn fs_color() -> @location(0) vec4f {\n"
                                      "//#if HAS_UV\n"
                                      "    return vec4f(1.0, 0.0, 0.0, 1.0);\n"
                                      "//#endif\n"
                                      "    return tint;\n"
                                      "}\n";

static const char green_wgsl[] = VERTEX "@fragment fn fs_color() -> @location(0) vec4f {\n"
                                        "//#if HAS_UV\n"
                                        "    return vec4f(0.0, 1.0, 0.0, 1.0);\n"
                                        "//#endif\n"
                                        "    return tint;\n"
                                        "}\n";

// Makes the shader whose source payload points at.
static void load_wgsl(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, *(const char *const *)payload, nullptr, 0);
}

static const char *const painted_source = painted_wgsl, *const plain_source = plain_wgsl,
                  *const untested_source = untested_wgsl;
static const char *edited_source = red_wgsl;

// A yellow square at x, of alpha, through shader id with cutoff, its paint set where painted.
static void add_square(float x, const char *id, float alpha, float cutoff, bool painted) {
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(),
                                   &(cog_material_desc){.shader = gfx_api->shader_get(id), .alpha_cutoff = cutoff});
    const float yellow[4] = {1, 1, 0, alpha};
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(yellow)});
    if (strcmp(id, "painted.wgsl") == 0)
        scene_api->material_set_binding(
            material, "linear", (cog_gfx_bind){.sampler = gfx_api->sampler_get("cog:samplers/linear_clamp")});
    if (painted)
        scene_api->material_set_binding(material, "paint",
                                        (cog_gfx_bind){.texture = gfx_api->texture_get("cog:textures/black")});
    square((cog_entity){}, x, 0, material);
}

static void check_squares(void) {
    CHECK(settle_shader(gfx_api->shader_get("painted.wgsl")) && settle_shader(gfx_api->shader_get("plain.wgsl")));
    PROBE({AT(-250, 0), YELLOW}, {AT(-125, 0), MAGENTA}, {AT(0, 0), BLUE}, {AT(125, 0), {0, 255, 255, 64}, 1},
          {AT(250, 0), BLUE});
}

static void drawing_a_games_shader(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    add_square(-250, "painted.wgsl", 1, 0.5f, false);
    add_square(-125, "painted.wgsl", 1, 0, true);
    add_square(0, "painted.wgsl", 0.25f, 0.5f, false);
    add_square(125, "plain.wgsl", 0.25f, 0.5f, false);
    add_square(250, "untested.wgsl", 1, 0, false);
    check_squares();

    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(gfx_api->shader_get("painted.wgsl")) == COG_RESOURCE_READY)
        CHECK(platform_api->test_step());
    check_squares();
}

BODY(drawing_a_games_shader)

TEST_CHILD(draws_a_games_shader) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("painted.wgsl", 0, load_wgsl, (void *)&painted_source);
    core_api->loader_register("plain.wgsl", 0, load_wgsl, (void *)&plain_source);
    core_api->loader_register("untested.wgsl", 0, load_wgsl, (void *)&untested_source);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_games_shader);
}

TEST(a_games_shader_draws_what_is_set_white_for_what_is_not_and_its_cutoff_and_again_after_a_loss) {
    struct test_child child;
    SPAWN(draws_a_games_shader, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The shader that tests no cutoff draws whole, warned of once; the one that tests no paint, not set, not at all.
    static const char warning[] = "its shader tests no HAS_ALPHA_CUTOFF, so its alpha_cutoff does nothing";
    const char *warned = strstr(child.output, warning);
    CHECK(warned && !strstr(warned + 1, warning));
    CHECK(strstr(child.output, "\"paint\""));
}

// ---- a material's features

static const char featured_wgsl[] = VERTEX "#const LEVEL=0.0\n"
                                           "@fragment fn fs_color() -> @location(0) vec4f {\n"
                                           "    var color = vec4f(tint.rg, LEVEL, 1.0);\n"
                                           "//#if INVERTED\n"
                                           "    color = vec4f(1.0 - color.rgb, 1.0);\n"
                                           "//#endif\n"
                                           "    return color;\n"
                                           "}\n";
static const char *const featured_source = featured_wgsl;

// A square at x of red, through a shader that INVERTED inverts and whose blue is LEVEL, with first, then second, as its
// features, each NULL for none.
static void add_featured_square(float x, const char *first, const char *second) {
    // Gone once the material is made, which keeps its own.
    char texts[2][16];
    snprintf(texts[0], sizeof *texts, "%s", first ? first : "");
    snprintf(texts[1], sizeof *texts, "%s", second ? second : "");
    const char *const features[] = {texts[0], texts[1]};
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("featured.wgsl"),
                                                          .features = features,
                                                          .feature_count = !!first + !!second});
    memset(texts, 'X', sizeof texts);
    const float red[4] = {1, 0, 0, 1};
    scene_api->material_set_binding(material, "tint", (cog_gfx_bind){.data = COG_BYTES(red)});
    square((cog_entity){}, x, 0, material);
}

static void drawing_with_features(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    add_featured_square(-250, nullptr, nullptr);
    add_featured_square(-125, "INVERTED", nullptr);
    add_featured_square(0, "LEVEL=0.5", "LEVEL=1.0"); // the last counts
    add_featured_square(125, "INVERTED", "LEVEL=1.0");
    add_featured_square(250, "GLOSSY", "INVERTED=2");
    CHECK(settle_shader(gfx_api->shader_get("featured.wgsl")));
    PROBE({AT(-250, 0), RED}, {AT(-125, 0), CYAN}, {AT(0, 0), MAGENTA}, {AT(125, 0), GREEN}, {AT(250, 0), RED});
}

BODY(drawing_with_features)

TEST_CHILD(draws_with_features) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("featured.wgsl", 0, load_wgsl, (void *)&featured_source);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_with_features);
}

TEST(materials_of_one_shader_draw_by_their_own_features_and_one_the_shader_never_tests_is_warned_of_once) {
    struct test_child child;
    SPAWN(draws_with_features, &child);
    CHECK_EQ_INT(0, child.exit_code);
    static const char *const warnings[] = {
        ": its shader tests no GLOSSY, so its feature \"GLOSSY\" does nothing",
        ": its shader has no #const INVERTED, so its feature \"INVERTED=2\" does nothing",
    };
    for (int i = 0; i < 2; i++) {
        const char *warned = strstr(child.output, warnings[i]);
        CHECK(warned && !strstr(warned + 1, warnings[i]));
        // Of the material, by its handle, as it has no id.
        static const char name[] = "material 0x0123456789abcdef";
        CHECK(warned - child.output >= (ptrdiff_t)(sizeof name - 1));
        CHECK(strncmp(warned - (sizeof name - 1), name, strlen("material 0x")) == 0);
    }
}

// ---- a shader loaded again with another source

static void loading_an_edited_shader(void) {
    static const char *const id = "edited.wgsl";
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    add_square(-100, id, 1, 0, false);
    CHECK(settle_shader(gfx_api->shader_get(id)));
    PROBE({AT(-100, 0), RED});
    core_api->resources_unload(&id, 1);
    edited_source = green_wgsl;
    core_api->resources_load(&id, 1);
    add_square(100, id, 1, 0, false);
    CHECK(settle_shader(gfx_api->shader_get(id)));
    PROBE({AT(100, 0), GREEN});
}

BODY(loading_an_edited_shader)

TEST_CHILD(loads_an_edited_shader) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("edited.wgsl", 0, load_wgsl, &edited_source);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_loading_an_edited_shader);
}

TEST(a_shader_unloaded_and_loaded_again_with_another_source_gets_variants_of_the_new_one) {
    struct test_child child;
    SPAWN(loads_an_edited_shader, &child);
    check_child(&child);
}
