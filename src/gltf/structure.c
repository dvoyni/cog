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

static void read_material(gltf_file *file, cog_json *in) {
    gltf_material material = {};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "name")) material.name = cog_json_read_string(in);
        else cog_json_skip(in);
    }
    file->materials = make_room(file, file->materials, file->material_count, sizeof *file->materials);
    file->materials[file->material_count++] = material;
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

// Reads an array of exactly count numbers.
static void read_floats(cog_json *in, float *values, uint32_t count) {
    uint32_t taken = 0;
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) {
        const float value = cog_json_read_float(in);
        if (taken < count) values[taken] = value;
        taken++;
    }
    if (taken != count) cog_json_fail(in, "%" PRIu32 " numbers, where %" PRIu32 " are due", taken, count);
}

static double get_dot(const double a[3], const double b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Splits a node's matrix, its columns one after another, into its position, rotation and scale. A skewed one, whose
// axes are not at right angles, gets the rotation nearest to its axes' directions and the scale that fits it best.
//
// That rotation is the quaternion which a symmetric matrix made of the directions stretches the most (Horn, 1987), and
// a matrix multiplied by itself over and over keeps that alone. So an axis scaled to 0 leaves the others theirs.
static void split_matrix(gltf_node *node, const float matrix[16]) {
    constexpr int squarings = 20;
    constexpr double right_angle = 1e-3; // the cosine that still counts as one, about a 20th of a degree off
    double axes[3][3], lengths[3];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) axes[i][j] = matrix[i * 4 + j];
        lengths[i] = sqrt(get_dot(axes[i], axes[i]));
        for (int j = 0; j < 3 && lengths[i] > 0; j++) axes[i][j] /= lengths[i];
    }
    const double *x = axes[0], *y = axes[1], *z = axes[2];
    const double across[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
    if (get_dot(x, across) < 0) { // mirrored, which no rotation is: along x, as good as along any
        lengths[0] = -lengths[0];
        for (int j = 0; j < 3; j++) axes[0][j] = -axes[0][j];
    }
    node->is_skewed = fabs(get_dot(x, y)) > right_angle || fabs(get_dot(y, z)) > right_angle ||
                      fabs(get_dot(z, x)) > right_angle;

    // By x, y, z and w, with 1 added along the diagonal, so that none is turned round and stretched more.
    double stretch[4][4] = {
        {1 + x[0] - y[1] - z[2], x[1] + y[0], x[2] + z[0], y[2] - z[1]},
        {x[1] + y[0], 1 - x[0] + y[1] - z[2], y[2] + z[1], z[0] - x[2]},
        {x[2] + z[0], y[2] + z[1], 1 - x[0] - y[1] + z[2], x[1] - y[0]},
        {y[2] - z[1], z[0] - x[2], x[1] - y[0], 1 + x[0] + y[1] + z[2]},
    };
    for (int n = 0; n < squarings; n++) {
        double squared[4][4] = {}, trace = 0;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                for (int k = 0; k < 4; k++) squared[i][j] += stretch[i][k] * stretch[k][j];
        for (int i = 0; i < 4; i++) trace += squared[i][i];
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) stretch[i][j] = squared[i][j] / trace;
    }
    int longest = 3;
    for (int i = 0; i < 3; i++)
        if (stretch[i][i] > stretch[longest][longest]) longest = i;
    const double *q = stretch[longest];
    const double length = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    node->rotation = (cog_quat){(float)(q[0] / length), (float)(q[1] / length), (float)(q[2] / length),
                                (float)(q[3] / length)};

    const cog_mat4 rotated = cog_mat4_from_quat(node->rotation);
    float scale[3];
    for (int i = 0; i < 3; i++) {
        const double turned[3] = {rotated.m[i * 4], rotated.m[i * 4 + 1], rotated.m[i * 4 + 2]};
        scale[i] = (float)(lengths[i] * get_dot(axes[i], turned));
    }
    node->scale = (cog_vec3){scale[0], scale[1], scale[2]};
    node->position = (cog_vec3){matrix[12], matrix[13], matrix[14]};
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

static void read_node_extensions(cog_json *in, gltf_node *node) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "KHR_node_visibility")) node->is_hidden = !read_visibility(in);
        else cog_json_skip(in);
    }
}

static void read_node(gltf_file *file, cog_json *in) {
    gltf_node node = {.mesh = GLTF_NONE, .parent = GLTF_NONE};
    float position[3] = {}, rotation[4] = {0, 0, 0, 1}, scale[3] = {1, 1, 1}, matrix[16];
    bool has_matrix = false;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "name")) node.name = cog_json_read_string(in);
        else if (cog_json_is_equal(name, "mesh")) node.mesh = read_index(in);
        else if (cog_json_is_equal(name, "children")) node.children = read_node_list(file, in);
        else if (cog_json_is_equal(name, "translation")) read_floats(in, position, 3);
        else if (cog_json_is_equal(name, "rotation")) read_floats(in, rotation, 4);
        else if (cog_json_is_equal(name, "scale")) read_floats(in, scale, 3);
        else if (cog_json_is_equal(name, "extensions")) read_node_extensions(in, &node);
        else if (cog_json_is_equal(name, "matrix")) {
            read_floats(in, matrix, 16);
            has_matrix = !in->problem[0];
        } else cog_json_skip(in);
    }
    node.position = (cog_vec3){position[0], position[1], position[2]};
    node.rotation = (cog_quat){rotation[0], rotation[1], rotation[2], rotation[3]};
    node.scale = (cog_vec3){scale[0], scale[1], scale[2]};
    if (has_matrix) split_matrix(&node, matrix);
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

// The file's arrays that are read, and what reads an item of each.
static const struct {
    const char *name;
    void (*read)(gltf_file *file, cog_json *in);
} arrays[] = {
    {"buffers", read_buffer},
    {"bufferViews", read_view},
    {"accessors", read_accessor},
    {"meshes", read_mesh},
    {"materials", read_material},
    {"nodes", read_node},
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

// Checks what each node names, and tells each child its parent.
static bool check_nodes(gltf_file *file) {
    for (uint32_t i = 0; i < file->node_count; i++) {
        const gltf_node *node = &file->nodes[i];
        if (node->mesh != GLTF_NONE && node->mesh >= file->mesh_count)
            return fail(file, "nodes[%" PRIu32 "] names no mesh", i);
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

bool gltf_open(gltf_file *file, cog_bytes bytes, gltf_memory memory) {
    *file = (gltf_file){.memory = memory, .scene = GLTF_NONE};
    if (bytes.size < 4 || memcmp(bytes.ptr, "glTF", 4) != 0) file->json = bytes;
    else if (!open_packed(file, bytes)) return false;
    return check_version(file) && read_json(file) && check_views(file) && check_accessors(file) &&
           check_meshes(file) && check_nodes(file) && check_scenes(file) && make_tree(file);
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

// ---- texts and uris

char *gltf_copy_text(const gltf_file *file, cog_json_string string) {
    if (!string.ptr) return nullptr;
    cog_json in = cog_json_open(file->json); // where the string lies, since a bad escape counts the lines up to it
    char *text = allocate(file, (uint64_t)string.size + 1);
    cog_json_copy_string(&in, string, text, string.size + 1);
    return in.problem[0] ? nullptr : text;
}

bool gltf_is_data_uri(cog_json_string uri) {
    return uri.size >= 5 && memcmp(uri.ptr, "data:", 5) == 0;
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
