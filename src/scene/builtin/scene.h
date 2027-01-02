// scene's private header: what each part of scene offers the rest of it (architecture.md, Scene).

#ifndef COG_SCENE_H
#define COG_SCENE_H

#include "scene/content_number.h"
#include "scene/linear_color.h"
#include "scene/nearest_point.h"
#include "ecs/api.h"
#include "gfx/api.h"
#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// scene's api's functions, which api.c puts in its struct (api.md, scene), named scene_<field>. scene's own files call
// them directly; every other module reaches them through the registry.
cog_scene scene_create(cog_world world);
void scene_destroy(cog_scene scene);
void scene_update(cog_scene scene);
cog_mat4 scene_entity_world_transform(cog_world world, cog_entity entity);
void scene_set_time_scale(cog_scene scene, float scale);
double scene_get_time(cog_scene scene);
void scene_set_ambient_light(cog_scene scene, cog_vec3 color);
void scene_set_listener(cog_scene scene, cog_entity entity);
COG_THREADSAFE cog_mesh scene_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices,
                                         cog_bytes indices);
COG_THREADSAFE void scene_mesh_update(cog_mesh mesh, cog_bytes vertices, cog_bytes indices);
COG_THREADSAFE cog_box scene_mesh_get_bounds(cog_mesh mesh);
COG_THREADSAFE cog_mesh scene_mesh_get(const char *id);
COG_THREADSAFE void scene_mesh_destroy(cog_mesh mesh);
COG_THREADSAFE cog_mesh scene_mesh_create_with_extra(cog_resource res, cog_mesh_layout layout, cog_bytes vertices,
                                                     cog_bytes indices, const cog_mesh_extra *extra);
COG_THREADSAFE const cog_mesh_extra *scene_mesh_get_extra(cog_mesh mesh);
COG_THREADSAFE cog_material scene_material_create(cog_resource res, const cog_material_desc *desc);
COG_THREADSAFE void scene_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind);
COG_THREADSAFE void scene_material_set_var(cog_material material, const char *name, const float *values,
                                           uint32_t count);
bool scene_material_get_binding(cog_material material, const char *name, cog_gfx_bind *bind);
COG_THREADSAFE void scene_material_set_struct_defaults(const char *type, cog_bytes values);
COG_THREADSAFE cog_material scene_material_get(const char *id);
COG_THREADSAFE void scene_material_destroy(cog_material material);
bool scene_camera_get_ray(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray);
bool scene_camera_get_target_pixel(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel);
COG_THREADSAFE cog_animation scene_animation_create(cog_resource res, cog_bytes data, float duration);
COG_THREADSAFE cog_animation scene_animation_create_flipbook(cog_resource res, const cog_gfx_sprite *frames,
                                                             uint32_t count, const float *durations, float fps);
COG_THREADSAFE uint32_t scene_animation_get_flipbook_frame(cog_animation animation, float time);
COG_THREADSAFE cog_animation scene_animation_get(const char *id);
COG_THREADSAFE void scene_animation_destroy(cog_animation animation);
cog_component scene_transform_component(void);
cog_component scene_node_component(void);
cog_component scene_visibility_component(void);
cog_component scene_draw_order_component(void);
cog_component scene_mesh_component(void);
cog_component scene_material_component(void);
cog_component scene_camera_component(void);
cog_component scene_light_component(void);
cog_component scene_sprite_component(void);
cog_component scene_text_component(void);
cog_component scene_sound_emitter_component(void);
cog_component scene_animation_state_component(void);
cog_component scene_world_transform_component(void);
cog_component scene_bounds_component(void);
cog_component scene_sprite_data_component(void);
cog_component scene_text_data_component(void);
cog_component scene_clip_component(void);
cog_component scene_tint_component(void);
cog_component scene_local_bounds_component(void);
cog_component scene_mesh_lods_component(void);
COG_THREADSAFE cog_mesh_lods scene_mesh_lods_create(cog_resource res, const cog_mesh_lod *lods, uint32_t count);
COG_THREADSAFE cog_mesh_lods scene_mesh_lods_get(const char *id);
COG_THREADSAFE uint32_t scene_mesh_lods_get_count(cog_mesh_lods lods);
COG_THREADSAFE void scene_mesh_lods_destroy(cog_mesh_lods lods);
cog_component scene_material_lods_component(void);
COG_THREADSAFE cog_material_lods scene_material_lods_create(cog_resource res, const cog_material *materials, uint32_t count);
COG_THREADSAFE cog_material_lods scene_material_lods_get(const char *id);
COG_THREADSAFE uint32_t scene_material_lods_get_count(cog_material_lods lods);
COG_THREADSAFE void scene_material_lods_destroy(cog_material_lods lods);
cog_component scene_smallest_size_component(void);
cog_component scene_no_shadow_component(void);
cog_component scene_camera_shadows_component(void);
cog_component scene_fog_component(void);
COG_THREADSAFE cog_fog scene_get_default_fog(void);
COG_THREADSAFE void scene_set_shadow_settings(const cog_shadow_settings *settings);
COG_THREADSAFE cog_shadow_settings scene_get_shadow_settings(void);
void scene_draw_shadows(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass);
void scene_node_set_parent(cog_world world, cog_entity node, cog_entity parent);
void scene_node_set_parent_after(cog_world world, cog_entity node, cog_entity parent, cog_entity after);
void scene_node_destroy_subtree(cog_world world, cog_command_buffer buffer, cog_entity node);
cog_entity scene_node_get_parent(cog_world world, cog_entity node);
cog_entity scene_node_get_first_child(cog_world world, cog_entity node);
cog_entity scene_node_get_last_child(cog_world world, cog_entity node);
cog_entity scene_node_get_next_sibling(cog_world world, cog_entity node);
cog_entity scene_node_get_prev_sibling(cog_world world, cog_entity node);
cog_entity scene_world_first_root(cog_world world);
cog_entity scene_world_last_root(cog_world world);
void scene_animation_play(cog_scene scene, cog_entity entity, cog_animation animation, bool loop, float fade_seconds);
void scene_animation_set_speed(cog_scene scene, cog_entity entity, float speed);
void scene_animation_stop(cog_scene scene, cog_entity entity);
float scene_animation_get_time(cog_scene scene, cog_entity entity);
void scene_render_forward(cog_scene scene, cog_gfx_texture target);
void scene_draw(cog_scene scene, const cog_scene_pass *pass);
const cog_entity      *scene_get_cameras(cog_scene scene, uint32_t *count);
const cog_entity      *scene_get_visible_lights(cog_scene scene, cog_entity camera, uint32_t *count);
void scene_draw_debug(cog_scene scene, const cog_scene_pass *pass);
cog_joint_matrix *scene_joint_matrices_add(cog_scene scene, uint32_t count, uint32_t *first);
uint32_t scene_moved_vertices_add(cog_scene scene, uint32_t count);
COG_THREADSAFE void scene_set_detail_settings(const cog_detail_settings *settings);
COG_THREADSAFE cog_detail_settings scene_get_detail_settings(void);
cog_scene_detail scene_camera_get_detail(cog_scene scene, cog_entity camera, cog_size size);
uint32_t *scene_drawing_add(cog_scene scene, const cog_scene_drawing *drawing);
bool scene_raycast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit);
uint32_t scene_raycast_all(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max);
COG_THREADSAFE void scene_debug_line(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds);
COG_THREADSAFE void scene_debug_box(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds);
COG_THREADSAFE void scene_debug_sphere(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds);
COG_THREADSAFE void scene_debug_text(cog_scene scene, cog_vec3 position, const char *text, cog_color color,
                                    float seconds);
COG_THREADSAFE void scene_debug_text_2d(cog_scene scene, cog_vec2 target_pixel, const char *text, cog_color color,
                                       float seconds);
void scene_set_debug_layers(cog_scene scene, uint32_t layers);

// Registers scene's components with ecs, once, describes them and gives ecs scene_is_component_derived (architecture.md,
// ECS, Described components), as scene is registered, so after ecs is: the process ends with a fatal log without it, or
// where a component has a name of theirs already.
void scene_register_components(void);

// Whether scene gave entity of world its component, a mesh or a material, for the sprite or the text it shows or as the
// first of its list, by the last update, rather than the game (scene.c): what ecs_api->component_is_derived asks. A
// text's mesh is told only while world has its scene, which the glyph meshes go with.
bool scene_is_component_derived(void *payload, cog_world world, cog_entity entity, cog_component component);

// Scene's components' ids (architecture.md, ECS, Components), in the order they are registered in, its public ones,
// which cog.h's id functions give, then entity and atlas, its own.
typedef struct scene_component_ids {
    cog_component transform, node, visibility, draw_order, mesh, material, camera, light, sprite, text, sound_emitter,
        animation_state, world_transform, bounds, sprite_data, text_data, clip, tint, local_bounds, mesh_lods,
        material_lods, smallest_size, no_shadow, camera_shadows, fog;
    // Scene's own, which cog.h leaves out: on each entity carrying cog_transform and cog_mesh, or cog_local_bounds in
    // its place, so cog_world_transform once derived, its scene_gpu_entity, which scene_update derives after packing
    // its animations; and on each entity drawing a sprite or a text, its scene_atlas, which scene_update derives with
    // its cog_sprite_data or cog_text_data.
    cog_component entity, atlas;
} scene_component_ids;

// The atlas an entity's sprite or text draws from, as render binds it in group 3 for the entity's batch
// (architecture.md, Scene, Sprites and Text): its texture as cog_atlas, and the embedded sampler of its filter,
// clamping to its edges, as cog_atlas_sampler, nearest for pixel art and pixel fonts; and for a text, that of its icons
// the same way, as cog_icon_atlas and cog_icon_atlas_sampler, 0 for a sprite.
typedef struct scene_atlas {
    cog_gfx_texture texture;
    cog_gfx_sampler sampler;
    cog_gfx_texture icon_texture;
    cog_gfx_sampler icon_sampler;
} scene_atlas;

// atlas's scene_atlas, with no icons', read inline from its object: all 0 for 0, and for a stale atlas, failing call.
// The update's.
scene_atlas scene_atlas_of(cog_gfx_atlas atlas, const char *call);

// Whether targets have a colour target.
static inline bool scene_targets_have_color(const cog_gfx_targets *targets) {
    for (int i = 0; i < 4; i++)
        if (targets->color[i] != COG_GFX_FORMAT_NONE) return true;
    return false;
}

// The placement of sprite, as cog_gfx_sprite_placement reads it, and its state in *state, as core_api->resource_object
// gives it: false for 0 silently, for a stale sprite failing call, and, silently, for a sprite not placed yet, its id,
// or its atlas's, still loading, and for one that failed.
static inline bool scene_sprite_get_placement(cog_gfx_sprite sprite, const char *call, cog_gfx_sprite_info *info,
                                              cog_resource_state *state) {
    const void *object =
        core_api->resource_object(sprite.id, gfx_resource_type_get(COG_GFX_RESOURCE_SPRITE), call, state, nullptr);
    return object && *state != COG_RESOURCE_FAILED && cog_gfx_sprite_placement(object, info);
}

extern scene_component_ids scene_components;

