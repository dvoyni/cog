// The size under which a level of detail takes over (architecture.md, Scene, Levels of detail), which scene's builtin
// finds for a list's levels and the loader of models for those of a whole object. Inline and outside every
// implementation, so neither brings the other.

#ifndef COG_SCENE_LEVEL_PIXELS_H
#define COG_SCENE_LEVEL_PIXELS_H

#include <math.h>
#include <stdint.h>

// The size, in pixels, under which a level given the size given, 0 for none, is drawn: pixels_before is that of the
// level before it, INFINITY for the full mesh, and triangles_before how many that one's mesh has, or the last's before
// that has one, each of which covers about triangle_pixels, a cog_detail_settings', where a level given none takes over.
static inline float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before,
                                            float triangle_pixels) {
    if (given > 0) return given;
    // A thing covers about a third of the square of its size, and half its triangles face away. By two roots, since the
    // product may be past what a float holds.
    return fminf(sqrtf(1.5f * (float)triangles_before) * sqrtf(triangle_pixels), pixels_before / 2);
}

#endif // COG_SCENE_LEVEL_PIXELS_H
