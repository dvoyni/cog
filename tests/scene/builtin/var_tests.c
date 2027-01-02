// Materials' vars (api.md, scene; architecture.md, Scene, Materials), each in a child: on headless, the bytes a
// material's uniforms hold after vars of every kind are set by name, before its shader is ready, while its id loads and
// after, with the defaults of what was not set, a plugin's own among them, and each var that is told of and changes
// nothing; then, stepping an offscreen cog_test_run, a var read back at a probe pixel, set before the shader is ready,
// again, and while the shader is made anew after a device loss.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

#include "offscreen.h"

// ---- what a material's uniforms hold

static const char values_wgsl[] =
    "#include cog:wgsl/material\n"
    "struct Values {\n"
    "    speed: f32,\n"
    "    direction: vec3f,\n"
    "    steps: array<vec4f, 2>,\n"
    "    offset: vec2i,\n"
    "    flags: vec3u,\n"
    "    turn: mat2x2f,\n"
    "    twice: f32,\n"
    "}\n"
    "struct Others { twice: f32 }\n"
    "struct Weather { rain: f32, fog: f32, wind: vec4f }\n"
    "@group(1) @binding(0) var<uniform> values: Values;\n"
    "@group(1) @binding(1) var<uniform> others: Others;\n"
    "@group(1) @binding(2) var<uniform> material: CogLitMaterial;\n"
    "@group(1) @binding(3) var<uniform> glow: f32;\n"
    "@group(1) @binding(4) var<uniform> whole: vec4f;\n"
    "@group(1) @binding(5) var<uniform> buffered: vec4f;\n"
    "@group(1) @binding(6) var<uniform> weather: Weather;\n"
    "@vertex fn vs_color() -> @builtin(position) vec4f { return vec4f(0.0); }\n";

typedef struct values {
    float speed, padding_0[3];
    float direction[3], padding_1;
    float steps[2][4];
    int32_t offset[2], padding_2[2];
    uint32_t flags[3], padding_3;
    float turn[4];
    float twice, padding_4[3];
} values;

#define SET(material, name, ...)                                                                                       \
    scene_api->material_set_var(material, name, (const float[]){__VA_ARGS__},                                          \
                                sizeof((const float[]){__VA_ARGS__}) / sizeof(float))

// Whether material's uniform named name holds the bytes of expected.
static bool has_data(cog_material material, const char *name, cog_bytes expected) {
    cog_gfx_bind bind;
    scene_api->material_get_binding(material, name, &bind);
    cog_bytes data = bind.data;
    return data.size == expected.size && !memcmp(data.ptr, expected.ptr, data.size);
}

#define CHECK_FLOATS(material, name, ...) CHECK(has_data(material, name, COG_BYTES(((const float[]){__VA_ARGS__}))))

