// The textures and samplers of materials' files (api.md, scene; architecture.md, Scene, Materials), each body a
// child's: a list of images drawn as an array and as a cube, its images colour or data as the file and the names say,
// under samplers of an id, described in place and set by nobody, then again after a lost device and once the file is
// loaded again; what code set meanwhile over the file's; and, on headless, what is told of and left out, and what fails
// a file, each with its line.

#include "gfx/builtin/base/base.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/images.h"
#include "offscreen.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include <stdio.h>
#include <string.h>

// The length of an array.
#define COUNT(array) (sizeof array / sizeof *array)

// Across the quad, five columns: the third layer of grounds, the first of normal_texture and of height_texture, the
// cube's face up, and paint.
static const char ground_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(1) @binding(0) var sharp: sampler;\n"
    "@group(1) @binding(1) var unset: sampler;\n"
    "@group(1) @binding(2) var grounds: texture_2d_array<f32>;\n"
    "@group(1) @binding(3) var normal_texture: texture_2d_array<f32>;\n"
    "@group(1) @binding(4) var height_texture: texture_2d_array<f32>;\n"
    "@group(1) @binding(5) var sky: texture_cube<f32>;\n"
    "@group(1) @binding(6) var paint: texture_2d<f32>;\n"
    "struct Corner { @builtin(position) at: vec4f, @location(0) across: f32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Corner {\n"
    "    return Corner(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), (p.x + 0.5) * 5.0);\n"
    "}\n"
    "@fragment fn fs_color(corner: Corner) -> @location(0) vec4f {\n"
    "    let uv = vec2f(0.5);\n"
    "    var columns = array<vec4f, 5>(textureSampleLevel(grounds, unset, uv, 2, 0.0),\n"
    "        textureSampleLevel(normal_texture, sharp, uv, 0, 0.0),\n"
    "        textureSampleLevel(height_texture, sharp, uv, 0, 0.0),\n"
    "        textureSampleLevel(sky, sharp, vec3f(0.0, 1.0, 0.0), 1.0), textureSampleLevel(paint, unset, uv, 0.0));\n"
    "    return vec4f(columns[u32(corner.across)].rgb, 1.0);\n"
    "}\n";

// Shapes that a file's textures take or do not, none of them drawn. land is a plugin's, in the group it gives.
static const char shapes_wgsl[] =
    "@group(1) @binding(0) var one: texture_2d<f32>;\n"
    "@group(1) @binding(1) var many: texture_2d_array<f32>;\n"
    "@group(1) @binding(2) var six: texture_cube<f32>;\n"
    "@group(1) @binding(3) var deep: texture_3d<f32>;\n"
    "@group(1) @binding(4) var numbers: texture_2d<u32>;\n"
    "@group(1) @binding(5) var plain: sampler;\n"
    "@group(1) @binding(6) var compared: sampler_comparison;\n"
    "@group(3) @binding(0) var land: texture_2d_array<f32>;\n"
    "@vertex fn vs_color() -> @builtin(position) vec4f { return vec4f(0.0); }\n";

#define GREY "\"grey.png\""
#define SHAPES(key, value) "{\"shader\": \"shapes.wgsl\", \"" key "\": {\n" value "}}"

static const struct {
    const char *path, *text;
} texts[] = {
    {"ground.wgsl", ground_wgsl},
    {"shapes.wgsl", shapes_wgsl},
    {"ground.material.json",
     "{\"shader\": \"ground.wgsl\",\n"
     " \"textures\": {\"grounds\": [\"checker.png\", \"rgba.png\", " GREY "], \"normal_texture\": [" GREY "],\n"
     "   \"height_texture\": {\"images\": [" GREY "], \"linear\": true}, \"paint\": " GREY ",\n"
     "   \"sky\": [" GREY ", " GREY ", \"checker.png\", " GREY ", " GREY ", " GREY "]},\n"
     " \"samplers\": {\"sharp\": {\"filter\": \"nearest\", \"address\": \"clamp\"}}}"},
    {"set.material.json",
     SHAPES("textures", "\"one\": " GREY ", \"many\": [" GREY "]},\n"
                        "\"samplers\": {\"plain\": {\"address\": \"mirror\", \"anisotropy\": 4},\n"
                        "\"compared\": \"cog:samplers/linear_clamp\"")},
    {"unknown.material.json",
     SHAPES("textures", "\"many\": {\"images\": [" GREY "],\n\"lod\": 1},\n\"plain\": " GREY ",\n\"land\": [" GREY "],\n"
                        "\"one\": \"missing.png\"},\n"
                        "\"samplers\": {\"plain\": {\"wrap\": \"clamp\"},\n\"one\": \"cog:samplers/linear_clamp\"")},
    {"lit.material.json", "{\"textures\": {\n\"base_color_texture\": \"notes.txt\"}}"},
    {"notes.txt", "no image"},
};

