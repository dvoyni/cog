// scene's private header: its nodes as entities, its attachment kinds' tables and what each kind offers the rest of
// scene (architecture.md, Scene).

#ifndef COG_SCENE_H
#define COG_SCENE_H

#include "gfx/gfx.h"
#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// A node's handle is its entity, its index in bits 0 to 31 and its generation in bits 32 to 63.
static inline cog_entity cog_scene_node_entity(cog_legacy_node node) {
    return (cog_entity){(uint32_t)node.id, (uint32_t)(node.id >> 32)};
}

static inline cog_legacy_node cog_scene_entity_node(cog_entity entity) {
    return (cog_legacy_node){(uint64_t)entity.generation << 32 | entity.index};
}

// node's component: a pointer into its chunk, valid until the next node call or structural change of its world; NULL,
// silently, where it lacks it or cannot be used. Render reads it, so it never logs.
const void *cog_scene_node_read(cog_legacy_node node, cog_component component);

// cog_scene_node_read for a node call, failing call for a node that cannot be used.
const void *cog_scene_node_get(cog_legacy_node node, cog_component component, const char *call);

// Sets node's component to value, adding it where node lacks it, or removes it for a NULL value, through its scene's
// own buffer, applied at once.
void cog_scene_node_write(cog_legacy_node node, cog_component component, const void *value, const char *call);

// Whether entity is alive in scene's world, with its component in *value, a pointer into its chunk valid as
// cog_entity_read's, NULL where it lacks it: false for scene 0 or an entity not alive, silently, and for a stale scene
// or a call from a background job's item, failing call. The calls on entities' first step.
bool cog_scene_entity_get(cog_scene scene, cog_entity entity, cog_component component, const void **value,
                          const char *call);

// Sets the component of entity, alive in scene's world, to value, adding it where entity lacks it, through scene's own
// buffer, applied at once.
void cog_scene_entity_put(cog_scene scene, cog_entity entity, cog_component component, const void *value);

// scene's world, {0} if scene cannot be used: silently for 0, failing call otherwise.
cog_world cog_scene_world(cog_scene scene, const char *call);

// Brings scene's world's tree up to the nodes its drains placed and removed: each update's first step.
void cog_scene_tree_settle(cog_scene scene, const char *call);

// Derives scene's world's world transforms, shown and bounds below what changed, through scene's own buffer, with
// cog_scene_derived_update: the update's step after its sprites and texts set their meshes.
void cog_scene_derive(cog_scene scene, const char *call);

// Attachments. Each kind keeps a table of its own per scene, packed, of the nodes carrying it and the record scene
// keeps for each beside the component that holds what the game gave: removing one moves the last into its place. A
// node holds a bit per kind it carries and its index in that kind's table. Adding a kind is a new entry here and its
// record's size and component in scene.c.
typedef enum cog_scene_kind {
    COG_SCENE_MESH,    // a cog_scene_node_mesh, beside COG_MESH, which a text node lacks until its text is whole
    COG_SCENE_SPRITE,  // a cog_scene_sprite_node: no component, but what sprite.c keeps for a node
    COG_SCENE_KIND_COUNT,
} cog_scene_kind;

typedef struct cog_scene_table {
    unsigned char *records; // count records of the kind's size, packed; NULL for a kind of no record
    cog_legacy_node *nodes; // each record's node
    uint32_t count, capacity;
} cog_scene_table;

// Each of these is a node or scene call, named call in its messages. Handle 0 does nothing silently. A stale handle, or
// a call from a background job's item, does nothing and fails call.

// Puts node in kind's table, its record zero-filled, unless it is there already: false if node cannot be used.
bool cog_scene_attach(cog_legacy_node node, cog_scene_kind kind, const char *call);

// Takes node out of kind's table, if it is there, removing the kind's component.
void cog_scene_detach(cog_legacy_node node, cog_scene_kind kind, const char *call);

// node's record of kind: NULL if it has none, the kind has no record, or node cannot be used.
void *cog_scene_get_record(cog_legacy_node node, cog_scene_kind kind, const char *call);

// Whether node is in kind's table; false, silently, for a node that cannot be used.
bool cog_scene_node_carries(cog_legacy_node node, cog_scene_kind kind);

// scene's table of kind, NULL if scene cannot be used.
const cog_scene_table *cog_scene_get_table(cog_scene scene, cog_scene_kind kind, const char *call);

// Whether node can be used by call: false for 0 silently, and for a stale node or a call from a background job's item,
// failing call.
bool cog_scene_node_usable(cog_legacy_node node, const char *call);

// node's material instance data as written so far by cog_legacy_node_set_material_instance_data, from offset 0: what was
// never written reads zero, and empty for none. Empty, silently, for a node that cannot be used. It stays valid until
// a node call.
cog_bytes cog_scene_node_instance_data(cog_legacy_node node);

