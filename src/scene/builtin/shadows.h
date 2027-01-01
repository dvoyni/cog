// What the files of scene's shadows offer each other (architecture.md, Scene, Shadows), which shadows.c alone leads to:
// their settings, where a map lies, and the textures of maps.

#ifndef COG_SCENE_SHADOWS_H
#define COG_SCENE_SHADOWS_H

#include "scene/builtin/scene.h"
#include "cog.h"

#include <stdint.h>

// How a shadow's edge is read: samples by samples of the map round the point, spacing apart, each blending 4 texels.
typedef struct scene_shadow_edge {
    uint32_t samples; // a side
    float spacing;    // texels between two
} scene_shadow_edge;

// A camera's part of the settings.
typedef struct scene_camera_shadows {
    float distance;      // metres from the camera to where the sun's shadows end, cut by its far plane
    float distance_fade; // the last share of it over which they end, 0 to 1
} scene_camera_shadows;

// The whole game's shadows.
typedef struct scene_shadow_settings {
    scene_camera_shadows camera;
    scene_shadow_edge sun_edge;
    uint32_t sun_size; // texels a side of the sun's map
    float normal_bias; // how far along its normal a point is moved before it is looked up, in texels, times how far the
                       // edge's samples reach, the less the more it faces the light
    float slope_bias;  // cog_scene_pass's depth_bias_slope and depth_bias of a map's pass
    float constant_bias;
} scene_shadow_settings;

// What they are (shadow_settings.c).
const scene_shadow_settings *scene_get_shadow_settings(void);

// Where a map lies (shadow_fit.c): arithmetic alone.

// The part of a perspective view between two distances along it.
typedef struct scene_view_slice {
    cog_vec3 position, direction; // the camera's, and the way it looks, of length 1
    float from, to;               // metres along it
    float spread;                 // the tangents of half its width and of half its height, each squared, added
} scene_view_slice;

// What a directional light sees of it, by the light's axes, its middle at the slice's sphere's.
typedef struct scene_sun_view {
    cog_mat4 view;
    cog_mat4 projection; // as deep as the map is wide from the middle on, its near plane in the middle, to be put where
                         // what casts begins
    float texel;         // metres
} scene_sun_view;

// The view of a light shining along direction, of length 1, into a map of size texels a side that holds a sphere round
// slice and border texels more on every side. Of one slice, wherever its camera stands and looks, the maps are of one
// size and apart by whole texels, so that an edge in them stands still.
scene_sun_view scene_fit_sun_view(const scene_view_slice *slice, cog_vec3 direction, uint32_t size, float border);

// The textures of maps (shadow_maps.c), the main thread's.

// The sun's maps, of size texels a side, made by the first call, and again for another size and after a device loss. The
// render callback's.
cog_gfx_texture scene_get_sun_maps(uint32_t size);

// Lets go of them, until they are next asked for.
void scene_release_sun_maps(void);

#endif // COG_SCENE_SHADOWS_H
