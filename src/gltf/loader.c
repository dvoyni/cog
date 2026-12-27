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
#include <math.h>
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
    cog_entity *entities;        // each node's, by its index in the file; {0} for one the model is not made of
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

// Reads an accessor's elements. False where its data is wrong, which fails the model.
static bool read_elements(model *model, uint32_t accessor, gltf_element_array *elements) {
    if (gltf_read_elements(&model->file, accessor, elements)) return true;
    core_api->resource_fail(model->res, "%s", model->file.problem);
    return false;
}

constexpr uint32_t location_count = sizeof((cog_mesh_layout){}.formats);
constexpr uint32_t first_own_location = 13; // of the artist's own, to the last

// The locations of what tangents are made from, and theirs.
enum { POSITION, NORMAL, UV, TANGENT };

// What a primitive's vertices have at one location: the file's elements, and what they are stored as. its format
// NONE for nothing.
typedef struct vertex_attribute {
    gltf_element_array elements;
    gltf_component component;
    uint32_t component_count;
    bool is_normalized;
    bool is_made_float;     // plain whole numbers stored as floats of the same value
    uint8_t format;         // a cog_gfx_vertex_format
    uint32_t format_count;  // its components: more than the element's where WebGPU has no format of as few
    size_t offset;          // in an interleaved vertex
} vertex_attribute;

typedef struct vertex_attributes {
    vertex_attribute at[location_count];
    uint32_t vertex_count;
    size_t stride; // of the vertices once interleaved
} vertex_attributes;

// Sets what an attribute of the accessor's is stored as: the file's own format, or the nearest that WebGPU has.
static void set_format(vertex_attribute *attribute, const gltf_accessor *accessor, bool is_float_needed) {
    static const uint8_t float_formats[] = {COG_GFX_VERTEX_FLOAT32, COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X3,
                                            COG_GFX_VERTEX_FLOAT32X4};
    static const uint8_t integer_formats[] = {COG_GFX_VERTEX_UINT32, COG_GFX_VERTEX_UINT32X2, COG_GFX_VERTEX_UINT32X3,
                                              COG_GFX_VERTEX_UINT32X4};
    // Of 2 and of 4 components, plain and then normalized.
    static const uint8_t narrow_formats[][2][2] = {
        [GLTF_INT8 - GLTF_INT8] = {{COG_GFX_VERTEX_SINT8X2, COG_GFX_VERTEX_SINT8X4},
                                   {COG_GFX_VERTEX_SNORM8X2, COG_GFX_VERTEX_SNORM8X4}},
        [GLTF_UINT8 - GLTF_INT8] = {{COG_GFX_VERTEX_UINT8X2, COG_GFX_VERTEX_UINT8X4},
                                    {COG_GFX_VERTEX_UNORM8X2, COG_GFX_VERTEX_UNORM8X4}},
        [GLTF_INT16 - GLTF_INT8] = {{COG_GFX_VERTEX_SINT16X2, COG_GFX_VERTEX_SINT16X4},
                                    {COG_GFX_VERTEX_SNORM16X2, COG_GFX_VERTEX_SNORM16X4}},
        [GLTF_UINT16 - GLTF_INT8] = {{COG_GFX_VERTEX_UINT16X2, COG_GFX_VERTEX_UINT16X4},
                                     {COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_UNORM16X4}},
    };
    const uint32_t count = accessor->component_count;
    const bool is_wide = accessor->component == GLTF_UINT32;
    *attribute = (vertex_attribute){.component = accessor->component, .component_count = count, .format_count = count};
    attribute->is_normalized = accessor->is_normalized && accessor->component != GLTF_FLOAT && !is_wide;
    attribute->is_made_float = is_float_needed && accessor->component != GLTF_FLOAT && !attribute->is_normalized;
    if (attribute->is_made_float || accessor->component == GLTF_FLOAT) {
        attribute->format = float_formats[count - 1];
    } else if (is_wide) {
        attribute->format = integer_formats[count - 1];
    } else {
        attribute->format_count = count > 2 ? 4 : 2;
        attribute->format = narrow_formats[accessor->component - GLTF_INT8][attribute->is_normalized][count > 2];
    }
}

