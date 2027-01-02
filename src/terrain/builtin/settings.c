// The settings of terrain (architecture.md, Terrain, Patches and levels): their defaults, the ranges of what a game may
// set, what it has set, whole, from any thread, and what the frame being drawn goes by.

#include "platform/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <stddef.h>

static cog_terrain_settings settings = {.picture_start = 200, .picture_end = 300, .square_pixels = 6, .slide = .15f};
static cog_mutex lock; // of settings

// From least to most, as told ends a refusal.
typedef struct number_range {
    const char *name;
    size_t offset;
    float least, most;
    const char *told;
} number_range;

#define FIELD(field) #field, offsetof(cog_terrain_settings, field)

static const number_range number_ranges[] = {
    {FIELD(picture_start), 0, FLT_MAX, " of 0 or more"},
    {FIELD(picture_end), FLT_MIN, FLT_MAX, " above picture_start"}, // which is checked apart
    {FIELD(square_pixels), FLT_MIN, FLT_MAX, " above 0"},
    {FIELD(slide), FLT_MIN, .5f, " above 0 and up to 0.5"},
};

static const char call[] = "terrain_api->set_settings";

// Whether each field of given is in its range: otherwise false, with the last error.
static bool is_in_range(const cog_terrain_settings *given) {
    for (size_t i = 0; i < sizeof number_ranges / sizeof *number_ranges; i++) {
        const number_range *range = &number_ranges[i];
        const float value = *(const float *)((const char *)given + range->offset);
        if (value >= range->least && value <= range->most) continue;
        core_api->fail_at_call(call, "settings->%s is %g, not a finite number%s", range->name, (double)value,
                               range->told);
        return false;
    }
    if (given->picture_end > given->picture_start) return true;
    core_api->fail_at_call(call, "settings->picture_end is %g, not above picture_start, %g", (double)given->picture_end,
                           (double)given->picture_start);
    return false;
}

void terrain_set_settings(const cog_terrain_settings *given) {
    if (!given) {
        core_api->fail_at_call(call, "settings is NULL");
        return;
    }
    // Once, so that what is checked is what is kept.
    const cog_terrain_settings checked = *given;
    if (!is_in_range(&checked)) return;
    core_api->mutex_lock(&lock);
    settings = checked;
    core_api->mutex_unlock(&lock);
}

cog_terrain_settings terrain_get_settings(void) {
    core_api->mutex_lock(&lock);
    const cog_terrain_settings read = settings;
    core_api->mutex_unlock(&lock);
    return read;
}

cog_terrain_settings terrain_get_drawn_settings(void) {
    static cog_terrain_settings drawn;
    static uint64_t drawn_frame; // that they were read in, 0 for none
    const uint64_t frame = platform_api->loop_frames();
    if (drawn_frame != frame) {
        drawn_frame = frame;
        drawn = terrain_get_settings();
    }
    return drawn;
}
