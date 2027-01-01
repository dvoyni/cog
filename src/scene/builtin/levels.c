// The size under which each level of a list is drawn (architecture.md, Scene, Levels of detail), which render.c asks for
// once a frame, the smallest size, under which an entity is not drawn at all, and what each camera chose in the last
// frame. The choice by all three, which its culling makes for each entity and view, is by scene.h's inline functions.
//
// Two frames' choices are held while a frame is drawn: each of its views reads the last one's, and the camera's own
// writes this one's, so whichever is drawn first, all choose by the same.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before) {
    if (given > 0) return given;
    // A thing covers about a third of the square of its size, and half its triangles face away: at this size each of
    // them covers about 8 pixels.
    return fminf(3.5f * sqrtf((float)triangles_before), pixels_before / 2);
}

// The game's, read and written atomically, from any thread.
static float smallest_size = scene_default_smallest_size;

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

uint8_t *scene_keep_levels(scene_kept_levels **first, cog_entity camera, uint64_t frame, float pixels,
                           uint32_t index_count, uint32_t newest_generation, const scene_kept_levels **last) {
    scene_kept_levels *kept = nullptr;
    for (scene_kept_levels *at = *first; at; at = at->next) {
        if (!cog_entity_equal(at->camera, camera)) continue;
        if (at->frame == frame) kept = at;
        else *last = at;
    }
    if (!kept) {
        kept = core_api->alloc_zero(sizeof *kept + index_count);
        *kept = (scene_kept_levels){*first, camera, frame, pixels, index_count, newest_generation};
        *first = kept;
        return kept->levels;
    }
    if (pixels <= kept->pixels) return nullptr;
    kept->pixels = pixels;
    return memset(kept->levels, 0, index_count);
}

void scene_free_kept_levels(scene_kept_levels **first, uint64_t frame) {
    while (*first) {
        scene_kept_levels *kept = *first;
        if (kept->frame == frame) {
            first = &kept->next;
        } else {
            *first = kept->next;
            core_api->free(kept);
        }
    }
}