// The attributes of a primitive by their locations, NULL for none.
typedef struct attribute_locations {
    const gltf_attribute *at[location_count];
    char left_out[192]; // the names of those with no location, as many as fit
} attribute_locations;

static void leave_out(attribute_locations *locations, const gltf_attribute *attribute) {
    const size_t used = strlen(locations->left_out);
    snprintf(locations->left_out + used, sizeof locations->left_out - used, "%s%s", used ? ", " : "", attribute->name);
}

// Puts one of the artist's own among those there, in the order of their names, the last left out where it was full.
static void insert_own_attribute(attribute_locations *locations, const gltf_attribute *attribute) {
    for (uint32_t i = first_own_location; i < location_count && attribute; i++) {
        const gltf_attribute *there = locations->at[i];
        if (there && strcmp(there->name, attribute->name) <= 0) continue;
        locations->at[i] = attribute;
        attribute = there;
    }
    if (attribute) leave_out(locations, attribute);
}

// The location of an attribute of glTF's own, or location_count.
static uint32_t get_named_location(const char *name) {
    static const char *const names[first_own_location] = {
        "POSITION",   "NORMAL",     "TEXCOORD_0", "TANGENT", "COLOR_0",  "JOINTS_0", "WEIGHTS_0",
        "TEXCOORD_1", "TEXCOORD_2", "TEXCOORD_3", "COLOR_1", "JOINTS_1", "WEIGHTS_1"};
    for (uint32_t i = 0; i < first_own_location; i++)
        if (strcmp(name, names[i]) == 0) return i;
    return location_count;
}

static void find_locations(const model *model, const gltf_primitive *primitive, attribute_locations *locations) {
    *locations = (attribute_locations){};
    for (uint32_t i = 0; i < primitive->attribute_count; i++) {
        const gltf_attribute *attribute = &model->file.attributes[primitive->first_attribute + i];
        const uint32_t location = get_named_location(attribute->name);
        if (model->file.accessors[attribute->accessor].is_matrix) leave_out(locations, attribute); // of several
        else if (location < location_count) locations->at[location] = attribute;
        else if (attribute->name[0] == '_') insert_own_attribute(locations, attribute);
        else leave_out(locations, attribute);
    }
}

// lit reads floats at these, whole numbers never.
static bool is_position_or_uv(uint32_t location) {
    return location == 0 || location == 2 || (location >= 7 && location <= 9);
}

// Gathers what a primitive's vertices have at each location, before they are interleaved: the one place that says what
// a mesh is made of. False where its data is wrong, which fails the model.
static bool gather_attributes(model *model, const gltf_primitive *primitive, const char *place,
                              vertex_attributes *vertices) {
    attribute_locations locations;
    find_locations(model, primitive, &locations);
    if (locations.left_out[0])
        core_api->log(COG_LOG_WARN, "\"%s\": %s: a mesh has no location for its %s, left out", model->id, place,
                      locations.left_out);
    *vertices = (vertex_attributes){.vertex_count = model->file.accessors[primitive->positions].count};
    for (uint32_t i = 0; i < location_count; i++) {
        if (!locations.at[i]) continue;
        const uint32_t accessor = locations.at[i]->accessor;
        set_format(&vertices->at[i], &model->file.accessors[accessor], is_position_or_uv(i));
        if (!read_elements(model, accessor, &vertices->at[i].elements)) return false;
    }
    return true;
}

static float read_integer_as_float(const uint8_t *at, gltf_component component) {
    switch (component) {
    case GLTF_INT8: return (int8_t)at[0];
    case GLTF_INT16: return (int16_t)gltf_read_index(at, GLTF_UINT16);
    default: return (float)gltf_read_index(at, component);
    }
}

