// The size under which each level of a list is drawn (architecture.md, Scene, Levels of detail), which render.c asks for
// once a frame, and the smallest size, under which an entity is not drawn at all. The choice by both, which its culling
// makes for each entity and view, is by scene.h's inline functions.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before) {
    if (given > 0) return given;
    // A thing covers about a third of the square of its size, and half its triangles face away: at this size each of
    // them covers about 8 pixels.
    return fminf(3.5f * sqrtf((float)triangles_before), pixels_before / 2);
}

// The game's, read and written atomically, from any thread.
static float smallest_size = 1;

void scene_set_smallest_size(float pixels) {
    if (!isfinite(pixels) || pixels < 0) {
        core_api->fail_at_call("scene_api->set_smallest_size", "pixels is %g, not a finite number of 0 or more",
                               (double)pixels);
        return;
    }
    __atomic_store(&smallest_size, &pixels, __ATOMIC_RELAXED);
}

float scene_get_smallest_size(void) {
    float pixels;
    __atomic_load(&smallest_size, &pixels, __ATOMIC_RELAXED);
    return pixels;
}
