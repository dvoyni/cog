// The loader of glTF models' private header: a file's structure, which structure.c reads and checks, over the JSON
// reader and libc alone, so that cogtool reads a model by the same code (architecture.md, Models).
//
// The structure is plain data: arrays in the file's order, each naming another's item by its index. Once gltf_open has
// given true, every index is within its array and every accessor within its view, and that within its buffer, so what
// reads the data checks nothing but the data itself. A buffer's own bytes come later, by gltf_set_buffer.

#ifndef COG_GLTF_H
#define COG_GLTF_H

#include "cog/json.h"

#define GLTF_NONE UINT32_MAX   // the index of nothing: what the file leaves out
#define GLTF_PROBLEM_SIZE 256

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
} gltf_buffer;

typedef struct gltf_view {
    uint32_t buffer;
    uint64_t offset, size;
    uint64_t stride; // 0 for elements one right after another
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

typedef struct gltf_accessor {
    uint32_t view; // GLTF_NONE for none
    uint32_t count;
    uint64_t offset;         // in the view
    gltf_component component;
    uint32_t component_count; // of one element: 3 for a VEC3
} gltf_accessor;

typedef struct gltf_primitive {
    uint32_t positions, indices; // accessors; indices GLTF_NONE for none
    uint32_t material;           // GLTF_NONE for none
} gltf_primitive;

typedef struct gltf_mesh {
    uint32_t first_primitive, primitive_count; // among the file's primitives
} gltf_mesh;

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

// The slots whose images hold data, and are linear; the others' are colour.
#define GLTF_DATA_SLOTS (1u << GLTF_METALLIC_ROUGHNESS | 1u << GLTF_NORMAL | 1u << GLTF_OCCLUSION)

typedef enum gltf_alpha_mode { GLTF_OPAQUE, GLTF_MASK, GLTF_BLEND } gltf_alpha_mode;

// A material's numbers, the specification's default where the file leaves one out, and its textures. Colours are
// linear.
typedef struct gltf_material {
    float base_color[4];
    float emissive[3]; // times KHR_materials_emissive_strength's
    float metallic, roughness;
    float normal_scale, occlusion_strength;
    float alpha_cutoff; // for GLTF_MASK alone
    gltf_alpha_mode alpha_mode;
    bool is_double_sided;
    bool is_unlit; // KHR_materials_unlit
    // Each slot's texture. GLTF_NONE for none, and for one that is not drawn with: a normal scale's or an occlusion
    // strength's of 0, and an unlit material's but for its base colour.
    uint32_t textures[GLTF_SLOT_COUNT];
} gltf_material;

typedef struct gltf_node {
    uint32_t mesh; // GLTF_NONE for none
} gltf_node;

typedef struct gltf_file {
    gltf_memory memory;
    cog_bytes json;
    cog_bytes packed; // the buffer inside a .glb; ptr NULL for none
    gltf_buffer *buffers;
    gltf_view *views;
    gltf_accessor *accessors;
    gltf_primitive *primitives; // every mesh's, one mesh's after another's
    gltf_mesh *meshes;
    gltf_image *images;
    gltf_sampler *samplers;
    gltf_texture *textures;
    gltf_material *materials;
    gltf_node *nodes;
    cog_json_string *required_extensions; // those the file says it cannot be read without
    uint32_t buffer_count, view_count, accessor_count, primitive_count, mesh_count, image_count, sampler_count,
        texture_count, material_count, node_count, required_extension_count;
    char problem[GLTF_PROBLEM_SIZE]; // the first thing wrong, naming its place; "" while nothing is
} gltf_file;

// An accessor's elements where they lie, for whoever reads them: nothing says that they are aligned.
typedef struct gltf_element_array {
    const uint8_t *at;
    size_t stride;
    uint32_t count;
} gltf_element_array;

// Reads a .glb's or a .gltf's structure, told apart by the first bytes, into file, and checks it. bytes stay valid for
// as long as file is used. False with file->problem where it cannot be used.
bool gltf_open(gltf_file *file, cog_bytes bytes, gltf_memory memory);

// The specification's default material, that of a primitive which names none: white, fully metallic and rough.
gltf_material gltf_make_default_material(void);

// Gives the buffer at index its bytes, which stay valid for as long as file is used. False with file->problem where
// they are fewer than the file says.
bool gltf_set_buffer(gltf_file *file, uint32_t index, cog_bytes bytes);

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

// The elements of the accessor at index, which has a view whose buffer has its bytes.
gltf_element_array gltf_get_elements(const gltf_file *file, uint32_t index);

#endif // COG_GLTF_H
