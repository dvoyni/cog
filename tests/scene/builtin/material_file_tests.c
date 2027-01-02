// Materials' files (api.md, scene; architecture.md, Scene, Materials), each body a child's, on headless, whose files
// are texts in the test: the state, the features and the bytes of the uniforms that a file gives a material, once its
// shader has compiled and not before, with what code set meanwhile over them, and a file loaded again, which leaves
// them; then what is told of and left out, and what fails a file, each with its line.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "scene_run.h"

static const char brushed_wgsl[] =
    "#const GRAIN=0\n"
    "#include cog:wgsl/material\n"
    "struct Look {\n"
    "    speed: f32,\n"
    "    tint: vec3f,\n"
    "    repeats: array<vec4f, 2>,\n"
    "    colors: array<vec4f, 2>,\n"
    "    places: array<vec3f, 2>,\n"
    "    steps: vec2i,\n"
    "    turn: mat2x2f,\n"
    "    twice: f32,\n"
    "}\n"
    "struct Others { twice: f32 }\n"
    "@group(1) @binding(0) var<uniform> look: Look;\n"
    "@group(1) @binding(1) var<uniform> others: Others;\n"
    "@group(1) @binding(2) var<uniform> material: CogLitMaterial;\n"
    "@group(1) @binding(3) var<uniform> glow: f32;\n"
    "//#if SCRATCHES\n"
    "const scratched = GRAIN;\n"
    "//#endif\n"
    "@vertex fn vs_color() -> @builtin(position) vec4f { return vec4f(0.0); }\n";

typedef struct look {
    float speed, padding_0[3];
    float tint[3], padding_1;
    float repeats[2][4], colors[2][4], places[2][4];
    int32_t steps[2];
    float turn[4];
    float twice, padding_2;
} look;

static const struct {
    const char *path, *text;
} files[] = {
    {"brushed.wgsl", brushed_wgsl},
    {"empty.material.json", "{}"},
    {"brushed.material.json",
     "{\"vars\": {\"speed\": 3, \"tint\": \"#ff0080\", \"repeats\": [4, 6, 3, 1, 2],\n"
     "  \"colors\": [\"#ffffff\", \"#00FF0080\"], \"places\": [[1, 2, 3], [4, 5, 6]], \"steps\": [-2.5, 7],\n"
     "  \"base_color\": \"#ffd700\", \"metallic\": 0, \"roughness\": 0.3, \"glow\": 0.5},\n"
     " \"shader\": \"brushed.wgsl\", \"features\": [\"SCRATCHES\", \"GRAIN=12\"],\n"
     " \"blend\": \"alpha\", \"cull\": \"back\", \"depth_compare\": \"greater_equal\", \"depth_write\": false,\n"
     " \"alpha_cutoff\": 0.25, \"instance_component\": \"game.brushed\"}"},
    {"beacon.material.json",
     "{\"shader\": \"cog:shaders/unlit\", \"features\": [\"NO_FOG\"], \"vars\": {\"out_of_fog\": 0.7}}"},
    {"unknown.material.json",
     "{\"shader\": \"brushed.wgsl\",\n"
     " \"color\": [1, {}],\n"
     " \"features\": [\"SCRATCHES\",\n"
     "   \"SCRACHES\", \"GRAIN\"],\n"
     " \"vars\": {\"speed\": 1,\n"
     "   \"sped\": \"fast\"}}"},
};

