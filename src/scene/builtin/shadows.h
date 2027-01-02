// What the files of scene's shadows offer each other (architecture.md, Scene, Shadows), which shadows.c alone leads to:
// their settings, what the shaders read, where a map lies, the textures of maps, and the spot lights'.

#ifndef COG_SCENE_SHADOWS_H
#define COG_SCENE_SHADOWS_H

#include "scene/builtin/scene.h"
#include "cog.h"

#include <stdint.h>
#include <string.h>

// What a game has set of them, or the defaults (shadow_settings.c), from any thread.
COG_THREADSAFE void scene_store_shadow_settings(const cog_shadow_settings *settings);
COG_THREADSAFE cog_shadow_settings scene_load_shadow_settings(void);

// given, a camera's own, each number out of the range that the setter takes as the nearest in it, and one that is none
// as the least.
cog_camera_shadows scene_clamp_camera_shadows(cog_camera_shadows given);

// The maps the shaders' buffer has room for, suns' and then spot lights', and the lights it tells of.
constexpr uint32_t shadow_map_count = 80, first_spot_map = 16, told_light_count = 256;

// cog:wgsl/shadows's CogShadowMap and CogShadows, as WGSL lays them out.
typedef struct gpu_shadow_map {
    cog_mat4 from_world;
    float texel, padding[3];
} gpu_shadow_map;

typedef struct gpu_shadows {
    gpu_shadow_map maps[shadow_map_count];
    uint32_t lights[told_light_count];
    float cascade_ends[4];
    uint32_t cascade_count;
    float cascade_blend, distance_fade, normal_bias;
    float sun_edge[2], spot_edge[2];
} gpu_shadows;

static_assert(sizeof(gpu_shadows) == 80 * 80 + 64 * 16 + 48, "cog:wgsl/shadows's CogShadows");

// Where a map lies (shadow_fit.c): arithmetic alone.

// What the shaders find a place in a map by, drawn by view and projection.
gpu_shadow_map scene_make_gpu_shadow_map(const cog_mat4 *view, const cog_mat4 *projection, float texel);

// How many texels past what a map is for are read: a point of the picture is moved along its normal by normal_bias, and
// read by edge's samples round it.
float scene_find_map_border(cog_shadow_edge edge, float normal_bias);

// The part of a view between two distances along it.
typedef struct scene_view_slice {
    bool is_orthographic;         // it is as wide everywhere, by side and up, as a perspective one is a metre along it
    cog_vec3 position, direction; // the camera's, and the way it looks, of length 1
    cog_vec3 side, up;            // there, from its middle to its right edge and to its upper one
    float from, to;               // metres along it
    float spread;                 // half its width and half its height there, each squared, added
} scene_view_slice;

// The measure by which picture, a pass of its camera's into targets of size, chooses levels: its own where it gives one.
static inline cog_scene_detail scene_get_picture_detail(cog_scene scene, const cog_scene_pass *picture, cog_size size) {
    if (!picture->detail.pixels) return scene_camera_get_detail(scene, picture->camera, size);
    cog_scene_detail detail = picture->detail;
    if (!detail.camera.index) detail.camera = picture->camera;
    return detail;
}

// Gives map, a light's pass, bindings 0 to 3 of picture, the pipeline's own, since gfx refuses a draw whose shader declares
// one that is not set, whatever entry point it draws by.
static inline void scene_give_own_bindings(cog_scene_pass *map, const cog_scene_pass *picture) {
    map->binding_count = picture->binding_count < 4 ? picture->binding_count : 4;
    memcpy(map->bindings, picture->bindings, map->binding_count * sizeof *map->bindings);
}

// Whether shadows gives its cascades' ends, and not a share to find them by.
bool scene_has_cascade_ends(const cog_camera_shadows *shadows);

// Cuts seen into the cascades of shadows, the nearest first, the last ending where seen does, and counts them: a
// cascade of which seen has nothing is passed over, so they may be fewer than are asked for, and none for a seen of no
// length. Each begins where the one before it begins to go over into it.
uint32_t scene_cut_cascades(const scene_view_slice *seen, const cog_camera_shadows *shadows,
                            scene_view_slice cascades[4]);

// What a directional light sees of it, by the light's axes, its middle at the slice's sphere's.
typedef struct scene_sun_view {
    cog_mat4 view;
    cog_mat4 projection; // as deep as the map is wide from the middle on, its near plane in the middle, to be put where
                         // what casts begins
    float texel;         // metres
} scene_sun_view;

// The view of a light shining along direction, of length 1, into a map of size texels a side that holds a sphere round
// slice and border texels more on every side. Of one slice, wherever its camera stands and looks, the maps are of one
// size and apart by whole texels, so that an edge in them stands still. An orthographic one's size takes coarse steps,
// so its maps are so too while from and to change by less.
scene_sun_view scene_fit_sun_view(const scene_view_slice *slice, cog_vec3 direction, uint32_t size, float border);

