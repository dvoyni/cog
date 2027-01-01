// Where a shadow map lies (architecture.md, Scene, Shadows), by arithmetic alone. What a camera sees is cut by distance
// into cascades, each with a map of the sun's. That holds a sphere round its cascade, which is as large whatever way the
// camera looks, and moves by whole texels: a texel then covers the same part of the world in every frame, and an edge
// does not crawl as the camera moves. An orthographic camera has one map, a sphere round what it shows.
//
// Those texels are counted from a place near the camera. Counted from the world's origin, a sun that turns would sweep
// them over things far from there by many texels a frame.
//
// What is drawn into it is less than it covers: only what stands in the cascade or toward the sun from it.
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

bool scene_has_cascade_ends(const cog_camera_shadows *shadows) {
    for (uint32_t i = 0; i + 1 < shadows->cascades; i++)
        if (shadows->cascade_ends[i]) return true;
    return false;
}

uint32_t scene_cut_cascades(const scene_view_slice *seen, const cog_camera_shadows *shadows,
                            scene_view_slice cascades[4]) {
    float ends[4];
    const bool has_ends = scene_has_cascade_ends(shadows);
    for (uint32_t i = shadows->cascades; i-- > 0;)
        ends[i] = i + 1 == shadows->cascades ? seen->to
                  : has_ends                 ? fminf(shadows->cascade_ends[i], seen->to)
                                             : ends[i + 1] * shadows->cascade_split;
    uint32_t count = 0;
    float start = 0, from = seen->from;
    for (uint32_t i = 0; i < shadows->cascades; i++) {
        if (ends[i] <= fmaxf(start, seen->from)) continue;
        cascades[count] = *seen;
        cascades[count].from = from;
        cascades[count++].to = ends[i];
        from = fmaxf(seen->from, ends[i] - shadows->cascade_blend * (ends[i] - start));
        start = ends[i];
    }
    return count;
}

// length, or up to a quarter more, by 4 steps from one to twice as large. What an orthographic camera shows is as deep
// as the things in it, which move, come and go, and edges move with each change of its map's size.
static float round_up_coarsely(float length) {
    int exponent;
    const float fraction = frexpf(length, &exponent); // from a half to 1
    // One right at a step, but for rounding, stays there.
    return ldexpf(ceilf(fraction * 8 - 1e-4f) / 8, exponent);
}

scene_sun_view scene_fit_sun_view(const scene_view_slice *slice, cog_vec3 direction, uint32_t size, float border) {
    // The least sphere round the slice has its middle along the view where the nearer corners are as far as the farther
    // ones, and where that is past the slice's end, at the end.
    const float wider = slice->is_orthographic ? 0 : slice->spread;
    const float along = fminf((slice->from + slice->to) / 2 * (1 + wider), slice->to);
    const float beyond = slice->to - along;
    // How many times side and up it is wide at its end.
    const float to_width = slice->is_orthographic ? 1 : slice->to;
    const float least_radius = sqrtf(beyond * beyond + to_width * to_width * slice->spread);
    const float radius = slice->is_orthographic ? round_up_coarsely(least_radius) : least_radius;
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
    return (scene_sun_view){view, cog_mat4_ortho(-half, half, -half, half, 0, half), texel};
}

static void add_plane(scene_frustum *swept, cog_vec3 normal, float offset) {
    const uint32_t i = swept->count++;
    const float length = cog_vec3_length(normal);
    swept->x[i] = normal.x / length;
    swept->y[i] = normal.y / length;
    swept->z[i] = normal.z / length;
    swept->offset[i] = offset / length;
}

scene_frustum scene_sweep_slice(const scene_view_slice *slice, cog_vec3 direction, float distance, float margin) {
    // Its six sides, opposite ones side by side, their normals inwards: the ends, then left and right, below and above.
    const cog_vec3 along = slice->direction, back = cog_vec3_scale(along, -1);
    // Those of a perspective view meet at the camera, and lean along it by as much as it widens.
    const bool is_straight = slice->is_orthographic;
    const cog_vec3 across = cog_vec3_scale(along, is_straight ? 0 : cog_vec3_dot(slice->side, slice->side)),
                   upright = cog_vec3_scale(along, is_straight ? 0 : cog_vec3_dot(slice->up, slice->up));
    const float wide = is_straight ? cog_vec3_length(slice->side) : 0,
                high = is_straight ? cog_vec3_length(slice->up) : 0;
    const cog_vec3 normals[6] = {along,
                                 back,
                                 cog_vec3_normalize(cog_vec3_add(across, slice->side)),
                                 cog_vec3_normalize(cog_vec3_sub(across, slice->side)),
                                 cog_vec3_normalize(cog_vec3_add(upright, slice->up)),
                                 cog_vec3_normalize(cog_vec3_sub(upright, slice->up))};
    const float insides[6] = {-slice->from, slice->to, wide, wide, high, high}; // how far within each the camera is
    scene_frustum swept = {};
    float offsets[6], facings[6]; // below 0 for one that faces the light, through which the slice is swept out
    for (uint32_t i = 0; i < 6; i++) {
        offsets[i] = insides[i] + margin - cog_vec3_dot(normals[i], slice->position);
        // One along the light but for rounding stays, and is wrong by a millimetre for each kilometre.
        const float facing = -cog_vec3_dot(normals[i], direction);
        facings[i] = facing > -1e-6f ? fmaxf(facing, 0) : facing;
        if (facings[i] >= 0) add_plane(&swept, normals[i], offsets[i]);
        else if (distance) add_plane(&swept, normals[i], offsets[i] - facings[i] * distance);
    }
    // Where a side it is swept out through meets one that stays, a plane through their edge goes along the light: the
    // sum of the two in which each undoes how much the other faces it.
    for (uint32_t i = 0; i < 6; i++)
        for (uint32_t j = 0; j < 6; j++)
            if (facings[i] < 0 && facings[j] >= 0 && i / 2 != j / 2)
                add_plane(&swept,
                          cog_vec3_add(cog_vec3_scale(normals[i], facings[j]), cog_vec3_scale(normals[j], -facings[i])),
                          offsets[i] * facings[j] - offsets[j] * facings[i]);
    return swept;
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

scene_cone_sphere scene_fit_cone_sphere(const scene_light *light) {
    const float cosine = fmaxf(light->outer_cos, 0), range = light->range;
    // Through the light and the cone's rim, or, where that is wider than it is long, round the rim alone.
    const bool is_narrow = cosine * cosine > .5f;
    const float along = is_narrow ? range / (2 * cosine) : range * cosine;
    return (scene_cone_sphere){cog_vec3_add(light->position, cog_vec3_scale(light->direction, along)),
                               is_narrow ? along : range * sqrtf(1 - cosine * cosine)};
}