// The whole number that stands for 1 in a normalized component, of 8 or 16 bits.
static uint32_t get_normalized_one(gltf_component component) {
    const bool is_signed = component == GLTF_INT8 || component == GLTF_INT16;
    return (1u << (8 * gltf_get_component_size(component) - is_signed)) - 1;
}

static inline void copy_elements(uint8_t *to, size_t stride, gltf_element_array from, size_t size) {
    for (size_t i = 0; i < from.count; i++) memcpy(to + i * stride, from.at + i * from.stride, size);
}

// Writes an attribute of each vertex, the first's at to and the others' stride apart.
static void write_attribute(uint8_t *to, size_t stride, const vertex_attribute *attribute) {
    const gltf_element_array from = attribute->elements;
    const size_t component_size = gltf_get_component_size(attribute->component);
    if (attribute->is_made_float) {
        for (size_t i = 0; i < from.count; i++)
            for (uint32_t c = 0; c < attribute->component_count; c++) {
                const float value =
                    read_integer_as_float(from.at + i * from.stride + c * component_size, attribute->component);
                memcpy(to + i * stride + c * sizeof value, &value, sizeof value);
            }
        return;
    }
    // By sizes the compiler knows, those most files have, each copied in a few instructions.
    const size_t size = attribute->component_count * component_size;
    switch (size) {
    case 4: copy_elements(to, stride, from, 4); break;
    case 8: copy_elements(to, stride, from, 8); break;
    case 12: copy_elements(to, stride, from, 12); break;
    case 16: copy_elements(to, stride, from, 16); break;
    default: copy_elements(to, stride, from, size);
    }
    if (attribute->component_count != 3 || attribute->format_count != 4) return;
    // The fourth, which the file has not: 1, as a shader reads what a format lacks.
    const uint32_t one = attribute->is_normalized ? get_normalized_one(attribute->component) : 1;
    const uint8_t bytes[] = {(uint8_t)one, (uint8_t)(one >> 8)};
    for (size_t i = 0; i < from.count; i++) memcpy(to + i * stride + size, bytes, component_size);
}

// Interleaves vertices as scene lays a mesh of layout out, for the caller to free. False where they are too many, which
// fails the model.
static bool interleave_vertices(const model *model, const char *place, vertex_attributes *vertices,
                                cog_mesh_layout *layout, cog_bytes *made) {
    size_t end = 0;
    for (uint32_t i = 0; i < location_count; i++) {
        vertex_attribute *attribute = &vertices->at[i];
        layout->formats[i] = attribute->format;
        if (!attribute->format) continue;
        const size_t component_size =
            attribute->is_made_float ? sizeof(float) : gltf_get_component_size(attribute->component);
        const size_t size = attribute->format_count * component_size, alignment = size < 4 ? size : 4;
        attribute->offset = (end + alignment - 1) / alignment * alignment;
        end = attribute->offset + size;
    }
    const size_t stride = vertices->stride = (end + 3) / 4 * 4;
    if (vertices->vertex_count > GLTF_LARGEST_BUFFER / stride) {
        core_api->resource_fail(model->res, "%s: its vertices are more than a buffer holds", place);
        return false;
    }
    uint8_t *bytes = core_api->alloc_zero(vertices->vertex_count * stride);
    for (uint32_t i = 0; i < location_count; i++)
        if (vertices->at[i].format) write_attribute(bytes + vertices->at[i].offset, stride, &vertices->at[i]);
    *made = (cog_bytes){bytes, vertices->vertex_count * stride};
    return true;
}

// The place among a primitive's indices of the corner-th of its triangles' corners, by glTF's own order.
static uint32_t get_corner_place(gltf_mode mode, uint32_t corner) {
    const uint32_t triangle = corner / 3, of_triangle = corner % 3;
    switch (mode) {
    case GLTF_TRIANGLE_STRIP: // every other one turned, so that all face the same way
        return of_triangle == 0   ? triangle
               : of_triangle == 1 ? triangle + 1 + triangle % 2
                                  : triangle + 2 - triangle % 2;
    case GLTF_TRIANGLE_FAN: return of_triangle == 2 ? 0 : triangle + 1 + of_triangle;
    default: return corner;
    }
}

