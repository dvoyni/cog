// Where a shadow map lies (architecture.md, Scene, Shadows), by arithmetic alone. The sun's holds a sphere round the part
// of the view it is for, which is as large whatever way the camera looks, and moves by whole texels: a texel then covers
// the same part of the world in every frame, and an edge does not crawl as the camera moves.
//
// Those texels are counted from a place near the camera. Counted from the world's origin, a sun that turns would sweep
// them over things far from there by many texels a frame.
//
// A spot light's holds its cone, and stands as the light does.

#include "scene/builtin/shadows.h"
#include "cog.h"

#include <math.h>

gpu_shadow_map scene_make_gpu_shadow_map(const cog_mat4 *view, const cog_mat4 *projection, float texel) {
    // From clip space, v downwards.
    static const cog_mat4 to_uv = {{.5f, 0, 0, 0, 0, -.5f, 0, 0, 0, 0, 1, 0, .5f, .5f, 0, 1}};
    return (gpu_shadow_map){.from_world = cog_mat4_mul(to_uv, cog_mat4_mul(*projection, *view)), .texel = texel};
}

float scene_find_map_border(cog_shadow_edge edge, float normal_bias) {
    return ((float)(edge.samples - 1) / 2 * edge.spacing + 1) * (1 + fabsf(normal_bias));
}

// The texels of a map of size a side that are left within its border: at least half.
static float find_inner_size(uint32_t size, float border) {
    return (float)size - 2 * fminf(border, (float)size / 4);
}

// Metres between the places that texels are counted from, along each of the world's axes, its origin one of them. The
// camera's is the nearest. An edge moves by part of a texel each time the camera comes nearer to another.
constexpr float anchor_spacing = 1024;

static float find_anchor(float position) {
    return roundf(position / anchor_spacing) * anchor_spacing;
}

scene_sun_view scene_fit_sun_view(const scene_view_slice *slice, cog_vec3 direction, uint32_t size, float border) {
    // The least sphere round the slice has its middle along the view where the nearer corners are as far as the farther
    // ones, and where that is past the slice's end, at the end.
    const float along = fminf((slice->from + slice->to) / 2 * (1 + slice->spread), slice->to);
    const float beyond = slice->to - along;
    const float radius = sqrtf(beyond * beyond + slice->to * slice->to * slice->spread);
    const float texel = 2 * radius / find_inner_size(size, border);
    const float half = texel * (float)size / 2;

    cog_mat4 view = cog_mat4_look_at((cog_vec3){}, direction, (cog_vec3){0, 1, 0});
    const cog_vec3 anchor = {find_anchor(slice->position.x), find_anchor(slice->position.y),
                             find_anchor(slice->position.z)};
    // From there.
    const cog_vec3 middle = cog_mat4_transform_point(
        view, cog_vec3_add(cog_vec3_sub(slice->position, anchor), cog_vec3_scale(slice->direction, along)));
    const cog_vec3 origin = cog_mat4_transform_point(view, anchor);
    view.m[12] = -(origin.x + roundf(middle.x / texel) * texel);
    view.m[13] = -(origin.y + roundf(middle.y / texel) * texel);
    view.m[14] = -(origin.z + roundf(middle.z / texel) * texel);
    // The slice is nearest to the light at a corner of one of its ends, which are as wide as they are far.
    const cog_vec3 to_light = cog_vec3_scale(direction, -1);
    const float slant = cog_vec3_dot(slice->direction, to_light) + fabsf(cog_vec3_dot(slice->side, to_light)) +
                        fabsf(cog_vec3_dot(slice->up, to_light));
    const float toward = cog_mat4_transform_point(view, slice->position).z +
                         fmaxf(slice->from * slant, slice->to * slant);
    return (scene_sun_view){view, cog_mat4_ortho(-half, half, -half, half, 0, half), texel, toward};
}

scene_spot_view scene_fit_spot_view(const scene_light *light, float near, float widest, uint32_t size, float border) {
    const float texel = 2 * tanf(fminf(acosf(light->outer_cos), widest)) / find_inner_size(size, border);
    // Of a right angle, and then as wide as the map is at 1 m, which near a half turn has no angle to tell it by.
    cog_mat4 projection = cog_mat4_perspective(cog_deg_to_rad(90), 1, near * light->range, light->range);
    projection.m[0] = projection.m[5] = 2 / (texel * (float)size);
    return (scene_spot_view){
        .view = cog_mat4_look_at(light->position, cog_vec3_add(light->position, light->direction), (cog_vec3){0, 1, 0}),
        .projection = projection,
        .texel = texel,
    };
}
