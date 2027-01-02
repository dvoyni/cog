// Models loaded as prefabs (architecture.md, Models), each file a text here, or bytes made of one: as a .gltf and as a
// .glb, what the prefab, its meshes and its materials are made of, on lit and on a shader its traits name, its images,
// what meshopt packed, a copy drawn, its nodes' tree, names and transforms, what an artist wrote on them, its lights
// and cameras, what fails a file, by its message, and the pieces it loads in, in another order, cut short and on the
// workers at once.
// cog_test_run runs once per process, so each body is a child's, on headless but where only pixels tell.

#include "allocations.h"
#include "gltf/good_files.h"
#include "gfx/images.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- the files

// A triangle: 36 bytes of 3 positions, (0, 0, 0), (1, 0, 0) and (0, 1, 0), then 6 of its 16-bit indices, 0, 1 and 2.
#define TRIANGLE_BASE64 "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIA"
static const float triangle_positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
static const uint16_t triangle_indices[3] = {0, 1, 2};

#define ASSET "{\"version\": \"2.0\"}"
#define NODES "{\"mesh\": 0}"
#define PRIMITIVE "{\"attributes\": {\"POSITION\": 0}, \"indices\": 1}"
#define POSITIONS "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"
#define INDICES "{\"bufferView\": 1, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\"}"
#define VIEWS "{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 0, \"byteOffset\": 36, \"byteLength\": 6}"
#define PACKED_BUFFER "{\"byteLength\": 42}"
#define BUFFER "{\"byteLength\": 42, \"uri\": \"data:application/octet-stream;base64," TRIANGLE_BASE64 "\"}"

// The extras stand where glTF lets anything stand, and are passed over.
#define MODEL(asset, nodes, primitive, accessors, views, buffers)                                                      \
    "{\"asset\": " asset ", \"extras\": [{\"buffers\": 1}],\n"                                                         \
    "\"nodes\": [" nodes "],\n"                                                                                        \
    "\"meshes\": [{\"primitives\": [" primitive "]}],\n"                                                               \
    "\"accessors\": [" accessors "],\n"                                                                                \
    "\"bufferViews\": [" views "],\n"                                                                                  \
    "\"buffers\": [" buffers "]}\n"

// The triangle once for each primitive, with the file's materials and the extensions that it requires.
#define WITH_MATERIALS(primitives, materials, required)                                                                \
    MODEL(ASSET, NODES, primitives, POSITIONS ", " INDICES, VIEWS,                                                     \
          BUFFER "],\n\"extensionsRequired\": [" required "],\n\"materials\": [" materials)
#define PRIMITIVE_OF(material) "{\"attributes\": {\"POSITION\": 0}, \"indices\": 1, \"material\": " material "}"

#define TRIANGLE(buffer) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, buffer)

// A .glb being made: its header, then each chunk.
typedef struct packed_file {
    _Alignas(uint32_t) uint8_t bytes[1024];
    uint32_t size;
} packed_file;

static void add_uint32(packed_file *file, uint32_t value) {
    memcpy(file->bytes + file->size, &value, sizeof value);
    file->size += sizeof value;
}

// Adds a chunk, filled up to a multiple of 4 bytes with spaces, as a JSON's is.
static void add_chunk(packed_file *file, const char *type, const void *bytes, uint32_t size) {
    const uint32_t padded_size = (size + 3) / 4 * 4;
    add_uint32(file, padded_size);
    memcpy(file->bytes + file->size, type, 4);
    memset(file->bytes + file->size + 4, ' ', padded_size);
    memcpy(file->bytes + file->size + 4, bytes, size);
    file->size += 4 + padded_size;
}

// The triangle's file as a .glb of a glTF version, its data packed inside it where has_data.
static cog_bytes make_packed_file(uint32_t version, bool has_data) {
    static packed_file file;
    static const char json[] = TRIANGLE(PACKED_BUFFER);
    file = (packed_file){};
    memcpy(file.bytes, "glTF", 4);
    file.size = 4;
    add_uint32(&file, version);
    add_uint32(&file, 0);
    add_chunk(&file, "JSON", json, sizeof json - 1);
    uint8_t data[42];
    memcpy(data, triangle_positions, 36);
    memcpy(data + 36, triangle_indices, 6);
    if (has_data) add_chunk(&file, "BIN", data, sizeof data);
    memcpy(file.bytes + 8, &file.size, 4);
    return (cog_bytes){file.bytes, file.size};
}

static cog_bytes get_text_bytes(const char *text) {
    return (cog_bytes){text, strlen(text)};
}

static cog_bytes file_bytes; // the file loaded, whatever its id

static cog_bytes data_bytes; // of the file "data.bin" beside it

static cog_bytes traits_bytes; // of the file loaded, but for those of model_traits

// Of the game's own: one that declares some of lit's names and a texture and a uniform of its own, and one that
// declares a texture alone.
static const char water_wgsl[] =
    "#include cog:wgsl/scene\n#include cog:wgsl/material\n"
    "@group(1) @binding(0) var<uniform> material: CogLitMaterial;\n"
    "@group(1) @binding(1) var base_color_texture: texture_2d<f32>;\n"
    "@group(1) @binding(2) var normal_texture: texture_2d<f32>;\n"
    "@group(1) @binding(3) var occlusion_texture: texture_2d<f32>;\n"
    "@group(1) @binding(4) var material_sampler: sampler;\n"
    "@group(1) @binding(5) var noise_texture: texture_2d<f32>;\n"
    "@group(1) @binding(6) var<uniform> depth: vec4f;\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> @builtin(position) vec4f {\n"
    "    return scene.projection * scene.view * cog_world(i) * vec4f(p, 1);\n}\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "    let uv = vec2f(0.5);\n"
    "    let texel = textureSample(base_color_texture, material_sampler, uv)\n"
    "        * textureSample(occlusion_texture, material_sampler, uv).r\n"
    "        * textureSample(noise_texture, material_sampler, uv);\n"
    "    let up = textureSample(normal_texture, material_sampler, uv).b;\n"
    "    return vec4f((material.base_color * texel * depth).rgb * up, 1);\n}\n";
static const char plain_wgsl[] =
    "@group(1) @binding(0) var emissive_texture: texture_2d<f32>;\n"
    "@vertex fn vs_color(@location(0) p: vec3f) -> @builtin(position) vec4f { return vec4f(p, 1); }\n";

// One with features, an array and samplers, and one that does without its emissive texture.
static const char ground_wgsl[] =
    "#const REPEATS = 1\n"
    "@group(1) @binding(0) var grounds: texture_2d_array<f32>;\n"
    "@group(1) @binding(1) var material_sampler: sampler;\n"
    "@group(1) @binding(2) var emissive_texture: texture_2d<f32>;\n"
    "@group(1) @binding(3) var<uniform> depth: vec4f;\n"
    "@vertex fn vs_color(@location(0) p: vec3f) -> @builtin(position) vec4f { return vec4f(p, 1); }\n"
    "@fragment fn fs_color() -> @location(0) vec4f {\n"
    "#if HAS_EMISSIVE_TEXTURE\n"
    "    return textureSample(emissive_texture, material_sampler, vec2f(0.5));\n"
    "#endif\n"
    "    return depth * textureSample(grounds, material_sampler, vec2f(0.5), 0) * f32(REPEATS);\n}\n";
static const char gold_text[] = "{\"vars\": {\"base_color\": \"#ffd700\", \"metallic\": 1}}";

static const char rough_traits[] = "{\"linear\": true}";

static const struct {
    const char *path, *text;
} model_traits[] = {
    {"unitless.gltf.traits", "{\"game\": {\"light_scale\": 5}, \"light_scale\": 1}"},
    {"dark.gltf.traits", "{\"light_scale\": 0}"},
};

// The files beside it: the triangle's data in two among them, and images.
static cog_bytes get_file(const char *path) {
    if (strcmp(path, "data.bin") == 0) return data_bytes;
    if (strcmp(path, "models/hero 1.bin") == 0) return (cog_bytes){triangle_positions, sizeof triangle_positions};
    if (strcmp(path, "shared/indices.bin") == 0) return (cog_bytes){triangle_indices, sizeof triangle_indices};
    if (strcmp(path, "shaders/water.wgsl") == 0) return get_text_bytes(water_wgsl);
    if (strcmp(path, "shaders/plain.wgsl") == 0) return get_text_bytes(plain_wgsl);
    if (strcmp(path, "shaders/broken.wgsl") == 0) return get_text_bytes("#include gone.wgsl");
    if (strcmp(path, "shaders/ground.wgsl") == 0) return get_text_bytes(ground_wgsl);
    if (strcmp(path, "gold.material.json") == 0) return get_text_bytes(gold_text);
    if (strcmp(path, "broken.material.json") == 0) return get_text_bytes("{\"cull\": 1}");
    for (size_t i = 0; i < sizeof model_traits / sizeof *model_traits; i++)
        if (strcmp(path, model_traits[i].path) == 0) return get_text_bytes(model_traits[i].text);
    if (strstr(path, ".gltf.traits")) return traits_bytes;
    if (strcmp(path, "shared/broken.png") == 0) return get_text_bytes("no image");
    if (strcmp(path, "shared/rough.png.traits") == 0) return (cog_bytes){rough_traits, sizeof rough_traits - 1};
    if (strstr(path, "shared/") && strstr(path, ".png") && !strstr(path, ".traits")) return COG_BYTES(grey_128_png);
    const char *const other = strrchr(path, '.');
    return strstr(".traits.png.bin.wgsl", other ? other : path) ? (cog_bytes){} : file_bytes;
}

// ---- running

static char logged[2048];
static uint32_t made_mesh_count; // since the last load, where scene is wrapped

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads bytes to its end as the file of that id.
static cog_prefab load(const char *id, cog_bytes bytes) {
    file_bytes = bytes;
    *logged = '\0';
    made_mesh_count = 0;
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static int run_body(void *checks) {
    mount_file_bytes(get_file);
    ((void (*)(void))checks)();
    return 0;
}

// Runs checks in this child's engine, composed already.
static void run(void (*checks)(void)) {
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {64, 64}, .offscreen = true, .no_audio = true}, run_body,
                                 (void *)checks));
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// ---- what a model is made of

// What scene was given to make a mesh of, by a wrapper of it, as a game's plugin wraps an api.
typedef struct made_mesh {
    cog_resource res;
    cog_mesh_layout layout;
    _Alignas(float) uint8_t vertices[288];
    uint32_t indices[12];
    size_t vertices_size, indices_size;
} made_mesh;

// The first of those made since the last load, in the order of their sub-ids, whichever was made first.
static made_mesh made_meshes[6];

static const cog_scene_api *wrapped_scene;

static cog_mesh note_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    if (made_mesh_count < sizeof made_meshes / sizeof *made_meshes) {
        uint32_t at = made_mesh_count;
        const char *id = core_api->resource_id_of(res.id);
        for (; at && strcmp(core_api->resource_id_of(made_meshes[at - 1].res.id), id) > 0; at--)
            made_meshes[at] = made_meshes[at - 1];
        made_mesh *made = &made_meshes[at];
        *made = (made_mesh){
            .res = res, .layout = layout, .vertices_size = vertices.size, .indices_size = indices.size};
        if (vertices.size <= sizeof made->vertices) memcpy(made->vertices, vertices.ptr, vertices.size);
        if (indices.size && indices.size <= sizeof made->indices) memcpy(made->indices, indices.ptr, indices.size);
    }
    made_mesh_count++;
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

// The materials that scene was given to make, in their order, each with its numbers.
typedef struct made_material {
    uint64_t id;
    cog_material_desc desc;
    float values[12];
    size_t values_size;
    uint64_t textures[7]; // in the order of texture_names
    uint64_t sampler;
    char features[32]; // one after another, a space between
    float var[4];      // the first's numbers
} made_material;

static const char *const texture_names[] = {"base_color_texture", "metallic_roughness_texture", "normal_texture",
                                            "emissive_texture", "occlusion_texture", "noise_texture", "grounds"};

static made_material made_materials[12]; // the last ones, where more are made
static uint32_t made_material_count;
static made_material *last_made_material = made_materials;

static cog_material note_material(cog_resource res, const cog_material_desc *desc) {
    last_made_material = &made_materials[made_material_count++ % (sizeof made_materials / sizeof *made_materials)];
    *last_made_material = (made_material){.id = res.id, .desc = *desc};
    // Of two of one name the later stays, as scene has it.
    for (uint32_t i = 0; i < desc->texture_count; i++)
        for (uint32_t slot = 0; slot < 7; slot++)
            if (strcmp(desc->textures[i].name, texture_names[slot]) == 0)
                last_made_material->textures[slot] = desc->textures[i].texture.id;
    for (uint32_t i = 0; i < desc->sampler_count; i++)
        if (strcmp(desc->samplers[i].name, "material_sampler") == 0)
            last_made_material->sampler = desc->samplers[i].sampler.id;
    for (uint32_t i = 0; i < desc->feature_count; i++) {
        char *features = last_made_material->features;
        const size_t length = strlen(features);
        snprintf(features + length, sizeof last_made_material->features - length, "%s%s", i ? " " : "",
                 desc->features[i]);
    }
    if (desc->var_count)
        memcpy(last_made_material->var, desc->vars->values, (desc->vars->count < 4 ? desc->vars->count : 4) * 4);
    return wrapped_scene->material_create(res, desc);
}

static void note_binding(cog_material material, const char *name, cog_gfx_bind bind) {
    made_material *made = last_made_material;
    CHECK_EQ_UINT(made->id, material.id);
    CHECK_EQ_STR("material", name);
    CHECK(bind.data.size <= sizeof made->values);
    memcpy(made->values, bind.data.ptr, bind.data.size);
    made->values_size = bind.data.size;
    wrapped_scene->material_set_binding(material, name, bind);
}

static void *wrap_scene(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.mesh_create = note_mesh;
    api.material_create = note_material;
    api.material_set_binding = note_binding;
    return &api;
}

// Checks the prefab of the triangle's file, loaded as id, and the mesh it was made with.
static void check_triangle(const char *id, cog_bytes bytes) {
    const cog_prefab prefab = load(id, bytes);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    char mesh_id[64];
    snprintf(mesh_id, sizeof mesh_id, "%s#mesh/0/0", id);
    const cog_mesh mesh = scene_api->mesh_get(mesh_id);
    const cog_mesh *shown = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->mesh_component());
    CHECK(shown);
    CHECK_EQ_UINT(mesh.id, shown->id);
    CHECK(ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->node_component()));
    CHECK(ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->transform_component()));
    char material_id[64];
    snprintf(material_id, sizeof material_id, "%s#material/default", id);
    const cog_material *material = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->material_component());
    CHECK(material);
    CHECK_EQ_UINT(scene_api->material_get(material_id).id, material->id);

    const made_mesh *made = &made_meshes[0];
    CHECK_EQ_UINT(1, made_mesh_count);
    CHECK_EQ_UINT(mesh.id, made->res.id);
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X3, made->layout.formats[0]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, made->layout.formats[1]);
    CHECK_EQ_UINT(sizeof triangle_positions, made->vertices_size);
    CHECK(memcmp(triangle_positions, made->vertices, sizeof triangle_positions) == 0);
    CHECK_EQ_UINT(3 * sizeof(uint32_t), made->indices_size);
    for (uint32_t i = 0; i < 3; i++) CHECK_EQ_UINT(triangle_indices[i], made->indices[i]);
}

static void check_containers(void) {
    core_api->on_log(keep_log, nullptr);
    check_triangle("models/hero.gltf", get_text_bytes(TRIANGLE(BUFFER)));
    // Told by its bytes, and not by its name.
    check_triangle("hero.glb", make_packed_file(2, true));
    check_triangle("named_wrong.glb", get_text_bytes(TRIANGLE(BUFFER)));
    // Its data in files beside it, one after another, with one in the JSON between them.
    check_triangle("models/beside.gltf",
                   get_text_bytes(MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES,
                                        "{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 2, \"byteLength\": 6}",
                                        "{\"byteLength\": 36, \"uri\": \"hero%201.bin\"}, " BUFFER
                                        ", {\"byteLength\": 6, \"uri\": \"../shared/./indices.bin\"}")));
}

TEST_CHILD(loads_a_triangle) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_containers);
}

TEST(a_model_is_a_prefab_with_its_mesh_whichever_way_its_file_holds_it) {
    CHECK_CHILD_PASSED(loads_a_triangle);
}

// The first and the third position alone, 24 bytes apart, and 8-bit indices of a triangle and one more.
static void check_strided_mesh(void) {
    core_api->on_log(keep_log, nullptr);
    file_bytes = get_text_bytes(MODEL(
        ASSET, NODES, PRIMITIVE,
        "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\"}, "
        "{\"bufferView\": 1, \"byteOffset\": 34, \"componentType\": 5121, \"count\": 4, \"type\": \"SCALAR\"}",
        "{\"buffer\": 0, \"byteLength\": 36, \"byteStride\": 24}, "
        "{\"buffer\": 0, \"byteOffset\": 2, \"byteLength\": 40}", BUFFER));
    const cog_mesh mesh = scene_api->mesh_get("strided.gltf#mesh/0/0");
    while (core_api->get_resource_state("strided.gltf") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_STR("", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("strided.gltf"));
    const made_mesh *made = &made_meshes[0];
    CHECK_EQ_UINT(mesh.id, made->res.id);
    CHECK_EQ_UINT(24, made->vertices_size);
    CHECK(memcmp(triangle_positions, made->vertices, 12) == 0);
    CHECK(memcmp(triangle_positions + 6, made->vertices + 12, 12) == 0);
    CHECK_EQ_UINT(12, made->indices_size);
    CHECK_EQ_UINT(0, made->indices[0]);
    CHECK_EQ_UINT(0, made->indices[1]);
    CHECK_EQ_UINT(1, made->indices[2]);
}

TEST_CHILD(loads_a_strided_mesh) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_strided_mesh);
}

TEST(a_mesh_had_by_its_sub_id_alone_reads_its_elements_by_their_stride_and_whole_triangles_only) {
    CHECK_CHILD_PASSED(loads_a_strided_mesh);
}

// ---- its materials

// A material's metal, colour and transmission, its extensions left open.
#define GLASS(metallic, color, transmission)                                                                           \
    "\"pbrMetallicRoughness\": {\"metallicFactor\": " metallic ", \"baseColorFactor\": [" color ", 1]},"               \
    " \"extensions\": {\"KHR_materials_transmission\": {" transmission "}"

static const char materials_text[] = WITH_MATERIALS(
    PRIMITIVE_OF("1") ", " PRIMITIVE_OF("1") ", " PRIMITIVE,
    "{},"
    "{\"name\": \"glass\", \"pbrMetallicRoughness\": {\"baseColorFactor\": [0.5, 0.25, 0.125, 0.75],"
    " \"metallicFactor\": 0, \"roughnessFactor\": 0.25}, \"normalTexture\": {\"scale\": 0.5},"
    " \"occlusionTexture\": {\"strength\": 0.75}, \"doubleSided\": true, \"alphaMode\": \"BLEND\","
    " \"alphaCutoff\": 0.25, \"extensions\": {\"KHR_materials_emissive_strength\": {\"emissiveStrength\": 4}},"
    " \"emissiveFactor\": [0.5, 1, 0]},"
    "{\"alphaMode\": \"MASK\", \"extensions\": {\"KHR_materials_unlit\": {}}},"
    "{\"alphaCutoff\": 1.5, \"alphaMode\": \"MASK\"},"
    "{\"alphaCutoff\": 0, \"alphaMode\": \"MASK\"},"
    // One that breaks the specification, and wants more than cog has.
    "{\"pbrMetallicRoughness\": {\"baseColorFactor\": [0.5, 0.5, 0.5]}, \"emissiveFactor\": [1, 1, 1, 1],"
    " \"alphaMode\": \"SHINY\", \"extensions\": {\"KHR_materials_clearcoat\": {\"clearcoatFactor\": 1}}},"
    // Glass: cut out, of a colour, of a metal, on a part that a texture says, and of wax.
    "{\"alphaMode\": \"MASK\", " GLASS("0", "1, 1, 1", "\"transmissionFactor\": 1") "}},"
    "{" GLASS("0", "0.25, 0.5, 0", "\"transmissionFactor\": 0.5") "}},"
    "{" GLASS("1", "1, 1, 1", "\"transmissionFactor\": 1") "}},"
    "{" GLASS("0", "1, 1, 1", "\"transmissionFactor\": 1, \"transmissionTexture\": {\"index\": 0}") "}},"
    "{" GLASS("0", "1, 1, 1", "\"transmissionFactor\": 1") ", \"KHR_materials_scatter\": {}}}",
    "\"KHR_materials_unlit\", \"KHR_materials_clearcoat\", \"KHR_materials_emissive_strength\", "
    "\"KHR_materials_transmission\"");