// Whether entity is alive in scene's world, with its component in *value, a pointer into its chunk valid as
// ecs_api->entity_read's, NULL where it lacks it: false for scene 0 or an entity not alive, silently, and for a stale
// scene or a call from a background job's item, failing call. The calls on entities' first step.
bool scene_entity_get(cog_scene scene, cog_entity entity, cog_component component, const void **value,
                      const char *call);

// Sets the component of entity, alive in scene's world, to value, adding it where entity lacks it, through scene's own
// buffer, applied at once.
void scene_entity_put(cog_scene scene, cog_entity entity, cog_component component, const void *value);

// The tree (tree.c; architecture.md, Scene, The tree): the roots of scene's world's nodes, in order, and the queries
// of a REMOVED and a CHANGED term on cog_node its settle reads, made with the scene, so no node's arrival or departure
// after it is missed, and freed with it.
struct cog_scene_tree {
    cog_entity first_root, last_root; // {0} for none
    cog_query removals, arrivals;
};
typedef struct cog_scene_tree scene_tree;

void scene_tree_make(scene_tree *tree, cog_world world);
void scene_tree_free(scene_tree *tree, cog_world world);

// Brings tree's links up to what the drains of world, its world's, did since its last call: each departed node,
// destroyed or stripped of cog_node, is spliced out of its siblings, its children becoming roots in order; then each
// node not yet linked, in the chunks stamped since, where a drain's arrivals are, is linked last under the parent its
// value names, in the order of the generations of their ids. It stamps cog_node where links change, and links nothing
// where no node arrived or left. The node functions settle first; so do the scene update, once it has
// given entities what it adds to them, and a render, which reads the links.
void scene_tree_settle(scene_tree *tree, const cog_world_head *world);

// The tree of the scene over world, NULL where world has none, failing call.
scene_tree *scene_tree_of(cog_world world, const char *call);

// scene's tree, NULL if scene cannot be used.
scene_tree *scene_get_tree(cog_scene scene, const char *call);

// Destroys a query a part of a scene made, unless its world is gone, which destroyed it.
void scene_query_destroy(cog_world world, cog_query query);

// The object of type that id names, while it is READY: NULL otherwise, silently for 0 and one still loading, and
// failing call, where given, for a stale handle or one of another type.
COG_THREADSAFE void *scene_find_ready(uint64_t id, const cog_resource_type *type, const char *call);

// The update's step after its sprites and texts are derived and before its tree is settled, so the rows it moves are
// seen as changed by this update alone: scene_entities_strip, then scene_derived_give, through scene's own buffer.
void scene_settle_components(cog_scene scene, const char *call);

// Derives scene's world's world transforms, shown and bounds below what changed, through scene's own buffer, with
// scene_derived_update: the update's step after its tree is settled.
void scene_derive(cog_scene scene, const char *call);

// The queries cameras, lights and picking keep (camera.c, light.c, pick.c), made with the scene and freed with it.
typedef enum scene_query {
    SCENE_QUERY_CAMERAS, // cog_camera, read-only
    SCENE_QUERY_LIGHTS,  // cog_light and cog_world_transform, read-only
    SCENE_QUERY_PICKS,   // cog_bounds, cog_world_transform and cog_mesh, read-only, and cog_visibility, optional
    SCENE_QUERY_COUNT,
} scene_query;

// scene's world, {0} if scene cannot be used: silently for 0, failing call otherwise.
cog_world scene_get_world(cog_scene scene, const char *call);

// scene's query of which, {0} if scene cannot be used.
cog_query scene_get_query(cog_scene scene, scene_query which, const char *call);

// Derivation (transform.c; architecture.md, Scene, Transforms and visibility): the queries a scene keeps to derive
// cog_world_transform, with shown, and cog_bounds below what changed, made with the scene and freed with it.
typedef struct scene_derived scene_derived;

scene_derived *scene_derived_make(cog_world world);
void scene_derived_free(scene_derived *derived);

// Gives all scene adds to each new entity through buffer, in one command, applied at once, so its row moves once:
// cog_world_transform to each with cog_transform, cog_scene_entity too to each of those with cog_mesh, and cog_bounds
// too where the mesh is ready.
void scene_derived_give(scene_derived *derived, cog_command_buffer buffer);

// The update's derivation, after scene_derived_give and its tree's settle: gives cog_bounds to each entity whose mesh
// got ready since it was given the rest, takes cog_world_transform and cog_bounds from those that no longer qualify,
// through buffer, applied at once, then computes them top down for the entities in the chunks whose cog_transform,
// cog_node or cog_visibility were stamped since its last call, and for all below each whose world transform or shown
// changed, and the bounds of those whose mesh or cog_local_bounds changed, or of every one where a mesh's
// bounds or a flipbook's frames changed since.
void scene_derived_update(scene_derived *derived, cog_command_buffer buffer);

// Tells every scene's next derivation that a mesh's bounds or a flipbook's frames changed outside it, so each entity's
// bounds are derived again. Any thread.
void scene_bounds_changed(void);

// A ready mesh's bounds in *bounds: false, silently, while it is not ready, and for 0 or a stale handle.
bool scene_mesh_bounds(cog_mesh mesh, cog_box *bounds);

// The axis-aligned box around box's eight corners under m, computed by Arvo's method.
static inline cog_box scene_box_transform(cog_box box, cog_mat4 m) {
    const float min[3] = {box.min.x, box.min.y, box.min.z}, max[3] = {box.max.x, box.max.y, box.max.z};
    // Whole columns of four, the last unused, which the compiler does at once.
    float lo[4], hi[4];
    for (int i = 0; i < 4; i++) lo[i] = hi[i] = m.m[12 + i];
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 4; i++) {
            float a = m.m[j * 4 + i] * min[j], b = m.m[j * 4 + i] * max[j];
            lo[i] += a < b ? a : b;
            hi[i] += a < b ? b : a;
        }
    return (cog_box){{lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}};
}

