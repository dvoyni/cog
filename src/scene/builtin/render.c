// Drawing a scene (api.md, scene; architecture.md, Scene, Render pipelines, Time and animation, Materials, Instancing
// and Cameras): a scene's update, the frame's CPU work, the work all pipelines share, done at the frame's first draw of
// the scene, and the forward pipeline, a "color" pass per camera in order, each drawn by scene_draw in one gfx
// pass, in the render callback.
//
// A scene's update advances its clock by the time since its last update, or since it was made, by
// platform_api->loop_time, times its time scale, triggers COG_SCENE_UPDATE_HOOK, derives what its sprite and text
// entities need (sprite.c, text.c), settles its world's tree, derives world transforms, shown and bounds below what
// changed (transform.c), packs the data of each animation its entities play once (animation.c), derives the entity rows
// of what draws from them (entity.c), sorts its cameras, collects its lights in world space, and moves its sound
// emitters and the listener to their entities. The frame's first draw uploads the animation data the last update
// packed, once for every view, syncs the scene's mirror (mirror.c), and keeps each entity of the mirror's chunks that
// is shown, in some layer, with a mesh and a material both ready, and not wholly outside its clip: its slot in the
// mirror, its world bounds, its cog_bounds or, before its update gave it one, its mesh's under its world transform, and
// its look: its mesh, its material, that one's instance component, the atlas its sprite or text draws from and whether
// its world transform mirrors it, held once for all sharing it, as are the looks of the levels of its lists.
// One with cog_local_bounds and no mesh is kept too where COG_SCENE_DRAW_HOOK has subscribers, who may have it drawn.
// Many chunks are gone through on several threads at once, each entity kept at its slot. The slots kept are then listed
// in tree order, depth first over the forest with its roots in order, then those outside the tree by entity index: each
// entity has a number in that order, so they are put in their places, not sorted. It also keeps each camera's visible
// lights.
//
// The first draw of a view in a frame lays it out, and later draws of that view, such as a second pipeline's, reuse it:
// the entities in its layers whose world bounds reach its frustum and that do not stand under their smallest size in it,
// the rest culled, many culled on several threads at once, each that has levels of detail by the one for how large it
// stands in the view, and where that one is still coming by the one before too, each with its share of the pixels, as
// has what is vanishing under its smallest size, or where it comes at once by a margin from the one its camera chose in
// the last frame (levels.c), a light's view by the measure and the choice of the camera it serves, or by the simplest
// where its pass asks for it, ordered opaque first, front to back, then the others by cog_draw_order, then back to
// front, those at one order and depth in tree order.
// Each has a number that says so, and they are ordered by its bytes, comparing none, neighbours of one number and look
// as one, or left where tree order is already that, as in a 2D scene at one depth. They are batched into instanced
// draws of entities sharing a mesh, a material and the atlases they draw from, mirrored ones and the levels of those
// that fade apart. Opaque entities batch whatever their order; the others only in runs, so their order holds. The
// layout is group 0's one buffer for the view, kept until the next prepare, since WebGPU applies a frame's buffer
// writes before its draws: the view with the scene's time and ambient light, the lights the view sees, then the
// indices, each instance's slot in the mirror and its share, one draw's after another's, bound once for the view: a
// draw reads its own from its first instance, so a view of many draws makes no bind group for each. Each draw binds the
// mirror's buffer of its material's instance component where that changes, beside the mirror's other columns, its
// material's group 1 where the material changes, and its atlas in group 3 where the atlas changes.
//
// Once a view is culled COG_SCENE_DRAW_HOOK's subscribers, where there are any, are told what it draws and may give
// those entities joints' matrices and moved vertices, kept for the views laid out after it until the next prepare, in
// one buffer (moved.c). Where a view shows an entity given any, its indices are followed by as many more, a number that
// leads each instance to its own, and its draws bind that buffer at binding 7, but for sprites and texts, which bind
// the mirror's there. Once those numbers are written what is new in the buffer goes up, and
// COG_SCENE_MOVE_VERTICES_HOOK's subscribers write the vertices.
//
// They may also have an entity drawn a number of times in that view alone, as another mesh too (drawing.c), and one
// that fades for each of its two levels by itself. It then has a look of its own, numbered, so it is sorted and
// batched as any other, apart from those drawn as they are, and its slot, with its share, is among its draw's indices
// once for each time. Its numbers stand where the others' do, and its draw binds nothing that moves vertices, so that
// a shader bending its mesh by joints leaves it as it is.
//
// A sun's view, drawn for a shadow map, is culled by planes it is given in place of its frustum's, those of what can
// darken the picture (shadow_fit.c), so that what stands between the sun and it is kept however far off. What has a
// cog_no_shadow, or stands under the shadows' smallest size in the camera's picture, is then left out, and the near
// plane put right before the nearest of what casts, before the hook's subscribers are told of it (shadows.c has it
// drawn). A spot light's keeps its near plane and is culled by it, as any view's (shadow_spots.c). The camera's own
// view is laid out before them, to tell whether it shows anything that a light lights and that reads shadows, and is
// then drawn as it was laid out.
//
// A draw begins its gfx pass first, sets the viewport of a camera that has one, and draws with the pipeline its
// material makes for the pass's name, its mesh's layout and the formats the pass draws into, with the pass's own
// bindings in group 2. A camera's projection takes its aspect from its viewport's size in pixels.
//
// The forward pipeline draws the scene's cameras in order, each into its own target or the pipeline's, with a depth
// buffer kept with the scene for each target, its size and made again when that changes, which every camera drawing
// into the target shares; one no camera drew into in the last frame goes. A camera clears colour and depth unless it
// keeps them, but for the first camera drawing into a target in a frame, which always clears all of its depth, since
// what it holds is the last frame's. A pass's load clears the whole target, so a camera whose viewport leaves part of
// it out clears its viewport by drawing "cog:shaders/clear" over it instead, keeping the rest. In fog what it clears to
// takes the fog of its far plane (fog.c), as in a game's own pass that asks for it by fogs_background, and where that
// thins with height "cog:shaders/fog_background" is drawn over the viewport, before all that does not hide it. Each of
// the pipeline's passes draws the scene's debug shapes last (debug.c); scene_draw_debug draws them for a game's own
// pass in a gfx pass of its own, over what the pass's targets hold.
//
// A device loss takes scene's own GPU objects with it, which no id's reload makes again. The first prepare after it
// lets go of the shaders' variants, made again as they are first drawn with once their shaders are back, and of the
// scene's depth buffers, made again as each camera draws; the update makes each glyph mesh that went again once its
// glyphs are back, its entities drawing nothing until then; the mirror copies every chunk again into buffers made
// again, group 0's other buffers are made each frame anyway, the materials' pipelines and the viewport clears' are made
// again as they are first drawn with, and debug's buffers and pipelines as they are first drawn.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "scene/level_pixels.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// cog:wgsl/scene's structs, as WGSL lays them out.
typedef struct gpu_scene {
    cog_mat4 view, projection;
    cog_vec3 camera_position;
    float time;
    cog_vec3 ambient_light;
    uint32_t light_count;
    cog_vec4 detail;
    cog_vec3 up;
    scene_fog_numbers fog;
} gpu_scene;

static_assert(sizeof(gpu_scene) == 240 && offsetof(gpu_scene, fog) == 188);

// WebGPU's default minimum offset alignment for uniform and storage bindings, which every device accepts.
constexpr uint32_t binding_alignment = 256;

// Where the lights start in a view's buffer, after the scene's data at 0.
constexpr uint32_t lights_at = binding_alignment;

static uint32_t aligned(uint32_t size, uint32_t to) {
    return (size + to - 1) / to * to;
}

// The bytes the lights binding spans for count lights: at least one, zeroed where there are none, since a binding
// cannot be empty.
static uint32_t lights_size(uint32_t count) {
    return (count ? count : 1) * (uint32_t)sizeof(scene_light);
}

// What entities a prepare kept draw with, held once for all sharing it: their mesh and material, both ready, and what
// those a subscriber had drawn by number draw with.
typedef struct look {
    cog_mesh mesh;
    cog_material material;
    const scene_mesh *drawn; // NULL for entities with no mesh, which draw only as a subscriber has them drawn
    float diagonal_squared;  // of its mesh's own box, with a mesh
    bool blended;           // its material blends: drawn by draw order, then back to front
    cog_component instance; // its material's instance component, 0 for none
    scene_atlas atlas;      // what a sprite or text draws from, bound in group 3; zeros for none
    bool mirrored;          // its entities' world transforms mirror it, a sprite's or text's never counted
    scene_fade_state fade;  // its material's, NONE where nothing fades
    bool numbered;          // its entities are drawn by scene_api->drawing_add, each instance with a number
    const scene_given *given; // what was given with their drawings, of the same content, bound in group 3; NULL for
                              // nothing, as with an atlas
    uint32_t first_levels;    // those of its entities that have a list of levels, by their place among the render's
                              // plus 1, a chain of one for each list; 0 for none
} look;

// Whether look p is a sprite's or a text's.
static bool is_sprite_or_text(const look *p) {
    return p->atlas.texture.id;
}

// Set in a look's place among the render's for a level of what fades, which draws apart from the look's others, by a
// variant of its own.
constexpr uint32_t fading_look = 1u << 31;

// An opaque node's key is its look's place above this bit, which one that fades has set, and its depth below.
constexpr uint64_t fading_key = 1ull << 32;

// An entity a prepare kept, at its slot in the mirror: its look, among the prepare's, its full mesh's where it has a
// list of levels, and its world bounds. Small, as every frame writes and reads one for each. One not kept has no
// entity.
typedef struct prepared {
    cog_entity entity;
    uint32_t layers;
    uint32_t look;
    int32_t draw_order; // its cog_draw_order's, 0 without one
    uint32_t levels : 31; // those of its list of levels, by their place among the prepare's plus 1, 0 for none
    uint32_t is_level_kept : 1; // for the next frame: where it switches at once, one that has a list, or a smallest
                                // size that was set
    float size_squared; // the diagonal of its full mesh's own box times its largest scale in the world, squared
    float box_size_squared; // the same of the box it is culled by, INFINITY for a thing with no size to go by: one with
                            // no mesh, a sprite, a text and a box of no size
    float over_smallest_squared; // how many times its smallest size it is where a metre covers a pixel, squared,
                                 // INFINITY with a smallest size of 0
    cog_box bounds;
} prepared;

// What a view draws from: its view and projection, the layers it draws, 0 read as 1, its camera, {0} for matrices of a
// pass's own, its measure of detail, with the camera whose levels it takes, how it picks among them, and its camera's
// fog, the same in every pass of that, so that they share its layout.
typedef struct view {
    cog_mat4 view, projection;
    cog_vec3 position;
    uint32_t layers;
    cog_entity camera;
    cog_scene_detail detail;
    cog_scene_level_choice level_choice;
    scene_fog_numbers fog;
    uint32_t effects; // the scene_effects its camera asks for, in 32 bits to leave no padding for is_same_view to read
} view;

// One instanced draw of a view: count instances, one of each entity but of those numbered, sharing a mesh, a material
// and an atlas, from first in its layout's order, and where it sorts among opaque draws: its nearest entity's depth and
// tree order.
typedef struct batch {
    uint32_t first, count;
    uint32_t look; // its first entity's
    bool is_fading; // its instances are levels of entities that fade
    uint32_t depth; // depth_key's
    uint32_t tree;
} batch;

// A target's depth buffer, of its size and samples, and the frame the forward pipeline last drew a camera into it in.
typedef struct depth_buffer {
    cog_gfx_texture target;
    cog_gfx_texture texture;
    cog_size size;
    uint32_t samples;
    uint64_t frame;
} depth_buffer;

// The depth buffers' format.
constexpr cog_gfx_format depth_format = COG_GFX_FORMAT_DEPTH32F;

// How a view being laid out sees a node: not at all, being of another layer, at a level with no mesh, drawn no times or
// casting no shadow into its map; outside its frustum or under its smallest size; within it with no mesh, which only a
// subscriber has drawn; or drawn.
typedef enum node_visibility : uint8_t { UNSEEN, CULLED, UNMESHED, OPAQUE, BLENDED } node_visibility;

// A node as such a view sees it: the key it sorts by, as an entry's, and its look, both for one drawn alone. One that
// fades has a share, and a second: from a level into the next its fuller level is in the first, and alone the second is
// UNSEEN.
typedef struct seen_node {
    uint64_t key;
    uint32_t look;
    node_visibility visibility;
    uint8_t share; // of a level that fades, as the top 8 bits of its instance's index have it, 0 for any other
} seen_node;

// Nodes of one key and look in a view's layout, neighbours in the tree's order, as they sort, by key alone: opaque
// ones, by look, so those batching together are neighbours, then front to back; the others, by draw order, then back to
// front. Those of one key keep the order they were listed in, the tree's, so neighbours of one key stay together and
// sort as one: a layer of tiles, or an emitter's particles. A level of one that fades is an entry of its own.
typedef struct entry {
    uint64_t key;
    uint32_t first; // the first of its nodes, by its place among the prepared nodes in tree order, its share above it
                    // as an index has it
    uint32_t look;  // with fading_look for a level of one that fades
} entry;

// A view's draws in a frame, as its first draw laid them out, and their buffer: 0 with nothing to draw.
typedef struct layout {
    view v;
    cog_gfx_buffer buffer;
    uint32_t lights;
    // The slots of the entities drawn, one for each instance, draw by draw, each with its share in its top 8 bits.
    uint32_t *order;
    uint32_t order_count, order_capacity;
    // Room for every prepared entity, and every second of one, in each: the slots of those culled, and the draws.
    uint32_t *culled;
    batch *batches;
    uint32_t culled_count, batch_count, capacity;
    uint32_t second_count;   // the entities drawn at two levels, as they fade from one into the other; until it is laid
                             // out, all that fade
    uint32_t repeated_count; // of its order, by number, beyond one for each entity
    // Whether an entity it draws was given joints' matrices or moved vertices, and whether one is drawn by number:
    // where either, a number for each instance, leading to what it was given or its own, follows its order.
    bool has_moved, has_numbers;
} layout;

// What a view shows, as COG_SCENE_DRAW_HOOK's subscribers are told of it, a row for each entity, and two for one that
// fades, one after the other: the entity, what the row draws, its place among the render's seen nodes, where its
// joints' matrices and its moved vertices begin, and the number of what was written for it to the GPU.
typedef struct told_view {
    cog_entity *entities;
    cog_mesh *meshes;
    cog_material *materials;
    uint32_t *seen;
    uint32_t *first_joints, *first_vertices; // in one block at first_joints
    uint64_t *versions;
    uint32_t count, capacity;
} told_view;

struct scene_render {
    cog_world world;
    scene_mirror *mirror;
    double time; // on the scene clock
    float time_scale;
    cog_vec3 ambient_light;
    double updated_at; // by platform_api->loop_time, when it was last updated, or made before its first update
    uint64_t frame;   // the loop's frame it was last prepared in, 0 for none
    // What that prepare kept, by slot in the mirror, and the views laid out since, their arrays kept for the next
    // frame's.
    prepared *nodes;
    uint32_t *ordered; // the count slots kept, in tree order
    uint32_t count, capacity;
    // Room for all that a layout draws in each, to order its opaque and its blended ones in: kept, since an arena would
    // take memory this large from the system again every frame.
    entry *opaque, *blended, *spare;
    uint32_t entry_capacity;
    uint32_t *run_counts;    // a layout's entries' nodes, each at its entry's first
    seen_node *seen_nodes;   // the count nodes as a layout's view sees them, in tree order, then the second of each that
                             // has one, count places after its first
    look *looks;
    uint32_t look_count, look_capacity;
    // A table over the looks a gather found, kept for the next frame's: each one's place plus 1, 0 for none, where its
    // hash leads or at the first free one after. At most half of it is taken.
    uint32_t *look_table;
    uint32_t look_table_capacity; // a power of 2
    cog_detail_settings settings; // the frame's
    scene_levels *levels; // of the looks' entities that have a list
    uint32_t levels_count, levels_capacity;
    uint32_t newest_switching; // the newest generation of the entities kept whose level is, 0 for none
    scene_kept_levels *kept_levels; // of the cameras drawn in the frame it was last prepared in and the one before
    uint32_t *tree; // by entity index: its number in tree order, UINT32_MAX outside the tree
    uint32_t tree_capacity;
    uint32_t *places; // by number in tree order, those outside the tree after it by entity index: its slot
    uint32_t place_capacity;
    cog_query animated;                     // cog_animation_state where it draws: the update packs its animations
    scene_animation_data animation_data;     // the last update's
    cog_gfx_buffer animation_buffer;         // the last prepare's upload of it
    scene_lights lights;
    scene_cameras cameras;
    layout *layouts;
    uint32_t layout_count, layout_capacity;
    depth_buffer *depths;
    uint32_t depth_count, depth_capacity;
    uint64_t losses; // the device losses taken at that prepare
    cog_hook update_hook;
    cog_hook draw_hook; // got at the first prepare, once the loop has started, so {0} where nobody subscribed
    scene_moved moved;  // what the draw hook's subscribers gave since that prepare
    told_view told;          // the last view, NULLs where nobody subscribed
    bool calling_draw_subscribers;
    scene_drawing_list drawings; // what they gave that view
    cog_gfx_buffer zeros; // a scene_mesh_pipeline's, made by the first draw that reads them
};

