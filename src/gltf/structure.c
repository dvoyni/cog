// A glTF file's structure read and checked (gltf.h; architecture.md, Models, What of a file is read), over the JSON
// reader and libc alone, so that cogtool is built with it too.
//
// The JSON is walked once, each array of the file's into one of the structure's, in whatever order they come: what one
// names in another is checked once all are read. A field that cog does not read is passed over. What is wrong while
// walking is told by its line, as any JSON's, and what is found after by its place, "accessors[2]".
//
// Every number is read in 64 bits and compared before it is added to or multiplied, so that none wraps around, size_t
// having 32 bits on the web.

#include "gltf/gltf.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ---- problems and memory

// Keeps the first problem of the file, and gives false.
[[gnu::format(printf, 2, 3)]] static bool fail(gltf_file *file, const char *fmt, ...) {
    if (file->problem[0]) return false;
    va_list args;
    va_start(args, fmt);
    vsnprintf(file->problem, sizeof file->problem, fmt, args);
    va_end(args);
    return false;
}

static void *allocate(const gltf_file *file, uint64_t size) {
    // One too large to count asks for everything, which ends the process as any lack of memory does.
    return file->memory.alloc(file->memory.payload, size > SIZE_MAX ? SIZE_MAX : (size_t)size);
}

// Items with room for one more after the count there are: the same, or, each time they fill a power of 2, a copy twice
// as long.
static void *make_room(const gltf_file *file, void *items, uint32_t count, size_t item_size) {
    constexpr uint32_t first_capacity = 8;
    if (count && (count < first_capacity || count & (count - 1))) return items;
    void *longer = allocate(file, (count ? (uint64_t)count * 2 : first_capacity) * item_size);
    if (count) memcpy(longer, items, count * item_size);
    return longer;
}

// ---- the container

static uint32_t read_uint32(const uint8_t *at) {
    return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

// Finds a .glb's JSON and its packed buffer, its chunks: each a size, a type and that many bytes.
static bool open_packed(gltf_file *file, cog_bytes bytes) {
    constexpr uint32_t json_type = 0x4e4f534a, buffer_type = 0x004e4942; // "JSON" and "BIN"
    constexpr size_t header_size = 12, chunk_header_size = 8;
    const uint8_t *start = bytes.ptr;
    if (bytes.size < header_size) return fail(file, "the .glb is cut short in its header");
    if (read_uint32(start + 4) != 2)
        return fail(file, "the .glb is of glTF version %" PRIu32 ", and cog reads 2", read_uint32(start + 4));
    const uint32_t size = read_uint32(start + 8);
    if (size > bytes.size)
        return fail(file, "the .glb is cut short: it has %zu bytes of its %" PRIu32, bytes.size, size);
    for (size_t at = header_size; at < size && size - at >= chunk_header_size;) {
        const uint32_t chunk_size = read_uint32(start + at);
        if (chunk_size > size - at - chunk_header_size)
            return fail(file, "the .glb's chunk at byte %zu goes past its end", at);
        const uint32_t type = read_uint32(start + at + 4);
        const cog_bytes chunk = {start + at + chunk_header_size, chunk_size};
        if (type == json_type && !file->json.ptr) file->json = chunk;
        else if (type == buffer_type && !file->packed.ptr) file->packed = chunk;
        at += chunk_header_size + chunk_size;
    }
    return file->json.ptr || fail(file, "the .glb has no JSON");
}

// ---- the walk

// Whether the file is of glTF 2, by its asset, which most often comes first: read before the rest, since another
// version's fields are of other kinds.
static bool check_version(gltf_file *file) {
    cog_json in = cog_json_open(file->json);
    cog_json_string name, version = {};
    cog_json_begin_object(&in);
    while (!version.ptr && cog_json_take_field(&in, &name)) {
        if (!cog_json_is_equal(name, "asset")) {
            cog_json_skip(&in);
            continue;
        }
        cog_json_begin_object(&in);
        while (cog_json_take_field(&in, &name)) {
            if (cog_json_is_equal(name, "version")) version = cog_json_read_string(&in);
            else cog_json_skip(&in);
        }
    }
    if (in.problem[0]) return fail(file, "%s", in.problem);
    if (!version.ptr) return fail(file, "asset has no version, so it is no glTF that cog reads");
    if (version.size < 2 || memcmp(version.ptr, "2.", 2) != 0)
        return fail(file, "asset.version is %.*s, and cog reads 2.0", version.size < 16 ? (int)version.size : 16,
                    version.ptr);
    return true;
}

// The index due, of an item in another of the file's arrays, not looked at yet.
static uint32_t read_index(cog_json *in) {
    const uint64_t index = cog_json_read_uint64(in);
    if (index >= GLTF_NONE) cog_json_fail(in, "%" PRIu64 " is no index", index);
    return (uint32_t)index;
}

static void read_buffer(gltf_file *file, cog_json *in) {
    gltf_buffer buffer = {};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "byteLength")) buffer.size = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "uri")) buffer.uri = cog_json_read_string(in);
        else cog_json_skip(in);
    }
    file->buffers = make_room(file, file->buffers, file->buffer_count, sizeof *file->buffers);
    file->buffers[file->buffer_count++] = buffer;
}

