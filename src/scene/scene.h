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

// Whether node can be used by call: false for 0 silently, and for a stale node or a call from a background job's item,
// failing call.
bool cog_scene_node_usable(cog_node node, const char *call);

// node's material instance data as written so far by cog_node_set_material_instance_data, from offset 0: what was
// never written reads zero, and empty for none. Bytes past its material's instance_size are kept, for render to drop.
// Empty, silently, for a node that cannot be used. Render reads it; it stays valid until a node call.
cog_bytes cog_scene_node_instance_data(cog_node node);

// Whether a view whose layers are layers, 0 meaning 1, draws node: node and every node above it are visible, and its
// layers share a bit with layers. False, silently, for a node that cannot be used. Render calls it, so it never logs.
bool cog_scene_node_drawn(cog_node node, uint32_t layers);

// How many world transforms have been computed so far, across every scene: for tests, which see a read of an unchanged
// node compute none.
uint64_t cog_scene_world_transforms_computed(void);

// Rendering (render.c): each scene's clock, ambient light and what its prepare made for the frame, kept with the scene
// from its create to its destroy.
typedef struct cog_scene_render cog_scene_render;

cog_scene_render *cog_scene_render_make(void);
void cog_scene_render_free(cog_scene_render *render);

// scene's rendering state, NULL if scene cannot be used.
cog_scene_render *cog_scene_get_render(cog_scene scene, const char *call);

// How often scenes' per-frame work has run so far, across every scene, and how often it uploaded group 0's nodes and
// instances: for tests, which see a scene prepared twice in a frame, or drawn by two pipelines, do each once.
uint64_t cog_scene_frames_prepared(void);
uint64_t cog_scene_group_0_uploads(void);

// Cameras.

// camera's projection over a whole target of width by height pixels: its defaults applied, and orthographic height 0
// the target's height, so one unit is one pixel.
cog_mat4 cog_scene_camera_projection(const cog_camera *camera, float width, float height);

// Scene's embedded resources (api.md, Resources): "cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/sprite",
// "cog:shaders/text", "cog:materials/default" and "cog:meshes/quad", made once, by the first scene call that may need
// them: a scene's create, a mesh's get, or a material's create or get. "cog:wgsl/scene", "cog:wgsl/sprite" and
// "cog:wgsl/text" are registered before main(). Until #1558 shades it, "cog:shaders/lit" is a stand-in drawing white
// as unlit does.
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

// Materials (api.md, scene; architecture.md, Scene, Materials): a resource holding a shader, its render state and its
// group 1 bindings by name; it turns READY with its shader, and FAILED with it. A node with a mesh and no material
// draws "cog:materials/default".

// cog_material_create without embedding scene's resources, failing call: for the loader of "cog:materials/default",
// which runs inside cog_scene_embed, under the lock a create's embedding would take again.
COG_THREADSAFE cog_material cog_scene_material_create(cog_resource res, const cog_material_desc *desc,
                                                      const char *call);

// material's desc as its create kept it, the render state with it, its depth_compare DEFAULT read as LESS: false for 0
// silently, for a stale handle failing call, and for one whose id still loads. What #1551 orders draws by and #1552
// makes pipelines from. The main thread's.
bool cog_scene_material_desc(cog_material material, cog_material_desc *desc, const char *call);

// The pipeline that draws mesh with material in the pass named pass into a colour target of format color, made the
// first time it is asked for and kept with the material. 0 while the material is not ready, for 0 silently and a stale handle failing call, and where the material is skipped in the
// pass: its shader lacks the pass's entry points, or reads a location mesh does not have, which is logged once. The
// render callback's.
cog_gfx_pipeline cog_scene_material_pipeline(cog_material material, const char *pass, const cog_scene_mesh *mesh,
                                             cog_gfx_format color, const char *call);

// Whether material is ready, with the instance_size its desc gave in *instance_size: false for 0 silently, and for a
// stale handle, failing call. The render callback's.
bool cog_scene_material_ready(cog_material material, uint32_t *instance_size, const char *call);

// Sets the binding named name in material's group 1 to bind, which sets one of its four members, replacing one of that
// name: for the materials scene keeps, such as each sprite material's "atlas_texture" and "atlas_sampler" (api.md,
// Resources), and what cog_material_set_binding does once it has checked its arguments. name and bind's data are
// copied. From any thread, applied on the main thread at step 2 of the next frame, or at once inside the render
// callback, as material changes are; a material destroyed first keeps nothing. Nothing for 0 silently, and for a stale
// handle, failing call. On a material whose id still loads, it is held until the id's create puts the material, then
// applied after it, in order. The name is resolved in group 1 of the shader once the shader is ready, a name it does
// not declare there logged then, once.
COG_THREADSAFE void cog_scene_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind,
                                                   const char *call);

// The material scene keeps for drawing atlas with shader, made the first time it is asked for and kept for good: alpha
// blending, instance_size bytes of instance data, and the atlas's texture, with a sampler of the atlas's filter
// clamping to its edges, bound as "atlas_texture" and "atlas_sampler". A sprite node's for its sprite's atlas, a text
// node's for its font's (architecture.md, Scene, Sprites and Text). The update's, as node calls are.
cog_material cog_scene_atlas_material(cog_gfx_atlas atlas, cog_gfx_shader shader, uint32_t instance_size,
                                      const char *call);

// Whether material is one of those cog_scene_atlas_material made, which a node's own material is not.
bool cog_scene_material_kept(cog_material material);

// Sets material's group 1 bindings into the pass begun, each at the @binding its shader declares its name at in group
// 1; one its shader does not declare there is left out. Nothing until the material is ready, for 0 silently, and for a
// stale handle, failing call. The render callback's.
void cog_scene_material_set_group_1(cog_material material, const char *call);

// Sprites (api.md, scene; architecture.md, Scene, Sprites).


// cog:wgsl/sprite's CogSprite, as WGSL lays it out: a sprite node's instance data at offset 0.
typedef struct cog_scene_sprite {
    cog_rect uv;           // on its page, 0..1
    cog_insets nine_slice; // pixels
    cog_vec2 size, pivot;
    uint32_t page, flags;
    uint32_t color; // sRGB-encoded R, G, B and linear alpha, a byte each from the lowest
    uint32_t reserved;
} cog_scene_sprite;

static_assert(sizeof(cog_scene_sprite) == COG_SPRITE_INSTANCE_SIZE);

#endif // COG_SCENE_H
