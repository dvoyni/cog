// Models of one mesh loaded as prefabs (architecture.md, Models), each file a text here, or bytes made of one: as a
// .gltf and as a .glb, what the prefab, its mesh and its materials are made of, its images, a copy drawn, and what fails
// a file, by its message. cog_test_run runs once per process, so each body is a child's, on headless but where only
// pixels tell.

#include "gfx/images.h"
#include "run.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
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

static cog_bytes file_bytes; // the file loaded, whatever its id

static const char rough_traits[] = "{\"linear\": true}";

// The files beside it: the triangle's data in two, and images.
static cog_bytes get_file(const char *path) {
    if (strcmp(path, "models/hero 1.bin") == 0) return (cog_bytes){triangle_positions, sizeof triangle_positions};
    if (strcmp(path, "shared/indices.bin") == 0) return (cog_bytes){triangle_indices, sizeof triangle_indices};
    if (strcmp(path, "shared/rough.png.traits") == 0) return (cog_bytes){rough_traits, sizeof rough_traits - 1};
    if (strstr(path, "shared/") && strstr(path, ".png") && !strstr(path, ".traits")) return COG_BYTES(grey_128_png);
    return strstr(path, ".traits") || strstr(path, ".png") || strstr(path, ".bin") ? (cog_bytes){} : file_bytes;
}

// ---- running

static char logged[2048];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level < COG_LOG_WARN) return;
    size_t used = strlen(logged);
    snprintf(logged + used, sizeof logged - used, "%s%s", used ? "\n" : "", text);
}

// Loads bytes to its end as the file of that id.
static cog_prefab load(const char *id, cog_bytes bytes) {
    file_bytes = bytes;
    *logged = '\0';
    cog_prefab prefab = ecs_api->prefab_get(id);
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    return prefab;
}