// The indices of a primitive's whole triangles, as a list, into indices, for the caller to free, ptr NULL for none.
// False where one is past the vertices, no triangle is whole, or they are too many, which fails the model.
static bool make_indices(model *model, const gltf_primitive *primitive, const char *place, cog_bytes *indices) {
    const bool is_indexed = primitive->indices != GLTF_NONE, is_list = primitive->mode == GLTF_TRIANGLES;
    if (!is_indexed && is_list) return true;
    const uint32_t vertex_count = model->file.accessors[primitive->positions].count;
    gltf_component component = GLTF_UINT32;
    gltf_element_array elements = {.count = vertex_count};
    if (is_indexed) {
        component = model->file.accessors[primitive->indices].component;
        if (!read_elements(model, primitive->indices, &elements)) return false;
    }
    const uint32_t triangle_count = is_list ? elements.count / 3 : elements.count < 3 ? 0 : elements.count - 2;
    if (!triangle_count || triangle_count > GLTF_LARGEST_BUFFER / (3 * sizeof(uint32_t))) {
        core_api->resource_fail(model->res, "%s: its %s", place,
                                triangle_count ? "triangles are more than a buffer holds"
                                : is_indexed   ? "indices make no triangle"
                                               : "vertices make no triangle");
        return false;
    }
    const uint32_t count = triangle_count * 3;
    uint32_t *made = core_api->alloc(count * sizeof *made);
    *indices = (cog_bytes){made, count * sizeof *made};
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t at = get_corner_place(primitive->mode, i);
        made[i] = is_indexed ? gltf_read_index(elements.at + at * elements.stride, component) : at;
        if (made[i] < vertex_count) continue;
        core_api->resource_fail(model->res, "%s: index %" PRIu32 " is %" PRIu32 ", past its %" PRIu32 " vertices",
                                place, at, made[i], vertex_count);
        return false;
    }
    return true;
}

// Leaves room at location 3 for tangents where the primitive needs them: its material has a normal map, and the file
// gives none. Without normals or UVs none can be made, and lit leaves the normal map out.
static bool reserve_tangents(const gltf_file *file, const gltf_primitive *primitive, vertex_attributes *vertices) {
    if (primitive->material == GLTF_NONE || file->materials[primitive->material].textures[GLTF_NORMAL] == GLTF_NONE)
        return false;
    if (!vertices->at[NORMAL].format || !vertices->at[UV].format || vertices->at[TANGENT].format) return false;
    vertices->at[TANGENT] = (vertex_attribute){
        .component = GLTF_FLOAT, .component_count = 4, .format = COG_GFX_VERTEX_FLOAT32X4, .format_count = 4};
    return true;
}

// Reads the first count components of an interleaved vertex's attribute, as a shader reads them, 0 for those it lacks.
static void read_floats(const uint8_t *vertex, const vertex_attribute *attribute, float *values, uint32_t count) {
    const uint8_t *at = vertex + attribute->offset;
    if (attribute->component_count < count) count = attribute->component_count;
    if (attribute->is_made_float || attribute->component == GLTF_FLOAT) {
        memcpy(values, at, count * sizeof *values);
        return;
    }
    const uint32_t size = gltf_get_component_size(attribute->component);
    const float one = attribute->is_normalized ? (float)get_normalized_one(attribute->component) : 1;
    for (uint32_t i = 0; i < count; i++) {
        values[i] = read_integer_as_float(at + i * size, attribute->component) / one;
        if (attribute->is_normalized && values[i] < -1) values[i] = -1;
    }
}

// What a vertex, the file's or one added, has a tangent from.
typedef struct tangent_use {
    uint32_t corner; // the first of the triangles' corners with it; GLTF_NONE for none
    uint32_t source; // the file's vertex that this one is
    uint32_t repeat; // the next vertex that is the same one with another tangent; GLTF_NONE for none
} tangent_use;