static const struct {
    const char *label, *shader;
    cog_gfx_blend blend;
    float alpha_cutoff;
    cog_gfx_cull cull;
    bool no_depth_write;
    size_t values_size;
    float values[12]; // the base colour, the emissive, metallic, roughness, the normal scale, the occlusion strength
} expected_materials[] = {
    {"0", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
    {"1", "cog:shaders/lit", COG_GFX_BLEND_ALPHA, 0, COG_GFX_CULL_NONE, true, 48,
     {0.5f, 0.25f, 0.125f, 0.75f, 2, 4, 0, 0, 0.25f, 0.5f, 0.75f}},
    {"2", "cog:shaders/unlit", COG_GFX_BLEND_NONE, 0.5f, COG_GFX_CULL_BACK, false, 16, {1, 1, 1, 1}},
    {"3", "cog:shaders/lit", COG_GFX_BLEND_NONE, 1.5f, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
    {"4", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
    {"5", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48,
     {0.5f, 0.5f, 0.5f, 1, 1, 1, 1, 1, 1, 1, 1}},
    {"6", "cog:shaders/lit", COG_GFX_BLEND_ALPHA, 0.125f, COG_GFX_CULL_BACK, true, 48,
     {1, 1, 1, 0.25f, 0, 0, 0, 0, 1, 1, 1}},
    {"7", "cog:shaders/lit", COG_GFX_BLEND_ALPHA, 0, COG_GFX_CULL_BACK, true, 48,
     {0.25f, 0.5f, 0, 0.8125f, 0, 0, 0, 0, 1, 1, 1}},
    {"8", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
    {"9", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1}},
    {"10", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48, {1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1}},
    {"default", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48,
     {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
};

static void check_materials(void) {
    constexpr uint32_t count = sizeof expected_materials / sizeof *expected_materials;
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab = load("hero.gltf", get_text_bytes(materials_text));
    CHECK_EQ_STR("\"hero.gltf\": it requires KHR_materials_clearcoat, which cog does not read, so it is loaded without "
                 "its effect", logged);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK_EQ_UINT(count, made_material_count);
    for (uint32_t i = 0; i < count; i++) {
        const typeof(*expected_materials) *expected = &expected_materials[i];
        const made_material *made = &made_materials[i];
        char id[64];
        snprintf(id, sizeof id, "hero.gltf#material/%s", expected->label);
        CHECK_EQ_UINT(scene_api->material_get(id).id, made->id);
        CHECK_EQ_UINT(gfx_api->shader_get(expected->shader).id, made->desc.shader.id);
        CHECK_EQ_INT(expected->blend, made->desc.blend);
        CHECK(expected->alpha_cutoff == made->desc.alpha_cutoff);
        CHECK_EQ_INT(expected->cull, made->desc.cull);
        CHECK(expected->no_depth_write == made->desc.no_depth_write);
        CHECK_EQ_UINT(expected->values_size, made->values_size);
        CHECK(memcmp(expected->values, made->values, sizeof made->values) == 0);
    }
    const cog_entity glass = ecs_api->prefab_find(prefab, (cog_entity){}, "glass");
    const cog_material *shown = ecs_api->prefab_read(prefab, glass, scene_api->material_component());
    CHECK(shown);
    CHECK_EQ_UINT(made_materials[1].id, shown->id);
}

TEST_CHILD(loads_materials) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_materials);
}

TEST(each_material_of_a_file_is_made_once_as_the_specification_has_it) {
    CHECK_CHILD_PASSED(loads_materials);
}

// ---- every attribute

// A vertex of a file, whose attributes come in no order of their locations.
typedef struct file_vertex {
    float weights_1[4];
    uint16_t own_c[3], color_1[3];
    int8_t normal[3], padding;
    uint8_t own_a, color_0[3];
    uint16_t uv_0[2], uv_2[2];
    float own_b, position[3], uv_1[2];
    int16_t tangent[4];
    int8_t uv_3[2];
    uint8_t joints_0[4], weights_0[4], filler[2];
    uint16_t joints_1[4];
    int16_t small_position[3], small_uv[2], end;
} file_vertex;

static const file_vertex file_vertices[2] = {
    {.weights_1 = {0.1f, 0.2f, 0.3f, 0.4f}, .own_c = {1, 2, 65535}, .color_1 = {4, 5, 6}, .normal = {-127, 0, 127},
     .own_a = 9, .color_0 = {10, 11, 12}, .uv_0 = {65535, 1}, .uv_2 = {2, 65535}, .own_b = 0.7f, .position = {1, 2, 3},
     .uv_1 = {-0.5f, 1.5f}, .tangent = {32767, -32767, 3, 4}, .uv_3 = {-128, 5}, .joints_0 = {1, 2, 3, 255},
     .weights_0 = {4, 5, 6, 240}, .joints_1 = {256, 257, 258, 65535}, .small_position = {-32768, 7, 32767},
     .small_uv = {-2, 3}},
    {.weights_1 = {0.5f, 0.6f, 0.7f, 0.8f}, .own_c = {21, 22, 23}, .color_1 = {24, 25, 26}, .normal = {1, 2, 3},
     .own_a = 29, .color_0 = {30, 31, 32}, .uv_0 = {33, 34}, .uv_2 = {35, 36}, .own_b = 1.7f, .position = {4, 5, 6},
     .uv_1 = {2.5f, 3.5f}, .tangent = {41, 42, 43, 44}, .uv_3 = {45, -46}, .joints_0 = {47, 48, 49, 50},
     .weights_0 = {51, 52, 53, 54}, .joints_1 = {55, 56, 57, 58}, .small_position = {59, 60, 61},
     .small_uv = {62, 63}},
};

// The same vertex in the mesh.
typedef struct mesh_vertex {
    float position[3];
    int8_t normal[4];
    uint16_t uv_0[2];
    int16_t tangent[4];
    uint8_t color_0[4], joints_0[4], weights_0[4];
    float uv_1[2], uv_2[2], uv_3[2];
    uint16_t color_1[4], joints_1[4];
    float weights_1[4];
    uint8_t own_a[2], filler[2];
    float own_b;
    uint16_t own_c[4];
} mesh_vertex;

static const mesh_vertex mesh_vertices[2] = {
    {.position = {1, 2, 3}, .normal = {-127, 0, 127, 127}, .uv_0 = {65535, 1}, .tangent = {32767, -32767, 3, 4},
     .color_0 = {10, 11, 12, 255}, .joints_0 = {1, 2, 3, 255}, .weights_0 = {4, 5, 6, 240}, .uv_1 = {-0.5f, 1.5f},
     .uv_2 = {2, 65535}, .uv_3 = {-128, 5}, .color_1 = {4, 5, 6, 65535}, .joints_1 = {256, 257, 258, 65535},
     .weights_1 = {0.1f, 0.2f, 0.3f, 0.4f}, .own_a = {9}, .own_b = 0.7f, .own_c = {1, 2, 65535, 1}},
    {.position = {4, 5, 6}, .normal = {1, 2, 3, 127}, .uv_0 = {33, 34}, .tangent = {41, 42, 43, 44},
     .color_0 = {30, 31, 32, 255}, .joints_0 = {47, 48, 49, 50}, .weights_0 = {51, 52, 53, 54}, .uv_1 = {2.5f, 3.5f},
     .uv_2 = {35, 36}, .uv_3 = {45, -46}, .color_1 = {24, 25, 26, 65535}, .joints_1 = {55, 56, 57, 58},
     .weights_1 = {0.5f, 0.6f, 0.7f, 0.8f}, .own_a = {29}, .own_b = 1.7f, .own_c = {21, 22, 23, 1}},
};

static const uint8_t mesh_formats[16] = {
    COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM8X4, COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_SNORM16X4,
    COG_GFX_VERTEX_UNORM8X4,  COG_GFX_VERTEX_UINT8X4,  COG_GFX_VERTEX_UNORM8X4,  COG_GFX_VERTEX_FLOAT32X2,
    COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_UNORM16X4, COG_GFX_VERTEX_UINT16X4,
    COG_GFX_VERTEX_FLOAT32X4, COG_GFX_VERTEX_UINT8X2,  COG_GFX_VERTEX_FLOAT32,   COG_GFX_VERTEX_UINT16X4};

// The accessors of file_vertices.
static const struct {
    const char *name, *type;
    size_t offset;
    int component;
    bool is_normalized;
} file_attributes[] = {
    // One of the artist's own too many, and one with its name escaped, _B.
    {"_D", "SCALAR", offsetof(file_vertex, own_b), 5126, false},
    {"_C", "VEC3", offsetof(file_vertex, own_c), 5123, false},
    {"_A", "SCALAR", offsetof(file_vertex, own_a), 5121, false},
    {"_\\u0042", "SCALAR", offsetof(file_vertex, own_b), 5126, false},
    {"_AA", "MAT2", offsetof(file_vertex, weights_1), 5126, false},
    {"WEIGHTS_1", "VEC4", offsetof(file_vertex, weights_1), 5126, false},
    {"JOINTS_1", "VEC4", offsetof(file_vertex, joints_1), 5123, false},
    {"COLOR_1", "VEC3", offsetof(file_vertex, color_1), 5123, true},
    {"COLOR_2", "VEC3", offsetof(file_vertex, color_1), 5123, true},
    {"TEXCOORD_3", "VEC2", offsetof(file_vertex, uv_3), 5120, false},
    {"TEXCOORD_2", "VEC2", offsetof(file_vertex, uv_2), 5123, false},
    {"TEXCOORD_1", "VEC2", offsetof(file_vertex, uv_1), 5126, false},
    {"WEIGHTS_0", "VEC4", offsetof(file_vertex, weights_0), 5121, true},
    {"JOINTS_0", "VEC4", offsetof(file_vertex, joints_0), 5121, false},
    {"COLOR_0", "VEC3", offsetof(file_vertex, color_0), 5121, true},
    {"TANGENT", "VEC4", offsetof(file_vertex, tangent), 5122, true},
    {"TEXCOORD_0", "VEC2", offsetof(file_vertex, uv_0), 5123, true},
    {"NORMAL", "VEC3", offsetof(file_vertex, normal), 5120, true},
    {"POSITION", "VEC3", offsetof(file_vertex, position), 5126, false},
    // The second primitive's.
    {"POSITION", "VEC3", offsetof(file_vertex, small_position), 5122, false},
    {"TEXCOORD_0", "VEC2", offsetof(file_vertex, small_uv), 5122, false},
};

// Of file_vertices, in "data.bin".
static const char *make_attributes_text(void) {
    constexpr size_t first_attribute_count = 19;
    static char text[8192];
    char attributes[2][1024] = {}, accessors[4096] = "";
    for (size_t i = 0; i < sizeof file_attributes / sizeof *file_attributes; i++) {
        char *names = attributes[i >= first_attribute_count];
        size_t used = strlen(names);
        snprintf(names + used, sizeof attributes[0] - used, "%s\"%s\": %zu", used ? ", " : "", file_attributes[i].name,
                 i);
        used = strlen(accessors);
        snprintf(accessors + used, sizeof accessors - used,
                 "%s{\"bufferView\": 0, \"byteOffset\": %zu, \"componentType\": %d, \"count\": 2, \"type\": \"%s\", "
                 "\"normalized\": %s}", used ? ", " : "", file_attributes[i].offset, file_attributes[i].component,
                 file_attributes[i].type, file_attributes[i].is_normalized ? "true" : "false");
    }
    snprintf(text, sizeof text,
             MODEL(ASSET, NODES, "{\"attributes\": {%s}}, {\"attributes\": {%s}}", "%s",
                   "{\"buffer\": 0, \"byteLength\": %zu, \"byteStride\": %zu}",
                   "{\"byteLength\": %zu, \"uri\": \"data.bin\"}"),
             attributes[0], attributes[1], accessors, sizeof file_vertices, sizeof *file_vertices,
             sizeof file_vertices);
    return text;
}

static void check_attributes(void) {
    core_api->on_log(keep_log, nullptr);
    data_bytes = (cog_bytes){file_vertices, sizeof file_vertices};
    const cog_prefab prefab = load("full.gltf", get_text_bytes(make_attributes_text()));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK_EQ_STR("\"full.gltf\": meshes[0].primitives[0]: a mesh has no location for its _D, _AA, COLOR_2, left out",
                 logged);
    CHECK_EQ_UINT(2, made_mesh_count);
    const made_mesh *made = &made_meshes[0];
    for (uint32_t i = 0; i < 16; i++) CHECK_EQ_UINT(mesh_formats[i], made->layout.formats[i]);
    CHECK_EQ_UINT(sizeof mesh_vertices, made->vertices_size);
    for (uint32_t i = 0; i < sizeof mesh_vertices; i++)
        CHECK_EQ_UINT(((const uint8_t *)mesh_vertices)[i], made->vertices[i]);

    static const float small_vertices[2][5] = {{-32768, 7, 32767, -2, 3}, {59, 60, 61, 62, 63}};
    made = &made_meshes[1];
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X3, made->layout.formats[0]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X2, made->layout.formats[2]);
    CHECK_EQ_UINT(sizeof small_vertices, made->vertices_size);
    CHECK(memcmp(small_vertices, made->vertices, sizeof small_vertices) == 0);
}

TEST_CHILD(loads_every_attribute) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_attributes);
}

TEST(a_mesh_has_each_attribute_of_the_file_at_its_location_as_it_is_there) {
    CHECK_CHILD_PASSED(loads_every_attribute);
}

// ---- every kind of triangles, and sparse accessors

static const struct {
    float positions[5][3], changed_position[3];
    uint8_t fan[4], changed_vertex[4];
    float normal[3];
} shape = {
    .positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 2, 0}},
    .changed_position = {7, 8, 9},
    .fan = {4, 0, 1, 2},
    .changed_vertex = {3},
    .normal = {0, 0, 1},
};

#define FIVE "\"componentType\": 5126, \"count\": 5, \"type\": \"VEC3\""

static void check_joined(const made_mesh *made, uint32_t primitive, const uint32_t *indices, uint32_t count) {
    char id[64];
    snprintf(id, sizeof id, "shapes.gltf#mesh/0/%u", primitive);
    CHECK_EQ_UINT(core_api->resource_id(id).id, made->res.id);
    CHECK_EQ_UINT(count * sizeof *indices, made->indices_size);
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_UINT(indices[i], made->indices[i]);
}

// Of shape, in "data.bin".
static const char *make_shapes_text(void) {
    static char text[2560];
    snprintf(text, sizeof text,
             MODEL(ASSET, "{\"mesh\": 0}, {\"mesh\": 0}",
                   "{\"mode\": 5, \"attributes\": {\"POSITION\": 0}}, "
                   "{\"mode\": 6, \"attributes\": {\"POSITION\": 0}, \"indices\": 1}, "
                   "{\"mode\": 0, \"attributes\": {\"POSITION\": 0}}, "
                   "{\"mode\": 3, \"attributes\": {\"POSITION\": 0}}, "
                   "{\"attributes\": {\"POSITION\": 2, \"NORMAL\": 3, \"COLOR_0\": 4}}",
                   "{\"bufferView\": 0, " FIVE "}, "
                   "{\"bufferView\": 0, \"byteOffset\": %zu, \"componentType\": 5121, \"count\": 4, "
                   "\"type\": \"SCALAR\"}, "
                   "{\"bufferView\": 0, " FIVE ", \"sparse\": {\"count\": 1, "
                   "\"indices\": {\"bufferView\": 0, \"byteOffset\": %zu, \"componentType\": 5121}, "
                   "\"values\": {\"bufferView\": 0, \"byteOffset\": %zu}}}, "
                   "{" FIVE ", \"sparse\": {\"count\": 1, "
                   "\"indices\": {\"bufferView\": 0, \"byteOffset\": %zu, \"componentType\": 5121}, "
                   "\"values\": {\"bufferView\": 0, \"byteOffset\": %zu}}}, "
                   "{" FIVE "}",
                   "{\"buffer\": 0, \"byteLength\": %zu}", "{\"byteLength\": %zu, \"uri\": \"data.bin\"}"),
             offsetof(typeof(shape), fan), offsetof(typeof(shape), changed_vertex),
             offsetof(typeof(shape), changed_position), offsetof(typeof(shape), changed_vertex),
             offsetof(typeof(shape), normal), sizeof shape, sizeof shape);
    return text;
}

static void check_shapes(void) {
    core_api->on_log(keep_log, nullptr);
    data_bytes = (cog_bytes){&shape, sizeof shape};
    const cog_prefab prefab = load("shapes.gltf", get_text_bytes(make_shapes_text()));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK_EQ_STR("\"shapes.gltf\": meshes[0].primitives[2] is of points or lines, which a mesh does not draw, left out"
                 "\n"
                 "\"shapes.gltf\": meshes[0].primitives[3] is of points or lines, which a mesh does not draw, left out",
                 logged);
    // Once each, though two nodes have them.
    CHECK_EQ_UINT(3, made_mesh_count);
    check_joined(&made_meshes[0], 0, (const uint32_t[]){0, 1, 2, 1, 3, 2, 2, 3, 4}, 9);
    check_joined(&made_meshes[1], 1, (const uint32_t[]){0, 1, 4, 1, 2, 4}, 6);
    for (uint32_t i = 0; i < 2; i++) {
        CHECK_EQ_UINT(sizeof shape.positions, made_meshes[i].vertices_size);
        CHECK(memcmp(shape.positions, made_meshes[i].vertices, sizeof shape.positions) == 0);
    }

    // The fourth position and normal changed, the other normals and every colour zeros.
    check_joined(&made_meshes[2], 4, nullptr, 0);
    float expected[5][9] = {};
    for (uint32_t i = 0; i < 5; i++) memcpy(expected[i], shape.positions[i], sizeof shape.positions[i]);
    memcpy(expected[3], shape.changed_position, sizeof shape.changed_position);
    memcpy(expected[3] + 3, shape.normal, sizeof shape.normal);
    CHECK_EQ_UINT(sizeof expected, made_meshes[2].vertices_size);
    CHECK(memcmp(expected, made_meshes[2].vertices, sizeof expected) == 0);
}

TEST_CHILD(loads_shapes) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_shapes);
}

TEST(strips_and_fans_become_lists_points_and_lines_are_left_out_and_sparse_elements_are_read) {
    CHECK_CHILD_PASSED(loads_shapes);
}

// ---- tangents made for a normal map

typedef struct surface_vertex {
    float position[3], normal[3], uv[2], tangent[4];
} surface_vertex;