// Whether ray's line is in box anywhere from *enter to *leave along it, by the slab method, both of them narrowed to
// there. A line in a slab's plane is inside it or not.
static inline bool scene_cross_box(cog_ray ray, cog_box box, float *enter, float *leave) {
    const float origin[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float direction[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float min[3] = {box.min.x, box.min.y, box.min.z}, max[3] = {box.max.x, box.max.y, box.max.z};
    for (int axis = 0; axis < 3; axis++) {
        if (direction[axis] == 0) {
            if (origin[axis] < min[axis] || origin[axis] > max[axis]) return false;
            continue;
        }
        float to_min = (min[axis] - origin[axis]) / direction[axis];
        float to_max = (max[axis] - origin[axis]) / direction[axis];
        *enter = fmaxf(*enter, fminf(to_min, to_max));
        *leave = fminf(*leave, fmaxf(to_min, to_max));
    }
    return *enter <= *leave;
}

// Calls fn over ranges of count chunks, first to end, that cover them all, on several threads where they are many, and
// waits for it: fn writes only what is its range's own.
void scene_split_chunks(uint32_t count, void (*fn)(void *payload, uint32_t first, uint32_t end), void *payload);

// The same over count of anything else, an_item of them a thread's at a time, work enough to be worth another thread.
void scene_split(uint32_t count, uint32_t an_item, void (*fn)(void *payload, uint32_t first, uint32_t end),
                 void *payload);

// What a view is culled by: count planes, 16 at most, a frustum's six, each a normal pointing inwards, of unit length,
// and its offset, held by component, so that a test takes 8 at once. The rest are zero, which nothing lies outside.
typedef struct scene_frustum {
    float x[16], y[16], z[16], offset[16];
    uint32_t count;
} scene_frustum;

// The frustum of view_projection, whose clip space has depth 0 to 1.
scene_frustum scene_frustum_of(cog_mat4 view_projection);

// Whether a sphere at center of radius reaches f: it lies on no plane's outer side.
bool scene_frustum_reaches_sphere(const scene_frustum *f, cog_vec3 center, float radius);

// Whether box lies wholly on the outer side of one of f's 8 planes from first on.
static inline bool scene_is_box_outside(const scene_frustum *f, uint32_t first, const cog_box *box) {
    int outside = 0;
    for (uint32_t i = first; i < first + 8; i++) {
        // At the box's corner farthest along the plane's normal: if it lies outside, the whole box does.
        float x0 = f->x[i] * box->min.x, x1 = f->x[i] * box->max.x;
        float y0 = f->y[i] * box->min.y, y1 = f->y[i] * box->max.y;
        float z0 = f->z[i] * box->min.z, z1 = f->z[i] * box->max.z;
        outside |= (x0 > x1 ? x0 : x1) + (y0 > y1 ? y0 : y1) + (z0 > z1 ? z0 : z1) + f->offset[i] < 0;
    }
    return outside;
}

// Whether box reaches f: it lies wholly on no plane's outer side. A box crossing an edge reaches it. The first 8 planes
// apart from the rest, which few views have, and not in a loop, by which every view's would take longer.
static inline bool scene_frustum_reaches_box(const scene_frustum *f, cog_box box) {
    return !scene_is_box_outside(f, 0, &box) && (f->count <= 8 || !scene_is_box_outside(f, 8, &box));
}

// Rendering (render.c): each scene's clock, ambient light and what its frame's first draw made for the frame, kept
// with the scene from its create to its destroy.
typedef struct scene_render scene_render;

scene_render *scene_render_make(cog_world world);
void scene_render_free(scene_render *render);

// Flags that choose a shader's variant: their names in one text, each with its ending zero, in strcmp's order, each
// once, so that two lists of the same flags are the same bytes.
typedef struct scene_flag_names {
    const char *text; // NULL for none
    size_t size;      // with the zeros
} scene_flag_names;

// Whether the shader reflected, or any for NULL, tests flag.
bool scene_flag_is_tested(const cog_wgsl_reflection *reflection, const char *flag);

// Drawings (drawing.c): what a view's subscribers gave by scene_api->drawing_add, kept until the next view's, and what
// they gave a row with one, kept until the next prepare, since a view may be drawn in several passes.
typedef struct scene_given {
    const cog_gfx_bind *bindings; // group 3's, by @binding, their data copied
    uint32_t binding_count;
    scene_flag_names flags;
} scene_given;

typedef struct scene_drawing {
    cog_mesh mesh;                 // 0 for its row's own
    uint32_t count, first_number;  // its numbers, among the view's
    uint32_t seen;                 // what it is for, by its place among the render's seen nodes
    const scene_given *given;      // NULL for nothing
} scene_drawing;

typedef struct scene_drawing_list {
    scene_drawing *items;
    uint32_t count, capacity;
    uint32_t *numbers;
    uint32_t number_count, number_capacity;
    uint32_t *by_row; // by a row of render.c's: its drawing counted from 1, 0 for none; valid if count
    uint32_t row_count, row_capacity;
    cog_arena *given; // the frame's scene_givens and all they point at, NULL until one is given
} scene_drawing_list;

// Drops what was given with the last frame's drawings. Each prepare's.
void scene_drawing_list_drop_given(scene_drawing_list *drawings);

// Empties drawings for a view of row_count rows.
void scene_drawing_list_begin(scene_drawing_list *drawings, uint32_t row_count);

// What drawing gives its row of its own, copied: NULL for nothing. Of its flags, those that the shader reflected
// tests, since the others change nothing, or all of them for NULL.
const scene_given *scene_drawing_list_keep_given(scene_drawing_list *drawings, const cog_scene_drawing *drawing,
                                                 const cog_wgsl_reflection *reflection);

// How the numbers a and b, such as two ids, sort: 0 for the same.
static inline int scene_compare_numbers(uint64_t a, uint64_t b) {
    return a < b ? -1 : a > b;
}

// How a and b, either NULL for nothing, sort: 0 where both give the same, data by its bytes.
int scene_given_compare(const scene_given *a, const scene_given *b);

// items, of size bytes each, with room for count: moved, and *capacity at least doubled, where that is less.
void *scene_make_room(void *items, uint32_t *capacity, uint32_t count, size_t size);

// Has row drawn as drawing says, all but its first_number, in place of what it was given before: room for its numbers,
// until the next add, NULL for none.
uint32_t *scene_drawing_list_add(scene_drawing_list *drawings, uint32_t row, scene_drawing drawing);

// The drawing for row, which was given one.
static inline const scene_drawing *scene_drawing_list_get(const scene_drawing_list *drawings, uint32_t row) {
    return &drawings->items[drawings->by_row[row] - 1];
}

void scene_drawing_list_free(scene_drawing_list *drawings);

// What moves the vertices of a frame's meshes (moved.c): what a subscriber of COG_SCENE_DRAW_HOOK gave entities,
// joints' matrices and moved vertices, in one buffer.

// Where an entity's joints' matrices begin in the buffer, counted in matrices, 0 for none, and its moved vertices,
// counted in vertices, and the first vertex of its mesh in the mesh's own buffer: what the number of an instance with
// moved vertices leads cog:wgsl/moved to.
typedef struct scene_moved_places {
    uint32_t first_joint, first_vertex, first_of_mesh;
} scene_moved_places;

// Steps of the buffer from place on that hold what the CPU wrote from first on, up to the next run's.
typedef struct scene_moved_run {
    uint32_t place, first;
} scene_moved_run;

// What an entity was given: joints' matrices, for the frame, and moved vertices, for the view: its row's, and, where it
// fades and so has two, those of the second too.
typedef struct scene_moved_entity {
    uint32_t first_joint, first_vertices[2];
} scene_moved_entity;

typedef struct scene_moved {
    scene_moved_entity *given; // each entity's, by its slot in the mirror; NULL where the hook has no subscribers
    uint32_t step_count;       // given a place in the frame, the first, nobody's, among them
    cog_joint_matrix *written; // what the CPU writes in the frame, matrices and places, a step each
    uint64_t *written_numbers; // for each of those, 0 for one that goes on what is before it, 1 where a thing's begin,
                               // and there, once asked for, the content number of all of that
    uint32_t written_count, written_capacity;
    scene_moved_run *runs;
    uint32_t run_count, run_capacity, uploaded_run; // those before uploaded_run have gone up
    bool is_asked;     // room for vertices was, since the last upload
    bool has_vertices; // so it was before that, in the frame
    cog_gfx_buffer buffer;
    uint32_t buffer_capacity; // in steps; 0 has it made again
    cog_hook hook;            // COG_SCENE_MOVE_VERTICES_HOOK
} scene_moved;

// Lets the last frame's go: each prepare's.
void scene_moved_begin_frame(scene_moved *moved);

void scene_moved_free(scene_moved *moved);

// Tells moved that a thing's joints' matrices begin at first_joint.
void scene_moved_mark_joints(scene_moved *moved, uint32_t first_joint);

// The content number of the joints' matrices that begin at first_joint, marked, up to where another thing's begin.
uint64_t scene_moved_get_joints_number(scene_moved *moved, uint32_t first_joint);

// The number of an instance given places, moved vertices' among them, which leads cog:wgsl/moved to a copy of them in
// the buffer, so before the upload. That of one given no vertices is its first_joint alone.
uint32_t scene_moved_add_places(scene_moved *moved, scene_moved_places places);

// Uploads what was written since the last upload and has the vertices asked for since written, scene's: once for each
// view, its numbers added and its first pass not begun.
void scene_moved_upload(cog_scene scene, scene_moved *moved);

// scene's, for call to add count to: NULL, failing call, but while a subscriber of COG_SCENE_DRAW_HOOK is called for
// it, and for a count of 0.
scene_moved *scene_get_moved_for_count(cog_scene scene, uint32_t count, const char *call);

// How many joints' matrices and places have gone to the GPU so far, across every scene: for tests, which see those a
// frame's views share go once.
uint64_t scene_uploaded_joint_matrices_get(void);

// The default render, the loop's when the game sets no render callback (architecture.md, Main loop): every live scene
// through the forward pipeline into target, in the order they were created.
void scene_render_default(cog_gfx_texture target);

// scene's rendering state, NULL if scene cannot be used.
scene_render *scene_get_render(cog_scene scene, const char *call);

// How often scenes' per-frame GPU work has run so far, across every scene, and how often group 0 was uploaded, once
// per view a frame draws: for tests, which see a scene drawn twice in a frame, or by two pipelines through one camera,
// do each once.
uint64_t scene_frames_prepared(void);
uint64_t scene_group_0_uploads(void);

// How many looks scene's last prepared frame drew with, a mesh, a material, an atlas and mirroring each: for tests,
// which see that those of many kinds are each found once.
uint32_t scene_get_look_count(cog_scene scene);

// The inspection hook (spec-v0.1.0.md, Testing Decisions): what each scene_draw of the last frame that drew
// anything gave gfx. Kept only while scene_inspect is on, so it costs nothing unread. For tests; the main thread's,
// read between renders.
typedef struct scene_inspected_draw {
    cog_mesh mesh;
    cog_material material;
    cog_gfx_pipeline pipeline; // the material's for the pass, its mesh's layout and the pass's targets
    uint32_t instance_count;
    const cog_entity *entities; // each instance's, in instance order
} scene_inspected_draw;

typedef struct scene_inspected_pass {
    const char *name;
    cog_scene scene;
    cog_entity camera;           // {0} for a pass's own view
    cog_mat4 view, projection;   // the view drawn from
    uint32_t layers;             // the layers it drew, 0 read as 1
    cog_gfx_bind bindings[8];    // group 2, as the pass gave them
    uint32_t binding_count;
    const scene_inspected_draw *draws; // in the order drawn; a material skipped in the pass has none
    uint32_t draw_count;
    uint32_t solid_count;     // of its batches, those before the background in fog by height; 0 with none in the pass
    const cog_entity *culled; // in its layers, but with world bounds outside its frustum, or under its smallest size
    uint32_t culled_count;
} scene_inspected_pass;

// Starts keeping what draws give gfx, from the next scene_draw, or stops and lets it go.
void scene_inspect(bool on);

// The last frame's draws, in the order made, and their count in *count; valid until the next frame draws.
const scene_inspected_pass *scene_inspection(uint32_t *count);

// Cameras (camera.c).

// camera's projection over a viewport of width by height pixels: its defaults applied, and orthographic height 0 the
// viewport's height, so one unit is one pixel.
cog_mat4 scene_camera_projection(const cog_camera *camera, float width, float height);

// camera's near plane in x and its far one in y, its defaults applied.
cog_vec2 scene_camera_get_planes(const cog_camera *camera);

// The view and projection of camera on its entity of world through viewport, in pixels, and its place in the world:
// false while the viewport has no size.
bool scene_camera_get_view(cog_world world, cog_entity entity, const cog_camera *camera, cog_rect viewport,
                           cog_mat4 *view, cog_mat4 *projection, cog_vec3 *position);

// Sound (sound.c; api.md, scene; architecture.md, Scene, Threads and sound): the queries a scene keeps to move its
// world's emitters, made with the scene and freed with it, and the listener, which at most one entity, in any scene, is
// at a time.
typedef struct scene_sounds scene_sounds;

scene_sounds *scene_sounds_make(cog_world world);
void scene_sounds_free(scene_sounds *sounds);

// Moves the voice of each emitter whose chunk's cog_sound_emitter or cog_world_transform changed since to its world
// position, and the listener to its entity's world position and rotation if that entity is scene's and alive.
void scene_sounds_update(scene_sounds *sounds, cog_scene scene);

// scene's sounds updated: each update's last step.
void scene_sounds_follow(cog_scene scene, const char *call);

// camera's viewport in a target of size pixels: its fractions of the target from its top left, each edge rounded to a
// whole pixel and clamped to the target, so viewports sharing an edge neither overlap nor leave a gap; the whole target
// for all zero. Its width or height may be 0.
cog_rect scene_camera_viewport(const cog_camera *camera, cog_size size);

// A scene's camera entities sorted by order, as scene_get_cameras lists them, and the size of the target each
// last rendered into, which its rays and target pixels read between renders, kept with its rendering state: each list
// made since its last update stays valid until the next.
typedef struct scene_cameras {
    cog_arena *arena;           // the lists made since the last update, NULL until the first
    const cog_entity *entities; // the last list made, NULL for none
    uint32_t count;
    // The cameras rendered so far, each with the size of the target it last rendered into.
    struct scene_rendered {
        cog_entity camera;
        cog_size size;
        uint64_t counted_frame; // the last frame cog.scene.drawn counted it in, 0 for none
    } *rendered;
    uint32_t rendered_count, rendered_capacity;
} scene_cameras;

void scene_cameras_free(scene_cameras *cameras);

// The entities query, the scene's cameras query, hands out, sorted by order, those of one order by entity index, into
// cameras: its last list where that holds the same entities, else a new one. An update first lets every list go with
// reset, and the target sizes of the entities no longer cameras.
void scene_cameras_sort(scene_cameras *cameras, cog_query query, bool reset);

// The size of the target camera last rendered into, {0, 0} before its first render.
cog_size scene_camera_rendered(const scene_cameras *cameras, cog_entity camera);

// Keeps size as the size of the target camera last rendered into.
void scene_camera_set_rendered(scene_cameras *cameras, cog_entity camera, cog_size size);

// Whether cog.scene.drawn has yet to count camera, one rendered into, in frame, which it then has.
bool scene_camera_begin_count(scene_cameras *cameras, cog_entity camera, uint64_t frame);

// camera's cog_camera in scene's world, the world in *world: NULL, silently, for scene 0 or camera 0, and for a scene
// that cannot be used, or an entity without a camera there, a stale one included, failing call, naming it name.
const cog_camera *scene_camera_of(cog_scene scene, cog_entity camera, const char *name, cog_world *world,
                                  const char *call);

// scene's cameras (render.c), NULL if scene cannot be used.
scene_cameras *scene_get_camera_list(cog_scene scene, const char *call);

// Detail (detail.c; architecture.md, Scene, Detail).

// The measure of detail of the view of these matrices, at position, in a picture height pixels high, of no camera.
cog_scene_detail scene_detail_measure(const cog_mat4 *view, const cog_mat4 *projection, cog_vec3 position,
                                      float height);

// Fog (fog.c; architecture.md, Scene, Fog).

// What a file's cog_fog has for a field it leaves out.
constexpr cog_fog scene_default_fog = {
    .half_distance = 250,
    .most_cover = 1,
    .color = {188, 203, 220, 255},
};

// What shaders take of a view's fog, the end of cog:wgsl/scene's CogScene, whose fog_ fields say what each is. All
// zeros, by which nothing is hidden, for a view with none.
typedef struct scene_fog_numbers {
    float start;
    cog_vec3 color;
    float most;
    cog_vec3 rates;
    float far, level, fall, along, at_camera;
} scene_fog_numbers;

// Those of given in the view of camera, whose matrix is view, from position, each of its fields brought into its range
// first.
scene_fog_numbers scene_make_fog_numbers(const cog_fog *given, const cog_camera *camera, const cog_mat4 *view,
                                         cog_vec3 position);

// color, linear, in fog as what stands at the far plane straight ahead of position, view's place, is in view, its alpha
// as it was.
cog_vec4 scene_make_fogged_background(const scene_fog_numbers *fog, const cog_mat4 *view, cog_vec3 position,
                                      cog_vec4 color);

// Lights (light.c; api.md, scene; architecture.md, Scene, Lights).

// cog:wgsl/scene's CogLight, as WGSL lays it out: a light in world space, with its defaults applied.
typedef struct scene_light {
    cog_vec3 position;
    uint32_t kind;      // its cog_light_type
    cog_vec3 direction; // unit, down its node's -Z
    float range;
    cog_vec3 color;
    float intensity;
    float inner_cos, outer_cos; // of its half-angles
    uint32_t layers, cast_shadows;
} scene_light;

static_assert(sizeof(scene_light) == 64);

// A scene's lights as its update collected them, and each camera's visible ones, kept until its next update with its
// rendering state, from the scene's create to its destroy.
typedef struct scene_lights {
    scene_light *lights;     // those that ask for shadows first, since shadows.c tells of a view's first ones alone
    cog_entity *entities;    // each light's entity
    uint32_t count, capacity;
    // Each camera's visible lights' entities: cameras[i]'s are the visible_counts[i] from visible + i * count.
    cog_entity *cameras;
    uint32_t *visible_counts;
    uint32_t camera_count, camera_capacity;
    cog_entity *visible;
    uint32_t visible_capacity;
    bool has_asked_for_shadows; // once a directional or a spot light with cast_shadows was collected, shown or not
} scene_lights;

void scene_lights_free(scene_lights *lights);

// Collects the lights query, the scene's lights query, hands out into lights, from the world transforms the update
// derived, but for those it derived not shown, the cameras' visible lights kept before dropped. Notes the first that
// asks for shadows, those not shown among them.
void scene_lights_collect(scene_lights *lights, cog_query query);

// The indices of the lights a view of view_projection sees, into indices, with room for all of lights', and their
// count: every directional light, and each point and spot light whose range reaches the view's frustum.
uint32_t scene_lights_cull(const scene_lights *lights, cog_mat4 view_projection, uint32_t *indices);

// Keeps the lights camera's view of view_projection sees, for scene_get_visible_lights: once per camera after a
// collect.
void scene_lights_keep_visible(scene_lights *lights, cog_entity camera, cog_mat4 view_projection);

// scene's lights (render.c), NULL if scene cannot be used.
scene_lights *scene_get_lights(cog_scene scene, const char *call);

// What a file's cog_camera_shadows has for a field it leaves out, and a new game's settings for every camera.
constexpr cog_camera_shadows scene_default_camera_shadows = {
    .cascades = 4, .distance = 500, .cascade_split = 1.f / 3, .cascade_blend = .1f, .distance_fade = .1f,
    .suns = 1, .spot_lights = true};

// Shadows (shadow_calls.c): what cog_shadows_register, in shadows.c, gives scene, which names nothing of theirs.
typedef struct scene_shadow_hooks {
    const char *wgsl; // cog:wgsl/shadows
    // scene_api's two, each refusal but that of a game without shadows the first's. From any thread.
    void (*set_settings)(const cog_shadow_settings *settings);
    cog_shadow_settings (*get_settings)(void);
    // scene_api->draw_shadows, what it refuses among it. What pass's bindings point at stays as it is until the next call.
    void (*draw)(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass);
    void (*forget_scene)(cog_scene scene); // as it is destroyed
    void (*release)(void);                 // at scene's shutdown
} scene_shadow_hooks;

// Fills them, for cog_shadows_register, before scene embeds its WGSL: later it ends the process with a fatal log.
void scene_fill_shadow_hooks(const scene_shadow_hooks *filled);

// The text of cog:wgsl/shadows, the hooks' or, without them, one by which everything is lit. From any thread.
const char *scene_get_shadows_wgsl(void);

// Logs, once, what to call, as a light first asks for shadows where none are registered.
void scene_check_shadows_registered(void);

// The size of what targets draw into, {0, 0} where they name no texture: false while it is not known, its texture not
// ready or stale.
bool scene_get_targets_size(const cog_gfx_pass *targets, cog_size *size);

// The hooks' other two, where they are filled.
void scene_forget_shadows(cog_scene scene);
void scene_release_shadows(void);

typedef enum scene_map_content {
    SCENE_MAP_EMPTY,    // nothing casts
    SCENE_MAP_KEPT,     // the map shows it all already
    SCENE_MAP_LAID_OUT, // it is to be drawn
} scene_map_content;

// Lays out what casts a shadow for pass, a pass named "depth" of a light's view (render.c), by which scene_draw then draws
// it, in any texture: all that such a pass draws but what has a cog_no_shadow, or stands under smallest_size pixels large
// by pass's detail, which is set, 0 for none, of which COG_SCENE_DRAW_HOOK's subscribers are not told. It is culled by
// swept, or for NULL by the frustum of its matrices. A directional light's projection is orthographic, its near plane
// at 0. What swept leaves may stand before that, and so pass is given the projection with its near plane right before
// the nearest of what casts that stands before the map, by its box, before COG_SCENE_DRAW_HOOK's subscribers read it. A
// spot light's is a perspective one, which stays as it is. Where nothing casts pass is left as it was.
// Where number is given it has the content number of what the map holds, drawn by the same view, or 0 for none, and is
// given that of what it is to show, drawn into depth's format by the pipelines there are: where the two are one nothing
// is laid out. 0 again where that cannot be told: for a thing of a game's own shader, one whose id does not begin with
// "cog:", and while what something binds is not ready. For shadows alone, in the render, outside any pass.
scene_map_content scene_lay_out_casters(cog_scene scene, cog_scene_pass *pass, const scene_frustum *swept,
                                        float smallest_size, cog_gfx_format depth, uint64_t *number);

// Asks for the pipelines that scene_draw would draw pass with, one of depth alone that it has just drawn, into a target
// of depth's format and by pass's bias: false while one that no other stands in for is still compiled. One that failed is
// not waited for.
bool scene_make_pipelines(cog_scene scene, const cog_scene_pass *pass, cog_gfx_format depth);

// Whether the view of pass shows a thing that light lights, by its layers and its range, and that reads shadows, its
// shader testing IS_SHADOWED. That view is laid out for it, as scene_draw of pass then finds it in the frame, so asking
// before the maps are drawn works nothing out twice. For shadows alone, in the render, outside any pass.
bool scene_shows_receiver(cog_scene scene, const cog_scene_pass *pass, const scene_light *light);

// The same of an orthographic camera's view, and where along it they stand: narrows *from and *to, metres along middle,
// to what holds the part before the picture of each one's box, and seldom to more. middle is the line through the middle
// of the picture, and side and up go from there to its right edge and to its upper one.
bool scene_find_receivers(cog_scene scene, const cog_scene_pass *pass, const scene_light *light, cog_ray middle,
                          cog_vec3 side, cog_vec3 up, float *from, float *to);

// Scene's embedded resources (api.md, Resources): "cog:shaders/unlit", "cog:shaders/lit", "cog:shaders/sprite",
// "cog:shaders/text", "cog:shaders/clear", "cog:shaders/fog_background", "cog:shaders/debug", "cog:materials/default"
// and the meshes "cog:meshes/quad", "cog:meshes/plane", "cog:meshes/cube" and "cog:meshes/sphere", made once, by the
// first scene call that may need them: a scene's create, a mesh's get, or a material's create or get, which first
// embeds "cog:wgsl/scene", "cog:wgsl/lighting", "cog:wgsl/shadows", "cog:wgsl/material", "cog:wgsl/moved",
// "cog:wgsl/packed_normal", "cog:wgsl/morph", "cog:wgsl/skin", "cog:wgsl/face_camera", "cog:wgsl/fade", "cog:wgsl/fog",
// "cog:wgsl/sprite" and "cog:wgsl/text" through gfx_api->embed_wgsl.
COG_THREADSAFE void scene_embed(void);

// A texture of group 1 that a built-in shader's material takes while it sets none of that name: an embedded one's id.
typedef struct scene_default_texture {
    const char *name, *texture;
} scene_default_texture;

// shader's group 1 textures' defaults (api.md, Resources), their count in *count: none for a shader not built in.
const scene_default_texture *scene_shader_defaults(cog_gfx_shader shader, uint32_t *count);

// What a uniform of the WGSL type named type holds while a material sets none of it, in a game's own shader too: what
// scene_material_set_struct_defaults was given for it, or scene has for its own, CogLitMaterial's, and {} for any other
// type, whose uniforms are zeros.
cog_bytes scene_struct_get_defaults(const char *type);

// Shaders' variants (architecture.md, Scene, Materials), for any shader whose source tests a flag: one for each set of
// those flags that a mesh, a material drawn with it and what a subscriber gave its entity have between them.

// What a pass has its things drawn in, each by a flag of their shader. One whose variant is not ready is drawn by
// another, with fewer (see scene_material_pipeline).
typedef enum scene_effect : uint8_t {
    SCENE_SHADOWED = 1,         // IS_SHADOWED: it reads shadows
    SCENE_FOGGED = 2,           // IS_FOGGED: its camera has fog, and its material no NO_FOG
    SCENE_FOGGED_BY_HEIGHT = 4, // IS_FOGGED_BY_HEIGHT, beside SCENE_FOGGED alone: that fog thins with height
} scene_effect;

// What a mesh and a material drawn have, and what was given with them, by which their shader's variant is chosen.
typedef struct scene_variant_traits {
    const cog_mesh_layout *layout; // HAS_NORMAL and the like for each location scene_layout_has_attribute gives
    const char *const *textures;   // the names of those the material sets, HAS_ and the name in capitals each
    uint32_t texture_count;
    float alpha_cutoff;            // HAS_ALPHA_CUTOFF unless it is 0, its bits in ALPHA_CUTOFF_BITS
    const char *const *features;   // the material's, "NAME" or "NAME=VALUE" each, the last of a name counting
    uint32_t feature_count;
    scene_flag_names given;        // by scene_api->drawing_add
    const char *mesh_flag;         // by who made the mesh, NULL for none
    bool is_fading;                // IS_FADING
    uint8_t effects;               // scene_effects
    cog_gfx_blend blend;           // the material's: in fog, and there alone, IS_BLENDED_ADD and the like
} scene_variant_traits;

// The flag of the variant for the two levels of what fades, by which cog:wgsl/fade drops pixels.
constexpr char scene_fading_flag[] = "IS_FADING";

// The flag of the variant that reads shadows, in a pass with is_shadowed, which cog:wgsl/shadows tests.
constexpr char scene_shadowed_flag[] = "IS_SHADOWED";

// The flag of the variant drawn in fog, which cog:wgsl/fog tests.
constexpr char scene_fogged_flag[] = "IS_FOGGED";

// Each of scene_effect.
typedef struct scene_effect_kind {
    scene_effect effect;
    const char *flag; // its shader's
    const char *name; // what a thing drawn without it lacks, in a log
} scene_effect_kind;

constexpr uint32_t scene_effect_count = 3;
extern const scene_effect_kind scene_effect_kinds[scene_effect_count];

// shader's variant for what is drawn of traits, made the first time it is asked for, PENDING until it has compiled,
// and shared by all that have the same of the flags shader tests: shader itself where they have none of them, and while
// it is not ready. The main thread's.
cog_gfx_shader scene_variant_get(cog_gfx_shader shader, const scene_variant_traits *traits);

// Lets go of the variants of shaders that are not ready or were made again since, and of all once the device was lost,
// debug's made with TEXT too, so that each is made again as it is next asked for. Each prepare's.
void scene_variants_drop_stale(void);

// Whether a variant made so far is still PENDING: for tests, which step until the variants a render asked for draw.
bool scene_variants_pending(void);

// Meshes (api.md, scene; architecture.md, Scene, Meshes): a resource holding one vertex buffer and, when indexed, one
// index buffer, each part of it, made on the main thread; it turns READY once they are. An update makes new parts,
// drawn in its place once they are made. A device loss loses a mesh drawn, so its id reloads it.

// scene's between_updates and shutdown: the first releases what other modules put on meshes that no longer have it, the
// second that and what they put on every other mesh.
void scene_mesh_extras_release_let_go(void *payload, uint64_t updates);
void scene_mesh_extras_release_every(void *payload);

// The mesh resource type, for tests, which mark a mesh lost as the device's loss would.
extern const cog_resource_type scene_mesh_resource;

// What drawing reads of a ready mesh. A gfx vertex layout holds 8 attributes, so a pipeline reading more of them reads
// the rest through a second layout, in vertex buffer slot 1, over the same buffer.
typedef struct scene_mesh {
    cog_mesh_layout layout;
    const char *flag; // given by scene_api->mesh_create_with_extra, one pointer for equal ones; NULL for none
    uint32_t offsets[16]; // each location's, implied by the layout
    uint32_t stride;
    uint32_t slots; // the vertex buffer slots a pipeline reading every location takes: 2 past 8 locations, else 1
    uint32_t vertex_count, index_count; // index_count 0: not indexed
    uint32_t first_vertex, first_index; // of a part of buffers shared with others, 0 of its own
    cog_gfx_buffer vertices, indices;   // indices 0: not indexed
    cog_gfx_index_format index_format;  // U16 where every index fits, else U32
} scene_mesh;

// Whether layout has at location what a shader reads there: 4 unsigned integers for the joints at 5, for the weights at
// 6 a format of 4 components read as floats, which is a float, half-float, unorm or snorm one, and any such elsewhere.
bool scene_layout_has_attribute(const cog_mesh_layout *layout, uint32_t location);

// A ready mesh, NULL while it is not ready and for 0, silently, and for a stale handle, failing call. The main
// thread's: it stays valid until the frame ends.
const scene_mesh *scene_mesh_ready(cog_mesh mesh, const char *call);

// Whether mesh went with the device, and no create has put another in its place: false for 0 and a stale handle,
// silently. The main thread's.
bool scene_mesh_is_lost(cog_mesh mesh);

// What a mesh placed in buffers it does not own draws: 32-bit indices of indices from first_index, over vertices.
typedef struct scene_mesh_part {
    cog_gfx_buffer vertices, indices;
    uint32_t first_index, index_count;
} scene_mesh_part;

// A mesh of layout, READY at once, whose owner makes and destroys the buffers it draws from and places it in them, as
// scene does its texts' glyph meshes (text.c): 0 for a layout no mesh has, failing call. It draws nothing until it is
// placed, and scene_api->mesh_update refuses it.
cog_mesh scene_mesh_create_placed(cog_mesh_layout layout, const char *call);

// Places mesh, one scene_mesh_create_placed made, at part, its positions within bounds: from then on it draws that,
// and nothing where part's vertices are 0. On the update's thread or the main one while no other reads meshes.
void scene_mesh_place(cog_mesh mesh, scene_mesh_part part, cog_box bounds);

// Materials (api.md, scene; architecture.md, Scene, Materials): a resource holding a shader, its render state and its
// group 1 bindings by name; it turns READY with its shader, and FAILED with it. A node with a mesh and no material
// draws "cog:materials/default".

// scene_material_create without embedding scene's resources, failing call: for the loader of "cog:materials/default",
// which runs inside scene_embed, under the lock a create's embedding would take again.
COG_THREADSAFE cog_material scene_material_make(cog_resource res, const cog_material_desc *desc,
                                                  const char *call);

// material's desc as its create kept it, the render state with it, its depth_compare DEFAULT read as LESS: false for 0
// silently, for a stale handle failing call, and for one whose id still loads. What draws are ordered by and pipelines
// made from. The main thread's.
bool scene_material_desc(cog_material material, cog_material_desc *desc, const char *call);

// Whether a pass named "depth" draws what has a material of desc.
static inline bool scene_is_drawn_in_depth(const cog_material_desc *desc) {
    return desc->blend == COG_GFX_BLEND_NONE && !desc->no_depth_write;
}

// A pipeline that draws a mesh. Where its shader reads the joints or the weights, locations 5 and 6, that the mesh does
// not have, it reads zeros in their place, one element of scene_zeros_size bytes for every vertex, from the vertex
// buffer slot zeros_slot, the first past the mesh's.
typedef struct scene_mesh_pipeline {
    cog_gfx_pipeline pipeline; // 0 where nothing is drawn
    uint32_t zeros_slot;       // scene_no_zeros for a pipeline that reads none
    bool is_depth_only;        // has no fragment stage
} scene_mesh_pipeline;

constexpr uint32_t scene_no_zeros = UINT32_MAX, scene_zeros_size = 16;

// Whether what is drawn with a material can fade: one answer for all its variants, whatever pass and mesh each is for,
// so READY once the first of them is and NONE once one failed. One not ready beside it is stood in for as it is drawn.
typedef enum scene_fade_state : uint8_t {
    SCENE_FADE_AWAITED, // once the variant for it, made as something first fades, is ready
    SCENE_FADE_READY,
    SCENE_FADE_NONE, // its shader does not test IS_FADING, or a variant for it failed: it goes and comes at once
} scene_fade_state;

// Whether pass is the one named "depth", which draws what is solid, whatever entry points its shader has.
bool scene_is_depth_pass(const cog_scene_pass *pass);

// The pipeline that draws mesh with material, its render state, in pass into targets of those formats and samples, made
// the first time it is asked for and kept with the material: one for each pass's name, whether it shows both faces, its
// bias, mesh layout, mirrored or not, fading or not, targets, count of the textures the material sets and flags given
// with the entity's drawing, from its shader's variant for mesh, it and them. is_fading is for a level of what fades:
// until the one for it is ready, and for good where that failed, the one that does not fade is given in its place.
// Where pass reads shadows and the shader tests IS_SHADOWED, it is for a variant with them, and where view_effects, the
// scene_effects of pass's view, all of them fog's, have fog, its name is not "depth", the shader tests IS_FOGGED and
// the material has no NO_FOG, for one in fog of that kind, by height or not. Until that is ready the first that is of
// these is given in its place: the one with the same shadows in the other kind of fog, those without shadows in the one
// kind and the other, the one with shadows and no fog, and the one with neither. Each is asked for only once all before
// it failed, and until then given only where it was asked for before, so where none was nothing is. What it is then
// drawn without is logged, once for the material and each effect. In a view with no fog one in fog of either kind
// stands in too, with the same shadows or without, where there is one, as it draws the same there. mirrored is for
// entities whose world transforms mirror mesh, turning its triangles' winding around: their front faces are clockwise.
// Its fragment entry point is fs_<pass>, or none where the shader has no fs_<pass>, drawing depth only and leaving any
// colour targets as they are. In the pass "depth" those of "color" stand in for the ones the shader lacks, the fragment
// one only where the material has a cutoff or is_fading. 0 while the material or that variant is not ready, for 0
// silently and a stale handle failing call, and where the material is skipped in the pass: the variant failed, or has
// no vs_<pass>, or the pass is "depth" and the material is blended or writes no depth, silently, or it reads a location
// mesh does not have, but for 5 and 6, logged once. The render callback's.
scene_mesh_pipeline scene_material_pipeline(cog_material material, const cog_scene_pass *pass,
                                            const scene_mesh *mesh, bool mirrored, bool is_fading,
                                            uint8_t view_effects, scene_flag_names given,
                                            const cog_gfx_targets *targets, const char *call);

// Whether material's shader declares anything in group 3, for what is given with entity's drawing: where it does not, a
// warning naming both, once for the material. True while the shader is not ready. The render callback's.
bool scene_material_check_group_3(cog_material material, cog_entity entity, const char *call);

// What is wrong with bind, as what follows its name in a message, NULL where it sets exactly one of its members.
const char *scene_find_bind_problem(const cog_gfx_bind *bind);

// How many pipelines scene_material_pipeline has made so far, across every material: for tests, which see later
// frames reuse them.
uint64_t scene_pipelines_made(void);

// Whether material is ready, with the instance component its desc named in *instance_component and whether it can fade
// in *fade: false for 0 silently, and for a stale handle, failing call. The render callback's.
bool scene_material_ready(cog_material material, cog_component *instance_component, scene_fade_state *fade,
                          const char *call);

// Whether all that material binds can be drawn with: each texture and buffer ready, or a texture failed where the
// slot's default is drawn in its place. Each is asked about only until all are, and again once one is set or the
// device was lost. A stale handle fails call. The render callback's, or a gather's, one thread at a time.
bool scene_material_has_ready_bindings(cog_material material, const char *call);

// number with all that material, a ready one, binds, its vars among it, after it. The render callback's.
uint64_t scene_material_mix_bindings(cog_material material, uint64_t number, const char *call);

// number with bind after it, its data by its bytes.
static inline uint64_t scene_mix_bind(uint64_t number, const cog_gfx_bind *bind) {
    const uint64_t numbers[] = {bind->buffer.id, bind->offset, bind->size, bind->texture.id, bind->sampler.id};
    return scene_mix_bytes(scene_mix_bytes(number, numbers, sizeof numbers), bind->data.ptr, bind->data.size);
}

// The instance components every material made so far names, each once, in the order first named: up to capacity of
// them into components, giving how many there are. From any thread.
COG_THREADSAFE uint32_t scene_instance_components(cog_component *components, uint32_t capacity);

// Sets the binding named name in material's group 1 to bind, which sets one of its four members, replacing one of that
// name: what scene_material_set_binding does once it has checked its arguments. name and bind's data are
// copied. From any thread, applied on the main thread at step 2 of the next frame, or at once inside the render
// callback, as material changes are; a material destroyed first keeps nothing. Nothing for 0 silently, and for a stale
// handle, failing call. On a material whose id still loads, it is held until the id's create puts the material, then
// applied after it, in order. The name is resolved in group 1 of the shader once the shader is ready, a name it does
// not declare there logged then, once.
COG_THREADSAFE void scene_material_bind(cog_material material, const char *name, cog_gfx_bind bind,
                                               const char *call);

// The material scene keeps for drawing sprites or texts with shader, made the first time it is asked for and kept for
// good: alpha blending, writing no depth, with no bindings nor instance component of its own, since render binds each
// batch's atlas in group 3: cog:shaders/sprite's for sprite entities with no material of their own, cog:shaders/text's
// for text entities (architecture.md, Scene, Sprites and Text). The update's.
cog_material scene_kept_material(cog_gfx_shader shader);

// Whether material is one of those scene_kept_material made, which a node's own material is not.
bool scene_material_kept(cog_material material);

// Whether an entity whose material is has, NULL for none, has it replaced by material, scene's: a material of its
// own stays.
static inline bool scene_material_is_replaced(const cog_material *has, cog_material material) {
    return !has || (has->id != material.id && (!has->id || scene_material_kept(*has)));
}

// Sets material's group 1 bindings into the pass begun, each at the @binding its shader declares its name at in group
// 1; one its shader does not declare there is left out, and a built-in shader's texture that failed is its default.
// Nothing until the material is ready, for 0 silently, and for a stale handle, failing call. The render callback's.
void scene_material_set_group_1(cog_material material, const char *call);

// Animations (api.md, scene; architecture.md, Scene, Time and animation): a resource holding its data and duration in
// CPU memory, READY at its create, from any thread.

// What an entity plays is its cog_animation_state: the time into a track is the scene time since spawned * speed -
// start, so a change of speed moves start and the time continues from where it was; current.speed is the entity's, kept
// while nothing plays, which the next animation played takes.

// cog:wgsl/scene's CogAnimation and CogAnimations, as WGSL lays them out.
typedef struct scene_gpu_animation {
    uint32_t data_offset; // in u32s
    float start, speed, duration;
    uint32_t looping;
} scene_gpu_animation;

typedef struct scene_gpu_animations {
    scene_gpu_animation current, previous;
    float fade_start, fade_length;
} scene_gpu_animations;

// An animation an update packed, by handle, and where its data starts, in u32s.
typedef struct scene_packed_animation {
    uint64_t id;
    uint32_t at;
} scene_packed_animation;

// The animation data of a scene's last update, which its frame's first draw uploads as group 0's animation_data: from
// offset 0, each animation's once, padded to whole u32s, and the animations packed, sorted by handle. The main
// thread's.
typedef struct scene_animation_data {
    unsigned char *bytes;
    uint32_t size, capacity;
    scene_packed_animation *packed;
    uint32_t count, packed_capacity;
} scene_animation_data;

// Packs into data, from offset 0, the data of every READY animation the entities of query's chunks play, each once,
// query's first term being cog_animation_state: the update's. One not READY, such as one whose id still loads, is
// left out; a stale one fails call.
void scene_animations_pack(scene_animation_data *data, cog_query query, const char *call);

void scene_animation_data_free(scene_animation_data *data);

// What record, an entity's cog_animation_state, gives cog:wgsl/scene's CogAnimations, its times on the scene's clock,
// at the offsets data's pack gave its animations. An animation data's pack left out, as one READY only since, reads as
// none until the next pack; a stale one fails call. The update's.
scene_gpu_animations scene_animations_of(const cog_animation_state *record,
                                         const scene_animation_data *data, const char *call);

// An entity's row of the mirror's entities, cog:wgsl/scene's CogEntity, as WGSL lays it out: the corners of its
// cog_clip's rectangle in its local space, lowest first, scene_unclipped's for none, what it plays, its layers,
// those of its cog_visibility, 1 without one, and its cog_tint, linear, in half floats, white without one.
typedef struct scene_gpu_entity {
    float clip[4];
    scene_gpu_animations animations;
    uint32_t layers;
    uint32_t padding;
    uint16_t tint[4];
} scene_gpu_entity;

// The clip of an entity without cog_clip, which no position lies outside.
#define scene_unclipped {-3.4e38f, -3.4e38f, 3.4e38f, 3.4e38f}

// The entity rows a scene derives (entity.c; architecture.md, Scene, Instancing and Clips): its queries, made with the
// scene and freed with it.
typedef struct scene_entities scene_entities;

scene_entities *scene_entities_make(cog_world world);
void scene_entities_free(scene_entities *entities);

// Takes cog_scene_entity from each entity no longer carrying cog_transform and cog_mesh, through buffer, applied at
// once.
void scene_entities_strip(scene_entities *entities, cog_command_buffer buffer);

// The update's step after its animations are packed into data: derives the rows of the chunks whose cog_scene_entity,
// cog_visibility, cog_clip or cog_tint were stamped since its last call, and of those playing animations,
// whose offsets in data a pack moves, writing and stamping a chunk's only where they differ, so a still entity's row
// is stamped once.
void scene_entities_update(scene_entities *entities, const scene_animation_data *data);

// scene_entities_update for scene's rows.
void scene_entities_derive(cog_scene scene, const scene_animation_data *data, const char *call);

// Whether an entity of row, its box in its own space box, as scene_get_own_box gives it, lies wholly outside its clip,
// or its clip is empty: not drawn.
bool scene_clipped_away(const scene_gpu_entity *row, cog_box box);

// The GPU mirror (mirror.c; architecture.md, Scene, Instancing): the per-entity data render reads, a storage buffer per
// column, in which each chunk of the world's that draws, an entity carrying cog_world_transform, cog_mesh and
// cog_scene_entity, has a range of slots, its row's slot being its range's start plus its row. Its columns, and what
// each slot holds, as cog:wgsl/scene reads it: a world transform's matrix, a mat4x4f; its cog_scene_entity, a
// CogEntity; and, as cog:wgsl/sprite reads it, its cog_sprite_data, a CogSprite, or else, as cog:wgsl/text reads it,
// its cog_text_data, a CogText, of the same size, copied only for the chunks that carry either. Beside them, a buffer
// per instance component a material names, @group(0) @binding(2) instances for the materials naming it: the entity's
// value of the component, else zeros.
typedef enum scene_column {
    SCENE_COLUMN_WORLD,          // @group(0) @binding(5) world_transforms
    SCENE_COLUMN_ENTITY,         // @group(0) @binding(6) entities
    SCENE_COLUMN_SPRITE_OR_TEXT, // @group(0) @binding(7) sprites, cog:wgsl/sprite's, or texts, cog:wgsl/text's
    SCENE_COLUMN_COUNT,
} scene_column;

// The terms of the mirror's query, which its chunks give columns in.
typedef enum scene_mirror_term {
    SCENE_MIRROR_WORLD,        // cog_world_transform
    SCENE_MIRROR_MESH,         // cog_mesh, optional: one without it has cog_local_bounds
    SCENE_MIRROR_ENTITY,       // cog_scene_entity
    SCENE_MIRROR_MATERIAL,     // cog_material, optional
    SCENE_MIRROR_BOUNDS,       // cog_bounds, optional
    SCENE_MIRROR_ANIMATION,    // cog_animation_state, optional
    SCENE_MIRROR_SPRITE,       // cog_sprite_data, optional
    SCENE_MIRROR_TEXT,         // cog_text_data, optional
    SCENE_MIRROR_DRAW_ORDER,   // cog_draw_order, optional
    SCENE_MIRROR_ATLAS,        // scene_atlas, optional
    SCENE_MIRROR_LOCAL_BOUNDS, // cog_local_bounds, optional
    SCENE_MIRROR_MESH_LODS,    // cog_mesh_lods, optional
    SCENE_MIRROR_MATERIAL_LODS, // cog_material_lods, optional
    SCENE_MIRROR_SMALLEST_SIZE, // cog_smallest_size, optional
} scene_mirror_term;

// What a sync uploaded to one column: the chunks copied, their entities and bytes, and the buffer updates that took.
typedef struct scene_upload {
    uint32_t chunks, entities, updates;
    uint64_t bytes;
} scene_upload;

typedef struct scene_mirror scene_mirror;

scene_mirror *scene_mirror_make(cog_world world);
void scene_mirror_free(scene_mirror *mirror);

// The frame's uploads, at its first draw, after the scene's update: gives each chunk that draws a range, and copies,
// column by column, the chunks new to their range, or stamped since their last copy, neighbours in one update. Every
// chunk is copied again after a device loss, and when the buffers grow. The render callback's.
void scene_mirror_sync(scene_mirror *mirror, const char *call);

// The chunks the last sync mirrored, each with its range's first slot in *starts; valid until the world's next drain
// or scene update.
const cog_chunk *scene_mirror_chunks(const scene_mirror *mirror, const uint32_t **starts, uint32_t *count);

// column's buffer, whole, for group 0.
cog_gfx_bind scene_mirror_binding(const scene_mirror *mirror, scene_column column);

// The buffer of instance component component, whole, for group 0's instances; for 0, or a component the last sync
// kept none of, the world transforms', which a material naming none never reads.
cog_gfx_bind scene_mirror_instance_binding(const scene_mirror *mirror, cog_component component);

// What the last sync uploaded, per column, all zero for none yet.
const scene_upload *scene_mirror_uploads(const scene_mirror *mirror);

// What the last sync uploaded to the column of instance component component, all zero for none.
scene_upload scene_mirror_instance_uploads(const scene_mirror *mirror, cog_component component);

// The inspection hook's uploads: what scene's last frame's first draw uploaded to its mirror, per column; NULL if scene
// cannot be used. For tests.
const scene_upload *scene_uploads(cog_scene scene);

// The inspection hook's uploads to the column of instance component component, as scene_uploads gives the others';
// all zero if scene cannot be used. For tests.
scene_upload scene_instance_uploads(cog_scene scene, cog_component component);

// Flipbooks (animation.c; api.md, scene; architecture.md, Scene, Flipbooks): an animation whose data, which
// cog:wgsl/sprite reads, is a scene_flipbook followed by its frames' table, and whose duration is its last frame's
// end.
typedef struct scene_flipbook {
    uint32_t mark; // scene_flipbook_mark: what cog:wgsl/sprite tells a flipbook's data from other formats by
    uint32_t count; // of frames
} scene_flipbook;

constexpr uint32_t scene_flipbook_mark = 0x70696c66; // "flip"

// A frame of a flipbook's table, as cog:wgsl/sprite reads it through cog_flipbook_at.
typedef struct scene_flipbook_frame {
    float end; // seconds into the flipbook at which its frame ends: the sum of its own duration and those before it
    uint32_t page;
    cog_rect uv;
    cog_vec2 pivot;
    uint16_t design_size[2]; // as cog_sprite_data's
} scene_flipbook_frame;

static_assert(sizeof(scene_flipbook_frame) == 36);

// The frame of the count in frames shown at time seconds in, as cog:wgsl/sprite finds it: the first whose end lies past
// time, else the last.
static inline uint32_t scene_flipbook_frame_at(const scene_flipbook_frame *frames, uint32_t count, float time) {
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

// The frames of the flipbook playing plays, and their count in *count: NULL and 0 where it plays none, or one not
// READY. A stale animation fails call. The main thread's.
const scene_flipbook_frame *scene_flipbook_of(const cog_animation_state *playing, uint32_t *count,
                                              const char *call);

// Has fn called with the address of object, a pointer to what a resource holds, on the main thread: at once inside the
// render callback, else at step 2 of the next frame, as gfx makes what is created there and elsewhere.
COG_THREADSAFE void scene_run_on_main(void (*fn)(void *data), void *object);

// Entities waiting for what they show to be ready, each listed once (scene.c): the sprites' and the texts'.
typedef struct scene_waiting {
    cog_entity *entities;
    uint32_t count, capacity;
    uint32_t *listed; // by entity index: the generation of the entity listed there, 0 for none
    uint32_t listed_capacity;
} scene_waiting;

// Lists entity, of a world of index_count entity indices, unless it is listed.
void scene_waiting_add(scene_waiting *waiting, uint32_t index_count, cog_entity entity);

// Unlists every entity listed, giving their count: they stay in waiting->entities, in order, each until an add takes
// its place, so a walk over them may list each again as it goes.
uint32_t scene_waiting_take(scene_waiting *waiting);

void scene_waiting_free(scene_waiting *waiting);

// What an update adds to an entity carrying cog_transform (transform.c), in this order: with a mesh, the second too,
// and with a mesh that is ready, or none and a cog_local_bounds, the third.
constexpr uint32_t SCENE_GAIN_COUNT = 3;
static inline void scene_list_gained_components(cog_component gained[SCENE_GAIN_COUNT]) {
    gained[0] = scene_components.world_transform;
    gained[1] = scene_components.entity;
    gained[2] = scene_components.bounds;
}

// What scene gives an entity to draw its sprite or its text, or as the first of its lists of levels, which are its mesh
// and its material alone (given.c), in the order of the values given.
typedef enum scene_given_part {
    SCENE_GIVEN_DATA, // its cog_sprite_data or cog_text_data
    SCENE_GIVEN_MESH,
    SCENE_GIVEN_MATERIAL,
    SCENE_GIVEN_ATLAS, // its scene_atlas
    SCENE_GIVEN_COUNT,
} scene_given_part;

// Which of them differ from what an entity has.
enum {
    SCENE_DATA_CHANGES = 1 << SCENE_GIVEN_DATA,
    SCENE_MESH_CHANGES = 1 << SCENE_GIVEN_MESH,
    SCENE_MATERIAL_CHANGES = 1 << SCENE_GIVEN_MATERIAL,
    SCENE_ATLAS_CHANGES = 1 << SCENE_GIVEN_ATLAS,
};

// Those, then what an entity with a mesh gains.
constexpr uint32_t SCENE_GIVING_COUNT = SCENE_GIVEN_COUNT + SCENE_GAIN_COUNT;

// All it gains, and the last of that alone, its cog_bounds, which it is given only where the mesh is ready.
constexpr uint32_t SCENE_BOUNDS_GAIN = 1u << (SCENE_GIVING_COUNT - 1);
constexpr uint32_t SCENE_GAINS = (1u << SCENE_GIVING_COUNT) - (1u << SCENE_GIVEN_COUNT);

// The giving of them, the sprites', the texts' and the lists' each its own: the entities gathered for the next command,
// those that lack the same components.
typedef struct scene_giving {
    cog_world world;
    cog_component components[SCENE_GIVING_COUNT];
    const cog_table *table; // the last entity's, NULL for none since the last finish
    uint32_t table_lacked;  // what the entities of table lack, a bit for each of components
    uint32_t lacked;        // what those gathered lack and are given
    cog_entity *entities;
    void *values[SCENE_GIVEN_COUNT]; // of the entities gathered, of what they lack
    uint32_t count, capacity;
    bool recorded; // since the last finish
} scene_giving;

// The giving of data_component, cog_sprite_data or cog_text_data, 0 where changes never names it, and the rest, to
// world's entities.
scene_giving scene_giving_make(cog_world world, cog_component data_component);
void scene_giving_free(scene_giving *giving);

// Gives entity, alive in world, those of values that changes names: what it has written in place, stamping that column
// of its chunk alone, and what it lacks added by a command, and with that, where it then has a mesh, all the update
// adds to one with a mesh, is_mesh_ready telling whether that is, so its row moves once. The command is in buffer by
// the next finish.
void scene_give(scene_giving *giving, cog_command_buffer buffer, const cog_world_head *world, cog_entity entity,
                const void *const values[SCENE_GIVEN_COUNT], uint32_t changes, bool is_mesh_ready);

// Records what is gathered into buffer, for the caller to apply: whether any was recorded since the last finish.
bool scene_giving_finish(scene_giving *giving, cog_command_buffer buffer);

// Sprites (sprite.c; api.md, scene; architecture.md, Scene, Sprites): the queries and the waiting entities a scene
// keeps to derive what its world's cog_sprite components need, made with the scene and freed with it.
typedef struct scene_sprites scene_sprites;

scene_sprites *scene_sprites_make(cog_world world);
void scene_sprites_free(scene_sprites *sprites);

// The update's sprites, after its tree is settled and before its derivation, through buffer, applied at once: each
// entity whose cog_sprite changed since the last update, or whose sprite was waiting to be placed, given the quad, its
// atlas's sprite material unless it has its own, and its cog_sprite_data once its sprite is placed, its mesh taken
// until then; and each entity that lost its cog_sprite stripped of what scene derived, a material of its own staying.
void scene_sprites_update(scene_sprites *sprites, cog_command_buffer buffer);

// Whether mesh is the quad scene gives every entity showing a sprite.
bool scene_sprite_is_quad(cog_mesh mesh);

// The sprites step of scene's update (scene.c), with scene's own buffer.
void scene_sprites_derive(cog_scene scene, const char *call);

// bounds scaled by size around pivot, (position - pivot) * size, as cog_sprite_position places a sprite's mesh.
static inline cog_box scene_sprite_place(cog_box bounds, cog_vec2 size, cog_vec2 pivot) {
    float left = (bounds.min.x - pivot.x) * size.x, right = (bounds.max.x - pivot.x) * size.x;
    float bottom = (bounds.min.y - pivot.y) * size.y, top = (bounds.max.y - pivot.y) * size.y;
    return (cog_box){{left < right ? left : right, bottom < top ? bottom : top, bounds.min.z},
                     {left < right ? right : left, bottom < top ? top : bottom, bounds.max.z}};
}

// bounds placed for sprite as scene_sprite_bounds places them, while playing plays an animation: around every frame's
// place where it is a flipbook.
cog_box scene_flipbook_bounds(const cog_sprite_data *sprite, const cog_animation_state *playing, cog_box bounds,
                              const char *call);

// bounds, a sprite entity's mesh's, placed as the sprite shaders place the mesh for sprite: scaled to its size around
// its pivot, or, while playing plays a flipbook, around every frame's, each at its own design size where sprite takes
// it, so the largest frame counts. playing may be NULL.
static inline cog_box scene_sprite_bounds(const cog_sprite_data *sprite, const cog_animation_state *playing,
                                          cog_box bounds, const char *call) {
    return playing ? scene_flipbook_bounds(sprite, playing, bounds, call)
                   : scene_sprite_place(bounds, sprite->size, sprite->pivot);
}

// An entity's box in its own space, which its bounds are under its world transform: local's, or else mesh_box, its
// mesh's bounds, placed for sprite and playing as scene_sprite_bounds places them; each but mesh_box NULL for none.
static inline cog_box scene_get_own_box(const cog_local_bounds *local, const cog_sprite_data *sprite,
                                        const cog_animation_state *playing, cog_box mesh_box, const char *call) {
    if (local) return local->box;
    return sprite ? scene_sprite_bounds(sprite, playing, mesh_box, call) : mesh_box;
}

// A flag of CogSprite, cog_sprite_data's bit 31: its size is its sprite's design size, given as {0, 0}, so each frame
// of a flipbook it plays keeps its own.
constexpr uint32_t scene_sprite_design_size = 1u << 31;

// Lists of levels of detail (lods.c; api.md, scene; architecture.md, Scene, Levels of detail): a cog_mesh_lods' object.
typedef struct scene_mesh_lods {
    uint32_t count;
    cog_mesh_lod items[COG_MESH_MAX_LODS]; // the full mesh first
    float triangle_pixels; // the game's as the list was made, for its levels given no size
    void (*let_go)(void *data); // queued by its destroy, of the list's address: frees it, with the meshes it owns
} scene_mesh_lods;

// lods' levels, all read at once, valid until the frame ends: NULL for 0 and one not READY, silently, and for a stale
// one, failing call.
COG_THREADSAFE const scene_mesh_lods *scene_find_mesh_lods(cog_mesh_lods lods, const char *call);

// A cog_material_lods' object, and the same for it.
typedef struct scene_material_lods {
    uint32_t count;                        // those given
    cog_material items[COG_MESH_MAX_LODS]; // each level's, 0 for the default, the last given for every one after it
} scene_material_lods;

COG_THREADSAFE const scene_material_lods *scene_find_material_lods(cog_material_lods lods, const char *call);

// The queries, the meshes and the materials given that a scene keeps to derive what its world's cog_mesh_lods and
// cog_material_lods components need, made with the scene and freed with it.
typedef struct scene_lods scene_lods;

scene_lods *scene_lods_make(cog_world world);
void scene_lods_free(scene_lods *lods);

// The update's lists, after its sprites and texts, whose mesh a list takes the place of, and before its derivation,
// through buffer, applied at once: each entity whose cog_mesh_lods or cog_mesh changed since the last update, or every
// one with a list where a list did, given its list's first mesh, and no mesh while the list is not READY. A mesh of the
// game's that is replaced is warned of, once an entity. One that lost its cog_mesh_lods keeps the mesh it has. The same
// for its cog_material_lods and its cog_material.
void scene_lods_update(scene_lods *lods, cog_command_buffer buffer);

// Whether component, the cog_mesh or the cog_material of entity of world, is the first of the list it has of them.
bool scene_lods_is_given(cog_world world, cog_entity entity, cog_component component);

// The lists step of scene's update (scene.c), with scene's own buffer.
void scene_lods_derive(cog_scene scene, const char *call);

// The levels of the entities of one look that share a list, as a frame's views choose among them, found once a
// frame, with the looks (render.c).
typedef struct scene_level {
    float pixels_squared; // of the size it is drawn under; not read of the first's
    float kept_squared;   // of the size under which it is drawn after one before it: a margin below where it switches
    float end_squared;    // of the size under which it is drawn alone: its own where it does not fade in,
                          // infinite for the first
    uint32_t look;        // what it is drawn with, by its place among the frame's looks: that of the level before it
                          // while it is not ready, scene_no_look for one that draws nothing
    uint32_t look_before; // that of the level it fades in from, which is drawn right above its size
    scene_fade_state fade; // its look's, READY for none
    bool is_whole;         // both are drawn whole while it fades, as the variant for it of either is not ready
} scene_level;

constexpr uint32_t scene_no_look = UINT32_MAX;

// The lists an entity has, each 0 for none.
typedef struct scene_entity_lods {
    cog_mesh_lods meshes;
    cog_material_lods materials;
} scene_entity_lods;

typedef struct scene_levels {
    scene_entity_lods lods;
    uint32_t next;          // the next of its look's, as its look's first_levels
    uint32_t count;
    uint32_t simplest;      // the last that has a mesh
    bool is_switching;      // one of them comes at once
    scene_level items[COG_MESH_MAX_LODS];
} scene_levels;

// Fills the rest of levels, once their sizes, looks and fades are found, by the fade and the switch_margin of settings.
// One comes at once where it or the one before it cannot fade.
void scene_find_level_fades(scene_levels *levels, const cog_detail_settings *settings);

// The settings of levels of detail by which the frame being drawn goes (detail_settings.c): those that stood as its
// first view asked, whatever is set meanwhile, and outside the render those set last. The main thread's.
cog_detail_settings scene_get_frame_detail_settings(void);

constexpr float scene_default_smallest_size = 1;

// The level each entity was drawn by in a camera's picture in one frame, kept for the next, in which one that switches
// at once keeps its own by a margin.
typedef struct scene_kept_levels {
    struct scene_kept_levels *next;
    cog_entity camera;
    uint64_t frame;
    float pixels;               // the most that a metre covered in a picture of the camera's
    uint32_t index_count;       // of levels
    uint32_t newest_generation; // of the entities that switch at once
    uint8_t levels[];           // by entity index: its level plus 1, 0 for one not in view, too small or never kept
} scene_kept_levels;

// What camera kept in frame, in first's list, NULL for nothing.
scene_kept_levels *scene_find_kept_levels(scene_kept_levels *first, cog_entity camera, uint64_t frame);

// Where a picture of camera's in frame, in which a metre covers pixels, keeps its levels, all 0, in *first's list: room
// for index_count entity indices, none of a generation after newest_generation. NULL where a larger picture of the
// camera's has kept its own, which stand whichever is drawn first.
uint8_t *scene_keep_levels(scene_kept_levels **first, cog_entity camera, uint64_t frame, float pixels,
                           uint32_t index_count, uint32_t newest_generation);

// Frees all in *first's list but those of frame, 0 for all.
void scene_free_kept_levels(scene_kept_levels **first, uint64_t frame);

// What kept has for entity, as its levels. An entity made since is of a later generation than all in it, so it is not
// taken for the destroyed one whose index it has.
static inline uint32_t scene_get_kept_level(const scene_kept_levels *kept, cog_entity entity) {
    return entity.index < kept->index_count && entity.generation <= kept->newest_generation
               ? kept->levels[entity.index]
               : 0;
}

// What divides the square of detail's pixels at the point of box nearest to the view, as cog_scene_detail_get_pixels has
// it: the distance there, squared, or 1 where the view is orthographic. Every view asks for every entity, so sizes are
// compared squared, with no root, and with this on the other side, with no division.
static inline float scene_get_distance_squared(const cog_scene_detail *detail, cog_box box) {
    const cog_vec3 away = cog_vec3_sub(scene_find_nearest_point(box, detail->position), detail->position);
    const float far = detail->is_orthographic ? 1 : cog_vec3_dot(away, away);
    return far > 1e-12f ? far : 1e-12f;
}

// The level that an entity is drawn by in a view: the last whose size it stands under, or else the first, those after
// the one it had, kept_level, as scene_get_kept_level has it, by their kept_squared. size_squared is that of its size in
// pixels. Nothing branches by what it finds.
static inline uint32_t scene_choose_level(const scene_levels *levels, float size_squared, uint32_t kept_level) {
    const uint32_t last_kept = kept_level - 1; // past every level for none
    uint32_t chosen = 0;
    for (uint32_t i = 1; i < levels->count; i++) {
        const scene_level *level = &levels->items[i];
        const float squared = i <= last_kept ? level->pixels_squared : level->kept_squared;
        chosen = size_squared < squared ? i : chosen;
    }
    return chosen;
}

// An instance's slot in the mirror, as a view's indices have it, leaves its top 8 bits for the share of a level that
// fades, 0 for any other, which cog:wgsl/fade reads and cog_slot takes off: the mirror's world transforms, 64 bytes
// each in a binding of at most 128 MiB, have no slot past 2 097 152. Of them the top one is set for the level that
// goes, and the others say how far the simpler one has come, 1 to 127 of 128, the same for both. Where both are drawn
// whole the one that goes has 0 there, so that it drops no pixel, and the other the largest, by which it drops 1 in 128
// at most. What fades alone, into nothing or out of it, is always the one that goes.
constexpr uint32_t scene_share_shift = 24, scene_slot_mask = (1u << scene_share_shift) - 1;
constexpr uint8_t scene_share_going = 1u << 7, scene_largest_share = scene_share_going - 1;

// The share of a fade: how far down an entity has come from the size where it begins to the one where it ends, all
// squared.
static inline uint8_t scene_get_share(float begin_squared, float end_squared, float size_squared) {
    const float begin = sqrtf(begin_squared), end = sqrtf(end_squared);
    const float come = (begin - sqrtf(size_squared)) / (begin - end);
    return (uint8_t)cog_clamp(1 + come * scene_largest_share, 1, scene_largest_share);
}

// Runs of slots in buffers of many owners' rows (runs.c): the free ones, sorted by start, none touching another, and
// the first slot never given.
typedef struct scene_run {
    uint32_t start, count;
} scene_run;

typedef struct scene_runs {
    scene_run *free;
    uint32_t free_count, free_capacity;
    uint32_t end;
} scene_runs;

// count slots, more than 0: the first free run that holds them, else past the last given.
uint32_t scene_runs_take(scene_runs *runs, uint32_t count);

// Gives count slots from start back, merged with the free runs they touch.
void scene_runs_give_back(scene_runs *runs, uint32_t start, uint32_t count);
void scene_runs_free(scene_runs *runs);

// The glyph quads of a scene's texts (glyphs.c), each text's a run of them, in one vertex buffer and one index buffer.
typedef struct scene_glyphs scene_glyphs;

// A corner of a glyph's quad: its position in the entity, its UV on its atlas's page, and the page, at the locations
// cog:shaders/text reads.
typedef struct scene_glyph_corner {
    float position[2];
    float uv[2];
    uint32_t page;
} scene_glyph_corner;

// A glyph's corners, counter-clockwise seen from +Z.
typedef struct scene_glyph_quad {
    scene_glyph_corner corners[4];
} scene_glyph_quad;

scene_glyphs *scene_glyphs_make(void);
void scene_glyphs_free(scene_glyphs *glyphs);

// The update's: room for count quads, more than 0, at run, {} for none yet, moved where it has too little: where to
// write them, until the next reserve.
scene_glyph_quad *scene_glyphs_reserve(scene_glyphs *glyphs, scene_run *run, uint32_t count);

// Gives run back, leaving it {}.
void scene_glyphs_give_back(scene_glyphs *glyphs, scene_run *run);

// The update's: the count quads from start were written, so the next sync takes them to the GPU.
void scene_glyphs_mark(scene_glyphs *glyphs, uint32_t start, uint32_t count);

// The frame's first draw's, which writes the quads marked to the GPU: true where its buffers were made anew, so every
// part of them is another.
bool scene_glyphs_sync(scene_glyphs *glyphs);

// After a device loss: its buffers let go, made again at the next sync of quads marked since.
void scene_glyphs_lose(scene_glyphs *glyphs);

// What draws the count quads from start, its buffers 0 before the first sync and after a device loss.
scene_mesh_part scene_glyphs_part(const scene_glyphs *glyphs, uint32_t start, uint32_t count);

// How many writes into glyph buffers scenes have made so far: for tests, which see the texts of a frame go up in one.
uint64_t scene_glyph_uploads(void);

// Texts (text.c; api.md, scene; architecture.md, Scene, Text): the queries, the glyph meshes and the waiting entities
// a scene keeps to derive what its world's cog_text components need, made with the scene and freed with it, its glyph
// meshes destroyed with it.
typedef struct scene_texts scene_texts;

scene_texts *scene_texts_make(cog_world world);
void scene_texts_free(scene_texts *texts);

// The update's texts, after its sprites and before its derivation, through buffer, applied at once: each entity whose
// cog_text changed since the last update, or whose text was waiting for its glyph mesh, given its text's glyph mesh,
// its font's text material unless it has its own, and its cog_text_data once the text is whole, its mesh taken until
// then; each entity that lost its cog_text stripped of what scene derived, a material of its own staying; and each
// glyph mesh brought up to its text's last whole layout, made again after a device loss once its glyphs are back.
void scene_texts_update(scene_texts *texts, cog_command_buffer buffer);

// The frame's first draw's: the glyphs the updates since the last wrote taken to the GPU, and the glyph meshes placed
// again where its buffers were made anew, or drawing nothing where a device loss took them.
void scene_texts_upload(scene_texts *texts);

// Whether mesh is the glyph mesh the last update gave entity for its text.
bool scene_texts_is_mesh_given(const scene_texts *texts, cog_entity entity, cog_mesh mesh);

// The texts step of scene's update (scene.c), with scene's own buffer, and scene_texts_upload for the frame's draws.
void scene_texts_derive(cog_scene scene, const char *call);
void scene_texts_sync(cog_scene scene, const char *call);

// How many glyph meshes scenes have built so far, each once its text's glyphs are all there: for tests, which see a
// mesh built once per whole layout of its text and on no other frame.
uint64_t scene_text_meshes_built(void);

// Debug shapes (debug.c; api.md, scene; architecture.md, Scene, Debug drawing): lines and texts, kept by one lock from
// any thread, each for its scene, and each scene's debug layers and what render made of its shapes for the frame.

// A scene's debug layers and the vertex buffers of its lines and its texts' glyphs, the main thread's, kept with the
// scene.
typedef struct scene_debug {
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
} scene_debug;

void scene_debug_free(scene_debug *debug);

// scene's debug state, NULL if scene cannot be used.
scene_debug *scene_get_debug(cog_scene scene, const char *call);

// Whether scene is live: false for 0, silently, and for a stale scene or one whose world is gone, failing call. From
// any thread, and from a background job's item.
COG_THREADSAFE bool scene_is_live(cog_scene scene, const char *call);

// As each update starts, before its callback: the debug clock advanced by step, the update's 1/rate seconds, and the
// shapes whose seconds have passed by it dropped, with those whose scene is gone. The update's.
void scene_debug_update(double step);

// scene's debug state if a view of layers, 0 meaning 1, draws any of its shapes: its layers share a bit with scene's
// debug layers and scene has shapes, their vertex buffers made again if they changed, the window's scale did or the
// device was lost. NULL otherwise, without a lock while there are no shapes. The render callback's.
const scene_debug *scene_debug_shown(cog_scene scene, uint32_t layers, const char *call);

// Draws the shapes scene_debug_shown gave d for through view_projection into the pass begun, whose view draws in
// area, in target pixels, with "cog:shaders/debug": lines and world text where they are hidden, faint, then where they
// are not, depth-tested where the pass has depth, and overlays over them. Nothing while the shader is not ready. The
// render callback's.
void scene_debug_draw(const scene_debug *d, cog_mat4 view_projection, cog_rect area);

// "cog:shaders/debug"'s variant made with TEXT, which draws the texts, made by the first call: for tests, which step
// until it is ready. The main thread's.
cog_gfx_shader scene_debug_text_shader(void);

// Lets go of it, lost with the device, so that it is made again as it is next asked for.
void scene_debug_text_shader_drop(void);

// How many times scene_debug_draw has drawn shapes so far, across every scene: for tests, which see a scene with
// none draw none.
uint64_t scene_debug_draws(void);

#endif // COG_SCENE_H
