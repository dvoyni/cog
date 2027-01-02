// cog/plugins/scene.h: scene's api: scenes over a world, their components, resources and drawing. Transcribed from
// docs/api.md, scene; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_SCENE_H
#define COG_PUBLIC_SCENE_H

#include "../core.h"
#include "../math.h"
#include "gfx.h"
#include "audio.h"
#include "ecs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_scene { uint64_t id; } cog_scene;

typedef struct cog_mesh     { uint64_t id; } cog_mesh;       // a resource
typedef struct cog_material { uint64_t id; } cog_material;   // a resource
typedef struct cog_animation { uint64_t id; } cog_animation;  // a resource
typedef struct cog_mesh_lods { uint64_t id; } cog_mesh_lods;  // a resource, a thing's levels, its full mesh first
typedef struct cog_material_lods { uint64_t id; } cog_material_lods;  // a resource, their materials

// scene's tree of a world's nodes, which scene_api->get_tree gives and scene_api->tree_settle brings up to date: scene's
// own, read through the cog_node links and the roots.
typedef struct cog_scene_tree cog_scene_tree;

// Meshes. Vertex attribute i is read in the shader as @location(i); location 0 is the position.
typedef struct cog_mesh_layout {
    uint8_t formats[16];   // cog_gfx_vertex_format per location; NONE = location unused
} cog_mesh_layout;

// e.g. position, normal, uv, color:
//   scene_api->mesh_create(res, (cog_mesh_layout){{ COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM16X4,
//                COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_UNORM8X4 }}, vertices, indices);

// What another module puts on a mesh it makes: a flag for its shader, and data of its own. scene knows the meaning of
// neither. Two modules tell their data apart by release.
typedef struct cog_mesh_extra {
    const char *flag;   // the mesh counts as having it as its shader's variant is chosen, as the flags of its attributes:
                        // "HAS_" and a name in capitals; copied; NULL = none
    void       *data;   // the module's own
    void      (*release)(void *data);   // called with data once, on the main thread, when the mesh no longer has it: it
                        // was destroyed, unloaded, made again by a reload, refused, or lost with its device, whose
                        // reload then brings the mesh, and its data, anew; or the game quits. NULL = nothing to let go of
} cog_mesh_extra;

// One level of detail: a mesh, and how large a thing with the list stands in a view where that mesh takes over.
typedef struct cog_mesh_lod {
    cog_mesh mesh;     // 0 = nothing is drawn at this level; not for the first
    float    pixels;   // it is drawn under this size, in pixels (cog_scene_detail): the diagonal of the first mesh's own
                       // box, times the entity's largest scale in the world, at the nearest point of the entity's box. 0 =
                       // where the triangles of the level before would cover less than about triangle_pixels each, by the
                       // cog_detail_settings there were as the list was made. Not read of the first
} cog_mesh_lod;

#define COG_MESH_MAX_LODS 8   // in a list, the full mesh among them

// How cog makes the simpler levels of a mesh, each from the one before: for cog_mesh_lods_make, cog_morph_mesh_lods_make
// and the loader of models. The defaults are beside each field, and NULL to those two; a struct filled from nothing is
// not the defaults, so fill all, or begin from cog_gltf_loader_get_settings().mesh_lods.
typedef struct cog_mesh_lods_settings {
    float    errors[7];            // how far each level is off, as a part of the diagonal of the mesh's box, each above 0 and
                                   // below 1 and above the one before: it takes over where that is a pixel, at 1 over it.
                                   // Those past error_count are not looked at; 0.005, 0.01, 0.02, 0.05, 0.1
    uint32_t error_count;          // 0 to 7, 0 = no simpler level; 5
    uint32_t least_triangles;      // a mesh with fewer gets none; 100
    float    most_triangles_kept;  // a level with more than this part of the last kept one's triangles is skipped, 0 to 1;
                                   // 0.6
    float    least_area_kept;      // a level with less than this part of the mesh's area is refused, and no more are made,
                                   // 0 to 1; 0.8
} cog_mesh_lods_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_lods_settings) == 44 && offsetof(cog_mesh_lods_settings, error_count) == 28,
                  "cog_mesh_lods_settings' layout");

// A value of a shader's, by its name there, as scene_api->material_set_var takes it.
typedef struct cog_material_var {
    const char  *name;
    const float *values;
    uint32_t     count;   // of values
} cog_material_var;

// A texture and a sampler of a shader's, each by its name there, as scene_api->material_set_binding takes them.
typedef struct cog_material_texture { const char *name; cog_gfx_texture texture; } cog_material_texture;
typedef struct cog_material_sampler { const char *name; cog_gfx_sampler sampler; } cog_material_sampler;

// Materials: a shader following the scene shader contract, its render state and its bindings.
// Built-in shaders are shader resources with reserved ids: "cog:shaders/unlit", "cog:shaders/lit" (metallic-roughness), "cog:shaders/sprite",
// "cog:shaders/text".
// They read vertex attributes at these locations, any float, unorm or snorm format, and adapt to the ones a mesh has:
//   0 position, 1 normal, 2 UV, 3 tangent, 4 color, 5 joints, 6 weights.
// Joints, 4 a vertex, are UINT8X4 or UINT16X4, and their weights any of those formats of 4 components: unlit and lit
// bend a mesh that has both, by the matrices a subscriber of COG_SCENE_DRAW_HOOK gives its entity. Under the feature
// FACE_CAMERA both turn a card, a flat mesh with normals, to the camera, about the world's upright axis alone, and under
// FACE_CAMERA_FULLY, which goes before it, about all axes, its top to the view's. Under the feature NO_FOG a material of
// any of them, or of any shader that includes cog:wgsl/fog, takes none of its camera's cog_fog.
// Any shader, cog's or a game's, is compiled once for each set of the flags it tests that what it draws has: a variant.
// A flag counts where an #if tests it, or a #const gives it a default, in the shader or in what it includes, so a
// shader that tests none is compiled once. From the mesh: HAS_NORMAL, HAS_UV, HAS_TANGENT, HAS_COLOR, HAS_JOINTS and
// HAS_WEIGHTS, for an attribute it has at its location above, in a format read there. From the material: HAS_<NAME>
// for each texture of group 1 that it sets, HAS_PAINT for "paint", and HAS_ALPHA_CUTOFF for an alpha_cutoff, whose
// float's bits are in ALPHA_CUTOFF_BITS, a u32, and its features. Group 1's bindings stand outside every #if. A texture
// not set whose flag is tested is white of its shape, or unlit's and lit's default; another not set is an error, and
// nothing is drawn. A sampler not set is "cog:samplers/linear_repeat", but a sampler_comparison, which is an error too.
// Each variant is compiled in the background the first time something is drawn with it, so a mesh draws a few frames
// after its material reads READY, once its variant is ready, and is missing for a few after its material is first given
// a texture. A texture not set costs nothing; one set from the start, "cog:textures/white" say, may be replaced with no
// such gap.
typedef struct cog_material_desc {
    cog_gfx_shader  shader;
    cog_gfx_blend   blend;           // NONE = opaque; opaque draws front to back, the rest back to front
    float           alpha_cutoff;    // 0 = none; below it a fragment is not drawn. For a shader that tests
                                     // HAS_ALPHA_CUTOFF, as lit and unlit do; with another it does nothing, which is
                                     // warned of once. Each value is compiled into variants of its own, so use few
    cog_gfx_cull    cull;            // a mesh its world transform mirrors shows and hides the faces it would unmirrored
    cog_gfx_compare depth_compare;   // DEFAULT = LESS; ALWAYS = no depth test
    bool            no_depth_write;  // writing depth, a blended entity hides those drawn after it at its depth; sprites and text write none
    cog_component   instance_component;   // its bytes on each entity drawn are its instance data, zeros for one lacking
                                          // it; laid out as the shader's instance struct; 0 = none; one not
                                          // registered, or of size 0, refuses the desc
    const char *const *features;     // flags the shader tests, "HIDE_REPEATS", or with a value for its #const,
    uint32_t        feature_count;   // "RAIN=0.5"; copied. Fixed once the material is made. One the shader
                                     // never tests is warned of once. Each set is compiled apart, so use few values
    const cog_material_var *vars;    // what the shader's vars start at, copied, as scene_api->material_set_var sets them,
    uint32_t        var_count;       // before anything set by it or by material_set_binding, while the id loads too
    const cog_material_texture *textures;   // what its textures and its samplers start at, copied, as
    uint32_t        texture_count;          // scene_api->material_set_binding sets them, before anything set by a call,
    const cog_material_sampler *samplers;   // as the vars are. None may be 0
    uint32_t        sampler_count;
} cog_material_desc;