// Two triangles facing +Z that share the edge x = 0, the image mirrored there: U grows away from it on both sides, and
// V down. The same in whole numbers, and tangents that no one would make.
static const struct {
    surface_vertex vertices[4];
    struct {
        int16_t position[3], filler_0;
        int8_t normal[3], filler_1;
        uint8_t uv[2], filler_2[2];
    } small[4];
    uint8_t indices[6];
} mirrored = {
    .vertices = {{{0, 0, 0}, {0, 0, 1}, {0, 1}, {5, 6, 7, 8}},
                 {{1, 0, 0}, {0, 0, 1}, {1, 1}, {5, 6, 7, 8}},
                 {{0, 1, 0}, {0, 0, 1}, {0, 0}, {5, 6, 7, 8}},
                 {{-1, 0, 0}, {0, 0, 1}, {1, 1}, {5, 6, 7, 8}}},
    // Turned to face -X, its image upright.
    .small = {{{-9, 0, 0}, 0, {-127, 0, 0}, 0, {0, 255}},
              {{-9, 0, 7}, 0, {-127, 0, 0}, 0, {255, 255}},
              {{-9, 7, 0}, 0, {-127, 0, 0}, 0, {0, 0}},
              {{-9, 7, 7}, 0, {-127, 0, 0}, 0, {255, 0}}},
    .indices = {0, 1, 2, 0, 2, 3},
};

#define MIRRORED(material, attributes)                                                                                 \
    "{\"material\": " material ", \"indices\": 7, \"attributes\": {\"POSITION\": 0" attributes "}}"
#define FOUR(view, offset, type, kind)                                                                                 \
    "{\"bufferView\": " view ", \"byteOffset\": " offset ", \"componentType\": " type ", \"count\": 4, "              \
    "\"type\": \"" kind "\"}, "
#define NORMALIZED_FOUR(view, offset, type, kind)                                                                      \
    "{\"normalized\": true, \"bufferView\": " view ", \"byteOffset\": " offset ", \"componentType\": " type ", "       \
    "\"count\": 4, \"type\": \"" kind "\"}, "

static void check_tangent(const float *expected, const float *tangent) {
    for (uint32_t i = 0; i < 4; i++) CHECK(fabsf(expected[i] - tangent[i]) < 1e-6f);
}

// Of mirrored, in "data.bin".
static const char *make_tangents_text(void) {
    static char text[3072];
    snprintf(text, sizeof text,
             MODEL(ASSET, NODES,
                   MIRRORED("0", ", \"NORMAL\": 1, \"TEXCOORD_0\": 2") ", "
                   "{\"material\": 0, \"attributes\": {\"POSITION\": 4, \"NORMAL\": 5, \"TEXCOORD_0\": 6}}, "
                   MIRRORED("0", ", \"NORMAL\": 1, \"TEXCOORD_0\": 2, \"TANGENT\": 3") ", "
                   MIRRORED("1", ", \"NORMAL\": 1, \"TEXCOORD_0\": 2") ", "
                   MIRRORED("0", ", \"TEXCOORD_0\": 2") ", "
                   MIRRORED("0", ", \"NORMAL\": 1"),
                   FOUR("0", "0", "5126", "VEC3") FOUR("0", "12", "5126", "VEC3") FOUR("0", "24", "5126", "VEC2")
                   FOUR("0", "32", "5126", "VEC4") FOUR("1", "0", "5122", "VEC3")
                   NORMALIZED_FOUR("1", "8", "5120", "VEC3") NORMALIZED_FOUR("1", "12", "5121", "VEC2")
                   "{\"bufferView\": 2, \"componentType\": 5121, \"count\": 6, \"type\": \"SCALAR\"}",
                   "{\"buffer\": 0, \"byteLength\": 192, \"byteStride\": 48}, "
                   "{\"buffer\": 0, \"byteOffset\": 192, \"byteLength\": 64, \"byteStride\": 16}, "
                   "{\"buffer\": 0, \"byteOffset\": 256, \"byteLength\": 6}",
                   "{\"byteLength\": %zu, \"uri\": \"data.bin\"}], \"images\": [{\"uri\": \"shared/rough.png\"}], "
                   "\"textures\": [{\"source\": 0}], \"materials\": [{\"normalTexture\": {\"index\": 0}}, {}"),
             sizeof mirrored);
    return text;
}

static void check_tangents(void) {
    core_api->on_log(keep_log, nullptr);
    data_bytes = (cog_bytes){&mirrored, sizeof mirrored};
    const cog_prefab prefab = load("tangents.gltf", get_text_bytes(make_tangents_text()));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(6, made_mesh_count);

    // The two vertices of the edge once more at the end, for the second triangle.
    const made_mesh *made = &made_meshes[0];
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X4, made->layout.formats[3]);
    CHECK_EQ_UINT(6 * sizeof(surface_vertex), made->vertices_size);
    CHECK_EQ_UINT(6 * sizeof(uint32_t), made->indices_size);
    static const uint32_t sources[6] = {0, 1, 2, 3, 0, 2}, indices[6] = {0, 1, 2, 4, 5, 3};
    for (uint32_t i = 0; i < 6; i++) {
        const surface_vertex *vertex = (const surface_vertex *)made->vertices + i;
        CHECK(memcmp(&mirrored.vertices[sources[i]], vertex, offsetof(surface_vertex, tangent)) == 0);
        const float side = i < 3 ? 1 : -1;
        check_tangent((const float[]){side, 0, 0, side}, vertex->tangent);
        CHECK_EQ_UINT(indices[i], made->indices[i]);
    }

    // In whole numbers, and of no indices, with a vertex past its whole triangles.
    made = &made_meshes[1];
    CHECK_EQ_UINT(0, made->indices_size);
    CHECK_EQ_UINT(4 * 36, made->vertices_size);
    for (uint32_t i = 0; i < 3; i++) {
        float tangent[4];
        memcpy(tangent, made->vertices + i * 36 + 20, sizeof tangent);
        check_tangent((const float[]){0, 0, 1, 1}, tangent);
    }
    // The vertex of no triangle has none, and nothing of the mesh made before it.
    const float no_tangent[4] = {};
    CHECK(memcmp(no_tangent, made->vertices + 3 * 36 + 20, sizeof no_tangent) == 0);

    // Those the file gives, as they are.
    made = &made_meshes[2];
    CHECK_EQ_UINT(sizeof mirrored.vertices, made->vertices_size);
    CHECK(memcmp(mirrored.vertices, made->vertices, sizeof mirrored.vertices) == 0);

    // None without a normal map, without normals or without UVs.
    for (uint32_t i = 3; i < 6; i++) {
        CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, made_meshes[i].layout.formats[3]);
        CHECK_EQ_UINT(6 * sizeof(uint32_t), made_meshes[i].indices_size);
        for (uint32_t j = 0; j < 6; j++) CHECK_EQ_UINT(mirrored.indices[j], made_meshes[i].indices[j]);
    }
}

TEST_CHILD(loads_tangents) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_tangents);
}

TEST(tangents_are_made_for_a_normal_map_alone_the_files_kept_and_a_vertex_of_two_repeated_at_the_end) {
    CHECK_CHILD_PASSED(loads_tangents);
}

// ---- its images

// grey_128_png's 71 bytes.
#define PNG_BASE64 \
    "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAAAAACMmsGiAAAADklEQVR42mNoAAIGVAIAUBQIAW1N4EkAAAAASUVORK5CYII="

static const char images_text[] = MODEL(ASSET, NODES, PRIMITIVE_OF("0"), POSITIONS ", " INDICES,
    VIEWS ", {\"buffer\": 1, \"byteLength\": 71}",
    BUFFER ", {\"byteLength\": 71, \"uri\": \"data:;base64," PNG_BASE64 "\"}],\n\"images\": ["
    "{\"uri\": \"../shared/rock%20color.png\"}, "
    "{\"uri\": \"../shared/./rock_normal.png\"}, "
    "{\"bufferView\": 2}, "
    "{\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}, "
    "{\"bufferView\": 2}, "
    "{\"bufferView\": 2}, "
    "{\"uri\": \"https://example.com/rock.png\"}, "
    "{\"uri\": \"gone.png\"}, "
    "{\"uri\": \"rock.tga\"}, "
    "{\"uri\": \"../shared/rough.png\"}, "
    "{\"bufferView\": 2}"
    "],\n\"samplers\": [{}, {\"magFilter\": 9728, \"wrapS\": 33071, \"wrapT\": 33071}, "
    "{\"magFilter\": 9729, \"minFilter\": 9728, \"wrapS\": 33071, \"wrapT\": 33648}],\n\"textures\": ["
    "{\"source\": 0, \"sampler\": 1}, "
    "{\"source\": 1, \"sampler\": 1}, "
    "{\"source\": 9, \"sampler\": 0}, "
    "{\"source\": 5, \"sampler\": 2, \"extensions\": {\"EXT_texture_webp\": {\"source\": 2}}}, "
    "{\"source\": 3, \"sampler\": 2}, "
    "{\"source\": 4, \"sampler\": 2}, "
    "{\"source\": 6}, "
    "{\"source\": 7}, "
    "{\"source\": 4}, "
    "{\"source\": 8}, "
    "{\"source\": 0, \"sampler\": 1, \"extensions\": {\"KHR_texture_basisu\": {\"source\": 5}}}, "
    "{\"source\": 10}, "
    "{\"extensions\": {\"KHR_texture_basisu\": {\"source\": 5}}}"
    "],\n\"materials\": ["
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}, "
    "\"metallicRoughnessTexture\": {\"index\": 2}}, \"normalTexture\": {\"index\": 1}}, "
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 3}, "
    "\"metallicRoughnessTexture\": {\"index\": 4}}, \"occlusionTexture\": {\"index\": 4}, "
    "\"emissiveTexture\": {\"index\": 5}}, "
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 6}, "
    "\"metallicRoughnessTexture\": {\"index\": 8}}, \"normalTexture\": {\"index\": 7}, "
    "\"occlusionTexture\": {\"index\": 9}}, "
    "{\"normalTexture\": {\"index\": 11, \"scale\": 0}, \"occlusionTexture\": {\"index\": 11, \"strength\": 0}, "
    "\"emissiveTexture\": {\"index\": 10}}, "
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 12}}, \"normalTexture\": {\"index\": 11}, "
    "\"extensions\": {\"KHR_materials_unlit\": {}}}");

#define INSIDE(image) "models/hero.gltf#image/" image

// What each material is bound, in the order of texture_names: NULL for nothing.
static const struct {
    const char *textures[5], *sampler;
} expected_images[] = {
    {{"shared/rock color.png", "shared/rough.png", "shared/rock_normal.png"}, "cog:samplers/nearest_clamp"},
    {{INSIDE("2"), INSIDE("3"), nullptr, INSIDE("4"), INSIDE("3")}, "cog:samplers/linear_mirror"},
    {{nullptr, INSIDE("4"), "models/gone.png"}, "cog:samplers/linear_repeat"},
    {{nullptr, nullptr, nullptr, "shared/rock color.png"}, "cog:samplers/nearest_clamp"},
    {{}, "cog:samplers/linear_repeat"},
};

#define HERO "\"models/hero.gltf\": "
#define MISSING ", so it counts as missing"

static const char *const expected_warnings[] = {
    HERO "textures[12] has no image that cog reads" MISSING,
    HERO "samplers[2] wraps its two directions differently, so cog:samplers/linear_mirror is used for it",
    HERO "images[4] is used as colour and as data, so it is made as colour",
    HERO "images[6]: its uri is an address or an absolute path, and not a file beside the model" MISSING,
    "\"models/gone.png\"",
    HERO "images[8]: its file \"models/rock.tga\" is not loaded as a texture" MISSING,
    "shared/rock_normal.png is a normal map in models/hero.gltf: add {\"linear\": true} to "
    "shared/rock_normal.png.traits",
    HERO "materials[0]: its metallic_roughness_texture asks for cog:samplers/linear_repeat, and is drawn with "
         "cog:samplers/nearest_clamp, as the material's first",
};

// Steps until everything of the model is there, and not its prefab alone.
static cog_resource_state settle_model(const char *id) {
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return core_api->get_resource_state(id);
}

static void check_images(void) {
    core_api->on_log(keep_log, nullptr);
    load("models/hero.gltf", get_text_bytes(images_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("models/hero.gltf"));
    uint32_t line_count = 1;
    for (const char *at = logged; (at = strchr(at, '\n')); at++) line_count++;
    for (uint32_t i = 0; i < sizeof expected_warnings / sizeof *expected_warnings; i++)
        if (!strstr(logged, expected_warnings[i])) CHECK_EQ_STR(expected_warnings[i], logged);
    if (line_count != sizeof expected_warnings / sizeof *expected_warnings) CHECK_EQ_STR("one line each", logged);

    CHECK_EQ_UINT(sizeof expected_images / sizeof *expected_images, made_material_count);
    for (uint32_t i = 0; i < made_material_count; i++) {
        for (uint32_t slot = 0; slot < 5; slot++) {
            const char *id = expected_images[i].textures[slot];
            CHECK_EQ_UINT(id ? core_api->resource_id(id).id : 0, made_materials[i].textures[slot]);
        }
        CHECK_EQ_UINT(core_api->resource_id(expected_images[i].sampler).id, made_materials[i].sampler);
    }
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, gfx_api->texture_get_format(gfx_api->texture_get(INSIDE("2"))));
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, gfx_api->texture_get_format(gfx_api->texture_get(INSIDE("3"))));
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8_SRGB, gfx_api->texture_get_format(gfx_api->texture_get(INSIDE("4"))));
    // Those that no material draws with are not made.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(gfx_api->texture_get(INSIDE("5"))));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(gfx_api->texture_get(INSIDE("10"))));

    gfx_api->lose_device();
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("models/hero.gltf"));
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, gfx_api->texture_get_format(gfx_api->texture_get(INSIDE("3"))));
}

TEST_CHILD(loads_images) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_images);
}

TEST(images_are_shared_by_path_or_the_files_own_colour_or_data_and_a_missing_one_leaves_the_model_loaded) {
    CHECK_CHILD_PASSED(loads_images);
}

// ---- views packed by meshopt

// Four vertices and what else a file has, each packed by meshoptimizer's own encoder: the positions and the rotations
// by its version 0, the rest by 1.
static const uint8_t packed_data[] = {
    // its positions, with the exponential filter: from byte 0, 77.
    0xa0, 0x00, 0x01, 0x3f, 0x00, 0x00, 0x00, 0x40, 0x3f, 0x40, 0x00, 0x01, 0x30, 0x00, 0x00, 0x00, 0xca, 0x00, 0x01,
    0x0c, 0x00, 0x00, 0x00, 0x40, 0x00, 0x01, 0x30, 0x00, 0x00, 0x00, 0xca, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x20,
    0x00, 0x01, 0x30, 0x00, 0x00, 0x00, 0xca, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8e, 0x00, 0x00, 0x00, 0x8e, 0x00, 0x00, 0x00,
    0x8e,
    // normals, octahedral: from byte 77, 34.
    0xa1, 0xaf, 0x00, 0xfe, 0xfd, 0xfe, 0x00, 0x00, 0xfd, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x00, 0x00,
    // UVs, with no filter: from byte 111, 34.
    0xa1, 0xbb, 0x00, 0x01, 0x02, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    // colours, with the colour filter: from byte 145, 42.
    0xa1, 0xff, 0x00, 0x7e, 0x7d, 0x81, 0x00, 0xfd, 0xfd, 0xfe, 0x00, 0x83, 0x82, 0x80, 0x00, 0x00, 0x00, 0xfd, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
    0x7f, 0xc1, 0xff, 0x00,
    // rotations, with the quaternion filter: from byte 187, 76.
    0xa0, 0x01, 0x03, 0x00, 0x00, 0x00, 0xfb, 0x01, 0x03, 0x00, 0x00, 0x00, 0xb4, 0x01, 0x03, 0x00, 0x00, 0x00, 0xfb,
    0x01, 0x03, 0x00, 0x00, 0x00, 0xb4, 0x01, 0x03, 0x00, 0x00, 0x00, 0xfb, 0x01, 0x03, 0x00, 0x00, 0x00, 0xb4, 0x01,
    0x39, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x7f,
    // two triangles: from byte 263, 19.
    0xe1, 0xf0, 0x10, 0x00, 0x76, 0x87, 0x56, 0x67, 0x78, 0xa9, 0x86, 0x65, 0x89, 0x68, 0x98, 0x01, 0x69, 0x00, 0x00,
    // four indices: from byte 282, 9.
    0xd1, 0x0c, 0x02, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00,
    // and grey_128_png with a 0 after it: from byte 291, 98.
    0xa1, 0xff, 0x00, 0xf7, 0x19, 0x92, 0x91, 0x00, 0x10, 0x0f, 0xbb, 0xd8, 0x8c, 0x28, 0x27, 0x7f, 0x72, 0x99, 0x8a,
    0x05, 0x00, 0x8b, 0x13, 0x90, 0x8f, 0x00, 0x00, 0xe7, 0xe8, 0x92, 0x5e, 0xef, 0x04, 0x0c, 0x4f, 0x40, 0x9c, 0x24,
    0x00, 0x67, 0x33, 0x88, 0x87, 0x00, 0x00, 0xcb, 0xcc, 0x88, 0xd3, 0x50, 0x03, 0x02, 0x90, 0x91, 0x88, 0x7c, 0x00,
    0x79, 0x06, 0x8a, 0x9b, 0x00, 0x07, 0x7d, 0x7e, 0x82, 0x44, 0xb9, 0x94, 0x3a, 0xd9, 0x92, 0xca, 0xa4, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x89, 0x50,
    0x4e, 0x47, 0x00,
};

// A view of count elements of stride bytes, whose own buffer is 1, as a file has it for a reader that cannot unpack.
#define PACKED_VIEW(vendor, offset, packed_size, stride, count, size, mode)                                            \
    "{\"buffer\": 1, \"byteLength\": " size ", \"extensions\": {\"" vendor "_meshopt_compression\": {"                 \
    "\"buffer\": 0, \"byteOffset\": " offset ", \"byteLength\": " packed_size ", \"byteStride\": " stride ", "        \
    "\"count\": " count ", \"mode\": " mode "}}}"