static void read_view(gltf_file *file, cog_json *in) {
    gltf_view view = {.buffer = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "buffer")) view.buffer = read_index(in);
        else if (cog_json_is_equal(name, "byteOffset")) view.offset = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteLength")) view.size = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteStride")) view.stride = cog_json_read_uint64(in);
        else cog_json_skip(in);
    }
    file->views = make_room(file, file->views, file->view_count, sizeof *file->views);
    file->views[file->view_count++] = view;
}

// The components of one element of the type due, such as "VEC3".
static uint32_t read_component_count(cog_json *in) {
    static const struct {
        const char *type;
        uint32_t component_count;
    } types[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT2", 4}, {"MAT3", 9}, {"MAT4", 16}};
    const cog_json_string type = cog_json_read_string(in);
    for (size_t i = 0; i < sizeof types / sizeof *types; i++)
        if (cog_json_is_equal(type, types[i].type)) return types[i].component_count;
    cog_json_fail(in, "no accessor is of type \"%.*s\"", type.size < 16 ? (int)type.size : 16, type.ptr);
    return 0;
}

// The bytes of one component, 0 for a number that is none of glTF's.
static uint32_t get_component_size(gltf_component component) {
    switch (component) {
    case GLTF_INT8:
    case GLTF_UINT8: return 1;
    case GLTF_INT16:
    case GLTF_UINT16: return 2;
    case GLTF_UINT32:
    case GLTF_FLOAT: return 4;
    }
    return 0;
}

static void read_accessor(gltf_file *file, cog_json *in) {
    gltf_accessor accessor = {.view = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "bufferView")) accessor.view = read_index(in);
        else if (cog_json_is_equal(name, "byteOffset")) accessor.offset = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "count")) accessor.count = read_index(in);
        else if (cog_json_is_equal(name, "componentType")) accessor.component = (gltf_component)read_index(in);
        else if (cog_json_is_equal(name, "type")) accessor.component_count = read_component_count(in);
        else cog_json_skip(in);
    }
    file->accessors = make_room(file, file->accessors, file->accessor_count, sizeof *file->accessors);
    file->accessors[file->accessor_count++] = accessor;
}

static void read_attributes(cog_json *in, gltf_primitive *primitive) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "POSITION")) primitive->positions = read_index(in);
        else cog_json_skip(in);
    }
}

static void read_primitive(gltf_file *file, cog_json *in) {
    gltf_primitive primitive = {.positions = GLTF_NONE, .indices = GLTF_NONE, .material = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "attributes")) read_attributes(in, &primitive);
        else if (cog_json_is_equal(name, "indices")) primitive.indices = read_index(in);
        else if (cog_json_is_equal(name, "material")) primitive.material = read_index(in);
        else cog_json_skip(in);
    }
    file->primitives = make_room(file, file->primitives, file->primitive_count, sizeof *file->primitives);
    file->primitives[file->primitive_count++] = primitive;
}

