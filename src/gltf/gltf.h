// The loader of glTF models' private header: a file's structure, which structure.c reads and checks, over the JSON
// reader, cog's math and libc alone, so that cogtool reads a model by the same code (architecture.md, Models), then
// the skeletons that skeletons.c finds in it, and last, what meshopt.c does with meshoptimizer.
//
// The structure is plain data: arrays in the file's order, each naming another's item by its index. Once gltf_open has
// given true, every index is within its array and every accessor within its view, and that within its buffer, so what
// reads the data checks nothing but the data itself. The bytes come later: a buffer's by gltf_set_buffer, and then a
// packed view's from gltf_unpack_view.

#ifndef COG_GLTF_H
#define COG_GLTF_H

#include "cog/json.h"
#include "cog/math.h"

#include <math.h>
#include <string.h>

#define GLTF_NONE UINT32_MAX   // the index of nothing: what the file leaves out
#define GLTF_PROBLEM_SIZE 256
#define GLTF_LARGEST_BUFFER (256u << 20) // bytes of WebGPU's largest buffer, so a mesh's data is never more
#define GLTF_MOST_DATA (1u << 30) // bytes of a model's meshes, its unpacked views or its keys, which few bytes ask for
#define GLTF_MOST_CURVE_STEPS 32 // keys that one of a curve's and the way to the next become

