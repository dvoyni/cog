// A glTF file's structure read and checked (gltf.h; architecture.md, Models, What of a file is read), over the JSON
// reader, cog's math and libc alone, so that cogtool is built with it too.
//
// The JSON is walked once, each array of the file's into one of the structure's, in whatever order they come: what one
// names in another is checked once all are read. A field that cog does not read is passed over. What is wrong while
// walking is told by its line, as any JSON's, and what is found after by its place, "accessors[2]".
//
// Every number is read in 64 bits and compared before it is added to or multiplied, so that none wraps around, size_t
// having 32 bits on the web.

#include "gltf/gltf.h"
#include "core/matrix_split.h"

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
    return gltf_read_index(at, GLTF_UINT32);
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

// Reads the name due, one of count names, and gives its place among them, 0 for none, which stops the reading.
static uint32_t read_name(cog_json *in, const char *const *names, uint32_t count) {
    const cog_json_string name = cog_json_read_string(in);
    for (uint32_t i = 0; i < count; i++)
        if (names[i] && cog_json_is_equal(name, names[i])) return i;
    cog_json_fail(in, "meshopt packs nothing as \"%.*s\"", name.size < 16 ? (int)name.size : 16, name.ptr);
    return 0;
}

// Reads what meshopt's extension says of a view: where its packed bytes lie, and how they are packed.
static void read_packing(cog_json *in, gltf_view *view) {
    static const char *const packings[] = {nullptr, "ATTRIBUTES", "TRIANGLES", "INDICES"}; // by gltf_packing
    static const char *const filters[] = {"NONE", "OCTAHEDRAL", "QUATERNION", "EXPONENTIAL", "COLOR"}; // by gltf_filter
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "buffer")) view->buffer = read_index(in);
        else if (cog_json_is_equal(name, "byteOffset")) view->offset = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteLength")) view->packed_size = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteStride")) view->element_size = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "count")) view->element_count = read_index(in);
        else if (cog_json_is_equal(name, "mode"))
            view->packing = (gltf_packing)read_name(in, packings, sizeof packings / sizeof *packings);
        else if (cog_json_is_equal(name, "filter"))
            view->filter = (gltf_filter)read_name(in, filters, sizeof filters / sizeof *filters);
        else cog_json_skip(in);
    }
    if (view->packing == GLTF_NOT_PACKED) cog_json_fail(in, "a view packed by meshopt has no mode");
}

static void read_view(gltf_file *file, cog_json *in) {
    gltf_view view = {.buffer = GLTF_NONE}, packed = {.buffer = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "buffer")) view.buffer = read_index(in);
        else if (cog_json_is_equal(name, "byteOffset")) view.offset = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteLength")) view.size = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "byteStride")) view.stride = cog_json_read_uint64(in);
        else if (cog_json_is_equal(name, "extensions")) {
            cog_json_begin_object(in);
            while (cog_json_take_field(in, &name)) {
                if (cog_json_is_equal(name, "EXT_meshopt_compression") ||
                    cog_json_is_equal(name, "KHR_meshopt_compression"))
                    read_packing(in, &packed);
                else cog_json_skip(in);
            }
        } else cog_json_skip(in);
    }
    if (packed.packing != GLTF_NOT_PACKED) { // its own buffer is for a reader without the extension
        packed.size = view.size;
        packed.stride = view.stride;
        view = packed;
    }
    file->views = make_room(file, file->views, file->view_count, sizeof *file->views);
    file->views[file->view_count++] = view;
}

// Reads the type due, such as "VEC3".
static void read_type(cog_json *in, gltf_accessor *accessor) {
    static const struct {
        const char *type;
        uint32_t component_count;
        bool is_matrix;
    } types[] = {{"SCALAR", 1},     {"VEC2", 2},       {"VEC3", 3},       {"VEC4", 4},
                 {"MAT2", 4, true}, {"MAT3", 9, true}, {"MAT4", 16, true}};
    const cog_json_string type = cog_json_read_string(in);
    for (size_t i = 0; i < sizeof types / sizeof *types; i++) {
        if (!cog_json_is_equal(type, types[i].type)) continue;
        accessor->component_count = types[i].component_count;
        accessor->is_matrix = types[i].is_matrix;
        return;
    }
    cog_json_fail(in, "no accessor is of type \"%.*s\"", type.size < 16 ? (int)type.size : 16, type.ptr);
}

// 0 for a number that is none of glTF's.
uint32_t gltf_get_component_size(gltf_component component) {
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

// Reads where a sparse accessor's indices or values lie, component NULL for the values, which have the accessor's.
static void read_sparse_part(cog_json *in, uint32_t *view, uint64_t *offset, gltf_component *component) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "bufferView")) *view = read_index(in);
        else if (cog_json_is_equal(name, "byteOffset")) *offset = cog_json_read_uint64(in);
        else if (component && cog_json_is_equal(name, "componentType")) *component = (gltf_component)read_index(in);
        else cog_json_skip(in);
    }
}

static gltf_sparse read_sparse(cog_json *in) {
    gltf_sparse sparse = {.index_view = GLTF_NONE, .value_view = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "count")) sparse.count = read_index(in);
        else if (cog_json_is_equal(name, "indices"))
            read_sparse_part(in, &sparse.index_view, &sparse.index_offset, &sparse.index_component);
        else if (cog_json_is_equal(name, "values"))
            read_sparse_part(in, &sparse.value_view, &sparse.value_offset, nullptr);
        else cog_json_skip(in);
    }
    return sparse;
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
        else if (cog_json_is_equal(name, "type")) read_type(in, &accessor);
        else if (cog_json_is_equal(name, "normalized")) accessor.is_normalized = cog_json_read_bool(in);
        else if (cog_json_is_equal(name, "sparse")) accessor.sparse = read_sparse(in);
        else cog_json_skip(in);
    }
    file->accessors = make_room(file, file->accessors, file->accessor_count, sizeof *file->accessors);
    file->accessors[file->accessor_count++] = accessor;
}

static void read_attributes(gltf_file *file, cog_json *in, gltf_primitive *primitive) {
    primitive->first_attribute = file->attribute_count;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        char *text = allocate(file, (uint64_t)name.size + 1);
        cog_json_copy_string(in, name, text, name.size + 1);
        const gltf_attribute attribute = {text, read_index(in)};
        if (strcmp(text, "POSITION") == 0) primitive->positions = attribute.accessor;
        file->attributes = make_room(file, file->attributes, file->attribute_count, sizeof *file->attributes);
        file->attributes[file->attribute_count++] = attribute;
    }
    primitive->attribute_count = file->attribute_count - primitive->first_attribute;
}

// Reads the morph target due. Its tangents are passed over, and what else it moves is told of.
static void read_target(gltf_file *file, cog_json *in) {
    gltf_target target = {GLTF_NONE, GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "POSITION")) target.positions = read_index(in);
        else if (cog_json_is_equal(name, "NORMAL")) target.normals = read_index(in);
        else {
            if (!file->unread_target_attribute.ptr && !cog_json_is_equal(name, "TANGENT"))
                file->unread_target_attribute = name;
            cog_json_skip(in);
        }
    }
    file->targets = make_room(file, file->targets, file->target_count, sizeof *file->targets);
    file->targets[file->target_count++] = target;
}

// Reads the names of the targets in the extras due, which may be anything, as may what they hold.
static gltf_run read_target_names(gltf_file *file, cog_json *in) {
    gltf_run names = {};
    if (cog_json_get_type(in) != COG_JSON_OBJECT) {
        cog_json_skip(in);
        return names;
    }
    cog_json_string field;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &field)) {
        if (!cog_json_is_equal(field, "targetNames") || cog_json_get_type(in) != COG_JSON_ARRAY) {
            cog_json_skip(in);
            continue;
        }
        names.first = file->target_name_count;
        cog_json_begin_array(in);
        while (cog_json_take_item(in)) {
            cog_json_string name = {};
            if (cog_json_get_type(in) == COG_JSON_STRING) name = cog_json_read_string(in);
            else cog_json_skip(in);
            file->target_names =
                make_room(file, file->target_names, file->target_name_count, sizeof *file->target_names);
            file->target_names[file->target_name_count++] = name;
        }
        names.count = file->target_name_count - names.first;
    }
    return names;
}