static uint64_t frames_prepared, group_0_uploads;

static cog_kept_metric update_time = {"cog.scene.update", COG_METRIC_SECONDS, false};
static cog_kept_metric draw_time = {"cog.scene.draw", COG_METRIC_SECONDS, false};
static cog_kept_metric entities_drawn = {"cog.scene.drawn", COG_METRIC_COUNT, false};

scene_render *scene_render_make(cog_world world) {
    scene_render *r = core_api->alloc_zero(sizeof *r);
    r->world = world;
    r->mirror = scene_mirror_make(world);
    r->look_table_capacity = 32;
    r->look_table = core_api->alloc_zero(r->look_table_capacity * sizeof *r->look_table);
    // Those that draw, as the mirror's.
    const cog_term animated[] = {{scene_components.animation_state, COG_TERM_READONLY},
                                        {scene_components.world_transform, COG_TERM_READONLY},
                                        {scene_components.entity, COG_TERM_READONLY}};
    r->animated = ecs_api->query_create(world, animated, 3);
    r->update_hook = cog_hook_get(COG_SCENE_UPDATE_HOOK);
    r->time_scale = 1;
    r->updated_at = platform_api->loop_time();
    ecs_api->world_set_time(world, r->time);
    return r;
}

void scene_render_free(scene_render *r) {
    const cog_core_api *core = core_api;
    for (uint32_t i = 0; i < r->layout_capacity; i++) {
        layout *l = &r->layouts[i];
        gfx_api->buffer_destroy(l->buffer);
        core->free(l->order);
        core->free(l->culled);
        core->free(l->batches);
    }
    core->free(r->layouts);
    for (uint32_t i = 0; i < r->depth_count; i++) gfx_api->texture_destroy(r->depths[i].texture);
    core->free(r->depths);
    core->free(r->nodes);
    core->free(r->ordered);
    core->free(r->opaque);
    core->free(r->blended);
    core->free(r->spare);
    core->free(r->run_counts);
    core->free(r->seen_nodes);
    core->free(r->looks);
    core->free(r->look_table);
    core->free(r->levels);
    scene_free_kept_levels(&r->kept_levels, 0);
    core->free(r->tree);
    core->free(r->places);
    core->free(r->told.entities);
    core->free(r->told.meshes);
    core->free(r->told.materials);
    core->free(r->told.seen);
    core->free(r->told.first_joints);
    core->free(r->told.versions);
    scene_drawing_list_free(&r->drawings);
    scene_moved_free(&r->moved);
    gfx_api->buffer_destroy(r->zeros);
    scene_mirror_free(r->mirror);
    scene_query_destroy(r->world, r->animated);
    scene_animation_data_free(&r->animation_data);
    gfx_api->buffer_destroy(r->animation_buffer);
    scene_lights_free(&r->lights);
    scene_cameras_free(&r->cameras);
    core->free(r);
}

uint64_t scene_frames_prepared(void) {
    return frames_prepared;
}

uint64_t scene_group_0_uploads(void) {
    return group_0_uploads;
}

uint32_t scene_get_look_count(cog_scene scene) {
    scene_render *r = scene_get_render(scene, __func__);
    return r ? r->look_count : 0;
}

const scene_upload *scene_uploads(cog_scene scene) {
    scene_render *r = scene_get_render(scene, __func__);
    return r ? scene_mirror_uploads(r->mirror) : nullptr;
}

scene_upload scene_instance_uploads(cog_scene scene, cog_component component) {
    scene_render *r = scene_get_render(scene, __func__);
    return r ? scene_mirror_instance_uploads(r->mirror, component) : (scene_upload){};
}

scene_lights *scene_get_lights(cog_scene scene, const char *call) {
    scene_render *r = scene_get_render(scene, call);
    return r ? &r->lights : nullptr;
}

scene_cameras *scene_get_camera_list(cog_scene scene, const char *call) {
    scene_render *r = scene_get_render(scene, call);
    return r ? &r->cameras : nullptr;
}

// The clock and the ambient light.

void scene_set_time_scale(cog_scene scene, float scale) {
    scene_render *r = scene_get_render(scene, "scene_api->set_time_scale");
    if (!r) return;
    if (!isfinite(scale)) {
        core_api->fail_at_call("scene_api->set_time_scale", "scale is %g, not a finite number", (double)scale);
        return;
    }
    r->time_scale = scale;
}

double scene_get_time(cog_scene scene) {
    scene_render *r = scene_get_render(scene, "scene_api->get_time");
    return r ? r->time : 0;
}

void scene_set_ambient_light(cog_scene scene, cog_vec3 color) {
    scene_render *r = scene_get_render(scene, "scene_api->set_ambient_light");
    if (r) r->ambient_light = color;
}

// Preparing.

// Room for size bytes at a bindable offset, at least a vec4f's, as the built-in shaders declare.
static uint32_t room_for(uint32_t size) {
    return aligned(size > 16 ? size : 16, binding_alignment);
}

// "cog:materials/default", which a node with a mesh and no material draws: an embedded id, whose handle never changes.
static cog_material default_material(void) {
    static cog_material material; // the main thread's
    if (!material.id) material = scene_material_get("cog:materials/default");
    return material;
}

// What an entity drawing mesh, mirrored or not, and material from atlas, with lods, draws with: its look's place among
// the render's, scene_no_look while either is not ready, and its levels', as prepared has it.
typedef struct found_look {
    cog_mesh mesh;
    cog_material material;
    scene_atlas atlas;
    scene_entity_lods lods;
    bool mirrored;
    bool is_switching; // it goes or comes, or one of its levels comes, at once
    uint32_t place;
    uint32_t levels;
    float diagonal_squared; // its look's
} found_look;

// The looks one thread's share of a gather found, each at its hash's place, the last to land there: so entities whose
// looks alternate, as a game's sprites of several atlases or its many kinds of mesh do, take the locks a lookup takes
// once each, not every time two neighbours differ. last is the last entity's, as neighbours mostly share theirs.
constexpr uint32_t found_look_bits = 7;
typedef struct found_looks {
    found_look items[1u << found_look_bits];
    const found_look *last;
    look looked_up; // the last mesh and material looked up, drawn NULL while the mesh is not ready
    bool usable;    // whether that material is
} found_looks;

// A gather over the mirror's chunks, on several threads.
typedef struct gathering {
    scene_render *render;
    const cog_chunk *chunks;
    const uint32_t *starts;
    cog_material unnamed; // what an entity with a mesh and no material draws
    const char *call;
    cog_mutex looks; // guards render's looks
} gathering;

// The diagonal of box, squared.
static inline float get_diagonal_squared(cog_box box) {
    const cog_vec3 diagonal = cog_vec3_sub(box.max, box.min);
    return cog_vec3_dot(diagonal, diagonal);
}

// Looks mesh, 0 for none, and material up for g, unless found last looked them up: false while either is not ready, a
// stale one failing the call.
static bool look_up(const gathering *g, found_looks *found, cog_mesh mesh, cog_material material) {
    const char *call = g->call;
    look *l = &found->looked_up;
    if (mesh.id != l->mesh.id) {
        l->mesh = mesh;
        l->drawn = scene_mesh_ready(mesh, call);
        if (l->drawn) l->diagonal_squared = get_diagonal_squared(scene_mesh_get_bounds(mesh));
    }
    if (mesh.id && !l->drawn) return false;
    if (material.id != l->material.id) {
        l->material = material;
        cog_material_desc desc;
        found->usable = scene_material_ready(material, &l->instance, &l->fade, call) &&
                        scene_material_desc(material, &desc, call);
        l->blended = found->usable && desc.blend != COG_GFX_BLEND_NONE;
        if (!g->render->settings.fade) l->fade = SCENE_FADE_NONE;
    }
    return found->usable;
}

// Adds a look to r's, giving its place.
static uint32_t add_look(scene_render *r, const look *added) {
    if (r->look_count == r->look_capacity) {
        r->look_capacity = r->look_capacity ? r->look_capacity * 2 : 16;
        r->looks = core_api->realloc(r->looks, r->look_capacity * sizeof *r->looks);
    }
    uint32_t place = r->look_count++;
    r->looks[place] = *added;
    return place;
}

// How looks a and b sort: by material, mesh, atlases, mirroring, whether they are numbered and what they were given; 0
// for two that batch together.
static int compare_looks(const look *a, const look *b) {
    int order = scene_compare_numbers(a->material.id, b->material.id);
    if (!order) order = scene_compare_numbers(a->mesh.id, b->mesh.id);
    if (!order) order = scene_compare_numbers(a->atlas.texture.id, b->atlas.texture.id);
    if (!order) order = scene_compare_numbers(a->atlas.icon_texture.id, b->atlas.icon_texture.id);
    if (!order) order = scene_compare_numbers(a->mirrored, b->mirrored);
    if (!order) order = scene_compare_numbers(a->numbered, b->numbered);
    return order ? order : scene_given_compare(a->given, b->given);
}

// A look's hash, the higher its bits the better mixed: multiplied, so that ids apart in any bits are apart in those.
// Looks apart by their icons' texture alone share one.
static inline uint64_t hash_look(cog_mesh mesh, cog_material material, cog_gfx_texture texture, bool mirrored) {
    return ((mesh.id * 31 + material.id) * 31 + texture.id * 2 + mirrored) * 0x9e3779b97f4a7c15;
}

// Where r's table holds wanted's place, or is free for it.
static uint32_t *find_table_entry(const scene_render *r, const look *wanted) {
    const uint32_t mask = r->look_table_capacity - 1;
    uint32_t at = (uint32_t)(hash_look(wanted->mesh, wanted->material, wanted->atlas.texture, wanted->mirrored) >> 32);
    while (r->look_table[at & mask] && compare_looks(&r->looks[r->look_table[at & mask] - 1], wanted)) at++;
    return &r->look_table[at & mask];
}

// Makes r's table have room for one look more. For a gather, before any look is added by number.
static void reserve_table_entry(scene_render *r) {
    if (r->look_count * 2 < r->look_table_capacity) return;
    r->look_table_capacity *= 2;
    core_api->free(r->look_table);
    r->look_table = core_api->alloc_zero(r->look_table_capacity * sizeof *r->look_table);
    for (uint32_t i = 0; i < r->look_count; i++) *find_table_entry(r, &r->looks[i]) = i + 1;
}

static inline bool is_same_lods(scene_entity_lods a, scene_entity_lods b) {
    return a.meshes.id == b.meshes.id && a.materials.id == b.materials.id;
}

static inline bool is_look_of(const found_look *f, cog_mesh mesh, cog_material material, const scene_atlas *atlas,
                              scene_entity_lods lods, bool mirrored) {
    return f->mesh.id == mesh.id && f->material.id == material.id && is_same_lods(f->lods, lods) &&
           f->mirrored == mirrored && !memcmp(&f->atlas, atlas, sizeof *atlas);
}

// The place among g's render's looks of wanted, told by its mesh, its material, its atlas and its mirroring: one any
// thread added, which needs no looking up, or a new one. scene_no_look while its mesh or its material is not ready, a
// stale one failing the call. With the lock on looks held, so that one thread alone looks each up, and searches the
// table once.
static uint32_t find_place(const gathering *g, found_looks *found, const look *wanted) {
    scene_render *r = g->render;
    reserve_table_entry(r);
    uint32_t *entry = find_table_entry(r, wanted);
    if (!*entry && look_up(g, found, wanted->mesh, wanted->material)) {
        found->looked_up.atlas = wanted->atlas;
        found->looked_up.mirrored = wanted->mirrored;
        *entry = add_look(r, &found->looked_up) + 1;
    }
    return *entry - 1; // scene_no_look for none
}

// The levels of lods for the entities of the look at place among g's render's, as prepared has them: those any thread
// added, or new ones, each level's look found as an entity's is. 0 where the list of meshes is not ready, or no longer
// the one that the look's mesh is of, as one set since the update; and with no list of materials, or one not ready,
// every level has the look's. With the lock on looks held.
static uint32_t find_levels(const gathering *g, found_looks *found, uint32_t place, scene_entity_lods lods) {
    scene_render *r = g->render;
    look wanted = r->looks[place];
    for (uint32_t i = wanted.first_levels; i; i = r->levels[i - 1].next)
        if (is_same_lods(r->levels[i - 1].lods, lods)) return i;
    // The update has told of a stale one.
    const scene_mesh_lods *list = scene_find_mesh_lods(lods.meshes, nullptr);
    if (!list || list->items[0].mesh.id != wanted.mesh.id) return 0;
    const scene_material_lods *materials = scene_find_material_lods(lods.materials, nullptr);
    scene_levels levels = {.lods = lods,
                           .next = wanted.first_levels,
                           .count = list->count,
                           .items[0] = {.look = place, .fade = wanted.fade}};
    const scene_mesh *drawn = wanted.drawn;    // the last level's that has one ready
    cog_material drawn_with = wanted.material; // that level's
    float pixels = INFINITY;                   // the last level's
    for (uint32_t i = 1; i < list->count; i++) {
        const cog_mesh_lod *lod = &list->items[i];
        const uint32_t triangles = (drawn->index_count ? drawn->index_count : drawn->vertex_count) / 3;
        scene_level *level = &levels.items[i];
        pixels = scene_find_level_pixels(lod->pixels, pixels, triangles, list->triangle_pixels);
        // As the level before it, which stands in for it until it is ready.
        *level = level[-1];
        level->pixels_squared = pixels * pixels;
        if (materials) wanted.material = materials->items[i].id ? materials->items[i] : g->unnamed;
        uint32_t found_place = scene_no_look;
        if (lod->mesh.id) {
            levels.simplest = i;
            wanted.mesh = lod->mesh;
            found_place = find_place(g, found, &wanted);
            if (found_place == scene_no_look) continue;
        }
        // Nor is it ready while what its material binds is not, or nothing would be drawn in the place of both; with no
        // mesh, that is the material of what another entity draws there. One with the material of the level before it
        // need not be asked about: that one would stand in for it in vain.
        if (wanted.material.id != drawn_with.id && !scene_material_has_ready_bindings(wanted.material, g->call))
            continue;
        level->look = found_place;
        level->fade = SCENE_FADE_READY;
        if (!lod->mesh.id) continue;
        drawn = r->looks[found_place].drawn;
        drawn_with = wanted.material;
        level->fade = r->looks[found_place].fade;
    }
    scene_find_level_fades(&levels, &r->settings);
    r->levels = scene_make_room(r->levels, &r->levels_capacity, r->levels_count + 1, sizeof *r->levels);
    r->levels[r->levels_count++] = levels;
    return r->looks[place].first_levels = r->levels_count;
}

// What an entity of mesh, 0 for none, mirrored or not, and material with atlas, NULL for none, and lods draws with:
// what found holds, or else what g's render's looks give.
static inline const found_look *find_look(gathering *g, found_looks *found, cog_mesh mesh, cog_material material,
                                          const scene_atlas *atlas, scene_entity_lods lods, bool mirrored) {
    static const scene_atlas none;
    if (!atlas) atlas = &none;
    if (found->last && is_look_of(found->last, mesh, material, atlas, lods, mirrored)) return found->last;
    found_look *item = &found->items[hash_look(mesh, material, atlas->texture, mirrored) >> (64 - found_look_bits)];
    found->last = item;
    if (is_look_of(item, mesh, material, atlas, lods, mirrored)) return item;
    *item = (found_look){mesh, material, *atlas, lods, mirrored};
    core_api->mutex_lock(&g->looks);
    item->place = find_place(g, found, &(look){.mesh = mesh, .material = material, .atlas = *atlas,
                                               .mirrored = mirrored});
    if (item->place != scene_no_look) {
        const look *shown = &g->render->looks[item->place];
        item->diagonal_squared = shown->diagonal_squared;
        item->is_switching = shown->fade == SCENE_FADE_NONE;
        if (lods.meshes.id) item->levels = find_levels(g, found, item->place, lods);
        if (item->levels) item->is_switching |= g->render->levels[item->levels - 1].is_switching;
    }
    core_api->mutex_unlock(&g->looks);
    return item;
}