// The queries cameras, lights and picking keep (camera.c, light.c, pick.c), made with the scene and freed with it.
typedef enum cog_scene_query {
    COG_SCENE_QUERY_CAMERAS, // COG_CAMERA, read-only
    COG_SCENE_QUERY_LIGHTS,  // COG_LIGHT and COG_WORLD_TRANSFORM, read-only
    COG_SCENE_QUERY_PICKS,   // COG_BOUNDS and COG_WORLD_TRANSFORM, read-only, and COG_VISIBILITY where there is one
    COG_SCENE_QUERY_COUNT,
} cog_scene_query;

// The legacy instance data's stand-in (scene.c): a component of cog_scene_legacy_instance_size bytes, which
// cog_legacy_node_set_material_instance_data writes the node's first bytes into, and which the mirror reads, cut to
// the size of a material's instance component, for an entity lacking that component. Registered at its first call.
constexpr uint32_t cog_scene_legacy_instance_size = 128;
cog_component cog_scene_legacy_instance(void);

// A component of size bytes for legacy materials to name as their instance component, such as the sprite and text
// materials' and v0.1.0 tests', registered at the first call for size, until the node API goes.
cog_component cog_scene_legacy_instance_component(uint32_t size);

// scene's world, {0} if scene cannot be used.
cog_world cog_scene_get_world(cog_scene scene, const char *call);

// scene's query of which, {0} if scene cannot be used.
cog_query cog_scene_get_query(cog_scene scene, cog_scene_query which, const char *call);