// Reads the targets' weights due, a mesh's or a node's.
static gltf_run read_weights(gltf_file *file, cog_json *in) {
    gltf_run weights = {.first = file->weight_count};
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        file->weights = make_room(file, file->weights, file->weight_count, sizeof *file->weights);
        file->weights[file->weight_count++] = cog_json_read_float(in);
    }
    weights.count = file->weight_count - weights.first;
    return weights;
}

// Reads the primitive due, and gives the targets' names in its extras.
static gltf_run read_primitive(gltf_file *file, cog_json *in) {
    gltf_primitive primitive = {
        .positions = GLTF_NONE, .indices = GLTF_NONE, .material = GLTF_NONE, .joints = GLTF_NONE,
        .weights = GLTF_NONE, .mode = GLTF_TRIANGLES};
    gltf_run target_names = {};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "attributes")) read_attributes(file, in, &primitive);
        else if (cog_json_is_equal(name, "indices")) primitive.indices = read_index(in);
        else if (cog_json_is_equal(name, "material")) primitive.material = read_index(in);
        else if (cog_json_is_equal(name, "mode")) primitive.mode = (gltf_mode)read_index(in);
        else if (cog_json_is_equal(name, "extras")) target_names = read_target_names(file, in);
        else if (cog_json_is_equal(name, "targets")) {
            primitive.targets.first = file->target_count;
            cog_json_begin_array(in);
            while (cog_json_take_item(in)) read_target(file, in);
            primitive.targets.count = file->target_count - primitive.targets.first;
        } else cog_json_skip(in);
    }
    file->primitives = make_room(file, file->primitives, file->primitive_count, sizeof *file->primitives);
    file->primitives[file->primitive_count++] = primitive;
    return target_names;
}

static void read_mesh(gltf_file *file, cog_json *in) {
    gltf_mesh mesh = {.first_primitive = file->primitive_count};
    gltf_run first_names = {}; // its first primitive's
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "weights")) mesh.weights = read_weights(file, in);
        else if (cog_json_is_equal(name, "extras")) mesh.target_names = read_target_names(file, in);
        else if (cog_json_is_equal(name, "primitives")) {
            cog_json_begin_array(in);
            while (cog_json_take_item(in)) {
                const gltf_run names = read_primitive(file, in);
                if (file->primitive_count - mesh.first_primitive == 1) first_names = names;
            }
        } else cog_json_skip(in);
    }
    mesh.primitive_count = file->primitive_count - mesh.first_primitive;
    if (!mesh.target_names.count) mesh.target_names = first_names;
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

static const gltf_coordinates unmoved = {.scale = {1, 1}};

gltf_material gltf_make_default_material(void) {
    return (gltf_material){
        .base_color = {1, 1, 1, 1},
        .metallic = 1,
        .roughness = 1,
        .normal_scale = 1,
        .occlusion_strength = 1,
        .alpha_cutoff = 0.5f,
        .textures = {GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE},
        .coordinates = unmoved,
        .all_textures = {GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE, GLTF_NONE},
    };
}

// Reads the array of numbers due over the first of values, count long: one it lacks stays, and one more is passed over.
// Returns how many it has.
static uint32_t read_floats(cog_json *in, float *values, uint32_t count) {
    uint32_t taken = 0;
    cog_json_begin_array(in);
    for (; cog_json_take_item(in); taken++) {
        if (taken < count) values[taken] = cog_json_read_float(in);
        else cog_json_skip(in);
    }
    return taken;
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

static void read_texture_transform(cog_json *in, gltf_coordinates *coordinates, uint32_t *uv_set) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "offset")) read_floats(in, coordinates->offset, 2);
        else if (cog_json_is_equal(name, "rotation")) coordinates->rotation = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "scale")) read_floats(in, coordinates->scale, 2);
        else if (cog_json_is_equal(name, "texCoord")) *uv_set = read_index(in);
        else cog_json_skip(in);
    }
}

// Reads the texture of a material's slot, its coordinates, and its own number, of the name field, where it has one.
static void read_slot(cog_json *in, gltf_material *material, gltf_slot slot, const char *field, float *value) {
    gltf_coordinates *coordinates = &material->all_coordinates[slot];
    uint32_t moved_uv_set = GLTF_NONE; // the one to use, texCoord being for a reader without the extension
    *coordinates = unmoved;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "index")) material->all_textures[slot] = read_index(in);
        else if (cog_json_is_equal(name, "texCoord")) coordinates->uv_set = read_index(in);
        else if (field && cog_json_is_equal(name, field)) *value = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "extensions")) {
            cog_json_begin_object(in);
            while (cog_json_take_field(in, &name)) {
                if (cog_json_is_equal(name, "KHR_texture_transform"))
                    read_texture_transform(in, coordinates, &moved_uv_set);
                else cog_json_skip(in);
            }
        } else cog_json_skip(in);
    }
    if (moved_uv_set != GLTF_NONE) coordinates->uv_set = moved_uv_set;
}

static void read_metallic_roughness(cog_json *in, gltf_material *material) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "baseColorFactor")) read_floats(in, material->base_color, 4);
        else if (cog_json_is_equal(name, "metallicFactor")) material->metallic = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "roughnessFactor")) material->roughness = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "baseColorTexture"))
            read_slot(in, material, GLTF_BASE_COLOR, nullptr, nullptr);
        else if (cog_json_is_equal(name, "metallicRoughnessTexture"))
            read_slot(in, material, GLTF_METALLIC_ROUGHNESS, nullptr, nullptr);
        else cog_json_skip(in);
    }
}

static void read_transmission(cog_json *in, gltf_material *material) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "transmissionFactor")) material->transmission = cog_json_read_float(in);
        else {
            if (cog_json_is_equal(name, "transmissionTexture")) material->has_transmission_texture = true;
            cog_json_skip(in);
        }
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
        if (cog_json_is_equal(name, "KHR_materials_transmission")) {
            read_transmission(in, material);
            continue;
        }
        if (cog_json_is_equal(name, "KHR_materials_unlit")) material->is_unlit = true;
        if (cog_json_is_equal(name, "KHR_materials_scatter")) material->is_scattering = true;
        cog_json_skip(in);
    }
}

static gltf_alpha_mode read_alpha_mode(cog_json *in) {
    const cog_json_string mode = cog_json_read_string(in);
    return cog_json_is_equal(mode, "MASK") ? GLTF_MASK : cog_json_is_equal(mode, "BLEND") ? GLTF_BLEND : GLTF_OPAQUE;
}

static bool has_same_values(const gltf_coordinates *a, const gltf_coordinates *b) {
    return a->uv_set == b->uv_set && a->offset[0] == b->offset[0] && a->offset[1] == b->offset[1] &&
           a->rotation == b->rotation && a->scale[0] == b->scale[0] && a->scale[1] == b->scale[1];
}

void gltf_choose_textures(gltf_material *material, uint32_t slots) {
    const gltf_coordinates *chosen = nullptr;
    material->misplaced_slots = 0;
    for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
        material->textures[slot] = GLTF_NONE;
        if (!(slots & 1u << slot) || material->all_textures[slot] == GLTF_NONE) continue;
        if (!chosen) chosen = &material->all_coordinates[slot];
        if (has_same_values(chosen, &material->all_coordinates[slot]))
            material->textures[slot] = material->all_textures[slot];
        else
            material->misplaced_slots |= 1u << slot;
    }
    material->coordinates = chosen ? *chosen : unmoved;
}

