// The size under which each level of a list is drawn and how far below it it has come (architecture.md, Scene, Levels of
// detail), which render.c asks for once a frame, the smallest size, under which an entity is not drawn at all, and what
// each camera chose in the last frame. The choice by all of them, which its culling makes for each entity and view, is
// by scene.h's inline functions.
//
// Two frames' choices are held while a frame is drawn: each of its views reads the last one's, a light's that of the
// camera it serves, and the camera's own alone write this one's, so whichever is drawn first, all choose by the same.

#include "scene/builtin/scene.h"
#include "scene/level_pixels.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

float scene_find_level_pixels(float given, float pixels_before, uint32_t triangles_before) {
    return given > 0 ? given : scene_work_out_level_pixels(pixels_before, triangles_before);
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

// The game's, read and written atomically, from any thread.
static float detail_fade = 0.2f;

void scene_set_detail_fade(float part) {
    if (!isfinite(part) || part < 0 || part >= 1) {
        core_api->fail_at_call("scene_api->set_detail_fade", "part is %g, not a number from 0 to below 1", (double)part);
        return;
    }
    __atomic_store(&detail_fade, &part, __ATOMIC_RELAXED);
}

float scene_get_detail_fade(void) {
    float part;
    __atomic_load(&detail_fade, &part, __ATOMIC_RELAXED);
    return part;
}

void scene_find_level_fades(scene_levels *levels, float part) {
    levels->items[0].end_squared = INFINITY;
    float next_squared = 0; // the largest size of the levels after this one, where the next begins
    for (uint32_t i = levels->count; i-- > 1;) {
        scene_level *level = &levels->items[i];
        // One that takes over at no larger a size than this is never drawn above it.
        uint32_t before = i - 1;
        while (before && levels->items[before].pixels_squared <= level->pixels_squared) before--;
        level->look_before = levels->items[before].look;
        const scene_fade_state fade = level->fade, fade_before = levels->items[before].fade;
        const bool is_switching = fade == SCENE_FADE_NONE || fade_before == SCENE_FADE_NONE;
        level->is_whole = fade == SCENE_FADE_AWAITED || fade_before == SCENE_FADE_AWAITED;
        levels->is_switching |= is_switching;
        level->kept_squared = level->pixels_squared * (is_switching ? scene_margin_squared : 1);
        // One stood in for by the level before, or with no mesh beside it, is drawn alone from the start.
        const bool is_alone = is_switching || level->look == level->look_before || level->look == scene_no_look ||
                              level->look_before == scene_no_look;
        const float kept = is_alone ? 1 : 1 - part;
        level->end_squared = fmaxf(level->pixels_squared * kept * kept, next_squared);
        next_squared = fmaxf(next_squared, level->pixels_squared);
    }
}

scene_kept_levels *scene_find_kept_levels(scene_kept_levels *first, cog_entity camera, uint64_t frame) {
    while (first && !(first->frame == frame && cog_entity_equal(first->camera, camera))) first = first->next;
    return first;
}

uint8_t *scene_keep_levels(scene_kept_levels **first, cog_entity camera, uint64_t frame, float pixels,
                           uint32_t index_count, uint32_t newest_generation) {
    scene_kept_levels *kept = scene_find_kept_levels(*first, camera, frame);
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