// A square whose data is all packed, its image too, then a triangle of it by other indices. Buffer 1 has no data, and
// what is in the last view, damaged, nothing uses.
static const char packed_text[] = MODEL(
    ASSET, NODES,
    "{\"attributes\": {\"POSITION\": 0, \"NORMAL\": 1, \"TEXCOORD_0\": 2, \"COLOR_0\": 3, \"_TURN\": 4}, "
    "\"indices\": 5, \"material\": 0}, {\"attributes\": {\"POSITION\": 0}, \"indices\": 6}",
    "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 4, \"type\": \"VEC3\"}, "
    "{\"bufferView\": 1, \"componentType\": 5120, \"normalized\": true, \"count\": 4, \"type\": \"VEC3\"}, "
    "{\"bufferView\": 2, \"componentType\": 5123, \"normalized\": true, \"count\": 4, \"type\": \"VEC2\"}, "
    "{\"bufferView\": 3, \"componentType\": 5121, \"normalized\": true, \"count\": 4, \"type\": \"VEC4\"}, "
    "{\"bufferView\": 4, \"componentType\": 5122, \"normalized\": true, \"count\": 4, \"type\": \"VEC4\"}, "
    "{\"bufferView\": 5, \"componentType\": 5123, \"count\": 6, \"type\": \"SCALAR\"}, "
    "{\"bufferView\": 6, \"componentType\": 5125, \"count\": 3, \"type\": \"SCALAR\"}",
    PACKED_VIEW("EXT", "0", "77", "12", "4", "48", "\"ATTRIBUTES\", \"filter\": \"EXPONENTIAL\"") ", "
    PACKED_VIEW("KHR", "77", "34", "4", "4", "16, \"byteStride\": 4", "\"ATTRIBUTES\", \"filter\": \"OCTAHEDRAL\"")
    ", "
    PACKED_VIEW("KHR", "111", "34", "4", "4", "16", "\"ATTRIBUTES\"") ", "
    PACKED_VIEW("KHR", "145", "42", "4", "4", "16", "\"ATTRIBUTES\", \"filter\": \"COLOR\"") ", "
    PACKED_VIEW("EXT", "187", "76", "8", "4", "32", "\"ATTRIBUTES\", \"filter\": \"QUATERNION\"") ", "
    PACKED_VIEW("KHR", "263", "19", "2", "6", "12", "\"TRIANGLES\"") ", "
    PACKED_VIEW("EXT", "282", "9", "4", "4", "16", "\"INDICES\", \"filter\": \"NONE\"") ", "
    PACKED_VIEW("KHR", "291", "98", "4", "18", "72", "\"ATTRIBUTES\"") ", "
    PACKED_VIEW("EXT", "1", "40", "4", "4", "16", "\"ATTRIBUTES\""),
    "{\"byteLength\": 389, \"uri\": \"../data.bin\"}, {\"byteLength\": 1000}],\n"
    "\"extensionsRequired\": [\"EXT_meshopt_compression\", \"KHR_meshopt_compression\", \"KHR_mesh_quantization\"],\n"
    "\"images\": [{\"bufferView\": 7}], \"textures\": [{\"source\": 0}],\n"
    "\"materials\": [{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}}}");

typedef struct packed_vertex {
    float position[3];
    int8_t normal[4];
    uint16_t uv[2];
    uint8_t color[4];
    int16_t turn[4];
} packed_vertex;

// What was packed. The filters of colours and of rotations round it.
static const packed_vertex packed_vertices[4] = {
    {{0, 0, 0}, {0, 0, 127, 127}, {0, 0}, {255, 0, 0, 255}, {0, 0, 0, 32767}},
    {{1, 0, 0}, {127, 0, 0, 127}, {65535, 0}, {0, 255, 0, 255}, {32767, 0, 0, 0}},
    {{0, 1, 0}, {0, -127, 0, 127}, {0, 65535}, {0, 0, 255, 255}, {0, 32767, 0, 0}},
    {{1, 1, 0.5f}, {0, 0, -127, 127}, {65535, 65535}, {255, 255, 255, 0}, {16384, 16384, 16384, 16384}},
};

static void check_packed_file(void) {
    core_api->on_log(keep_log, nullptr);
    data_bytes = COG_BYTES(packed_data);
    load("models/packed.gltf", get_text_bytes(packed_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("models/packed.gltf"));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(2, made_mesh_count);

    const made_mesh *made = &made_meshes[0];
    static const cog_mesh_layout layout = {.formats = {COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM8X4,
                                                       COG_GFX_VERTEX_UNORM16X2, [4] = COG_GFX_VERTEX_UNORM8X4,
                                                       [13] = COG_GFX_VERTEX_SNORM16X4}};
    CHECK(memcmp(&layout, &made->layout, sizeof layout) == 0);
    CHECK_EQ_UINT(sizeof packed_vertices, made->vertices_size);
    for (uint32_t i = 0; i < 4; i++) {
        const packed_vertex *expected = &packed_vertices[i];
        packed_vertex vertex;
        memcpy(&vertex, made->vertices + i * sizeof vertex, sizeof vertex);
        CHECK(memcmp(expected, &vertex, offsetof(packed_vertex, color)) == 0);
        for (uint32_t c = 0; c < 4; c++) {
            CHECK(abs(expected->color[c] - vertex.color[c]) <= 1);
            CHECK(abs(expected->turn[c] - vertex.turn[c]) <= 1);
        }
    }
    CHECK_EQ_UINT(6 * sizeof(uint32_t), made->indices_size);
    CHECK(memcmp((uint32_t[]){0, 1, 2, 2, 1, 3}, made->indices, made->indices_size) == 0);
    CHECK_EQ_UINT(3 * sizeof(uint32_t), made_meshes[1].indices_size);
    CHECK(memcmp((uint32_t[]){3, 2, 1}, made_meshes[1].indices, made_meshes[1].indices_size) == 0);
}

TEST_CHILD(loads_a_packed_file) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_packed_file);
}

TEST(a_file_packed_by_meshopt_loads_as_what_was_packed_with_nothing_registered_and_no_fallback_buffer) {
    CHECK_CHILD_PASSED(loads_a_packed_file);
}

// ---- where its textures lie

static const struct {
    float uv_1[3][2];
    uint16_t uv_0[3][2];
} uvs = {{{-0.5f, 1.5f}, {2, 3}, {4, 5}}, {{0, 0}, {65535, 0}, {0, 65535}}};

#define TEXTURE(fields) "{\"index\": 0" fields "}"
#define TRANSFORM(fields) ", \"extensions\": {\"KHR_texture_transform\": {" fields "}}"
#define LOWER_LEFT TRANSFORM("\"offset\": [0, 1], \"rotation\": 1.57079632679, \"scale\": [0.5, 0.5]")
#define WITH_UVS(uv_sets, material)                                                                                    \
    "{\"attributes\": {\"POSITION\": 0, " uv_sets "}, \"indices\": 1, \"material\": " material "}"

static const char uvs_text[] = MODEL(ASSET, NODES,
    WITH_UVS("\"TEXCOORD_0\": 2, \"TEXCOORD_1\": 3", "0") ", "
    WITH_UVS("\"TEXCOORD_0\": 2, \"TEXCOORD_1\": 3", "1") ", "
    WITH_UVS("\"TEXCOORD_0\": 2", "2") ", " WITH_UVS("\"TEXCOORD_0\": 2", "3"),
    POSITIONS ", " INDICES ", "
    "{\"bufferView\": 2, \"byteOffset\": 24, \"componentType\": 5123, \"normalized\": true, \"count\": 3, "
    "\"type\": \"VEC2\"}, "
    "{\"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC2\"}",
    VIEWS ", {\"buffer\": 1, \"byteLength\": 36}",
    BUFFER ", {\"byteLength\": 36, \"uri\": \"../data.bin\"}],\n"
    "\"images\": [{\"uri\": \"../shared/rough.png\"}], \"textures\": [{\"source\": 0}], \"materials\": ["
    // The extension's own example, the lower left quarter turned clockwise, and two that are not moved.
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": " TEXTURE(LOWER_LEFT)
    ", \"metallicRoughnessTexture\": " TEXTURE("") "}, "
    "\"normalTexture\": " TEXTURE(LOWER_LEFT) ", \"occlusionTexture\": " TEXTURE("") "}, "
    // The second set, by the extension's word over the slot's.
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": " TEXTURE(TRANSFORM("\"texCoord\": 1") ", \"texCoord\": 0")
    ", \"metallicRoughnessTexture\": " TEXTURE(", \"texCoord\": 1") "}}, "
    // No base colour, and a set that the mesh lacks.
    "{\"normalTexture\": " TEXTURE(", \"texCoord\": 1") ", \"emissiveTexture\": " TEXTURE("")
    ", \"emissiveFactor\": [1, 1, 1]}, "
    // Moved by nothing.
    "{\"pbrMetallicRoughness\": {\"baseColorTexture\": " TEXTURE(TRANSFORM("\"texCoord\": 0")) "}}");

static void check_uvs(void) {
    static const uint8_t formats[4][2] = {{COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X2},
                                          {COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_UNORM16X2},
                                          {COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_UNORM16X2},
                                          {COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_NONE}};
    static const bool has_texture[4][5] = {{true, false, true}, {true, true}, {false, false, true}, {true}};
    core_api->on_log(keep_log, nullptr);
    data_bytes = (cog_bytes){&uvs, sizeof uvs};
    load("models/moved.gltf", get_text_bytes(uvs_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("models/moved.gltf"));
    CHECK_EQ_STR("\"models/moved.gltf\": meshes[0].primitives[2] has no TEXCOORD_1, which its material's textures "
                 "need, so it is drawn without them\n"
                 "\"models/moved.gltf\": materials[0]: its metallic_roughness_texture needs other UVs than its "
                 "base_color_texture, left out\n"
                 "\"models/moved.gltf\": materials[0]: its occlusion_texture needs other UVs than its "
                 "base_color_texture, left out\n"
                 "\"models/moved.gltf\": materials[2]: its emissive_texture needs other UVs than its first texture, "
                 "left out",
                 logged);
    CHECK_EQ_UINT(4, made_mesh_count);
    CHECK_EQ_UINT(4, made_material_count);
    const uint64_t texture = core_api->resource_id("shared/rough.png").id;
    for (uint32_t i = 0; i < 4; i++) {
        CHECK_EQ_UINT(formats[i][0], made_meshes[i].layout.formats[2]);
        CHECK_EQ_UINT(formats[i][1], made_meshes[i].layout.formats[7]);
        for (uint32_t slot = 0; slot < 5; slot++)
            CHECK_EQ_UINT(has_texture[i][slot] ? texture : 0, made_materials[i].textures[slot]);
        // With no texture to say where it glows or is metal, a material does neither.
        CHECK_EQ_FLOAT(0, made_materials[i].values[4], 0);
        CHECK_EQ_FLOAT(i == 0 ? 0 : 1, made_materials[i].values[7], 0);
    }

    static const float lower_left[3][2] = {{0, 1}, {0, 0.5f}, {0.5f, 1}};
    for (uint32_t i = 0; i < 3; i++) {
        float moved[2];
        memcpy(moved, made_meshes[0].vertices + i * 28 + 12, sizeof moved);
        CHECK_EQ_FLOAT(lower_left[i][0], moved[0], 1e-6f);
        CHECK_EQ_FLOAT(lower_left[i][1], moved[1], 1e-6f);
        // The others are the file's own bytes.
        CHECK(memcmp(uvs.uv_1[i], made_meshes[0].vertices + i * 28 + 20, 8) == 0);
        CHECK(memcmp(uvs.uv_1[i], made_meshes[1].vertices + i * 24 + 12, 8) == 0);
        CHECK(memcmp(uvs.uv_0[i], made_meshes[1].vertices + i * 24 + 20, 4) == 0);
        CHECK(memcmp(uvs.uv_0[i], made_meshes[3].vertices + i * 16 + 12, 4) == 0);
    }
}

TEST_CHILD(loads_moved_uvs) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_uvs);
}

TEST(uvs_lie_where_the_base_colour_texture_needs_them_and_a_texture_that_needs_others_is_left_out) {
    CHECK_CHILD_PASSED(loads_moved_uvs);
}

// ---- on shaders of the game's own

static const char own_text[] = MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS,
    BUFFER "],\n\"images\": [{\"uri\": \"shared/rough.png\"}, {\"uri\": \"shared/broken.png\"}, "
    "{\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}, {\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}], "
    "\"samplers\": [{\"magFilter\": 9728}], \"textures\": [{\"source\": 0, \"sampler\": 0}, "
    "{\"source\": 1, \"sampler\": 0}, {\"source\": 2, \"sampler\": 0}, {\"source\": 3}],\n\"materials\": ["
    // On water, unlit and cut out: its normal map inside the file, a base colour that does not decode, and an emissive
    // that the shader does not declare, by a sampler and coordinates of its own.
    "{\"name\": \"Water\", \"alphaMode\": \"MASK\", \"doubleSided\": true, \"pbrMetallicRoughness\": "
    "{\"baseColorFactor\": [0.5, 1, 1, 1], \"baseColorTexture\": {\"index\": 1}}, "
    "\"normalTexture\": {\"index\": 2}, \"emissiveTexture\": {\"index\": 3, \"texCoord\": 1}, "
    "\"extensions\": {\"KHR_materials_unlit\": {}}}, "
    "{\"name\": \"Water\", \"alphaMode\": \"BLEND\"}, "
    // On the shader of all the others.
    "{\"name\": \"Glow\", \"emissiveTexture\": {\"index\": 0}, \"normalTexture\": {\"index\": 3}}");

static const char own_traits[] =
    "{\"materials\": {\"Water\": {\"shader\": \"shaders/water.wgsl\", \"instance_component\": \"game.wave\",\n"
    "\"textures\": {\"noise_texture\": \"shared/noise.png\", \"foam_texture\": \"shared/foam.png\"}},\n"
    "\"Gone\": {\"shader\": \"shaders/gone.wgsl\"},\n"
    "\"*\": {\"shader\": \"shaders/plain.wgsl\"}}}";

#define WHITE "cog:textures/white"

static const struct {
    const char *label, *shader, *textures[6], *sampler;
    cog_gfx_blend blend;
    cog_gfx_cull cull;
    size_t values_size;
    bool has_wave;
} expected_own[] = {
    {"0", "shaders/water.wgsl", {WHITE, nullptr, "own.gltf#image/2", nullptr, WHITE, "shared/noise.png"},
     "cog:samplers/nearest_repeat", COG_GFX_BLEND_NONE, COG_GFX_CULL_NONE, 48, true},
    {"1", "shaders/water.wgsl", {WHITE, nullptr, "cog:textures/normal", nullptr, WHITE, "shared/noise.png"},
     nullptr, COG_GFX_BLEND_ALPHA, COG_GFX_CULL_BACK, 48, true},
    {"2", "shaders/plain.wgsl", {nullptr, nullptr, nullptr, "shared/rough.png"}, nullptr, COG_GFX_BLEND_NONE,
     COG_GFX_CULL_BACK, 0, false},
    {"default", "shaders/plain.wgsl", {nullptr, nullptr, nullptr, WHITE}, nullptr, COG_GFX_BLEND_NONE,
     COG_GFX_CULL_BACK, 0, false},
};

static uint64_t get_id(const char *id) {
    return id ? core_api->resource_id(id).id : 0;
}

static void check_own_shaders(void) {
    const cog_component wave = ecs_api->component_register("game.wave", 16);
    core_api->on_log(keep_log, nullptr);
    traits_bytes = get_text_bytes(own_traits);
    load("own.gltf", get_text_bytes(own_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("own.gltf"));
    static const char *const warnings[] = {
        "\"own.gltf\": its traits name a material \"Gone\", which it does not have\n",
        "\"own.gltf.traits\": line 2: the shader \"shaders/water.wgsl\" has no texture \"foam_texture\"\n",
        "\"own.gltf#material/0\": material: its shader tests no HAS_ALPHA_CUTOFF, so its alpha_cutoff does nothing",
        "\"shared/broken.png\""};
    uint32_t line_count = 1;
    for (const char *at = logged; (at = strchr(at, '\n')); at++) line_count++;
    for (uint32_t i = 0; i < 4; i++)
        if (!strstr(logged, warnings[i])) CHECK_EQ_STR(warnings[i], logged);
    if (line_count != 4) CHECK_EQ_STR("one line each", logged);

    CHECK_EQ_UINT(4, made_material_count);
    for (uint32_t i = 0; i < 4; i++) {
        const typeof(*expected_own) *expected = &expected_own[i];
        const made_material *made = &made_materials[i];
        char id[64];
        snprintf(id, sizeof id, "own.gltf#material/%s", expected->label);
        CHECK_EQ_UINT(get_id(id), made->id);
        CHECK_EQ_UINT(get_id(expected->shader), made->desc.shader.id);
        for (uint32_t slot = 0; slot < 6; slot++)
            CHECK_EQ_UINT(get_id(expected->textures[slot]), made->textures[slot]);
        CHECK_EQ_UINT(get_id(expected->sampler), made->sampler);
        CHECK_EQ_INT(expected->blend, made->desc.blend);
        CHECK(made->desc.no_depth_write == (expected->blend == COG_GFX_BLEND_ALPHA));
        CHECK_EQ_FLOAT(i == 0 ? 0.5f : 0, made->desc.alpha_cutoff, 0);
        CHECK_EQ_INT(expected->cull, made->desc.cull);
        CHECK_EQ_UINT(expected->values_size, made->values_size);
        CHECK_EQ_UINT(expected->has_wave ? wave : 0, made->desc.instance_component);
    }
    CHECK_EQ_FLOAT(0.5f, made_materials[0].values[0], 0);
    // Nothing draws this one, so it is not made.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(gfx_api->texture_get("own.gltf#image/3")));

    gfx_api->lose_device();
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("own.gltf"));
}

TEST_CHILD(loads_own_shaders) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_own_shaders);
}

TEST(a_material_named_in_the_traits_is_made_on_their_shader_with_the_names_it_declares_alone) {
    CHECK_CHILD_PASSED(loads_own_shaders);
}

// ---- by the keys of a material's file, and by such a file

// Four triangles with normals and UVs, each in a material of its own.
#define KEYED_PRIMITIVE(material) \
    "{\"attributes\": {\"POSITION\": 0, \"NORMAL\": 0, \"TEXCOORD_0\": 2}, \"indices\": 1, \"material\": " material "}"
static const char keyed_text[] = MODEL(ASSET, NODES,
    KEYED_PRIMITIVE("0") ", " KEYED_PRIMITIVE("1") ", " KEYED_PRIMITIVE("2") ", " KEYED_PRIMITIVE("3"),
    POSITIONS ", " INDICES ", {\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC2\"}", VIEWS,
    BUFFER "],\n\"images\": [{\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}, "
    "{\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}],\n"
    "\"samplers\": [{\"magFilter\": 9728}], \"textures\": [{\"source\": 0, \"sampler\": 0}, {\"source\": 1}],\n"
    "\"materials\": [{\"name\": \"Leaf\", \"alphaMode\": \"BLEND\", \"doubleSided\": true, "
    "\"pbrMetallicRoughness\": {\"baseColorFactor\": [0.5, 1, 1, 1], \"baseColorTexture\": {\"index\": 0}}}, "
    "{\"name\": \"Leaf\", \"extensions\": {\"KHR_materials_unlit\": {}}}, "
    "{\"name\": \"Ground\"}, {\"name\": \"Gold\", \"normalTexture\": {\"index\": 1}}");

static const char keyed_traits[] =
    "{\"materials\": {\"Leaf\": {\"blend\": \"add\", \"alpha_cutoff\": 0.25, "
    "\"features\": [\"FACE_CAMERA\", \"NO_FOG\"],\n"
    "\"textures\": {\"normal_texture\": \"shared/leaf.png\"}, \"vars\": {\"out_of_fog\": 0.75}},\n"
    "\"Ground\": {\"shader\": \"shaders/ground.wgsl\", \"features\": [\"REPEATS=4\"], \"depth_write\": false,\n"
    "\"textures\": {\"grounds\": [\"shared/sand.png\", \"shared/rock.png\"]},\n"
    "\"samplers\": {\"material_sampler\": {\"address\": \"clamp\"}}, \"vars\": {\"depth\": [1, 2, 3, 4]}},\n"
    "\"Gold\": \"gold.material.json\"}}";

static const made_material *find_made(const char *id) {
    for (uint32_t i = 0; i < made_material_count; i++)
        if (made_materials[i].id == get_id(id)) return &made_materials[i];
    return nullptr;
}