static void read_material(gltf_file *file, cog_json *in) {
    gltf_material material = gltf_make_default_material();
    float emissive_strength = 1;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "name")) material.name = cog_json_read_string(in);
        else if (cog_json_is_equal(name, "pbrMetallicRoughness")) read_metallic_roughness(in, &material);
        else if (cog_json_is_equal(name, "emissiveFactor")) read_floats(in, material.emissive, 3);
        else if (cog_json_is_equal(name, "emissiveTexture"))
            read_slot(in, &material, GLTF_EMISSIVE, nullptr, nullptr);
        else if (cog_json_is_equal(name, "normalTexture"))
            read_slot(in, &material, GLTF_NORMAL, "scale", &material.normal_scale);
        else if (cog_json_is_equal(name, "occlusionTexture"))
            read_slot(in, &material, GLTF_OCCLUSION, "strength", &material.occlusion_strength);
        else if (cog_json_is_equal(name, "alphaMode")) material.alpha_mode = read_alpha_mode(in);
        else if (cog_json_is_equal(name, "alphaCutoff")) material.alpha_cutoff = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "doubleSided")) material.is_double_sided = cog_json_read_bool(in);
        else if (cog_json_is_equal(name, "extensions")) read_material_extensions(in, &material, &emissive_strength);
        else cog_json_skip(in);
    }
    for (uint32_t i = 0; i < 3; i++) material.emissive[i] *= emissive_strength;
    // To a shader 0 means 1, so a texture of no strength is none.
    if (material.normal_scale == 0) material.all_textures[GLTF_NORMAL] = GLTF_NONE;
    if (material.occlusion_strength == 0) material.all_textures[GLTF_OCCLUSION] = GLTF_NONE;
    gltf_choose_textures(&material, material.is_unlit ? 1u << GLTF_BASE_COLOR : (1u << GLTF_SLOT_COUNT) - 1);
    file->materials = make_room(file, file->materials, file->material_count, sizeof *file->materials);
    file->materials[file->material_count++] = material;
}

// Adds the extension's name due to names. Each is named once, so many are no real file's, and would be looked up long.
static void read_extension(gltf_file *file, cog_json *in, cog_json_string **names, uint32_t *count) {
    constexpr uint32_t most_extensions = 256;
    if (*count == most_extensions) cog_json_fail(in, "more than %" PRIu32 " extensions", most_extensions);
    const cog_json_string name = cog_json_read_string(in);
    *names = make_room(file, *names, *count, sizeof **names);
    (*names)[(*count)++] = name;
}

static void read_used_extension(gltf_file *file, cog_json *in) {
    read_extension(file, in, &file->used_extensions, &file->used_extension_count);
}

static void read_required_extension(gltf_file *file, cog_json *in) {
    read_extension(file, in, &file->required_extensions, &file->required_extension_count);
}

static gltf_node_list read_node_list(gltf_file *file, cog_json *in) {
    gltf_node_list list = {.first = file->node_index_count};
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        file->node_indices = make_room(file, file->node_indices, file->node_index_count, sizeof *file->node_indices);
        file->node_indices[file->node_index_count++] = read_index(in);
    }
    list.count = file->node_index_count - list.first;
    return list;
}

static void read_skin(gltf_file *file, cog_json *in) {
    gltf_skin skin = {.inverse_binds = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "joints")) skin.joints = read_node_list(file, in);
        else if (cog_json_is_equal(name, "inverseBindMatrices")) skin.inverse_binds = read_index(in);
        else cog_json_skip(in);
    }
    file->skins = make_room(file, file->skins, file->skin_count, sizeof *file->skins);
    file->skins[file->skin_count++] = skin;
}

// Reads an array of exactly count numbers.
static void read_all_floats(cog_json *in, float *values, uint32_t count) {
    const uint32_t taken = read_floats(in, values, count);
    if (taken != count) cog_json_fail(in, "%" PRIu32 " numbers, where %" PRIu32 " are due", taken, count);
}

static bool read_visibility(cog_json *in) {
    bool is_visible = true;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "visible")) is_visible = cog_json_read_bool(in);
        else cog_json_skip(in);
    }
    return is_visible;
}

static gltf_light_type read_light_type(cog_json *in) {
    const cog_json_string type = cog_json_read_string(in);
    return cog_json_is_equal(type, "directional") ? GLTF_DIRECTIONAL
           : cog_json_is_equal(type, "point")     ? GLTF_POINT
           : cog_json_is_equal(type, "spot")      ? GLTF_SPOT
                                                  : GLTF_NO_LIGHT;
}

static void read_cone(cog_json *in, gltf_light *light) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "innerConeAngle")) light->inner_angle = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "outerConeAngle")) light->outer_angle = cog_json_read_float(in);
        else cog_json_skip(in);
    }
}

static void read_light(gltf_file *file, cog_json *in) {
    gltf_light light = {.color = {1, 1, 1}, .intensity = 1, .outer_angle = cog_deg_to_rad(45)};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "type")) light.type = read_light_type(in);
        else if (cog_json_is_equal(name, "color")) read_floats(in, light.color, 3);
        else if (cog_json_is_equal(name, "intensity")) light.intensity = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "range")) light.range = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "spot")) read_cone(in, &light);
        else cog_json_skip(in);
    }
    file->lights = make_room(file, file->lights, file->light_count, sizeof *file->lights);
    file->lights[file->light_count++] = light;
}

static void read_lights(gltf_file *file, cog_json *in) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (!cog_json_is_equal(name, "lights")) {
            cog_json_skip(in);
            continue;
        }
        cog_json_begin_array(in);
        while (cog_json_take_item(in)) read_light(file, in);
    }
}

// Reads the extensions of the file as a whole.
static void read_file_extensions(gltf_file *file, cog_json *in) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "KHR_lights_punctual")) read_lights(file, in);
        else cog_json_skip(in);
    }
}

// Reads what a camera of either kind says of its projection.
static void read_projection(cog_json *in, gltf_camera *camera) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "yfov")) camera->fov_y = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "ymag")) camera->half_height = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "znear")) camera->near_plane = cog_json_read_float(in);
        else if (cog_json_is_equal(name, "zfar")) camera->far_plane = cog_json_read_float(in);
        else cog_json_skip(in);
    }
}

static void read_camera(gltf_file *file, cog_json *in) {
    gltf_camera camera = {};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        const bool is_orthographic = cog_json_is_equal(name, "orthographic");
        if (!is_orthographic && !cog_json_is_equal(name, "perspective")) {
            cog_json_skip(in);
            continue;
        }
        camera.is_orthographic = is_orthographic;
        read_projection(in, &camera);
    }
    file->cameras = make_room(file, file->cameras, file->camera_count, sizeof *file->cameras);
    file->cameras[file->camera_count++] = camera;
}

static void read_node_extensions(cog_json *in, gltf_node *node) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "KHR_node_visibility")) node->is_hidden = !read_visibility(in);
        else if (cog_json_is_equal(name, "KHR_lights_punctual")) read_index_field(in, "light", &node->light);
        else cog_json_skip(in);
    }
}

// Passes over the value due, and gives its bytes.
static cog_bytes take_value(cog_json *in) {
    const char *first = in->at;
    cog_json_skip(in);
    return (cog_bytes){first, (size_t)(in->at - first)};
}