// Scene shader contract (WGSL):
//   @group(0) @binding(0) var<uniform> scene: CogScene;           // view, projection, camera position, scene time,
//                                                                 // ambient light, light count, measure of detail,
//                                                                 // the way its top points
//   @group(0) @binding(1) var<storage> indices: array<u32>;       // each instance's slot in the mirror, a draw's
//                                                                 // from its first instance_index, not from 0;
//                                                                 // cog's own numbers may follow them
//   @group(0) @binding(2) var<storage> instances: array<T>;       // the mirror, by slot: the material's instance
//                                                                 // component; declared by the shader, with its
//                                                                 // own T, of the component's size
//   @group(0) @binding(3) var<storage> lights: array<CogLight>;   // lights visible to the pass's view, with their layers
//   @group(0) @binding(4) var<storage> animation_data: array<u32>; // every animation's data
//   @group(0) @binding(5) var<storage> world_transforms: array<mat4x4f>; // the mirror, by slot: world transforms;
//   @group(0) @binding(6) var<storage> entities: array<CogEntity>; // each entity's clip, its corners in its local
//                                                                 // space, what it plays, animation and previous
//                                                                 // animation: data offset, start, speed, duration
//                                                                 // (0 = none), loop; fade start and length, its
//                                                                 // layers and its tint;
//   @group(0) @binding(7) var<storage> sprites: array<CogSprite>; // the mirror, by slot: cog_sprite_data, declared
//                                                                 // by #include cog:wgsl/sprite; or, sharing it,
//   @group(0) @binding(7) var<storage> texts: array<CogText>;     // cog_text_data, declared by #include cog:wgsl/text;
//                                                                 // or, in place of both,
//   @group(0) @binding(7) var<storage> moved: array<vec4u>;       // the joints' matrices and the moved vertices of
//                                                                 // the frame's meshes, declared by
//                                                                 // #include cog:wgsl/skin, for its cog_skin, and
//                                                                 // by #include cog:wgsl/morph, for its cog_morph
//   @group(1) ...                                                 // the material's bindings
//   @group(2) ...                                                 // the render pipeline's bindings, 0 to 3 its own; 4
//                                                                 // to 7 are scene's shadows', declared by
//                                                                 // #include cog:wgsl/lighting under IS_SHADOWED
//   @group(3) @binding(0) var cog_atlas: texture_2d_array<f32>;   // the batch's atlas, of its sprites or its texts'
//   @group(3) @binding(1) var cog_atlas_sampler: sampler;         // font, set by scene for each batch; declared by
//                                                                 // cog:wgsl/sprite and by cog:wgsl/text
//   @group(3) @binding(2) var cog_icon_atlas: texture_2d_array<f32>; // the atlas of its texts' icons, the white
//   @group(3) @binding(3) var cog_icon_atlas_sampler: sampler;    // sprite's where they have none; declared by
//                                                                 // cog:wgsl/text alone, whose cog_text_sample(text,
//                                                                 // uv, page) gives a letter's or an icon's colour
//   @group(3) ...                                                 // or, for neither a sprite nor a text, what a
//                                                                 // subscriber of COG_SCENE_DRAW_HOOK gives with the
//                                                                 // entity's drawing; declared outside every #if
//   Pass <name> uses entry points vs_<name> and fs_<name>; without fs_<name> it draws depth only. A material
//   without vs_<name> is skipped in that pass, but in "depth" (cog_scene_pass). A mesh without locations 5 and 6, the
//   joints and the weights, gives a shader that reads them, as a vec4u and a vec4f, zeros, so cog_skin leaves it as it
//   is; one lacking any other location vs_<name> reads is not drawn, which is logged. Index instances with
//   @builtin(instance_index), and find an instance's data in the mirror through the helpers, which follow its indices.
//   @builtin(front_facing) is true on a mesh's front faces, mirrored by its world transform or not; a sprite's or a
//   text's read false where it is flipped.
//   #include cog:wgsl/scene declares group 0 except instances, the helpers cog_slot(instance), the instance's
//   slot, read as instances[cog_slot(instance)], cog_world(instance), cog_layers(instance),
//   cog_animations(instance) and cog_tint_get(instance), its cog_tint in linear RGB with its alpha, a vec4f, white
//   for none, cog_number_get(instance), the number a subscriber of COG_SCENE_DRAW_HOOK gave this drawing of the
//   entity by scene_api->drawing_add, and four functions: cog_detail_pixels(place), how many pixels a metre covers at
//   place, in the world, in the pass's view, as cog_scene_detail_get_pixels; cog_animation_time(animation), the seconds
//   into an animation as scene_api->animation_get_time gives them, cog_animation_fade(playing), from 0 to 1, to mix
//   from the previous animation to the current one by, and cog_clip(instance, position), which discards a fragment
//   whose position in the entity's local space lies outside its cog_clip, called in the fragment stage after anything
//   taking derivatives. The built-in sprite and text shaders clip, and cog:wgsl/sprite's cog_sprite_sample does.
//   #include cog:wgsl/face_camera gives cog_face_camera(world, normal), which turns an entity's world transform so that
//   its card faces the camera, as lit and unlit do under FACE_CAMERA, and cog_face_camera_fully(world, normal), as they
//   do under FACE_CAMERA_FULLY.
//   #include cog:wgsl/fade gives cog_fade(instance, position), by which a shader fades from a level of detail into the
//   next, as lit and unlit do: it discards a fragment, whose @builtin(position) is position, that is the other level's,
//   called in the fragment stage after anything taking derivatives, under the flag IS_FADING, which scene sets for what
//   fades.
//   #include cog:wgsl/fog gives cog_fog(color, world_position), a linear colour in the fog of the pass's camera at a
//   place in the world, its alpha as it was, and the colour itself where there is no fog: called last in the fragment
//   stage, after the light and what glows, as lit and unlit do. What blends by COG_GFX_BLEND_ADD
//   fades to nothing in it and by COG_GFX_BLEND_MULTIPLY to white, all else to the fog's colour. It is made of two,
//   cog_fog_get(world_position), how much fog there is, 0 to 1, in either stage, and cog_fog_mix(color, fog), the
//   colour in so much, in the fragment stage: the first in the vertex stage costs far less, as sprites and texts do it.
//   For a sky cog_fog_far(color, direction) gives the colour in the fog of what stands at the far plane that way from
//   the camera. A shader that calls none of them stays clear, and of one that does, a material with the feature NO_FOG.

// Cameras: entities carrying cog_camera. The camera entity's world transform places it; it looks down its -Z axis, +Y up.
// A zero-filled cog_camera is a perspective camera that clears to black. Aspect comes from the viewport's pixel size.
typedef enum cog_camera_projection { COG_CAMERA_PERSPECTIVE, COG_CAMERA_ORTHOGRAPHIC } cog_camera_projection;

typedef struct cog_camera {
    cog_camera_projection projection;
    float           fov_y;          // perspective: vertical field of view, radians; 0 = default 60 degrees
    float           height;         // orthographic: world units visible vertically; 0 = viewport height in pixels
    float           near_plane, far_plane; // 0 = defaults 0.1 / 1000 (perspective), -1000 / 1000 (orthographic)
    cog_gfx_texture target;         // 0 = the target passed to the render pipeline
    cog_rect        viewport;       // 0..1 of the target, from its top left; all zero = whole target; clears only it
    uint32_t        layers;         // draws entities whose layers share a bit; 0 = default 1
    int32_t         order;          // cameras of a scene draw in ascending order
    cog_color       clear_color;
    bool            keep_color;     // don't clear color: draw over what is there
    bool            keep_depth;     // don't clear depth: test against the earlier cameras' on the target this frame
} cog_camera;

// How fog grows with distance.
typedef enum cog_fog_form {
    COG_FOG_SQUARED,       // what is near stays clear, and then it comes quickly
    COG_FOG_EXPONENTIAL,   // thick from the first step, and long in closing
    COG_FOG_LINEAR,        // as much with every metre, and all at twice half_distance, less start
} cog_fog_form;

// A component on a camera's entity: what it sees fades into color with distance. A camera without one has no fog. Every
// number means what it says, 0 among them, so one of all zeros is a camera with none: in code begin from
// scene_api->get_default_fog(). A number out of its range counts as the nearest in it, and one not finite as its
// default. A field that a prefab's file leaves out has the default, which is beside each. All may change at every frame:
// a shader is compiled for it only as a camera first has fog, and as thinning goes from 0 or to it.
typedef struct cog_fog {
    cog_fog_form form;         // COG_FOG_SQUARED
    float     half_distance;   // metres from the camera at which a thing is half hidden, above 0; 250. Of an orthographic
                               // camera, here and below, metres along its view from its own place
    float     start;           // metres from the camera before which there is no fog, 0 or more; 0
    float     most_cover;      // the most of a thing that fog covers, 0 to 1; 1, and 0 = no fog
    cog_color color;           // its alpha is not looked at; {188, 203, 220, 255}, a pale blue
    float     level;           // the height, in the world's Y, up to which fog is full; 0
    float     thinning;        // metres above level over which fog halves, 0 or more; 0 = the same at every height
    bool      keep_clear_color;   // the background takes no fog; false
} cog_fog;

COG_STATIC_ASSERT(sizeof(cog_fog) == 32 && offsetof(cog_fog, color) == 16 && offsetof(cog_fog, keep_clear_color) == 28,
                  "cog_fog's layout");

// Lights: entities carrying cog_light. The world transform scene_api->update derives places it, so its entity needs
// cog_transform; directional and spot lights shine down its -Z axis.
// A light only describes itself; how it is shaded and whether it casts shadows is up to the render pipeline. The first
// that asks for shadows in a scene has every shader that reads them compiled once more, whether its entity is shown or
// not.
// Its intensity is as Blender counts a light's strength: watts per square metre for a directional light, so that 1 lights
// a white surface facing it to 1/pi of full white, and watts per steradian for a point or a spot, a lamp of W watts
// being W / 4 pi.
// Its entity not shown, hidden or under a hidden node, switches it off at the next update: it gives no light and is
// listed by no camera.
typedef enum cog_light_type { COG_LIGHT_DIRECTIONAL, COG_LIGHT_POINT, COG_LIGHT_SPOT } cog_light_type;