// The columns of a mirror's chunk an entity is kept from, NULL for each it lacks.
typedef struct kept_from {
    const cog_world_transform *worlds;
    const scene_gpu_entity *own;
    const cog_mesh *meshes;
    const cog_material *materials;
    const cog_sprite_data *sprites;
    const cog_animation_state *playing;
    const cog_bounds *bounds;
    const cog_local_bounds *local_bounds;
    const cog_draw_order *draw_orders;
    const scene_atlas *atlases;
    const cog_mesh_lods *mesh_lods;
    const cog_material_lods *material_lods;
    const cog_smallest_size *smallest_sizes;
    const cog_entity *ids;
    bool is_smallest_set; // the smallest size of those that have one, their own or the game's
} kept_from;

// The largest scale of m, the length of the longest of its axes, squared.
static inline float get_largest_scale_squared(const cog_mat4 *m) {
    float largest = 0;
    for (int i = 0; i < 12; i += 4) {
        const cog_vec3 axis = {m->m[i], m->m[i + 1], m->m[i + 2]};
        const float length_squared = cog_vec3_dot(axis, axis);
        largest = length_squared > largest ? length_squared : largest;
    }
    return largest;
}

// Whether m mirrors what it transforms, turning a triangle's winding around: its upper 3x3's determinant is negative.
static inline bool is_mirroring(const cog_mat4 *m) {
    const float *x = m->m, *y = x + 4, *z = x + 8;
    float determinant = x[0] * (y[1] * z[2] - y[2] * z[1]) + x[1] * (y[2] * z[0] - y[0] * z[2]) +
                        x[2] * (y[0] * z[1] - y[1] * z[0]);
    return determinant < 0;
}

// Keeps the entity at row of the columns c in *node if it is shown, has layers, has a mesh, or needs none, and a
// material, its own or the default, both ready, and is not wholly outside its clip: false for one that is not. One not
// ready, such as one whose id still loads, is left out silently, and a stale one failing the call.
static inline bool keep(gathering *g, const kept_from *c, uint32_t row, prepared *node, found_looks *found) {
    const char *call = g->call;
    const cog_world_transform *world = &c->worlds[row];
    const scene_gpu_entity *own = &c->own[row];
    cog_mesh mesh = c->meshes ? c->meshes[row] : (cog_mesh){};
    // No view draws an entity not shown, of no layers, or whose cog_mesh is 0.
    if (!world->shown || !own->layers || (c->meshes && !mesh.id)) return false;
    const scene_entity_lods lods = {c->mesh_lods ? c->mesh_lods[row] : (cog_mesh_lods){},
                                    c->material_lods ? c->material_lods[row] : (cog_material_lods){}};
    // Nor one whose list of materials was not ready at the update, which gives it the first.
    if (lods.materials.id && !c->materials) return false;
    cog_material material = c->materials ? c->materials[row] : (cog_material){};
    if (!material.id) material = g->unnamed;
    // A sprite's or a text's faces show from both sides, so a flipped one still batches with the others.
    const scene_atlas *atlas = c->atlases ? &c->atlases[row] : nullptr;
    const found_look *shown = find_look(g, found, mesh, material, atlas, lods, !atlas && is_mirroring(&world->matrix));
    if (shown->place == scene_no_look) return false;
    cog_box own_box = {}; // in its own space
    bool clipped = memcmp(own->clip, (float[])scene_unclipped, sizeof own->clip);
    if (!c->bounds || clipped) {
        own_box = scene_get_own_box(c->local_bounds ? &c->local_bounds[row] : nullptr,
                                    c->sprites ? &c->sprites[row] : nullptr, c->playing ? &c->playing[row] : nullptr,
                                    scene_mesh_get_bounds(mesh), call);
    }
    if (clipped && scene_clipped_away(own, own_box)) return false;
    // A sprite, a text and an entity with no mesh are drawn however small they stand.
    const bool has_size = mesh.id && !atlas;
    const float smallest = !has_size           ? 0
                           : c->smallest_sizes ? c->smallest_sizes[row].pixels
                                               : g->render->settings.smallest_size;
    const float scale_squared = has_size || shown->levels ? get_largest_scale_squared(&world->matrix) : 0;
    // Of the box scene_get_own_box gives, without the lock that a mesh's bounds take.
    const float diagonal_squared =
        c->local_bounds ? get_diagonal_squared(c->local_bounds[row].box) : shown->diagonal_squared;
    const float box_size_squared = has_size && diagonal_squared > 0 ? diagonal_squared * scale_squared : INFINITY;
    *node = (prepared){
        .entity = c->ids[row],
        .layers = own->layers,
        .look = shown->place,
        .levels = shown->levels,
        .is_level_kept = shown->is_switching && (shown->levels || (c->is_smallest_set && smallest > 0)),
        .size_squared = shown->diagonal_squared * scale_squared,
        .box_size_squared = box_size_squared,
        .over_smallest_squared = smallest > 0 ? box_size_squared / (smallest * smallest) : INFINITY,
        .draw_order = c->draw_orders ? c->draw_orders[row].order : 0,
        // Bounds its update derived, or those under its world transform.
        .bounds = c->bounds ? c->bounds[row].box : scene_box_transform(own_box, world->matrix),
    };
    return true;
}

// Keeps the entities of a gather's chunks from first to end.
static void keep_chunks(void *payload, uint32_t first, uint32_t end) {
    gathering *g = payload;
    found_looks found = {};
    for (uint32_t i = first; i < end; i++) {
        const cog_chunk *chunk = &g->chunks[i];
        const kept_from columns = {
            .worlds = cog_chunk_column(chunk, SCENE_MIRROR_WORLD),
            .own = cog_chunk_column(chunk, SCENE_MIRROR_ENTITY),
            .meshes = cog_chunk_column(chunk, SCENE_MIRROR_MESH),
            .materials = cog_chunk_column(chunk, SCENE_MIRROR_MATERIAL),
            .sprites = cog_chunk_column(chunk, SCENE_MIRROR_SPRITE),
            .playing = cog_chunk_column(chunk, SCENE_MIRROR_ANIMATION),
            .bounds = cog_chunk_column(chunk, SCENE_MIRROR_BOUNDS),
            .local_bounds = cog_chunk_column(chunk, SCENE_MIRROR_LOCAL_BOUNDS),
            .draw_orders = cog_chunk_column(chunk, SCENE_MIRROR_DRAW_ORDER),
            .atlases = cog_chunk_column(chunk, SCENE_MIRROR_ATLAS),
            .mesh_lods = cog_chunk_column(chunk, SCENE_MIRROR_MESH_LODS),
            .material_lods = cog_chunk_column(chunk, SCENE_MIRROR_MATERIAL_LODS),
            .smallest_sizes = cog_chunk_column(chunk, SCENE_MIRROR_SMALLEST_SIZE),
            .ids = cog_chunk_ids(chunk),
            .is_smallest_set = cog_chunk_column(chunk, SCENE_MIRROR_SMALLEST_SIZE) ||
                               g->render->settings.smallest_size != scene_default_smallest_size,
        };
        prepared *nodes = g->render->nodes + g->starts[i];
        // One of entities with no mesh, whose cog_local_bounds tell where they are, is for a subscriber to have drawn.
        if (!columns.meshes && !(columns.local_bounds && g->render->draw_hook.id)) {
            for (uint32_t row = 0; row < chunk->count; row++) nodes[row].entity = (cog_entity){};
            continue;
        }
        for (uint32_t row = 0; row < chunk->count; row++)
            if (!keep(g, &columns, row, &nodes[row], &found)) nodes[row].entity = (cog_entity){};
    }
}

// The links of an alive entity of world, NULL for one outside the tree.
static const cog_node *links_of(const cog_world_head *world, cog_entity entity) {
    return cog_record_value(cog_world_record(world, entity), scene_components.node);
}

// Numbers tree's nodes, of world, in r's tree by entity index, depth first over the forest with its roots in order, and
// gives how many there are.
static uint32_t number_tree(scene_render *r, const cog_world_head *world, const scene_tree *tree) {
    if (world->next_index > r->tree_capacity) {
        r->tree_capacity = world->next_index;
        r->tree = core_api->realloc(r->tree, r->tree_capacity * sizeof *r->tree);
    }
    memset(r->tree, 0xff, r->tree_capacity * sizeof *r->tree);
    uint32_t number = 0;
    for (cog_entity at = tree->first_root; at.index;) {
        r->tree[at.index] = number++;
        const cog_node *links = links_of(world, at);
        if (links->first_child.index) {
            at = links->first_child;
            continue;
        }
        // Past the last child, the next of the nearest node above that has one; past the last root, none.
        while (!links->next_sibling.index && links->parent.index) links = links_of(world, links->parent);
        at = links->next_sibling;
    }
    return number;
}

// Orders what g kept, tree_count of the entities being numbered in the tree, then those outside it by entity index:
// each has a number of its own, so they are put in their places and read back in order, comparing none.
static void order_nodes(const gathering *g, uint32_t chunk_count, uint32_t tree_count, uint32_t next_index) {
    scene_render *r = g->render;
    uint32_t count = tree_count + next_index;
    if (count > r->place_capacity) {
        r->place_capacity = count;
        core_api->free(r->places);
        r->places = core_api->alloc(count * sizeof *r->places);
    }
    memset(r->places, 0xff, count * sizeof *r->places);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < chunk_count; i++)
        for (uint32_t slot = g->starts[i]; slot < g->starts[i] + g->chunks[i].count; slot++) {
            const prepared *node = &r->nodes[slot];
            uint32_t index = node->entity.index;
            if (!index) continue;
            if (node->is_level_kept && node->entity.generation > r->newest_switching)
                r->newest_switching = node->entity.generation;
            uint32_t number = r->tree[index];
            r->places[number != UINT32_MAX ? number : tree_count + index] = slot;
            kept++;
        }
    for (uint32_t i = 0; r->count < kept; i++)
        if (r->places[i] != UINT32_MAX) r->ordered[r->count++] = r->places[i];
}

// Keeps the entities of the chunks r's mirror holds in r, in tree order, then those outside the tree by entity index.
// What was drained since scene's last update, as by a tool on a paused game, is linked first.
static void gather(scene_render *r, scene_tree *tree, const char *call) {
    const cog_core_api *core = core_api;
    const cog_world_head *world = ecs_api->world_head(r->world, call);
    if (!world) return;
    scene_tree_settle(tree, world);
    uint32_t tree_count = number_tree(r, world, tree);
    gathering g = {.render = r, .unnamed = default_material(), .call = call};
    r->settings = scene_get_frame_detail_settings();
    uint32_t count, slots = 0;
    g.chunks = scene_mirror_chunks(r->mirror, &g.starts, &count);
    for (uint32_t i = 0; i < count; i++)
        if (g.starts[i] + g.chunks[i].count > slots) slots = g.starts[i] + g.chunks[i].count;
    if (slots > r->capacity) {
        while (r->capacity < slots) r->capacity = r->capacity ? r->capacity * 2 : 64;
        r->nodes = core->realloc(r->nodes, r->capacity * sizeof *r->nodes);
        r->ordered = core->realloc(r->ordered, r->capacity * sizeof *r->ordered);
        if (r->draw_hook.id) r->moved.given = core->realloc(r->moved.given, r->capacity * sizeof *r->moved.given);
        r->run_counts = core->realloc(r->run_counts, r->capacity * sizeof *r->run_counts);
        r->seen_nodes = core->realloc(r->seen_nodes, r->capacity * 2 * sizeof *r->seen_nodes);
    }
    if (r->moved.given) memset(r->moved.given, 0, slots * sizeof *r->moved.given);
    scene_split_chunks(count, keep_chunks, &g);
    order_nodes(&g, count, tree_count, world->next_index);
}

// The size of texture at mip, {0, 0} while it is not ready, and for 0 silently and a stale one, failing call.
static cog_size texture_size(cog_gfx_texture texture, uint32_t mip, const char *call) {
    cog_size size = {};
    gfx_api->texture_ready(texture, mip, call, &size, nullptr);
    return size;
}

// detail as CogScene has it: where it is orthographic, the way it looks in place of its place, and its pixels below 0.
static cog_vec4 pack_detail(const cog_scene_detail *detail) {
    const cog_vec3 xyz = detail->is_orthographic ? detail->direction : detail->position;
    return (cog_vec4){xyz.x, xyz.y, xyz.z, detail->is_orthographic ? -detail->pixels : detail->pixels};
}

// The detail of pass's view v in a picture height pixels high: what pass gives, or else its own, and its camera's where
// it names none, with the world's up where it has none.
static cog_scene_detail choose_detail(const cog_scene_pass *pass, const view *v, float height) {
    cog_scene_detail detail =
        pass->detail.pixels ? pass->detail : scene_detail_measure(&v->view, &v->projection, v->position, height);
    if (!detail.camera.index) detail.camera = pass->camera;
    if (!cog_vec3_dot(detail.up, detail.up)) detail.up = (cog_vec3){0, 1, 0};
    return detail;
}

static bool is_same_view(const view *a, const view *b) {
    // By their bytes, but for the padding after is_orthographic.
    constexpr size_t after_padding = offsetof(view, detail.direction);
    return !memcmp(a, b, offsetof(view, detail.is_orthographic)) &&
           a->detail.is_orthographic == b->detail.is_orthographic &&
           !memcmp((const char *)a + after_padding, (const char *)b + after_padding,
                   sizeof *a - after_padding);
}

// Keeps each of the cameras r's update sorted's visible lights among those it collected, each camera seen over its own
// target, or the render callback's.
static void keep_visible_lights(cog_world world, scene_render *r) {
    r->lights.camera_count = 0;
    for (uint32_t i = 0; i < r->cameras.count; i++) {
        cog_entity entity = r->cameras.entities[i];
        const cog_camera *camera = ecs_api->entity_read(world, entity, scene_components.camera);
        if (!camera) continue;
        cog_size size = camera->target.id ? texture_size(camera->target, 0, nullptr) : gfx_api->target_size();
        cog_mat4 view, projection;
        cog_vec3 position;
        if (scene_camera_get_view(world, entity, camera, scene_camera_viewport(camera, size), &view, &projection,
                                  &position))
            scene_lights_keep_visible(&r->lights, entity, cog_mat4_mul(projection, view));
    }
}

// Lets go of the depth buffers of r's no camera drew into in frame.
static void drop_depths(scene_render *r, uint64_t frame) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < r->depth_count; i++) {
        if (r->depths[i].frame == frame)
            r->depths[kept++] = r->depths[i];
        else
            gfx_api->texture_destroy(r->depths[i].texture);
    }
    r->depth_count = kept;
}

void scene_update(cog_scene scene) {
    static const char call[] = "scene_api->update";
    scene_render *r = scene_get_render(scene, call);
    if (!r) return;
    double began = metric_begin_timing(&update_time);
    double now = platform_api->loop_time();
    r->time += (now - r->updated_at) * r->time_scale;
    r->updated_at = now;
    ecs_api->world_set_time(r->world, r->time);
    cog_hook_trigger(r->update_hook, &(cog_scene_update_data){scene});
    scene_sprites_derive(scene, call);
    scene_texts_derive(scene, call);
    scene_lods_derive(scene, call);
    scene_settle_components(scene, call);
    scene_tree_settle(scene_get_tree(scene, call), ecs_api->world_head(r->world, call));
    scene_derive(scene, call);
    scene_animations_pack(&r->animation_data, r->animated, call);
    scene_entities_derive(scene, &r->animation_data, call);
    scene_cameras_sort(&r->cameras, scene_get_query(scene, SCENE_QUERY_CAMERAS, call), true);
    scene_lights_collect(&r->lights, scene_get_query(scene, SCENE_QUERY_LIGHTS, call));
    scene_sounds_follow(scene, call);
    metric_end_timing(&update_time, began);
}

// data, as group 0's animation_data binds it, zero-filled to room_for its size: 0 if the device refused it.
static cog_gfx_buffer upload_animation_data(const scene_animation_data *data) {
    cog_gfx_buffer buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE,
                                                   (cog_bytes){nullptr, room_for(data->size)});
    if (data->size) gfx_api->buffer_update(buffer, 0, (cog_bytes){data->bytes, data->size});
    return buffer;
}