// Whether two tangents differ by no more than rounding, as those of triangles that meet at a vertex and share no edge
// may.
static bool is_same_tangent(cog_vec4 a, cog_vec4 b) {
    constexpr float rounding = 1e-4f;
    return fabsf(a.x - b.x) < rounding && fabsf(a.y - b.y) < rounding && fabsf(a.z - b.z) < rounding && a.w == b.w;
}

// Gives each corner a vertex with its tangent, the file's own one for the first, and further ones at the end for those
// that need another, into indices, NULL where each corner has a vertex of its own. Gives how many vertices there are.
static uint32_t share_out_tangents(const cog_vec4 *tangents, uint32_t *indices, uint32_t corner_count,
                                   uint32_t vertex_count, tangent_use *uses) {
    for (uint32_t i = 0; i < vertex_count; i++) uses[i] = (tangent_use){GLTF_NONE, i, GLTF_NONE};
    for (uint32_t corner = 0; corner < corner_count; corner++) {
        const uint32_t source = indices ? indices[corner] : corner;
        uint32_t vertex = source;
        while (uses[vertex].corner != GLTF_NONE &&
               !is_same_tangent(tangents[uses[vertex].corner], tangents[corner])) {
            if (uses[vertex].repeat == GLTF_NONE) {
                uses[vertex].repeat = vertex_count;
                uses[vertex_count++] = (tangent_use){GLTF_NONE, source, GLTF_NONE};
            }
            vertex = uses[vertex].repeat;
        }
        if (uses[vertex].corner == GLTF_NONE) uses[vertex].corner = corner;
        if (indices) indices[corner] = vertex;
    }
    return vertex_count;
}

// Makes the tangents of interleaved vertices with room for them, from the values the vertices have there. A vertex that
// needs several is repeated at the end, and indices changed to match. False where they are then too many, which fails
// the model.
static bool add_tangents(const model *model, const char *place, const vertex_attributes *vertices, cog_bytes *made,
                         cog_bytes indices) {
    const uint32_t count = vertices->vertex_count;
    const uint32_t corner_count = indices.ptr ? (uint32_t)(indices.size / sizeof(uint32_t)) : count / 3 * 3;
    if (!corner_count) return true;
    uint8_t *bytes = (uint8_t *)made->ptr;
    gltf_surface_point *points = core_api->alloc_zero(count * sizeof *points);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *vertex = bytes + i * vertices->stride;
        read_floats(vertex, &vertices->at[POSITION], points[i].position, 3);
        read_floats(vertex, &vertices->at[NORMAL], points[i].normal, 3);
        read_floats(vertex, &vertices->at[UV], points[i].uv, 2);
    }
    cog_vec4 *tangents = core_api->alloc(corner_count * sizeof *tangents);
    gltf_make_tangents(tangents, indices.ptr, corner_count, points, indices.ptr ? count : corner_count);
    core_api->free(points);

    tangent_use *uses = core_api->alloc(((size_t)count + corner_count) * sizeof *uses);
    const uint32_t made_count = share_out_tangents(tangents, (uint32_t *)indices.ptr, corner_count, count, uses);
    const bool is_right = made_count <= GLTF_LARGEST_BUFFER / vertices->stride;
    if (is_right) {
        bytes = core_api->realloc(bytes, made_count * vertices->stride);
        *made = (cog_bytes){bytes, made_count * vertices->stride};
        for (uint32_t i = 0; i < made_count; i++) {
            uint8_t *vertex = bytes + i * vertices->stride;
            if (i >= count) memcpy(vertex, bytes + uses[i].source * vertices->stride, vertices->stride);
            if (uses[i].corner != GLTF_NONE)
                memcpy(vertex + vertices->at[TANGENT].offset, &tangents[uses[i].corner], sizeof *tangents);
        }
    } else {
        core_api->resource_fail(model->res, "%s: its vertices, with those repeated for their tangents, are more than a "
                                            "buffer holds", place);
    }
    core_api->free(uses);
    core_api->free(tangents);
    return is_right;
}