typedef struct cog_light {
    cog_light_type type;
    cog_vec3 color;           // linear RGB; all zero = default white
    float    intensity;       // W/m2 for a directional one, W/sr for a point or a spot; 0 = default 1
    float    range;           // point, spot: no light beyond this distance; 0 = default 10
    float    inner_angle;     // spot: full light inside this half-angle, radians; 0 = default 30 degrees
    float    outer_angle;     // spot: no light outside this half-angle; 0 = default 45 degrees
    bool     cast_shadows;    // a request, which a directional or a spot light makes and a point light's is ignored;
                              // pipelines without shadows ignore it
    uint32_t layers;          // lights entities whose layers share a bit; 0 = default 1
} cog_light;

// Scene's components, public structs at fixed sizes and offsets, which a binding mirrors; an entity with a mesh and no
// material draws with "cog:materials/default".
// Written by the game:
typedef struct cog_transform {
    cog_vec3 position;   // relative to the parent
    cog_quat rotation;
    cog_vec3 scale;
} cog_transform;

// An entity without it is visible, on layer 1.
typedef struct cog_visibility {
    bool     visible;   // hidden also hides the nodes below it
    uint32_t layers;    // drawn by cameras whose layers share a bit
} cog_visibility;

// An entity's place among blended entities, which draw by order, then back to front, then in tree order; an entity
// without it has order 0. Opaque entities draw front to back whatever it says. Not a layer, which is a bitmask.
typedef struct cog_draw_order {
    int32_t order;   // a higher one draws later, on top
} cog_draw_order;

// What of the entity is drawn: only the fragments whose position in its local space, before its transform, lies in
// rect, from (x, y) to (x + w, y + h), so a clipped entity still batches with others and one turned in 3D is cut along
// its own axes. It cuts the entity alone, not the nodes below it; one whose bounds lie wholly outside it is not drawn.
// An entity without it is not clipped.
typedef struct cog_clip {
    cog_rect rect;
} cog_clip;

// A colour of the entity's own, which lit and unlit multiply into the base colour, its alpha too, so entities of
// different ones share a material and a draw. It darkens or colours, and cannot brighten. It is the entity's alone, not
// that of the nodes below it. An entity without it is white, and a sprite or a text, which has a colour, does not read it.
typedef struct cog_tint {
    cog_color color;
} cog_tint;

// A box in the entity's own space that takes the place of its mesh's bounds in working out cog_bounds, and so in
// culling, in the order of drawing and in picking: for an entity whose vertices its shader moves, as a flag's. An
// entity without it has its mesh's, and one with a mesh not ready has none. One with no mesh has its bounds by it, and
// is among a view's entities, so that a subscriber of COG_SCENE_DRAW_HOOK can have it drawn; picking leaves it out. A
// change counts at the next scene_api->update. On an entity with a cog_skin below a skeleton, and on one whose mesh has
// morph targets, mesh_anim writes it, and on one with a cog_terrain terrain does.
typedef struct cog_local_bounds {
    cog_box box;
} cog_local_bounds;

// The size under which this entity is not drawn in a view, in place of the game's, by scene_api->set_detail_settings. It
// counts for its entity alone, and not for those below it.
typedef struct cog_smallest_size {
    float pixels;   // 0 = drawn however small it stands
} cog_smallest_size;

// How levels of detail are picked and change, for the whole game. What a new game has is beside each field. Every number
// means what it says, 0 among them, and each is finite.
typedef struct cog_detail_settings {
    float detail;            // scales every size on the screen, terrain's too, above 0: at 0.5 everything counts as half as
                             // large, and so is drawn simpler sooner; 1
    float smallest_size;     // an entity with a mesh that stands under so many pixels in a view is not drawn there, 0 or
                             // more, unless it has a cog_smallest_size. Its size is as a cog_mesh_lod's, but of the box it
                             // is culled by, its cog_local_bounds where it has one. Sprites, texts, and a mesh whose box
                             // has no size, are always drawn; 1
    float fade;              // the part of its size over which a level fades into the next, and a thing too small
                             // vanishes, 0 or more and below 1: what begins at 200 pixels has ended at 160, and at the next
                             // level's size at the latest. 0 = at once, as where a shader does not call cog:wgsl/fade's
                             // cog_fade; 0.2
    float switch_margin;     // where levels switch at once, the part of its size that a thing has to fall below it by to go
                             // simpler, while it goes fuller at the size itself, 0 or more and below 1; 0.1
    float triangle_pixels;   // pixels that a triangle of the level before covers where a level given no size takes over,
                             // above 0, for lists made and models loaded after it is set; 8
} cog_detail_settings;

// Each update moves its voice to its entity's world position, visible or not, playing or not; on an entity without
// cog_transform the voice stays where it is. Nothing removes it, and removing it or destroying its entity leaves its
// voice playing, for the game to stop or destroy. It is not described (see cog_component_desc): no file or tool knows
// its voice, which is no resource.
typedef struct cog_sound_emitter {
    cog_voice voice;   // follows the entity
} cog_sound_emitter;

// What an entity plays, written through the animation calls, or given in a creation, an addition or a prefab, whose
// entities then play it from when each appears. Its times count from then, spawned: a track with a start of 0 is at its
// beginning there, and at a speed of 1 one of 0.5 begins half a second later, held at time 0 until then, or, where it
// loops, coming round to it. Laid out as WGSL reads it: a track as
// struct { animation: vec2u, start: f32, speed: f32, loop: u32 }, the handle's low half first.
typedef struct cog_animation_track {
    cog_animation animation;   // 0 = none
    float         start;       // the time since spawned, times speed, at which its own time was 0
    float         speed;       // 1 by default, kept for the animations played next
    uint32_t      loop;        // nonzero wraps it at its duration
} cog_animation_track;

typedef struct cog_animation_state {
    cog_animation_track current, previous;    // previous: what current fades from
    float               fade_start, fade_length;   // seconds since spawned; fade_length 0 = a cut
    float               spawned;   // the world's time it came onto its entity, filled by ecs: COG_FIELD_SPAWN_TIME; a set keeps what it is given
} cog_animation_state;

// A sprite drawn at the entity. On a change, scene_api->update gives the entity the quad mesh, scene's sprite material
// unless it has a material of its own, which stays, and cog_sprite_data; on its removal, it takes them away, a material
// of its own staying. Whatever its material, scene binds the sprite's atlas in group 3. A sprite not placed yet,
// decoding or its id loading, leaves the entity no mesh until the first update after it is placed. A 9-slice sprite
// stretches to its size, its borders at their design size, shrunk alike to meet where the size is less than both
// together; a COG_GFX_SPRITE_WRAP one repeats at its design size, only its edges and centre between its corners when it
// is 9-slice too; others scale. The pivot, from the sprite's desc, is where the entity is. A mesh the game sets holds
// until a change of cog_sprite changes what it shows.
typedef struct cog_sprite {
    cog_gfx_sprite sprite;
    cog_vec2       size;    // world units; {0, 0} = the sprite's design size, its info's design_size
    cog_color      color;   // multiplies the sprite: white shows it as it is, and {0} shows nothing
} cog_sprite;

// A text drawn at the entity: gfx's laid-out text, which any number of entities may show, in a colour and an outline of
// the entity's own. On a change, scene_api->update gives the entity the text's glyph mesh, which the scene keeps one of
// per text and shares between every entity showing it, scene's text material unless it has a material of its own, which
// stays, and cog_text_data; on its removal, it takes them away, a material of its own staying. Whatever its material,
// scene binds the font's atlas in group 3. A text not yet whole, its glyphs rasterizing or its font's id loading,
// leaves the entity no mesh until the first update after it is, and an update of the text keeps the glyphs drawn before
// until the new layout is whole. The mesh is the scene's to lay out: scene_api->mesh_update refuses it. The text's
// pivot places its block around the entity. A mesh the game sets holds until a change of cog_text changes what it
// shows. An entity shows a sprite or a text, not both: their data share group 0's binding 7.
typedef struct cog_text {
    cog_gfx_text text;
    cog_color    color;           // multiplies the text: white shows it as it is
    cog_color    outline_color;
    float        outline_width;   // SDF fonts only: ems, clamped to the font's max_outline; 0 = none
} cog_text;

// The tree, which the scene over a world keeps: a node is an entity carrying cog_node, plain links the game writes only
// through scene_api->node_* calls, which run on the game thread, act at once, and are not thread-safe; on a world with no
// scene over it they do nothing and log. A buffer creates or gives a node with its parent alone filled; once drained,
// it is linked last under that parent, in the order of the ids' generations, which is the order of recording, but for
// an entity given cog_node by an add: it keeps its older generation, going ahead of the nodes created in the same
// drain, and scene_api->node_set_parent_after reorders it. A node a buffer destroys, or strips of cog_node, leaves its
// siblings, and its children become roots in order. Overwriting an existing node's cog_node, by set, set_or_add or a
// pointer, is the game's error. A parent that is no node, or the node or below it, leaves a node a buffer gave a root,
// and logs.
typedef struct cog_node {
    cog_entity parent;                       // {0} for a root
    cog_entity first_child, last_child;
    cog_entity prev_sibling, next_sibling;   // among the roots, for a root
} cog_node;

// Derived by scene_api->update below what changed, which the game reads but never writes: cog_world_transform on each
// entity carrying cog_transform, and cog_bounds on each of those whose mesh is ready, or that has no mesh and a
// cog_local_bounds. Each is stamped only where its value changed.
typedef struct cog_world_transform {
    cog_mat4 matrix;
    bool     shown;   // visible, and every node above it visible
} cog_world_transform;

typedef struct cog_bounds {
    cog_box box;   // its mesh's bounds, or its cog_local_bounds, under its world transform
} cog_bounds;

