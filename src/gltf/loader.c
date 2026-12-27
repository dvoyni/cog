// The loader of glTF models, "*.gltf" and "*.glb" (architecture.md, Models), in an object file of its own, which
// cog_gltf_loader_register alone brings in. It keeps the core registered as it registers itself, and gets ecs, scene
// and gfx once a model loads.
//
// A file's structure is read and checked first (gltf.h), then its buffers are found, and then each thing in it is made
// into its sub-id's handle: its meshes, and into the file's own the prefab that names them.

#include "core/api.h"
#include "ecs/api.h"
#include "gltf/gltf.h"
#include "scene/api.h"
#include "cog/gltf.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// A model being loaded.
typedef struct model {
    cog_resource res;
    const char *id;
    gltf_file file;
} model;

static void *allocate(void *, size_t size) {
    return core_api->arena_alloc(core_api->get_thread_arena(), size, alignof(max_align_t));
}

// ---- meshes

// The handle of a primitive's mesh, "hero.glb#mesh/3/0".
static cog_mesh get_primitive_mesh(const model *model, uint32_t mesh, uint32_t primitive) {
    const size_t size = strlen(model->id) + sizeof "#mesh/4294967295/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#mesh/%" PRIu32 "/%" PRIu32, model->id, mesh, primitive);
    return (cog_mesh){core_api->resource_id(id).id};
}

// The vertices of a primitive, each its position alone, for the caller to free.
static cog_bytes make_vertices(const model *model, const gltf_primitive *primitive) {
    constexpr size_t vertex_size = sizeof(cog_vec3);
    const gltf_elements positions = gltf_get_elements(&model->file, primitive->positions);
    const size_t size = positions.count * vertex_size;
    uint8_t *vertices = core_api->alloc(size);
    for (uint32_t i = 0; i < positions.count; i++)
        memcpy(vertices + i * vertex_size, positions.at + i * positions.stride, vertex_size);
    return (cog_bytes){vertices, size};
}

static uint32_t read_file_index(const uint8_t *at, gltf_component component) {
    switch (component) {
    case GLTF_UINT8: return at[0];
    case GLTF_UINT16: return at[0] | (uint32_t)at[1] << 8;
    default: return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
    }
}

// The indices of a primitive's whole triangles into indices, for the caller to free, ptr NULL for none. False where one
// is past the vertices, or no triangle is whole, which fails the model.
static bool make_indices(const model *model, const gltf_primitive *primitive, const char *place, cog_bytes *indices) {
    if (primitive->indices == GLTF_NONE) return true;
    const uint32_t vertex_count = model->file.accessors[primitive->positions].count;
    const gltf_component component = model->file.accessors[primitive->indices].component;
    const gltf_elements elements = gltf_get_elements(&model->file, primitive->indices);
    const uint32_t count = elements.count - elements.count % 3;
    if (!count) {
        core_api->resource_fail(model->res, "%s: its indices make no triangle", place);
        return false;
    }
    uint32_t *made = core_api->alloc(count * sizeof *made);
    *indices = (cog_bytes){made, count * sizeof *made};
    for (uint32_t i = 0; i < count; i++) {
        made[i] = read_file_index(elements.at + i * elements.stride, component);
        if (made[i] < vertex_count) continue;
        core_api->resource_fail(model->res, "%s: index %" PRIu32 " is %" PRIu32 ", past its %" PRIu32 " vertices",
                                place, i, made[i], vertex_count);
        return false;
    }
    return true;
}

// Makes the mesh of one primitive. False where its data is wrong, which fails the model.
static bool create_mesh(const model *model, uint32_t mesh, uint32_t index) {
    const gltf_primitive *primitive = &model->file.primitives[model->file.meshes[mesh].first_primitive + index];
    char place[64];
    snprintf(place, sizeof place, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]", mesh, index);
    cog_bytes indices = {};
    const bool is_right = make_indices(model, primitive, place, &indices);
    if (is_right) {
        const cog_bytes vertices = make_vertices(model, primitive);
        scene_api->mesh_create((cog_resource){get_primitive_mesh(model, mesh, index).id},
                               (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, vertices, indices);
        core_api->free((void *)vertices.ptr);
    }
    core_api->free((void *)indices.ptr);
    return is_right;
}

static bool create_meshes(const model *model) {
    for (uint32_t mesh = 0; mesh < model->file.mesh_count; mesh++)
        for (uint32_t i = 0; i < model->file.meshes[mesh].primitive_count; i++)
            if (!create_mesh(model, mesh, i)) return false;
    return true;
}

// ---- the tree

// Records the entity of the node at index, with its mesh.
static cog_entity record_node(const model *model, cog_command_buffer buffer, uint32_t index) {
    const uint32_t mesh = index < model->file.node_count ? model->file.nodes[index].mesh : GLTF_NONE;
    const cog_node node = {};
    const cog_transform transform = {.rotation = cog_quat_identity(), .scale = {1, 1, 1}};
    cog_mesh shown = {};
    if (mesh != GLTF_NONE && model->file.meshes[mesh].primitive_count) shown = get_primitive_mesh(model, mesh, 0);
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component()};
    const void *const values[] = {&node, &transform, &shown};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, shown.id ? 3 : 2, &entity);
    return entity;
}

static void create_prefab(const model *model) {
    const cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    const cog_entity root = record_node(model, buffer, 0);
    ecs_api->prefab_create(model->res, buffer, root);
}

// ---- loading

// The api that a model needs and the game did not register, or NULL.
static const char *find_missing_api(void) {
    return !cog_ecs_api_get() ? COG_ECS_API : !cog_scene_api_get() ? COG_SCENE_API : !cog_gfx_api_get() ? COG_GFX_API
                                                                                                      : nullptr;
}

// Finds the bytes of the buffer at index. False where they are missing or too few, which fails the model.
static bool find_buffer(model *model, uint32_t index) {
    const cog_json_string uri = model->file.buffers[index].uri;
    cog_bytes bytes = model->file.packed;
    if (uri.ptr) bytes = gltf_decode_data_uri(&model->file, uri);
    if (!bytes.ptr) {
        core_api->resource_fail(model->res, uri.ptr ? "buffers[%" PRIu32 "]: its data is not in base64"
                                                    : "buffers[%" PRIu32 "] has no uri, and nothing is packed in the file",
                                index);
        return false;
    }
    if (gltf_set_buffer(&model->file, index, bytes)) return true;
    core_api->resource_fail(model->res, "%s", model->file.problem);
    return false;
}

static void create_model(const model *model) {
    if (create_meshes(model)) create_prefab(model);
}

static void load_model(void *, cog_resource res, const char *id, cog_bytes bytes, cog_bytes, bool) {
    const char *missing = find_missing_api();
    if (missing) {
        core_api->resource_fail(res, "a model needs %s, which is not registered", missing);
        return;
    }
    model model = {.res = res, .id = id};
    if (!gltf_open(&model.file, bytes, (gltf_memory){.alloc = allocate})) {
        core_api->resource_fail(res, "%s", model.file.problem);
        return;
    }
    for (uint32_t i = 0; i < model.file.buffer_count; i++)
        if (!find_buffer(&model, i)) return;
    create_model(&model);
}

void cog_gltf_loader_register(void) {
    core_api->loader_register("*.gltf", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
    core_api->loader_register("*.glb", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
}
