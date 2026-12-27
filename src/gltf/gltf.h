// The loader of glTF models' private header: a file's structure, which structure.c reads and checks, over the JSON
// reader, cog's math and libc alone, so that cogtool reads a model by the same code (architecture.md, Models).
//
// The structure is plain data: arrays in the file's order, each naming another's item by its index. Once gltf_open has
// given true, every index is within its array and every accessor within its view, and that within its buffer, so what
// reads the data checks nothing but the data itself. A buffer's own bytes come later, by gltf_set_buffer.

#ifndef COG_GLTF_H
#define COG_GLTF_H

#include "cog/json.h"
#include "cog/math.h"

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

typedef struct gltf_material {
    cog_json_string name; // ptr NULL for none
} gltf_material;

typedef struct gltf_mesh {
    uint32_t first_primitive, primitive_count; // among the file's primitives
} gltf_mesh;

// Some of the file's nodes, one after another among its node_indices.
typedef struct gltf_node_list {
    uint32_t first, count;
} gltf_node_list;

typedef struct gltf_node {
    cog_json_string name; // ptr NULL for none
    uint32_t mesh;        // GLTF_NONE for none
    uint32_t parent;      // GLTF_NONE for a top node, one whose parent the scene leaves out among them
    gltf_node_list children;
    cog_vec3 position;
    cog_quat rotation;
    cog_vec3 scale;
    bool is_skewed; // its matrix is no position, rotation and scale, and these are the nearest
    bool is_hidden;
} gltf_node;

typedef struct gltf_scene {
    cog_json_string name; // ptr NULL for none
    gltf_node_list nodes;
} gltf_scene;

typedef struct gltf_file {
    gltf_memory memory;
    cog_bytes json;
    cog_bytes packed; // the buffer inside a .glb; ptr NULL for none
    gltf_buffer *buffers;
    gltf_view *views;
    gltf_accessor *accessors;
    gltf_primitive *primitives; // every mesh's, one mesh's after another's
    gltf_mesh *meshes;
    gltf_material *materials;
    gltf_node *nodes;
    gltf_scene *scenes;
    uint32_t *node_indices; // what every node's list and every scene's point into
    uint32_t buffer_count, view_count, accessor_count, primitive_count, mesh_count, material_count, node_count,
        scene_count, node_index_count;
    uint32_t scene;      // the one the model is made of; GLTF_NONE where the file has none
    uint32_t *tree;      // the nodes the model is made of, in tree order: each before those below it
    uint32_t tree_count;
    uint32_t top_count;  // how many of them are top nodes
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

// Gives the buffer at index its bytes, which stay valid for as long as file is used. False with file->problem where
// they are fewer than the file says.
bool gltf_set_buffer(gltf_file *file, uint32_t index, cog_bytes bytes);

// A copy of a string of the file's in its memory, its escapes read, terminated: NULL for none, and for one that no such
// text holds.
char *gltf_copy_text(const gltf_file *file, cog_json_string string);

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
