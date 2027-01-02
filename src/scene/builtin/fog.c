// A camera's fog (api.md, scene; architecture.md, Scene, Fog): its defaults, and what shaders take of it, worked out as
// a view is laid out, each of its numbers brought into its range first. cog:wgsl/fog draws by them.

#include "scene/builtin/scene.h"
#include "scene/linear_color.h"
#include "cog.h"

#include <float.h>
#include <math.h>

// The least metres between the fog's start and its half_distance, by which one that is not past the other is a wall.
constexpr float least_half = 1e-3f;

// The least thinning above 0, in metres: below it the sum by height loses its figures, and it is an edge either way.
constexpr float least_thinning = .01f;

constexpr float ln_2 = .69314718f;

cog_fog scene_get_default_fog(void) {
    return scene_default_fog;
}

// value, or the nearest to it from least to most, or otherwise where it is not finite.
static float bring_into_range(float value, float least, float most, float otherwise) {
    return isfinite(value) ? cog_clamp(value, least, most) : otherwise;
}

scene_fog_numbers scene_make_fog_numbers(const cog_fog *given, const cog_camera *camera, const cog_mat4 *view) {
    const cog_fog *defaults = &scene_default_fog;
    const float start = bring_into_range(given->start, 0, FLT_MAX, defaults->start),
                half_distance = bring_into_range(given->half_distance, 0, FLT_MAX, defaults->half_distance),
                thinning = bring_into_range(given->thinning, 0, FLT_MAX, defaults->thinning),
                half = fmaxf(half_distance - start, least_half);
    return (scene_fog_numbers){
        .start = start,
        .color = {scene_linear(given->color.r), scene_linear(given->color.g), scene_linear(given->color.b)},
        .most = bring_into_range(given->most_cover, 0, 1, defaults->most_cover),
        .rates = given->form == COG_FOG_SQUARED       ? (cog_vec3){0, 0, ln_2 / half / half}
                 : given->form == COG_FOG_EXPONENTIAL ? (cog_vec3){0, ln_2 / half, 0}
                                                      : (cog_vec3){.5f / half, 0, 0},
        .far = scene_camera_get_planes(camera).y,
        .level = bring_into_range(given->level, -FLT_MAX, FLT_MAX, defaults->level),
        .fall = thinning > 0 ? ln_2 / fmaxf(thinning, least_thinning) : 0,
        .along = camera->projection == COG_CAMERA_ORTHOGRAPHIC
                     ? 1 / cog_vec3_length((cog_vec3){view->m[2], view->m[6], view->m[10]})
                     : 0,
    };
}
