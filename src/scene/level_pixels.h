// The size under which a level of detail that is given none takes over (architecture.md, Scene, Levels of detail),
// which scene's builtin works out for a list's levels and the loader of models for those of a whole object. Inline and
// outside every implementation, so neither brings the other.

#ifndef COG_SCENE_LEVEL_PIXELS_H
#define COG_SCENE_LEVEL_PIXELS_H

#include <math.h>
#include <stdint.h>

// In pixels, of a level after one that has triangles_before and takes over under pixels_before.
static inline float scene_work_out_level_pixels(float pixels_before, uint32_t triangles_before) {
    // A thing covers about a third of the square of its size, and half its triangles face away: at this size each of
    // them covers about 8 pixels.
    return fminf(3.5f * sqrtf((float)triangles_before), pixels_before / 2);
}

#endif // COG_SCENE_LEVEL_PIXELS_H