static void load_unlit(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

static void setting_vars(void) {
    float weather[] = {3, 4};
    scene_api->material_set_struct_defaults("Weather", COG_BYTES(weather));
    weather[0] = 9; // they were copied
    scene_api->material_set_struct_defaults(nullptr, COG_BYTES(weather));
    scene_api->material_set_struct_defaults("Weather", (cog_bytes){});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), values_wgsl, nullptr, 0);
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    cog_material loading = scene_api->material_get("loading.unlit");
    SET(loading, "base_color", 1, 0.5f);
    SET(material, "speed", 3);
    SET(material, "steps", 1, 2, 3, 4, 5);
    // Set in order: the whole struct's data takes the place of the var before it, and not of the one after.
    SET(material, "whole", 9, 9, 9, 9);
    scene_api->material_set_binding(material, "whole", (cog_gfx_bind){.data = COG_BYTES(((float[4]){1, 2, 3, 4}))});
    SET(material, "whole", 7);
    // Shorter than the shader has it, it grows.
    scene_api->material_set_binding(material, "glow", (cog_gfx_bind){.data = COG_BYTES((uint8_t){1})});
    SET(material, "glow", 0.5f);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->shader_get_state(shader));
    CHECK(step_until_shader_ready(shader) && step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));

    SET(material, "direction", 1, 2, 3);
    SET(material, "offset", -2.75f, 1e20f);
    SET(material, "flags", 7.9f, -3, NAN);
    SET(material, "roughness", 0.25f);
    SET(material, "fog", 0);
    CHECK(platform_api->test_step());
    values expected = {.speed = 3, .direction = {1, 2, 3}, .steps = {{1, 2, 3, 4}, {5}}, .offset = {-2, INT32_MAX},
                       .flags = {7, 0, 0}};
    CHECK(has_data(material, "values", COG_BYTES(expected)));
    CHECK_FLOATS(material, "material", 1, 1, 1, 1, 0, 0, 0, 0, 0.25f, 1, 1, 0);
    CHECK_FLOATS(material, "weather", 3, 0, 0, 0, 0, 0, 0, 0);
    CHECK_FLOATS(material, "whole", 7, 2, 3, 4);
    CHECK_FLOATS(material, "glow", 0.5f);
    CHECK_FLOATS(loading, "material", 1, 0.5f, 1, 1);

    // Each told of, and nothing changed.
    cog_gfx_buffer buffer =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM, COG_BYTES(((float[4]){})));
    scene_api->material_set_binding(material, "buffered", (cog_gfx_bind){.buffer = buffer});
    SET(material, "buffered", 1);
    SET(material, "missing", 1);
    SET(material, "twice", 1);
    SET(material, "turn", 1);
    SET(material, "steps", 9, 9, 9, 9, 9, 9, 9, 9, 9);
    scene_api->material_set_var(material, nullptr, (const float[]){1}, 1);
    scene_api->material_set_var(material, "speed", nullptr, 1);
    scene_api->material_set_var(material, "speed", (const float[]){1}, 0);
    const cog_material_var nameless = {.values = (const float[]){1}, .count = 1};
    const cog_material_desc nothing_listed = {.shader = shader, .var_count = 1},
                            wrong_listed = {.shader = shader, .vars = &nameless, .var_count = 1};
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), &nothing_listed).id);
    CHECK_EQ_UINT(0, scene_api->material_create(core_api->new_resource_id(), &wrong_listed).id);
    CHECK(platform_api->test_step());
    CHECK(has_data(material, "values", COG_BYTES(expected)));
    // It draws with zeros, which nobody set.
    cog_gfx_bind bind;
    CHECK(!scene_api->material_get_binding(material, "others", &bind) && !bind.data.size);
}

BODY(setting_vars)

TEST_CHILD(sets_vars) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register("loading.unlit", 0, load_unlit, nullptr);
    run_offscreen(body_setting_vars);
}

TEST(a_var_changes_its_own_bytes_of_a_uniform_alone_and_one_that_cannot_be_set_is_told_of) {
    struct test_child child;
    SPAWN(sets_vars, &child);
    CHECK_EQ_INT(0, child.exit_code);
    static const char *const told[] = {
        ": its var \"buffered\" is in \"buffered\", which is bound to a buffer",
        ": its shader has no var \"missing\"",
        ": its shader has more than one var \"twice\"",
        ": its var \"turn\" is a matrix",
        ": its var \"steps\" holds 8 numbers, not 9",
        "scene_api->material_set_var: name is NULL",
        "scene_api->material_set_var: values is NULL",
        "scene_api->material_set_var: count is 0",
        "scene_api->material_set_struct_defaults: type is NULL",
        "scene_api->material_set_struct_defaults: the values of \"Weather\" are empty",
        "scene_api->material_create: desc->vars is NULL with a count of 1",
        "scene_api->material_create: desc->vars[0]: name is NULL",
    };
    for (size_t i = 0; i < sizeof told / sizeof *told; i++)
        test_check(strstr(child.output, told[i]), __FILE__, __LINE__, told[i]);
}

// ---- a var drawn

static const char look_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Look { dim: f32, color: vec3f }\n"
    "@group(1) @binding(0) var<uniform> look: Look;\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0);\n"
    "}\n"
    "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(look.color * (1.0 - look.dim), 1.0); }\n";

static void load_colored(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, look_wgsl, nullptr, 0);
}

static void drawing_vars(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_shader shader = gfx_api->shader_get("colored.wgsl");
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    cog_material untouched =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    square((cog_entity){}, -100, 0, material);
    square((cog_entity){}, 100, 0, untouched);
    SET(material, "color", 1, 0, 0);
    CHECK(settle_shader(shader));
    PROBE({AT(-100, 0), RED}, {AT(100, 0), BLACK});
    SET(material, "color", 0, 1);
    PROBE({AT(-100, 0), GREEN});

    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    SET(material, "color", 1);
    CHECK(settle_shader(shader));
    PROBE({AT(-100, 0), YELLOW}, {AT(100, 0), BLACK});
}

BODY(drawing_vars)

TEST_CHILD(draws_vars) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("colored.wgsl", 0, load_colored, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_vars);
}

TEST(a_var_set_while_its_shader_loads_is_drawn_once_it_has_and_one_set_later_from_the_next_frame) {
    struct test_child child;
    SPAWN(draws_vars, &child);
    check_child(&child);
}