static void read_mesh(gltf_file *file, cog_json *in) {
    gltf_mesh mesh = {.first_primitive = file->primitive_count};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (!cog_json_is_equal(name, "primitives")) {
            cog_json_skip(in);
            continue;
        }
        cog_json_begin_array(in);
        while (cog_json_take_item(in)) read_primitive(file, in);
    }
    mesh.primitive_count = file->primitive_count - mesh.first_primitive;
    file->meshes = make_room(file, file->meshes, file->mesh_count, sizeof *file->meshes);
    file->meshes[file->mesh_count++] = mesh;
}

static void read_image(gltf_file *file, cog_json *in) {
    gltf_image image = {.view = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "uri")) image.uri = cog_json_read_string(in);
        else if (cog_json_is_equal(name, "bufferView")) image.view = read_index(in);
        else cog_json_skip(in);
    }
    file->images = make_room(file, file->images, file->image_count, sizeof *file->images);
    file->images[file->image_count++] = image;
}

// The wrap due, repeating for a number that is none of glTF's.
static gltf_wrap read_wrap(cog_json *in) {
    const uint32_t wrap = read_index(in);
    return wrap == GLTF_CLAMP || wrap == GLTF_MIRROR ? (gltf_wrap)wrap : GLTF_REPEAT;
}

static void read_sampler(gltf_file *file, cog_json *in) {
    constexpr uint32_t nearest = 9728;
    gltf_sampler sampler = {.wrap_u = GLTF_REPEAT, .wrap_v = GLTF_REPEAT};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "wrapS")) sampler.wrap_u = read_wrap(in);
        else if (cog_json_is_equal(name, "wrapT")) sampler.wrap_v = read_wrap(in);
        else if (cog_json_is_equal(name, "magFilter")) sampler.is_nearest = read_index(in) == nearest;
        else cog_json_skip(in);
    }
    file->samplers = make_room(file, file->samplers, file->sampler_count, sizeof *file->samplers);
    file->samplers[file->sampler_count++] = sampler;
}

// Reads the one index of that name in the object due, which stays where the object lacks it.
static void read_index_field(cog_json *in, const char *field, uint32_t *index) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, field)) *index = read_index(in);
        else cog_json_skip(in);
    }
}

static void read_texture(gltf_file *file, cog_json *in) {
    gltf_texture texture = {.image = GLTF_NONE, .sampler = GLTF_NONE};
    uint32_t webp_image = GLTF_NONE; // the one to use, source being what it falls back to
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "source")) texture.image = read_index(in);
        else if (cog_json_is_equal(name, "sampler")) texture.sampler = read_index(in);
        else if (cog_json_is_equal(name, "extensions")) {
            cog_json_begin_object(in);
            while (cog_json_take_field(in, &name)) {
                if (cog_json_is_equal(name, "EXT_texture_webp")) read_index_field(in, "source", &webp_image);
                else cog_json_skip(in);
            }
        } else cog_json_skip(in);
    }
    if (webp_image != GLTF_NONE) texture.image = webp_image;
    file->textures = make_room(file, file->textures, file->texture_count, sizeof *file->textures);
    file->textures[file->texture_count++] = texture;
}

gltf_material gltf_make_default_material(void) {
    return (gltf_material){
        .base_color = {1, 1, 1, 1},
        .metallic = 1,
        .roughness = 1,
        .normal_scale = 1,
        .occlusion_strength = 1,
        .alpha_cutoff = 0.5f,
        .textures = {GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE},
    };
}

// Reads the array of numbers due over the first of values, count long: one it lacks stays, and one more is passed over.
static void read_floats(cog_json *in, float *values, uint32_t count) {
    uint32_t i = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        if (i < count) values[i++] = cog_json_read_float(in);
        else cog_json_skip(in);
    }
}

// Reads the one number of that name in the object due, which stays where the object lacks it.
static void read_float_field(cog_json *in, const char *field, float *value) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, field)) *value = cog_json_read_float(in);
        else cog_json_skip(in);
    }
}

// Reads the texture of a slot, and its own number, of the name field, where it has one.
static void read_slot(cog_json *in, uint32_t *texture, const char *field, float *value) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "index")) *texture = read_index(in);
        else if (field && cog_json_is_equal(name, field)) *value = cog_json_read_float(in);
        else cog_json_skip(in);
    }
}