static void check_keys(void) {
    core_api->on_log(keep_log, nullptr);
    traits_bytes = get_text_bytes(keyed_traits);
    const cog_prefab prefab = load("keyed.gltf", get_text_bytes(keyed_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("keyed.gltf"));
    // The unlit leaf alone lacks what the traits give both.
    CHECK_EQ_STR("\"keyed.gltf.traits\": line 2: the shader \"cog:shaders/unlit\" has no texture \"normal_texture\"",
                 logged);

    // Over the model's own, which stays where the traits say nothing.
    const made_material *leaf = find_made("keyed.gltf#material/0"), *unlit = find_made("keyed.gltf#material/1");
    CHECK(leaf && unlit);
    CHECK_EQ_UINT(get_id("cog:shaders/lit"), leaf->desc.shader.id);
    CHECK_EQ_INT(COG_GFX_BLEND_ADD, leaf->desc.blend);
    CHECK_EQ_FLOAT(0.25f, leaf->desc.alpha_cutoff, 0);
    CHECK_EQ_INT(COG_GFX_CULL_NONE, leaf->desc.cull);
    CHECK_EQ_STR("FACE_CAMERA NO_FOG", leaf->features);
    CHECK(leaf->desc.no_depth_write);
    CHECK_EQ_UINT(get_id("keyed.gltf#image/0"), leaf->textures[0]);
    CHECK_EQ_UINT(get_id("shared/leaf.png"), leaf->textures[2]);
    CHECK_EQ_UINT(get_id("cog:samplers/nearest_repeat"), leaf->sampler);
    CHECK_EQ_FLOAT(0.5f, leaf->values[0], 0);
    CHECK_EQ_UINT(get_id("cog:shaders/unlit"), unlit->desc.shader.id);
    CHECK_EQ_INT(COG_GFX_BLEND_ADD, unlit->desc.blend);
    CHECK_EQ_STR("FACE_CAMERA NO_FOG", unlit->features);
    CHECK_EQ_INT(COG_GFX_CULL_BACK, unlit->desc.cull);
    // lit has it in the struct that holds the model's numbers, and unlit by itself.
    cog_gfx_bind bind;
    CHECK(scene_api->material_get_binding((cog_material){leaf->id}, "material", &bind) && bind.data.size == 48);
    CHECK_EQ_FLOAT(0.5f, ((const float *)bind.data.ptr)[0], 0);
    CHECK_EQ_FLOAT(0.75f, ((const float *)bind.data.ptr)[11], 0);
    CHECK(scene_api->material_get_binding((cog_material){unlit->id}, "out_of_fog", &bind) && bind.data.size == 4);
    CHECK_EQ_FLOAT(0.75f, *(const float *)bind.data.ptr, 0);
    // The normal map of the traits' has the tangents it needs, and a material without one none.
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X4, made_meshes[0].layout.formats[3]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, made_meshes[1].layout.formats[3]);

    // What is made for the model's material is its own, by its sub-ids. No texture stands in for the emissive one,
    // which the shader does without.
    const made_material *made = find_made("keyed.gltf#material/2");
    CHECK(made);
    CHECK_EQ_STR("REPEATS=4", made->features);
    CHECK_EQ_UINT(get_id("keyed.gltf#material/2/grounds"), made->textures[6]);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state((cog_gfx_texture){made->textures[6]}));
    CHECK_EQ_UINT(get_id("keyed.gltf#material/2/material_sampler"), made->sampler);
    CHECK_EQ_FLOAT(4, made->var[3], 0);
    CHECK(made->desc.no_depth_write);
    CHECK_EQ_INT(COG_GFX_BLEND_NONE, made->desc.blend);

    // The file's material is the primitive's, and nothing of the model's own is made in its place.
    const cog_entity part = ecs_api->prefab_find(prefab, (cog_entity){}, "Gold");
    const cog_material *gold = ecs_api->prefab_read(prefab, part, scene_api->material_component());
    CHECK(gold);
    CHECK_EQ_UINT(get_id("gold.material.json"), gold->id);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("gold.material.json"));
    CHECK(!find_made("keyed.gltf#material/3"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(gfx_api->texture_get("keyed.gltf#image/1")));

    gfx_api->lose_device();
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("keyed.gltf"));
}

TEST_CHILD(loads_keys) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_keys);
}

TEST(the_traits_lay_a_materials_keys_over_the_models_own_and_put_a_materials_file_in_its_place) {
    CHECK_CHILD_PASSED(loads_keys);
}

static void check_wrong_traits(void) {
    static const struct {
        const char *traits, *problem;
    } wrong[] = {
        {"{\"materials\": {\"*\": {\"shader\": \"shaders/plain.wgsl\",\n\"instance_component\": \"game.none\"}}}",
         "line 2: the instance_component \"game.none\" is no registered component of some size"},
        {"{\"materials\": {\"*\": {\"shader\": \"shaders/broken.wgsl\"}}}",
         "\"wrong1.gltf\": \"wrong1.gltf.traits\": line 1: the shader \"shaders/broken.wgsl\" failed"},
        {"{\"materials\": {\"*\": {\"shader\": \"data.bin\"}}}",
         "line 1: the shader \"data.bin\" is not loaded as a shader"},
        {"{\"materials\": {\"*\": {\"vars\": {\n\"roughness\": [1, 2]}}}}",
         "\"wrong3.gltf\": \"wrong3.gltf.traits\": line 2: \"roughness\" holds 1 numbers, and is given more"},
        {"{\"materials\": {\"*\": \"data.bin\"}}", "line 1: the material \"data.bin\" is not loaded as a material"},
        {"{\"materials\": {\"*\": \"broken.material.json\"}}",
         "line 1: the material \"broken.material.json\" failed"},
        {"{\"materials\": {\"*\": \"wrong6.gltf\"}}",
         "depending on \"wrong6.gltf\" would close a cycle"},
    };
    core_api->on_log(keep_log, nullptr);
    data_bytes = get_text_bytes("data");
    for (uint32_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        traits_bytes = get_text_bytes(wrong[i].traits);
        char id[32];
        snprintf(id, sizeof id, "wrong%u.gltf", i);
        load(id, get_text_bytes(own_text));
        settle_model(id);
        if (!strstr(logged, wrong[i].problem)) CHECK_EQ_STR(wrong[i].problem, logged);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(id));
    }
}

TEST_CHILD(loads_wrong_traits) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    run(check_wrong_traits);
}

TEST(a_wrong_value_in_the_traits_and_a_shader_or_a_file_that_failed_fail_the_model_with_the_line) {
    CHECK_CHILD_PASSED(loads_wrong_traits);
}

// ---- a copy, drawn

// The colour of a pixel of the next frame, its bytes in the target's order; 0 where no more frames come.
static uint32_t read_pixel(int32_t x, int32_t y) {
    const cog_gfx_readback readback = gfx_api->read_frame();
    while (gfx_api->readback_poll(readback) == COG_GFX_READBACK_PENDING)
        if (!platform_api->test_step()) return 0;
    const cog_size size = gfx_api->readback_get_size(readback);
    const cog_bytes pixels = gfx_api->readback_get_data(readback);
    uint32_t pixel = 0;
    const size_t at = ((size_t)y * (size_t)size.w + (size_t)x) * 4;
    if (at + 4 <= pixels.size) memcpy(&pixel, (const uint8_t *)pixels.ptr + at, 4);
    gfx_api->readback_close(readback);
    return pixel;
}

static cog_scene drawn_scene;

static void update_scene(void *) {
    scene_api->update(drawn_scene);
}

static cog_world create_drawn_world(void) {
    const cog_world world = ecs_api->world_create();
    drawn_scene = scene_api->create(world);
    platform_api->on_update(update_scene, nullptr);
    return world;
}

// Puts copies into the world, seen by a camera to which a unit is a pixel and 0 the middle.
static void draw_copies(cog_world world, cog_prefab prefab, const cog_transform *places, uint32_t count) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    const cog_transform eye = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&eye, &camera}, 2, nullptr);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = count,
                                     .components = (const cog_component[]){scene_api->transform_component()},
                                     .values = (const void *const[]){places}, .component_count = 1}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// The colour of a pixel once something is drawn there: black until the shader is ready, however long that takes.
static uint32_t wait_for_pixel(int32_t x, int32_t y) {
    uint32_t pixel;
    do pixel = read_pixel(x, y);
    while (pixel == 0xff000000);
    return pixel;
}

static void check_drawn_copy(void) {
    const cog_world world = create_drawn_world();
    scene_api->set_ambient_light(drawn_scene, (cog_vec3){1, 1, 1});
    // Yellow, every vertex cyan, and a grey image: a green as dark as the grey.
    const cog_prefab prefab = load(
        "hero.gltf",
        get_text_bytes(MODEL(
            ASSET, NODES, "{\"attributes\": {\"POSITION\": 0, \"COLOR_0\": 2, \"TEXCOORD_0\": 3}, \"indices\": 1, "
                        "\"material\": 0}",
            POSITIONS ", " INDICES ", {\"bufferView\": 2, \"componentType\": 5121, \"normalized\": true, \"count\": 3, "
                      "\"type\": \"VEC4\"}, "
                      "{\"bufferView\": 2, \"componentType\": 5121, \"normalized\": true, \"count\": 3, "
                      "\"type\": \"VEC2\"}",
            VIEWS ", {\"buffer\": 1, \"byteLength\": 12}",
            BUFFER ", {\"byteLength\": 12, \"uri\": \"data:application/octet-stream;base64,AP///wD///8A////\"}],\n"
                   "\"images\": [{\"uri\": \"data:image/png;base64," PNG_BASE64 "\"}],\n"
                   "\"textures\": [{\"source\": 0}],\n"
                   "\"materials\": [{\"pbrMetallicRoughness\": {\"baseColorFactor\": [1, 1, 0, 1], "
                   "\"baseColorTexture\": {\"index\": 0}}, "
                   "\"extensions\": {\"KHR_materials_unlit\": {}}}")));

    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("hero.gltf"));

    // The triangle's middle in the target's.
    draw_copies(world, prefab, &(cog_transform){{-20, -20, 0}, cog_quat_identity(), {100, 100, 100}}, 1);
    CHECK_EQ_UINT(0xff008000, wait_for_pixel(32, 32));
}

TEST_CHILD(draws_a_copy) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    run(check_drawn_copy);
}

TEST(a_copy_of_a_model_shows_its_mesh_in_its_materials_colour_times_its_vertices_and_image) {
    CHECK_CHILD_PASSED(draws_a_copy);
}

// Two copies on a shader of the game's own, whose colour the traits set over the file's, and whose uniform the game
// sets on the material of the prefab.
static void check_drawn_own_shader(void) {
    const cog_world world = create_drawn_world();
    traits_bytes = get_text_bytes("{\"materials\": {\"Water\": {\"shader\": \"shaders/water.wgsl\", "
                                  "\"textures\": {\"noise_texture\": \"cog:textures/white\"}, "
                                  "\"vars\": {\"base_color\": [1, 1, 0, 1]}}}}");
    const cog_prefab prefab = load("own.gltf", get_text_bytes(WITH_MATERIALS(
        PRIMITIVE_OF("0"),
        "{\"name\": \"Water\", \"pbrMetallicRoughness\": {\"baseColorFactor\": [1, 0, 1, 1]}}", "")));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("own.gltf"));
    const cog_material *part = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->material_component());
    static const float depth[4] = {0, 1, 1, 1};
    scene_api->material_set_binding(*part, "depth", (cog_gfx_bind){.data = COG_BYTES(depth)});

    static const cog_transform places[2] = {{{-30, -30, 0}, {0, 0, 0, 1}, {25, 25, 25}},
                                            {{2, -30, 0}, {0, 0, 0, 1}, {25, 25, 25}}};
    draw_copies(world, prefab, places, 2);
    CHECK_EQ_UINT(0xff00ff00, wait_for_pixel(7, 56));
    CHECK_EQ_UINT(0xff00ff00, read_pixel(39, 56));
}

TEST_CHILD(draws_an_own_shader) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    run(check_drawn_own_shader);
}

TEST(a_var_of_the_traits_and_a_uniform_set_on_a_parts_material_reach_every_copy_on_a_shader_of_the_games_own) {
    CHECK_CHILD_PASSED(draws_an_own_shader);
}

// ---- the tree

// A model of nodes alone, and one whose nodes have meshes: 0 of one primitive, 1 of three.
#define TREE(fields) "{\"asset\": " ASSET ", " fields "}"
#define TREE_WITH_MESHES(fields)                                                                                       \
    TREE("\"meshes\": [{\"primitives\": [" PRIMITIVE "]}, {\"primitives\": ["                                          \
         "{\"attributes\": {\"POSITION\": 0}, \"material\": 1}, "                                                      \
         "{\"attributes\": {\"POSITION\": 0}, \"material\": 0}, " PRIMITIVE "]}], "                                    \
         "\"materials\": [{}, {\"name\": \"glass\"}], \"accessors\": [" POSITIONS ", " INDICES "], "                   \
         "\"bufferViews\": [" VIEWS "], \"buffers\": [" BUFFER "], " fields)

// A node told from the others by its x, and what else it has.
#define NODE(x, fields) "{\"translation\": [" #x ", 0, 0]" fields "}"

static const struct {
    const char *text;
    const char *outline; // as outline_copy writes it
    const char *log;
} trees[] = {
    // One top node is the root; several, or none, get one of the loader's, at 0.
    {TREE("\"nodes\": [" NODE(1, ", \"children\": [2, 1]") ", " NODE(2, "") ", " NODE(3, "") "]"), "1(3 2)", ""},
    {TREE("\"nodes\": [" NODE(1, ", \"children\": [2]") ", " NODE(2, "") ", " NODE(3, "") "]"), "0(1(3) 2)", ""},
    {TREE("\"nodes\": []"), "0", ""},
    // One of several primitives has a child for each, after its own.
    {TREE_WITH_MESHES("\"nodes\": [" NODE(1, ", \"mesh\": 1, \"children\": [1]") ", " NODE(2, ", \"mesh\": 0") "]"),
     "1(2#0/0 0#1/0 0#1/1 0#1/2)", ""},
    // The file's own scene is followed, in its order, or its first, and the others are named.
    {TREE("\"scene\": 1, \"scenes\": [{\"name\": \"old\", \"nodes\": [0]}, {\"nodes\": [2, 1]}, {}], "
          "\"nodes\": [" NODE(1, "") ", " NODE(2, "") ", " NODE(3, "") "]"),
     "0(3 2)", "\"trees/4.gltf\" is made of scenes[1], and leaves out scenes[0] \"old\", scenes[2] \"\""},
    {TREE("\"scenes\": [{\"nodes\": [1]}, {}], \"nodes\": [" NODE(1, "") ", " NODE(2, "") "]"), "2",
     "\"trees/5.gltf\" is made of scenes[0], and leaves out scenes[1] \"\""},
    // One whose parent is outside the scene stands without it, as Kenney's do.
    {TREE("\"scenes\": [{\"nodes\": [1]}], \"nodes\": [" NODE(1, ", \"children\": [1]") ", "
          NODE(2, ", \"children\": [2]") ", " NODE(3, "") "]"),
     "2(3)", ""},
    // One named with a node two above it, or twice, stands once.
    {TREE("\"scenes\": [{\"nodes\": [2, 0, 0]}], \"nodes\": [" NODE(1, ", \"children\": [1]") ", "
          NODE(2, ", \"children\": [2]") ", " NODE(3, "") "]"),
     "1(2(3))", ""},
    // Nothing stands for a primitive of points.
    {TREE("\"meshes\": [{\"primitives\": [{\"attributes\": {\"POSITION\": 0}, \"mode\": 0}, " PRIMITIVE "]}], "
          "\"accessors\": [" POSITIONS ", " INDICES "], \"bufferViews\": [" VIEWS "], \"buffers\": [" BUFFER "], "
          "\"nodes\": [" NODE(1, ", \"mesh\": 0") "]"),
     "1(0#0/1)",
     "\"trees/8.gltf\": meshes[0].primitives[0] is of points or lines, which a mesh does not draw, left out"},
};

// Writes the node, by its x, and its mesh's sub-id, then those below it.
static void outline_node(cog_world world, cog_entity node, char *outline, size_t size) {
    const cog_transform *transform = ecs_api->entity_read(world, node, scene_api->transform_component());
    const cog_mesh *mesh = ecs_api->entity_read(world, node, scene_api->mesh_component());
    const char *id = mesh ? core_api->resource_id_of(mesh->id) : nullptr;
    size_t used = strlen(outline);
    snprintf(outline + used, size - used, "%g%s%s", (double)transform->position.x, id ? "#" : "",
             id ? strstr(id, "#mesh/") + 6 : "");
    const cog_entity first = scene_api->node_get_first_child(world, node);
    for (cog_entity child = first; child.index; child = scene_api->node_get_next_sibling(world, child)) {
        used = strlen(outline);
        snprintf(outline + used, size - used, child.index == first.index ? "(" : " ");
        outline_node(world, child, outline, size);
    }
    used = strlen(outline);
    if (first.index) snprintf(outline + used, size - used, ")");
}

// Writes the tree of a copy of the prefab, "1(2 3(4))".
static void outline_copy(cog_world world, cog_prefab prefab, char *outline, size_t size) {
    cog_entity root;
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &root}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    outline_node(world, root, outline, size);
}

static void keep_info_log(void *, cog_log_level, const char *text) {
    snprintf(logged, sizeof logged, "%s", text);
}

static void check_trees(void) {
    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    core_api->set_log_level(COG_LOG_INFO);
    core_api->on_log(keep_info_log, nullptr);
    for (uint32_t i = 0; i < sizeof trees / sizeof *trees; i++) {
        char id[32], outline[128] = "";
        snprintf(id, sizeof id, "trees/%u.gltf", i);
        const cog_prefab prefab = load(id, get_text_bytes(trees[i].text));
        CHECK_EQ_STR(trees[i].log, logged);
        outline_copy(world, prefab, outline, sizeof outline);
        CHECK_EQ_STR(trees[i].outline, outline);
    }
}

TEST_CHILD(loads_trees) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_trees);
}

TEST(a_model_has_the_tree_of_its_files_scene_under_one_root) {
    CHECK_CHILD_PASSED(loads_trees);
}

// The x of the first of that name, below an entity or {0}; -1 for none.
static float find_x(cog_prefab prefab, cog_entity below, const char *name) {
    const cog_entity found = ecs_api->prefab_find(prefab, below, name);
    if (!found.index) return -1;
    return ((const cog_transform *)ecs_api->prefab_read(prefab, found, scene_api->transform_component()))->position.x;
}

static void check_names(void) {
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab = load(
        "names.gltf", get_text_bytes(TREE_WITH_MESHES(
                          "\"nodes\": [" NODE(1, ", \"name\": \"Car \\u00e9\\\"1\\\"\", \"mesh\": 1, "
                                                 "\"children\": [1, 2]") ", "
                          NODE(2, ", \"name\": \"wheel\", \"children\": [3]") ", " NODE(3, ", \"name\": \"wheel\"") ", "
                          NODE(4, ", \"name\": \"wheel\", \"extensions\": {\"KHR_node_visibility\": "
                                  "{\"visible\": false}}") "]")));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(1, find_x(prefab, (cog_entity){}, "Car é\"1\""), 0);
    CHECK_EQ_FLOAT(2, find_x(prefab, (cog_entity){}, "wheel"), 0);
    const cog_entity wheel = ecs_api->prefab_find(prefab, (cog_entity){}, "wheel");
    CHECK_EQ_FLOAT(4, find_x(prefab, wheel, "wheel"), 0);
    // A primitive's child, by its material's name.
    const cog_entity glass = ecs_api->prefab_find(prefab, (cog_entity){}, "glass");
    const cog_mesh *mesh = ecs_api->prefab_read(prefab, glass, scene_api->mesh_component());
    CHECK(mesh);
    CHECK_EQ_UINT(scene_api->mesh_get("names.gltf#mesh/1/0").id, mesh->id);

    // The hidden one alone says whether it is seen.
    const cog_component visibility = scene_api->visibility_component();
    const cog_entity below = ecs_api->prefab_find(prefab, wheel, "wheel");
    const cog_visibility *hidden = ecs_api->prefab_read(prefab, below, visibility);
    CHECK(hidden);
    CHECK(!hidden->visible);
    CHECK_EQ_UINT(1, hidden->layers);
    CHECK(!ecs_api->prefab_read(prefab, wheel, visibility));
    CHECK(!ecs_api->prefab_read(prefab, glass, visibility));
}

