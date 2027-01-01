// The size under which each level of a list is drawn (architecture.md, Scene, Levels of detail), which render.c asks for
// once a frame. The choice by it, which its culling makes for each entity and view, is scene.h's, inline.

#include "scene/builtin/scene.h"
#include "cog.h"

#include <math.h>

float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before) {
    if (given > 0) return given;
    // A thing covers about a third of the square of its size, and half its triangles face away: at this size each of
    // them covers about 8 pixels.
    return fminf(3.5f * sqrtf((float)triangles_before), pixels_before / 2);
}