static void read_metallic_roughness(cog_json *in, gltf_material *material) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "baseColorFactor")) read_floats(in, material->base_color, 4);
        else if (cog_json_is_equal(name, "metallicFactor")) material->metallic = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "roughnessFactor")) material->roughness = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "baseColorTexture"))
            read_slot(in, &material->textures[GLTF_BASE_COLOR], nullptr, nullptr);
        else if (cog_json_is_equal(name, "metallicRoughnessTexture"))
            read_slot(in, &material->textures[GLTF_METALLIC_ROUGHNESS], nullptr, nullptr);
        else cog_json_skip(in);
    }
}

static void read_material_extensions(cog_json *in, gltf_material *material, float *emissive_strength) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "KHR_materials_emissive_strength")) {
            read_float_field(in, "emissiveStrength", emissive_strength);
            continue;
        }
        if (cog_json_is_equal(name, "KHR_materials_unlit")) material->is_unlit = true;
        cog_json_skip(in);
    }
}

static gltf_alpha_mode read_alpha_mode(cog_json *in) {
    const cog_json_string mode = cog_json_read_string(in);
    return cog_json_is_equal(mode, "MASK") ? GLTF_MASK : cog_json_is_equal(mode, "BLEND") ? GLTF_BLEND : GLTF_OPAQUE;
}

static void leave_out_unused_textures(gltf_material *material) {
    if (material->normal_scale == 0) material->textures[GLTF_NORMAL] = GLTF_NONE;
    if (material->occlusion_strength == 0) material->textures[GLTF_OCCLUSION] = GLTF_NONE;
    for (uint32_t slot = 0; material->is_unlit && slot < GLTF_SLOT_COUNT; slot++)
        if (slot != GLTF_BASE_COLOR) material->textures[slot] = GLTF_NONE;
}

static void read_material(gltf_file *file, cog_json *in) {
    gltf_material material = gltf_make_default_material();
    float emissive_strength = 1;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "pbrMetallicRoughness")) read_metallic_roughness(in, &material);
        else if (cog_json_is_equal(name, "emissiveFactor")) read_floats(in, material.emissive, 3);
        else if (cog_json_is_equal(name, "emissiveTexture"))
            read_slot(in, &material.textures[GLTF_EMISSIVE], nullptr, nullptr);
        else if (cog_json_is_equal(name, "normalTexture"))
            read_slot(in, &material.textures[GLTF_NORMAL], "scale", &material.normal_scale);
        else if (cog_json_is_equal(name, "occlusionTexture"))
            read_slot(in, &material.textures[GLTF_OCCLUSION], "strength", &material.occlusion_strength);
        else if (cog_json_is_equal(name, "alphaMode")) material.alpha_mode = read_alpha_mode(in);
        else if (cog_json_is_equal(name, "alphaCutoff")) material.alpha_cutoff = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "doubleSided")) material.is_double_sided = cog_json_read_bool(in);
        else if (cog_json_is_equal(name, "extensions")) read_material_extensions(in, &material, &emissive_strength);
        else cog_json_skip(in);
    }
    for (uint32_t i = 0; i < 3; i++) material.emissive[i] *= emissive_strength;
    leave_out_unused_textures(&material);
    file->materials = make_room(file, file->materials, file->material_count, sizeof *file->materials);
    file->materials[file->material_count++] = material;
}

static void read_required_extension(gltf_file *file, cog_json *in) {
    const cog_json_string name = cog_json_read_string(in);
    file->required_extensions = make_room(file, file->required_extensions, file->required_extension_count,
                                          sizeof *file->required_extensions);
    file->required_extensions[file->required_extension_count++] = name;
}

static void read_node(gltf_file *file, cog_json *in) {
    gltf_node node = {.mesh = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "mesh")) node.mesh = read_index(in);
        else cog_json_skip(in);
    }
    file->nodes = make_room(file, file->nodes, file->node_count, sizeof *file->nodes);
    file->nodes[file->node_count++] = node;
}

// The file's arrays that are read, and what reads an item of each.
static const struct {
    const char *name;
    void (*read)(gltf_file *file, cog_json *in);
} arrays[] = {
    {"buffers", read_buffer},
    {"bufferViews", read_view},
    {"accessors", read_accessor},
    {"meshes", read_mesh},
    {"images", read_image},
    {"samplers", read_sampler},
    {"textures", read_texture},
    {"materials", read_material},
    {"nodes", read_node},
    {"extensionsRequired", read_required_extension},
};

