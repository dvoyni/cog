// The size under which each level of a list is drawn and how far below it it has come (architecture.md, Scene, Levels of
// detail), which render.c asks for once a frame, and what each camera chose in the last frame. The choice by them, which
// its culling makes for each entity and view, is by scene.h's inline functions.
//
// Two frames' choices are held while a frame is drawn: each of its views reads the last one's, a light's that of the
// camera it serves, and the camera's own alone write this one's, so whichever is drawn first, all choose by the same.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

void scene_find_level_fades(scene_levels *levels, const cog_detail_settings *settings) {
    const float held = 1 - settings->switch_margin;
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
        level->kept_squared = level->pixels_squared * (is_switching ? held * held : 1);
        // One stood in for by the level before is drawn alone from the start.
        const float kept = is_switching || level->look == level->look_before ? 1 : 1 - settings->fade;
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