static void read_node(gltf_file *file, cog_json *in) {
    gltf_node node = {
        .mesh = GLTF_NONE, .skin = GLTF_NONE, .light = GLTF_NONE, .camera = GLTF_NONE, .parent = GLTF_NONE};
    float position[3] = {}, rotation[4] = {0, 0, 0, 1}, scale[3] = {1, 1, 1}, matrix[16];
    bool has_matrix = false;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "name")) node.name = cog_json_read_string(in);
        else if (cog_json_is_equal(name, "mesh")) node.mesh = read_index(in);
        else if (cog_json_is_equal(name, "skin")) node.skin = read_index(in);
        else if (cog_json_is_equal(name, "camera")) node.camera = read_index(in);
        else if (cog_json_is_equal(name, "children")) node.children = read_node_list(file, in);
        else if (cog_json_is_equal(name, "weights")) node.weights = read_weights(file, in);
        else if (cog_json_is_equal(name, "translation")) read_all_floats(in, position, 3);
        else if (cog_json_is_equal(name, "rotation")) read_all_floats(in, rotation, 4);
        else if (cog_json_is_equal(name, "scale")) read_all_floats(in, scale, 3);
        else if (cog_json_is_equal(name, "extensions")) read_node_extensions(in, &node);
        else if (cog_json_is_equal(name, "extras")) node.extras = take_value(in);
        else if (cog_json_is_equal(name, "matrix")) {
            read_all_floats(in, matrix, 16);
            has_matrix = !in->problem[0];
        } else cog_json_skip(in);
    }
    node.position = (cog_vec3){position[0], position[1], position[2]};
    node.rotation = (cog_quat){rotation[0], rotation[1], rotation[2], rotation[3]};
    node.scale = (cog_vec3){scale[0], scale[1], scale[2]};
    if (has_matrix) {
        const cog_matrix_parts parts = cog_matrix_split(matrix);
        node.position = parts.position;
        node.rotation = parts.rotation;
        node.scale = parts.scale;
        node.is_skewed = parts.is_skewed;
    }
    file->nodes = make_room(file, file->nodes, file->node_count, sizeof *file->nodes);
    file->nodes[file->node_count++] = node;
}

static void read_scene(gltf_file *file, cog_json *in) {
    gltf_scene scene = {};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "name")) scene.name = cog_json_read_string(in);
        else if (cog_json_is_equal(name, "nodes")) scene.nodes = read_node_list(file, in);
        else cog_json_skip(in);
    }
    file->scenes = make_room(file, file->scenes, file->scene_count, sizeof *file->scenes);
    file->scenes[file->scene_count++] = scene;
}

static void read_clip_sampler(gltf_file *file, cog_json *in) {
    gltf_clip_sampler sampler = {.times = GLTF_NONE, .values = GLTF_NONE};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "input")) sampler.times = read_index(in);
        else if (cog_json_is_equal(name, "output")) sampler.values = read_index(in);
        else if (cog_json_is_equal(name, "interpolation")) {
            const cog_json_string way = cog_json_read_string(in);
            sampler.interpolation = cog_json_is_equal(way, "STEP")          ? GLTF_STEP
                                    : cog_json_is_equal(way, "CUBICSPLINE") ? GLTF_CUBIC
                                                                            : GLTF_LINEAR;
        } else cog_json_skip(in);
    }
    file->clip_samplers = make_room(file, file->clip_samplers, file->clip_sampler_count, sizeof *file->clip_samplers);
    file->clip_samplers[file->clip_sampler_count++] = sampler;
}

// Reads the channel due, the clip's number-th, and keeps one that moves a node.
static void read_channel(gltf_file *file, cog_json *in, gltf_clip *clip, uint32_t number) {
    gltf_channel channel = {.number = number, .node = GLTF_NONE, .sampler = GLTF_NONE, .mesh = GLTF_NONE};
    cog_json_string name, path = {};
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "sampler")) channel.sampler = read_index(in);
        else if (cog_json_is_equal(name, "target")) {
            cog_json_begin_object(in);
            while (cog_json_take_field(in, &name)) {
                if (cog_json_is_equal(name, "node")) channel.node = read_index(in);
                else if (cog_json_is_equal(name, "path")) path = cog_json_read_string(in);
                else cog_json_skip(in);
            }
        } else cog_json_skip(in);
    }
    if (!path.ptr) return;
    if (cog_json_is_equal(path, "pointer")) clip->has_pointers = true;
    if (cog_json_is_equal(path, "rotation")) channel.kind = GLTF_TURN;
    else if (cog_json_is_equal(path, "translation")) channel.kind = GLTF_MOVE;
    else if (cog_json_is_equal(path, "scale")) channel.kind = GLTF_SCALE;
    else if (cog_json_is_equal(path, "weights")) channel.kind = GLTF_WEIGHTS;
    else return;
    if (channel.node == GLTF_NONE) return; // an extension's, which the specification has others pass over
    file->channels = make_room(file, file->channels, file->channel_count, sizeof *file->channels);
    file->channels[file->channel_count++] = channel;
}

static void read_clip(gltf_file *file, cog_json *in) {
    gltf_clip clip = {.first_channel = file->channel_count, .first_sampler = file->clip_sampler_count};
    uint32_t number = 0;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        const bool is_channels = cog_json_is_equal(name, "channels");
        if (cog_json_is_equal(name, "name")) clip.name = cog_json_read_string(in);
        else if (is_channels || cog_json_is_equal(name, "samplers")) {
            cog_json_begin_array(in);
            while (cog_json_take_item(in)) {
                if (is_channels) read_channel(file, in, &clip, number++);
                else read_clip_sampler(file, in);
            }
        } else cog_json_skip(in);
    }
    clip.channel_count = file->channel_count - clip.first_channel;
    clip.sampler_count = file->clip_sampler_count - clip.first_sampler;
    file->clips = make_room(file, file->clips, file->clip_count, sizeof *file->clips);
    file->clips[file->clip_count++] = clip;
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
    {"cameras", read_camera},
    {"skins", read_skin},
    {"nodes", read_node},
    {"animations", read_clip},
    {"extensionsUsed", read_used_extension},
    {"extensionsRequired", read_required_extension},
    {"scenes", read_scene},
};

