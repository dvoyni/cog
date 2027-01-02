// The settings of shadows (architecture.md, Scene, Shadows): their defaults, the ranges of what a game may set, and
// what it has set, whole, from any thread.

#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

static cog_shadow_settings settings = {
    .camera = scene_default_camera_shadows,
    .sun_edge = {.samples = 3, .spacing = 1},
    .spot_edge = {.samples = 3, .spacing = 1},
    .sun_size = 2048,
    .spot_size = 1024,
    .depth_bits = 32,
    .most_spots = 8,
    .spot_takeover = 1.25f,
    .spot_fade_time = .25f,
    .spot_near = .01f,
    .spot_widest_angle = 1.3962634f, // 80 degrees
    .normal_bias = 1,
    .slope_bias = 1,
    .unused_time = 5,
};
static cog_mutex lock; // of settings

// The ranges of a camera's fields are those of the game's for every camera, at the same offsets.
static_assert(offsetof(cog_shadow_settings, camera) == 0);

// From least to most, as told ends a refusal.
typedef struct number_range {
    const char *name;
    size_t offset;
    float least, most;
    const char *told;
} number_range;

typedef struct count_range {
    const char *name;
    size_t offset;
    uint32_t least, most;
} count_range;

#define FIELD(field) #field, offsetof(cog_shadow_settings, field)
#define FROM_TO(least, most) least, most, " from " #least " to " #most
#define FROM_0 0, FLT_MAX, " of 0 or more"
#define FROM_1 1, FLT_MAX, " of 1 or more"
#define ABOVE_0_BELOW(end) FLT_MIN, (float)(end * (1 - FLT_EPSILON / 2)), " above 0 and below " #end
#define WITH_NO_LIMIT -FLT_MAX, FLT_MAX, ""

static const number_range number_ranges[] = {
    {FIELD(camera.distance), FROM_0},
    {FIELD(camera.cascade_split), ABOVE_0_BELOW(1)},
    {FIELD(camera.cascade_ends[0]), FROM_0},
    {FIELD(camera.cascade_ends[1]), FROM_0},
    {FIELD(camera.cascade_ends[2]), FROM_0},
    {FIELD(camera.cascade_blend), FROM_TO(0, 1)},
    {FIELD(camera.distance_fade), FROM_TO(0, 1)},
    {FIELD(camera.caster_distance), FROM_0},
    {FIELD(sun_edge.spacing), FROM_TO(0, 16)},
    {FIELD(spot_edge.spacing), FROM_TO(0, 16)},
    {FIELD(spot_takeover), FROM_1},
    {FIELD(spot_fade_time), FROM_0},
    {FIELD(spot_near), ABOVE_0_BELOW(1)},
    {FIELD(spot_widest_angle), ABOVE_0_BELOW(1.5707963)}, // a quarter turn
    {FIELD(normal_bias), WITH_NO_LIMIT},
    {FIELD(slope_bias), WITH_NO_LIMIT},
    {FIELD(constant_bias), FROM_TO(-16777216, 16777216)},
    {FIELD(smallest_size), FROM_0},
    {FIELD(unused_time), FROM_0},
};

static const count_range count_ranges[] = {
    {FIELD(camera.cascades), 0, 4},
    {FIELD(camera.suns), 0, 4},
    {FIELD(sun_edge.samples), 1, 9},
    {FIELD(spot_edge.samples), 1, 9},
    {FIELD(sun_size), 1, 8192},
    {FIELD(spot_size), 1, 8192},
    {FIELD(most_spots), 0, 64},
    {FIELD(level_choice), COG_SCENE_LEVEL_FADING, COG_SCENE_LEVEL_SIMPLEST},
};

static const char call[] = "scene_api->set_shadow_settings";

// Whether the ends that camera gives of its cascades, if it does, rise below its distance, where that is not 0, by which
// no sun casts: otherwise false, with the last error.
static bool is_rising(const cog_camera_shadows *camera) {
    if (!camera->distance || !scene_has_cascade_ends(camera)) return true;
    float previous = 0;
    for (uint32_t i = 0; i + 1 < camera->cascades; i++) {
        const float end = camera->cascade_ends[i];
        if (end <= previous || end >= camera->distance) {
            core_api->fail_at_call(call, "settings->camera.cascade_ends[%u] is %g, not between %g, where the "
                                         "cascade begins, and the distance, %g", i, (double)end, (double)previous,
                                   (double)camera->distance);
            return false;
        }
        previous = end;
    }
    return true;
}

// Whether the field at offset in given is of the suns' shadows, and given has none cast.
static bool is_unused(const cog_shadow_settings *given, size_t offset) {
    return !given->camera.cascades && offset < sizeof given->camera;
}

// Whether each field of given is in its range: otherwise false, with the last error.
static bool is_in_range(const cog_shadow_settings *given) {
    for (size_t i = 0; i < sizeof number_ranges / sizeof *number_ranges; i++) {
        const number_range *range = &number_ranges[i];
        if (is_unused(given, range->offset)) continue;
        const float value = *(const float *)((const char *)given + range->offset);
        if (value >= range->least && value <= range->most) continue;
        core_api->fail_at_call(call, "settings->%s is %g, not a finite number%s", range->name, (double)value,
                               range->told);
        return false;
    }
    for (size_t i = 0; i < sizeof count_ranges / sizeof *count_ranges; i++) {
        const count_range *range = &count_ranges[i];
        if (is_unused(given, range->offset)) continue;
        const uint32_t value = *(const uint32_t *)((const char *)given + range->offset);
        if (value >= range->least && value <= range->most) continue;
        core_api->fail_at_call(call, "settings->%s is %u, not from %u to %u", range->name, value, range->least,
                               range->most);
        return false;
    }
    if (given->depth_bits == 16 || given->depth_bits == 32) return is_rising(&given->camera);
    core_api->fail_at_call(call, "settings->depth_bits is %u, not 16 or 32", given->depth_bits);
    return false;
}

void scene_store_shadow_settings(const cog_shadow_settings *given) {
    if (!given) {
        core_api->fail_at_call(call, "settings is NULL");
        return;
    }
    // Once, so that what is checked is what is kept.
    const cog_shadow_settings checked = *given;
    if (!is_in_range(&checked)) return;
    core_api->mutex_lock(&lock);
    settings = checked;
    core_api->mutex_unlock(&lock);
}

cog_camera_shadows scene_clamp_camera_shadows(cog_camera_shadows given) {
    for (size_t i = 0; i < sizeof number_ranges / sizeof *number_ranges; i++) {
        const number_range *range = &number_ranges[i];
        if (range->offset >= sizeof given) continue;
        float *value = (float *)((char *)&given + range->offset);
        *value = fminf(fmaxf(*value, range->least), range->most); // one that is no number has the least
    }
    for (size_t i = 0; i < sizeof count_ranges / sizeof *count_ranges; i++) {
        const count_range *range = &count_ranges[i];
        if (range->offset >= sizeof given) continue;
        uint32_t *value = (uint32_t *)((char *)&given + range->offset);
        *value = *value < range->least ? range->least : *value > range->most ? range->most : *value;
    }
    return given;
}

cog_shadow_settings scene_load_shadow_settings(void) {
    core_api->mutex_lock(&lock);
    const cog_shadow_settings loaded = settings;
    core_api->mutex_unlock(&lock);
    return loaded;
}