static bool read_json(gltf_file *file) {
    constexpr size_t array_count = sizeof arrays / sizeof *arrays;
    cog_json in = cog_json_open(file->json);
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        size_t i = 0;
        while (i < array_count && !cog_json_is_equal(name, arrays[i].name)) i++;
        if (i == array_count) {
            cog_json_skip(&in);
            continue;
        }
        cog_json_begin_array(&in);
        while (cog_json_take_item(&in)) arrays[i].read(file, &in);
    }
    return cog_json_close(&in) || fail(file, "%s", in.problem);
}

// ---- the checks

static bool check_views(gltf_file *file) {
    for (uint32_t i = 0; i < file->view_count; i++) {
        const gltf_view *view = &file->views[i];
        if (view->buffer >= file->buffer_count) return fail(file, "bufferViews[%" PRIu32 "] names no buffer", i);
        const uint64_t size = file->buffers[view->buffer].size;
        if (view->offset > size || view->size > size - view->offset)
            return fail(file, "bufferViews[%" PRIu32 "] goes past the end of buffers[%" PRIu32 "]", i, view->buffer);
    }
    return true;
}

static uint32_t get_element_size(const gltf_accessor *accessor) {
    return get_component_size(accessor->component) * accessor->component_count;
}

static bool check_accessors(gltf_file *file) {
    for (uint32_t i = 0; i < file->accessor_count; i++) {
        const gltf_accessor *accessor = &file->accessors[i];
        const uint64_t element_size = get_element_size(accessor);
        if (!element_size)
            return fail(file, "accessors[%" PRIu32 "] has no type, or no componentType of glTF's", i);
        if (accessor->view == GLTF_NONE) continue;
        if (accessor->view >= file->view_count) return fail(file, "accessors[%" PRIu32 "] names no bufferView", i);
        const gltf_view *view = &file->views[accessor->view];
        if (view->stride && view->stride < element_size)
            return fail(file, "accessors[%" PRIu32 "]: its elements are larger than the byteStride of bufferViews[%"
                              PRIu32 "]", i, accessor->view);
        const uint64_t stride = view->stride ? view->stride : element_size;
        // The last element needs its own bytes alone, and not the stride's.
        const uint64_t room = accessor->offset > view->size ? 0 : view->size - accessor->offset;
        if (accessor->count && (room < element_size || accessor->count - 1 > (room - element_size) / stride))
            return fail(file, "accessors[%" PRIu32 "] goes past the end of bufferViews[%" PRIu32 "]", i,
                        accessor->view);
    }
    return true;
}

static bool check_primitive(gltf_file *file, uint32_t mesh, uint32_t index, const gltf_primitive *primitive) {
    char place[64];
    snprintf(place, sizeof place, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]", mesh, index);
    if (primitive->positions >= file->accessor_count) return fail(file, "%s has no POSITION", place);
    const gltf_accessor *positions = &file->accessors[primitive->positions];
    if (positions->component != GLTF_FLOAT || positions->component_count != 3)
        return fail(file, "%s: its POSITION is not of 3 floats", place);
    if (positions->view == GLTF_NONE || !positions->count) return fail(file, "%s: its POSITION has no data", place);
    if (primitive->material != GLTF_NONE && primitive->material >= file->material_count)
        return fail(file, "%s names no material", place);
    if (primitive->indices == GLTF_NONE) return true;
    if (primitive->indices >= file->accessor_count) return fail(file, "%s: its indices name no accessor", place);
    const gltf_accessor *indices = &file->accessors[primitive->indices];
    if (indices->component_count != 1 || (indices->component != GLTF_UINT8 && indices->component != GLTF_UINT16 &&
                                          indices->component != GLTF_UINT32))
        return fail(file, "%s: its indices are not whole numbers from 0", place);
    if (indices->view == GLTF_NONE) return fail(file, "%s: its indices have no data", place);
    return true;
}

static bool check_meshes(gltf_file *file) {
    for (uint32_t i = 0; i < file->mesh_count; i++)
        for (uint32_t at = 0; at < file->meshes[i].primitive_count; at++)
            if (!check_primitive(file, i, at, &file->primitives[file->meshes[i].first_primitive + at])) return false;
    return true;
}