TEST_CHILD(loads_names) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_names);
}

TEST(a_node_and_a_primitives_child_are_found_by_name_and_a_hidden_node_is_not_visible) {
    CHECK_CHILD_PASSED(loads_names);
}

// Checks what the root of a file whose one node has these fields moves points by, against a matrix by columns.
static void check_moved(uint32_t index, const char *fields, const float expected[16]) {
    char id[32], text[512];
    snprintf(id, sizeof id, "moved/%u.gltf", index);
    snprintf(text, sizeof text, TREE("\"nodes\": [{\"name\": \"Arm\", %s}]"), fields);
    const cog_prefab prefab = load(id, get_text_bytes(text));
    const cog_transform *made = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->transform_component());
    CHECK(made);
    const cog_mat4 matrix = cog_mat4_trs(made->position, made->rotation, made->scale);
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected[i], matrix.m[i], 1e-5f);
}

static void check_transforms(void) {
    core_api->on_log(keep_log, nullptr);
    // A quarter turn about z, and a negative scale kept.
    check_moved(0, "\"translation\": [1, 2, 3], \"rotation\": [0, 0, 0.70710678, 0.70710678], \"scale\": [2, -3, 4]",
                (const float[16]){0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1});
    // Its like as a matrix, a half turn, which no axis moves off its line, and one flattened.
    check_moved(1, "\"matrix\": [0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1]",
                (const float[16]){0, 2, 0, 0, 3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1});
    check_moved(2, "\"matrix\": [-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]",
                (const float[16]){-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    check_moved(3, "\"matrix\": [0, 0, 0, 0, 0, 0, 5, 0, 0, -1, 0, 0, 0, 0, 0, 1]",
                (const float[16]){0, 0, 0, 0, 0, 0, 5, 0, 0, -1, 0, 0, 0, 0, 0, 1});
    // What Blender writes of an object mirrored across x.
    check_moved(4, "\"rotation\": [1, 0, 0, 0], \"scale\": [-1, -1, -1], \"translation\": [-5.5, 0.699999988079071, 0]",
                (const float[16]){-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -5.5f, 0.7f, 0, 1});
    CHECK_EQ_STR("", logged);
    // Its x and y, each of length 1, lean toward each other alike, so neither is turned: each keeps what lies along it.
    check_moved(5, "\"matrix\": [0.94868330, 0.31622777, 0, 0, 0.31622777, 0.94868330, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]",
                (const float[16]){0.94868330f, 0, 0, 0, 0, 0.94868330f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    CHECK_EQ_STR("\"moved/5.gltf\": nodes[0] \"Arm\": its matrix is skewed, so it gets the nearest position, rotation "
                 "and scale", logged);
}

TEST_CHILD(loads_transforms) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_transforms);
}

TEST(a_nodes_matrix_is_split_into_position_rotation_and_scale_the_nearest_for_a_skewed_one) {
    CHECK_CHILD_PASSED(loads_transforms);
}

// A crafted file: each node below the one before it, and the scene naming them all, the last one first.
static void check_deep_tree(void) {
    constexpr uint32_t count = 50'000;
    core_api->on_log(keep_log, nullptr);
    const size_t size = count * 40 + 128;
    char *text = core_api->alloc(size);
    size_t used = (size_t)snprintf(text, size, "{\"asset\": " ASSET ", \"nodes\": [{");
    for (uint32_t i = 1; i < count; i++)
        used += (size_t)snprintf(text + used, size - used, "\"children\": [%u]}, {", i);
    used += (size_t)snprintf(text + used, size - used, "\"name\": \"bottom\"}], \"scenes\": [{\"nodes\": [%u",
                             count - 1);
    for (uint32_t i = count - 1; i > 0; i--) used += (size_t)snprintf(text + used, size - used, ", %u", i - 1);
    snprintf(text + used, size - used, "]}]}");
    const cog_prefab prefab = load("deep.gltf", get_text_bytes(text));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(0, find_x(prefab, (cog_entity){}, "bottom"), 0);
    core_api->free(text);
}

TEST_CHILD(loads_a_deep_tree) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_deep_tree);
}

TEST(a_file_of_nodes_far_below_one_another_loads) {
    CHECK_CHILD_PASSED(loads_a_deep_tree);
}

// ---- what an artist wrote on a node

typedef struct spawn {
    int32_t team;
    float delay;
} spawn;

typedef struct button {
    cog_entity door;
    cog_entity others[2];
    cog_prefab torch;
} button;

static const cog_field spawn_fields[] = {COG_FIELD_INT32(spawn, team), COG_FIELD_FLOAT(spawn, delay)};
static const cog_field button_fields[] = {COG_FIELD_ENTITY(button, door), COG_FIELD_ENTITY(button, others),
                                          COG_FIELD_PREFAB(button, torch)};
static const spawn spawn_default = {.delay = 2};
static cog_component spawn_component, button_component, tag_component;

static void describe_components(void) {
    spawn_component = ecs_api->component_register("game.spawn", sizeof(spawn));
    button_component = ecs_api->component_register("game.button", sizeof(button));
    tag_component = ecs_api->component_register("game.tag", 0);
    ecs_api->component_register("game.bare", 0); // not described
    CHECK(ecs_api->component_describe(spawn_component, &(cog_component_desc){
        .fields = spawn_fields, .field_count = 2, .default_value = &spawn_default}));
    CHECK(ecs_api->component_describe(button_component,
                                      &(cog_component_desc){.fields = button_fields, .field_count = 3}));
    CHECK(ecs_api->component_describe(tag_component, &(cog_component_desc){}));
    core_api->on_log(keep_log, nullptr);
}

#define EXTRAS(properties) ", \"extras\": {" properties "}"

static void check_properties(void) {
    describe_components();
    const cog_prefab prefab = load(
        "written.gltf",
        get_text_bytes(TREE_WITH_MESHES(
            "\"nodes\": [" NODE(1, ", \"name\": \"Button\", \"children\": [3, 1, 2]"
                                EXTRAS("\"game.button\": {\"door\": \"D\\u00f6\\u006fr\", "
                                        "\"others\": [null, \"Button\"], "
                                       "\"torch\": \"torch.prefab.json\"}, \"game.tag\": {}")) ", "
            NODE(2, ", \"name\": \"D\\u00f6or\"") ", "
            NODE(3, ", \"mesh\": 1, \"extensions\": {\"KHR_node_visibility\": {\"visible\": false}}"
                    EXTRAS("\"game.spawn\": {\"team\": 1}, \"cog_visibility\": {\"layers\": 2}, "
                           "\"cog_transform\": {\"scale\": [2, 2, 2]}, \"cog_no_shadow\": {}")) ", "
            NODE(4, ", \"name\": \"D\\u00f6or\", \"mesh\": 0" EXTRAS("\"game.spawn\": {\"team\": 7}, \"game.spawn\": "
                                                                       "{\"delay\": 5}")) "]")));
    CHECK_EQ_STR("", logged);

    const cog_world world = ecs_api->world_create();
    scene_api->create(world);
    cog_entity roots[2];
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 2, .roots = roots}));
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    for (int i = 0; i < 2; i++) {
        // The first of its name in the tree, and the copy's own.
        const cog_entity door = scene_api->node_get_first_child(world, roots[i]);
        const button *written = ecs_api->entity_read(world, roots[i], button_component);
        CHECK(written);
        CHECK(cog_entity_equal(door, written->door));
        CHECK(!written->others[0].index);
        CHECK(cog_entity_equal(roots[i], written->others[1]));
        CHECK_EQ_UINT(core_api->resource_id("torch.prefab.json").id, written->torch.id);
        CHECK(ecs_api->entity_read(world, roots[i], tag_component));
        const spawn *twice = ecs_api->entity_read(world, door, spawn_component);
        CHECK(twice);
        CHECK_EQ_INT(7, twice->team);
        CHECK_EQ_FLOAT(5, twice->delay, 0);

        // Over what the loader sets, only the fields written, and not on its primitives' children.
        const cog_entity hidden =
            scene_api->node_get_next_sibling(world, scene_api->node_get_next_sibling(world, door));
        const spawn *spawned = ecs_api->entity_read(world, hidden, spawn_component);
        CHECK(spawned);
        CHECK_EQ_INT(1, spawned->team);
        CHECK_EQ_FLOAT(2, spawned->delay, 0);
        const cog_visibility *visibility = ecs_api->entity_read(world, hidden, scene_api->visibility_component());
        CHECK(!visibility->visible);
        CHECK_EQ_UINT(2, visibility->layers);
        const cog_transform *transform = ecs_api->entity_read(world, hidden, scene_api->transform_component());
        CHECK_EQ_FLOAT(3, transform->position.x, 0);
        CHECK_EQ_FLOAT(2, transform->scale.x, 0);
        CHECK(ecs_api->entity_read(world, hidden, scene_api->no_shadow_component()));
        const cog_entity primitive = scene_api->node_get_first_child(world, hidden);
        CHECK(primitive.index);
        CHECK(!ecs_api->entity_read(world, primitive, spawn_component));
    }
}

TEST_CHILD(loads_properties) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_properties);
}

TEST(a_nodes_custom_property_is_the_component_it_names_in_every_copy) {
    CHECK_CHILD_PASSED(loads_properties);
}

// Keeps the loader's debug lines too.
static void keep_debug_log(void *, cog_log_level level, const char *text) {
    if (strstr(text, "custom properties")) level = COG_LOG_WARN;
    keep_log(nullptr, level, text);
}

static void check_wrong_properties(void) {
    describe_components();
    core_api->set_log_level(COG_LOG_DEBUG);
    core_api->on_log(keep_debug_log, nullptr);
    const cog_prefab prefab = load(
        "wrong.gltf",
        get_text_bytes(TREE(
            "\"nodes\": [" NODE(1, ", \"name\": \"Lamp\", \"children\": [1, 2]"
                                EXTRAS("\"game.spwan\": {}, \"_RNA_UI\": [1], \"game.bare\": {}, "
                                       "\"cog_node\": {\"parent\": \"Lamp\"}, "
                                       "\"game.spawn\": {\"tem\": 1, \"team\": \"red\", \"delay\": 3}, "
                                       "\"game.button\": {\"door\": \"Dor\", \"torch\": 5, "
                                       "\"others\": [{\"name\": \"Lamp\", \"type\": \"Object\"}]}")) ", "
            NODE(2, EXTRAS("\"game.spwan\": 1, \"cog_mesh\": {\"id\": {}}, \"game.tag\": {}")) ", "
            NODE(3, ", \"extras\": 5") "]")));
    CHECK_EQ_STR(
        "\"wrong.gltf\": nodes[0] \"Lamp\": game.spawn has no field \"tem\"\n"
        "\"wrong.gltf\": nodes[0] \"Lamp\": game.spawn's \"team\": expected a whole number from "
        "-9223372036854775808 to 9223372036854775807\n"
        "\"wrong.gltf\": nodes[0] \"Lamp\": game.button's \"door\": no node is named \"Dor\"\n"
        "\"wrong.gltf\": nodes[0] \"Lamp\": game.button's \"torch\": expected a string\n"
        "\"wrong.gltf\": nodes[0] \"Lamp\": game.button's \"others\": expected a string\n"
        "\"wrong.gltf\": nodes[1] \"\": cog_mesh's \"id\" is written in place, but it takes an id alone\n"
        "\"wrong.gltf\": custom properties that name no described component, ignored: game.spwan, _RNA_UI, game.bare, "
        "cog_node", logged);
    const spawn *spawned = ecs_api->prefab_read(prefab, (cog_entity){}, spawn_component);
    CHECK(spawned);
    CHECK_EQ_INT(0, spawned->team);
    CHECK_EQ_FLOAT(3, spawned->delay, 0);
    const button *written = ecs_api->prefab_read(prefab, (cog_entity){}, button_component);
    CHECK(written);
    CHECK(!written->door.index);
}

TEST_CHILD(loads_wrong_properties) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_wrong_properties);
}

TEST(what_a_component_cannot_take_is_warned_of_and_skipped_and_other_properties_are_listed) {
    CHECK_CHILD_PASSED(loads_wrong_properties);
}

// A crafted file: every node names the last one.
static void check_many_properties(void) {
    constexpr uint32_t count = 50'000;
    describe_components();
    const size_t size = count * 80 + 128;
    char *text = core_api->alloc(size);
    size_t used = (size_t)snprintf(text, size, "{\"asset\": " ASSET ", \"nodes\": [{\"name\": \"0\"}");
    for (uint32_t i = 1; i < count; i++)
        used += (size_t)snprintf(text + used, size - used,
                                 ", {\"name\": \"%u\", \"extras\": {\"game.button\": {\"door\": \"%u\"}}}", i,
                                 count - 1);
    snprintf(text + used, size - used, "]}");
    const cog_prefab prefab = load("many.gltf", get_text_bytes(text));
    CHECK_EQ_STR("", logged);
    const cog_entity last = ecs_api->prefab_find(prefab, (cog_entity){}, "49999");
    const button *written =
        ecs_api->prefab_read(prefab, ecs_api->prefab_find(prefab, (cog_entity){}, "1"), button_component);
    CHECK(written);
    CHECK(last.index && cog_entity_equal(last, written->door));
    core_api->free(text);
}

TEST_CHILD(loads_many_properties) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_many_properties);
}

TEST(a_file_of_many_nodes_that_name_others_loads) {
    CHECK_CHILD_PASSED(loads_many_properties);
}

// ---- its lights and cameras

#define NAMED(name, fields) "{\"name\": \"" name "\"" fields "}"
#define LIT(name, light, fields)                                                                                       \
    NAMED(name, ", \"extensions\": {\"KHR_lights_punctual\": {\"light\": " #light "}}" fields)

// What Blender writes of a sun of 1, of lamps of 1000 W and of a spot of 500 W, 60 degrees wide with a Blend of 0.25,
// and what else a file may have.
static const char lights_text[] = TREE(
    "\"extensions\": {\"KHR_lights_punctual\": {\"lights\": ["
    "{\"type\": \"directional\", \"intensity\": 683, \"range\": 3}, "
    "{\"type\": \"point\", \"intensity\": 54351.41306588226, \"color\": [0.25, 1, 0.5]}, "
    "{\"type\": \"point\", \"intensity\": 54351.41306588226, \"color\": [0.25, 0.125, 0]}, "
    "{\"type\": \"spot\", \"intensity\": 27175.70653294113, \"range\": 12, \"spot\": "
    "{\"innerConeAngle\": 0.39269909262657166, \"outerConeAngle\": 0.5235987901687622}}, "
    "{\"type\": \"spot\", \"intensity\": 1366, \"spot\": {}}, "
    "{\"type\": \"point\", \"intensity\": 0}, "
    "{\"type\": \"point\", \"color\": [0, 0, 0]}, "
    "{\"type\": \"area\"}]}}, "
    "\"nodes\": [" LIT("sun", 0, EXTRAS("\"cog_light\": {\"cast_shadows\": true}")) ", " LIT("lamp", 1, "") ", "
    LIT("dim lamp", 2, "") ", " LIT("spot", 3, "") ", " LIT("other spot", 4, "") ", "
    LIT("off", 5, EXTRAS("\"cog_light\": {\"cast_shadows\": true}")) ", " LIT("black", 6, "") ", "
    LIT("area", 7, "") ", "
    NAMED("own", EXTRAS("\"cog_light\": {\"type\": \"point\", \"intensity\": 2}")) "]");

// The component of the node of that name; NULL where it has none.
static const void *read_named(cog_prefab prefab, const char *name, cog_component component) {
    const cog_entity entity = ecs_api->prefab_find(prefab, (cog_entity){}, name);
    if (!test_check(entity.index, __FILE__, __LINE__, name)) return nullptr;
    return ecs_api->prefab_read(prefab, entity, component);
}

static const cog_light *read_light(cog_prefab prefab, const char *name) {
    return read_named(prefab, name, scene_api->light_component());
}

static void check_lights(void) {
    core_api->on_log(keep_log, nullptr);
    cog_prefab prefab = load("lit.gltf", get_text_bytes(lights_text));
    CHECK_EQ_STR("", logged);
    const cog_light *sun = read_light(prefab, "sun");
    CHECK(sun);
    CHECK_EQ_INT(COG_LIGHT_DIRECTIONAL, sun->type);
    CHECK_EQ_FLOAT(1, sun->intensity, 1e-6);
    CHECK_EQ_FLOAT(1, sun->color.x, 0);
    CHECK_EQ_FLOAT(0, sun->range, 0);
    CHECK(sun->cast_shadows);

    // Watts over 4 pi, seen as far as a white surface has a hundredth of white by the brightest channel.
    const cog_light *lamp = read_light(prefab, "lamp");
    CHECK(lamp);
    CHECK_EQ_INT(COG_LIGHT_POINT, lamp->type);
    CHECK_EQ_FLOAT(79.57747, lamp->intensity, 1e-4);
    CHECK_EQ_FLOAT(0.25, lamp->color.x, 0);
    CHECK_EQ_FLOAT(0.5, lamp->color.z, 0);
    CHECK_EQ_FLOAT(50.3292, lamp->range, 1e-3);
    CHECK(!lamp->cast_shadows);
    CHECK_EQ_FLOAT(25.1646, read_light(prefab, "dim lamp")->range, 1e-3);

    const cog_light *spot = read_light(prefab, "spot");
    CHECK(spot);
    CHECK_EQ_INT(COG_LIGHT_SPOT, spot->type);
    CHECK_EQ_FLOAT(39.788736, spot->intensity, 1e-4);
    CHECK_EQ_FLOAT(12, spot->range, 0);
    CHECK_EQ_FLOAT(0.3926991, spot->inner_angle, 1e-6);
    CHECK_EQ_FLOAT(0.5235988, spot->outer_angle, 1e-6);
    spot = read_light(prefab, "other spot");
    CHECK(spot->inner_angle > 0 && spot->inner_angle < 1e-6f);
    CHECK_EQ_FLOAT(0.7853982, spot->outer_angle, 1e-6);

    CHECK(!read_light(prefab, "off"));
    CHECK(!read_light(prefab, "black"));
    CHECK(!read_light(prefab, "area"));
    CHECK_EQ_FLOAT(2, read_light(prefab, "own")->intensity, 0); // cog's own number, on a node with no light

    prefab = load("unitless.gltf", get_text_bytes(lights_text));
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(683, read_light(prefab, "sun")->intensity, 0);
    prefab = load("dark.gltf", get_text_bytes(lights_text));
    CHECK_EQ_STR("", logged);
    CHECK(!read_light(prefab, "sun"));
    CHECK(!read_light(prefab, "lamp"));
}

TEST_CHILD(loads_lights) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_lights);
}

TEST(a_files_lights_are_as_bright_as_in_blender_or_as_its_traits_say) {
    CHECK_CHILD_PASSED(loads_lights);
}

