// A camera's fog (api.md, scene; architecture.md, Scene, Fog): its defaults, and what shaders take of it, worked out as
// a view is laid out, each of its numbers brought into its range first. cog:wgsl/fog draws by them. And the colour that
// a background of one colour has in it, by the same formula: render.c clears to it, and where the fog thins with height
// draws cog:shaders/fog_background over that.

#include "scene/builtin/scene.h"
#include "scene/linear_color.h"
#include "cog.h"

#include <float.h>
#include <math.h>

// The least metres between the fog's start and its half_distance, by which one that is not past the other is a wall.
constexpr float least_half = 1e-3f;

// The least thinning above 0, in metres: below it the sum by height loses its figures, and it is an edge either way.
constexpr float least_thinning = .01f;

// The farthest that what stands at the far plane is from the camera to the fog, in the view's own units: with a far
// plane past it, the squares of distances would leave their range.
constexpr float farthest = 1e9f;

constexpr float ln_2 = .69314718f;

cog_fog scene_get_default_fog(void) {
    return scene_default_fog;
}

// value, or the nearest to it from least to most, or otherwise where it is not finite.
static float bring_into_range(float value, float least, float most, float otherwise) {
    return isfinite(value) ? cog_clamp(value, least, most) : otherwise;
}

// How many metres one of view's own units is, along it.
static float get_metres_in_unit(const cog_mat4 *view) {
    return 1 / cog_vec3_length((cog_vec3){view->m[2], view->m[6], view->m[10]});
}

// 2 to the power of value, by expf, since exp2f would weigh 200 bytes more on the web.
static float raise_2(float value) {
    return expf(value * ln_2);
}

// How thick fog is, 0 to 1, of full, at height above its level, in the metres in which it halves.
static float get_thickness(float height) {
    return raise_2(-fmaxf(height, 0));
}

scene_fog_numbers scene_make_fog_numbers(const cog_fog *given, const cog_camera *camera, const cog_mat4 *view,
                                         cog_vec3 position) {
    const cog_fog *defaults = &scene_default_fog;
    const float start = bring_into_range(given->start, 0, FLT_MAX, defaults->start),
                half_distance = bring_into_range(given->half_distance, 0, FLT_MAX, defaults->half_distance),
                thinning = bring_into_range(given->thinning, 0, FLT_MAX, defaults->thinning),
                half = fmaxf(half_distance - start, least_half),
                unit = get_metres_in_unit(view),
                level = bring_into_range(given->level, -FLT_MAX, FLT_MAX, defaults->level),
                // A camera with a scale of 0 sees nothing, and has no heights to tell.
                fall = thinning > 0 && isfinite(unit) ? 1 / fmaxf(thinning, least_thinning) : 0,
                above = (position.y - level) * fall;
    return (scene_fog_numbers){
        .start = start,
        .color = {scene_linear(given->color.r), scene_linear(given->color.g), scene_linear(given->color.b)},
        .most = bring_into_range(given->most_cover, 0, 1, defaults->most_cover),
        .rates = given->form == COG_FOG_SQUARED       ? (cog_vec3){0, 0, 1 / half / half}
                 : given->form == COG_FOG_EXPONENTIAL ? (cog_vec3){0, 1 / half, 0}
                                                      : (cog_vec3){.5f / half, 0, 0},
        .far = fminf(scene_camera_get_planes(camera).y, farthest),
        .above = above,
        .fall = fall,
        .along = camera->projection == COG_CAMERA_ORTHOGRAPHIC ? unit : 0,
        .at_camera = get_thickness(above),
    };
}

// What share of full fog there is, in the mean, on a way that starts at height start and climbs, both as above: as
// cog_fog_get of cog:wgsl/fog works it out.
static float get_mean_thickness(float start, float climb) {
    if (fabsf(climb) < 7e-4f) climb = 7e-4f;
    const float end = start + climb, rise = fabsf(climb), below = cog_clamp(-fminf(start, end), 0, rise);
    return (below + fabsf(get_thickness(start) - get_thickness(end)) / ln_2) / rise;
}

cog_vec4 scene_make_fogged_background(const scene_fog_numbers *fog, const cog_mat4 *view, cog_vec3 position,
                                      cog_vec4 color) {
    // The far plane is in the view's own units, which its camera's scale makes longer or shorter than a metre,
    // and a scale of 0 endlessly.
    const float unit = get_metres_in_unit(view), away = fminf(fog->far * unit, FLT_MAX);
    float metres = fmaxf(away - fog->start, 0);
    if (fog->fall > 0)
        metres *= get_mean_thickness(fog->above, -view->m[6] * unit * away * fog->fall);
    const float hidden = fminf(metres * fog->rates.x, 1) + 1 -
                         raise_2(-metres * (fog->rates.y + metres * fog->rates.z)),
                cover = hidden * fog->most;
    return (cog_vec4){cog_lerp(color.x, fog->color.x, cover), cog_lerp(color.y, fog->color.y, cover),
                      cog_lerp(color.z, fog->color.z, cover), color.w};
}