static bool check_textures(gltf_file *file) {
    for (uint32_t i = 0; i < file->image_count; i++)
        if (file->images[i].view != GLTF_NONE && file->images[i].view >= file->view_count)
            return fail(file, "images[%" PRIu32 "] names no bufferView", i);
    for (uint32_t i = 0; i < file->texture_count; i++) {
        const gltf_texture *texture = &file->textures[i];
        if (texture->image != GLTF_NONE && texture->image >= file->image_count)
            return fail(file, "textures[%" PRIu32 "] names no image", i);
        if (texture->sampler != GLTF_NONE && texture->sampler >= file->sampler_count)
            return fail(file, "textures[%" PRIu32 "] names no sampler", i);
    }
    return true;
}

// Checks each material's textures, and notes on each one's image what it is used for.
static bool check_materials(gltf_file *file) {
    static const char *const names[GLTF_SLOT_COUNT] = {"baseColorTexture", "metallicRoughnessTexture", "normalTexture",
                                                       "emissiveTexture", "occlusionTexture"};
    for (uint32_t i = 0; i < file->material_count; i++) {
        for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
            const uint32_t texture = file->materials[i].textures[slot];
            if (texture == GLTF_NONE) continue;
            if (texture >= file->texture_count)
                return fail(file, "materials[%" PRIu32 "]: its %s names no texture", i, names[slot]);
            const uint32_t image = file->textures[texture].image;
            if (image != GLTF_NONE) file->images[image].slots |= 1u << slot;
        }
    }
    return true;
}

static bool check_required_extensions(gltf_file *file) {
    for (uint32_t i = 0; i < file->required_extension_count; i++)
        if (cog_json_is_equal(file->required_extensions[i], "KHR_texture_basisu"))
            return fail(file, "it requires KHR_texture_basisu, which cog does not read: export its images as PNG, JPEG "
                              "or WebP");
    return true;
}

static bool check_nodes(gltf_file *file) {
    for (uint32_t i = 0; i < file->node_count; i++)
        if (file->nodes[i].mesh != GLTF_NONE && file->nodes[i].mesh >= file->mesh_count)
            return fail(file, "nodes[%" PRIu32 "] names no mesh", i);
    return true;
}

bool gltf_open(gltf_file *file, cog_bytes bytes, gltf_memory memory) {
    *file = (gltf_file){.memory = memory};
    if (bytes.size < 4 || memcmp(bytes.ptr, "glTF", 4) != 0) file->json = bytes;
    else if (!open_packed(file, bytes)) return false;
    return check_version(file) && read_json(file) && check_required_extensions(file) && check_views(file) &&
           check_accessors(file) && check_meshes(file) && check_textures(file) && check_materials(file) &&
           check_nodes(file);
}

// ---- the data

bool gltf_set_buffer(gltf_file *file, uint32_t index, cog_bytes bytes) {
    gltf_buffer *buffer = &file->buffers[index];
    if (bytes.size < buffer->size)
        return fail(file, "buffers[%" PRIu32 "] has %zu bytes of its %" PRIu64, index, bytes.size, buffer->size);
    buffer->bytes = bytes.ptr;
    return true;
}

gltf_element_array gltf_get_elements(const gltf_file *file, uint32_t index) {
    const gltf_accessor *accessor = &file->accessors[index];
    const gltf_view *view = &file->views[accessor->view];
    return (gltf_element_array){
        .at = file->buffers[view->buffer].bytes + (size_t)(view->offset + accessor->offset),
        .stride = view->stride ? (size_t)view->stride : get_element_size(accessor),
        .count = accessor->count,
    };
}

// ---- uris

// A copy of a string of the JSON's, its escapes read, terminated: NULL for one that no such text holds.
static char *copy_text(const gltf_file *file, cog_json_string string) {
    cog_json in = cog_json_open(file->json); // where the string lies, since a bad escape counts the lines up to it
    char *text = allocate(file, (uint64_t)string.size + 1);
    cog_json_copy_string(&in, string, text, string.size + 1);
    return in.problem[0] ? nullptr : text;
}