// A sprite's CogSprite in "cog:wgsl/sprite", which the sprite shader reads, on each entity carrying cog_sprite whose
// sprite is placed.
typedef struct cog_sprite_data {
    cog_rect   uv;           // its place on its page, 0..1
    cog_insets nine_slice;   // design pixels
    cog_vec2   size;         // world units
    cog_vec2   pivot;        // from its centre, in sprite sizes, +Y up
    uint32_t   page;         // the layer of its atlas's texture
    uint32_t   flags;        // COG_GFX_SPRITE_*; bit 31: size is the sprite's design size, and a flipbook's frames' own
    cog_color  color;
    uint16_t   design_size[2];   // whole pixels, width then height
} cog_sprite_data;

// A text's CogText in "cog:wgsl/text", which the text shader reads, on each entity carrying cog_text whose text has
// been whole.
typedef struct cog_text_data {
    float    color[4];           // linear RGB and alpha
    float    outline_color[4];   // linear RGB and alpha
    float    outline_width;      // ems, up to max_outline
    float    max_outline;        // the font's widest outline in ems; 0 for bitmap and pixel fonts
    uint32_t rendering;          // the font's cog_gfx_font_rendering
    uint32_t reserved[5];        // so it fills a slot of group 0's binding 7, as cog_sprite_data does
} cog_text_data;

COG_STATIC_ASSERT(sizeof(cog_camera) == 64 && offsetof(cog_camera, target) == 24 && offsetof(cog_camera, viewport) == 32 &&
                  offsetof(cog_camera, layers) == 48 && offsetof(cog_camera, clear_color) == 56 &&
                  offsetof(cog_camera, keep_depth) == 61, "cog_camera's layout");
COG_STATIC_ASSERT(sizeof(cog_light) == 40 && offsetof(cog_light, color) == 4 && offsetof(cog_light, range) == 20 &&
                  offsetof(cog_light, cast_shadows) == 32 && offsetof(cog_light, layers) == 36, "cog_light's layout");
COG_STATIC_ASSERT(sizeof(cog_transform) == 40 && offsetof(cog_transform, rotation) == 12 &&
                  offsetof(cog_transform, scale) == 28, "cog_transform's layout");
COG_STATIC_ASSERT(sizeof(cog_visibility) == 8 && offsetof(cog_visibility, layers) == 4, "cog_visibility's layout");
COG_STATIC_ASSERT(sizeof(cog_draw_order) == 4, "cog_draw_order's layout");
COG_STATIC_ASSERT(sizeof(cog_clip) == 16, "cog_clip's layout");
COG_STATIC_ASSERT(sizeof(cog_tint) == 4, "cog_tint's layout");
COG_STATIC_ASSERT(sizeof(cog_local_bounds) == 24, "cog_local_bounds' layout");
COG_STATIC_ASSERT(sizeof(cog_smallest_size) == 4, "cog_smallest_size's layout");
COG_STATIC_ASSERT(sizeof(cog_detail_settings) == 20, "cog_detail_settings' layout");
COG_STATIC_ASSERT(sizeof(cog_mesh) == 8 && sizeof(cog_material) == 8, "cog_mesh's and cog_material's handles");
COG_STATIC_ASSERT(sizeof(cog_mesh_lods) == 8 && sizeof(cog_material_lods) == 8, "cog_mesh_lods' and cog_material_lods' handles");
COG_STATIC_ASSERT(sizeof(cog_mesh_lod) == 16 && offsetof(cog_mesh_lod, pixels) == 8, "cog_mesh_lod's layout");
COG_STATIC_ASSERT(sizeof(cog_sound_emitter) == 8, "cog_sound_emitter's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_track) == 24 && offsetof(cog_animation_track, start) == 8 &&
                  offsetof(cog_animation_track, loop) == 16, "cog_animation_track's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_state) == 64 && offsetof(cog_animation_state, previous) == 24 &&
                  offsetof(cog_animation_state, fade_start) == 48 && offsetof(cog_animation_state, spawned) == 56,
                  "cog_animation_state's layout");
COG_STATIC_ASSERT(sizeof(cog_world_transform) == 68 && offsetof(cog_world_transform, shown) == 64,
                  "cog_world_transform's layout");
COG_STATIC_ASSERT(sizeof(cog_bounds) == 24, "cog_bounds' layout");
COG_STATIC_ASSERT(sizeof(cog_sprite) == 24 && offsetof(cog_sprite, size) == 8 && offsetof(cog_sprite, color) == 16,
                  "cog_sprite's layout");
COG_STATIC_ASSERT(sizeof(cog_sprite_data) == 64 && offsetof(cog_sprite_data, nine_slice) == 16 &&
                  offsetof(cog_sprite_data, size) == 32 && offsetof(cog_sprite_data, pivot) == 40 &&
                  offsetof(cog_sprite_data, page) == 48 && offsetof(cog_sprite_data, flags) == 52 &&
                  offsetof(cog_sprite_data, color) == 56 && offsetof(cog_sprite_data, design_size) == 60,
                  "cog_sprite_data's layout");
COG_STATIC_ASSERT(sizeof(cog_text) == 24 && offsetof(cog_text, color) == 8 && offsetof(cog_text, outline_color) == 12 &&
                  offsetof(cog_text, outline_width) == 16, "cog_text's layout");
COG_STATIC_ASSERT(sizeof(cog_text_data) == 64 && offsetof(cog_text_data, outline_color) == 16 &&
                  offsetof(cog_text_data, outline_width) == 32 && offsetof(cog_text_data, rendering) == 40,
                  "cog_text_data's layout");

// How large a thing stands on the screen in a view, by which what gets simpler with distance chooses its form.
typedef struct cog_scene_detail {
    cog_vec3   position;          // the view's place in the world
    float      pixels;            // that a metre covers, one metre from there, or anywhere where is_orthographic, times
                                  // the detail of scene_api->set_detail_settings
    bool       is_orthographic;   // it is the same at any distance
    cog_vec3   direction;         // the way the view looks, of length 1: what a card turns against where
                                  // is_orthographic
    cog_vec3   up;                // the way the view's top points, of length 1: where a card's top goes under
                                  // FACE_CAMERA_FULLY; {0} = the world's
    cog_entity camera;            // whose it is: the levels this camera chose are the view's too; {0} = no camera's
} cog_scene_detail;

// How many pixels a metre covers at place, in the world, in detail's view: detail's pixels over its
// distance, or as they are where it is orthographic. Very large at the view's own place.
static inline float cog_scene_detail_get_pixels(const cog_scene_detail *detail, cog_vec3 place) {
    if (detail->is_orthographic) return detail->pixels;
    return detail->pixels / fmaxf(cog_vec3_length(cog_vec3_sub(place, detail->position)), 1e-6f);
}

// How a pass picks among an entity's levels of detail. Its camera is the one its detail names, or else its own; with
// neither the pass picks by its own measure and keeps nothing from frame to frame.
typedef enum cog_scene_level_choice {
    COG_SCENE_LEVEL_FADING,      // as its camera does, two levels where one fades into the other
    COG_SCENE_LEVEL_SWITCHING,   // as its camera would where nothing faded: one level alone
    COG_SCENE_LEVEL_SIMPLEST     // the last level in the list that has a mesh, at any distance
} cog_scene_level_choice;

// A pass of a render pipeline, which scene_api->draw draws and scene_api->draw_debug draws the debug shapes of. What it
// draws is in its camera's cog_fog; one with matrices of its own has none, nor has one named "depth".
typedef struct cog_scene_pass {
    const char     *name;              // entry points vs_<name> and fs_<name>; a material whose shader lacks the first
                                       // is skipped. "depth" is for what is solid: blended materials, those with
                                       // no_depth_write, sprites and texts are left out of it, and no shader is
                                       // skipped: one without vs_depth draws by its vs_color, and one without fs_depth,
                                       // where its material has an alpha_cutoff or the thing fades, by its vs_color and
                                       // fs_color, for what they discard. It takes no colour attachment, and as any
                                       // pass it gives the group 2 that the shaders it draws by declare
    cog_entity      camera;            // view, projection, viewport and layers from this camera entity
    cog_mat4        view, projection;  // used when camera is {0}, e.g. a light's shadow view
    uint32_t        layers;            // used when camera is {0}; 0 = default 1
    cog_gfx_pass    targets;           // color and depth attachments; a clear covers the whole target, not the viewport
    cog_gfx_bind    bindings[8];       // group 2, array index = @binding: 0 to 3 are the pipeline's own, and 4 to 7
                                       // scene_api->draw_shadows's in a pass given to it. A place with nothing in it is
                                       // passed over
    uint32_t        binding_count;     // at most 8
    cog_scene_detail detail;   // pixels 0 = its own: its camera's, or by its matrices and its targets' size. A shadow's
                               // view gives that of the camera it serves, by scene_api->camera_get_detail
    cog_scene_level_choice level_choice;   // what is too small for the camera is left out by all three, and by the last
                                           // two goes at once
    bool  is_shadowed;        // materials draw by the variants that read shadows, IS_SHADOWED, from bindings 4 to 7.
                              // scene_api->draw_shadows sets it as it fills them; a game does not
    bool  shows_both_faces;   // both faces of everything are drawn, whatever a material's cull says
    float depth_bias;         // cog_gfx_pipeline_desc's two, for everything drawn: 0 = none. Finite, and not
                              // to be changed at every frame, since each material keeps a pipeline for each
    float depth_bias_slope;
    bool  fogs_background;    // where its camera has cog_fog, what targets.color[0] is cleared to takes the fog of the
                              // camera's far plane, over the camera's viewport. Nothing where that target is not
                              // cleared, where the fog has keep_clear_color, and in a pass with no camera
} cog_scene_pass;

