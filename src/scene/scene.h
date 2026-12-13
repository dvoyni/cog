// scene's private header: its attachment kinds' tables and what each kind offers the rest of scene (architecture.md,
// Scene).

#ifndef COG_SCENE_H
#define COG_SCENE_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// Attachments. Each kind keeps its records in a table of its own per scene, packed: removing a record moves the last
// into its place. A node holds a bit per kind it carries and the index of its record in that kind's table. Adding a
// kind is a new entry here and its record's size in scene.c.
typedef enum cog_scene_kind {
    COG_SCENE_CAMERA,   // a cog_camera
    COG_SCENE_MESH,     // a cog_mesh
    COG_SCENE_MATERIAL, // a cog_material
    COG_SCENE_KIND_COUNT,
} cog_scene_kind;

typedef struct cog_scene_table {
    unsigned char *records; // count records of the kind's size, packed
    cog_node *nodes;        // each record's node
    uint32_t count, capacity;
} cog_scene_table;

// Each of these is a node or scene call, named call in its messages. Handle 0 does nothing silently. A stale handle, or
// a call from a background job's item, does nothing and fails call.

// node's record of kind, added zero-filled if it had none. NULL if node cannot be used.
void *cog_scene_attach(cog_node node, cog_scene_kind kind, const char *call);

// Removes node's record of kind, if it has one.
void cog_scene_detach(cog_node node, cog_scene_kind kind, const char *call);

// node's record of kind: NULL if it has none or cannot be used.
void *cog_scene_get_record(cog_node node, cog_scene_kind kind, const char *call);

// scene's table of kind, NULL if scene cannot be used.
const cog_scene_table *cog_scene_get_table(cog_scene scene, cog_scene_kind kind, const char *call);

// Whether a view whose layers are layers, 0 meaning 1, draws node: node and every node above it are visible, and its
// layers share a bit with layers. False, silently, for a node that cannot be used. Render calls it, so it never logs.
bool cog_scene_node_drawn(cog_node node, uint32_t layers);

// How many world transforms have been computed so far, across every scene: for tests, which see a read of an unchanged
// node compute none.
uint64_t cog_scene_world_transforms_computed(void);

// Cameras.

// camera's projection over a whole target of width by height pixels: its defaults applied, and orthographic height 0
// the target's height, so one unit is one pixel.
cog_mat4 cog_scene_camera_projection(const cog_camera *camera, float width, float height);

// Scene's embedded resources (api.md, Resources): "cog:shaders/unlit" and "cog:meshes/quad", made once, by the first
// scene call that may need them: a scene's create, a mesh's get, or a material's create or get. "cog:wgsl/scene"
// is registered before main().
COG_THREADSAFE void cog_scene_embed(void);

// Meshes (api.md, scene; architecture.md, Scene, Meshes): a resource holding one vertex buffer and, when indexed, one
// index buffer, each part of it, made on the main thread; it turns READY once they are.

// What drawing reads of a ready mesh.
typedef struct cog_scene_mesh {
    cog_mesh_layout layout;
    uint32_t offsets[16]; // each location's, implied by the layout
    uint32_t stride;
    uint32_t vertex_count, index_count; // index_count 0: not indexed
    cog_gfx_buffer vertices, indices;   // indices 0: not indexed
} cog_scene_mesh;

// A ready mesh, NULL while it is not ready and for 0, silently, and for a stale handle, failing call. The main
// thread's: it stays valid until the frame ends.
const cog_scene_mesh *cog_scene_mesh_ready(cog_mesh mesh, const char *call);

// Materials (api.md, scene; architecture.md, Scene, Materials): a resource holding a shader and its render state; it
// turns READY with its shader, and FAILED with it.

// The pipeline that draws mesh with material in the pass named pass into a colour target of format color, made the
// first time it is asked for and kept with the material, and the material's instance size in *instance_size. 0 while
// the material is not ready, for 0 silently and a stale handle failing call, and where the material is skipped in the
// pass: its shader lacks the pass's entry points, or reads a location mesh does not have, which is logged once. The
// render callback's.
cog_gfx_pipeline cog_scene_material_pipeline(cog_material material, const char *pass, const cog_scene_mesh *mesh,
                                             cog_gfx_format color, uint32_t *instance_size, const char *call);

#endif // COG_SCENE_H