static const struct {
    const char *path, *text, *problem;
} wrong_files[] = {
    {"list.material.json", "[]", "line 1: "},
    {"cut.material.json", "{\"blend\": \"alpha\",\n", "line 2: "},
    {"blend.material.json", "{\n\"blend\": \"glow\"}", "line 2: blend has no value \"glow\""},
    {"compare.material.json", "{\n\"depth_compare\": \"default\"}", "line 2: depth_compare has no value \"default\""},
    {"cutoff.material.json", "{\n\"alpha_cutoff\": -1}", "line 2: alpha_cutoff is -1, below 0"},
    {"component.material.json", "{\n\"instance_component\": \"game.tag\"}",
     "line 2: the instance_component \"game.tag\" is no registered component of some size"},
    {"shader.material.json", "{\n\"shader\": \"missing.wgsl\"}", "line 2: the shader \"missing.wgsl\" failed"},
    {"type.material.json", "{\n\"shader\": \"empty.material.json\"}",
     "line 2: the shader \"empty.material.json\" is not loaded as a shader"},
    {"feature.material.json", "{\"features\": [\n\"GRAIN=\"]}",
     "line 2: the feature \"GRAIN=\" is no \"NAME\" or \"NAME=VALUE\""},
#define VAR(value) "{\"shader\": \"brushed.wgsl\", \"vars\": {\n" value "}}"
    {"twice.material.json", VAR("\"twice\": 1"), "line 2: the shader \"brushed.wgsl\" has more than one var \"twice\""},
    {"turn.material.json", VAR("\"turn\": [1]"), "line 2: \"turn\" is a matrix"},
    {"long.material.json", VAR("\"repeats\": [1, 2, 3, 4, 5, 6, 7, 8,\n9]"),
     "line 3: \"repeats\" holds 8 numbers, and is given more"},
    {"many.material.json", VAR("\"speed\": [1, 2]"), "line 2: \"speed\" holds 1 numbers, and is given more"},
    {"vector.material.json", VAR("\"places\": [[1, 2]]"), "line 2: a vector of \"places\" has 3 numbers, not 2"},
    {"mixed.material.json", VAR("\"places\": [1, [1, 2, 3]]"),
     "line 2: \"places\" is given numbers and vectors in one list"},
    {"colored.material.json", VAR("\"speed\": \"#ffffff\""), "line 2: \"speed\" is no vector of 3 or 4 floats"},
    {"alpha.material.json", VAR("\"tint\": \"#ffffff80\""), "line 2: expected a colour, \"#ffd700\""},
    {"hex.material.json", VAR("\"tint\": \"#ffff0g\""), "line 2: expected a colour, \"#ffd700\""},
    {"word.material.json", VAR("\"speed\": true"), "line 2: "},
};
constexpr size_t wrong_count = sizeof wrong_files / sizeof *wrong_files;

static const char *get_text(const char *path) {
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        if (strcmp(path, files[i].path) == 0) return files[i].text;
    for (size_t i = 0; i < wrong_count; i++)
        if (strcmp(path, wrong_files[i].path) == 0) return wrong_files[i].text;
    return nullptr;
}

static void compose(void) {
    test_register_headless();
    cog_material_loader_register();
    test_get_apis();
}

static cog_resource_state settle(const char *id) {
    settle_id(id);
    platform_api->test_step(); // what was queued as it turned ready
    return core_api->get_resource_state(id);
}

// Whether material's uniform named name holds expected, whole numbers to the bit and floats nearly.
static bool has_floats(cog_material material, const char *name, const float *expected, uint32_t count) {
    cog_gfx_bind bind;
    scene_api->material_get_binding(material, name, &bind);
    const cog_bytes data = bind.data;
    bool is_same = data.size == count * sizeof *expected;
    for (uint32_t i = 0; is_same && i < count; i++) {
        const float *held = (const float *)data.ptr + i;
        is_same = !memcmp(held, &expected[i], sizeof *held) || fabsf(*held - expected[i]) < 1e-4f;
    }
    return is_same;
}

// ---- what a file gives