// Makes the mesh of one primitive, or leaves out one of points or lines. False where its data is wrong, which fails the
// model.
static bool create_mesh(model *model, uint32_t mesh, uint32_t index) {
    const gltf_primitive *primitive = &model->file.primitives[model->file.meshes[mesh].first_primitive + index];
    char place[64];
    snprintf(place, sizeof place, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]", mesh, index);
    if (!gltf_has_triangles(primitive)) {
        core_api->log(COG_LOG_WARN, "\"%s\": %s is of points or lines, which a mesh does not draw, left out", model->id,
                      place);
        return true;
    }
    vertex_attributes attributes;
    cog_mesh_layout layout;
    cog_bytes vertices = {}, indices = {};
    bool is_right = make_indices(model, primitive, place, &indices) &&
                    gather_attributes(model, primitive, place, &attributes);
    if (is_right) {
        const bool has_tangents_to_make = reserve_tangents(&model->file, primitive, &attributes);
        is_right = interleave_vertices(model, place, &attributes, &layout, &vertices) &&
                   (!has_tangents_to_make || add_tangents(model, place, &attributes, &vertices, indices));
    }
    if (is_right)
        scene_api->mesh_create((cog_resource){get_primitive_mesh(model, mesh, index).id}, layout, vertices, indices);
    core_api->free((void *)vertices.ptr);
    core_api->free((void *)indices.ptr);
    return is_right;
}

static bool create_meshes(model *model) {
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

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

// What an entity shows of a mesh: one primitive. No mesh for one of points or lines.
typedef struct shown_primitive {
    cog_mesh mesh;
    cog_material material;
} shown_primitive;

static shown_primitive get_shown(const model *model, uint32_t mesh, uint32_t index) {
    const gltf_primitive *primitive = &model->file.primitives[model->file.meshes[mesh].first_primitive + index];
    if (!gltf_has_triangles(primitive)) return (shown_primitive){};
    return (shown_primitive){get_primitive_mesh(model, mesh, index), get_material(model, primitive->material)};
}

// Records an entity below parent, {0} for the root, with the mesh and material of shown where it has them.
static cog_entity record_entity(cog_command_buffer buffer, cog_entity parent, const cog_transform *transform,
                                shown_primitive shown, const char *name) {
    const cog_node node = {.parent = parent};
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->mesh_component(), scene_api->material_component()};
    const void *const values[] = {&node, transform, &shown.mesh, &shown.material};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, shown.mesh.id ? 4 : 2, &entity);
    if (name) ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

// Records the entity of the node at index, with all it has but the children made for its mesh's primitives.
static cog_entity record_node(const model *model, cog_command_buffer buffer, cog_entity parent, uint32_t index) {
    const gltf_node *node = &model->file.nodes[index];
    const cog_transform transform = {node->position, node->rotation, node->scale};
    const char *name = gltf_copy_text(&model->file, node->name);
    shown_primitive shown = {};
    if (node->mesh != GLTF_NONE && model->file.meshes[node->mesh].primitive_count == 1)
        shown = get_shown(model, node->mesh, 0);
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

// Records a child of the node at index, named after its material, for each primitive shown of a mesh of several.
static void record_primitives(const model *model, cog_command_buffer buffer, uint32_t index) {
    const gltf_file *file = &model->file;
    const uint32_t mesh = file->nodes[index].mesh;
    if (mesh == GLTF_NONE || file->meshes[mesh].primitive_count < 2) return;
    for (uint32_t i = 0; i < file->meshes[mesh].primitive_count; i++) {
        const shown_primitive shown = get_shown(model, mesh, i);
        if (!shown.mesh.id) continue;
        const uint32_t material = file->primitives[file->meshes[mesh].first_primitive + i].material;
        const char *name = material == GLTF_NONE ? nullptr : gltf_copy_text(file, file->materials[material].name);
        record_entity(buffer, model->entities[index], &unmoved, shown, name);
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
    if (file->top_count != 1) root = record_entity(buffer, (cog_entity){}, &unmoved, (shown_primitive){}, nullptr);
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