// scene's GPU work for the frame, unless done already: its entities kept, the last frame's layouts let go, with the
// depth buffers no camera drew into, and its cameras' visible lights kept. After a device loss, scene's own objects are
// made again first.
static void prepare(cog_scene scene, scene_render *r, const char *call) {
    uint64_t frame = platform_api->loop_frames();
    if (r->frame == frame) return;
    if (!r->frame) {
        r->draw_hook = cog_hook_get(COG_SCENE_DRAW_HOOK);
        r->moved.hook = cog_hook_get(COG_SCENE_MOVE_VERTICES_HOOK);
    }
    scene_variants_drop_stale();
    if (gfx_api->lost_since(&r->losses)) {
        // None drew into in this frame, so all go.
        drop_depths(r, frame);
        r->moved.buffer_capacity = 0;
        gfx_api->buffer_destroy(r->zeros);
        r->zeros = (cog_gfx_buffer){};
    }
    drop_depths(r, r->frame);
    r->frame = frame;
    frames_prepared++;
    for (uint32_t i = 0; i < r->layout_count; i++) {
        gfx_api->buffer_destroy(r->layouts[i].buffer);
        r->layouts[i].buffer = (cog_gfx_buffer){};
    }
    r->layout_count = 0;
    r->count = r->look_count = r->levels_count = r->newest_switching = 0;
    scene_free_kept_levels(&r->kept_levels, frame - 1);
    memset(r->look_table, 0, r->look_table_capacity * sizeof *r->look_table);
    scene_drawing_list_drop_given(&r->drawings);
    scene_moved_begin_frame(&r->moved);
    // Uploaded once for every view the frame draws, kept until the next prepare, as the layouts are.
    gfx_api->buffer_destroy(r->animation_buffer);
    r->animation_buffer = upload_animation_data(&r->animation_data);
    scene_mirror_sync(r->mirror, call);
    scene_texts_sync(scene, call);
    gather(r, scene_get_tree(scene, call), call);
    keep_visible_lights(scene_get_world(scene, call), r);
}

// Culling, sorting and batching.

scene_frustum scene_frustum_of(cog_mat4 view_projection) {
    const float *m = view_projection.m;
    scene_frustum f = {.count = 6};
    float *components[4] = {f.x, f.y, f.z, f.offset};
    // From the matrix's rows, row r being m[r], m[4 + r], m[8 + r], m[12 + r] in its column-major elements.
    for (int c = 0; c < 4; c++) {
        float x = m[c * 4], y = m[c * 4 + 1], z = m[c * 4 + 2], w = m[c * 4 + 3];
        components[c][0] = w + x; // left
        components[c][1] = w - x; // right
        components[c][2] = w + y; // bottom
        components[c][3] = w - y; // top
        components[c][4] = z;     // near
        components[c][5] = w - z; // far
    }
    for (int i = 0; i < 6; i++) {
        float length = sqrtf(f.x[i] * f.x[i] + f.y[i] * f.y[i] + f.z[i] * f.z[i]);
        if (length)
            for (int c = 0; c < 4; c++) components[c][i] /= length;
    }
    return f;
}

bool scene_frustum_reaches_sphere(const scene_frustum *f, cog_vec3 center, float radius) {
    for (uint32_t i = 0; i < f->count; i++) {
        if (f->x[i] * center.x + f->y[i] * center.y + f->z[i] * center.z + f->offset[i] < -radius) return false;
    }
    return true;
}

// A view's opaque or its blended entries, and whether they were listed in order.
typedef struct entry_list {
    entry *items;
    uint32_t count;
    bool sorted;
} entry_list;

// Lists the node at index in tree order, of key and look: with the last listed, where it is its neighbour and of the
// same two, else as an entry of its own.
static inline void list_node(entry_list *list, uint32_t *run_counts, uint64_t key, uint32_t look, uint32_t index) {
    if (list->count) {
        const entry *last = &list->items[list->count - 1];
        if (last->key == key && last->look == look && last->first + run_counts[last->first] == index) {
            run_counts[last->first]++;
            return;
        }
        list->sorted = list->sorted && last->key <= key;
    }
    run_counts[index] = 1;
    list->items[list->count++] = (entry){key, index, look};
}

// Lists the node at index in tree order, which fades, as seen, in one of opaque and blended: false where a subscriber
// had it not drawn so.
static bool list_fading(entry_list *opaque, entry_list *blended, uint32_t *run_counts, const seen_node *seen,
                        uint32_t index) {
    if (seen->visibility < OPAQUE) return false;
    entry_list *list = seen->visibility == BLENDED ? blended : opaque;
    // Opaque ones sort by look, and these apart from the look's others.
    const uint64_t key = seen->key | (list == opaque ? fading_key : 0);
    list->sorted = list->sorted && (!list->count || list->items[list->count - 1].key <= key);
    list->items[list->count++] =
        (entry){key, (uint32_t)seen->share << scene_share_shift | index, seen->look | fading_look};
    run_counts[index] = 1;
    return true;
}

// A number as its bits, in depth's order: a negative float's bits count away from zero. -0 is 0.
static inline uint32_t depth_key(float depth) {
    uint32_t bits;
    memcpy(&bits, &(float){depth + 0.0f}, sizeof bits);
    return bits >> 31 ? ~bits : bits | 1u << 31;
}

// Orders list by its keys, those of one key left in their order: a byte of the key at a time, from the lowest, each
// entry put in its place by how many have a lower one, comparing none. A byte they all share, as most of a game's draw
// orders are, is passed over. spare has room for them all, and may be the list's own array after, its own the spare.
static void order_entries(entry_list *list, entry **spare) {
    if (list->sorted) return;
    uint32_t counts[sizeof(uint64_t)][256] = {};
    for (uint32_t i = 0; i < list->count; i++)
        for (size_t byte = 0; byte < sizeof(uint64_t); byte++) counts[byte][list->items[i].key >> byte * 8 & 0xff]++;
    entry *from = list->items, *to = *spare;
    for (size_t byte = 0; byte < sizeof(uint64_t); byte++) {
        uint32_t *places = counts[byte];
        if (places[from[0].key >> byte * 8 & 0xff] == list->count) continue;
        for (uint32_t value = 0, place = 0; value < 256; value++) {
            uint32_t count = places[value];
            places[value] = place;
            place += count;
        }
        for (uint32_t i = 0; i < list->count; i++) to[places[from[i].key >> byte * 8 & 0xff]++] = from[i];
        entry *ordered = to;
        to = from;
        from = ordered;
    }
    list->items = from;
    *spare = to;
    list->sorted = true;
}

#ifdef COG_SCENE_BENCH_CHOICES
// For bench/lods/ alone, whose library has it: opaque draws by their looks, and so by material and mesh together,
// instead.
extern bool scene_is_sorted_by_mesh;
bool scene_is_sorted_by_mesh;
#endif

// Opaque draws, front to back by their nearest nodes, those at one depth in tree order.
static int by_batch_order(const void *a_, const void *b_) {
    const batch *a = a_, *b = b_;
#ifdef COG_SCENE_BENCH_CHOICES
    if (scene_is_sorted_by_mesh && a->look != b->look) return a->look < b->look ? -1 : 1;
#endif
    if (a->depth != b->depth) return a->depth < b->depth ? -1 : 1;
    return a->tree < b->tree ? -1 : a->tree > b->tree;
}

// The row of a view's drawings for index, a slot with its share as its order has it: the slot's own, or for a level that
// comes one after those of all slots.
static inline uint32_t get_drawing_row(const scene_render *r, uint32_t index) {
    const uint32_t share = index >> scene_share_shift;
    return (index & scene_slot_mask) + (share && share < scene_share_going ? r->capacity : 0);
}

// Adds the slots of the count nodes from first in tree order, of a numbered look, each with share, to l's order from at,
// each as many times as it is drawn, at least once, giving where they end.
static uint32_t add_numbered(const scene_render *r, const layout *l, uint32_t at, uint32_t first, uint32_t count,
                             uint32_t share) {
    for (uint32_t n = 0; n < count; n++) {
        const uint32_t index = r->ordered[first + n] | share,
                       times = scene_drawing_list_get(&r->drawings, get_drawing_row(r, index))->count;
        for (uint32_t i = 0; i < times; i++) l->order[at++] = index;
    }
    return at;
}

// Adds list's entries, in order, to l's order and draws: a draw is where an entry's look is another than the one
// before it, no two of a view's being alike.
static void batch_entries(const scene_render *r, layout *l, const entry_list *list) {
    // Read once: what the loop writes might be any of these, as far as the compiler knows.
    const look *const looks = r->looks;
    const entry *const items = list->items;
    const uint32_t *const ordered = r->ordered, *const run_counts = r->run_counts;
    uint32_t *const order = l->order;
    batch *b = nullptr;
    bool numbered = false;
    uint32_t at = l->order_count;
    for (uint32_t i = 0; i < list->count; i++) {
        const entry *e = &items[i];
        const uint32_t first = e->first & scene_slot_mask, share = e->first & ~scene_slot_mask;
        if (!i || e->look != e[-1].look) {
            if (b) b->count = at - b->first;
            b = &l->batches[l->batch_count++];
            *b = (batch){.first = at, .look = e->look & ~fading_look, .is_fading = e->look & fading_look,
                         .depth = (uint32_t)e->key, .tree = first};
            numbered = looks[b->look].numbered;
        }
        const uint32_t count = run_counts[first];
        if (numbered) {
            at = add_numbered(r, l, at, first, count, share);
            continue;
        }
        for (uint32_t n = 0; n < count; n++) order[at + n] = ordered[first + n] | share;
        at += count;
    }
    if (b) b->count = at - b->first;
    l->order_count = at;
}

// A view culling a render's nodes, on several threads.
typedef struct cull_work {
    const scene_render *render;
    const view *v;
    const scene_frustum *frustum;
    const scene_kept_levels *last; // its detail's camera's in the last frame, NULL for none
    uint8_t *kept;                 // where that camera's are kept, NULL for not at all
    uint32_t second_count;         // the nodes that fade, added to atomically
} cull_work;

// The nodes a thread culls at a time.
constexpr uint32_t nodes_an_item = 4096;

// What a node is drawn with: one look, and where it fades its share; and for one that fades into another level, whose
// look is then the first, that one's, scene_no_look for none, with its own.
typedef struct chosen_looks {
    uint32_t look, second;
    uint8_t share, second_share;
} chosen_looks;

// The looks of p, which has levels, whose level is kept or which stands under its smallest size, in work's view, in
// which a metre covers a pixel where pixels_squared and distance_squared are the same: where its level is kept, by the
// margin from the one its camera kept in the last frame, and kept for the next, whatever the view's pass asks for in its
// place. Its look scene_no_look, and why in *visibility, where it is too small or its level has no mesh.
static chosen_looks choose_looks(const cull_work *work, const prepared *p, float pixels_squared, float distance_squared,
                                 node_visibility *visibility) {
    const scene_render *r = work->render;
    const uint32_t kept_level = work->last && p->is_level_kept ? scene_get_kept_level(work->last, p->entity) : 0;
    const cog_scene_level_choice choice = work->v->level_choice;
    // How many times its smallest size it is, squared.
    const float over_smallest = p->over_smallest_squared * pixels_squared / distance_squared;
    chosen_looks chosen = {p->look, scene_no_look};
    uint32_t level = 0;
    if (p->levels) {
        const scene_levels *levels = &r->levels[p->levels - 1];
        const float size_squared = p->size_squared * pixels_squared / distance_squared,
                    smallest_squared = p->size_squared / p->over_smallest_squared; // where it is at its smallest size
        // Under its smallest size it goes by the one level it had come to there, so that it only loses pixels.
        level = scene_choose_level(levels, fmaxf(size_squared, smallest_squared), kept_level);
        const scene_level *coming = &levels->items[choice == COG_SCENE_LEVEL_SIMPLEST ? levels->simplest : level];
        chosen.look = coming->look;
        // So one level has faded into the other by there. One with no mesh that began to come above it goes on, and is
        // all there before the entity would have vanished by its smallest size.
        const float end_squared =
            coming->look == scene_no_look ? coming->end_squared : fmaxf(coming->end_squared, smallest_squared);
        if (choice == COG_SCENE_LEVEL_FADING && size_squared > end_squared) {
            const uint8_t share = scene_get_share(coming->pixels_squared, end_squared, size_squared);
            if (coming->look_before == scene_no_look)
                // Alone, by the share of what goes, which falls as it comes.
                chosen.share = scene_share_going | (scene_largest_share - share);
            else
                chosen = (chosen_looks){coming->look_before, coming->look,
                                        scene_share_going | (coming->is_whole ? 0 : share),
                                        coming->is_whole ? scene_largest_share : share};
        }
    }
    if (over_smallest < 1 && !chosen.share) {
        const bool is_fading = choice == COG_SCENE_LEVEL_FADING && chosen.look != scene_no_look &&
                               r->looks[chosen.look].fade != SCENE_FADE_NONE;
        const float held_part = is_fading ? r->settings.fade : kept_level ? r->settings.switch_margin : 0,
                    end_squared = (1 - held_part) * (1 - held_part);
        if (over_smallest < end_squared) {
            *visibility = CULLED;
            return (chosen_looks){scene_no_look};
        }
        // Drawn whole by its share too, until the variant that fades is ready.
        if (is_fading) chosen.share = scene_share_going | scene_get_share(1, end_squared, over_smallest);
    }
    if (work->kept) work->kept[p->entity.index] = (uint8_t)(level + 1);
    *visibility = UNSEEN;
    return chosen;
}

// A node of draw_order drawn with the look at place among r's, at depth, depth_key's.
static inline seen_node see_node(const scene_render *r, uint32_t place, int32_t draw_order, uint32_t depth) {
    const look *drawn = &r->looks[place];
    // A draw order's sign flipped, so a negative one is the lower number.
    seen_node seen = drawn->blended
                         ? (seen_node){(uint64_t)((uint32_t)draw_order ^ 1u << 31) << 32 | ~depth, place, BLENDED}
                         : (seen_node){place * 2 * fading_key | depth, place, OPAQUE};
    if (!drawn->drawn) seen.visibility = UNMESHED;
    return seen;
}

// Finds how the view sees the nodes from first to end in tree order, each that has levels at the one it chooses, or
// the two it fades between, and one that gets too small with its share.
static void cull_nodes(void *payload, uint32_t first, uint32_t end) {
    cull_work *work = payload;
    uint32_t second_count = 0;
    const scene_render *r = work->render;
    const float pixels_squared = work->v->detail.pixels * work->v->detail.pixels;
    for (uint32_t i = first; i < end; i++) {
        const prepared *p = &r->nodes[r->ordered[i]];
        seen_node *seen = &r->seen_nodes[i];
        seen->share = 0;
        if (!(p->layers & work->v->layers)) {
            seen->visibility = UNSEEN;
            continue;
        }
        if (!scene_frustum_reaches_box(work->frustum, p->bounds)) {
            seen->visibility = CULLED;
            continue;
        }
        const float distance_squared = scene_get_distance_squared(&work->v->detail, p->bounds);
        uint32_t place = p->look;
        chosen_looks chosen = {};
        // Any other is drawn whole, by its own look, which takes less to find here.
        if (p->levels | p->is_level_kept || p->over_smallest_squared * pixels_squared < distance_squared) {
            chosen = choose_looks(work, p, pixels_squared, distance_squared, &seen->visibility);
            place = chosen.look;
            if (place == scene_no_look) continue;
        }
        cog_vec3 c = cog_vec3_scale(cog_vec3_add(p->bounds.min, p->bounds.max), 0.5f);
        uint32_t depth = depth_key(-cog_mat4_transform_point(work->v->view, c).z);
        *seen = see_node(r, place, p->draw_order, depth);
        if (!chosen.share) continue;
        seen->share = chosen.share;
        seen_node *second = seen + r->count;
        second->visibility = UNSEEN;
        second_count++;
        if (chosen.second == scene_no_look) continue;
        *second = see_node(r, chosen.second, p->draw_order, depth);
        second->share = chosen.second_share;
    }
    __atomic_fetch_add(&work->second_count, second_count, __ATOMIC_RELAXED);
}

// Finds how v sees r's nodes: those in its layers, culled to frustum. Gives how many fade.
static uint32_t cull(scene_render *r, const view *v, const scene_frustum *frustum) {
    cull_work work = {r, v, frustum};
    const cog_entity camera = v->detail.camera;
    if (r->newest_switching && camera.index) {
        work.last = scene_find_kept_levels(r->kept_levels, camera, r->frame - 1);
        if (cog_entity_equal(camera, v->camera))
            work.kept = scene_keep_levels(&r->kept_levels, camera, r->frame, v->detail.pixels, r->tree_capacity,
                                          r->newest_switching);
    }
    scene_split(r->count, nodes_an_item, cull_nodes, &work);
    return work.second_count;
}

