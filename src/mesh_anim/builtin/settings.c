// The settings of skeletal animation and morph targets (architecture.md, Plugins, Settings a game changes, and Skeletal
// animation, Boxes): their defaults, the ranges of what a game may set, and what it has set, whole, from any thread.

#include "mesh_anim/builtin/mesh_anim.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <stddef.h>

static cog_mesh_anim_settings settings = {.box_margin = .15f, .box_poses = 15, .smallest_morph = 1};
static cog_mutex lock; // of settings

// From least to most, as told ends a refusal.
typedef struct number_range {
    const char *name;
    size_t offset;
    float least, most;
    const char *told;
} number_range;

#define FIELD(field) #field, offsetof(cog_mesh_anim_settings, field)

static const number_range ranges[] = {
    {FIELD(box_margin), 0, FLT_MAX, "of 0 or more"},
    {FIELD(box_poses), FLT_MIN, 1000, "above 0 and up to 1000"},
    {FIELD(smallest_morph), 0, FLT_MAX, "of 0 or more"},
};

static const char call[] = "mesh_anim_api->set_settings";

// Whether each field of given is in its range: otherwise false, with the last error.
static bool is_in_range(const cog_mesh_anim_settings *given) {
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; i++) {
        const number_range *range = &ranges[i];
        const float value = *(const float *)((const char *)given + range->offset);
        if (value >= range->least && value <= range->most) continue;
        core_api->fail_at_call(call, "settings->%s is %g, not a finite number %s", range->name, (double)value,
                               range->told);
        return false;
    }
    return true;
}

void mesh_anim_set_settings(const cog_mesh_anim_settings *given) {
    if (!given) {
        core_api->fail_at_call(call, "settings is NULL");
        return;
    }
    // Once, so that what is checked is what is kept.
    const cog_mesh_anim_settings checked = *given;
    if (!is_in_range(&checked)) return;
    core_api->mutex_lock(&lock);
    const bool is_margin_changed = checked.box_margin != settings.box_margin;
    settings = checked;
    core_api->mutex_unlock(&lock);
    if (is_margin_changed) mesh_anim_tell_boxes_outdated();
}

cog_mesh_anim_settings mesh_anim_get_settings(void) {
    core_api->mutex_lock(&lock);
    const cog_mesh_anim_settings read = settings;
    core_api->mutex_unlock(&lock);
    return read;
}

float mesh_anim_get_smallest_morph(void) {
    static uint64_t read_in = UINT64_MAX; // the frame
    static float smallest_morph;
    const uint64_t frame = platform_api->loop_frames();
    if (read_in != frame) {
        smallest_morph = mesh_anim_get_settings().smallest_morph;
        read_in = frame;
    }
    return smallest_morph;
}
