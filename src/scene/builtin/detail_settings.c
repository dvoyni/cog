// The settings of levels of detail (architecture.md, Scene, Levels of detail): their defaults, the ranges of what a game
// may set, what it has set, whole, from any thread, and what the frame being drawn goes by.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <stddef.h>

static cog_detail_settings settings = {
    .detail = 1,
    .smallest_size = scene_default_smallest_size,
    .fade = .2f,
    .switch_margin = .1f,
    .triangle_pixels = 8,
};
static cog_mutex lock; // of settings

// From least to most, as told ends a refusal.
typedef struct number_range {
    const char *name;
    size_t offset;
    float least, most;
    const char *told;
} number_range;

#define FIELD(field) #field, offsetof(cog_detail_settings, field)
#define ABOVE_0 FLT_TRUE_MIN, FLT_MAX, "above 0"
#define FROM_0 0, FLT_MAX, "of 0 or more"
#define FROM_0_BELOW_1 0, 1 - FLT_EPSILON / 2, "of 0 or more and below 1"

static const number_range ranges[] = {
    {FIELD(detail), ABOVE_0},
    {FIELD(smallest_size), FROM_0},
    {FIELD(fade), FROM_0_BELOW_1},
    {FIELD(switch_margin), FROM_0_BELOW_1},
    {FIELD(triangle_pixels), ABOVE_0},
};

void scene_set_detail_settings(const cog_detail_settings *given) {
    static const char call[] = "scene_api->set_detail_settings";
    if (!given) {
        core_api->fail_at_call(call, "settings is NULL");
        return;
    }
    // Once, so that what is checked is what is kept.
    const cog_detail_settings checked = *given;
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; i++) {
        const number_range *range = &ranges[i];
        const float value = *(const float *)((const char *)&checked + range->offset);
        if (value >= range->least && value <= range->most) continue;
        core_api->fail_at_call(call, "settings->%s is %g, not a finite number %s", range->name, (double)value,
                               range->told);
        return;
    }
    core_api->mutex_lock(&lock);
    settings = checked;
    core_api->mutex_unlock(&lock);
}

cog_detail_settings scene_get_detail_settings(void) {
    core_api->mutex_lock(&lock);
    const cog_detail_settings read = settings;
    core_api->mutex_unlock(&lock);
    return read;
}

cog_detail_settings scene_get_frame_detail_settings(void) {
    static cog_detail_settings drawn; // the main thread's, of drawn_frame
    static uint64_t drawn_frame;
    if (!gfx_api->rendering()) return scene_get_detail_settings();
    const uint64_t frame = platform_api->loop_frames();
    if (drawn_frame != frame) {
        drawn_frame = frame;
        drawn = scene_get_detail_settings();
    }
    return drawn;
}