static bool read_json(gltf_file *file) {
    constexpr size_t array_count = sizeof arrays / sizeof *arrays;
    cog_json in = cog_json_open(file->json);
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (cog_json_is_equal(name, "scene")) {
            file->scene = read_index(&in);
            continue;
        }
        if (cog_json_is_equal(name, "extensions")) {
            read_file_extensions(file, &in);
            continue;
        }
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

// Whether a packed view's elements are of a size that its packing and its filter have, and fill the view.
static bool is_packing_right(const gltf_view *view) {
    const uint64_t size = view->element_size;
    const uint32_t count = view->element_count;
    if (!count || !size || size > 256 || view->size != size * count) return false;
    if (view->packing != GLTF_PACKED_ATTRIBUTES)
        return (size == 2 || size == 4) && view->filter == GLTF_NO_FILTER &&
               (view->packing != GLTF_PACKED_TRIANGLES || count % 3 == 0);
    switch (view->filter) {
    case GLTF_OCTAHEDRAL:
    case GLTF_COLOR: return size == 4 || size == 8;
    case GLTF_QUATERNION: return size == 8;
    default: return size % 4 == 0;
    }
}

static bool check_views(gltf_file *file) {
    uint64_t unpacked_size = 0;
    for (uint32_t i = 0; i < file->view_count; i++) {
        const gltf_view *view = &file->views[i];
        if (view->buffer >= file->buffer_count) return fail(file, "bufferViews[%" PRIu32 "] names no buffer", i);
        gltf_buffer *buffer = &file->buffers[view->buffer];
        const bool is_packed = view->packing != GLTF_NOT_PACKED;
        const uint64_t size = is_packed ? view->packed_size : view->size;
        if (view->offset > buffer->size || size > buffer->size - view->offset)
            return fail(file, "bufferViews[%" PRIu32 "] goes past the end of buffers[%" PRIu32 "]", i, view->buffer);
        buffer->is_read = true;
        if (!is_packed) continue;
        if (!is_packing_right(view))
            return fail(file, "bufferViews[%" PRIu32 "]: its meshopt compression has a byteStride or a count that it "
                              "cannot have", i);
        if (view->size > GLTF_LARGEST_BUFFER)
            return fail(file, "bufferViews[%" PRIu32 "] has more data than a buffer holds", i);
        unpacked_size += view->size;
        if (unpacked_size > GLTF_MOST_DATA)
            return fail(file, "bufferViews[%" PRIu32 "]: the views packed by meshopt up to it hold more than %u MB", i,
                        GLTF_MOST_DATA >> 20);
    }
    return true;
}

static uint32_t get_element_size(const gltf_accessor *accessor) {
    return gltf_get_component_size(accessor->component) * accessor->component_count;
}

// Checks that count elements of element_size bytes, stride apart, lie in a view from offset, those of the accessor at
// index, or of its part, ".sparse". The last needs its own bytes alone, and not the stride's. The offset is checked of
// none too, since an address is made of it.
static bool check_elements(gltf_file *file, uint32_t index, const char *part, uint32_t view, uint64_t offset,
                           uint32_t count, uint64_t element_size, uint64_t stride) {
    if (view >= file->view_count) return fail(file, "accessors[%" PRIu32 "]%s names no bufferView", index, part);
    const uint64_t size = file->views[view].size;
    if (offset > size ||
        (count && (size - offset < element_size || count - 1 > (size - offset - element_size) / stride)))
        return fail(file, "accessors[%" PRIu32 "]%s goes past the end of bufferViews[%" PRIu32 "]", index, part, view);
    return true;
}

static bool is_index_component(gltf_component component) {
    return component == GLTF_UINT8 || component == GLTF_UINT16 || component == GLTF_UINT32;
}

static bool check_sparse(gltf_file *file, uint32_t index, const gltf_accessor *accessor) {
    const gltf_sparse *sparse = &accessor->sparse;
    if (!is_index_component(sparse->index_component))
        return fail(file, "accessors[%" PRIu32 "].sparse: its indices are not whole numbers from 0", index);
    const uint64_t index_size = gltf_get_component_size(sparse->index_component);
    const uint64_t element_size = get_element_size(accessor);
    if (accessor->count > GLTF_LARGEST_BUFFER / element_size)
        return fail(file, "accessors[%" PRIu32 "] has more data than a buffer holds", index);
    return check_elements(file, index, ".sparse", sparse->index_view, sparse->index_offset, sparse->count, index_size,
                          index_size) &&
           check_elements(file, index, ".sparse", sparse->value_view, sparse->value_offset, sparse->count,
                          element_size, element_size);
}

static bool check_accessors(gltf_file *file) {
    for (uint32_t i = 0; i < file->accessor_count; i++) {
        const gltf_accessor *accessor = &file->accessors[i];
        const uint64_t element_size = get_element_size(accessor);
        if (!element_size)
            return fail(file, "accessors[%" PRIu32 "] has no type, or no componentType of glTF's", i);
        if (accessor->sparse.count && !check_sparse(file, i, accessor)) return false;
        if (accessor->view == GLTF_NONE) continue;
        const uint64_t stride = accessor->view < file->view_count ? file->views[accessor->view].stride : 0;
        if (stride && stride < element_size)
            return fail(file, "accessors[%" PRIu32 "]: its elements are larger than the byteStride of bufferViews[%"
                              PRIu32 "]", i, accessor->view);
        if (!check_elements(file, i, "", accessor->view, accessor->offset, accessor->count, element_size,
                            stride ? stride : element_size))
            return false;
    }
    return true;
}

// Notes which attributes bend a primitive, where it has both and they are of the kinds that glTF has for them.
static void find_joints(const gltf_file *file, gltf_primitive *primitive) {
    uint32_t joints = GLTF_NONE, weights = GLTF_NONE;
    for (uint32_t i = 0; i < primitive->attribute_count; i++) {
        const gltf_attribute *attribute = &file->attributes[primitive->first_attribute + i];
        const gltf_accessor *accessor = &file->accessors[attribute->accessor];
        if (accessor->component_count != 4 || accessor->is_matrix) continue;
        if (strcmp(attribute->name, "JOINTS_0") == 0 && is_index_component(accessor->component) &&
            !accessor->is_normalized)
            joints = attribute->accessor;
        if (strcmp(attribute->name, "WEIGHTS_0") == 0 &&
            (accessor->component == GLTF_FLOAT ||
             (accessor->is_normalized && gltf_get_component_size(accessor->component) < 4)))
            weights = attribute->accessor;
    }
    if (joints == GLTF_NONE || weights == GLTF_NONE) return;
    primitive->joints = joints;
    primitive->weights = weights;
}

// Checks that each of a primitive's attributes is there, and has as many elements as its positions.
static bool check_attributes(gltf_file *file, const char *place, const gltf_primitive *primitive) {
    const uint32_t vertex_count = file->accessors[primitive->positions].count;
    for (uint32_t i = 0; i < primitive->attribute_count; i++) {
        const gltf_attribute *attribute = &file->attributes[primitive->first_attribute + i];
        if (attribute->accessor >= file->accessor_count)
            return fail(file, "%s: its %.32s names no accessor", place, attribute->name);
        const uint32_t count = file->accessors[attribute->accessor].count;
        if (count != vertex_count)
            return fail(file, "%s: its %.32s has %" PRIu32 " elements, and its POSITION %" PRIu32, place,
                        attribute->name, count, vertex_count);
    }
    return true;
}

// Checks that what a primitive's targets move is there, for each of its vertices.
static bool check_targets(gltf_file *file, const char *place, const gltf_primitive *primitive) {
    const uint32_t vertex_count = file->accessors[primitive->positions].count;
    for (uint32_t i = 0; i < primitive->targets.count; i++) {
        const gltf_target *target = &file->targets[primitive->targets.first + i];
        const uint32_t moved[] = {target->positions, target->normals};
        static const char *const names[] = {"POSITION", "NORMAL"};
        for (uint32_t j = 0; j < 2; j++) {
            if (moved[j] == GLTF_NONE) continue;
            if (moved[j] >= file->accessor_count)
                return fail(file, "%s.targets[%" PRIu32 "]: its %s names no accessor", place, i, names[j]);
            const gltf_accessor *accessor = &file->accessors[moved[j]];
            if (accessor->component_count != 3)
                return fail(file, "%s.targets[%" PRIu32 "]: its %s is no VEC3", place, i, names[j]);
            if (accessor->count != vertex_count)
                return fail(file, "%s.targets[%" PRIu32 "]: its %s has %" PRIu32 " elements, and the primitive's "
                                  "POSITION %" PRIu32, place, i, names[j], accessor->count, vertex_count);
        }
    }
    return true;
}

static bool check_primitive(gltf_file *file, uint32_t mesh, uint32_t index, const gltf_primitive *primitive) {
    char place[64];
    snprintf(place, sizeof place, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]", mesh, index);
    if (primitive->mode > GLTF_TRIANGLE_FAN)
        return fail(file, "%s: its mode is %" PRIu32 ", none of glTF's", place, (uint32_t)primitive->mode);
    if (primitive->positions >= file->accessor_count) return fail(file, "%s has no POSITION", place);
    const gltf_accessor *positions = &file->accessors[primitive->positions];
    if (positions->component_count != 3) return fail(file, "%s: its POSITION is no VEC3", place);
    if (!positions->count) return fail(file, "%s: its POSITION has no data", place);
    if (!check_attributes(file, place, primitive) || !check_targets(file, place, primitive)) return false;
    if (primitive->material != GLTF_NONE && primitive->material >= file->material_count)
        return fail(file, "%s names no material", place);
    if (primitive->indices == GLTF_NONE) return true;
    if (primitive->indices >= file->accessor_count) return fail(file, "%s: its indices name no accessor", place);
    const gltf_accessor *indices = &file->accessors[primitive->indices];
    if (indices->component_count != 1 || !is_index_component(indices->component))
        return fail(file, "%s: its indices are not whole numbers from 0", place);
    return true;
}

// Notes that the views of the accessor at index are used.
static void use_accessor_views(gltf_file *file, uint32_t index) {
    const gltf_accessor *accessor = &file->accessors[index];
    if (accessor->view != GLTF_NONE) file->views[accessor->view].is_used = true;
    if (!accessor->sparse.count) return;
    file->views[accessor->sparse.index_view].is_used = true;
    file->views[accessor->sparse.value_view].is_used = true;
}

// Checks each mesh's primitives, and notes which views are used by those that a mesh of cog's is made of.
static bool check_meshes(gltf_file *file) {
    for (uint32_t i = 0; i < file->mesh_count; i++) {
        const gltf_run names = file->meshes[i].target_names;
        for (uint32_t at = 0; at < names.count; at++)
            file->meshes[i].target_name_size += file->target_names[names.first + at].size;
        for (uint32_t at = 0; at < file->meshes[i].primitive_count; at++) {
            gltf_primitive *primitive = &file->primitives[file->meshes[i].first_primitive + at];
            if (!check_primitive(file, i, at, primitive)) return false;
            if (primitive->targets.count > file->meshes[i].target_count)
                file->meshes[i].target_count = primitive->targets.count;
            if (primitive->material != GLTF_NONE)
                file->meshes[i].name_size += file->materials[primitive->material].name.size;
            if (!gltf_has_triangles(primitive)) continue;
            find_joints(file, primitive);
            if (primitive->joints != GLTF_NONE) file->meshes[i].has_joints = true;
            for (uint32_t j = 0; j < primitive->attribute_count; j++)
                use_accessor_views(file, file->attributes[primitive->first_attribute + j].accessor);
            if (primitive->indices != GLTF_NONE) use_accessor_views(file, primitive->indices);
        }
    }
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

uint32_t gltf_get_slot_image(const gltf_file *file, const gltf_material *material, gltf_slot slot) {
    const uint32_t texture = material->textures[slot];
    return texture == GLTF_NONE ? GLTF_NONE : file->textures[texture].image;
}

void gltf_note_slots(gltf_file *file) {
    for (uint32_t i = 0; i < file->image_count; i++) file->images[i].slots = 0;
    for (uint32_t i = 0; i < file->material_count; i++) {
        for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
            const uint32_t image = gltf_get_slot_image(file, &file->materials[i], slot);
            if (image == GLTF_NONE) continue;
            file->images[image].slots |= 1u << slot;
            if (file->images[image].view != GLTF_NONE) file->views[file->images[image].view].is_used = true;
        }
    }
}

// Checks each material's textures, those that it is not drawn with too.
static bool check_materials(gltf_file *file) {
    static const char *const names[GLTF_SLOT_COUNT] = {"baseColorTexture", "metallicRoughnessTexture", "normalTexture",
                                                       "emissiveTexture", "occlusionTexture"};
    for (uint32_t i = 0; i < file->material_count; i++) {
        for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
            const uint32_t texture = file->materials[i].all_textures[slot];
            if (texture != GLTF_NONE && texture >= file->texture_count)
                return fail(file, "materials[%" PRIu32 "]: its %s names no texture", i, names[slot]);
        }
    }
    gltf_note_slots(file);
    return true;
}