// How a shadow's edge is read: samples by samples of the map round the point, spacing apart, each blending 4 texels.
typedef struct cog_shadow_edge {
    uint32_t samples;   // a side, 1 to 9: 1 is a hard edge; 3 by default
    float    spacing;   // texels between two, 0 to 16; 1 by default. 3 samples 1 apart cost the least but for 1
} cog_shadow_edge;

// Which shadows a camera shows: the whole game's, in cog_shadow_settings, and, as a component on a camera's entity, its
// own in their place. All zeros is a camera with none. Every number means what it says, 0 among them, but where 0 is said
// to be something else. In a component a number out of range counts as the nearest in it; a field that a prefab's file
// leaves out has the default here, and not the game's. In code begin from scene_api->get_shadow_settings().camera.
typedef struct cog_camera_shadows {
    uint32_t cascades;          // the parts the sun's shadow is split into by distance, 0 to 4, each with a map: 4 by
                                // default, 0 = the sun casts none, and nothing else here of the sun's is looked at. An
                                // orthographic camera has one map for any number above 0
    float    distance;          // metres from the camera to where the sun's shadows end, cut by its far plane, 0 or
                                // more: 500 by default, 0 = the sun casts none. An orthographic camera's do not end
    float    cascade_split;     // where each cascade ends, as a share of where the next does, above 0 and below 1: a
                                // third by default, so 18, 55, 166 and 500 m
    float    cascade_ends[3];   // the ends themselves, in metres and rising, in place of the share: of each cascade but
                                // the last, which ends at distance, and below that. Those past it are not looked at. All
                                // 0 = by the share, the default. In a component one that does not rise leaves its cascade
                                // out, and one past distance ends there
    float    cascade_blend;     // the last share of a cascade over which it goes over into the next, 0 to 1; 0.1 by
                                // default
    float    distance_fade;     // the last share of the last cascade over which the shadows end, 0 to 1; 0.1 by default
    float    caster_distance;   // metres toward the sun from what is seen within which things cast, 0 or more: 0 = all,
                                // the default
    uint32_t suns;              // how many directional lights that ask cast, the brightest first, 0 to 4; 1 by default.
                                // The others light without a shadow
    bool     spot_lights;       // whether spot lights cast; true by default
} cog_camera_shadows;

// The whole game's shadows, for every scene and pipeline. What a new game has is beside each field. Every number means
// what it says, 0 among them, but where 0 is said to be something else, and each float is finite.
typedef struct cog_shadow_settings {
    cog_camera_shadows camera;          // for each camera without a cog_camera_shadows of its own
    cog_shadow_edge    sun_edge, spot_edge;
    uint32_t           sun_size;        // texels a side of a cascade's map, 1 to 8192; 2048
    uint32_t           spot_size;       // and of a spot light's; 1024
    uint32_t           depth_bits;      // of a texel, 32 or 16; 32. 16 takes half the memory, and is no faster
    uint32_t           most_spots;      // spot lights that cast at once, those largest on the screen, 0 to 64; 8. More do
                                        // for spot_fade_time after it was lowered
    float              spot_takeover;   // how many times larger another has to be to take a light's map, 1 or more; 1.25
    float              spot_fade_time;  // seconds over which the shadow of a spot light in view that is lost or gained
                                        // fades, 0 or more: 0 = at once; 0.25. One that is gained waits for the one
                                        // lost. A light that comes into view has its own whole, where a place was to
                                        // spare in the frame before
    float              spot_near;       // the share of a spot light's range nearer than which nothing casts in it, above 0
                                        // and below 1; 0.01
    float              spot_widest_angle; // the widest half-angle a map covers, radians, above 0 and below a quarter
                                        // turn; 80 degrees. A wider light shines on past it, with no shadow there
    float              normal_bias;     // how far along its normal a point is moved before it is looked up, in texels,
                                        // times how far the edge's samples reach, the less the more it faces the
                                        // light; 1
    float              slope_bias;      // how much deeper a map's triangles are drawn, by their slope to the light, and
    float              constant_bias;   // by a constant, in whole steps, 2^24 either way at most: cog_scene_pass's
                                        // depth_bias_slope and depth_bias; 1, 0
    cog_scene_level_choice level_choice;   // the level of detail that casts; COG_SCENE_LEVEL_FADING
    float              smallest_size;   // a thing that stands under so many pixels in the camera's picture, by the
                                        // measure of cog_smallest_size, casts nothing, 0 or more; 0
    float              unused_time;     // seconds, by platform_api->loop_time, that the suns' maps, or the spot lights',
                                        // are kept once no light uses them, or not as many, 0 or more: 0 = let go of at
                                        // once; 5
    bool               always_redraw;   // every map is drawn in every frame, and none kept while nothing that it shows
                                        // changes, for what cog cannot tell of: a mesh's buffer or a cutout's texture
                                        // that a game writes through gfx_api; false
} cog_shadow_settings;

COG_STATIC_ASSERT(sizeof(cog_shadow_edge) == 8 && sizeof(cog_camera_shadows) == 44 && sizeof(cog_shadow_settings) == 120,
                  "the shadows' settings' layouts");

// Picking: nearest first; tests the ray against cog_bounds as the last scene_api->update left them, on the entities it
// derived shown whose layers share a bit with layers, one without cog_visibility on layer 1: an entity moved since is
// hit where it was. Bounds only, not triangles. The ray never enters bounds holding its origin, so they are not hit,
// a mesh not ready at the last update gave no bounds, and an entity with no mesh is left out.
typedef struct cog_scene_hit {
    cog_entity entity;
    float      distance;   // along the ray
    cog_vec3   position;   // world position where the ray enters the bounds
} cog_scene_hit;

// scene's hooks, for cog_hook_subscribe, and what each gives.
// In scene_api->update, on its thread, right after the clock has moved and before anything is derived: what a
// subscriber writes there, a cog_transform or a new entity, counts in that same update. It may apply a command buffer
// of its own. data is a cog_scene_update_data.
#define COG_SCENE_UPDATE_HOOK "cog.scene.update"

// On the main thread, inside the render, once a frame for each view, a camera's or one with matrices of its own, its
// entities chosen and its first pass not begun. A subscriber reads the world and does not change it, and may give the
// entities joints' matrices, by first_joints, and moved vertices, by first_vertices, and have any of them drawn several
// times in the view, with textures, buffers and flags of their own, by scene_api->drawing_add. data is a
// cog_scene_draw_data.
#define COG_SCENE_DRAW_HOOK "cog.scene.draw"

// On the main thread, inside the render, for each view after COG_SCENE_DRAW_HOOK, where its subscribers asked for moved
// vertices, and before the view's first pass: a subscriber writes them, by a dispatch into the buffer given, or by
// gfx_api->buffer_update. No other subscriber asks for more until the frame's next view, so the buffer is the one this
// view draws from. It is called too where nobody asked in this view but its buffer is a new one, by is_new. data is a
// cog_scene_move_vertices_data.
#define COG_SCENE_MOVE_VERTICES_HOOK "cog.scene.move_vertices"

typedef struct cog_scene_update_data {
    cog_scene scene;
} cog_scene_update_data;

// What a joint does to the vertices that follow it, as cog:wgsl/skin's cog_skin reads it: the first three rows of the
// matrix that takes a vertex from where it stands in its mesh to where the joint has it, in its entity's own space.
typedef struct cog_joint_matrix {
    cog_vec4 rows[3];
} cog_joint_matrix;

// A vertex moved, as cog:wgsl/morph's cog_morph reads it: in its mesh's own space, before any joint bends it.
typedef struct cog_moved_vertex {
    cog_vec3 position;
    uint32_t normal;   // of length 1, packed as cog:wgsl/packed_normal's cog_pack_normal packs it; 0x80008000 = none, the
                       // mesh's own staying
} cog_moved_vertex;

typedef struct cog_scene_draw_data {
    cog_scene         scene;
    const cog_entity *entities;       // a row for each the view shows after culling, and two, one right after the
                                      // other, the fuller first, for one that fades from a level into the next; in no
                                      // particular order otherwise
    uint32_t          entity_count;   // the rows
    const cog_mesh     *meshes;       // what each row draws, its level's; 0 for an entity with no mesh
    const cog_material *materials;    // and the material it draws with
    uint32_t         *first_joints;   // for each row, where its joints' matrices begin, by
                                      // scene_api->joint_matrices_add: 0 = none, the mesh drawn as it is. A subscriber
                                      // writes it for one of an entity's two rows or both, which have the same, and
                                      // what it wrote stands for the entity in the frame's later views too
    uint32_t         *first_vertices;    // the same for where its moved vertices begin, by
                                         // scene_api->moved_vertices_add: 0 = none, the mesh drawn in its own shape. For
                                         // a mesh that has the flag HAS_MORPH_TARGETS, one for each vertex of it, in the
                                         // mesh's order. They are of this row's mesh, so 0 as each view begins; a place
                                         // given in an earlier view of the frame is still good
    cog_mat4         view, projection;   // the view's
    cog_scene_detail detail;             // its measure
    const cog_vec4     *planes;        // what the view is culled by, each an inward normal of length 1 and its offset: what
                                       // lies wholly where dot(normal, place) + offset < 0 for one of them is not drawn.
                                       // The six of its matrices, but for a light's view of scene_api->draw_shadows, which
                                       // shows only what can darken the picture
    uint32_t            plane_count;   // 16 at most
    uint64_t           *versions;      // for each row, a number that is another once what the subscriber writes to the GPU
                                       // for it alone is, its moved vertices or a buffer its drawing binds: by it a
                                       // shadow's map is kept while nothing in it changes. 0 as each view begins: where
                                       // it stays so, the row's shadow is what it was until something else in the map
                                       // changes. Joints' matrices, and what a drawing is given, cog compares itself
} cog_scene_draw_data;