static cog_bytes get_text_bytes(const char *text) {
    return (cog_bytes){text, strlen(text)};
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

// What scene was last given to make a mesh of, by a wrapper of it, as a game's plugin wraps an api.
static struct {
    cog_resource res;
    cog_mesh_layout layout;
    float positions[9];
    uint32_t indices[3];
    size_t vertices_size, indices_size;
} made_mesh;

static const cog_scene_api *wrapped_scene;

static cog_mesh note_mesh(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices) {
    made_mesh = (typeof(made_mesh)){
        .res = res, .layout = layout, .vertices_size = vertices.size, .indices_size = indices.size};
    if (vertices.size <= sizeof made_mesh.positions) memcpy(made_mesh.positions, vertices.ptr, vertices.size);
    if (indices.size == sizeof made_mesh.indices) memcpy(made_mesh.indices, indices.ptr, indices.size);
    return wrapped_scene->mesh_create(res, layout, vertices, indices);
}

// The materials that scene was given to make, in their order, each with its numbers.
typedef struct made_material {
    uint64_t id;
    cog_material_desc desc;
    float values[12];
    size_t values_size;
    uint64_t textures[5]; // in the order of texture_names
    uint64_t sampler;
} made_material;

static const char *const texture_names[] = {"base_color_texture", "metallic_roughness_texture", "normal_texture",
                                            "emissive_texture", "occlusion_texture"};

static made_material made_materials[8]; // the last ones, where more are made
static uint32_t made_material_count;
static made_material *last_made_material = made_materials;

static cog_material note_material(cog_resource res, const cog_material_desc *desc) {
    last_made_material = &made_materials[made_material_count++ % (sizeof made_materials / sizeof *made_materials)];
    *last_made_material = (made_material){.id = res.id, .desc = *desc};
    return wrapped_scene->material_create(res, desc);
}

static void note_binding(cog_material material, const char *name, cog_gfx_bind bind) {
    made_material *made = last_made_material;
    CHECK_EQ_UINT(made->id, material.id);
    if (bind.data.ptr) {
        CHECK_EQ_STR("material", name);
        CHECK(bind.data.size <= sizeof made->values);
        memcpy(made->values, bind.data.ptr, bind.data.size);
        made->values_size = bind.data.size;
    } else if (bind.sampler.id) {
        CHECK_EQ_STR("material_sampler", name);
        made->sampler = bind.sampler.id;
    } else {
        uint32_t slot = 0;
        while (slot < 5 && strcmp(name, texture_names[slot]) != 0) slot++;
        CHECK(slot < 5);
        made->textures[slot] = bind.texture.id;
    }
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

    CHECK_EQ_UINT(mesh.id, made_mesh.res.id);
    CHECK_EQ_UINT(COG_GFX_VERTEX_FLOAT32X3, made_mesh.layout.formats[0]);
    CHECK_EQ_UINT(COG_GFX_VERTEX_NONE, made_mesh.layout.formats[1]);
    CHECK_EQ_UINT(sizeof triangle_positions, made_mesh.vertices_size);
    CHECK(memcmp(triangle_positions, made_mesh.positions, sizeof triangle_positions) == 0);
    CHECK_EQ_UINT(sizeof made_mesh.indices, made_mesh.indices_size);
    for (uint32_t i = 0; i < 3; i++) CHECK_EQ_UINT(triangle_indices[i], made_mesh.indices[i]);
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
    CHECK_EQ_UINT(mesh.id, made_mesh.res.id);
    CHECK_EQ_UINT(24, made_mesh.vertices_size);
    CHECK(memcmp(triangle_positions, made_mesh.positions, 12) == 0);
    CHECK(memcmp(triangle_positions + 6, made_mesh.positions + 3, 12) == 0);
    CHECK_EQ_UINT(12, made_mesh.indices_size);
    CHECK_EQ_UINT(0, made_mesh.indices[0]);
    CHECK_EQ_UINT(0, made_mesh.indices[1]);
    CHECK_EQ_UINT(1, made_mesh.indices[2]);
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

static const char materials_text[] = WITH_MATERIALS(
    PRIMITIVE_OF("1") ", " PRIMITIVE_OF("1") ", " PRIMITIVE,
    "{},"
    "{\"pbrMetallicRoughness\": {\"baseColorFactor\": [0.5, 0.25, 0.125, 0.75], \"metallicFactor\": 0,"
    " \"roughnessFactor\": 0.25}, \"normalTexture\": {\"scale\": 0.5},"
    " \"occlusionTexture\": {\"strength\": 0.75}, \"doubleSided\": true, \"alphaMode\": \"BLEND\","
    " \"alphaCutoff\": 0.25, \"extensions\": {\"KHR_materials_emissive_strength\": {\"emissiveStrength\": 4}},"
    " \"emissiveFactor\": [0.5, 1, 0]},"
    "{\"alphaMode\": \"MASK\", \"extensions\": {\"KHR_materials_unlit\": {}}},"
    "{\"alphaCutoff\": 1.5, \"alphaMode\": \"MASK\"},"
    "{\"alphaCutoff\": 0, \"alphaMode\": \"MASK\"},"
    // One that breaks the specification, and wants more than cog has.
    "{\"pbrMetallicRoughness\": {\"baseColorFactor\": [0.5, 0.5, 0.5]}, \"emissiveFactor\": [1, 1, 1, 1],"
    " \"alphaMode\": \"SHINY\", \"extensions\": {\"KHR_materials_clearcoat\": {\"clearcoatFactor\": 1}}}",
    "\"KHR_materials_unlit\", \"KHR_materials_clearcoat\", \"KHR_materials_emissive_strength\"");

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
    {"default", "cog:shaders/lit", COG_GFX_BLEND_NONE, 0, COG_GFX_CULL_BACK, false, 48,
     {1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1}},
};

static void check_materials(void) {
    constexpr uint32_t count = sizeof expected_materials / sizeof *expected_materials;
    core_api->on_log(keep_log, nullptr);
    const cog_prefab prefab = load("hero.gltf", get_text_bytes(materials_text));
    CHECK_EQ_STR("hero.gltf: it requires KHR_materials_clearcoat, which cog does not read, so it is loaded without its "
                 "effect", logged);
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
    const cog_material *shown = ecs_api->prefab_read(prefab, (cog_entity){}, scene_api->material_component());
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

#define HERO "models/hero.gltf: "
#define MISSING ", so it counts as missing"

static const char *const expected_warnings[] = {
    HERO "textures[12] has no image that cog reads" MISSING,
    HERO "samplers[2] wraps its two directions differently, so cog:samplers/linear_mirror is used for it",
    HERO "images[4] is used as colour and as data, so it is made as data",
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
    CHECK_EQ_INT(COG_GFX_FORMAT_RGBA8, gfx_api->texture_get_format(gfx_api->texture_get(INSIDE("4"))));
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

// ---- a copy, drawn

// The colour in the middle of the next frame, its bytes in the target's order; 0 where no more frames come.
static uint32_t read_middle_pixel(void) {
    const cog_gfx_readback readback = gfx_api->read_frame();
    while (gfx_api->readback_poll(readback) == COG_GFX_READBACK_PENDING)
        if (!platform_api->test_step()) return 0;
    const cog_size size = gfx_api->readback_get_size(readback);
    const cog_bytes pixels = gfx_api->readback_get_data(readback);
    uint32_t pixel = 0;
    const size_t middle = ((size_t)(size.h / 2) * (size_t)size.w + (size_t)(size.w / 2)) * 4;
    if (middle + 4 <= pixels.size) memcpy(&pixel, (const uint8_t *)pixels.ptr + middle, 4);
    gfx_api->readback_close(readback);
    return pixel;
}

static cog_scene drawn_scene;

static void update_scene(void *) {
    scene_api->update(drawn_scene);
}

static void check_drawn_copy(void) {
    const cog_world world = ecs_api->world_create();
    drawn_scene = scene_api->create(world);
    scene_api->set_ambient_light(drawn_scene, (cog_vec3){1, 1, 1});
    platform_api->on_update(update_scene, nullptr);
    const cog_prefab prefab = load(
        "hero.gltf", get_text_bytes(WITH_MATERIALS(
                         PRIMITIVE_OF("0"), "{\"pbrMetallicRoughness\": {\"baseColorFactor\": [0, 1, 0, 1]}, "
                                            "\"extensions\": {\"KHR_materials_unlit\": {}}}", "")));

    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {0, 0, 0, 255}};
    // The triangle's middle in the target's, in front of the camera.
    const cog_transform eye = {{0, 0, 10}, cog_quat_identity(), {1, 1, 1}};
    const cog_transform place = {{-20, -20, 0}, cog_quat_identity(), {100, 100, 100}};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&eye, &camera}, 2, nullptr);
    CHECK(ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1,
                                     .components = (const cog_component[]){scene_api->transform_component()},
                                     .values = (const void *const[]){&place}, .component_count = 1}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    // Black until the shader's variant for the mesh is ready, however long that takes.
    uint32_t pixel;
    do {
        pixel = read_middle_pixel();
        CHECK(pixel);
    } while (pixel == 0xff000000);
    CHECK_EQ_UINT(0xff00ff00, pixel);
}