static void check_cameras(void) {
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab = load("filmed.gltf", get_text_bytes(TREE(
        "\"cameras\": [{\"type\": \"perspective\", \"perspective\": {\"aspectRatio\": 2, \"yfov\": 0.5, "
        "\"znear\": 0.25, \"zfar\": 100}}, "
        "{\"type\": \"orthographic\", \"orthographic\": {\"xmag\": 7, \"ymag\": 3, \"znear\": 0, \"zfar\": 20}}], "
        "\"nodes\": [" NAMED("unmarked", ", \"camera\": 0") ", "
        NAMED("marked", ", \"camera\": 0" EXTRAS("\"cog_camera\": {}")) ", "
        NAMED("flat", ", \"camera\": 1" EXTRAS("\"cog_camera\": {\"far_plane\": 50, \"order\": 2}")) "]")));
    CHECK_EQ_STR("", logged);
    CHECK(!read_named(prefab, "unmarked", scene_api->camera_component()));
    const cog_camera *marked = read_named(prefab, "marked", scene_api->camera_component());
    CHECK(marked);
    CHECK_EQ_INT(COG_CAMERA_PERSPECTIVE, marked->projection);
    CHECK_EQ_FLOAT(0.5, marked->fov_y, 0);
    CHECK_EQ_FLOAT(0.25, marked->near_plane, 0);
    CHECK_EQ_FLOAT(100, marked->far_plane, 0);
    const cog_camera *flat = read_named(prefab, "flat", scene_api->camera_component());
    CHECK(flat);
    CHECK_EQ_INT(COG_CAMERA_ORTHOGRAPHIC, flat->projection);
    CHECK_EQ_FLOAT(6, flat->height, 0);
    CHECK(flat->near_plane > 0 && flat->near_plane < 1e-6f); // cog's 0 would be 1000 behind it
    CHECK_EQ_FLOAT(50, flat->far_plane, 0);
    CHECK_EQ_INT(2, flat->order);
}

TEST_CHILD(loads_cameras) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_cameras);
}

TEST(a_files_camera_is_taken_only_where_the_artist_marks_its_node) {
    CHECK_CHILD_PASSED(loads_cameras);
}

// ---- what fails

// The triangle's file but for one part of it.
#define WITH_ASSET(asset) MODEL(asset, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_NODES(nodes) MODEL(ASSET, nodes, PRIMITIVE, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_PRIMITIVE(primitive) MODEL(ASSET, NODES, primitive, POSITIONS ", " INDICES, VIEWS, BUFFER)
#define WITH_POSITIONS(positions) MODEL(ASSET, NODES, PRIMITIVE, positions ", " INDICES, VIEWS, BUFFER)
#define WITH_INDICES(indices) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " indices, VIEWS, BUFFER)
#define WITH_VIEWS(views) MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, views, BUFFER)
#define WITH_URI(uri) TRIANGLE("{\"byteLength\": 42, \"uri\": \"" uri "\"}")

// The same with an image, a texture and a material of it, inside the arrays' braces.
#define WITH_IMAGE(image, texture, index)                                                                              \
    MODEL(ASSET, NODES, PRIMITIVE, POSITIONS ", " INDICES, VIEWS,                                                      \
          BUFFER "],\n\"images\": [{" image "}], \"textures\": [{" texture "}],\n\"materials\": [{"                  \
          "\"emissiveTexture\": {\"index\": " index "}}")

// The largest number of 64 bits, which an addition to it wraps around.
#define LARGEST "18446744073709551615"

#define SPARSE(count, indices, value_offset)                                                                           \
    "{\"count\": " count ", \"indices\": {\"bufferView\": 0, " indices "}, "                                           \
    "\"values\": {\"bufferView\": 0, \"byteOffset\": " value_offset "}}"
#define WITH_SPARSE(count, indices, value_offset)                                                                      \
    WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"sparse\": "       \
                   SPARSE(count, indices, value_offset) "}")

#define WRONG_PACKING "bufferViews[0]: its meshopt compression has a byteStride or a count that it cannot have"

#define LARGEST_VIEW PACKED_VIEW("EXT", "0", "36", "4", "67108864", "268435456", "\"ATTRIBUTES\"")

static const struct {
    const char *text, *problem;
} broken_files[] = {
    {"{\"asset\": " ASSET ",\n\"meshes\": [}", "line 2: expected an object"},
    {WITH_ASSET("{\"version\": \"1.0\"}"), "asset.version is 1.0, and cog reads 2.0"},
    {WITH_ASSET("{}"), "asset has no version, so it is no glTF that cog reads"},
    // Past the end, by a little and by a number that wraps.
    {WITH_VIEWS("{\"buffer\": 0, \"byteLength\": 36}, {\"buffer\": 0, \"byteOffset\": 37, \"byteLength\": 6}"),
     "bufferViews[1] goes past the end of buffers[0]"},
    {WITH_VIEWS("{\"buffer\": 0, \"byteOffset\": " LARGEST ", \"byteLength\": 36}"),
     "bufferViews[0] goes past the end of buffers[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5126, \"count\": 4, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"byteOffset\": " LARGEST
                    ", \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"byteOffset\": " LARGEST
                    ", \"componentType\": 5126, \"count\": 0, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5126, \"count\": 1431655766, \"type\": \"VEC3\"}"),
     "accessors[0] goes past the end of bufferViews[0]"},
    {WITH_VIEWS("{\"buffer\": 0, \"byteLength\": 36, \"byteStride\": 4}"),
     "accessors[0]: its elements are larger than the byteStride of bufferViews[0]"},
    // 0x3f80 is half of the float 1.
    {WITH_INDICES("{\"bufferView\": 0, \"byteOffset\": 12, \"componentType\": 5123, \"count\": 3, "
                  "\"type\": \"SCALAR\"}"),
     "meshes[0].primitives[0]: index 1 is 16256, past its 3 vertices"},
    {WITH_INDICES("{\"bufferView\": 1, \"componentType\": 5123, \"count\": 2, \"type\": \"SCALAR\"}"),
     "meshes[0].primitives[0]: its indices make no triangle"},
    // What is not there, or of another kind.
    {WITH_NODES("{\"mesh\": 1}"), "nodes[0] names no mesh"},
    {WITH_NODES("{\"camera\": 0}"), "nodes[0] names no camera"},
    {WITH_NODES("{\"extensions\": {\"KHR_lights_punctual\": {\"light\": 0}}}"), "nodes[0] names no light"},
    {WITH_NODES("{\"children\": [1]}"), "nodes[0] has a child that is no node"},
    {WITH_NODES("{\"children\": [2]}, {\"children\": [2]}, {}"),
     "nodes[2] is a child twice, of nodes[0] and of nodes[1]"},
    // A round apart from the rest, with a node below it.
    {WITH_NODES("{}, {}, {\"children\": [3]}, {\"children\": [2, 1]}"),
     "nodes[2] is below itself: its parents go round"},
    {WITH_NODES("{\"scale\": [1, 1]}"), "line 2: 2 numbers, where 3 are due"},
    {TREE("\"scenes\": [{\"nodes\": [0]}]"), "scenes[0] names no node"},
    {TREE("\"scene\": 0"), "scene names no scene"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 2}}"), "meshes[0].primitives[0] has no POSITION"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 1}}"),
     "meshes[0].primitives[0]: its POSITION is no VEC3"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 2}"),
     "meshes[0].primitives[0]: its indices name no accessor"},
    {WITH_PRIMITIVE(PRIMITIVE_OF("0")), "meshes[0].primitives[0] names no material"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 0}"),
     "meshes[0].primitives[0]: its indices are not whole numbers from 0"},
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 0, \"type\": \"VEC3\"}"),
     "meshes[0].primitives[0]: its POSITION has no data"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0, \"NORMAL\": 2}}"),
     "meshes[0].primitives[0]: its NORMAL names no accessor"},
    {MODEL(ASSET, NODES, "{\"attributes\": {\"POSITION\": 0, \"_WIND\": 1}}",
           POSITIONS ", {\"bufferView\": 1, \"componentType\": 5123, \"count\": 2, \"type\": \"SCALAR\"}",
           VIEWS, BUFFER),
     "meshes[0].primitives[0]: its _WIND has 2 elements, and its POSITION 3"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"mode\": 7}"),
     "meshes[0].primitives[0]: its mode is 7, none of glTF's"},
    {MODEL(ASSET, NODES, "{\"attributes\": {\"POSITION\": 0}, \"mode\": 5}",
           "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\"}", VIEWS, BUFFER),
     "meshes[0].primitives[0]: its vertices make no triangle"},
    // Zeros by the count alone, which no data bounds.
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 4294967294, \"type\": \"VEC3\"}"),
     "meshes[0].primitives[0]: its vertices are more than a buffer holds"},
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 4294967294, \"type\": \"VEC3\", \"sparse\": "
                    SPARSE("1", "\"componentType\": 5123", "0") "}"),
     "accessors[0] has more data than a buffer holds"},
    // A sparse accessor's parts. The 16-bit number at byte 14 is 0x3f80.
    {WITH_SPARSE("1", "\"byteOffset\": 14, \"componentType\": 5123", "0"),
     "accessors[0].sparse changes element 16256 of its 3"},
    {WITH_SPARSE("19", "\"componentType\": 5123", "0"), "accessors[0].sparse goes past the end of bufferViews[0]"},
    {WITH_SPARSE("1", "\"componentType\": 5123", LARGEST),
     "accessors[0].sparse goes past the end of bufferViews[0]"},
    {WITH_SPARSE("1", "\"componentType\": 5126", "0"),
     "accessors[0].sparse: its indices are not whole numbers from 0"},
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"sparse\": {\"count\": 1, "
                    "\"indices\": {\"bufferView\": 0, \"componentType\": 5123}}}"),
     "accessors[0].sparse names no bufferView"},
    {WITH_POSITIONS("{\"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] names no bufferView"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5124, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] has no type, or no componentType of glTF's"},
    {WITH_VIEWS("{\"buffer\": 1, \"byteLength\": 36}"), "bufferViews[0] names no buffer"},
    // A packed view: how it is packed, and where, by numbers that do not fit.
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "12", "3", "36", "\"MESHLETS\"")),
     "line 5: meshopt packs nothing as \"MESHLETS\""},
    {WITH_VIEWS("{\"buffer\": 0, \"byteLength\": 36, \"extensions\": {\"EXT_meshopt_compression\": {}}}"),
     "line 5: a view packed by meshopt has no mode"},
    {WITH_VIEWS(PACKED_VIEW("EXT", LARGEST, "36", "12", "3", "36", "\"ATTRIBUTES\"")),
     "bufferViews[0] goes past the end of buffers[0]"},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "43", "12", "3", "36", "\"ATTRIBUTES\"")),
     "bufferViews[0] goes past the end of buffers[0]"},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "12", "4", "36", "\"ATTRIBUTES\"")), WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "18", "2", "36", "\"ATTRIBUTES\"")), WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "260", "2", "520", "\"ATTRIBUTES\"")), WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "12", "3", "36", "\"ATTRIBUTES\", \"filter\": \"OCTAHEDRAL\"")),
     WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "12", "3", "36", "\"INDICES\"")), WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "4", "10", "40", "\"TRIANGLES\"")), WRONG_PACKING},
    {WITH_VIEWS(PACKED_VIEW("EXT", "0", "36", "4", "67108865", "268435460", "\"ATTRIBUTES\"")),
     "bufferViews[0] has more data than a buffer holds"},
    {WITH_VIEWS(LARGEST_VIEW ", " LARGEST_VIEW ", " LARGEST_VIEW ", " LARGEST_VIEW ", " LARGEST_VIEW),
     "bufferViews[4]: the views packed by meshopt up to it hold more than 1024 MB"},
    // Every corner of many triangles at one vertex, in a file of few bytes.
    {MODEL(ASSET, NODES,
           "{\"attributes\": {\"POSITION\": 0, \"NORMAL\": 0, \"TEXCOORD_0\": 1}, \"indices\": 2, "
           "\"material\": 0}",
           "{\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}, "
           "{\"componentType\": 5126, \"count\": 3, \"type\": \"VEC2\"}, "
           "{\"componentType\": 5125, \"count\": 99000, \"type\": \"SCALAR\"}", VIEWS,
           BUFFER "], \"images\": [{\"uri\": \"../shared/rock.png\"}], \"textures\": [{\"source\": 0}], "
           "\"materials\": [{\"normalTexture\": {\"index\": 0}}"),
     "meshes[0].primitives[0]: too many of its triangles meet at one vertex to make tangents for its normal map: "
     "export it with tangents"},
    {TRIANGLE(PACKED_BUFFER), "buffers[0] has no uri, and nothing is packed in the file"},
    {TRIANGLE("{\"byteLength\": 43, \"uri\": \"data:;base64," TRIANGLE_BASE64 "\"}"),
     "buffers[0] has 42 bytes of its 43"},
    {WITH_URI("data:;base64,AAA*"), "buffers[0]: its data is not in base64"},
    // The files beside it, from its folder, "broken".
    {WITH_URI("hero.bin"), "buffers[0]: its file \"broken/hero.bin\" is not found"},
    {WITH_URI("../shared/indices.bin"), "buffers[0] has 6 bytes of its 42"},
    {WITH_URI("../../hero.bin"), "buffers[0]: its uri leaves the game's root"},
    {WITH_URI("%2e%2e/%2e%2e/hero.bin"), "buffers[0]: its uri leaves the game's root"},
    {WITH_URI("/hero.bin"),
     "buffers[0]: its uri is an address or an absolute path, and not a file beside the model"},
    {WITH_URI("https://example.com/hero.bin"),
     "buffers[0]: its uri is an address or an absolute path, and not a file beside the model"},
    {WITH_URI("hero%2.bin"), "buffers[0]: its uri is no path"},
    {WITH_URI("hero\\ud800.bin"), "buffers[0]: its uri is no path"},
    // Its images.
    {WITH_IMAGE("\"bufferView\": 2", "\"source\": 0", "0"), "images[0] names no bufferView"},
    {WITH_IMAGE("\"bufferView\": 0", "\"source\": 1", "0"), "textures[0] names no image"},
    {WITH_IMAGE("\"bufferView\": 0", "\"source\": 0, \"sampler\": 0", "0"), "textures[0] names no sampler"},
    {WITH_IMAGE("\"bufferView\": 0", "\"source\": 0", "1"), "materials[0]: its emissiveTexture names no texture"},
    {WITH_IMAGE("\"uri\": \"data:image/png,AAAA\"", "\"source\": 0", "0"), "images[0]: its data is not in base64"},
    {WITH_MATERIALS(PRIMITIVE, "", "\"KHR_texture_basisu\""),
     "it requires KHR_texture_basisu, which cog does not read: export its images as PNG, JPEG or WebP"},
    {WITH_MATERIALS(PRIMITIVE, "", "\"KHR_draco_mesh_compression\""),
     "it requires KHR_draco_mesh_compression, which cog does not read: export it with meshopt's compression, or with "
     "none"},
    {WITH_MATERIALS(PRIMITIVE, "", "\"KHR_mesh_quantization\", \"EXT_mesh_gpu_instancing\""),
     "it requires EXT_mesh_gpu_instancing, which cog does not read"},
};

// Checks that bytes fail as the index-th file, its log naming it and problem alone.
static void check_failing(uint32_t index, cog_bytes bytes, const char *problem) {
    char id[32], expected[256];
    snprintf(id, sizeof id, "broken/%u.gltf", index);
    snprintf(expected, sizeof expected, "\"%s\": %s", id, problem);
    const cog_prefab prefab = load(id, bytes);
    CHECK_EQ_STR(expected, logged);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
}

static void check_broken_files(void) {
    constexpr uint32_t text_count = sizeof broken_files / sizeof *broken_files;
    core_api->on_log(keep_log, nullptr);
    for (uint32_t i = 0; i < text_count; i++)
        check_failing(i, get_text_bytes(broken_files[i].text), broken_files[i].problem);

    check_failing(text_count, make_packed_file(1, true), "the .glb is of glTF version 1, and cog reads 2");
    check_failing(text_count + 1, make_packed_file(2, false),
                  "buffers[0] has no uri, and nothing is packed in the file");
    cog_bytes cut = make_packed_file(2, true);
    char problem[128];
    snprintf(problem, sizeof problem, "the .glb is cut short: it has %zu bytes of its %zu", cut.size - 1, cut.size);
    cut.size--;
    check_failing(text_count + 2, cut, problem);
    check_failing(text_count + 3, (cog_bytes){cut.ptr, 11}, "the .glb is cut short in its header");
    // Its JSON's size, made the largest there is.
    memset((uint8_t *)cut.ptr + 12, 0xff, 4);
    cut.size++;
    check_failing(text_count + 4, cut, "the .glb's chunk at byte 12 goes past its end");

    // One byte changed in what is packed: a start that is none of meshopt's, or more or less data than is there.
    static const struct {
        uint32_t view, at;
        uint8_t byte;
    } damages[] = {{0, 0, 0xb0},   {0, 3, 0xff},   {1, 77, 0xa2},  {1, 78, 0xaa}, {5, 263, 0xd1},
                   {5, 264, 0xff}, {6, 282, 0xe1}, {6, 283, 0x8c}, {7, 291, 0}};
    uint8_t data[sizeof packed_data];
    data_bytes = COG_BYTES(data);
    for (uint32_t i = 0; i < sizeof damages / sizeof *damages; i++) {
        memcpy(data, packed_data, sizeof data);
        data[damages[i].at] = damages[i].byte;
        snprintf(problem, sizeof problem, "bufferViews[%u]: its data packed by meshopt is damaged", damages[i].view);
        check_failing(text_count + 5 + i, get_text_bytes(packed_text), problem);
    }
    // Rotations of senseless values, which are read all the same.
    memcpy(data, packed_data, sizeof data);
    data[262] = 0xff;
    load("models/senseless.gltf", get_text_bytes(packed_text));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle_model("models/senseless.gltf"));
    data_bytes = (cog_bytes){};
}

TEST_CHILD(loads_broken_files) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_broken_files);
}

TEST(a_broken_file_fails_its_model_naming_the_place) {
    CHECK_CHILD_PASSED(loads_broken_files);
}

// ---- a small file that asks for more than any real one

// Adds count copies of item to text, a comma between them, and gives its size then.
static size_t add_copies(char *text, size_t used, const char *item, uint32_t count) {
    const size_t size = strlen(item);
    for (uint32_t i = 0; i < count; i++) {
        if (i) text[used++] = ',';
        memcpy(text + used, item, size);
        used += size;
    }
    text[used] = '\0';
    return used;
}

static size_t add_text(char *text, size_t used, const char *added) {
    return add_copies(text, used, added, 1);
}

// The start of a file of the triangle's, whose mesh and nodes follow.
static const char crafted_start[] =
    "{\"asset\": " ASSET ", \"accessors\": [" POSITIONS ", " INDICES "], \"bufferViews\": [" VIEWS "], "
    "\"buffers\": [" BUFFER "], \"meshes\": [{\"primitives\": [";

static void check_crafted_files(void) {
    constexpr uint32_t name_size = 1 << 20;
    core_api->on_log(keep_log, nullptr);
    char *text = core_api->alloc(name_size + (64 << 10));
    // A thousand nodes of a thousand primitives and more.
    size_t used = add_text(text, 0, crafted_start);
    used = add_copies(text, used, "{\"attributes\":{\"POSITION\":0}}", 1024);
    used = add_text(text, used, "]}], \"nodes\": [");
    used = add_copies(text, used, "{\"mesh\":0}", 1024);
    add_text(text, used, "]}");
    check_failing(0, get_text_bytes(text), "its nodes and their primitives make more than 1048576 entities");

    // A name of a megabyte for each of many entities.
    used = add_text(text, 0, crafted_start);
    used = add_text(text, used, PRIMITIVE_OF("0") ", " PRIMITIVE_OF("0") "]}], \"nodes\": [");
    used = add_copies(text, used, "{\"mesh\":0}", 513);
    used = add_text(text, used, "], \"materials\": [{\"name\": \"");
    memset(text + used, 'n', name_size);
    add_text(text, used + name_size, "\"}]}");
    check_failing(1, get_text_bytes(text), "nodes[512]: the names of the materials up to it are more than 1024 MB");

    used = add_text(text, 0, "{\"asset\": " ASSET ", \"extensionsUsed\": [");
    used = add_copies(text, used, "\"EXT_a\"", 257);
    add_text(text, used, "]}");
    check_failing(2, get_text_bytes(text), "line 1: more than 256 extensions");

    used = add_text(text, 0, "{\"materials\": {");
    used = add_copies(text, used, "\"a\":{\"shader\":\"a.wgsl\"}", 1025);
    add_text(text, used, "}}");
    traits_bytes = get_text_bytes(text);
    load("many.gltf", get_text_bytes(TRIANGLE(BUFFER)));
    CHECK_EQ_STR("\"many.gltf\": \"many.gltf.traits\": line 1: more than 1024 materials", logged);
    traits_bytes = (cog_bytes){};
    core_api->free(text);
}

