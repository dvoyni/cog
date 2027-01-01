// The size under which each level of a list is drawn (architecture.md, Scene, Levels of detail), which render.c asks for
// once a frame. The choice by it, which its culling makes for each entity and view, is scene.h's, inline.

#include "scene/builtin/scene.h"
#include "scene/level_pixels.h"
#include "cog.h"

float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before) {
    return given > 0 ? given : scene_work_out_level_pixels(pixels_before, triangles_before);
}