TEST_CHILD(draws_a_copy) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    run(check_drawn_copy);
}

TEST(a_copy_of_a_model_shows_its_mesh_in_its_materials_colour) {
    CHECK_CHILD_PASSED(draws_a_copy);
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
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 2}}"), "meshes[0].primitives[0] has no POSITION"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 1}}"),
     "meshes[0].primitives[0]: its POSITION is not of 3 floats"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 2}"),
     "meshes[0].primitives[0]: its indices name no accessor"},
    {WITH_PRIMITIVE(PRIMITIVE_OF("0")), "meshes[0].primitives[0] names no material"},
    {WITH_PRIMITIVE("{\"attributes\": {\"POSITION\": 0}, \"indices\": 0}"),
     "meshes[0].primitives[0]: its indices are not whole numbers from 0"},
    {WITH_POSITIONS("{\"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "meshes[0].primitives[0]: its POSITION has no data"},
    {WITH_POSITIONS("{\"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] names no bufferView"},
    {WITH_POSITIONS("{\"bufferView\": 0, \"componentType\": 5124, \"count\": 3, \"type\": \"VEC3\"}"),
     "accessors[0] has no type, or no componentType of glTF's"},
    {WITH_VIEWS("{\"buffer\": 1, \"byteLength\": 36}"), "bufferViews[0] names no buffer"},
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
}

TEST_CHILD(loads_broken_files) {
    test_register_headless();
    cog_gltf_loader_register();
    run(check_broken_files);
}

TEST(a_broken_file_fails_its_model_naming_the_place) {
    CHECK_CHILD_PASSED(loads_broken_files);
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