typedef struct cog_scene_move_vertices_data {
    cog_scene      scene;
    cog_gfx_buffer buffer;   // where they go, a cog_moved_vertex each, bound whole
    bool           is_new;   // it is not the buffer of the frame's views before, which outgrew theirs: what was written
                             // for those is to be written again, into this one, at the same places
} cog_scene_move_vertices_data;

// How an entity is drawn in one view, given by a subscriber of COG_SCENE_DRAW_HOOK. All that is pointed at is copied
// as it is given.
typedef struct cog_scene_drawing {
    uint32_t             entity;     // its row in cog_scene_draw_data's entities
    cog_mesh             mesh;       // 0 = the row's, of cog_scene_draw_data's meshes
    uint32_t             count;      // how many times, all in one draw; 0 = not in this view
    const cog_gfx_bind  *bindings;   // group 3, array index = @binding; the subscriber keeps what they name until the
                                     // frame has been drawn
    uint32_t             binding_count;   // at most 8; 0 = none
    const char *const   *flags;      // choose its shader's variant, beside the mesh's and the material's: "HAS_HOLES"
    uint32_t             flag_count;
} cog_scene_drawing;

COG_STATIC_ASSERT(sizeof(cog_joint_matrix) == 48, "cog_joint_matrix's layout");
COG_STATIC_ASSERT(sizeof(cog_moved_vertex) == 16, "cog_moved_vertex's layout");

