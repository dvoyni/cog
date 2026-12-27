// The loader of glTF models, "*.gltf" and "*.glb" (architecture.md, Models), in an object file of its own, which
// cog_gltf_loader_register alone brings in. It keeps the core registered as it registers itself, and gets ecs, scene
// and gfx once a model loads.
//
// A file's structure is read and checked first (gltf.h), then its buffers are found, and then each thing in it is made
// into its sub-id's handle: its meshes, its materials and the images inside it, and into the file's own the prefab that
// names them. The images beside it are waited for, before the materials, to be made and not decoded.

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

// An image that a material uses, as a texture.
typedef struct model_image {
    cog_gfx_texture texture; // 0 for a missing one, and one that no material uses
    const char *path;        // its id, for one beside the model; NULL for one inside it
} model_image;

// A model being loaded. It and all of its file's structure are core_api->resource_alloc's, so they last as long as its
// loading does.
typedef struct model {
    cog_resource res;
    const char *id;
    gltf_file file;
    uint32_t found_buffer_count; // the first of the file's buffers, whose bytes are found
    const char *path;            // of the one after them, while it is read from a file beside the model
    model_image *images;         // the file's, in its order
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

// ---- images

// The bytes of an image inside the file: ptr NULL for data not in base64.
static cog_bytes get_image_bytes(const gltf_file *file, const gltf_image *image) {
    if (image->view == GLTF_NONE) return gltf_decode_data_uri(file, image->uri);
    const gltf_view *view = &file->views[image->view];
    return (cog_bytes){file->buffers[view->buffer].bytes + (size_t)view->offset, (size_t)view->size};
}

// Makes the texture of the image at index, one inside the file, "hero.glb#image/3". False where it has no data, which
// fails the model, as an image that does not decode does later.
static bool create_image(model *model, uint32_t index) {
    const gltf_image *image = &model->file.images[index];
    const cog_bytes bytes = get_image_bytes(&model->file, image);
    if (!bytes.ptr || !bytes.size) {
        core_api->resource_fail(model->res, "images[%" PRIu32 "]: %s", index,
                                bytes.ptr ? "it is empty" : "its data is not in base64");
        return false;
    }
    const bool is_data = image->slots & GLTF_DATA_SLOTS;
    if (is_data && image->slots & ~GLTF_DATA_SLOTS)
        core_api->log(COG_LOG_WARN, "%s: images[%" PRIu32 "] is used as colour and as data, so it is made as data",
                      model->id, index);
    const size_t size = strlen(model->id) + sizeof "#image/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#image/%" PRIu32, model->id, index);
    model->images[index].texture =
        gfx_api->texture_create_image(core_api->resource_id(id), bytes, &(cog_gfx_image_desc){.linear = is_data});
    return true;
}

// Names the file of the image at index, one beside the model. One that names none is missing.
static void find_image_file(model *model, uint32_t index) {
    const gltf_image *image = &model->file.images[index];
    const char *problem = "is left out";
    const char *path = image->uri.ptr ? gltf_make_path(&model->file, model->id, image->uri, &problem) : nullptr;
    if (path)
        model->images[index] = (model_image){.texture = {core_api->resource_id(path).id}, .path = path};
    else
        core_api->log(COG_LOG_WARN, "%s: images[%" PRIu32 "]: its uri %s, so it counts as missing", model->id, index,
                      problem);
}

static bool is_srgb(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_RGBA8_SRGB:
    case COG_GFX_FORMAT_BGRA8_SRGB:
    case COG_GFX_FORMAT_BC1_SRGB:
    case COG_GFX_FORMAT_BC7_SRGB:
    case COG_GFX_FORMAT_ASTC_4X4_SRGB:
    case COG_GFX_FORMAT_ASTC_6X6_SRGB:
    case COG_GFX_FORMAT_ASTC_8X8_SRGB: return true;
    default: return false;
    }
}

// Whether the id of handle holds a resource that is no texture, as an image of a format that no loader is registered
// for is, loaded as plain data. The one state that has no reason to tell.
static bool has_another_type(cog_gfx_texture handle) {
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(handle.id, gfx_resource_type_get(COG_GFX_RESOURCE_TEXTURE), nullptr, &state, why);
    return state == COG_RESOURCE_FAILED && !why[0];
}