// Lays out r's nodes into l as its view sees them, sorted and batched.
static void lay_out(scene_render *r, layout *l) {
    const uint32_t count = r->count + l->second_count;
    if (count + l->repeated_count > l->order_capacity) {
        l->order_capacity = count + l->repeated_count;
        l->order = core_api->realloc(l->order, l->order_capacity * sizeof *l->order);
    }
    if (count > r->entry_capacity) {
        while (r->entry_capacity < count) r->entry_capacity = r->entry_capacity ? r->entry_capacity * 2 : 64;
        r->opaque = core_api->realloc(r->opaque, r->entry_capacity * sizeof *r->opaque);
        r->blended = core_api->realloc(r->blended, r->entry_capacity * sizeof *r->blended);
        r->spare = core_api->realloc(r->spare, r->entry_capacity * sizeof *r->spare);
    }
    if (count > l->capacity) {
        while (l->capacity < count) l->capacity = l->capacity ? l->capacity * 2 : 64;
        l->culled = core_api->realloc(l->culled, l->capacity * sizeof *l->culled);
        l->batches = core_api->realloc(l->batches, l->capacity * sizeof *l->batches);
    }
    l->order_count = l->culled_count = l->batch_count = 0;
    entry_list opaque = {r->opaque, 0, true}, blended = {r->blended, 0, true};
    for (uint32_t i = 0; i < r->count; i++) {
        const seen_node *seen = &r->seen_nodes[i];
        if (seen->visibility == CULLED) {
            l->culled[l->culled_count++] = r->ordered[i];
        } else if (seen->share) {
            const bool is_first_drawn = list_fading(&opaque, &blended, r->run_counts, seen, i),
                       is_second_drawn = list_fading(&opaque, &blended, r->run_counts, seen + r->count, i);
            if (!is_first_drawn || !is_second_drawn) l->second_count--;
        } else if (seen->visibility >= OPAQUE) {
            list_node(seen->visibility == BLENDED ? &blended : &opaque, r->run_counts, seen->key, seen->look, i);
        }
    }
    order_entries(&opaque, &r->spare);
    order_entries(&blended, &r->spare);
    r->opaque = opaque.items;
    r->blended = blended.items;
    batch_entries(r, l, &opaque);
    // With none, l's draws may not be made yet, and qsort takes no null base.
    if (l->batch_count) qsort(l->batches, l->batch_count, sizeof *l->batches, by_batch_order);
    batch_entries(r, l, &blended);
}

// Where l's order sits in its buffer, after its lights.
static uint32_t order_at(const layout *l) {
    return lights_at + room_for(lights_size(l->lights));
}

// Whether a number for each of l's instances follows its order.
static bool has_instance_numbers(const layout *l) {
    return l->has_moved || l->has_numbers;
}

// The bytes of l's order, and of the numbers after it.
static uint32_t order_size(const layout *l) {
    return l->order_count * (uint32_t)sizeof *l->order * (has_instance_numbers(l) ? 2 : 1);
}

// Writes the number of each of l's instances: those its row was given, or else what leads to its joints' matrices
// and its moved vertices.
static void write_instance_numbers(scene_render *r, const layout *l, uint32_t *numbers) {
    for (uint32_t d = 0; d < l->batch_count; d++) {
        const batch *b = &l->batches[d];
        const uint32_t end = b->first + b->count;
        const look *of = &r->looks[b->look];
        if (!of->numbered) {
            for (uint32_t i = b->first; i < end; i++) {
                const scene_moved_entity *given = &r->moved.given[l->order[i] & scene_slot_mask];
                // The second of two rows is the one that comes.
                const uint32_t share = l->order[i] >> scene_share_shift;
                const uint32_t first_vertex = given->first_vertices[share && share < scene_share_going];
                numbers[i] =
                    first_vertex
                        ? scene_moved_add_places(&r->moved, (scene_moved_places){given->first_joint, first_vertex,
                                                                                 of->drawn->first_vertex})
                        : given->first_joint;
            }
            continue;
        }
        for (uint32_t i = b->first; i < end;) {
            const scene_drawing *drawing = scene_drawing_list_get(&r->drawings, get_drawing_row(r, l->order[i]));
            memcpy(&numbers[i], &r->drawings.numbers[drawing->first_number], drawing->count * sizeof *numbers);
            i += drawing->count;
        }
    }
}

// Uploads l's buffer, from arena: the view with the scene's time and ambient light, the lights v sees, and its
// order, every draw's indices one after another, with their numbers after them. 0 if the device refused it.
static cog_gfx_buffer upload(scene_render *r, layout *l, cog_arena *arena) {
    uint32_t *lights = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, r->lights.count);
    l->lights = scene_lights_cull(&r->lights, cog_mat4_mul(l->v.projection, l->v.view), lights);
    uint32_t size = order_at(l) + room_for(order_size(l));
    unsigned char *data = memset(core_api->arena_alloc(arena, size, 16), 0, size);
    gpu_scene scene = {
        .view = l->v.view,
        .projection = l->v.projection,
        .camera_position = l->v.position,
        .time = (float)r->time,
        .ambient_light = r->ambient_light,
        .light_count = l->lights,
        .detail = pack_detail(&l->v.detail),
        .up = l->v.detail.up,
        .fog = l->v.fog,
    };
    memcpy(data, &scene, sizeof scene);
    scene_light *visible = (scene_light *)(data + lights_at);
    for (uint32_t i = 0; i < l->lights; i++) visible[i] = r->lights.lights[lights[i]];
    uint32_t *order = (uint32_t *)(data + order_at(l));
    // With none its list may be NULL, which memcpy does not take.
    if (l->order_count) memcpy(order, l->order, l->order_count * sizeof *order);
    if (has_instance_numbers(l)) write_instance_numbers(r, l, order + l->order_count);
    group_0_uploads++;
    return gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_UNIFORM | COG_GFX_BUFFER_STORAGE,
                                  (cog_bytes){data, size});
}

// scene's rendering state while COG_SCENE_DRAW_HOOK's subscribers are called for it, to call, which gave what a call
// takes, or else what is wrong with it: NULL, failing call, otherwise.
static scene_render *get_render_in_draw_hook(cog_scene scene, const char *wrong, const char *call) {
    scene_render *r = scene_get_render(scene, call);
    if (!r) return nullptr;
    if (!wrong && !r->calling_draw_subscribers)
        wrong = "called outside a subscriber of COG_SCENE_DRAW_HOOK for this scene";
    if (!wrong) return r;
    core_api->fail_at_call(call, "%s", wrong);
    return nullptr;
}

scene_moved *scene_get_moved_for_count(cog_scene scene, uint32_t count, const char *call) {
    scene_render *r = get_render_in_draw_hook(scene, count ? nullptr : "count is 0", call);
    return r ? &r->moved : nullptr;
}

// Whether mesh can be drawn, now or once it has loaded: false for one that failed and a stale one, failing call.
static bool can_draw_mesh(cog_mesh mesh, const char *call) {
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(mesh.id, &scene_mesh_resource, call, &state, why);
    // A stale one failed the call already.
    if (state == COG_RESOURCE_FAILED && why[0]) core_api->fail_at_call(call, "drawing->mesh: %s", why);
    return state != COG_RESOURCE_FAILED;
}

// Whether drawing's bindings and flags can be taken, failing call if not.
static bool is_given_valid(const cog_scene_drawing *drawing, const char *call) {
    const uint32_t count = drawing->binding_count;
    if (count > 8) {
        core_api->fail_at_call(call, "drawing->binding_count is %u, more than its 8 bindings", count);
        return false;
    }
    if (count && !drawing->bindings) {
        core_api->fail_at_call(call, "drawing->bindings is NULL with a count of %u", count);
        return false;
    }
    if (drawing->flag_count && !drawing->flags) {
        core_api->fail_at_call(call, "drawing->flags is NULL with a count of %u", drawing->flag_count);
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        const char *problem = scene_find_bind_problem(&drawing->bindings[i]);
        if (!problem) continue;
        core_api->fail_at_call(call, "drawing->bindings[%u]%s", i, problem);
        return false;
    }
    for (uint32_t i = 0; i < drawing->flag_count; i++) {
        if (drawing->flags[i] && drawing->flags[i][0]) continue;
        core_api->fail_at_call(call, "drawing->flags[%u] is %s", i, drawing->flags[i] ? "empty" : "NULL");
        return false;
    }
    return true;
}

// What drawing gives its row, of look own, kept for the frame.
static const scene_given *keep_given(scene_render *r, const look *own, const cog_scene_drawing *drawing,
                                     const char *call) {
    cog_material_desc desc;
    const bool chooses_variant = drawing->flag_count && scene_material_desc(own->material, &desc, call);
    return scene_drawing_list_keep_given(&r->drawings, drawing,
                                         chooses_variant ? gfx_api->shader_reflection(desc.shader) : nullptr);
}

// The slot in the mirror of the entity that the one at place among r's seen nodes is of.
static uint32_t get_slot(const scene_render *r, uint32_t place) {
    return r->ordered[place < r->count ? place : place - r->count];
}

uint32_t *scene_drawing_add(cog_scene scene, const cog_scene_drawing *drawing) {
    static const char call[] = "scene_api->drawing_add";
    scene_render *r = get_render_in_draw_hook(scene, drawing ? nullptr : "drawing is NULL", call);
    if (!r) return nullptr;
    const uint32_t place = drawing->entity;
    if (place >= r->told.count) {
        core_api->fail_at_call(call, "drawing->entity is %u, past the view's %u entities", place, r->told.count);
        return nullptr;
    }
    const uint32_t seen_place = r->told.seen[place];
    const seen_node *seen = &r->seen_nodes[seen_place];
    const look *own = &r->looks[seen->look];
    const char *wrong = is_sprite_or_text(own) ? "its entity shows a sprite or a text"
                        : r->told.first_joints[place] | r->told.first_vertices[place]
                            ? "its entity has joints' matrices or moved vertices"
                        : drawing->count && !drawing->mesh.id && !own->drawn
                            ? "drawing->mesh is 0, and its entity has no cog_mesh"
                            : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return nullptr;
    }
    if (!is_given_valid(drawing, call) || (drawing->mesh.id && !can_draw_mesh(drawing->mesh, call))) return nullptr;
    const scene_given *given = drawing->count ? keep_given(r, own, drawing, call) : nullptr;
    const uint32_t index = get_slot(r, seen_place) | (uint32_t)seen->share << scene_share_shift;
    return scene_drawing_list_add(&r->drawings, get_drawing_row(r, index),
                                  (scene_drawing){.mesh = drawing->mesh, .count = drawing->count, .seen = seen_place,
                                                  .given = given});
}

// A row a view draws by number: its drawing, and the look it has by it, not yet among the render's.
typedef struct numbered_node {
    look look;
    const scene_drawing *drawing;
} numbered_node;

static int compare_numbered_nodes(const void *a, const void *b) {
    return compare_looks(&((const numbered_node *)a)->look, &((const numbered_node *)b)->look);
}

// Makes the look that drawing's row, of look own, is drawn with: false while its mesh is not ready.
static bool make_numbered_look(look own, const scene_drawing *drawing, const char *call, look *numbered) {
    *numbered = own;
    numbered->numbered = true;
    numbered->given = drawing->given;
    if (!drawing->mesh.id) return true;
    numbered->mesh = drawing->mesh;
    numbered->drawn = scene_mesh_ready(drawing->mesh, call);
    return numbered->drawn;
}

// Has l's view draw what r's drawings, given by its subscribers, say of its rows. They are sorted by their looks, so
// that those batching together, and no others, get one, however many there are.
static void apply_drawings(scene_render *r, layout *l, cog_arena *arena) {
    static const char call[] = "scene_api->drawing_add";
    numbered_node *nodes = COG_ARENA_ALLOC_ARRAY(arena, numbered_node, r->drawings.count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < r->drawings.count; i++) {
        const scene_drawing *drawing = &r->drawings.items[i];
        const uint32_t slot = get_slot(r, drawing->seen);
        const scene_moved_entity *moved = &r->moved.given[slot];
        if (moved->first_joint | moved->first_vertices[0] | moved->first_vertices[1]) {
            core_api->fail_at_call(call, "entity %u was given joints or vertices too, so its drawing is dropped",
                                   r->nodes[slot].entity.index);
            continue;
        }
        seen_node *seen = &r->seen_nodes[drawing->seen];
        seen->visibility = UNSEEN;
        if (!drawing->count || !make_numbered_look(r->looks[seen->look], drawing, call, &nodes[count].look)) continue;
        nodes[count++].drawing = drawing;
    }
    if (count) qsort(nodes, count, sizeof *nodes, compare_numbered_nodes);
    for (uint32_t i = 0, place = scene_no_look; i < count; i++) {
        look *numbered = &nodes[i].look;
        const scene_drawing *drawing = nodes[i].drawing;
        seen_node *seen = &r->seen_nodes[drawing->seen];
        if (!i || compare_looks(&nodes[i - 1].look, numbered)) {
            const bool is_drawn =
                !drawing->given || !drawing->given->binding_count ||
                scene_material_check_group_3(numbered->material, r->nodes[get_slot(r, drawing->seen)].entity, call);
            place = is_drawn ? add_look(r, numbered) : scene_no_look;
        }
        if (place == scene_no_look) continue;
        const look *drawn = &r->looks[place];
        seen->look = place;
        seen->visibility = drawn->blended ? BLENDED : OPAQUE;
        if (!drawn->blended) seen->key = place * 2 * fading_key | (uint32_t)seen->key;
        l->has_numbers = true;
        l->repeated_count += drawing->count - 1;
    }
}

// Has told have room for count rows.
static void reserve_told(told_view *told, uint32_t count) {
    if (count <= told->capacity) return;
    const cog_core_api *core = core_api;
    while (told->capacity < count) told->capacity = told->capacity ? told->capacity * 2 : 64;
    told->entities = core->realloc(told->entities, told->capacity * sizeof *told->entities);
    told->meshes = core->realloc(told->meshes, told->capacity * sizeof *told->meshes);
    told->materials = core->realloc(told->materials, told->capacity * sizeof *told->materials);
    told->seen = core->realloc(told->seen, told->capacity * sizeof *told->seen);
    told->first_joints = core->realloc(told->first_joints, told->capacity * 2 * sizeof *told->first_joints);
    told->first_vertices = told->first_joints + told->capacity;
    told->versions = core->realloc(told->versions, told->capacity * sizeof *told->versions);
}

// Adds to r's told a row of what is at place among its seen nodes, where a view shows it.
static void add_told(scene_render *r, uint32_t place) {
    const seen_node *seen = &r->seen_nodes[place];
    if (seen->visibility < UNMESHED) return;
    told_view *told = &r->told;
    const uint32_t slot = get_slot(r, place), row = told->count++;
    const look *drawn = &r->looks[seen->look];
    told->entities[row] = r->nodes[slot].entity;
    told->meshes[row] = drawn->mesh;
    told->materials[row] = drawn->material;
    told->seen[row] = place;
    told->first_joints[row] = r->moved.given[slot].first_joint;
    told->first_vertices[row] = 0;
    told->versions[row] = 0;
}

// Calls COG_SCENE_DRAW_HOOK's subscribers, where there are any, with the entities l's view, culled to frustum, shows
// and where each's joints' matrices begin, as the frame's views before it left them, and keeps what they wrote and how
// they have each drawn.
static void call_draw_subscribers(cog_scene scene, scene_render *r, layout *l, const scene_frustum *frustum,
                                  cog_arena *arena) {
    l->has_moved = l->has_numbers = false;
    l->repeated_count = 0;
    told_view *told = &r->told;
    told->count = 0;
    if (!r->draw_hook.id) return;
    reserve_told(told, r->count + l->second_count);
    for (uint32_t i = 0; i < r->count; i++) {
        add_told(r, i);
        if (r->seen_nodes[i].share) add_told(r, r->count + i);
    }
    scene_drawing_list_begin(&r->drawings, l->second_count ? r->capacity * 2 : r->capacity);
    cog_vec4 planes[16];
    for (uint32_t i = 0; i < 16; i++)
        planes[i] = (cog_vec4){frustum->x[i], frustum->y[i], frustum->z[i], frustum->offset[i]};
    r->calling_draw_subscribers = true;
    cog_hook_trigger(r->draw_hook,
                     &(cog_scene_draw_data){scene, told->entities, told->count, told->meshes, told->materials,
                                            told->first_joints, told->first_vertices, l->v.view, l->v.projection,
                                            l->v.detail, planes, frustum->count, told->versions});
    r->calling_draw_subscribers = false;
    for (uint32_t i = 0; i < told->count; i++) {
        const uint32_t place = told->seen[i];
        scene_moved_entity *given = &r->moved.given[get_slot(r, place)];
        scene_moved_entity written = {told->first_joints[i], {told->first_vertices[i]}};
        if (i + 1 < told->count && told->seen[i + 1] == place + r->count) {
            // The joints written for either of its two rows are the entity's.
            i++;
            if (written.first_joint == given->first_joint) written.first_joint = told->first_joints[i];
            written.first_vertices[1] = told->first_vertices[i];
        }
        const bool has_new_joints = written.first_joint && written.first_joint != given->first_joint;
        *given = written;
        if (has_new_joints) scene_moved_mark_joints(&r->moved, written.first_joint);
        l->has_moved |= (written.first_joint | written.first_vertices[0] | written.first_vertices[1]) != 0;
    }
    if (r->drawings.count) apply_drawings(r, l, arena);
}

// A layout for v, culled to frustum, added to r's for the frame.
static layout *add_layout(scene_render *r, const view *v, const scene_frustum *frustum) {
    if (r->layout_count == r->layout_capacity) {
        uint32_t capacity = r->layout_capacity ? r->layout_capacity * 2 : 4;
        r->layouts = core_api->realloc(r->layouts, capacity * sizeof *r->layouts);
        memset(r->layouts + r->layout_capacity, 0, (capacity - r->layout_capacity) * sizeof *r->layouts);
        r->layout_capacity = capacity;
    }
    layout *l = &r->layouts[r->layout_count++];
    l->v = *v;
    l->second_count = cull(r, v, frustum);
    return l;
}