typedef struct cog_scene_api {
    // Scenes
    // One scene per world; 0 for a world that has one. The world knows nothing of it: whoever creates it destroys it,
    // before its world. Once its world is gone, every call on it but scene_api->destroy does nothing and logs.
    cog_scene (*create)(cog_world world);
    void (*destroy)(cog_scene scene);   // leaves its world's entities
    // The frame's CPU work: advances the clock by the loop's time since the previous update, or since the scene was made
    // for its first, times the time scale, moves sound emitters and the listener, and derives what drawing reads; a
    // structural point of the world, through scene's own buffer, but never drains the game's queue. The frame's first draw
    // does the GPU work, drawing what the last update left.
    void (*update)(cog_scene scene);
    // One entity's world transform now: its local transform and its ancestors', one lacking cog_transform counting as
    // none, composed at a cost of its depth, writing nothing, so it is what the next update derives. The identity for a
    // stale entity.
    cog_mat4 (*entity_world_transform)(cog_world world, cog_entity entity);
    void (*set_time_scale)(cog_scene scene, float scale);   // 0 = paused; default 1
    double (*get_time)(cog_scene scene);   // seconds; advanced by scene_api->update
    void (*set_ambient_light)(cog_scene scene, cog_vec3 color);   // linear RGB; default black
    // Audio's one listener follows entity, at each update of scene, to its world position and rotation, over what
    // audio_api->set_listener gave: taken from whichever scene had it; {0} gives up scene's, if scene has it. Logs for an
    // entity not alive in scene's world. A listener entity destroyed, or a scene not updated, leaves the listener where it
    // was.
    void (*set_listener)(cog_scene scene, cog_entity entity);

    // Meshes.
    // vertices: one interleaved buffer, attributes in location order, each aligned to its size up to 4 bytes,
    // stride rounded up to 4. indices: uint32 triangle list, stored as 16-bit when they fit; empty = not indexed.
    COG_THREADSAFE cog_mesh (*mesh_create)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices);
    COG_THREADSAFE void (*mesh_update)(cog_mesh mesh, cog_bytes vertices, cog_bytes indices);   // same layout; sizes may change; drawn once uploaded;
                                       // refused for a mesh made with an extra (mesh_create_with_extra)
    COG_THREADSAFE cog_box (*mesh_get_bounds)(cog_mesh mesh);   // from the positions
    COG_THREADSAFE cog_mesh (*mesh_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*mesh_destroy)(cog_mesh mesh);

    // Materials, by cog_material_desc and the scene shader contract.
    COG_THREADSAFE cog_material (*material_create)(cog_resource res, const cog_material_desc *desc);
    // Any binding the shader declares in group 1, by name: uniform data, texture, sampler or storage buffer. Setting a
    // name again replaces it; name and data are copied. Resolved once the shader is ready; a name the shader does not
    // declare is logged then.
    COG_THREADSAFE void (*material_set_binding)(cog_material material, const char *name, cog_gfx_bind bind);
    COG_THREADSAFE cog_material (*material_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*material_destroy)(cog_material material);

    // Picking and anchoring. Target pixels span the whole target: (0, 0) at its top left, +Y down, as mouse positions.
    // Both use the size of the camera's target at its last render; before its first, they return false and give zeros.
    // The camera's world transform is its entity's now, composed as scene_api->entity_world_transform composes it. Camera {0} gives
    // false and zeros silently; an entity without a camera in the scene's world, a stale one included, also sets the last
    // error.
    // true if the pixel is inside the camera's viewport; ray is given either way, extended past the viewport's edge,
    // from the near plane.
    bool (*camera_get_ray)(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray);
    // true if the camera shows the position: inside its viewport, between near and far. pixel is given either way;
    // for a position behind a perspective camera, mirrored back onto its side, for off-screen markers.
    bool (*camera_get_target_pixel)(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel);

    // Animations: data on the GPU plus a duration; the material's shader interprets the data, from the time
    // since the animation started. Nothing changes on the CPU while one plays.
    COG_THREADSAFE cog_animation (*animation_create)(cog_resource res, cog_bytes data, float duration);   // any format the shader reads; kept in CPU memory
    // Built-in formats, read by the built-in shaders. Skeletal: designed with the glTF loader.
    // Flipbook: frames are sprites of one atlas, played on an entity whose cog_sprite shows a sprite of that atlas:
    //   cog_sprite {frames[0], {0, 0}, white} on the entity, then scene_api->animation_play(scene, entity, run, true, 0);
    // While it plays, the sprite shader takes page, UV, size and pivot from the current frame; color and 9-slice still
    // come from its cog_sprite, and a custom material's fields from its instance component. Size {0, 0} = each frame's
    // design size. Flipbooks cut: fade_seconds is ignored. Culling uses the largest frame. The frame at a point in game
    // logic: scene_api->animation_get_flipbook_frame(run, scene_api->animation_get_time(scene, entity)).
    // durations: seconds per frame; NULL = 1 / fps for every frame. Returns at once and waits for frames not placed yet,
    // decoding or their id loading; one that fails, or frames then found in several atlases, fail the animation, logged
    // with no last error. Until it is ready, scene_api->animation_get_flipbook_frame gives 0.
    COG_THREADSAFE cog_animation (*animation_create_flipbook)(cog_resource res, const cog_gfx_sprite *frames, uint32_t count,
                                                         const float *durations, float fps);
    COG_THREADSAFE uint32_t (*animation_get_flipbook_frame)(cog_animation animation, float time);   // frame index at time seconds in; past the end = the last
    COG_THREADSAFE cog_animation (*animation_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*animation_destroy)(cog_animation animation);

    // Scene's components' ids, there from cog_scene_builtin_register on, before any world, which registers and describes
    // them, then registers its own private ones. A game registers its own after:
    cog_component (*transform_component)(void);   // holds a cog_transform
    cog_component (*node_component)(void);   // holds a cog_node
    cog_component (*visibility_component)(void);   // holds a cog_visibility
    cog_component (*draw_order_component)(void);   // holds a cog_draw_order
    cog_component (*mesh_component)(void);   // holds a bare cog_mesh
    cog_component (*material_component)(void);   // holds a bare cog_material
    cog_component (*camera_component)(void);   // holds a cog_camera
    cog_component (*light_component)(void);   // holds a cog_light
    cog_component (*sprite_component)(void);   // holds a cog_sprite
    cog_component (*text_component)(void);   // holds a cog_text
    cog_component (*sound_emitter_component)(void);   // holds a cog_sound_emitter
    cog_component (*animation_state_component)(void);   // holds a cog_animation_state
    cog_component (*world_transform_component)(void);   // holds a cog_world_transform
    cog_component (*bounds_component)(void);   // holds a cog_bounds
    cog_component (*sprite_data_component)(void);   // holds a cog_sprite_data
    cog_component (*text_data_component)(void);   // holds a cog_text_data
    cog_component (*clip_component)(void);   // holds a cog_clip

    // The tree's calls, by cog_node's rules.
    // Both apply at once, rewriting links, not rows, stamp cog_node where links change, and keep the node's local
    // transform. Each does nothing, and logs, for a node or parent that is no node, a parent that is the node or below it,
    // or an after that is not parent's child.
    void (*node_set_parent)(cog_world world, cog_entity node, cog_entity parent);   // last under parent; {0} = a root
    void (*node_set_parent_after)(cog_world world, cog_entity node, cog_entity parent, cog_entity after);   // just after parent's child after; first for {0}
    // Records into buffer the destruction of node's whole subtree, children first, as the tree stands at the call; logs
    // for an entity that is no node
    void (*node_destroy_subtree)(cog_world world, cog_command_buffer buffer, cog_entity node);
    // The node's links; {0} for none, and for an entity that is no node
    cog_entity (*node_get_parent)(cog_world world, cog_entity node);
    cog_entity (*node_get_first_child)(cog_world world, cog_entity node);
    cog_entity (*node_get_last_child)(cog_world world, cog_entity node);
    cog_entity (*node_get_next_sibling)(cog_world world, cog_entity node);
    cog_entity (*node_get_prev_sibling)(cog_world world, cog_entity node);
    // The tree's roots, in order; {0} if none
    cog_entity (*world_first_root)(cog_world world);
    cog_entity (*world_last_root)(cog_world world);

    // Animation on entities: each call takes the entity's scene, whose clock it plays by, and writes its
    // cog_animation_state at once, adding it where the entity has none, which moves the entity's row as a drain does,
    // so a walk's pointers into its chunks are not valid after. Nothing for scene 0 or an entity not alive in its world.
    // Starts at the scene's time; fades from what the entity played over fade_seconds: 0, or from nothing, is a cut
    void (*animation_play)(cog_scene scene, cog_entity entity, cog_animation animation, bool loop, float fade_seconds);
    // Default 1; continues from the current point; kept for the animations played next; 0 holds, < 0 reverses
    void (*animation_set_speed)(cog_scene scene, cog_entity entity, float speed);
    void (*animation_stop)(cog_scene scene, cog_entity entity);   // time 0; shaders see none
    // Seconds into the animation, looped, or held at its duration; computed on the CPU; 0 while it is not ready
    float (*animation_get_time)(cog_scene scene, cog_entity entity);

    // Render pipelines: main thread, inside the render callback. A pipeline is a function that draws passes.
    // Built-in pipelines; a game's own pipeline is its own function made of the calls below.
    void (*render_forward)(cog_scene scene, cog_gfx_texture target);
    // Forward pipeline: one "color" pass per camera, in order, each after its shadows, by scene_api->draw_shadows. Of
    // group 2 it has what that call fills, bindings 4 to 7, and else nothing.

    // Culls, sorts and batches the visible entities, then draws them in one gfx pass, each material through its pipeline for
    // the pass's name, the mesh's layout and the targets' formats, made once. A NULL pass or name, more than 8 bindings or
    // a camera entity without a camera in the scene's world, a stale one included, does nothing and sets the last error.
    void (*draw)(cog_scene scene, const cog_scene_pass *pass);
    const cog_entity *(*get_cameras)(cog_scene scene, uint32_t *count);   // the camera entities, by order, then entity index; valid until the next update
    // The lights the last update found camera's view reaching, in no particular order; valid until the next update. A camera
    // entity without a camera, a stale one included, gives NULL and 0 and sets the last error.
    const cog_entity *(*get_visible_lights)(cog_scene scene, cog_entity camera, uint32_t *count);
    // Debug shapes for one camera, with "cog:shaders/debug"; scene_api->render_forward draws them last in each color pass.
    // Draws in a gfx pass of its own over what pass's targets hold, so call it after the pass's scene_api->draw, outside a gfx pass.
    void (*draw_debug)(cog_scene scene, const cog_scene_pass *pass);

    // Picking, nearest first, by cog_scene_hit's rules.
    bool (*raycast)(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit);   // false if nothing hit
    uint32_t (*raycast_all)(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max);

    // Debug drawing: immediate shapes, collected during update and drawn by the following renders over the scene.
    // Thread-safe, so jobs can draw too. Cleared when the next update starts; seconds > 0 keeps a shape that long.
    // Depth-tested, with hidden parts drawn faint. Text uses "cog:fonts/default" at 16 pixels per em times the window's scale,
    // whatever its distance, its top left at its target pixel and its lines broken at '\n'; it is copied at the call.
    // Without that font, which cog_gfx_default_font_register registers, it draws nothing, logged once.
    // Drawn by cameras whose layers share a bit with the scene's debug layers; default all.
    COG_THREADSAFE void (*debug_line)(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds);
    COG_THREADSAFE void (*debug_box)(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds);   // wireframe
    COG_THREADSAFE void (*debug_sphere)(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds);   // wireframe
    COG_THREADSAFE void (*debug_text)(cog_scene scene, cog_vec3 position, const char *text, cog_color color, float seconds);   // faces the camera, its top left where position appears
    COG_THREADSAFE void (*debug_text_2d)(cog_scene scene, cog_vec2 target_pixel, const char *text, cog_color color, float seconds);   // overlay; the pixel spans the whole target, whatever the viewport
    void (*set_debug_layers)(cog_scene scene, uint32_t layers);

    // What other plugins reach of scene, as cog's ui does, so a plugin over a scene's world does the same.
    cog_world (*get_world)(cog_scene scene, const char *call);   // scene's world; {0} if scene cannot be used: silently for 0, failing call otherwise
    cog_scene_tree *(*get_tree)(cog_scene scene, const char *call);   // scene's tree; NULL if scene cannot be used, as get_world
    // Brings tree's links up to what the drains of world, its world's head, did since its last call: each departed node,
    // destroyed or stripped of cog_node, spliced out of its siblings, its children becoming roots in order; then each
    // node not yet linked, linked last under the parent its value names, in the order of the generations of their ids.
    // It stamps cog_node where links change. The node calls settle first, and so does scene_api->update.
    void (*tree_settle)(cog_scene_tree *tree, const cog_world_head *world);
    // camera's viewport in a target of size pixels: its fractions of the target from its top left, each edge rounded to
    // a whole pixel and clamped to the target, so viewports sharing an edge neither overlap nor leave a gap; the whole
    // target for all zero. Its width or height may be 0.
    cog_rect (*camera_viewport)(const cog_camera *camera, cog_size size);
    // The main thread's: material's desc as its create kept it, its depth_compare DEFAULT read as LESS: false for 0
    // silently, for a stale handle failing call, and for one whose id still loads. Its features are the material's own,
    // and go with it, and its vars, textures and samplers are none, since they are set by then.
    bool (*material_desc)(cog_material material, cog_material_desc *desc, const char *call);

    // The main thread's: cog_run calls these; a game does not. render_default is the render where the game sets none:
    // every live scene through the forward pipeline into target, in the order they were created. debug_update runs as
    // each update starts, before its callback: the debug clock advanced by step, the update's 1/rate seconds, and the
    // shapes whose seconds have passed by it dropped, with those whose scene is gone.
    void (*render_default)(cog_gfx_texture target);
    void (*debug_update)(double step);

    // The id of one more of scene's components, as the others' above:
    cog_component (*tint_component)(void);   // holds a cog_tint
    cog_component (*local_bounds_component)(void);   // holds a cog_local_bounds

    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, while it is called: room for count joints' matrices more in
    // this frame's, which it writes before it returns, from any threads, and in *first where they begin, never 0, for
    // cog_scene_draw_data's first_joints. Several entities may have the same. Valid until its next call or the
    // subscriber's return. They go to the GPU once, however many views show the entity. Anywhere else, or for a count
    // of 0, it gives NULL, with 0 in *first, and sets the last error.
    cog_joint_matrix *(*joint_matrices_add)(cog_scene scene, uint32_t count, uint32_t *first);

    // Every field counts from the next frame drawn, but triangle_pixels. Refused whole, with the last error and nothing
    // changed, for a field outside its range and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_detail_settings.
    COG_THREADSAFE void (*set_detail_settings)(const cog_detail_settings *settings);
    COG_THREADSAFE cog_detail_settings (*get_detail_settings)(void);   // what was last set, or the defaults
    // The measure of detail of camera's view, as it stands now, in a target of size pixels: its viewport's height
    // counts. For the detail of a cog_scene_pass with matrices of its own. All zero for an entity without a camera,
    // which sets the last error, and, silently, where its viewport there has no size.
    cog_scene_detail (*camera_get_detail)(cog_scene scene, cog_entity camera, cog_size size);
    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: has an
    // entity's row drawn as drawing says in this view alone, and gives room for drawing's count numbers, one for each
    // drawing, which the subscriber writes before its next call here or its return, and the shader reads by
    // cog:wgsl/scene's cog_number_get. A second for the same row takes the place of the first. Each of the two rows of
    // an entity that fades has its own, a row given none being drawn as it is, and keeps its share of the fade. Not for
    // an entity given joints' matrices or moved vertices in this view, nor one that shows a sprite or a text. With
    // bindings, a shader that declares nothing in group 3 draws nothing, which is warned of once, naming the entity and
    // the shader. NULL for a count of 0; and anywhere else, or for a drawing that is wrong, NULL too, setting the last
    // error.
    uint32_t *(*drawing_add)(cog_scene scene, const cog_scene_drawing *drawing);
    // Sets one value that material's shader reads, by its name there: a uniform of group 1, or a field of a uniform
    // struct there, "roughness" and not "material.roughness". values: count floats, copied, turned into whole numbers
    // where the field is i32 or u32; an array is filled number by number, whatever its step, from its first, and what
    // is beyond count stays. The rest of the struct stays too. What was never set is the default of cog's shader, or of
    // its struct in a game's own, as CogLitMaterial has them, and else 0. Every entity with the material has it from the
    // next frame drawn. lit, unlit and the shader of terrains have "out_of_fog" too, how much of a camera's fog a thing
    // is spared, 0 to 1. Held while the material or its shader loads; then, or at once, a name the shader does not have
    // or two structs have, a matrix, one in a uniform bound to a buffer, and a count that is more than it holds are
    // each logged, and change nothing.
    COG_THREADSAFE void (*material_set_var)(cog_material material, const char *name, const float *values, uint32_t count);
    // material's binding of group 1 named name, as material_set_binding, material_set_var or its file set it, its data
    // valid until the next change of the material. False, with *bind zeroed, where none is set, or not yet, as the
    // material or its shader loads, silently, and for 0 or a stale material.
    bool (*material_get_binding)(cog_material material, const char *name, cog_gfx_bind *bind);
    // As mesh_create, for a module that gives the mesh a flag and data of its own, extra, copied; NULL = none, and then
    // it is mesh_create. mesh_update refuses such a mesh, saying to make a new one. extra's release is called however
    // this ends, for a mesh refused too, once a frame ends, with no update running, and never inside the call.
    COG_THREADSAFE cog_mesh (*mesh_create_with_extra)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_extra *extra);
    // What the mesh was made with, valid until the frame ends, or on another thread than the main one while the mesh is
    // known to live. NULL, silently, for a mesh made without, for one not READY and for 0; for a stale one NULL too,
    // setting the last error.
    COG_THREADSAFE const cog_mesh_extra *(*mesh_get_extra)(cog_mesh mesh);
    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: room for
    // count vertices, moved, in this frame's buffer, for cog_scene_draw_data's first_vertices, which gives where they
    // begin, counted in cog_moved_vertex. Nothing is in them until a subscriber of COG_SCENE_MOVE_VERTICES_HOOK writes
    // them, all of them. 0, silently, where the frame has no more room: the entity is then to be drawn in its mesh's
    // own shape. Anywhere else, or for a count of 0, it gives 0 too, and sets the last error.
    uint32_t (*moved_vertices_add)(cog_scene scene, uint32_t count);

    // Levels of detail. An entity has a cog_mesh_lods in place of its cog_mesh, and may have a cog_material_lods in
    // place of its cog_material. In each view it is drawn by the level its size there asks for.

    // Holds a bare cog_mesh_lods. Removing it leaves the entity's cog_mesh as it is, the list's first mesh or the one the
    // game sets, from then on the entity's own, drawn at every size and saved: to draw nothing, both are removed.
    cog_component (*mesh_lods_component)(void);
    // A list of count levels, copied, the full mesh first and each next one simpler. Any of its meshes may still be
    // loading, and the list does not keep them: a mesh is destroyed as any other. Refused, with 0 and the last error: no
    // level, more than COG_MESH_MAX_LODS, a first mesh of 0, and a size below 0 or not finite. Scene puts the first mesh in
    // the entity's cog_mesh, where it is derived: culling, picking and bounds go by it, and a save leaves it out.
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_create)(cog_resource res, const cog_mesh_lod *lods, uint32_t count);
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*mesh_lods_get_count)(cog_mesh_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*mesh_lods_destroy)(cog_mesh_lods lods);   // and its meshes, for one cog_mesh_lods_make gave

    // Holds a bare cog_material_lods. Removing it leaves the entity's cog_material as it is, as mesh_lods_component has
    // it: to draw with "cog:materials/default", both are removed.
    cog_component (*material_lods_component)(void);
    // The materials of count levels, copied, by their places in the list of meshes: where there are fewer, the last
    // stays. 0 = "cog:materials/default". With a cog_mesh and no list of them, the first is used. Refused, with 0 and
    // the last error: no material, and more than COG_MESH_MAX_LODS. Scene puts the first in the entity's cog_material,
    // where it is derived. While the list is not READY its entity is not drawn, and a level is drawn once its mesh and
    // its material both are READY, with the textures and buffers the material binds. At a level whose mesh is 0 the
    // material is that of what another entity draws in its place, which it waits for alike.
    COG_THREADSAFE cog_material_lods (*material_lods_create)(cog_resource res, const cog_material *materials, uint32_t count);
    COG_THREADSAFE cog_material_lods (*material_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*material_lods_get_count)(cog_material_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*material_lods_destroy)(cog_material_lods lods);

    cog_component (*smallest_size_component)(void);   // holds a cog_smallest_size

    // Shadows. They need cog_shadows_register, which cog_plugin_register_builtins_3d calls.
    // A cog_light with cast_shadows, a directional or a spot light, casts the shadow of what it lights: each entity with a
    // mesh, and each terrain, that shares a layer with it, whatever layers the camera shows, by both faces, unless its
    // material is blended or writes no depth. The first such light a scene has, hidden or not, has every shader that
    // receives compiled once more: a lamp to be lit later is placed as the level loads, its entity hidden.
    cog_component (*no_shadow_component)(void);   // no data: its entity casts nothing. Not those below it. It still receives
    cog_component (*camera_shadows_component)(void);   // holds a cog_camera_shadows, on a camera's entity
    // Every field counts from the next frame drawn. Refused whole, with the last error and nothing changed, for a field
    // outside its range, for NULL, and where no shadows are registered. A struct filled from nothing is not the
    // defaults: begin from get_shadow_settings.
    // Each depth_bits, slope_bias and constant_bias that is new has each material make a pipeline, which it keeps, so
    // they are not for changing at every frame. While those compile, maps are drawn by the old ones.
    COG_THREADSAFE void (*set_shadow_settings)(const cog_shadow_settings *settings);
    COG_THREADSAFE cog_shadow_settings (*get_shadow_settings)(void);   // what was last set, or the defaults; all zeros where no shadows are registered
    // For a pipeline of the game's own, as scene_api->render_forward calls it: draws the maps that camera's picture
    // reads, a pass for each that shows another than it holds, and makes pass, its colour pass, read them, by
    // is_shadowed and bindings 4 to 7. Before the call pass has its camera, which is camera, its targets' textures,
    // whose size is size, and its detail and its level_choice where it gives them, since what it shows is found first:
    // a light that lights nothing in it has no map. And it has its own bindings, 0 to 3, which the maps' passes get
    // too, for the shaders that declare them: a spot light's map is drawn once in a frame, with those of one of the
    // cameras that see it, so all of a scene's give the same ones.
    // Called in the render, outside any pass, once for each camera, and that camera's pass is drawn before it is called for
    // the next, by scene_api->render_forward too, since cameras share the maps. In a scene that never had a light that
    // asks pass is left as it is, and where no shadows are registered the call does nothing. Refused, with the last error
    // and pass as it is, for an entity without a camera, for a pass of another camera or of matrices of its own, for one
    // that has one of those bindings set, as one given them before has, for another size than its targets', and inside a
    // pass.
    void (*draw_shadows)(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass);
    // For a plugin whose include declares a struct that materials' uniforms have: values are what such a uniform of group 1
    // holds where a material sets none of it, in every shader, by type, the struct's name in WGSL, its bytes as WGSL lays
    // them out, copied, and zeros past their end. Called once, before a shader with the struct is made. Refused, with the
    // last error, for a NULL type, and for values that are empty.
    COG_THREADSAFE void (*material_set_struct_defaults)(const char *type, cog_bytes values);

    cog_component (*fog_component)(void);              // cog_fog's, on a camera's entity
    COG_THREADSAFE cog_fog (*get_default_fog)(void);   // the defaults beside cog_fog's fields
} cog_scene_api;