gltf_extension_support gltf_get_extension_support(cog_json_string name) {
    static const char *const read[] = {
        "KHR_texture_transform", "KHR_materials_unlit",    "KHR_materials_emissive_strength", "KHR_mesh_quantization",
        "KHR_lights_punctual",   "KHR_node_visibility",    "EXT_texture_webp",                "EXT_meshopt_compression",
        "KHR_meshopt_compression", "KHR_materials_transmission"};
    static const char effect_prefix[] = "KHR_materials_";
    constexpr size_t prefix_size = sizeof effect_prefix - 1;
    for (size_t i = 0; i < sizeof read / sizeof *read; i++)
        if (cog_json_is_equal(name, read[i])) return GLTF_READ;
    return name.size >= prefix_size && memcmp(name.ptr, effect_prefix, prefix_size) == 0 ? GLTF_EFFECT : GLTF_UNREAD;
}

static bool check_required_extensions(gltf_file *file) {
    static const struct {
        const char *name, *advice;
    } advices[] = {
        {"KHR_draco_mesh_compression", ": export it with meshopt's compression, or with none"},
        {"KHR_texture_basisu", ": export its images as PNG, JPEG or WebP"},
    };
    for (uint32_t i = 0; i < file->required_extension_count; i++) {
        const cog_json_string name = file->required_extensions[i];
        if (gltf_get_extension_support(name) != GLTF_UNREAD) continue;
        const char *advice = "";
        for (size_t j = 0; j < sizeof advices / sizeof *advices; j++)
            if (cog_json_is_equal(name, advices[j].name)) advice = advices[j].advice;
        return fail(file, "it requires %.*s, which cog does not read%s", name.size < 64 ? (int)name.size : 64,
                    name.ptr, advice);
    }
    return true;
}

// Checks what each skin names, and notes which views its matrices lie in.
static bool check_skins(gltf_file *file) {
    for (uint32_t i = 0; i < file->skin_count; i++) {
        const gltf_skin *skin = &file->skins[i];
        for (uint32_t at = 0; at < skin->joints.count; at++)
            if (file->node_indices[skin->joints.first + at] >= file->node_count)
                return fail(file, "skins[%" PRIu32 "]: its joint %" PRIu32 " is no node", i, at);
        if (skin->inverse_binds == GLTF_NONE) continue;
        if (skin->inverse_binds >= file->accessor_count)
            return fail(file, "skins[%" PRIu32 "]: its inverseBindMatrices name no accessor", i);
        const gltf_accessor *matrices = &file->accessors[skin->inverse_binds];
        if (matrices->component_count != 16 || matrices->component != GLTF_FLOAT)
            return fail(file, "skins[%" PRIu32 "]: its inverseBindMatrices are no MAT4 of floats", i);
        if (matrices->count < skin->joints.count)
            return fail(file, "skins[%" PRIu32 "] has %" PRIu32 " joints, and %" PRIu32 " inverseBindMatrices", i,
                        skin->joints.count, matrices->count);
        use_accessor_views(file, skin->inverse_binds);
    }
    return true;
}

// Checks what each node names, and tells each child its parent.
static bool check_nodes(gltf_file *file) {
    for (uint32_t i = 0; i < file->node_count; i++) {
        const gltf_node *node = &file->nodes[i];
        if (node->mesh != GLTF_NONE && node->mesh >= file->mesh_count)
            return fail(file, "nodes[%" PRIu32 "] names no mesh", i);
        if (node->skin != GLTF_NONE && node->skin >= file->skin_count)
            return fail(file, "nodes[%" PRIu32 "] names no skin", i);
        if (node->light != GLTF_NONE && node->light >= file->light_count)
            return fail(file, "nodes[%" PRIu32 "] names no light", i);
        if (node->camera != GLTF_NONE && node->camera >= file->camera_count)
            return fail(file, "nodes[%" PRIu32 "] names no camera", i);
        for (uint32_t at = 0; at < node->children.count; at++) {
            const uint32_t child = file->node_indices[node->children.first + at];
            if (child >= file->node_count) return fail(file, "nodes[%" PRIu32 "] has a child that is no node", i);
            const uint32_t parent = file->nodes[child].parent;
            if (parent != GLTF_NONE)
                return fail(file, "nodes[%" PRIu32 "] is a child twice, of nodes[%" PRIu32 "] and of nodes[%" PRIu32
                                  "]", child, parent, i);
            file->nodes[child].parent = i;
        }
    }
    return true;
}