// Lays out and uploads l, the last that r, scene's, culled, for which COG_SCENE_DRAW_HOOK's subscribers were called.
static void finish_layout(cog_scene scene, scene_render *r, layout *l, cog_arena *arena) {
    lay_out(r, l);
    // With nothing to draw the background in fog by height is still drawn from it.
    if (l->batch_count || l->v.effects & SCENE_FOGGED_BY_HEIGHT) l->buffer = upload(r, l, arena);
    scene_moved_upload(scene, &r->moved);
}

// v's layout in r, scene's, for the frame, made by its first draw.
static const layout *layout_of(cog_scene scene, scene_render *r, const view *v, cog_arena *arena) {
    for (uint32_t i = 0; i < r->layout_count; i++)
        if (is_same_view(&r->layouts[i].v, v)) return &r->layouts[i];
    const scene_frustum frustum = scene_frustum_of(cog_mat4_mul(v->projection, v->view));
    layout *l = add_layout(r, v, &frustum);
    call_draw_subscribers(scene, r, l, &frustum, arena);
    finish_layout(scene, r, l, arena);
    return l;
}

// Drawing.

// The size of what targets draw into: their first colour attachment's, else their depth one's, at its mip. {0, 0} while
// its texture is not ready, and for a stale one, failing call.
static cog_size targets_size(const cog_gfx_pass *targets, const char *call) {
    for (int i = 0; i < 4; i++)
        if (targets->color[i].texture.id) return texture_size(targets->color[i].texture, targets->color[i].mip, call);
    return texture_size(targets->depth.texture, targets->depth.mip, call);
}

bool scene_get_targets_size(const cog_gfx_pass *targets, cog_size *size) {
    bool is_empty = !targets->depth.texture.id;
    for (int i = 0; i < 4; i++) is_empty &= !targets->color[i].texture.id;
    *size = targets_size(targets, nullptr);
    return is_empty || size->w > 0;
}

// The part of pass's targets its view draws in, in target pixels: viewport, as view_of gives it, or all of them where
// that is zero.
static cog_rect drawn_area(const cog_scene_pass *pass, cog_rect viewport, const char *call) {
    if (viewport.w > 0) return viewport;
    cog_size size = targets_size(&pass->targets, call);
    return (cog_rect){0, 0, (float)size.w, (float)size.h};
}

// pass's view, and in *viewport, the part of its targets it draws in, all zero for the whole of them: false, failing
// call, when its camera entity has no camera in scene's world, and false while its camera's targets or viewport have no
// size. A camera's view keeps its targets' size as the size it last rendered into.
static bool view_of(cog_scene scene, const cog_scene_pass *pass, const char *call, view *v, cog_rect *viewport) {
    *viewport = (cog_rect){};
    if (!pass->camera.index) {
        cog_mat4 world = cog_mat4_invert(pass->view);
        *v = (view){pass->view, pass->projection, {world.m[12], world.m[13], world.m[14]},
                    pass->layers ? pass->layers : 1, {}, {}, pass->level_choice, {}, 0};
        v->detail = choose_detail(pass, v, (float)targets_size(&pass->targets, call).h);
        return true;
    }
    cog_world world;
    scene_cameras *cameras = scene_get_camera_list(scene, call);
    const cog_camera *camera = cameras ? scene_camera_of(scene, pass->camera, "pass->camera", &world, call) : nullptr;
    if (!camera) return false;
    cog_size size = targets_size(&pass->targets, call);
    *viewport = scene_camera_viewport(camera, size);
    if (!scene_camera_get_view(world, pass->camera, camera, *viewport, &v->view, &v->projection, &v->position))
        return false;
    v->layers = camera->layers ? camera->layers : 1;
    v->camera = pass->camera;
    v->level_choice = pass->level_choice;
    v->detail = choose_detail(pass, v, viewport->h);
    const cog_fog *fog = ecs_api->entity_read(world, pass->camera, scene_components.fog);
    v->fog = fog ? scene_make_fog_numbers(fog, camera, &v->view, v->position) : (scene_fog_numbers){};
    v->effects = !fog ? 0 : v->fog.fall > 0 ? SCENE_FOGGED | SCENE_FOGGED_BY_HEIGHT : SCENE_FOGGED;
    scene_camera_set_rendered(cameras, pass->camera, size);
    if (viewport->w == size.w && viewport->h == size.h) *viewport = (cog_rect){};
    return true;
}

// What a draw of l's of look p binds at binding 7, a sprite's or a text's the mirror's own, any other's what moves
// its vertices. In a view with none, and for a numbered look, whose numbers do not lead there, the view's buffer stands
// in, never read, of a size that holds one sprite, so that a mesh on a shader reading those draws, by which
// cog:wgsl/moved tells there are none.
static cog_gfx_bind make_moved_or_sprites_binding(const scene_render *r, const layout *l, const look *p) {
    if (is_sprite_or_text(p)) return scene_mirror_binding(r->mirror, SCENE_COLUMN_SPRITE_OR_TEXT);
    if (!l->has_moved || p->numbered) return (cog_gfx_bind){.buffer = l->buffer, .size = sizeof(cog_sprite_data)};
    return (cog_gfx_bind){.buffer = r->moved.buffer};
}

static_assert(sizeof(cog_sprite_data) == 4 * sizeof(cog_moved_vertex), "what cog:wgsl/moved takes for none");

// Draws l's batches from first to before end into the pass begun, each with its pipeline, those without one left out,
// and pass's group 2. A
// pipeline, a material's group 1, the instances its component has, an atlas's group 3 or a mesh is set only where it
// changes.
static void draw_all(const scene_render *r, const layout *l, const cog_scene_pass *pass,
                     const scene_mesh_pipeline *pipelines, uint32_t first, uint32_t end, const char *call) {
    if (first == end) return;
    if (pass->binding_count) gfx_api->set_group(2, pass->bindings, pass->binding_count);
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = l->buffer, .size = sizeof(gpu_scene)});
    // Once for every draw, each reading its own from its first instance.
    gfx_api->set_binding((cog_gfx_slot){0, 1},
                         (cog_gfx_bind){.buffer = l->buffer, .offset = order_at(l), .size = order_size(l)});
    gfx_api->set_binding((cog_gfx_slot){0, 3},
                         (cog_gfx_bind){.buffer = l->buffer, .offset = lights_at, .size = lights_size(l->lights)});
    gfx_api->set_binding((cog_gfx_slot){0, 4},
                         (cog_gfx_bind){.buffer = r->animation_buffer, .size = room_for(r->animation_data.size)});
    gfx_api->set_binding((cog_gfx_slot){0, 5}, scene_mirror_binding(r->mirror, SCENE_COLUMN_WORLD));
    gfx_api->set_binding((cog_gfx_slot){0, 6}, scene_mirror_binding(r->mirror, SCENE_COLUMN_ENTITY));
    scene_mesh_pipeline pipeline_set = {};
    const look *previous = nullptr;
    for (uint32_t i = first; i < end; i++) {
        const scene_mesh_pipeline *drawn_with = &pipelines[i];
        if (!drawn_with->pipeline.id) continue;
        const batch *b = &l->batches[i];
        const look *p = &r->looks[b->look];
        if (drawn_with->pipeline.id != pipeline_set.pipeline.id) gfx_api->set_pipeline(drawn_with->pipeline);
        if (!previous || p->material.id != previous->material.id) scene_material_set_group_1(p->material, call);
        if (!previous || is_sprite_or_text(p) != is_sprite_or_text(previous) || p->numbered != previous->numbered)
            gfx_api->set_binding((cog_gfx_slot){0, 7}, make_moved_or_sprites_binding(r, l, p));
        if (p->given && p->given->binding_count &&
            (!previous || scene_given_compare(p->given, previous->given)))
            gfx_api->set_group(3, p->given->bindings, p->given->binding_count);
        if (is_sprite_or_text(p) && (!previous || memcmp(&p->atlas, &previous->atlas, sizeof p->atlas))) {
            gfx_api->set_binding((cog_gfx_slot){3, 0}, (cog_gfx_bind){.texture = p->atlas.texture});
            gfx_api->set_binding((cog_gfx_slot){3, 1}, (cog_gfx_bind){.sampler = p->atlas.sampler});
            // None for a sprite, which sets nothing.
            gfx_api->set_binding((cog_gfx_slot){3, 2}, (cog_gfx_bind){.texture = p->atlas.icon_texture});
            gfx_api->set_binding((cog_gfx_slot){3, 3}, (cog_gfx_bind){.sampler = p->atlas.icon_sampler});
        }
        if (!previous || p->drawn != previous->drawn || drawn_with->zeros_slot != pipeline_set.zeros_slot) {
            // Slot 1 for the pipelines reading more attributes than one vertex layout holds.
            cog_gfx_buffer vertices[3] = {p->drawn->vertices, p->drawn->vertices};
            uint32_t slots = p->drawn->slots;
            if (drawn_with->zeros_slot != scene_no_zeros) {
                vertices[drawn_with->zeros_slot] = r->zeros;
                if (slots <= drawn_with->zeros_slot) slots = drawn_with->zeros_slot + 1;
            }
            gfx_api->set_vertex_buffers(vertices, slots);
            if (p->drawn->index_count) gfx_api->set_index_buffer(p->drawn->indices, p->drawn->index_format);
        }
        if (!previous || p->instance != previous->instance)
            gfx_api->set_binding((cog_gfx_slot){0, 2}, scene_mirror_instance_binding(r->mirror, p->instance));
        if (p->drawn->index_count)
            gfx_api->draw_indexed(p->drawn->first_index, p->drawn->index_count, b->first, b->count);
        else
            gfx_api->draw(0, p->drawn->vertex_count, b->first, b->count);
        pipeline_set = *drawn_with;
        previous = p;
    }
}

// The inspection hook's records, the main thread's: the passes drawn in the loop's frame, each with its draws and
// culled nodes, in arena, kept while on.
static struct inspection {
    bool on;
    uint64_t frame;
    cog_arena *arena;
    scene_inspected_pass *passes;
    uint32_t count, capacity;
} inspection;

void scene_inspect(bool on) {
    if (inspection.arena) core_api->arena_destroy(inspection.arena);
    core_api->free(inspection.passes);
    inspection = (struct inspection){.on = on};
}

const scene_inspected_pass *scene_inspection(uint32_t *count) {
    *count = inspection.count;
    return inspection.passes;
}

// Keeps what a draw of pass gave gfx from l, drawn with pipelines, a frame's first draw letting the last frame's go.
static void inspect(cog_scene scene, const cog_scene_pass *pass, const scene_render *r, const layout *l,
                    const scene_mesh_pipeline *pipelines, uint32_t solid_count) {
    uint64_t frame = platform_api->loop_frames();
    if (!inspection.arena) inspection.arena = core_api->arena_create(64 * 1024);
    if (inspection.frame != frame) {
        inspection.frame = frame;
        inspection.count = 0;
        core_api->arena_reset(inspection.arena);
    }
    if (inspection.count == inspection.capacity) {
        inspection.capacity = inspection.capacity ? inspection.capacity * 2 : 8;
        inspection.passes = core_api->realloc(inspection.passes, inspection.capacity * sizeof *inspection.passes);
    }
    cog_arena *arena = inspection.arena;
    size_t name_size = strlen(pass->name) + 1;
    scene_inspected_pass *in = &inspection.passes[inspection.count++];
    *in = (scene_inspected_pass){
        .name = memcpy(core_api->arena_alloc(arena, name_size, 1), pass->name, name_size),
        .scene = scene,
        .camera = pass->camera,
        .view = l->v.view,
        .projection = l->v.projection,
        .layers = l->v.layers,
        .binding_count = pass->binding_count,
        .solid_count = solid_count,
    };
    memcpy(in->bindings, pass->bindings, sizeof in->bindings);
    scene_inspected_draw *draws = COG_ARENA_ALLOC_ARRAY(arena, scene_inspected_draw, l->batch_count);
    for (uint32_t i = 0; i < l->batch_count; i++) {
        if (!pipelines[i].pipeline.id) continue;
        const batch *b = &l->batches[i];
        const look *first = &r->looks[b->look];
        cog_entity *entities = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, b->count);
        for (uint32_t j = 0; j < b->count; j++)
            entities[j] = r->nodes[l->order[b->first + j] & scene_slot_mask].entity;
        draws[in->draw_count++] =
            (scene_inspected_draw){first->mesh, first->material, pipelines[i].pipeline, b->count, entities};
    }
    in->draws = draws;
    cog_entity *culled = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, l->culled_count);
    for (uint32_t i = 0; i < l->culled_count; i++) culled[i] = r->nodes[l->culled[i]].entity;
    in->culled = culled;
    in->culled_count = l->culled_count;
}

// Whether the render callback runs, failing call if not.
static bool rendering(const char *call) {
    if (gfx_api->rendering()) return true;
    core_api->fail_at_call(call, "valid only inside the render callback");
    return false;
}

static bool has_color_attachment(const cog_gfx_pass *targets) {
    for (int i = 0; i < 4; i++)
        if (targets->color[i].texture.id) return true;
    return false;
}

// Whether pass can be drawn, failing call with why if not.
static bool pass_valid(const cog_scene_pass *pass, const char *call) {
    const char *wrong = !pass            ? "pass is NULL"
                        : !pass->name    ? "pass->name is NULL"
                        : !pass->name[0] ? "pass->name is empty"
                        : !isfinite(pass->depth_bias) || !isfinite(pass->depth_bias_slope)
                            ? "pass->depth_bias or pass->depth_bias_slope is not finite"
                        : scene_is_depth_pass(pass) && has_color_attachment(&pass->targets)
                            ? "pass->targets.color is set, in a pass named \"depth\""
                            : nullptr;
    if (wrong)
        core_api->fail_at_call(call, "%s", wrong);
    else if (pass->binding_count > 8)
        core_api->fail_at_call(call, "pass->binding_count is %u, more than its 8 bindings", pass->binding_count);
    else if (!isfinite(pass->detail.pixels) || pass->detail.pixels < 0)
        core_api->fail_at_call(call, "pass->detail.pixels is %g, not a number of 0 or more",
                               (double)pass->detail.pixels);
    else
        return true;
    return false;
}

// The pipelines drawing "cog:shaders/clear" over a viewport, one for each set of targets and what it clears, and
// "cog:shaders/fog_background": made the first time they are asked for and kept for good, as they are few. The main
// thread's.
typedef struct clear_pipeline {
    cog_gfx_targets targets;
    bool color, depth;
    bool in_fog, is_hidden; // of the second, and of that one only where nothing has written depth over it
    cog_gfx_pipeline pipeline;
} clear_pipeline;

static struct {
    clear_pipeline *pipelines;
    uint32_t count, capacity;
    uint64_t losses; // the device losses taken when they were last let go
} clears;

// cog:shaders/clear's uniform: the colour and the depth it writes.
typedef struct gpu_clear {
    cog_vec4 color;
    float depth;
    float padding[3];
} gpu_clear;

// The attachments of a pass whose clear covers only its camera's viewport.
enum { clears_color = 1, clears_depth = 2 };

// The pipeline drawing over a viewport of targets by wanted, whose targets and pipeline are left out.
static cog_gfx_pipeline get_clear_pipeline(const cog_gfx_targets *targets, clear_pipeline wanted) {
    // Those made before a device loss went with it.
    if (gfx_api->lost_since(&clears.losses)) {
        for (uint32_t i = 0; i < clears.count; i++) gfx_api->pipeline_destroy(clears.pipelines[i].pipeline);
        clears.count = 0;
    }
    for (uint32_t i = 0; i < clears.count; i++) {
        const clear_pipeline *made = &clears.pipelines[i];
        if (!memcmp(&made->targets, targets, sizeof *targets) && made->color == wanted.color &&
            made->depth == wanted.depth && made->in_fog == wanted.in_fog && made->is_hidden == wanted.is_hidden)
            return made->pipeline;
    }
    if (clears.count == clears.capacity) {
        clears.capacity = clears.capacity ? clears.capacity * 2 : 4;
        clears.pipelines = core_api->realloc(clears.pipelines, clears.capacity * sizeof *clears.pipelines);
    }
    // Every attachment's format, as a pipeline must match them; without a fragment stage, depth only, the colour
    // targets left as they are. The depth test passes everywhere, but for what is hidden, and writes depth only where
    // it clears.
    cog_gfx_pipeline_desc desc = {
        .shader = gfx_api->shader_get(wanted.in_fog ? "cog:shaders/fog_background" : "cog:shaders/clear"),
        .vertex = wanted.in_fog ? "vs_background" : "vs_clear",
        .fragment = wanted.in_fog ? "fs_background" : wanted.color ? "fs_clear" : nullptr,
        .depth = targets->depth,
        .depth_compare = targets->depth == COG_GFX_FORMAT_NONE ? COG_GFX_COMPARE_DEFAULT
                         : wanted.is_hidden                    ? COG_GFX_COMPARE_LESS_EQUAL
                                                               : COG_GFX_COMPARE_ALWAYS,
        .depth_write = wanted.depth,
        .samples = targets->samples,
    };
    memcpy(desc.color, targets->color, sizeof desc.color);
    wanted.targets = *targets;
    wanted.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(), &desc);
    clears.pipelines[clears.count++] = wanted;
    return wanted.pipeline;
}