// The planes of slice, each of its sides put margin metres out, swept toward a light that shines along direction, of
// length 1: of all from which something can darken a part of it. By distance metres, or 0 for however far.
scene_frustum scene_sweep_slice(const scene_view_slice *slice, cog_vec3 direction, float distance, float margin);

// What a spot light sees.
typedef struct scene_spot_view {
    cog_mat4 view, projection;
    float texel; // metres, at 1 m along its axis
} scene_spot_view;

// The view of light, a spot one, into a map of size texels a side that holds its cone, up to a half-angle of widest
// radians, and border texels more on every side, from near of its range to its end.
scene_spot_view scene_fit_spot_view(const scene_light *light, float near, float widest, uint32_t size, float border);

// The least sphere that holds all that light, a spot one, lights.
typedef struct scene_cone_sphere {
    cog_vec3 middle;
    float radius;
} scene_cone_sphere;

scene_cone_sphere scene_fit_cone_sphere(const scene_light *light);

// The textures of maps (shadow_maps.c), the main thread's.

typedef enum scene_map_kind { SCENE_SUN_MAPS, SCENE_SPOT_MAPS } scene_map_kind;

// The maps of kind, at least layers of them, 1 or more, of which taken are used in the frame so far, of the size and
// the depth that settings gives, made by the first call, and again for others, for more layers, after a device loss and
// once let go of: another id then, and nothing is in them. The render callback's.
cog_gfx_texture scene_get_maps(scene_map_kind kind, const cog_shadow_settings *settings, uint32_t layers,
                               uint32_t taken);

// Shadows' between_updates: lets go of the maps of each kind that have had layers to spare for the settings'
// unused_time, all of them or some. Where some are still asked for they are so made again, as many as are.
void scene_release_unused_maps(void *payload, uint64_t updates);

// Lets go of all, at scene's shutdown.
void scene_release_maps(void);

// As a frame first draws shadows, by settings as the game has set them: has depth_bits, slope_bias and constant_bias be
// those that maps are drawn by in it, which stay the old ones until the pipelines of new ones are ready.
void scene_hold_map_traits(cog_shadow_settings *settings);

// The pass of a light's map into layer of maps, what casts seen by view and projection, in layers, at detail, but for the
// bindings that are the pipeline's own.
cog_scene_pass scene_make_map_pass(cog_gfx_texture maps, uint32_t layer, const cog_mat4 *view,
                                   const cog_mat4 *projection, uint32_t layers, const cog_scene_detail *detail,
                                   const cog_shadow_settings *settings);

// Lays out the map at place, whose pass has its target, by scene_lay_out_casters, unless it holds what it is to show
// already, and gives the content number of that, 0 where none was made.
scene_map_content scene_lay_out_map(cog_scene scene, cog_scene_pass *pass, const scene_frustum *swept,
                                    const cog_shadow_settings *settings, uint32_t place, uint64_t *number);

// Draws pass, that of the map at place, which scene_lay_out_map laid out and gave number for, and asks for the
// pipelines that it is to have where those three were set to others.
void scene_draw_map(cog_scene scene, const cog_scene_pass *pass, uint32_t place, uint64_t number);

// What each map holds (shadow_kept.c), by its place, the main thread's.

// Whether the map at place, in pass's target, was last drawn by the view that pass has before it is laid out, so that
// it may be kept: the content number of what it holds is then in *number, 0 where none was made.
bool scene_find_held_number(uint32_t place, const cog_scene_pass *pass, uint64_t *number);

// Takes the map at place as drawn by pass, its content number number, 0 for none, and counts it.
void scene_hold_map(uint32_t place, const cog_scene_pass *pass, uint64_t number);

// Counts one that a picture reads and that is not drawn.
void scene_count_kept_map(void);

// The spot lights' maps (shadow_spots.c), the main thread's.

// Draws the maps of the spot lights that camera, whose picture, of size, pass draws, sees and sees anything in, of
// those picked as the frame first called this, but for those it has drawn for another camera, and puts into values, its
// lights empty as yet but for suns', which light has which and how strong its shadow is, and the edge they are read by:
// their texture, 0 where none casts a shadow. In the render, outside any pass.
cog_gfx_texture scene_draw_spot_maps(cog_scene scene, cog_entity camera, cog_size size,
                                     const cog_scene_pass *pass, const cog_shadow_settings *settings,
                                     gpu_shadows *values);

// Has the lights that cast take their layers anew, the first ones, since their maps are gone: those of lights that no
// longer cast may lie between.
void scene_forget_spot_layers(void);

// Forgets the cameras and the lights of scene, which is destroyed.
void scene_forget_spot_picks(cog_scene scene);

// Frees what the picking keeps, at scene's shutdown.
void scene_free_spot_picks(void);

#endif // COG_SCENE_SHADOWS_H