static const struct {
    const char *path, *text, *told;
} wrong_files[] = {
    {"one.material.json", SHAPES("textures", "\"one\": [" GREY "]"),
     "\": line 2: \"one\" is a texture_2d<f32>, and takes the id of one image"},
    {"many.material.json", SHAPES("textures", "\"many\": " GREY),
     "\": line 2: \"many\" is a texture_2d_array<f32>, and takes a list of images"},
    {"none.material.json", SHAPES("textures", "\"many\": {\"linear\": true}"),
     "\": line 2: \"many\" is a texture_2d_array<f32>, of 1 to 256 images, not 0"},
    {"five.material.json", SHAPES("textures", "\"six\": [" GREY ", " GREY ", " GREY ", " GREY ", " GREY "]"),
     "\": line 2: \"six\" is a texture_cube<f32>, of 6 images, not 5"},
    {"deep.material.json", SHAPES("textures", "\"deep\": [" GREY "]"),
     "\": line 2: \"deep\" is a texture_3d<f32>, which no image is"},
    {"numbers.material.json", SHAPES("textures", "\"numbers\": " GREY),
     "\": line 2: \"numbers\" is a texture_2d<u32>, which no image is"},
    {"missing.material.json", SHAPES("textures", "\"many\": [" GREY ", \"missing.png\"]"),
     "\": line 2: the image \"missing.png\" of \"many\" is not found"},
    {"path.material.json", SHAPES("textures", "\"many\": [\"../grey.png\"]"),
     "\": line 2: \"many\": paths may not contain \"..\""},
    {"uneven.material.json", SHAPES("textures", "\"many\": [" GREY ", " GREY ", \"wide.png\"]"),
     "#many\": texture: its image 2 is 4x2, not 4x4 as image 0"},
    {"filter.material.json", SHAPES("samplers", "\"plain\": {\"filter\": \"sharp\"}"),
     "\": line 2: filter has no value \"sharp\""},
    {"seventeen.material.json", SHAPES("samplers", "\"plain\": {\"anisotropy\": 17}"),
     "\": line 2: anisotropy is not 1 to 16"},
    {"nearest.material.json", SHAPES("samplers", "\"plain\": {\"filter\": \"nearest\", \"anisotropy\": 4}"),
     "\": line 2: anisotropy above 1 needs the filter \"linear\""},
    {"compared.material.json", SHAPES("samplers", "\"compared\": {}"),
     "\": line 2: \"compared\" is a sampler_comparison, and takes the id of one"},
    {"sampler.material.json", SHAPES("samplers", "\"plain\": \"cog:samplers/none\""),
     "\": line 2: the sampler \"cog:samplers/none\" of \"plain\" failed"},
};

static cog_bytes get_bytes(const char *path) {
    static const struct {
        const char *path;
        cog_bytes bytes;
    } images[] = {
        {"grey.png", COG_BYTES(grey_128_png)},
        {"rgba.png", COG_BYTES(rgba_png)},
        {"checker.png", COG_BYTES(checker_png)},
        {"wide.png", COG_BYTES(grey_4x2_png)},
    };
    for (size_t i = 0; i < COUNT(images); i++)
        if (strcmp(path, images[i].path) == 0) return images[i].bytes;
    for (size_t i = 0; i < COUNT(texts); i++)
        if (strcmp(path, texts[i].path) == 0) return (cog_bytes){texts[i].text, strlen(texts[i].text)};
    for (size_t i = 0; i < COUNT(wrong_files); i++)
        if (strcmp(path, wrong_files[i].path) == 0)
            return (cog_bytes){wrong_files[i].text, strlen(wrong_files[i].text)};
    return (cog_bytes){};
}

// ---- drawn

static const char ground_id[] = "ground.material.json";

// Whether the quad draws each image as it is held: grey as colour keeps its 128, and as data is brighter, as the
// checker's second mip is.
static void check_columns(void) {
    settle_id(ground_id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ground_id));
    CHECK(settle_shader(gfx_api->shader_get("ground.wgsl")));
    PROBE({AT(-40, 0), {128, 128, 128, 255}, 1}, {AT(-20, 0), {188, 188, 188, 255}, 1},
          {AT(0, 0), {188, 188, 188, 255}, 1}, {AT(20, 0), {188, 188, 188, 255}, 1},
          {AT(40, 0), {128, 128, 128, 255}, 1});
}

static void drawing_a_files_textures(void) {
    mount_file_bytes(get_bytes);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    square((cog_entity){}, 0, 0, scene_api->material_get(ground_id));
    check_columns();

    platform_api->test_lose_device();
    while (core_api->get_resource_state(ground_id) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    check_columns();

    core_api->resource_reload(ground_id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(ground_id));
    check_columns();
}

BODY(drawing_a_files_textures)

TEST_CHILD(draws_a_files_textures) {
    test_register_builtins();
    cog_material_loader_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_files_textures);
}

TEST(a_materials_file_draws_its_images_arrays_and_cube_and_again_after_a_loss_and_a_reload) {
    struct test_child child;
    SPAWN(draws_a_files_textures, &child);
    check_child(&child);
}