// Clears the viewport set in the pass begun into targets to clear: colour attachment 0 where color is set, and the
// depth attachment where depth is. Draws nothing until "cog:shaders/clear" is ready.
static void clear_viewport(const cog_gfx_targets *targets, bool color, bool depth, gpu_clear clear) {
    gfx_api->set_pipeline(get_clear_pipeline(targets, (clear_pipeline){.color = color, .depth = depth}));
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = COG_BYTES(clear)});
    gfx_api->draw(0, 3, 0, 1);
}

// Draws color, linear, in the fog by height of l's view over the viewport set in the pass begun into targets, or over
// the whole of them with none, its depth left as it is, and where is_hidden only where that is still 1, as it was
// cleared. Draws nothing until "cog:shaders/fog_background" is ready, so that what was cleared before it shows.
static void draw_fog_background(cog_scene scene, const cog_gfx_targets *targets, const layout *l, cog_vec4 color,
                                bool is_hidden, const char *call) {
    if (!l->buffer.id) return;
    const view *v = &l->v;
    struct {
        cog_vec4 color, places[3];
    } background = {.color = color};
    const cog_mat4 world = scene_entity_world_transform(scene_get_world(scene, call), v->camera);
    // A perspective view widens by as much as it reaches.
    const float reach = v->fog.along > 0 ? 1 : v->fog.far;
    for (int i = 0; i < 3; i++) {
        const cog_vec3 place = cog_mat4_transform_point(
            world, (cog_vec3){(i == 1 ? 3 : -1) * reach / v->projection.m[0],
                              (i == 2 ? 3 : -1) * reach / v->projection.m[5], -v->fog.far});
        background.places[i] = (cog_vec4){place.x, place.y, place.z};
    }
    gfx_api->set_pipeline(get_clear_pipeline(targets, (clear_pipeline){.in_fog = true, .is_hidden = is_hidden}));
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.buffer = l->buffer, .size = sizeof(gpu_scene)});
    // The rest of what cog:wgsl/scene declares, none of it read.
    static const uint8_t unread[] = {1, 3, 4, 5, 6};
    for (uint32_t i = 0; i < sizeof unread; i++)
        gfx_api->set_binding((cog_gfx_slot){0, unread[i]}, (cog_gfx_bind){.buffer = l->buffer});
    gfx_api->set_binding((cog_gfx_slot){1, 0}, (cog_gfx_bind){.data = COG_BYTES(background)});
    gfx_api->draw(0, 3, 0, 1);
}

// Whether what colour target 0 of pass is cleared to takes the fog of its camera.
static bool has_fogged_background(cog_scene scene, const cog_scene_pass *pass, const char *call) {
    const cog_gfx_attachment *color = &pass->targets.color[0];
    if (!pass->fogs_background || !pass->camera.index || !color->texture.id || color->keep) return false;
    const cog_fog *fog = ecs_api->entity_read(scene_get_world(scene, call), pass->camera, scene_components.fog);
    return fog && !fog->keep_clear_color;
}

// Draws the background over viewport of colour target 0 of targets, all zero for the whole of it, in a pass of its own
// before theirs, which then keeps it: what paints a viewport writes every colour target of its pass, and the others are
// to stay as they are. A part is cleared to cleared first, and the whole by targets' own clear. Then color is drawn in
// the fog by height of l's view, unless l is NULL.
static void draw_background_apart(cog_scene scene, cog_gfx_pass *targets, cog_rect viewport, cog_vec4 cleared,
                                  const layout *l, cog_vec4 color, const char *call) {
    cog_gfx_pass apart = {.color[0] = targets->color[0]};
    if (apart.color[0].resolve.id) {
        // mip and layer are where it resolves to, which the pass itself does.
        apart.color[0].resolve = (cog_gfx_texture){};
        apart.color[0].mip = apart.color[0].layer = 0;
    }
    gfx_api->pass_begin(&apart);
    const cog_gfx_targets formats = gfx_api->pass_targets();
    if (scene_targets_have_color(&formats)) {
        if (viewport.w > 0) {
            gfx_api->set_viewport(viewport);
            clear_viewport(&formats, true, false, (gpu_clear){.color = cleared});
        }
        if (l) draw_fog_background(scene, &formats, l, color, false, call);
    }
    gfx_api->pass_end();
    targets->color[0].keep = true;
}

// How many of l's batches, from its first, the background in fog by height can be drawn after, by depth, so that it is
// worked out only where they leave it to be seen: those whose materials write depth and are drawn only where that is
// less than what is there, so never at the far plane, as a sky may be. What draws its depth alone, by pipelines, each
// batch's, hides nothing.
static uint32_t count_solid(const scene_render *r, const layout *l, const scene_mesh_pipeline *pipelines,
                            const char *call) {
    uint32_t count = 0;
    cog_material_desc desc;
    while (count < l->batch_count && !pipelines[count].is_depth_only &&
           scene_material_desc(r->looks[l->batches[count].look].material, &desc, call) &&
           scene_is_drawn_in_depth(&desc) && desc.depth_compare == COG_GFX_COMPARE_LESS)
        count++;
    return count;
}

// Counts the entities l draws: once a frame for camera, whatever passes it draws, and for each pass of a view of its
// own, whose camera is {0}.
static void count_drawn(scene_render *r, const layout *l, cog_entity camera) {
    if (!is_metric_on(&entities_drawn)) return;
    if (camera.index && !scene_camera_begin_count(&r->cameras, camera, r->frame)) return;
    metric_count(&entities_drawn, l->order_count - l->second_count - l->repeated_count);
}

// Draws pass, as scene_draw does, and with debug, the scene's debug shapes last. Where its camera's viewport leaves
// part of its targets out, the attachments of viewport_clears, cleared, clear only the viewport. A background in fog is
// painted over the viewport there too, and is the load's own clear where the viewport is the whole. Where that fog
// thins with height it is then drawn over what was cleared so, which shows alone until the shader for it is ready:
// after what hides it, where the pass clears its depth to 1, and else before all.
static void draw(cog_scene scene, const cog_scene_pass *pass, unsigned viewport_clears, bool debug) {
    static const char call[] = "scene_api->draw";
    if (!rendering(call) || !pass_valid(pass, call)) return;
    scene_render *r = scene_get_render(scene, call);
    view v;
    cog_rect viewport;
    if (!r || !view_of(scene, pass, call, &v, &viewport)) return;
    bool partial = viewport.w > 0;
    // The frame's first draw of the scene does its GPU work.
    prepare(scene, r, call);
    cog_arena *arena = core_api->get_thread_arena();
    size_t start = core_api->arena_mark(arena);
    const layout *l = layout_of(scene, r, &v, arena);
    // The load would clear the whole of an attachment, so those the viewport clears load what they hold.
    const cog_gfx_attachment *color = &pass->targets.color[0], *depth = &pass->targets.depth;
    bool clear_color = partial && (viewport_clears & clears_color) && color->texture.id && !color->keep;
    bool clear_depth = partial && (viewport_clears & clears_depth) && depth->texture.id && !depth->keep;
    cog_gfx_pass begun = pass->targets;
    begun.color[0].keep |= clear_color;
    begun.depth.keep |= clear_depth;
    cog_vec4 background = color->clear;
    bool by_height = false;
    if (has_fogged_background(scene, pass, call)) {
        by_height = v.fog.fall > 0;
        background = scene_make_fogged_background(&v.fog, &v.view, v.position, background);
        if (partial)
            clear_color = true;
        else
            begun.color[0].clear = background;
    }
    if ((clear_color || by_height) && (color[1].texture.id || color[2].texture.id || color[3].texture.id)) {
        draw_background_apart(scene, &begun, viewport, background, by_height ? l : nullptr, color->clear, call);
        clear_color = by_height = false;
    }
    gfx_api->pass_begin(&begun);
    // Each draw's pipeline for the formats the pass draws into: none while it draws nothing, refused or waiting for a
    // texture, when they all read NONE.
    cog_gfx_targets targets = gfx_api->pass_targets();
    bool drawn = targets.depth != COG_GFX_FORMAT_NONE || scene_targets_have_color(&targets);
    if (drawn && partial) gfx_api->set_viewport(viewport);
    if (drawn && (clear_color || clear_depth))
        clear_viewport(&targets, clear_color, clear_depth, (gpu_clear){.color = background, .depth = depth->clear.x});
    scene_mesh_pipeline *pipelines = COG_ARENA_ALLOC_ARRAY(arena, scene_mesh_pipeline, l->batch_count);
    memset(pipelines, 0, l->batch_count * sizeof *pipelines);
    const bool is_depth = scene_is_depth_pass(pass);
    for (uint32_t i = 0; drawn && i < l->batch_count; i++) {
        const look *p = &r->looks[l->batches[i].look];
        if (is_depth && is_sprite_or_text(p)) continue;
        pipelines[i] = scene_material_pipeline(p->material, pass, p->drawn, p->mirrored,
                                               l->batches[i].is_fading, v.effects,
                                               p->given ? p->given->flags : (scene_flag_names){}, &targets, call);
        if (pipelines[i].pipeline.id && pipelines[i].zeros_slot != scene_no_zeros && !r->zeros.id)
            r->zeros = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                              (cog_bytes){nullptr, scene_zeros_size});
    }
    uint32_t solid = 0;
    if (l->buffer.id && drawn) {
        const bool is_depth_cleared = depth->texture.id && !depth->keep && depth->clear.x == 1;
        if (by_height && is_depth_cleared) solid = count_solid(r, l, pipelines, call);
        draw_all(r, l, pass, pipelines, 0, solid, call);
        if (by_height) draw_fog_background(scene, &targets, l, color->clear, solid > 0, call);
        draw_all(r, l, pass, pipelines, solid, l->batch_count, call);
        count_drawn(r, l, pass->camera);
    }
    const scene_debug *shapes = debug && drawn ? scene_debug_shown(scene, v.layers, call) : nullptr;
    if (shapes) scene_debug_draw(shapes, cog_mat4_mul(v.projection, v.view), drawn_area(pass, viewport, call));
    gfx_api->pass_end();
    if (inspection.on) inspect(scene, pass, r, l, pipelines, solid);
    core_api->arena_reset_to(arena, start);
}

void scene_draw(cog_scene scene, const cog_scene_pass *pass) {
    draw(scene, pass, 0, false);
}

// Whether what is drawn by look p casts a shadow. One with no mesh may be drawn by a subscriber.
static bool is_casting(const look *p, const char *call) {
    cog_material_desc desc;
    return !is_sprite_or_text(p) && scene_material_desc(p->material, &desc, call) && scene_is_drawn_in_depth(&desc);
}

// For each of r's looks, whether what it draws casts a shadow. Calling its subscribers may add looks.
static const bool *list_casting(const scene_render *r, cog_arena *arena, const char *call) {
    bool *casting = COG_ARENA_ALLOC_ARRAY(arena, bool, r->look_count);
    for (uint32_t i = 0; i < r->look_count; i++) casting[i] = is_casting(&r->looks[i], call);
    return casting;
}

// Whether what is drawn by look p reads shadows, by the variant of its shader that does.
static bool is_receiving(const look *p, const char *call) {
    cog_material_desc desc;
    return scene_material_desc(p->material, &desc, call) &&
           scene_flag_is_tested(gfx_api->shader_reflection(desc.shader), scene_shadowed_flag);
}

// Whether light reaches p, by its layers and, but for a directional one, by its range.
static bool is_lit_by(const prepared *p, const scene_light *light) {
    if (!(p->layers & light->layers)) return false;
    const cog_vec3 away = cog_vec3_sub(scene_find_nearest_point(p->bounds, light->position), light->position);
    return light->kind == COG_LIGHT_DIRECTIONAL || cog_vec3_dot(away, away) < light->range * light->range;
}

// Has the view that r's nodes were just culled for see none whose entity has a cog_no_shadow, or stands under
// smallest_size pixels large by detail, 0 for none.
static void leave_out_shadowless(scene_render *r, const cog_scene_detail *detail, float smallest_size,
                                 const char *call) {
    const cog_world_head *world = ecs_api->world_head(r->world, call);
    const float pixels_squared = detail->pixels * detail->pixels, smallest_squared = smallest_size * smallest_size;
    for (uint32_t i = 0; i < r->count; i++) {
        seen_node *seen = &r->seen_nodes[i], *second = seen->share ? seen + r->count : seen;
        if (seen->visibility < UNMESHED && second->visibility < UNMESHED) continue;
        const prepared *p = &r->nodes[r->ordered[i]];
        const bool is_too_small =
            smallest_size > 0 &&
            p->box_size_squared * pixels_squared < smallest_squared * scene_get_distance_squared(detail, p->bounds);
        if (is_too_small || cog_record_value(cog_world_record(world, p->entity), scene_components.no_shadow))
            seen->visibility = second->visibility = UNSEEN;
    }
}

// How far before v, toward what it looks away from, the nearest of what casts among r's seen nodes, by casting, which
// has each look's, reaches: -INFINITY where nothing casts. Of each box no more counts than what stands before an
// orthographic view's square picture, since land reaches kilometres past it. Of a perspective view it tells only
// whether anything casts.
static float find_nearest_caster(const scene_render *r, const view *v, const bool *casting) {
    float nearest = -INFINITY;
    for (uint32_t i = 0; i < r->count; i++) {
        const seen_node *seen = &r->seen_nodes[i], *second = seen->share ? seen + r->count : seen;
        if (!(seen->visibility >= UNMESHED && casting[seen->look]) &&
            !(second->visibility >= UNMESHED && casting[second->look]))
            continue;
        const cog_box *box = &r->nodes[r->ordered[i]].bounds;
        const float min[3] = {box->min.x, box->min.y, box->min.z}, max[3] = {box->max.x, box->max.y, box->max.z};
        float reach = v->view.m[14], leave = INFINITY;
        for (int axis = 0; axis < 3; axis++) {
            const float *column = &v->view.m[axis * 4]; // the axis, as it lies in the view
            const float toward = column[2], side = toward > 0 ? max[axis] : min[axis];
            if (!toward) continue;
            reach += toward * side;
            // Where the picture, moved toward there, has all of it gone past that side of the box.
            const float origin = -(column[0] * v->view.m[12] + column[1] * v->view.m[13] + column[2] * v->view.m[14]);
            const float around = (fabsf(column[0]) + fabsf(column[1])) / v->projection.m[0];
            leave = fminf(leave, (side - origin) / toward + around / fabsf(toward));
        }
        nearest = fmaxf(nearest, fminf(reach, leave));
    }
    return nearest;
}

bool scene_shows_receiver(cog_scene scene, const cog_scene_pass *pass, const scene_light *light) {
    static const char call[] = "scene_shows_receiver";
    scene_render *r = scene_get_render(scene, call);
    view v;
    cog_rect viewport;
    if (!r || !view_of(scene, pass, call, &v, &viewport)) return false;
    prepare(scene, r, call);
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    const layout *l = layout_of(scene, r, &v, arena);
    bool is_shown = false;
    for (uint32_t i = 0; i < l->batch_count && !is_shown; i++) {
        const batch *b = &l->batches[i];
        if (!is_receiving(&r->looks[b->look], call)) continue;
        for (uint32_t j = b->first; j < b->first + b->count && !is_shown; j++)
            is_shown = is_lit_by(&r->nodes[l->order[j] & scene_slot_mask], light);
    }
    core_api->arena_reset_to(arena, start);
    return is_shown;
}

static cog_vec3 get_absolute(cog_vec3 v) {
    return (cog_vec3){fabsf(v.x), fabsf(v.y), fabsf(v.z)};
}