#define COG_SCENE_API         "cog.scene"
#define COG_SCENE_API_VERSION COG_VERSION_NUM(2, 0, 0)

static inline const cog_scene_api *cog_scene_api_get(void);   // the registered scene at this header's version, or NULL

// Registers scene's plugin, which cog_plugin_register_builtins does after ecs's: cog's scene, under COG_SCENE_API, in
// the place of whatever is there. Requires core, ecs, gfx, platform and audio. It registers scene's components with
// ecs, so ecs's plugin comes before it, and a game's own components after: without ecs, or with a component of one of
// their names, it ends the process with a fatal log.
COG_API void cog_scene_builtin_register(void);

// Registers the loader of materials' files with core, for "*.material.json": each a material, had by
// scene_api->material_get, with what is its own under sub-ids, "gold.material.json#base_color_texture". Its keys, all of
// which may be left out: "shader", "features", "textures", "samplers", "vars", "blend", "cull", "depth_compare",
// "depth_write", "alpha_cutoff" and "instance_component". See architecture.md, Scene, Materials.
// cog_plugin_register_builtins_3d calls it, and cog_plugin_register_builtins does not. It needs core registered before
// it, and scene, gfx and ecs by the time a material loads. A material is PENDING until its shader has compiled, and so
// until there is a device.
COG_API void cog_material_loader_register(void);

// Registers shadows with scene, after cog_scene_builtin_register and before any other call of scene's: after one that
// makes or gets a scene, a mesh or a material, it ends the process with a fatal log. cog_plugin_register_builtins_3d
// calls it, and cog_plugin_register_builtins does not: a static or web game that calls neither carries nothing of them,
// its lights cast none, and the first that asks is logged, once, with what to call.
COG_API void cog_shadows_register(void);

// A list whose first level is the mesh scene_api->mesh_create would make of the same arguments, and the rest made from it
// by settings, NULL = the defaults of a cog_mesh_lods_settings. They share its buffers and go with the list. A mesh of too
// few triangles, or one that loses too much of its area as it is simplified, as leaves and hair do, has fewer, or none, and
// the list is then of the mesh alone. It is worked out in the call, about 1 ms for 1000 triangles natively. Each level's
// triangles are in an order of cog's, so a mesh whose own order shows, a blended one, is better given levels of the game's.
// What joints bend is made so that it still bends, but its sizes go by its box as it is stored: one that its skin draws
// much larger or smaller is better stored as large as it is drawn. Refused as mesh_create is, and, with 0 and the last
// error, for settings out of their range; scene_api->mesh_update refuses its meshes. Needs scene and gfx registered. A
// static or web game that does not call it, and registers no loader of models, carries nothing of what makes them.
COG_API COG_THREADSAFE cog_mesh_lods cog_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_lods_settings *settings);

static inline const cog_scene_api *cog_scene_api_get(void) {
    return (const cog_scene_api *)cog_api_get(COG_SCENE_API, COG_SCENE_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_SCENE_H