// ---- what a material holds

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

static cog_gfx_bind get_bind(cog_material material, const char *name) {
    cog_gfx_bind bind;
    scene_api->material_get_binding(material, name, &bind);
    return bind;
}

static void loading_textures(void) {
    mount_file_bytes(get_bytes);
    static const char id[] = "set.material.json";
    const cog_material material = scene_api->material_get(id);
    // Set while the file loads, it stays, though the file has it too.
    const cog_gfx_texture white = gfx_api->texture_get("cog:textures/white");
    scene_api->material_set_binding(material, "one", (cog_gfx_bind){.texture = white});
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(id));
    CHECK_EQ_UINT(white.id, get_bind(material, "one").texture.id);
    CHECK_EQ_UINT(core_api->resource_id("set.material.json#many").id, get_bind(material, "many").texture.id);
    CHECK_EQ_UINT(gfx_api->sampler_get("cog:samplers/linear_clamp").id, get_bind(material, "compared").sampler.id);
    const cog_gfx_sampler plain = get_bind(material, "plain").sampler;
    CHECK_EQ_UINT(core_api->resource_id("set.material.json#plain").id, plain.id);
    const cog_gfx_object *made =
        core_api->resource_object(plain.id, &cog_gfx_sampler_resource, "test", nullptr, nullptr);
    CHECK(made && made->sampler.filter == COG_GFX_FILTER_LINEAR && made->sampler.address == COG_GFX_ADDRESS_MIRROR &&
          made->sampler.anisotropy == 4);
    // What the file made goes with it.
    core_api->resources_unload(&(const char *){id}, 1);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(get_bind(material, "many").texture));
}

BODY(loading_textures)

TEST_CHILD(loads_textures) {
    compose();
    run_offscreen(body_loading_textures);
}

TEST(a_materials_file_makes_its_lists_and_samplers_its_own_and_what_code_sets_meanwhile_stays_over_it) {
    struct test_child child;
    SPAWN(loads_textures, &child);
    check_child(&child);
}

// ---- what is told of

static void loading_unknown_names(void) {
    mount_file_bytes(get_bytes);
    const cog_material material = scene_api->material_get("unknown.material.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("unknown.material.json"));
    CHECK(get_bind(material, "many").texture.id && !get_bind(material, "land").texture.id);
    scene_api->material_get("lit.material.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("lit.material.json"));
}

BODY(loading_unknown_names)

TEST_CHILD(loads_unknown_names_of_textures) {
    compose();
    run_offscreen(body_loading_unknown_names);
}

TEST(an_unknown_texture_or_sampler_in_a_materials_file_and_an_image_that_is_missing_are_warned_of_with_the_line) {
    struct test_child child;
    SPAWN(loads_unknown_names_of_textures, &child);
    CHECK_EQ_INT(0, child.exit_code);
    static const char *const told[] = {
        "WARN: \"unknown.material.json\": line 3: a list of images has no key \"lod\"\n",
        "WARN: \"unknown.material.json\": line 4: the shader \"shapes.wgsl\" has no texture \"plain\"\n",
        "WARN: \"unknown.material.json\": line 5: the shader \"shapes.wgsl\" has no texture \"land\"\n",
        "WARN: \"unknown.material.json\": line 7: a sampler has no key \"wrap\"\n",
        "WARN: \"unknown.material.json\": line 8: the shader \"shapes.wgsl\" has no sampler \"one\"\n",
        "WARN: \"unknown.material.json\": line 6: the image \"missing.png\" of \"one\" failed\n",
        "WARN: \"lit.material.json\": line 2: the image \"notes.txt\" of \"base_color_texture\" is not loaded as a "
        "texture\n",
    };
    for (size_t i = 0; i < COUNT(told); i++)
        test_check(strstr(child.output, told[i]), __FILE__, __LINE__, told[i]);
}

// ---- what fails a file

static void loading_wrong_files(void) {
    mount_file_bytes(get_bytes);
    for (size_t i = 0; i < COUNT(wrong_files); i++) scene_api->material_get(wrong_files[i].path);
    for (size_t i = 0; i < COUNT(wrong_files); i++)
        test_check(settle(wrong_files[i].path) == COG_RESOURCE_FAILED, __FILE__, __LINE__, wrong_files[i].path);
}

BODY(loading_wrong_files)

TEST_CHILD(loads_wrong_textures) {
    compose();
    run_offscreen(body_loading_wrong_files);
}

TEST(a_wrong_texture_or_sampler_in_a_materials_file_fails_it_with_the_line) {
    struct test_child child;
    SPAWN(loads_wrong_textures, &child);
    CHECK_EQ_INT(0, child.exit_code);
    for (size_t i = 0; i < COUNT(wrong_files); i++) {
        char told[256];
        snprintf(told, sizeof told, "\"%s%s", wrong_files[i].path, wrong_files[i].told);
        test_check(strstr(child.output, told), __FILE__, __LINE__, told);
    }
}