// Narrows *from and *to, metres along middle, to where box may stand before the picture round it that reaches to side
// and to up: false where it does not.
static bool find_before_picture(cog_box box, cog_ray middle, cog_vec3 side, cog_vec3 up, float *from, float *to) {
    const cog_vec3 half = cog_vec3_scale(cog_vec3_sub(box.max, box.min), .5f);
    const cog_vec3 away = cog_vec3_sub(cog_vec3_add(box.min, half), middle.origin);
    if (fabsf(cog_vec3_dot(away, side)) > cog_vec3_dot(side, side) + cog_vec3_dot(half, get_absolute(side)) ||
        fabsf(cog_vec3_dot(away, up)) > cog_vec3_dot(up, up) + cog_vec3_dot(half, get_absolute(up)))
        return false;
    // No farther than the box itself reaches, which tells of a tower.
    const float along = cog_vec3_dot(away, middle.direction),
                reach = cog_vec3_dot(half, get_absolute(middle.direction));
    *from = fmaxf(*from, along - reach);
    *to = fminf(*to, along + reach);
    // And where the picture moved along middle meets the box, as middle alone meets one larger by the picture, which
    // tells of wide ground.
    const cog_vec3 around = cog_vec3_add(get_absolute(side), get_absolute(up));
    return scene_cross_box(middle, (cog_box){cog_vec3_sub(box.min, around), cog_vec3_add(box.max, around)}, from, to);
}

bool scene_find_receivers(cog_scene scene, const cog_scene_pass *pass, const scene_light *light, cog_ray middle,
                          cog_vec3 side, cog_vec3 up, float *from, float *to) {
    static const char call[] = "scene_find_receivers";
    scene_render *r = scene_get_render(scene, call);
    view v;
    cog_rect viewport;
    if (!r || !view_of(scene, pass, call, &v, &viewport)) return false;
    prepare(scene, r, call);
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    const layout *l = layout_of(scene, r, &v, arena);
    float nearest = INFINITY, farthest = -INFINITY;
    for (uint32_t i = 0; i < l->batch_count; i++) {
        const batch *b = &l->batches[i];
        if (!is_receiving(&r->looks[b->look], call)) continue;
        for (uint32_t j = b->first; j < b->first + b->count; j++) {
            const prepared *p = &r->nodes[l->order[j] & scene_slot_mask];
            float enter = *from, leave = *to;
            if (!is_lit_by(p, light) || !find_before_picture(p->bounds, middle, side, up, &enter, &leave)) continue;
            nearest = fminf(nearest, enter);
            farthest = fmaxf(farthest, leave);
        }
    }
    core_api->arena_reset_to(arena, start);
    *from = nearest;
    *to = farthest;
    return nearest <= farthest;
}

// Whether all that given, NULL for nothing, binds can be drawn with. A stale handle fails the draw that binds it.
static bool is_given_ready(const scene_given *given) {
    for (uint32_t i = 0; given && i < given->binding_count; i++) {
        const cog_gfx_bind *bind = &given->bindings[i];
        const uint64_t id = bind->texture.id ? bind->texture.id : bind->buffer.id;
        const cog_gfx_resource kind = bind->texture.id ? COG_GFX_RESOURCE_TEXTURE : COG_GFX_RESOURCE_BUFFER;
        if (id && !scene_find_ready(id, gfx_resource_type_get(kind), nullptr)) return false;
    }
    return true;
}

// What of a look is in a map: its content number, which each of its things goes on from, apart for those that fade, 0
// until one is met.
typedef struct numbered_look {
    uint64_t number, fading_number;
    bool has_cutoff;
} numbered_look;

// A map's content number in the making.
typedef struct map_numbering {
    scene_render *render;
    const layout *l; // its render's last, its view culled and its subscribers called
    const cog_scene_pass *pass;
    cog_gfx_targets targets;
    const cog_world_head *world;
    const bool *casting;  // for each of the render's looks
    numbered_look *looks; // beside them
    uint64_t sum;
    const char *call;
} map_numbering;

// The content number of look p, whose material is desc, as the map has those of it that fade or not: 0 where it cannot
// be told (see scene_lay_out_casters).
static uint64_t make_look_number(const map_numbering *n, const look *p, const cog_material_desc *desc,
                                 bool is_fading) {
    const char *shader = core_api->resource_id_of(desc->shader.id);
    if (!shader || strncmp(shader, "cog:", 4) || !scene_material_has_ready_bindings(p->material, n->call) ||
        !is_given_ready(p->given))
        return 0;
    const scene_mesh *mesh = p->drawn;
    const cog_gfx_pipeline pipeline =
        scene_material_pipeline(p->material, n->pass, mesh, p->mirrored, is_fading, n->l->v.effects,
                                p->given ? p->given->flags : (scene_flag_names){}, &n->targets, n->call).pipeline;
    // Until its pipeline is ready nothing is drawn.
    const uint64_t pipeline_state = pipeline.id ? gfx_api->pipeline_get_state(pipeline) : COG_RESOURCE_PENDING;
    const uint64_t numbers[] = {p->material.id,     mesh->vertices.id, mesh->indices.id, mesh->vertex_count,
                                mesh->index_count, mesh->first_index, pipeline.id,      pipeline_state};
    uint64_t number = scene_mix_bytes(1, numbers, sizeof numbers);
    // Without a cutoff none of a material's values changes what is solid.
    if (desc->alpha_cutoff != 0) number = scene_material_mix_bindings(p->material, number, n->call);
    const cog_vec4 detail = pack_detail(&n->l->v.detail); // the camera's, which a card turns to
    const cog_vec3 *up = &n->l->v.detail.up;
    for (uint32_t i = 0; i < desc->feature_count; i++) {
        const bool is_full = !strcmp(desc->features[i], "FACE_CAMERA_FULLY");
        if (is_full || !strcmp(desc->features[i], "FACE_CAMERA"))
            number = scene_mix_bytes(number, &detail, sizeof detail);
        if (is_full) number = scene_mix_bytes(number, up, sizeof *up);
    }
    if (!p->given) return number;
    for (uint32_t i = 0; i < p->given->binding_count; i++) number = scene_mix_bind(number, &p->given->bindings[i]);
    return scene_mix_bytes(number, p->given->flags.text, p->given->flags.size);
}

// The look of a thing seen as seen, where n's map has it, NULL where it does not.
static numbered_look *find_numbered_look(const map_numbering *n, const seen_node *seen) {
    return seen->visibility >= OPAQUE && n->casting[seen->look] ? &n->looks[seen->look] : nullptr;
}

// Makes the number of the look of a thing seen as seen, where n's map has it: false where that cannot be told.
static bool number_look(const map_numbering *n, const seen_node *seen) {
    numbered_look *of = find_numbered_look(n, seen);
    uint64_t *number = !of ? nullptr : seen->share ? &of->fading_number : &of->number;
    if (!number || *number) return true;
    const look *p = &n->render->looks[seen->look];
    cog_material_desc desc;
    if (!scene_material_desc(p->material, &desc, n->call)) return false;
    of->has_cutoff = desc.alpha_cutoff != 0;
    return *number = make_look_number(n, p, &desc, seen->share);
}

// Adds to n's sum the thing in slot, seen as seen, whose look has its number, where n's map has it.
static void add_to_number(map_numbering *n, const seen_node *seen, uint32_t slot) {
    const numbered_look *of = find_numbered_look(n, seen);
    if (!of) return;
    scene_render *r = n->render;
    const cog_record *record = cog_world_record(n->world, r->nodes[slot].entity);
    uint64_t number = scene_mix_number(seen->share ? of->fading_number : of->number, seen->share);
    const cog_world_transform *stands = cog_record_value(record, scene_components.world_transform);
    if (stands) number = scene_mix_bytes(number, stands, sizeof *stands);
    const cog_tint *tint = of->has_cutoff ? cog_record_value(record, scene_components.tint) : nullptr;
    if (tint) number = scene_mix_bytes(number, tint, sizeof *tint);
    if (r->looks[seen->look].numbered) {
        const uint32_t row = get_drawing_row(r, slot | (uint32_t)seen->share << scene_share_shift);
        const scene_drawing *drawing = scene_drawing_list_get(&r->drawings, row);
        number = scene_mix_bytes(number, &r->drawings.numbers[drawing->first_number],
                                 drawing->count * sizeof *r->drawings.numbers);
    } else if (n->l->has_moved && r->moved.given[slot].first_joint) {
        number = scene_mix_number(number, scene_moved_get_joints_number(&r->moved, r->moved.given[slot].first_joint));
    }
    n->sum += number;
}

// The content number of what l, r's last, its view culled and its subscribers called, shows in the map that pass draws
// into a target of depth's format, 0 where it cannot be told (see scene_lay_out_casters). What each thing adds is
// summed up, so that the order they are drawn in, which a map does not show, makes no other.
static uint64_t make_map_number(scene_render *r, const layout *l, const cog_scene_pass *pass, cog_gfx_format depth,
                                cog_arena *arena, const char *call) {
    map_numbering n = {.render = r, .l = l, .pass = pass, .targets = {.depth = depth, .samples = 1},
                       .world = ecs_api->world_head(r->world, call), .casting = list_casting(r, arena, call),
                       .looks = COG_ARENA_ALLOC_ARRAY(arena, numbered_look, r->look_count), .call = call};
    memset(n.looks, 0, r->look_count * sizeof *n.looks);
    // The looks first, so that one that cannot be told spares looking at each thing.
    for (uint32_t i = 0; i < r->count; i++) {
        const seen_node *seen = &r->seen_nodes[i];
        if (!number_look(&n, seen) || (seen->share && !number_look(&n, seen + r->count))) return 0;
    }
    for (uint32_t i = 0; i < r->count; i++) {
        const seen_node *seen = &r->seen_nodes[i];
        add_to_number(&n, seen, r->ordered[i]);
        if (seen->share) add_to_number(&n, seen + r->count, r->ordered[i]);
    }
    // One after the other, so that two small ones that go up at once do not change places.
    for (uint32_t i = 0; i < r->told.count; i++)
        if (r->told.versions[i])
            n.sum += scene_mix_number(scene_mix_number(1, r->told.entities[i].index), r->told.versions[i]);
    // How deep the map is, which hangs on what stands before it.
    return scene_mix_bytes(n.sum, &l->v.projection, sizeof l->v.projection) | 1;
}

scene_map_content scene_lay_out_casters(cog_scene scene, cog_scene_pass *pass, const scene_frustum *swept,
                                        float smallest_size, cog_gfx_format depth, uint64_t *number) {
    static const char call[] = "scene_lay_out_casters";
    scene_render *r = scene_get_render(scene, call);
    view v;
    cog_rect viewport;
    if (!r || !view_of(scene, pass, call, &v, &viewport)) return SCENE_MAP_EMPTY;
    prepare(scene, r, call);
    const scene_frustum frustum = swept ? *swept : scene_frustum_of(cog_mat4_mul(v.projection, v.view));
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    layout *l = add_layout(r, &v, &frustum);
    leave_out_shadowless(r, &v.detail, smallest_size, call);
    const float nearest = find_nearest_caster(r, &v, list_casting(r, arena, call));
    scene_map_content content = nearest > -INFINITY ? SCENE_MAP_LAID_OUT : SCENE_MAP_EMPTY;
    if (content) {
        if (pass->projection.m[15]) { // orthographic
            // A thousandth nearer, for what rounding takes, and before the far one wherever that thing is.
            const float far = -1 / pass->projection.m[10],
                        near = fminf(-nearest - .001f * fmaxf(far, far + nearest), 0);
            pass->projection.m[10] = 1 / (near - far);
            pass->projection.m[14] = near / (near - far);
            l->v.projection = pass->projection;
        }
        call_draw_subscribers(scene, r, l, &frustum, arena);
        const uint64_t shown = number ? make_map_number(r, l, pass, depth, arena, call) : 0;
        if (shown && shown == *number) content = SCENE_MAP_KEPT;
        if (number) *number = shown;
    }
    // What its subscribers gave goes up with the next view that is drawn.
    if (content == SCENE_MAP_LAID_OUT)
        finish_layout(scene, r, l, arena);
    else
        r->layout_count--;
    core_api->arena_reset_to(arena, start);
    return content;
}

bool scene_make_pipelines(cog_scene scene, const cog_scene_pass *pass, cog_gfx_format depth) {
    static const char call[] = "scene_make_pipelines";
    scene_render *r = scene_get_render(scene, call);
    view v;
    cog_rect viewport;
    if (!r || !view_of(scene, pass, call, &v, &viewport)) return true;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    const layout *l = layout_of(scene, r, &v, arena);
    const cog_gfx_targets targets = {.depth = depth, .samples = 1};
    bool is_ready = true;
    for (uint32_t i = 0; i < l->batch_count; i++) {
        const look *p = &r->looks[l->batches[i].look];
        if (is_sprite_or_text(p)) continue;
        const cog_gfx_pipeline made =
            scene_material_pipeline(p->material, pass, p->drawn, p->mirrored, l->batches[i].is_fading, v.effects,
                                    p->given ? p->given->flags : (scene_flag_names){}, &targets, call).pipeline;
        is_ready &= !made.id || gfx_api->pipeline_get_state(made) != COG_RESOURCE_PENDING;
    }
    core_api->arena_reset_to(arena, start);
    return is_ready;
}

void scene_draw_debug(cog_scene scene, const cog_scene_pass *pass) {
    static const char call[] = "scene_api->draw_debug";
    if (!scene.id || !rendering(call)) return;
    if (!pass) {
        core_api->fail_at_call(call, "pass is NULL");
        return;
    }
    view v;
    cog_rect viewport;
    if (!scene_get_debug(scene, call) || !view_of(scene, pass, call, &v, &viewport)) return;
    const scene_debug *shapes = scene_debug_shown(scene, v.layers, call);
    if (!shapes) return;
    // Over what the pass's targets hold.
    cog_gfx_pass kept = pass->targets;
    for (int i = 0; i < 4; i++) kept.color[i].keep = true;
    kept.depth.keep = true;
    gfx_api->pass_begin(&kept);
    if (viewport.w > 0) gfx_api->set_viewport(viewport);
    scene_debug_draw(shapes, cog_mat4_mul(v.projection, v.view), drawn_area(pass, viewport, call));
    gfx_api->pass_end();
}

// target's depth buffer in r, kept for the frame, and in *first whether no camera drew into target before in the frame:
// made the first time, and again whenever the target's size or samples change. 0 while target is not ready, as the
// pass then draws nothing.
static cog_gfx_texture depth_buffer_of(scene_render *r, cog_gfx_texture target, bool *first) {
    *first = true;
    // A stale target is logged by the pass.
    cog_size size;
    uint32_t samples;
    if (!gfx_api->texture_ready(target, 0, nullptr, &size, &samples)) return (cog_gfx_texture){};
    uint32_t i = 0;
    while (i < r->depth_count && r->depths[i].target.id != target.id) i++;
    if (i == r->depth_count) {
        if (r->depth_count == r->depth_capacity) {
            r->depth_capacity = r->depth_capacity ? r->depth_capacity * 2 : 4;
            r->depths = core_api->realloc(r->depths, r->depth_capacity * sizeof *r->depths);
        }
        r->depths[r->depth_count++] = (depth_buffer){.target = target};
    }
    depth_buffer *d = &r->depths[i];
    *first = d->frame != r->frame;
    d->frame = r->frame;
    if (d->texture.id && d->size.w == size.w && d->size.h == size.h && d->samples == samples) return d->texture;
    // Made at once, inside the render callback; the one it replaces goes once the GPU is done with it.
    gfx_api->texture_destroy(d->texture);
    d->size = size;
    d->samples = samples;
    d->texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = depth_format, .size = size, .samples = samples, .render_target = true});
    return d->texture;
}

void scene_render_forward(cog_scene scene, cog_gfx_texture target) {
    static const char call[] = "scene_api->render_forward";
    if (!scene.id || !rendering(call)) return;
    scene_render *r = scene_get_render(scene, call);
    if (!r) return;
    double began = metric_begin_timing(&draw_time);
    prepare(scene, r, call);
    // Prepared, in order; the list stays as it is until the next prepare.
    const scene_cameras *cameras = &r->cameras;
    cog_world world = scene_get_world(scene, call);
    for (uint32_t i = 0; i < cameras->count; i++) {
        cog_entity entity = cameras->entities[i];
        const cog_camera *camera = ecs_api->entity_read(world, entity, scene_components.camera);
        if (!camera) continue;
        cog_gfx_texture drawn = camera->target.id ? camera->target : target;
        cog_color clear = camera->clear_color;
        bool first;
        cog_gfx_texture depth = depth_buffer_of(r, drawn, &first);
        cog_scene_pass pass = {
            .name = "color",
            .camera = entity,
            .targets.color[0] = {.texture = drawn,
                                 .keep = camera->keep_color,
                                 .clear = {scene_linear(clear.r), scene_linear(clear.g),
                                           scene_linear(clear.b), clear.a / 255.0f}},
            .targets.depth = {.texture = depth, .keep = camera->keep_depth && !first, .clear = {1}},
            .fogs_background = true,
        };
        // A stale target is logged by the pass.
        scene_draw_shadows(scene, entity, texture_size(drawn, 0, nullptr), &pass);
        // The first camera into a target clears the whole of its depth, the last frame's.
        draw(scene, &pass, first ? clears_color : clears_color | clears_depth, true);
    }
    metric_end_timing(&draw_time, began);
}