// Checks that a channel has times, and as many values of its kind, at place.
static bool check_keys(gltf_file *file, const char *place, const gltf_channel *channel) {
    const gltf_clip_sampler *sampler = &file->clip_samplers[channel->sampler];
    if (sampler->times >= file->accessor_count || sampler->values >= file->accessor_count)
        return fail(file, "%s: its sampler's %s names no accessor", place,
                    sampler->times >= file->accessor_count ? "input" : "output");
    const gltf_accessor *times = &file->accessors[sampler->times], *values = &file->accessors[sampler->values];
    if (times->component_count != 1 || times->component != GLTF_FLOAT)
        return fail(file, "%s: its times are no floats", place);
    const uint32_t due = channel->kind == GLTF_WEIGHTS ? 1 : channel->kind == GLTF_TURN ? 4 : 3;
    if (values->component_count != due || values->is_matrix ||
        (values->component != GLTF_FLOAT &&
         !(values->is_normalized && gltf_get_component_size(values->component) < sizeof(float))))
        return fail(file, "%s: its values are no %s of floats, or of what stands for them", place,
                    due == 1 ? "SCALAR" : due == 3 ? "VEC3" : "VEC4");
    const uint32_t number_count = gltf_count_key_numbers(file, channel);
    if (!number_count) return true;
    const uint32_t per_key = number_count / due; // of the accessor's elements, divided by, or 64 bits might not hold it
    if (values->count % per_key == 0 &&
        values->count / per_key == times->count * (uint64_t)(sampler->interpolation == GLTF_CUBIC ? 3 : 1))
        return true;
    char targets[sizeof " for 4294967295 morph targets"] = "";
    if (channel->kind == GLTF_WEIGHTS) snprintf(targets, sizeof targets, " for %" PRIu32 " morph targets", per_key);
    return fail(file, "%s has %" PRIu32 " times, and %" PRIu32 " values%s", place, times->count, values->count,
                targets);
}

// How many bytes a channel is read into, as floats, a curve's keys as those that they may become. Weights are counted
// twice, since they are put in order by the target too, and with a track for each target and the names of them all,
// which are compared.
static uint64_t count_key_bytes(const gltf_file *file, const gltf_channel *channel) {
    constexpr uint64_t track_size = 64;
    const gltf_clip_sampler *sampler = &file->clip_samplers[channel->sampler];
    const uint64_t key_count = (uint64_t)file->accessors[sampler->times].count *
                               (sampler->interpolation == GLTF_CUBIC ? GLTF_MOST_CURVE_STEPS : 1);
    const uint64_t number_count = gltf_count_key_numbers(file, channel);
    if (channel->mesh == GLTF_NONE) return key_count * (1 + number_count) * sizeof(float);
    return key_count * (1 + 2 * number_count) * sizeof(float) + number_count * track_size +
           file->meshes[channel->mesh].target_name_size;
}

// Checks what each clip's channels name, and makes their samplers' numbers the file's. How much data they are read into
// is checked too: many channels may name the same keys, each of which is read for each.
static bool check_clips(gltf_file *file) {
    uint64_t size = 0;
    for (uint32_t i = 0; i < file->clip_count; i++) {
        const gltf_clip *clip = &file->clips[i];
        for (uint32_t at = 0; at < clip->channel_count; at++) {
            gltf_channel *channel = &file->channels[clip->first_channel + at];
            char place[64];
            snprintf(place, sizeof place, "animations[%" PRIu32 "].channels[%" PRIu32 "]", i, channel->number);
            if (channel->node >= file->node_count) return fail(file, "%s names no node", place);
            if (channel->sampler >= clip->sampler_count) return fail(file, "%s names no sampler", place);
            channel->sampler += clip->first_sampler;
            const uint32_t mesh = file->nodes[channel->node].mesh;
            if (channel->kind == GLTF_WEIGHTS && mesh != GLTF_NONE && file->meshes[mesh].target_count)
                channel->mesh = mesh;
            if (!check_keys(file, place, channel)) return false;
            size += count_key_bytes(file, channel);
            if (size > GLTF_MOST_DATA)
                return fail(file, "%s: the keys up to it are more than %u MB", place, GLTF_MOST_DATA >> 20);
        }
    }
    return true;
}

void gltf_note_target_views(gltf_file *file, const gltf_primitive *primitive, uint32_t count) {
    for (uint32_t i = 0; i < primitive->targets.count && i < count; i++) {
        const gltf_target *target = &file->targets[primitive->targets.first + i];
        if (target->positions != GLTF_NONE) use_accessor_views(file, target->positions);
        if (target->normals != GLTF_NONE) use_accessor_views(file, target->normals);
    }
}

void gltf_note_clip_views(gltf_file *file, uint32_t index) {
    const gltf_clip *clip = &file->clips[index];
    for (uint32_t i = 0; i < clip->channel_count; i++) {
        const gltf_clip_sampler *sampler = &file->clip_samplers[file->channels[clip->first_channel + i].sampler];
        use_accessor_views(file, sampler->times);
        use_accessor_views(file, sampler->values);
    }
}

void gltf_note_clip_views_alone(gltf_file *file) {
    for (uint32_t i = 0; i < file->view_count; i++) file->views[i].is_used = false;
    for (uint32_t i = 0; i < file->buffer_count; i++) file->buffers[i].is_read = false;
    for (uint32_t i = 0; i < file->clip_count; i++) gltf_note_clip_views(file, i);
    for (uint32_t i = 0; i < file->view_count; i++)
        if (file->views[i].is_used) file->buffers[file->views[i].buffer].is_read = true;
}

static bool check_scenes(gltf_file *file) {
    if (file->scene == GLTF_NONE && file->scene_count) file->scene = 0;
    if (file->scene != GLTF_NONE && file->scene >= file->scene_count) return fail(file, "scene names no scene");
    for (uint32_t i = 0; i < file->scene_count; i++) {
        const gltf_node_list nodes = file->scenes[i].nodes;
        for (uint32_t at = 0; at < nodes.count; at++)
            if (file->node_indices[nodes.first + at] >= file->node_count)
                return fail(file, "scenes[%" PRIu32 "] names no node", i);
    }
    return true;
}

// ---- the tree

// Puts the top nodes and all below them into the file's tree, in tree order. Those waiting for their turn stand at the
// tree's end, the next one first, where there is always room, as each node has one parent and so comes once.
static void order_tree(gltf_file *file, const uint32_t *tops, uint32_t top_count) {
    uint32_t next = file->node_count;
    for (uint32_t i = top_count; i > 0; i--) file->tree[--next] = tops[i - 1];
    file->top_count = top_count;
    file->tree_count = 0;
    while (next < file->node_count) {
        const uint32_t index = file->tree[next++];
        file->tree[file->tree_count++] = index;
        const gltf_node_list children = file->nodes[index].children;
        for (uint32_t i = children.count; i > 0; i--) file->tree[--next] = file->node_indices[children.first + i - 1];
    }
}

// Puts the scene's top nodes into tops, their parents dropped, and gives how many they are: those it names, once each,
// but for one below another that it names. The tree is the whole file's.
static uint32_t choose_scene_tops(gltf_file *file, uint32_t *tops) {
    const gltf_node_list named = file->scenes[file->scene].nodes;
    bool *is_named = allocate(file, file->node_count), *is_below = allocate(file, file->node_count);
    memset(is_named, 0, file->node_count);
    for (uint32_t i = 0; i < named.count; i++) is_named[file->node_indices[named.first + i]] = true;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], parent = file->nodes[index].parent;
        is_below[index] = parent != GLTF_NONE && (is_named[parent] || is_below[parent]);
    }
    uint32_t count = 0;
    for (uint32_t i = 0; i < named.count; i++) {
        const uint32_t index = file->node_indices[named.first + i];
        if (!is_named[index] || is_below[index]) continue;
        is_named[index] = false; // so that one named twice comes once
        file->nodes[index].parent = GLTF_NONE;
        tops[count++] = index;
    }
    return count;
}

// Fails the file for the nodes that go round, whose tree is without them.
static bool fail_round(gltf_file *file) {
    bool *is_reached = allocate(file, file->node_count);
    memset(is_reached, 0, file->node_count);
    for (uint32_t i = 0; i < file->tree_count; i++) is_reached[file->tree[i]] = true;
    uint32_t index = 0;
    while (is_reached[index]) index++;
    // It has a parent, not reached either, so climbing as often as there are nodes ends on a round.
    for (uint32_t i = 0; i < file->node_count; i++) index = file->nodes[index].parent;
    return fail(file, "nodes[%" PRIu32 "] is below itself: its parents go round", index);
}