static inline bool cog_scene_same_entity(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// Derivation (transform.c; architecture.md, Scene, Transforms and visibility): the queries a scene keeps to derive
// cog_world_transform, with shown, and cog_bounds below what changed, made with the scene and freed with it.
typedef struct cog_scene_derived cog_scene_derived;

cog_scene_derived *cog_scene_derived_make(cog_world world);
void cog_scene_derived_free(cog_scene_derived *derived);

// The update's derivation, after its tree is settled and its meshes set: gives cog_world_transform to each entity with
// cog_transform and cog_bounds to each of those whose mesh is ready, takes them from those that no longer qualify,
// through buffer, applied at once, then computes them top down for the entities in the chunks whose cog_transform,
// cog_node or cog_visibility were stamped since its last call, and their subtrees, and the bounds of those whose mesh
// changed, or of every one where a mesh's bounds or a flipbook's frames changed since.
void cog_scene_derived_update(cog_scene_derived *derived, cog_command_buffer buffer);

// Tells every scene's next derivation that a mesh's bounds or a flipbook's frames changed outside it, so each entity's
// bounds are derived again. Any thread.
void cog_scene_bounds_changed(void);

// A ready mesh's bounds in *bounds: false, silently, while it is not ready, and for 0 or a stale handle.
bool cog_scene_mesh_bounds(cog_mesh mesh, cog_box *bounds);

// The axis-aligned box around box's eight corners under m, computed by Arvo's method.
static inline cog_box cog_scene_box_transform(cog_box box, cog_mat4 m) {
    const float min[3] = {box.min.x, box.min.y, box.min.z}, max[3] = {box.max.x, box.max.y, box.max.z};
    float lo[3], hi[3];
    for (int i = 0; i < 3; i++) {
        lo[i] = hi[i] = m.m[12 + i];
        for (int j = 0; j < 3; j++) {
            float a = m.m[j * 4 + i] * min[j], b = m.m[j * 4 + i] * max[j];
            lo[i] += a < b ? a : b;
            hi[i] += a < b ? b : a;
        }
    }
    return (cog_box){{lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}};
}

// A view's frustum: its six planes, each a normal pointing inwards, of unit length, and its offset.
typedef struct cog_scene_frustum {
    float planes[6][4];
} cog_scene_frustum;

// The frustum of view_projection, whose clip space has depth 0 to 1.
cog_scene_frustum cog_scene_frustum_of(cog_mat4 view_projection);

// Whether a sphere at center of radius reaches f: it lies on no plane's outer side.
bool cog_scene_frustum_reaches_sphere(const cog_scene_frustum *f, cog_vec3 center, float radius);

// Whether box reaches f: it lies wholly on no plane's outer side. A box crossing an edge reaches it.
bool cog_scene_frustum_reaches_box(const cog_scene_frustum *f, cog_box box);

// Rendering (render.c): each scene's clock, ambient light and what its prepare made for the frame, kept with the scene
// from its create to its destroy.
typedef struct cog_scene_render cog_scene_render;

cog_scene_render *cog_scene_render_make(cog_world world);
void cog_scene_render_free(cog_scene_render *render);

// The default render, the loop's when the game sets no render callback (architecture.md, Main loop): every live scene
// through the forward pipeline into target, in the order they were created.
void cog_scene_render_default(cog_gfx_texture target);

// scene's rendering state, NULL if scene cannot be used.
cog_scene_render *cog_scene_get_render(cog_scene scene, const char *call);

// How often scenes' per-frame work has run so far, across every scene, and how often group 0 was uploaded, once per
// view a frame draws: for tests, which see a scene prepared twice in a frame, or drawn by two pipelines through one
// camera, do each once.
uint64_t cog_scene_frames_prepared(void);
uint64_t cog_scene_group_0_uploads(void);

// The inspection hook (spec-v0.1.0.md, Testing Decisions): what each cog_scene_draw of the last frame that drew
// anything gave gfx. Kept only while cog_scene_inspect is on, so it costs nothing unread. For tests; the main thread's,
// read between renders.
typedef struct cog_scene_inspected_draw {
    cog_mesh mesh;
    cog_material material;
    cog_gfx_pipeline pipeline; // the material's for the pass, its mesh's layout and the pass's targets
    uint32_t instance_count;
    const cog_entity *entities; // each instance's, in instance order
} cog_scene_inspected_draw;

typedef struct cog_scene_inspected_pass {
    const char *name;
    cog_scene scene;
    cog_entity camera;           // {0} for a pass's own view
    cog_mat4 view, projection;   // the view drawn from
    uint32_t layers;             // the layers it drew, 0 read as 1
    cog_gfx_bind bindings[8];    // group 2, as the pass gave them
    uint32_t binding_count;
    const cog_scene_inspected_draw *draws; // in the order drawn; a material skipped in the pass has none
    uint32_t draw_count;
    const cog_entity *culled; // in its layers, but with world bounds outside its frustum
    uint32_t culled_count;
} cog_scene_inspected_pass;

// Starts keeping what draws give gfx, from the next cog_scene_draw, or stops and lets it go.
void cog_scene_inspect(bool on);

// The last frame's draws, in the order made, and their count in *count; valid until the next frame draws.
const cog_scene_inspected_pass *cog_scene_inspection(uint32_t *count);

// Cameras (camera.c).

// camera's projection over a viewport of width by height pixels: its defaults applied, and orthographic height 0 the
// viewport's height, so one unit is one pixel.
cog_mat4 cog_scene_camera_projection(const cog_camera *camera, float width, float height);

// Sound (sound.c; api.md, scene; architecture.md, Scene, Threads and sound): the queries a scene keeps to move its
// world's emitters, made with the scene and freed with it, and the listener, which at most one entity, in any scene, is
// at a time.
typedef struct cog_scene_sounds cog_scene_sounds;

cog_scene_sounds *cog_scene_sounds_make(cog_world world);
void cog_scene_sounds_free(cog_scene_sounds *sounds);

// Removes, through buffer, applied at once, the emitters whose voice has ended, moves the voice of each emitter whose
// chunk's cog_sound_emitter or cog_world_transform changed since to its world position, and the listener to its
// entity's world position and rotation if that entity is scene's and alive.
void cog_scene_sounds_update(cog_scene_sounds *sounds, cog_scene scene, cog_command_buffer buffer);

// scene's sounds updated, through its own buffer: each update's last step.
void cog_scene_sounds_follow(cog_scene scene, const char *call);

// camera's viewport in a target of size pixels: its fractions of the target from its top left, each edge rounded to a
// whole pixel and clamped to the target, so viewports sharing an edge neither overlap nor leave a gap; the whole target
// for all zero. Its width or height may be 0.
cog_rect cog_scene_camera_viewport(const cog_camera *camera, cog_size size);

// A scene's camera entities sorted by order, as cog_scene_get_cameras lists them, and the size of the target each
// last rendered into, which its rays and target pixels read between renders, kept with its rendering state: each list
// made since its last update stays valid until the next.
typedef struct cog_scene_cameras {
    cog_arena *arena;           // the lists made since the last update, NULL until the first
    const cog_entity *entities; // the last list made, NULL for none
    uint32_t count;
    // The cameras rendered so far, each with the size of the target it last rendered into.
    struct cog_scene_rendered {
        cog_entity camera;
        cog_size size;
    } *rendered;
    uint32_t rendered_count, rendered_capacity;
} cog_scene_cameras;

void cog_scene_cameras_free(cog_scene_cameras *cameras);

// The entities query, the scene's cameras query, hands out, sorted by order, those of one order by entity index, into
// cameras: its last list where that holds the same entities, else a new one. An update first lets every list go with
// reset, and the target sizes of the entities no longer cameras.
void cog_scene_cameras_sort(cog_scene_cameras *cameras, cog_query query, bool reset);

// The size of the target camera last rendered into, {0, 0} before its first render.
cog_size cog_scene_camera_rendered(const cog_scene_cameras *cameras, cog_entity camera);

// Keeps size as the size of the target camera last rendered into.
void cog_scene_camera_set_rendered(cog_scene_cameras *cameras, cog_entity camera, cog_size size);

// camera's cog_camera in scene's world, the world in *world: NULL, silently, for scene 0 or camera 0, and for a scene
// that cannot be used, or an entity without a camera there, a stale one included, failing call, naming it name.
const cog_camera *cog_scene_camera_of(cog_scene scene, cog_entity camera, const char *name, cog_world *world,
                                      const char *call);

// scene's cameras (render.c), NULL if scene cannot be used.
cog_scene_cameras *cog_scene_get_camera_list(cog_scene scene, const char *call);

// Lights (light.c; api.md, scene; architecture.md, Scene, Lights).

// cog:wgsl/scene's CogLight, as WGSL lays it out: a light in world space, with its defaults applied.
typedef struct cog_scene_light {
    cog_vec3 position;
    uint32_t kind;      // its cog_light_type
    cog_vec3 direction; // unit, down its node's -Z
    float range;
    cog_vec3 color;
    float intensity;
    float inner_cos, outer_cos; // of its half-angles
    uint32_t layers, cast_shadows;
} cog_scene_light;

static_assert(sizeof(cog_scene_light) == 64);

// A scene's lights as its update collected them, and each camera's visible ones, kept until its next update with its
// rendering state, from the scene's create to its destroy.
typedef struct cog_scene_lights {
    cog_scene_light *lights; // in the order the lights query hands them out
    cog_entity *entities;    // each light's entity
    uint32_t count, capacity;
    // Each camera's visible lights' entities: cameras[i]'s are the visible_counts[i] from visible + i * count.
    cog_entity *cameras;
    uint32_t *visible_counts;
    uint32_t camera_count, camera_capacity;
    cog_entity *visible;
    uint32_t visible_capacity;
} cog_scene_lights;

void cog_scene_lights_free(cog_scene_lights *lights);

// Collects the lights query, the scene's lights query, hands out into lights, from the world transforms the update
// derived, but for those it derived not shown, the cameras' visible lights kept before dropped.
void cog_scene_lights_collect(cog_scene_lights *lights, cog_query query);

// The indices of the lights a view of view_projection sees, into indices, with room for all of lights', and their
// count: every directional light, and each point and spot light whose range reaches the view's frustum.
uint32_t cog_scene_lights_cull(const cog_scene_lights *lights, cog_mat4 view_projection, uint32_t *indices);

// Keeps the lights camera's view of view_projection sees, for cog_scene_get_visible_lights: once per camera after a
// collect.
void cog_scene_lights_keep_visible(cog_scene_lights *lights, cog_entity camera, cog_mat4 view_projection);

// scene's lights (render.c), NULL if scene cannot be used.
cog_scene_lights *cog_scene_get_lights(cog_scene scene, const char *call);

// Scene's embedded resources (api.md, Resources): "cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/sprite",
// "cog:shaders/text", "cog:shaders/clear", "cog:shaders/debug", "cog:materials/default" and the meshes
// "cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube" and "cog:meshes/sphere", made once, by the first scene call
// that may need them: a scene's create, a mesh's get, or a material's create or get. "cog:wgsl/scene",
// "cog:wgsl/lighting", "cog:wgsl/sprite" and "cog:wgsl/text" are registered before main().
COG_THREADSAFE void cog_scene_embed(void);

// The mesh kind's record: on a text node, its text, which owns the glyph mesh its COG_MESH names once its first text is
// whole (text.c). Removing the record lets go of the text, mesh and all.
typedef struct cog_scene_text cog_scene_text;
typedef struct cog_scene_node_mesh {
    cog_scene_text *text; // NULL but on a text node
} cog_scene_node_mesh;

// The built-in shaders (api.md, scene: the locations they read). "cog:shaders/unlit" and "cog:shaders/lit" draw a mesh
// through their variant for the set of those locations the mesh has in a float, unorm or snorm format, from defines
// naming them: HAS_UV for location 2 and HAS_COLOR for 4, and HAS_NORMAL, HAS_TANGENT, HAS_JOINTS and HAS_WEIGHTS for
// 1, 3, 5 and 6. Locations a shader does not read, or holding an integer format, are left out of the set. A variant is
// made the first time it is asked for, shared by every mesh with its set and kept for good; the shader itself is the
// variant for the empty set. The main thread's.

// A group 1 binding a built-in shader's material takes while it sets none of that name: a uniform's bytes, or an
// embedded texture's or sampler's id.
typedef struct cog_scene_default_binding {
    const char *name;
    cog_bytes data;
    const char *texture, *sampler;
} cog_scene_default_binding;

// shader's group 1 defaults (api.md, Resources), their count in *count: none for a shader not built in.
const cog_scene_default_binding *cog_scene_shader_defaults(cog_gfx_shader shader, uint32_t *count);

// shader's variant for a mesh of layout; shader itself for any other shader.
cog_gfx_shader cog_scene_shader_variant(cog_gfx_shader shader, const cog_mesh_layout *layout);

// Whether a variant made so far is still PENDING: for tests, which step until the variants a render asked for draw.
bool cog_scene_shader_variants_pending(void);

// Once per device loss, at the first call after it: every variant made so far made again on the new device, each into
// a handle of its own, the old one destroyed, and debug's variant made with TEXT destroyed, made again as it is next
// asked for. Each prepare's, so they compile while the ids the loss lost reload.
void cog_scene_shader_variants_renew(void);

// Meshes (api.md, scene; architecture.md, Scene, Meshes): a resource holding one vertex buffer and, when indexed, one
// index buffer, each part of it, made on the main thread; it turns READY once they are. An update makes new parts,
// drawn in its place once they are made. A device loss loses a mesh drawn, so its id reloads it.

// The mesh resource type, for tests, which mark a mesh lost as the device's loss would.
extern const cog_resource_type cog_scene_mesh_resource;

// What drawing reads of a ready mesh. A gfx vertex layout holds 8 attributes, so a pipeline reading more of them reads
// the rest through a second layout, in vertex buffer slot 1, over the same buffer.
typedef struct cog_scene_mesh {
    cog_mesh_layout layout;
    uint32_t offsets[16]; // each location's, implied by the layout
    uint32_t stride;
    uint32_t slots; // the vertex buffer slots a pipeline reading every location takes: 2 past 8 locations, else 1
    uint32_t vertex_count, index_count; // index_count 0: not indexed
    cog_gfx_buffer vertices, indices;   // indices 0: not indexed
    cog_gfx_index_format index_format;  // U16 where every index fits, else U32
} cog_scene_mesh;

// Whether a shader reads format as floats: a float, half-float, unorm or snorm format, not an integer one or NONE.
bool cog_scene_format_reads_as_float(uint8_t format);

// A ready mesh, NULL while it is not ready and for 0, silently, and for a stale handle, failing call. The main
// thread's: it stays valid until the frame ends.
const cog_scene_mesh *cog_scene_mesh_ready(cog_mesh mesh, const char *call);

// Whether mesh holds a mesh lost with the device, whose parts went with it: a create into its handle puts a new one in
// its place. False, silently, for any other handle.
bool cog_scene_mesh_lost(cog_mesh mesh);

// Materials (api.md, scene; architecture.md, Scene, Materials): a resource holding a shader, its render state and its
// group 1 bindings by name; it turns READY with its shader, and FAILED with it. A node with a mesh and no material
// draws "cog:materials/default".

// cog_material_create without embedding scene's resources, failing call: for the loader of "cog:materials/default",
// which runs inside cog_scene_embed, under the lock a create's embedding would take again.
COG_THREADSAFE cog_material cog_scene_material_create(cog_resource res, const cog_material_desc *desc,
                                                      const char *call);

// material's desc as its create kept it, the render state with it, its depth_compare DEFAULT read as LESS: false for 0
// silently, for a stale handle failing call, and for one whose id still loads. What draws are ordered by and pipelines
// made from. The main thread's.
bool cog_scene_material_desc(cog_material material, cog_material_desc *desc, const char *call);

// The pipeline that draws mesh with material, its render state, in the pass named pass into targets of those formats
// and samples, made the first time it is asked for and kept with the material: one for each pass, mesh layout and
// targets, from the variant of the material's shader for mesh's layout. Its fragment entry point is fs_<pass>, or none
// where the shader has no fs_<pass>, drawing depth only and leaving any colour targets as they are. 0 while the
// material or that variant is not ready, for 0 silently and a stale handle failing call, and where the material is
// skipped in the pass: the variant failed, or has no vs_<pass>, silently, or it reads a location mesh does not have,
// logged once. The render callback's.
cog_gfx_pipeline cog_scene_material_pipeline(cog_material material, const char *pass, const cog_scene_mesh *mesh,
                                             const cog_gfx_targets *targets, const char *call);

// How many pipelines cog_scene_material_pipeline has made so far, across every material: for tests, which see later
// frames reuse them.
uint64_t cog_scene_pipelines_made(void);

// Whether material is ready, with the instance component its desc named in *instance_component: false for 0
// silently, and for a stale handle, failing call. The render callback's.
bool cog_scene_material_ready(cog_material material, cog_component *instance_component, const char *call);

// The instance components every material made so far names, each once, in the order first named: up to capacity of
// them into components, giving how many there are. From any thread.
COG_THREADSAFE uint32_t cog_scene_instance_components(cog_component *components, uint32_t capacity);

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

// For tests: the bind set as material's binding named name, applied so far; {} for none, for 0 silently, and for a
// stale handle, failing call. The main thread's.
cog_gfx_bind cog_scene_material_binding(cog_material material, const char *name, const char *call);

// The material scene keeps for drawing atlas with shader, made the first time it is asked for and kept for good: alpha
// blending, writing no depth, instance_component as its instance component, and the atlas's texture, with the embedded
// sampler of the atlas's filter clamping to its edges, bound as "atlas_texture" and "atlas_sampler". A sprite node's for its
// sprite's atlas, a text node's for its font's (architecture.md, Scene, Sprites and Text). The update's, as node calls
// are, or render's prepare's, setting the sprites nodes waited for.
cog_material cog_scene_atlas_material(cog_gfx_atlas atlas, cog_gfx_shader shader, cog_component instance_component,
                                      const char *call);

// Whether material is one of those cog_scene_atlas_material made, which a node's own material is not.
bool cog_scene_material_kept(cog_material material);

// Sets material's group 1 bindings into the pass begun, each at the @binding its shader declares its name at in group
// 1; one its shader does not declare there is left out. Nothing until the material is ready, for 0 silently, and for a
// stale handle, failing call. The render callback's.
void cog_scene_material_set_group_1(cog_material material, const char *call);

// Animations (api.md, scene; architecture.md, Scene, Time and animation): a resource holding its data and duration in
// CPU memory, READY at its create, from any thread.

// What an entity plays is its cog_animation_state: the time into a track is scene_time * speed - start, so a change of
// speed moves start and the time continues from where it was; current.speed is the entity's, kept while nothing
// plays, which the next animation played takes.

// cog:wgsl/scene's CogAnimation and CogAnimations, as WGSL lays them out.
typedef struct cog_scene_gpu_animation {
    uint32_t data_offset; // in u32s
    float start, speed, duration;
    uint32_t looping;
} cog_scene_gpu_animation;

typedef struct cog_scene_gpu_animations {
    cog_scene_gpu_animation current, previous;
    float fade_start, fade_length;
} cog_scene_gpu_animations;

// An animation an update packed, by handle, and where its data starts, in u32s.
typedef struct cog_scene_packed_animation {
    uint64_t id;
    uint32_t at;
} cog_scene_packed_animation;

// The animation data of a scene's last update, which its frame's first draw uploads as group 0's animation_data: from
// offset 0, each animation's once, padded to whole u32s, and the animations packed, sorted by handle. The main
// thread's.
typedef struct cog_scene_animation_data {
    unsigned char *bytes;
    uint32_t size, capacity;
    cog_scene_packed_animation *packed;
    uint32_t count, packed_capacity;
} cog_scene_animation_data;

// Packs into data, from offset 0, the data of every READY animation the entities of query's chunks play, each once,
// query's first term being cog_animation_state: the update's. One not READY, such as one whose id still loads, is
// left out; a stale one fails call.
void cog_scene_animations_pack(cog_scene_animation_data *data, cog_query query, const char *call);

void cog_scene_animation_data_free(cog_scene_animation_data *data);

// What record, an entity's cog_animation_state, gives cog:wgsl/scene's CogAnimations, at the offsets data's pack gave
// its animations. An animation data's pack left out, as one READY only since, reads as none until the next pack; a
// stale one fails call. The render callback's.
cog_scene_gpu_animations cog_scene_animations_of(const cog_animation_state *record,
                                                 const cog_scene_animation_data *data, const char *call);

// The GPU mirror (mirror.c; architecture.md, Scene, Instancing): the per-entity data render reads, a storage buffer per
// column, in which each chunk of the world's that draws, an entity carrying cog_world_transform and COG_MESH, has a
// range of slots, its row's slot being its range's start plus its row. Its columns, and what each slot holds, as
// cog:wgsl/scene reads it: a world transform's matrix, a mat4x4f; the layers of the entity's cog_visibility, a u32, 1
// without one; and its cog_scene_gpu_animations, a CogAnimations, zero playing nothing. Beside them, a buffer per
// instance component a material names, @group(0) @binding(2) instances for the materials naming it: the entity's
// value of the component, else the first bytes of its legacy instance data's stand-in, else zeros, with a legacy
// sprite node's CogSprite given its slot.
typedef enum cog_scene_column {
    COG_SCENE_COLUMN_WORLD,     // @group(0) @binding(5) world_transforms
    COG_SCENE_COLUMN_LAYERS,    // @group(0) @binding(6) layers
    COG_SCENE_COLUMN_ANIMATION, // @group(0) @binding(7) animations
    COG_SCENE_COLUMN_COUNT,
} cog_scene_column;

// The terms of the mirror's query, which its chunks give columns in.
typedef enum cog_scene_mirror_term {
    COG_SCENE_MIRROR_WORLD,      // cog_world_transform
    COG_SCENE_MIRROR_MESH,       // cog_mesh
    COG_SCENE_MIRROR_MATERIAL,   // cog_material, optional
    COG_SCENE_MIRROR_VISIBILITY, // cog_visibility, optional
    COG_SCENE_MIRROR_BOUNDS,     // cog_bounds, optional
    COG_SCENE_MIRROR_ANIMATION,  // cog_animation_state, optional
} cog_scene_mirror_term;

// What a sync uploaded to one column: the chunks copied, their entities and bytes.
typedef struct cog_scene_upload {
    uint32_t chunks, entities;
    uint64_t bytes;
} cog_scene_upload;

typedef struct cog_scene_mirror cog_scene_mirror;

cog_scene_mirror *cog_scene_mirror_make(cog_world world);
void cog_scene_mirror_free(cog_scene_mirror *mirror);

// The frame's uploads, at its first draw, after the scene's update: gives each chunk that draws a range, and copies,
// a copy per column per chunk, each column of a chunk new to its range, or stamped since its last copy, or, for the
// animations, whose CogAnimations changed, as the update's packing of data, the frame's animation data, moves them.
// Every chunk is copied again after a device loss, and when the buffers grow. The render callback's.
void cog_scene_mirror_sync(cog_scene_mirror *mirror, const cog_scene_animation_data *data, const char *call);

// The chunks the last sync mirrored, each with its range's first slot in *starts; valid until the world's next drain
// or scene update.
const cog_chunk *cog_scene_mirror_chunks(const cog_scene_mirror *mirror, const uint32_t **starts, uint32_t *count);

// column's buffer, whole, for group 0.
cog_gfx_bind cog_scene_mirror_binding(const cog_scene_mirror *mirror, cog_scene_column column);

// The buffer of instance component component, whole, for group 0's instances; for 0, or a component the last sync
// kept none of, the world transforms', which a material naming none never reads.
cog_gfx_bind cog_scene_mirror_instance_binding(const cog_scene_mirror *mirror, cog_component component);

// What the last sync uploaded, per column, all zero for none yet.
const cog_scene_upload *cog_scene_mirror_uploads(const cog_scene_mirror *mirror);

// What the last sync uploaded to the column of instance component component, all zero for none.
cog_scene_upload cog_scene_mirror_instance_uploads(const cog_scene_mirror *mirror, cog_component component);

// The inspection hook's uploads: what scene's last frame's first draw uploaded to its mirror, per column; NULL if scene
// cannot be used. For tests.
const cog_scene_upload *cog_scene_uploads(cog_scene scene);

// The inspection hook's uploads to the column of instance component component, as cog_scene_uploads gives the others';
// all zero if scene cannot be used. For tests.
cog_scene_upload cog_scene_instance_uploads(cog_scene scene, cog_component component);

// Flipbooks (animation.c; api.md, scene; architecture.md, Scene, Flipbooks): an animation whose data, which
// cog:wgsl/sprite reads, is a cog_scene_flipbook followed by its frames' table, and whose duration is its last frame's
// end.
typedef struct cog_scene_flipbook {
    uint32_t mark; // cog_scene_flipbook_mark: what cog:wgsl/sprite tells a flipbook's data from other formats by
    uint32_t count; // of frames
} cog_scene_flipbook;

constexpr uint32_t cog_scene_flipbook_mark = 0x70696c66; // "flip"

// A frame of a flipbook's table, as cog:wgsl/sprite reads it through cog_flipbook_at.
typedef struct cog_scene_flipbook_frame {
    float end; // seconds into the flipbook at which its frame ends: the sum of its own duration and those before it
    uint32_t page;
    cog_rect uv;
    cog_vec2 size; // pixels
    cog_vec2 pivot;
} cog_scene_flipbook_frame;

static_assert(sizeof(cog_scene_flipbook_frame) == 40);

// The frame of the count in frames shown at time seconds in, as cog:wgsl/sprite finds it: the first whose end lies past
// time, else the last.
static inline uint32_t cog_scene_flipbook_frame_at(const cog_scene_flipbook_frame *frames, uint32_t count, float time) {
    uint32_t low = 0, high = count - 1;
    while (low < high) {
        uint32_t middle = (low + high) / 2;
        if (frames[middle].end > time)
            high = middle;
        else
            low = middle + 1;
    }
    return low;
}

// The frames of the flipbook node plays, and their count in *count: NULL and 0 where it plays none, or one not READY.
// A stale animation fails call. The main thread's.
const cog_scene_flipbook_frame *cog_scene_node_flipbook(cog_legacy_node node, uint32_t *count, const char *call);

// Sprites (sprite.c; api.md, scene; architecture.md, Scene, Sprites).

// What a sprite node's instance data holds of its CogSprite, in the order they come.
typedef enum cog_scene_sprite_holds {
    COG_SCENE_SPRITE_NOTHING, // white is written with the first sprite
    COG_SCENE_SPRITE_COLOR,   // its colour, kept when a sprite is written
    COG_SCENE_SPRITE_WHOLE,   // the whole CogSprite, whose size and pivot place its mesh
} cog_scene_sprite_holds;

// The sprite kind's record, which cog_legacy_node_set_sprite and cog_legacy_node_set_sprite_color keep for their node, as the
// animation kind keeps what a node plays: the sprite it waits for, and what its instance data holds.
typedef struct cog_scene_sprite_node {
    cog_gfx_sprite waiting; // given before it was placed, set once it is, the node's mesh let go until then; 0 for none
    cog_vec2 size;          // what waiting was given with
    cog_scene_sprite_holds holds;
} cog_scene_sprite_node;

// Sets each sprite node of scene that waits for its sprite as cog_legacy_node_set_sprite would, once the sprite is placed,
// and stops waiting for one that failed or went stale, the stale one failing cog_legacy_node_set_sprite. Render's prepare
// calls it first, as nodes change only while no update runs, so a sprite draws in the frame its placing is seen in.
void cog_scene_sprites_resolve(cog_scene scene);

// node's mesh's bounds, bounds, placed as the sprite shaders place the mesh where node holds a whole CogSprite: scaled
// to its size around its pivot, or, while it plays a flipbook, around every frame's, each at its own pixel size where
// the CogSprite takes it, so the largest frame counts. For render's prepare.
cog_box cog_scene_sprite_bounds(cog_legacy_node node, cog_box bounds, const char *call);

// Whether node's instance data holds a whole CogSprite, whose node field the mirror sets to its slot. For render's
// prepare and the mirror.
bool cog_scene_sprite_whole(cog_legacy_node node, const char *call);

// cog:wgsl/sprite's CogSprite, as WGSL lays it out: a sprite node's instance data at offset 0.
typedef struct cog_scene_sprite {
    cog_rect uv;           // on its page, 0..1
    cog_insets nine_slice; // pixels
    cog_vec2 size, pivot;
    uint32_t page;
    uint32_t flags; // cog_gfx_sprite_flags, and cog_scene_sprite_pixel_size
    uint32_t color; // sRGB-encoded R, G, B and linear alpha, a byte each from the lowest
    uint32_t node;  // its slot in the mirror, which the mirror writes as it copies it
} cog_scene_sprite;

// A flag of CogSprite: its size is its sprite's pixel size, given as {0, 0}, so each frame of a flipbook it plays
// keeps its own.
constexpr uint32_t cog_scene_sprite_pixel_size = 1u << 31;

static_assert(sizeof(cog_scene_sprite) == COG_SPRITE_INSTANCE_SIZE);

// Text nodes (text.c; api.md, scene; architecture.md, Scene, Text). A text node's mesh record keeps the text, font and
// style asked for, laid out once its font is ready, at once or by a prepare; the layout's glyph mesh replaces the one
// drawn, with the font's material and CogText, once every glyph it needs is rasterized, so a text appears whole.

// Lets go of record's text, destroying the mesh it owns, as the record goes or takes a mesh of the game's.
void cog_scene_text_release(cog_scene_node_mesh *record);

// Brings the text nodes among the mesh table's records up to date for a prepare: each laid out once its font is
// ready, and its layout drawn once its glyphs are rasterized. The render callback's.
void cog_scene_text_prepare(const cog_scene_table *meshes, const char *call);

// After a device loss, before the prepare: each text node among the mesh table's records whose glyph mesh went with the
// device is laid out again, so it draws nothing until its font has rasterized its glyphs again and its mesh is made
// again, whole, in the same handle. The render callback's.
void cog_scene_text_lose(const cog_scene_table *meshes);

// How many glyph meshes text nodes have built so far, each once its glyphs are rasterized, across every scene: for
// tests, which see a mesh rebuilt once per change of text, font or style and on no other frame.
uint64_t cog_scene_text_meshes_built(void);

// An sRGB-encoded channel made linear, as colours reach shaders.
static inline float cog_scene_linear(uint8_t channel) {
    float c = channel / 255.0f;
    return c <= 0.04045f ? c / 12.92f : __builtin_powf((c + 0.055f) / 1.055f, 2.4f);
}

// Debug shapes (debug.c; api.md, scene; architecture.md, Scene, Debug drawing): lines and texts, kept by one lock from
// any thread, each for its scene, and each scene's debug layers and what render made of its shapes for the frame.

// A scene's debug layers and the vertex buffers of its lines and its texts' glyphs, the main thread's, kept with the
// scene.
typedef struct cog_scene_debug {
    uint32_t layers; // all, UINT32_MAX, until set
    cog_gfx_buffer buffer;
    uint32_t vertex_count;
    uint64_t version; // of the lines the buffer was made from
    // The glyph quads of the texts in the world, then of the overlays, laid out at scale, the window's scale then, and
    // waiting while the font or a glyph was not ready, so made again at the next draw.
    cog_gfx_buffer text_buffer;
    uint32_t world_vertices, overlay_vertices;
    uint64_t text_version;
    float scale;
    bool waiting;
    uint64_t losses; // the device losses taken when it was last shown
} cog_scene_debug;

void cog_scene_debug_free(cog_scene_debug *debug);

// scene's debug state, NULL if scene cannot be used.
cog_scene_debug *cog_scene_get_debug(cog_scene scene, const char *call);

// Whether scene is live: false for 0, silently, and for a stale scene, failing call. From any thread, and from a
// background job's item.
COG_THREADSAFE bool cog_scene_is_live(cog_scene scene, const char *call);

// As each update starts, before its callback: the debug clock advanced by step, the update's 1/rate seconds, and the
// shapes whose seconds have passed by it dropped, with those whose scene is gone. The update's.
void cog_scene_debug_update(double step);

// scene's debug state if a view of layers, 0 meaning 1, draws any of its shapes: its layers share a bit with scene's
// debug layers and scene has shapes, their vertex buffers made again if they changed, the window's scale did or the
// device was lost. NULL otherwise, without a lock while there are no shapes. The render callback's.
const cog_scene_debug *cog_scene_debug_shown(cog_scene scene, uint32_t layers, const char *call);

// Draws the shapes cog_scene_debug_shown gave d for through view_projection into the pass begun, whose view draws in
// area, in target pixels, with "cog:shaders/debug": lines and world text where they are hidden, faint, then where they
// are not, depth-tested where the pass has depth, and overlays over them. Nothing while the shader is not ready. The
// render callback's.
void cog_scene_debug_draw(const cog_scene_debug *d, cog_mat4 view_projection, cog_rect area);

// "cog:shaders/debug"'s variant made with TEXT, which draws the texts, made by the first call: for tests, which step
// until it is ready. The main thread's.
cog_gfx_shader cog_scene_debug_text_shader(void);

// How many times cog_scene_debug_draw has drawn shapes so far, across every scene: for tests, which see a scene with
// none draw none.
uint64_t cog_scene_debug_draws(void);

#endif // COG_SCENE_H