bool gltf_is_data_uri(cog_json_string uri) {
    return uri.size >= 5 && memcmp(uri.ptr, "data:", 5) == 0;
}

bool gltf_is_image_inside(const gltf_image *image) {
    return image->view != GLTF_NONE || (image->uri.ptr && gltf_is_data_uri(image->uri));
}

// The 6 bits a character of base64 stands for, or -1.
static int get_base64_bits(char character) {
    if (character >= 'A' && character <= 'Z') return character - 'A';
    if (character >= 'a' && character <= 'z') return character - 'a' + 26;
    if (character >= '0' && character <= '9') return character - '0' + 52;
    return character == '+' ? 62 : character == '/' ? 63 : -1;
}

cog_bytes gltf_decode_data_uri(const gltf_file *file, cog_json_string uri) {
    static const char marker[] = ";base64,";
    char *text = copy_text(file, uri);
    const char *at = text ? strstr(text, marker) : nullptr;
    if (!at) return (cog_bytes){};
    // Over the text itself, since what is written is always behind what is read.
    uint8_t *data = (uint8_t *)text;
    size_t size = 0;
    uint32_t bits = 0, bit_count = 0;
    for (at += sizeof marker - 1; *at && *at != '='; at++) {
        const int value = get_base64_bits(*at);
        if (value < 0) return (cog_bytes){};
        bits = bits << 6 | (uint32_t)value;
        bit_count += 6;
        if (bit_count < 8) continue;
        bit_count -= 8;
        data[size++] = (uint8_t)(bits >> bit_count);
    }
    // One character alone after the last whole four holds no byte.
    if (bit_count == 6 || at[strspn(at, "=")]) return (cog_bytes){};
    return (cog_bytes){data, size};
}

static int get_hex_digit(char character) {
    if (character >= '0' && character <= '9') return character - '0';
    character |= 0x20;
    return character >= 'a' && character <= 'f' ? character - 'a' + 10 : -1;
}

// Decodes %20 and its like in place; false for a % with no two hex digits after it, or a %00.
static bool decode_percents(char *text) {
    char *out = text;
    for (const char *at = text; *at; at++) {
        if (*at != '%') {
            *out++ = *at;
            continue;
        }
        const int high = get_hex_digit(at[1]), low = high < 0 ? -1 : get_hex_digit(at[2]);
        if (low < 0 || !(high | low)) return false;
        *out++ = (char)(high << 4 | low);
        at += 2;
    }
    *out = '\0';
    return true;
}

// Adds the parts of path between its slashes to folded, size long so far, . and .. folded, and gives its new size, or
// SIZE_MAX where a .. leaves the root.
static size_t fold_path(char *folded, size_t size, const char *path, size_t path_size) {
    for (size_t at = 0, end; at < path_size; at = end + 1) {
        const char *slash = memchr(path + at, '/', path_size - at);
        end = slash ? (size_t)(slash - path) : path_size;
        const size_t length = end - at;
        if (!length || (length == 1 && path[at] == '.')) continue;
        if (length == 2 && memcmp(path + at, "..", 2) == 0) {
            if (!size) return SIZE_MAX;
            while (size && folded[size - 1] != '/') size--;
            size -= size > 0; // the slash before it
            continue;
        }
        if (size) folded[size++] = '/';
        memcpy(folded + size, path + at, length);
        size += length;
    }
    return size;
}

const char *gltf_make_path(const gltf_file *file, const char *id, cog_json_string uri, const char **problem) {
    char *name = copy_text(file, uri);
    if (!name || !decode_percents(name)) {
        *problem = "is no path";
        return nullptr;
    }
    if (name[0] == '/' || name[strcspn(name, ":/")] == ':') {
        *problem = "is an address or an absolute path, and not a file beside the model";
        return nullptr;
    }
    const char *slash = strrchr(id, '/');
    char *path = allocate(file, (uint64_t)strlen(id) + strlen(name) + 2);
    size_t size = fold_path(path, 0, id, slash ? (size_t)(slash - id) : 0);
    if (size != SIZE_MAX) size = fold_path(path, size, name, strlen(name));
    if (size == SIZE_MAX || !size) {
        *problem = size ? "leaves the game's root" : "is no path";
        return nullptr;
    }
    path[size] = '\0';
    return path;
}