// Finds the nodes the model is made of. False where nodes go round, wherever they are.
static bool make_tree(gltf_file *file) {
    uint32_t *tops = allocate(file, (uint64_t)file->node_count * sizeof *tops);
    file->tree = allocate(file, (uint64_t)file->node_count * sizeof *file->tree);
    uint32_t top_count = 0;
    for (uint32_t i = 0; i < file->node_count; i++)
        if (file->nodes[i].parent == GLTF_NONE) tops[top_count++] = i;
    order_tree(file, tops, top_count);
    if (file->tree_count < file->node_count) return fail_round(file);
    if (file->scene != GLTF_NONE) order_tree(file, tops, choose_scene_tops(file, tops));
    return true;
}

// Checks how many entities the model becomes, a node's own and one for each primitive of its mesh of several, and how
// long the names that these get of their materials are: a few nodes that name one mesh of many make any number.
static bool check_entities(gltf_file *file) {
    constexpr uint32_t most_entities = 1u << 20;
    uint64_t count = file->tree_count, name_size = 0;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t mesh = file->nodes[file->tree[i]].mesh;
        if (mesh == GLTF_NONE || file->meshes[mesh].primitive_count < 2) continue;
        count += file->meshes[mesh].primitive_count;
        name_size += file->meshes[mesh].name_size;
        if (name_size > GLTF_MOST_DATA)
            return fail(file, "nodes[%" PRIu32 "]: the names of the materials up to it are more than %u MB",
                        file->tree[i], GLTF_MOST_DATA >> 20);
        if (count > most_entities) break;
    }
    return count <= most_entities || fail(file, "its nodes and their primitives make more than %" PRIu32 " entities",
                                          most_entities);
}

bool gltf_open(gltf_file *file, cog_bytes bytes, gltf_memory memory) {
    *file = (gltf_file){.memory = memory, .scene = GLTF_NONE};
    if (bytes.size < 4 || memcmp(bytes.ptr, "glTF", 4) != 0) file->json = bytes;
    else if (!open_packed(file, bytes)) return false;
    return check_version(file) && read_json(file) && check_required_extensions(file) && check_views(file) &&
           check_accessors(file) && check_meshes(file) && check_textures(file) && check_materials(file) &&
           check_skins(file) && check_nodes(file) && check_clips(file) && check_scenes(file) && make_tree(file) &&
           check_entities(file);
}

// ---- the data

bool gltf_set_buffer(gltf_file *file, uint32_t index, cog_bytes bytes) {
    gltf_buffer *buffer = &file->buffers[index];
    if (bytes.size < buffer->size)
        return fail(file, "buffers[%" PRIu32 "] has %zu bytes of its %" PRIu64, index, bytes.size, buffer->size);
    buffer->bytes = bytes.ptr;
    return true;
}

// The one place that finds a view's bytes.
cog_bytes gltf_get_view_bytes(const gltf_file *file, uint32_t index) {
    const gltf_view *view = &file->views[index];
    const bool is_packed = view->packing != GLTF_NOT_PACKED;
    return (cog_bytes){is_packed ? view->unpacked : file->buffers[view->buffer].bytes + (size_t)view->offset,
                       (size_t)view->size};
}

static const uint8_t *find_in_view(const gltf_file *file, uint32_t view, uint64_t offset) {
    return (const uint8_t *)gltf_get_view_bytes(file, view).ptr + (size_t)offset;
}

// The number of the i-th element that a sparse accessor changes. GLTF_NONE with a problem for one past its last.
static uint32_t read_changed_index(const gltf_file *file, uint32_t index, size_t i, char *problem) {
    const gltf_accessor *accessor = &file->accessors[index];
    const gltf_sparse *sparse = &accessor->sparse;
    const uint8_t *indices = find_in_view(file, sparse->index_view, sparse->index_offset);
    const uint32_t changed =
        gltf_read_index(indices + i * gltf_get_component_size(sparse->index_component), sparse->index_component);
    if (changed < accessor->count) return changed;
    snprintf(problem, GLTF_PROBLEM_SIZE, "accessors[%" PRIu32 "].sparse changes element %" PRIu32 " of its %" PRIu32,
             index, changed, accessor->count);
    return GLTF_NONE;
}

// A sparse accessor's elements, base's but for those it changes, one right after another. at NULL with a problem where
// it changes one past the last.
static gltf_element_array copy_sparse_elements(const gltf_file *file, uint32_t index, gltf_element_array base,
                                               char *problem) {
    const gltf_accessor *accessor = &file->accessors[index];
    const gltf_sparse *sparse = &accessor->sparse;
    const size_t size = get_element_size(accessor);
    uint8_t *copy = allocate(file, (uint64_t)accessor->count * size);
    for (size_t i = 0; i < accessor->count; i++) memcpy(copy + i * size, base.at + i * base.stride, size);
    const uint8_t *values = find_in_view(file, sparse->value_view, sparse->value_offset);
    for (size_t i = 0; i < sparse->count; i++) {
        const uint32_t changed = read_changed_index(file, index, i, problem);
        if (changed == GLTF_NONE) return (gltf_element_array){};
        memcpy(copy + changed * size, values + i * size, size);
    }
    return (gltf_element_array){copy, size, accessor->count};
}

// An accessor's elements but for what a sparse one changes.
static gltf_element_array find_elements(const gltf_file *file, const gltf_accessor *accessor) {
    static const uint8_t zeros[16 * sizeof(float)] = {}; // the largest element, a MAT4's
    if (accessor->view == GLTF_NONE) return (gltf_element_array){zeros, 0, accessor->count};
    const uint64_t stride = file->views[accessor->view].stride;
    return (gltf_element_array){find_in_view(file, accessor->view, accessor->offset),
                                stride ? (size_t)stride : get_element_size(accessor), accessor->count};
}

bool gltf_read_elements(const gltf_file *file, uint32_t index, gltf_element_array *elements, char *problem) {
    const gltf_accessor *accessor = &file->accessors[index];
    *elements = find_elements(file, accessor);
    if (accessor->sparse.count) *elements = copy_sparse_elements(file, index, *elements, problem);
    return elements->at;
}

// Writes an element of an accessor's, the one at at, as the floats that it stands for.
static void write_floats(const gltf_accessor *accessor, const uint8_t *at, float *to) {
    const size_t size = gltf_get_component_size(accessor->component);
    for (uint32_t i = 0; i < accessor->component_count; i++)
        to[i] = gltf_read_component(at + i * size, accessor->component, accessor->is_normalized);
}

bool gltf_read_floats(const gltf_file *file, uint32_t index, float *floats, char *problem) {
    const gltf_accessor *accessor = &file->accessors[index];
    const gltf_sparse *sparse = &accessor->sparse;
    const size_t width = accessor->component_count;
    const gltf_element_array from = find_elements(file, accessor);
    if (accessor->view == GLTF_NONE) memset(floats, 0, from.count * width * sizeof *floats);
    else for (size_t i = 0; i < from.count; i++) write_floats(accessor, from.at + i * from.stride, floats + i * width);
    if (!sparse->count) return true;
    const uint8_t *values = find_in_view(file, sparse->value_view, sparse->value_offset);
    for (size_t i = 0; i < sparse->count; i++) {
        const uint32_t changed = read_changed_index(file, index, i, problem);
        if (changed == GLTF_NONE) return false;
        write_floats(accessor, values + i * get_element_size(accessor), floats + changed * width);
    }
    return true;
}

// ---- texts and uris

char *gltf_copy_text(const gltf_file *file, cog_json_string string) {
    if (!string.ptr) return nullptr;
    // Of the string alone, since a bad escape counts the lines up to it, and a file may hold many.
    cog_json in = cog_json_open((cog_bytes){string.ptr, string.size});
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
    char *text = gltf_copy_text(file, uri);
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
    char *name = gltf_copy_text(file, uri);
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
