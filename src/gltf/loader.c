// The loader of glTF models, "*.gltf" and "*.glb" (architecture.md, Models), in an object file of its own, which
// cog_gltf_loader_register alone brings in. It keeps the core registered as it registers itself, and gets ecs, scene
// and gfx once a model loads.
//
// A file's structure is read and checked first (gltf.h), then its buffers are found, and then each thing in it is made
// into its sub-id's handle: its meshes and its materials, and into the file's own the prefab that names them.

#include "core/api.h"
#include "ecs/api.h"
#include "gfx/api.h"
#include "gltf/gltf.h"
#include "platform/api.h"
#include "scene/api.h"
#include "cog/gltf.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// A model being loaded. It and all of its file's structure are core_api->resource_alloc's, so they last as long as its
// loading does.
typedef struct model {
    cog_resource res;
    const char *id;
    gltf_file file;
    uint32_t found_buffer_count; // the first of the file's buffers, whose bytes are found
    const char *path;            // of the one after them, while it is read from a file beside the model
} model;

static void *allocate(void *payload, size_t size) {
    return core_api->resource_alloc(((const model *)payload)->res, size);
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
    const gltf_element_array positions = gltf_get_elements(&model->file, primitive->positions);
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
    const gltf_element_array elements = gltf_get_elements(&model->file, primitive->indices);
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

// ---- materials

// The uniform data of cog:shaders/lit's "material" binding, as WGSL lays out its CogLitMaterial.
typedef struct lit_values {
    float base_color[4];
    float emissive[3], metallic;
    float roughness, normal_scale, occlusion_strength, padding;
} lit_values;

static_assert(sizeof(lit_values) == 48);

// The handle of the file's material at index, "hero.glb#material/2", or for GLTF_NONE that of the primitives which name
// none, "hero.glb#material/default". scene gives it, and not core, so that scene has its shaders under their ids by
// the time one is asked for.
static cog_material get_material(const model *model, uint32_t index) {
    const size_t size = strlen(model->id) + sizeof "#material/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    if (index == GLTF_NONE) snprintf(id, size, "%s#material/default", model->id);
    else snprintf(id, size, "%s#material/%" PRIu32, model->id, index);
    return scene_api->material_get(id);
}

// Makes the material of handle, whole: its state, then its bindings.
static void create_material(cog_material handle, const gltf_material *material) {
    // A cutoff of 0, as one below it, hides nothing, and is none to scene.
    const bool has_cutoff = material->alpha_mode == GLTF_MASK && material->alpha_cutoff > 0;
    scene_api->material_create(
        (cog_resource){handle.id},
        &(cog_material_desc){
            .shader = gfx_api->shader_get(material->is_unlit ? "cog:shaders/unlit" : "cog:shaders/lit"),
            .blend = material->alpha_mode == GLTF_BLEND ? COG_GFX_BLEND_ALPHA : COG_GFX_BLEND_NONE,
            .alpha_cutoff = has_cutoff ? material->alpha_cutoff : 0,
            .cull = material->is_double_sided ? COG_GFX_CULL_NONE : COG_GFX_CULL_BACK,
            .no_depth_write = material->alpha_mode == GLTF_BLEND,
        });
    lit_values values = {
        .metallic = material->metallic,
        .roughness = material->roughness,
        .normal_scale = material->normal_scale,
        .occlusion_strength = material->occlusion_strength,
    };
    memcpy(values.base_color, material->base_color, sizeof values.base_color);
    memcpy(values.emissive, material->emissive, sizeof values.emissive);
    // unlit's struct is the colour that lit's begins with.
    const size_t size = material->is_unlit ? sizeof values.base_color : sizeof values;
    scene_api->material_set_binding(handle, "material", (cog_gfx_bind){.data = {&values, size}});
}

static bool has_primitive_without_material(const gltf_file *file) {
    for (uint32_t i = 0; i < file->primitive_count; i++)
        if (file->primitives[i].material == GLTF_NONE) return true;
    return false;
}

static void create_materials(const model *model) {
    for (uint32_t i = 0; i < model->file.material_count; i++)
        create_material(get_material(model, i), &model->file.materials[i]);
    if (!has_primitive_without_material(&model->file)) return;
    const gltf_material material = gltf_make_default_material();
    create_material(get_material(model, GLTF_NONE), &material);
}

// Warns of each material extension that the file requires and cog does not read: the model loads without its effect.
static void warn_of_missing_effects(const model *model) {
    static const char prefix[] = "KHR_materials_";
    constexpr size_t prefix_size = sizeof prefix - 1;
    for (uint32_t i = 0; i < model->file.required_extension_count; i++) {
        const cog_json_string name = model->file.required_extensions[i];
        if (name.size < prefix_size || memcmp(name.ptr, prefix, prefix_size) != 0) continue;
        if (cog_json_is_equal(name, "KHR_materials_unlit") ||
            cog_json_is_equal(name, "KHR_materials_emissive_strength"))
            continue;
        core_api->log(COG_LOG_WARN, "%s: it requires %.*s, which cog does not read, so it is loaded without its effect",
                      model->id, name.size < 64 ? (int)name.size : 64, name.ptr);
    }
}

// ---- the tree

// Records the entity of the node at index, with its mesh and that one's material.
static cog_entity record_node(const model *model, cog_command_buffer buffer, uint32_t index) {
    const uint32_t mesh = index < model->file.node_count ? model->file.nodes[index].mesh : GLTF_NONE;
    const cog_node node = {};
    const cog_transform transform = {.rotation = cog_quat_identity(), .scale = {1, 1, 1}};
    cog_mesh shown = {};
    cog_material material = {};
    if (mesh != GLTF_NONE && model->file.meshes[mesh].primitive_count) {
        shown = get_primitive_mesh(model, mesh, 0);
        material = get_material(model, model->file.primitives[model->file.meshes[mesh].first_primitive].material);
    }
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component(), scene_api->material_component()};
    const void *const values[] = {&node, &transform, &shown, &material};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, shown.id ? 4 : 2, &entity);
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

