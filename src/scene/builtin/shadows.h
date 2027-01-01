// What the files of scene's shadows offer each other (architecture.md, Scene, Shadows), which shadows.c alone leads to:
// their settings, where a map lies, and the textures of maps.

#ifndef COG_SCENE_SHADOWS_H
#define COG_SCENE_SHADOWS_H

#include "scene/builtin/scene.h"
#include "cog.h"

#include <stdint.h>

// What a game has set of them, or the defaults (shadow_settings.c), from any thread.
COG_THREADSAFE void scene_store_shadow_settings(const cog_shadow_settings *settings);
COG_THREADSAFE cog_shadow_settings scene_load_shadow_settings(void);

// Where a map lies (shadow_fit.c): arithmetic alone.

// The part of a perspective view between two distances along it.
typedef struct scene_view_slice {
    cog_vec3 position, direction; // the camera's, and the way it looks, of length 1
    cog_vec3 side, up;            // a metre along it, from its middle to its right edge and to its upper one
    float from, to;               // metres along it
    float spread;                 // the tangents of half its width and of half its height, each squared, added
} scene_view_slice;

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
    float toward;        // metres from its middle toward the light to the nearest of the slice to it
} scene_sun_view;

// The view of a light shining along direction, of length 1, into a map of size texels a side that holds a sphere round
// slice and border texels more on every side. Of one slice, wherever its camera stands and looks, the maps are of one
// size and apart by whole texels, so that an edge in them stands still.
scene_sun_view scene_fit_sun_view(const scene_view_slice *slice, cog_vec3 direction, uint32_t size, float border);

// The textures of maps (shadow_maps.c), the main thread's.

// The sun's maps, count layers of size texels a side and depth_bits, 16 or 32, each, made by the first call, and again
// for others and after a device loss. The render callback's.
cog_gfx_texture scene_get_sun_maps(uint32_t count, uint32_t size, uint32_t depth_bits);

// Lets go of them, until they are next asked for.
void scene_release_sun_maps(void);

#endif // COG_SCENE_SHADOWS_H