TEST_CHILD(loads_crafted_files) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_crafted_files);
}

TEST(a_small_file_that_asks_for_more_than_a_real_one_fails) {
    CHECK_CHILD_PASSED(loads_crafted_files);
}

// ---- what breaks the specification and loads

static char extension_lines[1024];

// Keeps the lines that speak of extensions, after their levels.
static void keep_extension_log(void *, cog_log_level level, const char *text) {
    const size_t used = strlen(extension_lines);
    if (strstr(text, "cog does not read"))
        snprintf(extension_lines + used, sizeof extension_lines - used, "%s%s\n",
                 level == COG_LOG_INFO ? "" : "! ", text);
}

// A colour above 1, bounds of no mesh's, and extensions that cog does not read, one of them required too.
static void check_lenient_file(void) {
    core_api->set_log_level(COG_LOG_INFO);
    core_api->on_log(keep_extension_log, nullptr);
    const cog_prefab prefab = load("lenient.gltf", get_text_bytes(MODEL(
        ASSET, NODES, PRIMITIVE_OF("0"),
        "{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"min\": [9, 9, 9], "
        "\"max\": [1e9, -1]}, " INDICES,
        VIEWS, BUFFER "], \"extensionsUsed\": [\"KHR_lights_punctual\", \"KHR_materials_sheen\", \"KHR_xmp_json_ld\", "
        "\"EXT_mesh_gpu_instancing\", \"KHR_materials_clearcoat\", \"KHR_texture_basisu\"], "
        "\"extensionsRequired\": [\"KHR_materials_clearcoat\"], \"materials\": [{\"pbrMetallicRoughness\": "
        "{\"baseColorFactor\": [1.0000002, 1.5, 1, 1]}}")));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    CHECK_EQ_FLOAT(1.5, made_materials[0].values[1], 0);
    CHECK_EQ_STR("! \"lenient.gltf\": it requires KHR_materials_clearcoat, which cog does not read, so it is loaded "
                 "without its effect\n"
                 "! \"lenient.gltf\": it uses EXT_mesh_gpu_instancing, which cog does not read, so the copies it makes "
                 "of its meshes are missing\n"
                 "\"lenient.gltf\": it uses extensions that cog does not read: KHR_materials_sheen, KHR_xmp_json_ld, "
                 "KHR_texture_basisu\n", extension_lines);
}

TEST_CHILD(loads_a_lenient_file) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    run(check_lenient_file);
}

TEST(a_colour_above_1_and_wrong_bounds_load_and_the_extensions_left_unread_are_named) {
    CHECK_CHILD_PASSED(loads_a_lenient_file);
}

// The start of a WebP, inside the file, in a game that registered no decoder.
static void check_unread_image(void) {
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab =
        load("hero.gltf", get_text_bytes(WITH_IMAGE("\"uri\": \"data:image/webp;base64,UklGRgAAAABXRUJQ\"",
                                                    "\"source\": 0", "0")));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle_model("hero.gltf"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
    CHECK(strstr(logged, "\"hero.gltf#image/0\""));
    CHECK(strstr(logged, "call cog_decoder_register_webp"));
}

TEST_CHILD(loads_without_a_decoder) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_gltf_loader_register();
    run(check_unread_image);
}

TEST(an_image_inside_a_file_that_no_decoder_takes_fails_its_model_naming_the_call_to_add) {
    CHECK_CHILD_PASSED(loads_without_a_decoder);
}

// ---- a composition without what a model is made of

static const char *missing_api; // the one this child leaves out

static void *drop_api(void *, const void *, uint32_t *) {
    return nullptr;
}

static void check_missing_api(void) {
    core_api->on_log(keep_log, nullptr);
    file_bytes = get_text_bytes(TRIANGLE(BUFFER));
    const char *id = "hero.gltf";
    core_api->resources_load(&id, 1);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    char expected[128];
    snprintf(expected, sizeof expected, "\"hero.gltf\": a model needs %s, which is not registered", missing_api);
    CHECK_EQ_STR(expected, logged);
}

static void run_without(const char *api) {
    test_register_headless();
    cog_gltf_loader_register();
    missing_api = api;
    cog_api_register(api, drop_api, nullptr);
    run(check_missing_api);
}

TEST_CHILD(loads_without_ecs) {
    run_without(COG_ECS_API);
}

TEST_CHILD(loads_without_scene) {
    run_without(COG_SCENE_API);
}

TEST_CHILD(loads_without_gfx) {
    run_without(COG_GFX_API);
}

TEST(a_model_fails_naming_the_api_that_the_game_did_not_register) {
    CHECK_CHILD_PASSED(loads_without_ecs);
    CHECK_CHILD_PASSED(loads_without_scene);
    CHECK_CHILD_PASSED(loads_without_gfx);
}

// ---- the pieces a model loads in

static const cog_core_api *wrapped_core;

// The pieces of the loads since the last begin_pieces, called last first.
static struct {
    struct piece_call {
        cog_resource_run_fn fn;
        void *payload;
        uint32_t count;
    } calls[64];
    uint32_t call_count, piece_count;
    uint32_t stop_at; // the piece in whose place the model is unloaded or failed, from 1; 0 for none
    bool is_failed;
} pieces;

static void begin_pieces(uint32_t stop_at, bool is_failed) {
    memset(&pieces, 0, sizeof pieces);
    pieces.stop_at = stop_at;
    pieces.is_failed = is_failed;
}

static void run_from_last(void *payload, cog_resource res, uint32_t index) {
    const struct piece_call *call = payload;
    if (++pieces.piece_count != pieces.stop_at) call->fn(call->payload, res, call->count - 1 - index);
    else if (pieces.is_failed) core_api->resource_fail(res, "stopped");
    else core_api->resources_unload(&(const char *){core_api->resource_id_of(res.id)}, 1);
}

static void note_run(cog_resource res, cog_resource_run_fn fn, void *payload, uint32_t count) {
    struct piece_call *call = &pieces.calls[pieces.call_count++];
    CHECK(pieces.call_count <= sizeof pieces.calls / sizeof *pieces.calls);
    *call = (struct piece_call){fn, payload, count};
    wrapped_core->resource_run(res, run_from_last, call, count);
}

static void *wrap_core(void *, const void *current, uint32_t *) {
    static cog_core_api api;
    wrapped_core = current;
    api = *wrapped_core;
    api.resource_run = note_run;
    return &api;
}

// Composes a child whose pieces are counted and called last first, and whose allocations are counted. The loader keeps
// the core that is there as it registers.
static void compose_counted_pieces(void) {
    test_register_headless();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    cog_api_register(COG_CORE_API, wrap_core, nullptr);
    cog_api_register(COG_SCENE_API, wrap_scene, nullptr);
    cog_gltf_loader_register();
}

static void check_last_first(void) {
    static void (*const checks[])(void) = {check_images, check_packed_file, check_tangents, check_shapes,
                                           check_attributes};
    for (size_t i = 0; i < sizeof checks / sizeof *checks; i++) {
        begin_pieces(0, false);
        checks[i]();
        CHECK(pieces.piece_count > 1);
    }
}

TEST_CHILD(loads_last_first) {
    compose_counted_pieces();
    run(check_last_first);
}

TEST(a_model_whose_pieces_run_last_first_is_the_same_with_the_same_log) {
    CHECK_CHILD_PASSED(loads_last_first);
}

// Loads the packed model, stopped at a piece, and lets go of it.
static void load_stopped(uint32_t stop_at, bool is_failed) {
    static const char *const id = "models/packed.gltf";
    begin_pieces(stop_at, is_failed);
    load(id, get_text_bytes(packed_text));
    settle_model(id);
    CHECK_EQ_INT(stop_at ? COG_RESOURCE_FAILED : COG_RESOURCE_READY, core_api->get_resource_state(id));
    if (stop_at) CHECK_EQ_UINT(stop_at, pieces.piece_count);
    if (!stop_at || is_failed) core_api->resources_unload(&id, 1);
    // What was made is let go of over the next frames.
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
}

static void check_stopped(void) {
    test_allocations_wait_for_workers();
    core_api->on_log(keep_log, nullptr);
    data_bytes = COG_BYTES(packed_data);
    load_stopped(0, false);
    const uint32_t piece_count = pieces.piece_count;
    CHECK_EQ_UINT(8 + 1 + 2, piece_count); // its views in use, its image and its primitives
    for (uint32_t kind = 0; kind < 2; kind++) {
        // What is kept for good, such as the tables of handles, is there after the first time.
        for (uint32_t i = 1; i <= piece_count; i++) load_stopped(i, kind);
        const int64_t live = test_allocations_count_live();
        for (uint32_t i = 1; i <= piece_count; i++) load_stopped(i, kind);
        CHECK_EQ_INT(live, test_allocations_count_live());
    }
    load_stopped(0, false);
}

TEST_CHILD(stops_midway) {
    compose_counted_pieces();
    run(check_stopped);
}

TEST(a_model_unloaded_or_failed_at_any_of_its_pieces_leaves_nothing_behind) {
    CHECK_CHILD_PASSED(stops_midway);
}

// Primitives of ever more vertices, all from one list of positions, and every other one's first changed by a sparse
// accessor, so that workers each read, copy and interleave at once.
constexpr uint32_t many_count = 60;
static struct {
    float positions[many_count * 3][3], changed_position[3];
    uint8_t changed_vertex[4];
} many;
static uint32_t right_mesh_count; // atomically

static cog_mesh check_many_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    const uint32_t primitive = (uint32_t)atoi(strrchr(core_api->resource_id_of(res.id), '/') + 1);
    const float *first = primitive % 2 ? many.changed_position : many.positions[0];
    const size_t size = (primitive + 1) * 3 * sizeof *many.positions, first_size = sizeof *many.positions;
    if (vertices.size == size && memcmp(first, vertices.ptr, first_size) == 0 &&
        memcmp(many.positions[1], (const uint8_t *)vertices.ptr + first_size, size - first_size) == 0)
        __atomic_add_fetch(&right_mesh_count, 1, __ATOMIC_RELAXED);
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

static void *wrap_scene_for_many(void *, const void *current, uint32_t *) {
    static cog_scene_api api;
    wrapped_scene = current;
    api = *wrapped_scene;
    api.mesh_create = check_many_mesh;
    return &api;
}

static void write_many(char *text, size_t size) {
    static char primitives[many_count * 40], accessors[many_count * 320];
    for (uint32_t i = 0, used = 0, accessor_used = 0; i < many_count; i++) {
        const char *separator = i ? ", " : "";
        used += (uint32_t)snprintf(primitives + used, sizeof primitives - used,
                                   "%s{\"attributes\": {\"POSITION\": %u}}", separator, i);
        accessor_used += (uint32_t)snprintf(
            accessors + accessor_used, sizeof accessors - accessor_used,
            "%s{\"bufferView\": 0, \"componentType\": 5126, \"count\": %u, \"type\": \"VEC3\"", separator, (i + 1) * 3);
        if (i % 2)
            accessor_used += (uint32_t)snprintf(
                accessors + accessor_used, sizeof accessors - accessor_used,
                ", \"sparse\": {\"count\": 1, \"indices\": {\"bufferView\": 0, \"byteOffset\": %zu, "
                "\"componentType\": 5121}, \"values\": {\"bufferView\": 0, \"byteOffset\": %zu}}",
                offsetof(typeof(many), changed_vertex), offsetof(typeof(many), changed_position));
        accessor_used += (uint32_t)snprintf(accessors + accessor_used, sizeof accessors - accessor_used, "}");
    }
    snprintf(text, size,
             MODEL(ASSET, NODES, "%s", "%s", "{\"buffer\": 0, \"byteLength\": %zu}",
                   "{\"byteLength\": %zu, \"uri\": \"data.bin\"}"), primitives, accessors, sizeof many, sizeof many);
}

static cog_resource_state many_state;

static void quit_once_loaded(void *) {
    many_state = ecs_api->prefab_get_state(ecs_api->prefab_get("many.gltf"), false);
    if (many_state != COG_RESOURCE_PENDING) platform_api->quit();
}

TEST_CHILD(loads_on_the_workers) {
    test_register_headless();
    cog_gltf_loader_register();
    cog_api_register(COG_SCENE_API, wrap_scene_for_many, nullptr);
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    static char text[many_count * 400];
    write_many(text, sizeof text);
    for (uint32_t i = 0; i < many_count * 3; i++) many.positions[i][i % 3] = (float)(i + 1);
    many.changed_position[1] = -1;
    file_bytes = get_text_bytes(text);
    data_bytes = (cog_bytes){&many, sizeof many};
    mount_file_bytes(get_file);
    platform_api->on_update(quit_once_loaded, nullptr);
    cog_run();
    CHECK_EQ_INT(COG_RESOURCE_READY, many_state);
    CHECK_EQ_UINT(many_count, right_mesh_count);
}

TEST(meshes_made_on_the_workers_at_once_are_each_its_own_primitives) {
    SKIP_QUITTING_ON_IOS();
    CHECK_CHILD_PASSED(loads_on_the_workers);
}

// ---- the files that fuzz_tests.c damages

// What the nodes of components_text are written with: each component that a file may hold.
#define ON_NODE(component) "{\"name\": \"Door\", \"mesh\": 0" EXTRAS(component) "}"

static const char components_text[] = MODEL(ASSET,
    ON_NODE("\"cog_transform\": {\"position\": [1, 2, 3], \"rotation\": [0, 0, 0, 1], \"scale\": [2, 2, 2]}") ", "
    ON_NODE("\"cog_visibility\": {\"visible\": false, \"layers\": 3}, \"cog_draw_order\": {\"order\": -2}") ", "
    ON_NODE("\"cog_mesh\": {\"id\": \"hero.gltf#mesh/0/0\"}, \"cog_material\": {\"id\": \"materials/gold\"}") ", "
    ON_NODE("\"cog_camera\": {\"projection\": \"orthographic\", \"height\": 5, \"viewport\": [0, 0, 1, 1], "
            "\"target\": \"a.png\", \"clear_color\": \"#ff8000\"}") ", "
    ON_NODE("\"cog_light\": {\"type\": \"spot\", \"color\": [1, 0.5, 0], \"cast_shadows\": true}") ", "
    ON_NODE("\"cog_sprite\": {\"sprite\": \"cog:sprites/white\", \"size\": [2, 3], \"color\": \"#ff000080\"}") ", "
    ON_NODE("\"cog_text\": {\"color\": \"#ff0000\", \"outline_width\": 0.5, "
            "\"text\": {\"font\": \"lost.ttf\", \"string\": \"Hello\"}}") ", "
    ON_NODE("\"cog_animation_state\": {\"current\": {\"animation\": \"walk\", \"speed\": 2, \"loop\": 1}, "
            "\"fade_length\": 0.5}, \"cog_clip\": {\"rect\": [0, 0, 5, 5]}, "
            "\"cog_tint\": {\"color\": \"#00ff00\"}") ", "
    ON_NODE("\"cog_ui_element\": {\"flags\": [\"auto_width\", \"wrap\"], \"layout\": \"grid\", \"columns\": 3, "
            "\"padding\": [1, 2, 3, 4], \"text\": {\"string\": \"Play\"}, \"cursor\": \"hand\"}") ", "
    ON_NODE("\"cog_ui_looks\": {\"looks\": [{\"states\": [\"hovered\"], \"color\": \"#ffffff\"}]}, "
            "\"cog_ui_neighbours\": {\"up\": \"Door\", \"down\": null}, \"cog_ui_name\": {\"name\": \"play\"}") ", "
    ON_NODE("\"cog_ui_field\": {\"string\": \"Ann\", \"flags\": [\"multiline\"], \"max_length\": 9, "
            "\"kind\": \"email\"}, "
            "\"cog_ui_scroll\": {\"position\": [0, 7]}") ", "
    ON_NODE("\"game.spawn\": {\"team\": 7, \"delay\": 5}, \"game.tag\": {}, "
            "\"game.button\": {\"door\": \"Door\", \"others\": [null, \"Door\"], \"torch\": \"torch.prefab.json\"}"),
    PRIMITIVE, POSITIONS ", " INDICES, VIEWS, BUFFER);

void describe_good_components(void) {
    describe_components();
    ecs_api->component_register("game.wave", 16); // of own_traits
}

uint32_t get_good_files(const good_file **files) {
    static good_file good[28];
    const cog_bytes packed = make_packed_file(2, true);
    const good_file made[] = {
        {packed},
        {get_text_bytes(TRIANGLE(BUFFER))},
        {get_text_bytes(packed_text), COG_BYTES(packed_data)},
        {get_text_bytes(images_text)},
        {get_text_bytes(components_text)},
        {get_text_bytes(make_attributes_text()), {file_vertices, sizeof file_vertices}},
        {get_text_bytes(make_shapes_text()), {&shape, sizeof shape}},
        {get_text_bytes(make_tangents_text()), {&mirrored, sizeof mirrored}},
        {get_text_bytes(own_text), {}, get_text_bytes(own_traits)},
        {get_text_bytes(keyed_text), {}, get_text_bytes(keyed_traits)},
        {get_text_bytes(materials_text), {}, get_text_bytes("{\"least_glass_cover\": 0}")},
        {get_text_bytes(uvs_text), {&uvs, sizeof uvs}},
        {get_text_bytes(lights_text), {}, get_text_bytes("{\"light_scale\": 1, \"light_range_end\": 0.5}")},
        {get_text_bytes(trees[3].text)},
        {get_text_bytes(trees[7].text)},
        {get_text_bytes(get_skinned_text()), get_skinned_data()},
        {get_text_bytes(get_moved_text()), get_skinned_data()},
        {get_text_bytes(get_shaped_text()), get_skinned_data()},
        {get_text_bytes(get_clips_text()), get_clips_data(), get_text_bytes("{\"curve_rate\": 1000}")},
        {get_text_bytes(get_face_text()), get_face_data()},
        {get_text_bytes(get_library_text()), get_clips_data(), get_text_bytes(get_library_traits())},
        {get_text_bytes(get_targets_text()), get_targets_data()},
        {get_text_bytes(get_target_names_text()), get_targets_data()},
        {get_text_bytes(get_levels_text()), get_levels_data()},
        {get_text_bytes(get_hero_levels_text()), get_levels_data()},
        {get_text_bytes(get_twins_text()), get_levels_data()},
        {get_text_bytes(get_made_levels_text()), get_made_levels_data()},
        {get_text_bytes(get_made_levels_text()), get_made_levels_data(),
         get_text_bytes("{\"mesh_lods\": {\"errors\": [0.01, 0.05], \"least_triangles\": 500, "
                        "\"most_triangles_kept\": 0.5, \"least_area_kept\": 0.9}}")},
    };
    static_assert(sizeof made <= sizeof good);
    memcpy(good, made, sizeof made);
    *files = good;
    return sizeof made / sizeof *made;
}

cog_bytes read_file_beside(const char *path) {
    return get_file(path);
}