// A box that no point is added to yet: that of the points added to it is theirs alone.
static inline cog_box gltf_make_empty_box(void) {
    return (cog_box){{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
}

static inline void gltf_add_to_box(cog_box *box, cog_vec3 point) {
    if (point.x < box->min.x) box->min.x = point.x;
    if (point.y < box->min.y) box->min.y = point.y;
    if (point.z < box->min.z) box->min.z = point.z;
    if (point.x > box->max.x) box->max.x = point.x;
    if (point.y > box->max.y) box->max.y = point.y;
    if (point.z > box->max.z) box->max.z = point.z;
}

static inline float gltf_measure_determinant(const cog_mat4 *matrix) {
    const float *m = matrix->m;
    return cog_vec3_dot(cog_vec3_cross((cog_vec3){m[0], m[1], m[2]}, (cog_vec3){m[4], m[5], m[6]}),
                        (cog_vec3){m[8], m[9], m[10]});
}

// Where a structure's memory comes from. alloc never gives NULL, and what it gave stays for as long as the structure is
// used, whose owner frees it all at once.
typedef struct gltf_memory {
    void *(*alloc)(void *payload, size_t size);
    void *payload;
} gltf_memory;

typedef struct gltf_buffer {
    cog_json_string uri; // ptr NULL for the one packed in a .glb
    uint64_t size;       // as the file says
    const uint8_t *bytes; // at least size of them; NULL until gltf_set_buffer
    // False for one that needs no bytes: no view lies in it, as in packed views' fallback, or none of a clip's, once
    // gltf_note_clip_views_alone has been called.
    bool is_read;
} gltf_buffer;

// How a view's bytes are packed, by the modes of EXT_meshopt_compression and KHR_meshopt_compression, which cog reads
// alike: each may use what the other alone describes.
typedef enum gltf_packing {
    GLTF_NOT_PACKED,
    GLTF_PACKED_ATTRIBUTES,
    GLTF_PACKED_TRIANGLES,
    GLTF_PACKED_INDICES
} gltf_packing;

// What is undone to a packed view's elements once they are unpacked.
typedef enum gltf_filter { GLTF_NO_FILTER, GLTF_OCTAHEDRAL, GLTF_QUATERNION, GLTF_EXPONENTIAL, GLTF_COLOR } gltf_filter;

typedef struct gltf_view {
    uint32_t buffer; // where its bytes lie, packed or not
    uint64_t offset;
    uint64_t size;   // of its bytes, once unpacked
    uint64_t stride; // 0 for elements one right after another
    gltf_packing packing;
    // Of a packed one alone:
    gltf_filter filter;
    uint64_t packed_size;
    uint64_t element_size;
    uint32_t element_count;
    bool is_used;            // by a mesh, a skin, an image or a motion made of the file, and so to be unpacked
    const uint8_t *unpacked; // size bytes; NULL until whoever unpacks it sets it
} gltf_view;

// The kind of an accessor's components, by glTF's own numbers.
typedef enum gltf_component {
    GLTF_INT8 = 5120,
    GLTF_UINT8 = 5121,
    GLTF_INT16 = 5122,
    GLTF_UINT16 = 5123,
    GLTF_UINT32 = 5125,
    GLTF_FLOAT = 5126
} gltf_component;

// The elements of a sparse accessor that differ from those in its view: the number of each, then its value.
typedef struct gltf_sparse {
    uint32_t count;      // 0 for an accessor that is not sparse
    uint32_t index_view, value_view;
    uint64_t index_offset, value_offset; // in their views
    gltf_component index_component;
} gltf_sparse;

typedef struct gltf_accessor {
    uint32_t view; // GLTF_NONE for zeros
    uint32_t count;
    uint64_t offset;         // in the view
    gltf_component component;
    uint32_t component_count; // of one element: 3 for a VEC3
    bool is_normalized;       // whole numbers that stand for 0 to 1, or -1 to 1
    bool is_matrix;
    gltf_sparse sparse;
} gltf_accessor;

typedef struct gltf_attribute {
    const char *name; // "POSITION", or "_WIND" of the artist's own
    uint32_t accessor;
} gltf_attribute;

// How a primitive's vertices are joined, by glTF's own numbers.
typedef enum gltf_mode {
    GLTF_POINTS,
    GLTF_LINES,
    GLTF_LINE_LOOP,
    GLTF_LINE_STRIP,
    GLTF_TRIANGLES,
    GLTF_TRIANGLE_STRIP,
    GLTF_TRIANGLE_FAN
} gltf_mode;

// Some of the items of one of the file's arrays, one after another.
typedef struct gltf_run {
    uint32_t first, count;
} gltf_run;

// A primitive's morph target: how far it moves each vertex, which are as many as the primitive's. What else of a vertex
// the file has it move is not kept.
typedef struct gltf_target {
    uint32_t positions, normals; // accessors of a VEC3; GLTF_NONE for none
} gltf_target;

typedef struct gltf_primitive {
    uint32_t positions, indices; // accessors; indices GLTF_NONE for none
    uint32_t material;           // GLTF_NONE for none
    uint32_t joints, weights;    // accessors, by which it is bent; both GLTF_NONE unless a shader can read both
    uint32_t first_attribute, attribute_count; // among the file's attributes, POSITION too, all of as many elements
    gltf_run targets;            // among the file's targets
    gltf_mode mode;
} gltf_primitive;

// Whether a mesh of cog's is made of a primitive: not of points or lines.
static inline bool gltf_has_triangles(const gltf_primitive *primitive) {
    return primitive->mode >= GLTF_TRIANGLES;
}

// How many whole triangles a primitive that has them is made of by corner_count indices, or vertices where it has none.
static inline uint32_t gltf_count_triangles(const gltf_primitive *primitive, uint32_t corner_count) {
    return primitive->mode == GLTF_TRIANGLES ? corner_count / 3 : corner_count < 3 ? 0 : corner_count - 2;
}

typedef struct gltf_mesh {
    uint32_t first_primitive, primitive_count; // among the file's primitives
    uint64_t name_size; // bytes of the names of its primitives' materials, one after another
    bool has_joints;    // some primitive of triangles is bent
    gltf_run target_names; // of its extras, else of its first primitive's, among the file's target_names
    gltf_run weights;      // its targets', among the file's weights
    uint32_t target_count; // the most that a primitive of its has, one of points or lines too
    uint64_t target_name_size; // bytes of target_names
} gltf_mesh;

// Some of the file's nodes, one after another among its node_indices.
typedef struct gltf_node_list {
    uint32_t first, count;
} gltf_node_list;

// What ties the vertices of a mesh to the nodes that bend it.
typedef struct gltf_skin {
    gltf_node_list joints;  // in the order the vertices count them
    uint32_t inverse_binds; // an accessor of a matrix for each, or more; GLTF_NONE where they move nothing
    const cog_mat4 *binds;  // a matrix for each, in the accessor's place, once gltf_join_skins read them; else NULL
    bool is_left_out;       // only levels of detail had it, whose objects are gone; it then has no joint
} gltf_skin;

// How what a channel moves gets from one key to the next: at once, in a line, or along the curve that the tangents at
// both give, each key being its value between the one it comes in by and the one it leaves by.
typedef enum gltf_interpolation { GLTF_LINEAR, GLTF_STEP, GLTF_CUBIC } gltf_interpolation;

typedef struct gltf_clip_sampler {
    uint32_t times, values; // accessors
    gltf_interpolation interpolation;
} gltf_clip_sampler;

// What of its node a channel moves: where it stands, or the weights of its mesh's morph targets, a number for each of
// them at each key.
typedef enum gltf_channel_kind { GLTF_TURN, GLTF_MOVE, GLTF_SCALE, GLTF_WEIGHTS } gltf_channel_kind;

typedef struct gltf_channel {
    uint32_t number; // among the clip's in the file
    uint32_t node;
    uint32_t sampler; // among the file's clip_samplers, with floats' times and as many values of its kind
    gltf_channel_kind kind;
    // For GLTF_WEIGHTS alone, its node's; GLTF_NONE where that has none, or no targets, and then the values may be of
    // any count.
    uint32_t mesh;
} gltf_channel;

// An animation of the file's. Its channels are those that move a node, whose list is what the clip moves.
typedef struct gltf_clip {
    cog_json_string name; // ptr NULL for none
    uint32_t first_channel, channel_count; // among the file's channels
    uint32_t first_sampler, sampler_count; // among its clip_samplers
    bool has_pointers; // channels by KHR_animation_pointer, which are not kept
} gltf_clip;

// An image, a file beside the model or bytes inside it (gltf_is_image_inside).
typedef struct gltf_image {
    cog_json_string uri; // ptr NULL for none
    uint32_t view;       // GLTF_NONE for none
    uint32_t slots;      // a bit, 1 << gltf_slot, for each that a material of the file uses it in; 0 for an unused one
} gltf_image;

// How a texture repeats past its edges, by glTF's own numbers.
typedef enum gltf_wrap { GLTF_REPEAT = 10497, GLTF_CLAMP = 33071, GLTF_MIRROR = 33648 } gltf_wrap;

typedef struct gltf_sampler {
    gltf_wrap wrap_u, wrap_v;
    bool is_nearest; // its magnification filter
} gltf_sampler;

typedef struct gltf_texture {
    uint32_t image;   // GLTF_NONE for none that cog reads
    uint32_t sampler; // GLTF_NONE for the specification's default: linear, repeating
} gltf_texture;

// What a material uses a texture for.
typedef enum gltf_slot {
    GLTF_BASE_COLOR,
    GLTF_METALLIC_ROUGHNESS,
    GLTF_NORMAL,
    GLTF_EMISSIVE,
    GLTF_OCCLUSION,
    GLTF_SLOT_COUNT
} gltf_slot;

// The slots whose images hold data, and are linear; the others' are colour, as is one inside the file that both use.
#define GLTF_DATA_SLOTS (1u << GLTF_METALLIC_ROUGHNESS | 1u << GLTF_NORMAL | 1u << GLTF_OCCLUSION)

// Where on a mesh a texture lies: one of its sets of UVs, and KHR_texture_transform's move of them.
typedef struct gltf_coordinates {
    uint32_t uv_set; // 1 for TEXCOORD_1
    float offset[2];
    float rotation; // in radians, counter-clockwise on the image
    float scale[2];
} gltf_coordinates;

typedef enum gltf_alpha_mode { GLTF_OPAQUE, GLTF_MASK, GLTF_BLEND } gltf_alpha_mode;

// A material's numbers, the specification's default where the file leaves one out, and its textures. Colours are
// linear.
typedef struct gltf_material {
    cog_json_string name; // ptr NULL for none
    float base_color[4];
    float emissive[3]; // times KHR_materials_emissive_strength's
    float metallic, roughness;
    float normal_scale, occlusion_strength;
    float alpha_cutoff; // for GLTF_MASK alone
    float transmission; // KHR_materials_transmission's factor, 0 to 1, whatever texture and metal keep it to a part
    bool has_transmission_texture;
    bool is_scattering; // KHR_materials_scatter: what gets into it is spread there, as in wax
    gltf_alpha_mode alpha_mode;
    bool is_double_sided;
    bool is_unlit; // KHR_materials_unlit
    // Each slot's texture. GLTF_NONE for none, and for one that is not drawn with: a normal scale's or an occlusion
    // strength's of 0, an unlit material's but for its base colour, and one of misplaced_slots.
    uint32_t textures[GLTF_SLOT_COUNT];
    gltf_coordinates coordinates; // of them all: the base colour's, else its first texture's
    uint32_t misplaced_slots;     // a bit, 1 << gltf_slot, for each whose texture needs others, and is left out
    // What the three above are chosen from: an unlit material's other textures too, and those of misplaced_slots.
    uint32_t all_textures[GLTF_SLOT_COUNT];
    gltf_coordinates all_coordinates[GLTF_SLOT_COUNT];
} gltf_material;

// A light's kind. One that the extension does not have is no light.
typedef enum gltf_light_type { GLTF_NO_LIGHT, GLTF_DIRECTIONAL, GLTF_POINT, GLTF_SPOT } gltf_light_type;

// A light of KHR_lights_punctual, the extension's default where the file leaves a number out.
typedef struct gltf_light {
    gltf_light_type type;
    float color[3];  // linear
    float intensity; // in the file's own units: lux for a directional one, candela for the others
    float range;     // 0 for none
    float inner_angle, outer_angle; // a spot's, half-angles in radians
} gltf_light;

typedef struct gltf_camera {
    bool is_orthographic;
    float fov_y;               // a perspective one's, radians
    float half_height;         // an orthographic one's, ymag
    float near_plane, far_plane; // far_plane 0 for none
} gltf_camera;

typedef struct gltf_node {
    cog_json_string name; // ptr NULL for none
    uint32_t mesh, skin, light, camera; // GLTF_NONE for none
    uint32_t parent;      // GLTF_NONE for a top node, one whose parent the scene leaves out among them
    gltf_node_list children;
    gltf_run weights;     // its mesh's targets', among the file's weights; of none where it has the mesh's own
    cog_vec3 position;
    cog_quat rotation;
    cog_vec3 scale;
    cog_bytes extras; // its custom properties' JSON, any value, checked; ptr NULL for none
    bool is_skewed; // its matrix is no position, rotation and scale, and these are the nearest
    bool is_hidden;
} gltf_node;

typedef struct gltf_scene {
    cog_json_string name; // ptr NULL for none
    gltf_node_list nodes;
} gltf_scene;

// What cog does with an extension.
typedef enum gltf_extension_support {
    GLTF_UNREAD, // nothing, so a file that requires it fails
    GLTF_EFFECT, // nothing, but it is a material's, without which a file that requires it is loaded
    GLTF_READ
} gltf_extension_support;

typedef struct gltf_file {
    gltf_memory memory;
    cog_bytes json;
    cog_bytes packed; // the buffer inside a .glb; ptr NULL for none
    gltf_buffer *buffers;
    gltf_view *views;
    gltf_accessor *accessors;
    gltf_attribute *attributes; // every primitive's, one primitive's after another's
    gltf_primitive *primitives; // every mesh's, one mesh's after another's
    gltf_mesh *meshes;
    gltf_target *targets;          // every primitive's, one primitive's after another's
    cog_json_string *target_names; // every mesh's and primitive's, in its targets' order; ptr NULL for what is no text
    float *weights;                // every mesh's and node's, in its targets' order
    cog_json_string unread_target_attribute; // the first that a target moves and cog does not; ptr NULL for none
    gltf_image *images;
    gltf_sampler *samplers;
    gltf_texture *textures;
    gltf_material *materials;
    gltf_light *lights;
    gltf_camera *cameras;
    gltf_skin *skins;
    gltf_node *nodes;
    gltf_clip_sampler *clip_samplers; // every clip's, one clip's after another's
    gltf_channel *channels;           // every clip's too
    gltf_clip *clips;
    cog_json_string *used_extensions, *required_extensions; // the latter those it cannot be read without
    gltf_scene *scenes;
    uint32_t *node_indices; // what every node's list and every scene's point into
    uint32_t buffer_count, view_count, accessor_count, attribute_count, primitive_count, mesh_count, image_count,
        sampler_count, texture_count, material_count, light_count, camera_count, skin_count, node_count,
        target_count, target_name_count, weight_count, clip_sampler_count, channel_count, clip_count,
        used_extension_count, required_extension_count, scene_count, node_index_count;
    uint32_t scene;      // the one the model is made of; GLTF_NONE where the file has none
    uint32_t *tree;      // the nodes the model is made of, in tree order: each before those below it
    uint32_t tree_count;
    uint32_t top_count;  // how many of them are top nodes
    char problem[GLTF_PROBLEM_SIZE]; // the first thing wrong, naming its place; "" while nothing is
} gltf_file;

// An accessor's elements where they lie, for whoever reads them: nothing says that they are aligned.
typedef struct gltf_element_array {
    const uint8_t *at;
    size_t stride; // 0 where they are all the one at at
    uint32_t count;
} gltf_element_array;

// Reads a .glb's or a .gltf's structure, told apart by the first bytes, into file, and checks it. bytes stay valid for
// as long as file is used. False with file->problem where it cannot be used.
bool gltf_open(gltf_file *file, cog_bytes bytes, gltf_memory memory);

gltf_extension_support gltf_get_extension_support(cog_json_string name);

// The specification's default material, that of a primitive which names none: white, fully metallic and rough.
gltf_material gltf_make_default_material(void);

// Chooses which of all its textures a material is drawn with, those of slots, a bit each, and their coordinates, and
// leaves out those that need others. gltf_open does so for lit and unlit: this is for another shader.
void gltf_choose_textures(gltf_material *material, uint32_t slots);

// The image that a material is drawn with in a slot; GLTF_NONE for none.
uint32_t gltf_get_slot_image(const gltf_file *file, const gltf_material *material, gltf_slot slot);

// Notes on each image the slots that the file's materials now use it in, and that its view is used, as gltf_open does:
// for whoever has chosen their textures anew.
void gltf_note_slots(gltf_file *file);

// Notes that the views of what the first count of a primitive's targets move are used, or of all where they are fewer,
// for whoever makes its mesh with them.
void gltf_note_target_views(gltf_file *file, const gltf_primitive *primitive, uint32_t count);

// Notes that the views of the clip at index are used, for whoever makes a motion of it.
void gltf_note_clip_views(gltf_file *file, uint32_t index);

// Notes that the views of the file's clips are used and no others, and that the buffers with none of them are not read:
// for whoever makes nothing but motions of the file, before any buffer has its bytes.
void gltf_note_clip_views_alone(gltf_file *file);

// Gives the buffer at index its bytes, which stay valid for as long as file is used. False with file->problem where
// they are fewer than the file says.
bool gltf_set_buffer(gltf_file *file, uint32_t index, cog_bytes bytes);

// The bytes of the view at index, its buffer having its own, and a packed one's unpacked set.
cog_bytes gltf_get_view_bytes(const gltf_file *file, uint32_t index);

// A copy of a string of the file's in its memory, its escapes read, terminated: NULL for none, and for one that no such
// text holds.
char *gltf_copy_text(const gltf_file *file, cog_json_string string);

// Whether an image is inside the file, in a view or its uri, rather than a file that its uri names. One with neither is
// not.
bool gltf_is_image_inside(const gltf_image *image);

// Whether a uri holds its data itself, "data:...", rather than naming a file.
bool gltf_is_data_uri(cog_json_string uri);

// The bytes a data: uri holds in base64, in file's memory; ptr NULL where it does not.
cog_bytes gltf_decode_data_uri(const gltf_file *file, cog_json_string uri);

// The path of the file that a uri names beside the model of that id, in file's memory: %20 and its like decoded, . and
// .. folded. NULL, with a phrase in problem, for one that names no file of the game's.
const char *gltf_make_path(const gltf_file *file, const char *id, cog_json_string uri, const char **problem);

// Reads the elements of the accessor at index, its buffers having their bytes, into elements: where they lie, but for a
// sparse one's, a copy in file's memory. False where a sparse one changes an element past its last, with what is
// wrong in problem, which has room for GLTF_PROBLEM_SIZE bytes. It changes nothing of file, so threads may each read an
// accessor where the memory's alloc may be called from them.
bool gltf_read_elements(const gltf_file *file, uint32_t index, gltf_element_array *elements, char *problem);

// Reads the elements of the accessor at index, sparse ones too, as the floats that they stand for, into floats, which
// has room for all their components. False as gltf_read_elements, and threads may call it as that.
bool gltf_read_floats(const gltf_file *file, uint32_t index, float *floats, char *problem);

// Reads the inverse bind matrices of a skin's joints, those that move nothing where it has none, into binds, which has
// room for them. False as gltf_read_elements, and threads may call it as that.
bool gltf_read_binds(const gltf_file *file, const gltf_skin *skin, cog_mat4 *binds, char *problem);

// Orders texts by their bytes, as qsort asks.
static inline int gltf_compare_strings(cog_json_string a, cog_json_string b) {
    const size_t shorter = a.size < b.size ? a.size : b.size;
    const int order = shorter ? memcmp(a.ptr, b.ptr, shorter) : 0;
    return order ? order : (a.size > b.size) - (a.size < b.size);
}

// The skin that a node has its mesh bent by; GLTF_NONE for none.
static inline uint32_t gltf_get_mesh_skin(const gltf_file *file, const gltf_node *node) {
    return node->mesh != GLTF_NONE && file->meshes[node->mesh].has_joints ? node->skin : GLTF_NONE;
}

// How many numbers a key of the channel has, a curve's without its tangents; 0 for weights of no targets.
static inline uint32_t gltf_count_key_numbers(const gltf_file *file, const gltf_channel *channel) {
    switch (channel->kind) {
    case GLTF_TURN: return 4;
    case GLTF_WEIGHTS: return channel->mesh == GLTF_NONE ? 0 : file->meshes[channel->mesh].target_count;
    default: return 3;
    }
}

// The bytes of one component.
uint32_t gltf_get_component_size(gltf_component component);

// The whole number at at, of a component from 0.
static inline uint32_t gltf_read_index(const uint8_t *at, gltf_component component) {
    switch (component) {
    case GLTF_UINT8: return at[0];
    case GLTF_UINT16: return at[0] | (uint32_t)at[1] << 8;
    default: return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
    }
}

// A component of a whole number, plain or normalized, as a float of the same value.
static inline float gltf_read_integer_as_float(const uint8_t *at, gltf_component component) {
    switch (component) {
    case GLTF_INT8: return (int8_t)at[0];
    case GLTF_INT16: return (int16_t)gltf_read_index(at, GLTF_UINT16);
    default: return (float)gltf_read_index(at, component);
    }
}

// The whole number that stands for 1 in a normalized component, of 8 or 16 bits.
static inline uint32_t gltf_get_normalized_one(gltf_component component) {
    const bool is_signed = component == GLTF_INT8 || component == GLTF_INT16;
    return (1u << (8 * gltf_get_component_size(component) - is_signed)) - 1;
}

// The number that a component stands for, as a shader reads it.
static inline float gltf_read_component(const uint8_t *at, gltf_component component, bool is_normalized) {
    float value;
    if (component == GLTF_FLOAT) {
        memcpy(&value, at, sizeof value);
        return value;
    }
    value = gltf_read_integer_as_float(at, component);
    if (!is_normalized) return value;
    value /= (float)gltf_get_normalized_one(component);
    return value < -1 ? -1 : value;
}

// ---- skeletons.c, for the loader alone

// Joints that move together, and the node whose entity is their character: the lowest above all of them and all the
// meshes skinned to them, but where that would be another skin's skeleton's too, or stand above it. One of meshes whose
// morph targets alone are moved has no joints.
typedef struct gltf_skeleton {
    uint32_t character; // GLTF_NONE for the root that the loader adds above several top nodes
    uint32_t first_joint, joint_count; // among gltf_skeletons' joints
    uint32_t apart_count; // how many groups of nodes that clips move it has with no clip that moves two of them
} gltf_skeleton;

// The skeletons of the nodes the model is made of, in the order of the first skin of each, then those of nodes that
// clips move alone, or whose morph targets they do. Each node is one's joint at most, those between a joint and the
// character joints too, and so a character is no other's joint. It is its own skeleton's alone where it is the file's
// one top node and a skin names it.
typedef struct gltf_skeletons {
    gltf_skeleton *items;
    uint32_t count;
    uint32_t *joints;          // nodes, one skeleton's after another's, each after the one it hangs from
    uint32_t *joint_skeletons; // by a node, the skeleton it is a joint of; GLTF_NONE for none
    uint32_t *mesh_skeletons;  // by a node, the skeleton that bends its mesh; GLTF_NONE for none
    uint32_t *skin_skeletons;  // by a skin; GLTF_NONE for one left out: with no joint, or one outside the model
    bool *has_entity; // by a node, whether it is a joint that keeps its entity: one of no skin's skeleton
} gltf_skeletons;

// Finds the skeletons of a file that gltf_open has read, in the file's memory: those of its skins, and of the nodes
// that its clips move, by whether each of its channels has its node anywhere but at rest. One of weights that does is
// of a mesh that is below none of the skeletons found with every such channel told not to, and that mesh gets one.
gltf_skeletons gltf_find_skeletons(const gltf_file *file, const bool *channel_moves);

// The skin that bends a mesh's simpler level, joined to the one that bends the full mesh, which then has the joints of
// both.
typedef struct gltf_joined_skin {
    uint32_t full_skin, skin;
    // By a joint of skin, as the level's vertices count them, its number among full_skin's; NULL where each has its
    // own.
    const uint32_t *numbers;
    uint32_t joint_count; // of skin
    uint32_t most_number; // the largest of them; GLTF_NONE for skins not joined, of more joints than any real file's
    cog_mat4 to_full;     // from the space that the level is stored in to the full mesh's, by one of its joints
} gltf_joined_skin;

// Joins the skins of each of count pairs, told by their full_skin and skin, whose joints are all in the file's tree,
// sorts them, and gives in *count how many are left with each pair once. A joint of skin is the full one's by its node,
// or, where the two have no node in common, as on two armatures, by its name, and then stands at rest where its own
// node does. Any other is added after the full one's own, as is one that binds the mesh elsewhere, so that what counts
// the full one's finds them as before. matrices are those of the nodes at rest, in one space; NULL has the joints alone
// joined, and no data read. False where the data is wrong, with what is in problem.
bool gltf_join_skins(gltf_file *file, const cog_mat4 *matrices, gltf_joined_skin *pairs, uint32_t *count,
                     char *problem);

// The pair of these two among those that gltf_join_skins left; NULL for none.
const gltf_joined_skin *gltf_find_joined_skin(const gltf_joined_skin *pairs, uint32_t count, uint32_t full_skin,
                                              uint32_t skin);

// ---- meshopt.c, for the loader, skeletons.c, clips.c and mesh_levels.c alone

// Unpacks the packed view at index, its buffer having its bytes, into its size bytes at unpacked, aligned to 4. False
// where its data is damaged. It keeps and changes nothing else, so threads may each unpack a view of one file.
bool gltf_unpack_view(const gltf_file *file, uint32_t index, uint8_t *unpacked);

// Unpacks the views of the accessor at index that are packed and not unpacked yet, in file's memory. False where the
// data of one is damaged, with that in problem, which has room for GLTF_PROBLEM_SIZE bytes.
bool gltf_unpack_accessor(gltf_file *file, uint32_t index, char *problem);

// What of a vertex its tangent is made from, all as glTF has it.
typedef struct gltf_surface_point {
    float position[3], normal[3], uv[2];
} gltf_surface_point;

// How long making tangents of these takes, about, as pairs of triangles that meet at one vertex compared, and pairs of
// points looked up in one place: the sum of the squares of how many there are. The rest of it is as long as they are.
uint64_t gltf_count_tangent_pairs(const uint32_t *indices, size_t corner_count, const gltf_surface_point *points,
                                  size_t point_count);

// Makes the tangents of a list of triangles, whose bitangents' signs are w, as MikkTSpace does: one for each corner,
// since corners at one vertex may need different ones. corner_count is a multiple of 3 above 0. indices NULL for a
// point for each corner.
void gltf_make_tangents(cog_vec4 *tangents, const uint32_t *indices, size_t corner_count,
                        const gltf_surface_point *points, size_t point_count);

// Has indices name, of the vertices equal in every byte of stride, at most 256, the first alone. index_count is a
// multiple of 3, here and below.
void gltf_join_equal_vertices(uint32_t *indices, size_t index_count, const void *vertices, size_t vertex_count,
                              size_t stride);

// Sets for each vertex the first that stands where it does.
void gltf_find_first_at_place(uint32_t *firsts, const cog_vec3 *positions, size_t vertex_count);

// Whether simplifying a mesh takes a time that grows with its size alone. It does not where thousands of triangles meet
// at one place, as only a crafted file's do, since each is compared with all of them there.
bool gltf_is_quick_to_simplify(const uint32_t *indices, size_t index_count, const cog_vec3 *positions,
                               size_t vertex_count);

// A mesh to simplify, by what counts of each vertex: its place, and the attributes weighed beside it.
typedef struct gltf_simplified {
    const cog_vec3 *positions;
    const float *attributes; // attribute_count a vertex
    const float *weights;    // one an attribute, against the mesh's size as 1; 0 = not weighed
    const uint8_t *locks;    // a vertex's: GLTF_KEEPS_SEAM, or 0
    uint32_t attribute_count;
    bool keeps_even;         // its triangles are kept a little more even, which bend better
    size_t vertex_count;
} gltf_simplified;

#define GLTF_KEEPS_SEAM 2 // it keeps the seam between it and the others where it stands

// Takes triangles out of indices, as many as leave the surface within error of where it was, in the units of positions,
// and gives how many indices are left. No vertex is moved.
size_t gltf_simplify(uint32_t *indices, size_t index_count, const gltf_simplified *mesh, float error);

// Puts triangles in an order that has a GPU work out few vertices twice.
void gltf_order_triangles(uint32_t *indices, size_t index_count, size_t vertex_count);

// Sets for each vertex its place in the order in which indices first name them, UINT32_MAX for one they do not, and
// gives how many they name.
size_t gltf_order_vertices(uint32_t *places, const uint32_t *indices, size_t index_count, size_t vertex_count);

#endif // COG_GLTF_H
