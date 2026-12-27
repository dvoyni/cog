// The loader of glTF models, "*.gltf" and "*.glb" (architecture.md, Models), in an object file of its own, which
// cog_gltf_loader_register alone brings in. It keeps the core registered as it registers itself, and gets ecs, scene
// and gfx once a model loads.
//
// A file's structure is read and checked first (gltf.h), then its buffers are found, and then each thing in it is made
// into its sub-id's handle: its meshes, and into the file's own the prefab that names them.

#include "core/api.h"
#include "ecs/api.h"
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
    cog_entity *entities;        // each node's, by its index in the file; {0} for one the model is not made of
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

// ---- the tree

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

// Records an entity below parent, {0} for the root, with a mesh where shown is one.
static cog_entity record_entity(cog_command_buffer buffer, cog_entity parent, const cog_transform *transform,
                                cog_mesh shown, const char *name) {
    const cog_node node = {.parent = parent};
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component()};
    const void *const values[] = {&node, transform, &shown};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, shown.id ? 3 : 2, &entity);
    if (name) ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

// Records the entity of the node at index, with all it has but the children made for its mesh's primitives.
static cog_entity record_node(const model *model, cog_command_buffer buffer, cog_entity parent, uint32_t index) {
    const gltf_node *node = &model->file.nodes[index];
    const cog_transform transform = {node->position, node->rotation, node->scale};
    const char *name = gltf_copy_text(&model->file, node->name);
    cog_mesh shown = {};
    if (node->mesh != GLTF_NONE && model->file.meshes[node->mesh].primitive_count == 1)
        shown = get_primitive_mesh(model, node->mesh, 0);
    const cog_entity entity = record_entity(buffer, parent, &transform, shown, name);
    if (node->is_hidden) {
        const cog_visibility hidden = {.visible = false, .layers = 1};
        ecs_api->command_buffer_add(buffer, &entity, 1, scene_api->visibility_component(), &hidden);
    }
    if (node->is_skewed)
        core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] \"%s\": its matrix is skewed, so it gets the nearest "
                                    "position, rotation and scale", model->id, index, name ? name : "");
    return entity;
}

// Records a child of the node at index, named after its material, for each primitive of a mesh of several.
static void record_primitives(const model *model, cog_command_buffer buffer, uint32_t index) {
    const gltf_file *file = &model->file;
    const uint32_t mesh = file->nodes[index].mesh;
    if (mesh == GLTF_NONE || file->meshes[mesh].primitive_count < 2) return;
    for (uint32_t i = 0; i < file->meshes[mesh].primitive_count; i++) {
        const uint32_t material = file->primitives[file->meshes[mesh].first_primitive + i].material;
        const char *name = material == GLTF_NONE ? nullptr : gltf_copy_text(file, file->materials[material].name);
        record_entity(buffer, model->entities[index], &unmoved, get_primitive_mesh(model, mesh, i), name);
    }
}

// Names in the log the scenes that the model leaves out, as many as fit a line.
static void log_scenes_left_out(const model *model) {
    if (model->file.scene_count < 2) return;
    char names[512] = "";
    for (uint32_t i = 0, used = 0; i < model->file.scene_count && used < sizeof names; i++) {
        if (i == model->file.scene) continue;
        const char *name = gltf_copy_text(&model->file, model->file.scenes[i].name);
        used += (uint32_t)snprintf(names + used, sizeof names - used, "%sscenes[%" PRIu32 "] \"%s\"",
                                   used ? ", " : "", i, name ? name : "");
    }
    core_api->log(COG_LOG_INFO, "\"%s\" is made of scenes[%" PRIu32 "], and leaves out %s", model->id,
                  model->file.scene, names);
}

static void create_prefab(model *model) {
    const gltf_file *file = &model->file;
    log_scenes_left_out(model);
    model->entities = core_api->resource_alloc(model->res, file->node_count * sizeof *model->entities);
    const cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root = {};
    if (file->top_count != 1) root = record_entity(buffer, (cog_entity){}, &unmoved, (cog_mesh){}, nullptr);
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], parent = file->nodes[index].parent;
        model->entities[index] =
            record_node(model, buffer, parent == GLTF_NONE ? root : model->entities[parent], index);
    }
    // Siblings stand as they are recorded, so these come after the nodes' own children.
    for (uint32_t i = 0; i < file->tree_count; i++) record_primitives(model, buffer, file->tree[i]);
    ecs_api->prefab_create(model->res, buffer, file->top_count == 1 ? model->entities[file->tree[0]] : root);
}

// ---- loading

// The api that a model needs and the game did not register, or NULL.
static const char *find_missing_api(void) {
    return !cog_ecs_api_get() ? COG_ECS_API : !cog_scene_api_get() ? COG_SCENE_API : !cog_gfx_api_get() ? COG_GFX_API
                                                                                                      : nullptr;
}

static void create_model(model *model) {
    if (create_meshes(model)) create_prefab(model);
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