// Looks at an image beside the model, made or failed. One that failed keeps its handle, drawn as its slot's default.
static void check_image_file(model *model, uint32_t index) {
    model_image *image = &model->images[index];
    if (has_another_type(image->texture)) {
        core_api->log(COG_LOG_WARN, "%s: images[%" PRIu32 "]: its file \"%s\" is not loaded as a texture, so it "
                                    "counts as missing", model->id, index, image->path);
        image->texture = (cog_gfx_texture){};
        return;
    }
    const uint32_t data_slots = model->file.images[index].slots & GLTF_DATA_SLOTS;
    if (!data_slots || !is_srgb(gfx_api->texture_get_format(image->texture))) return;
    core_api->log(COG_LOG_WARN, "%s is %s in %s: add {\"linear\": true} to %s.traits", image->path,
                  data_slots & 1u << GLTF_NORMAL               ? "a normal map"
                  : data_slots & 1u << GLTF_METALLIC_ROUGHNESS ? "a metallic-roughness map"
                                                               : "an occlusion map",
                  model->id, image->path);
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

// The one of cog's samplers that is the file's at index, or for GLTF_NONE the specification's default. One whose two
// directions wrap differently wraps both as the one that is not clamp does, or as the first where neither is.
static const char *get_sampler_id(const gltf_file *file, uint32_t index) {
    if (index == GLTF_NONE) return "cog:samplers/linear_repeat";
    const gltf_sampler *sampler = &file->samplers[index];
    switch (sampler->wrap_u == GLTF_CLAMP ? sampler->wrap_v : sampler->wrap_u) {
    case GLTF_CLAMP: return sampler->is_nearest ? "cog:samplers/nearest_clamp" : "cog:samplers/linear_clamp";
    case GLTF_MIRROR: return sampler->is_nearest ? "cog:samplers/nearest_mirror" : "cog:samplers/linear_mirror";
    default: return sampler->is_nearest ? "cog:samplers/nearest_repeat" : "cog:samplers/linear_repeat";
    }
}

// Binds the textures of the material at index, and the one sampler of them all: the base colour's, else its first's.
static void bind_textures(const model *model, cog_material handle, uint32_t index) {
    static const char *const names[GLTF_SLOT_COUNT] = {"base_color_texture", "metallic_roughness_texture",
                                                       "normal_texture", "emissive_texture", "occlusion_texture"};
    const char *sampler = nullptr;
    for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
        const uint32_t used = model->file.materials[index].textures[slot];
        if (used == GLTF_NONE) continue;
        const gltf_texture *texture = &model->file.textures[used];
        const char *asked = get_sampler_id(&model->file, texture->sampler);
        if (!sampler) sampler = asked;
        else if (strcmp(sampler, asked) != 0)
            core_api->log(COG_LOG_WARN, "%s: materials[%" PRIu32 "]: its %s asks for %s, and is drawn with %s, as the "
                                        "material's first", model->id, index, names[slot], asked, sampler);
        const cog_gfx_texture image =
            texture->image == GLTF_NONE ? (cog_gfx_texture){} : model->images[texture->image].texture;
        if (image.id) scene_api->material_set_binding(handle, names[slot], (cog_gfx_bind){.texture = image});
    }
    if (sampler)
        scene_api->material_set_binding(handle, "material_sampler",
                                        (cog_gfx_bind){.sampler = gfx_api->sampler_get(sampler)});
}

// Makes the material of handle: its state, then its numbers.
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
    for (uint32_t i = 0; i < model->file.material_count; i++) {
        const cog_material handle = get_material(model, i);
        create_material(handle, &model->file.materials[i]);
        bind_textures(model, handle, i);
    }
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

// Warns of what in the file's textures cog draws otherwise than the file says, whichever materials use them.
static void warn_of_textures(const model *model) {
    for (uint32_t i = 0; i < model->file.texture_count; i++)
        if (model->file.textures[i].image == GLTF_NONE)
            core_api->log(COG_LOG_WARN, "%s: textures[%" PRIu32 "] has no image that cog reads, so it counts as "
                                        "missing", model->id, i);
    for (uint32_t i = 0; i < model->file.sampler_count; i++)
        if (model->file.samplers[i].wrap_u != model->file.samplers[i].wrap_v)
            core_api->log(COG_LOG_WARN,
                          "%s: samplers[%" PRIu32 "] wraps its two directions differently, so %s is used for it",
                          model->id, i, get_sampler_id(&model->file, i));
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

// Makes the rest of the model, once each image beside it is made or has failed.
static void take_image_files(void *payload, cog_resource, const bool *, uint32_t) {
    model *model = payload;
    for (uint32_t i = 0; i < model->file.image_count; i++)
        if (model->images[i].path) check_image_file(model, i);
    create_materials(model);
    create_prefab(model);
}

// Makes the images inside the file, and waits for those beside it, whose paths' resources are made as their files have
// been read; then makes the rest of the model.
static void find_images(model *model) {
    const uint32_t count = model->file.image_count;
    model->images = allocate(model, count * sizeof *model->images);
    const char **paths = allocate(model, count * sizeof *paths);
    uint32_t path_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!model->file.images[i].slots) continue;
        if (!gltf_is_image_inside(&model->file.images[i])) find_image_file(model, i);
        else if (!create_image(model, i)) return;
        if (model->images[i].path) paths[path_count++] = model->images[i].path;
    }
    if (path_count) core_api->resources_wait(model->res, paths, path_count, take_image_files, model);
    else take_image_files(model, model->res, nullptr, 0);
}

static void create_model(model *model) {
    if (!create_meshes(model)) return;
    warn_of_missing_effects(model);
    warn_of_textures(model);
    find_images(model);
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