static void loading_a_file(void) {
    mount_text_files(get_text);
    const cog_component component = ecs_api->component_register("game.brushed", 16);
    static const char id[] = "brushed.material.json";
    const cog_material material = scene_api->material_get(id);
    // Set while the file loads, it stays, though the file has it too.
    scene_api->material_set_var(material, "metallic", &(float){0.75f}, 1);
    cog_gfx_shader shader = gfx_api->shader_get("brushed.wgsl");
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_PENDING) {
        CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(id));
        CHECK(platform_api->test_step());
    }
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(id));

    cog_material_desc desc;
    CHECK(scene_api->material_desc(material, &desc, "test"));
    CHECK_EQ_UINT(shader.id, desc.shader.id);
    CHECK_EQ_INT(COG_GFX_BLEND_ALPHA, desc.blend);
    CHECK_EQ_INT(COG_GFX_CULL_BACK, desc.cull);
    CHECK_EQ_INT(COG_GFX_COMPARE_GREATER_EQUAL, desc.depth_compare);
    CHECK(desc.no_depth_write);
    CHECK_EQ_FLOAT(0.25f, desc.alpha_cutoff, 0);
    CHECK_EQ_UINT(component, desc.instance_component);
    CHECK_EQ_UINT(2, desc.feature_count);
    CHECK_EQ_STR("SCRATCHES", desc.features[0]);
    CHECK_EQ_STR("GRAIN=12", desc.features[1]);

    look expected = {.speed = 3, .tint = {1, 0, 0.215861f}, .repeats = {{4, 6, 3, 1}, {2}},
                     .colors = {{1, 1, 1, 1}, {0, 1, 0, 128 / 255.0f}}, .places = {{1, 2, 3}, {4, 5, 6}},
                     .steps = {-2, 7}};
    CHECK(has_floats(material, "look", (const float *)&expected, sizeof expected / sizeof(float)));
    CHECK(has_floats(material, "glow", (const float[]){0.5f}, 1));
    CHECK(has_floats(material, "material", (const float[]){1, 0.679542f, 0, 1, 0, 0, 0, 0.75f, 0.3f, 1, 1, 0}, 12));

    // Loaded again, it stays as code changed it.
    scene_api->material_set_var(material, "glow", &(float){0.125f}, 1);
    core_api->resource_reload(id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(id));
    CHECK(has_floats(material, "glow", (const float[]){0.125f}, 1));

    const cog_material empty = scene_api->material_get("empty.material.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("empty.material.json"));
    CHECK(scene_api->material_desc(empty, &desc, "test"));
    CHECK_EQ_UINT(gfx_api->shader_get("cog:shaders/lit").id, desc.shader.id);
    CHECK_EQ_INT(COG_GFX_COMPARE_LESS, desc.depth_compare);
    CHECK(!desc.no_depth_write);

    const cog_material beacon = scene_api->material_get("beacon.material.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("beacon.material.json"));
    CHECK(scene_api->material_desc(beacon, &desc, "test"));
    CHECK_EQ_UINT(1, desc.feature_count);
    CHECK_EQ_STR("NO_FOG", desc.features[0]);
    CHECK(has_floats(beacon, "out_of_fog", (const float[]){0.7f}, 1));
}

BODY(loading_a_file)

TEST_CHILD(loads_a_file) {
    compose();
    run_offscreen(body_loading_a_file);
}

TEST(a_materials_file_gives_its_state_features_and_vars_once_its_shader_is_ready_and_what_code_sets_stays_over_them) {
    struct test_child child;
    SPAWN(loads_a_file, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // The shader tests no HAS_ALPHA_CUTOFF, and nothing else is told of.
    static const char warning[] = "its alpha_cutoff does nothing\n";
    const char *warned = strstr(child.output, warning);
    CHECK(warned);
    CHECK_EQ_STR("", warned + strlen(warning));
}

// ---- what is told of

static void loading_unknown_names(void) {
    mount_text_files(get_text);
    const cog_material material = scene_api->material_get("unknown.material.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("unknown.material.json"));
    cog_material_desc desc;
    CHECK(scene_api->material_desc(material, &desc, "test"));
    CHECK_EQ_UINT(1, desc.feature_count);
    CHECK(has_floats(material, "look", (const float *)&(look){.speed = 1}, sizeof(look) / sizeof(float)));
}

BODY(loading_unknown_names)

TEST_CHILD(loads_unknown_names) {
    compose();
    run_offscreen(body_loading_unknown_names);
}

TEST(an_unknown_key_feature_or_var_in_a_materials_file_is_left_out_and_warned_of_once_with_its_line) {
    struct test_child child;
    SPAWN(loads_unknown_names, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR(
        "WARN: \"unknown.material.json\": line 2: a material has no key \"color\"\n"
        "WARN: \"unknown.material.json\": line 4: the shader \"brushed.wgsl\" does not test the feature \"SCRACHES\"\n"
        "WARN: \"unknown.material.json\": line 4: the shader \"brushed.wgsl\" does not test the feature \"GRAIN\"\n"
        "WARN: \"unknown.material.json\": line 6: the shader \"brushed.wgsl\" has no var \"sped\"\n",
        after_version(&child));
}

// ---- what fails a file

static void loading_wrong_files(void) {
    mount_text_files(get_text);
    ecs_api->component_register("game.tag", 0);
    for (size_t i = 0; i < wrong_count; i++) scene_api->material_get(wrong_files[i].path);
    for (size_t i = 0; i < wrong_count; i++)
        test_check(settle(wrong_files[i].path) == COG_RESOURCE_FAILED, __FILE__, __LINE__, wrong_files[i].path);
}

BODY(loading_wrong_files)

TEST_CHILD(loads_wrong_files) {
    compose();
    run_offscreen(body_loading_wrong_files);
}

TEST(a_wrong_value_in_a_materials_file_fails_it_with_the_line) {
    struct test_child child;
    SPAWN(loads_wrong_files, &child);
    CHECK_EQ_INT(0, child.exit_code);
    for (size_t i = 0; i < wrong_count; i++) {
        char told[256];
        snprintf(told, sizeof told, "\"%s\": %s", wrong_files[i].path, wrong_files[i].problem);
        test_check(strstr(child.output, told), __FILE__, __LINE__, told);
    }
}