static void create_model(const model *model) {
    if (!create_meshes(model)) return;
    warn_of_missing_effects(model);
    create_materials(model);
    create_prefab(model);
}

// Gives the next buffer its bytes. False where they are too few, which fails the model.
static bool set_next_buffer(model *model, cog_bytes bytes) {
    if (gltf_set_buffer(&model->file, model->found_buffer_count, bytes)) {
        model->found_buffer_count++;
        return true;
    }
    core_api->resource_fail(model->res, "%s", model->file.problem);
    return false;
}

// Finds the bytes of the next buffer in the model's own file. False where they are not there, which fails the model.
static bool find_own_buffer(model *model) {
    const cog_json_string uri = model->file.buffers[model->found_buffer_count].uri;
    const cog_bytes bytes = uri.ptr ? gltf_decode_data_uri(&model->file, uri) : model->file.packed;
    if (bytes.ptr) return set_next_buffer(model, bytes);
    core_api->resource_fail(model->res,
                            uri.ptr ? "buffers[%" PRIu32 "]: its data is not in base64"
                                    : "buffers[%" PRIu32 "] has no uri, and nothing is packed in the file",
                            model->found_buffer_count);
    return false;
}

static void take_buffer_file(void *payload, cog_resource res, cog_file_state state, cog_bytes bytes);

// Starts reading the next buffer from the file its uri names. One that names none fails the model.
static void read_buffer_file(model *model) {
    const char *problem;
    model->path = gltf_make_path(&model->file, model->id, model->file.buffers[model->found_buffer_count].uri, &problem);
    if (model->path) fs_api->resource_read(model->res, model->path, take_buffer_file, model);
    else core_api->resource_fail(model->res, "buffers[%" PRIu32 "]: its uri %s", model->found_buffer_count, problem);
}

// Finds the buffers left, then makes the model. A file's bytes last until the work begun in its read's callback has
// ended, so each read begins the next, and all of them are there for the last.
static void find_buffers(model *model) {
    while (model->found_buffer_count < model->file.buffer_count) {
        const cog_json_string uri = model->file.buffers[model->found_buffer_count].uri;
        if (uri.ptr && !gltf_is_data_uri(uri)) {
            read_buffer_file(model);
            return;
        }
        if (!find_own_buffer(model)) return;
    }
    create_model(model);
}

static void take_buffer_file(void *payload, cog_resource res, cog_file_state state, cog_bytes bytes) {
    model *model = payload;
    if (state != COG_FILE_READY) {
        core_api->resource_fail(res, "buffers[%" PRIu32 "]: its file \"%s\" %s", model->found_buffer_count, model->path,
                                state == COG_FILE_NOT_FOUND ? "is not found" : "could not be read");
        return;
    }
    if (set_next_buffer(model, bytes)) find_buffers(model);
}

static void load_model(void *, cog_resource res, const char *, cog_bytes bytes, cog_bytes, bool) {
    const char *missing = find_missing_api();
    if (missing) {
        core_api->resource_fail(res, "a model needs %s, which is not registered", missing);
        return;
    }
    model *model = core_api->resource_alloc(res, sizeof *model);
    model->res = res;
    model->id = core_api->resource_id_of(res.id); // the one given may not outlast this call
    if (gltf_open(&model->file, bytes, (gltf_memory){.alloc = allocate, .payload = model})) find_buffers(model);
    else core_api->resource_fail(res, "%s", model->file.problem);
}

void cog_gltf_loader_register(void) {
    core_api->loader_register("*.gltf", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
    core_api->loader_register("*.glb", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
}
