// Where a shadow map lies (architecture.md, Scene, Shadows), by numbers, with no GPU: where each cascade begins and
// ends, that the map of each holds all of it, wherever the camera looks, and that its texels stand still in the world
// as the camera moves and turns, far from the world's origin too, and there hardly move while the sun turns a little.
// And that an orthographic camera's map holds all it shows, and is of few sizes, and that the planes of what can darken
// what either shows hold that and no more.

#include "scene/builtin/shadows.h"
#include "cog.h"
#include "test.h"

#include <math.h>

constexpr uint32_t side = 2048;
constexpr float border = 5;

// A camera of 60 degrees by 16 to 9, its slice from .1 m to to.
static scene_view_slice make_slice(cog_vec3 position, float pitch, float yaw, float to) {
    const float high = tanf(3.14159265f / 6), wide = high * 16 / 9;
    const cog_quat rotation = cog_quat_from_euler(pitch, yaw, 0);
    return (scene_view_slice){.position = position,
                              .direction = cog_quat_rotate(rotation, (cog_vec3){0, 0, -1}),
                              .side = cog_quat_rotate(rotation, (cog_vec3){wide, 0, 0}),
                              .up = cog_quat_rotate(rotation, (cog_vec3){0, high, 0}),
                              .from = .1f, .to = to, .spread = high * high + wide * wide};
}

// A corner of slice, by its bits: to the left, below and at its far end.
static cog_vec3 get_corner(const scene_view_slice *slice, int corner) {
    const float along = corner & 4 ? slice->to : slice->from, high = tanf(3.14159265f / 6) * along;
    const cog_vec3 side_way = cog_vec3_normalize(cog_vec3_cross(slice->direction, (cog_vec3){0, 1, 0})),
                   up = cog_vec3_cross(side_way, slice->direction);
    const cog_vec3 across = cog_vec3_add(cog_vec3_scale(side_way, (corner & 1 ? -1 : 1) * high * 16 / 9),
                                         cog_vec3_scale(up, (corner & 2 ? -1 : 1) * high));
    return cog_vec3_add(slice->position, cog_vec3_add(cog_vec3_scale(slice->direction, along), across));
}

static const cog_vec3 directions[] = {{.3f, -.1f, .7f}, {-.5f, -.8f, .2f}, {0, -1, 0}};

// Checks that what is seen from from to to is cut by shadows into count cascades, which begin and end at starts and
// ends.
static void check_cut(float from, float to, cog_camera_shadows shadows, uint32_t count, const float *starts,
                      const float *ends) {
    scene_view_slice seen = make_slice((cog_vec3){1, 2, 3}, .1f, .2f, to), cascades[4];
    seen.from = from;
    CHECK_EQ_UINT(count, scene_cut_cascades(&seen, &shadows, cascades));
    for (uint32_t i = 0; i < count; i++) {
        CHECK_EQ_FLOAT(starts[i], cascades[i].from, .01f);
        CHECK_EQ_FLOAT(ends[i], cascades[i].to, .01f);
        CHECK_EQ_FLOAT(seen.position.z, cascades[i].position.z, 0);
    }
}

#define FLOATS(...) (const float[]){__VA_ARGS__}

TEST(a_view_is_cut_into_cascades_each_ending_at_a_share_of_the_next_or_where_it_is_given_to_end) {
    const cog_camera_shadows thirds = {.cascades = 4, .cascade_split = 1.f / 3, .cascade_blend = .1f};
    check_cut(.1f, 500, thirds, 4, FLOATS(.1f, 16.67f, 51.85f, 155.56f), FLOATS(18.52f, 55.56f, 166.67f, 500));
    // By the camera's far plane, and past a near one that leaves the first nothing.
    check_cut(4, 90, thirds, 3, FLOATS(4, 9, 28), FLOATS(10, 30, 90));
    check_cut(.1f, 80, (cog_camera_shadows){.cascades = 2, .cascade_split = .5f}, 2, FLOATS(.1f, 40), FLOATS(40, 80));
    check_cut(.1f, 80, (cog_camera_shadows){.cascades = 1}, 1, FLOATS(.1f), FLOATS(80));
    check_cut(.1f, 80, (cog_camera_shadows){.cascade_split = .5f}, 0, nullptr, nullptr);
    check_cut(1, 1, thirds, 0, nullptr, nullptr);

    const cog_camera_shadows given = {.cascades = 4, .cascade_split = .5f, .cascade_ends = {10, 50, 200},
                                      .cascade_blend = 1};
    check_cut(1, 500, given, 4, FLOATS(1, 1, 10, 50), FLOATS(10, 50, 200, 500));
    check_cut(1, 100, given, 3, FLOATS(1, 1, 10), FLOATS(10, 50, 100));
    check_cut(1, 50, given, 2, FLOATS(1, 1), FLOATS(10, 50));
}

TEST(a_cascades_map_holds_all_of_it_with_its_border_whichever_way_the_camera_looks) {
    const cog_camera_shadows shadows = {.cascades = 4, .cascade_split = 1.f / 3, .cascade_blend = .1f};
    for (size_t d = 0; d < sizeof directions / sizeof *directions; d++)
        for (int turn = 0; turn < 24 * 4; turn++) {
            const scene_view_slice seen = make_slice((cog_vec3){70, 3, -20}, .25f * (float)(turn % 7 - 3),
                                                     (float)turn * .2618f, 500);
            scene_view_slice cascades[4];
            CHECK_EQ_UINT(4, scene_cut_cascades(&seen, &shadows, cascades));
            const scene_view_slice slice = cascades[turn % 4];
            const scene_sun_view sun = scene_fit_sun_view(&slice, cog_vec3_normalize(directions[d]), side, border);
            // No more of it is spent than that takes: a sphere that reaches 500 m has a radius of some 589.
            CHECK_EQ_FLOAT(1, sun.texel / (2 * 589.f / 500 * slice.to / side), .01f);
            const cog_mat4 clip_from_world = cog_mat4_mul(sun.projection, sun.view);
            const float edge = 1 - 2 * (border - .51f) / side;
            for (int corner = 0; corner < 8; corner++) {
                const cog_vec3 at = cog_mat4_transform_point(clip_from_world, get_corner(&slice, corner));
                CHECK(fabsf(at.x) <= edge && fabsf(at.y) <= edge && at.z <= 1);
            }
        }
}

// How far apart in a texel, 0 to .5, the texels of a and b lie.
static double find_shift(const scene_sun_view *a, const scene_sun_view *b, cog_vec3 at) {
    double most = 0;
    for (int axis = 0; axis < 2; axis++) {
        double places[2] = {};
        const scene_sun_view *const views[] = {a, b};
        for (int i = 0; i < 2; i++) {
            const float *m = views[i]->view.m;
            places[i] = ((double)m[axis] * at.x + (double)m[4 + axis] * at.y + (double)m[8 + axis] * at.z +
                         m[12 + axis]) / views[i]->texel;
        }
        const double apart = places[0] - places[1];
        most = fmax(most, fabs(apart - round(apart)));
    }
    return most;
}

TEST(the_suns_texels_stand_still_in_the_world_as_the_camera_moves_and_turns_far_from_its_origin_too) {
    static const cog_vec3 places[] = {{3, 2, -5}, {5130, 100, -7150}};
    // A texel is 2 cm, and a float so far away half a millimetre.
    for (size_t p = 0; p < sizeof places / sizeof *places; p++)
        for (size_t d = 0; d < sizeof directions / sizeof *directions; d++) {
            const cog_vec3 direction = cog_vec3_normalize(directions[d]);
            const scene_view_slice first = make_slice(places[p], 0, 0, 18);
            const scene_sun_view stood = scene_fit_sun_view(&first, direction, side, border);
            bool has_moved = false;
            for (int step = 1; step < 40; step++) {
                const float by = (float)step;
                const scene_view_slice slice =
                    make_slice(cog_vec3_add(places[p], (cog_vec3){.37f * by, .11f * by, -1.3f * by}), .02f * by,
                               .15f * by, 18);
                const scene_sun_view sun = scene_fit_sun_view(&slice, direction, side, border);
                CHECK_EQ_FLOAT(stood.texel, sun.texel, 0);
                CHECK(find_shift(&stood, &sun, places[p]) < .05);
                has_moved |= sun.view.m[12] != stood.view.m[12];
            }
            CHECK(has_moved);
        }
}

TEST(the_suns_texels_far_from_the_worlds_origin_turn_with_a_sun_about_a_place_near_the_camera) {
    const cog_vec3 place = {5130, 100, -7150};
    const scene_view_slice slice = make_slice(place, 0, 0, 18);
    const cog_vec3 direction = cog_vec3_normalize(directions[1]);
    // By a hundredth of a milliradian, which is 9 cm at the world's origin, 4 texels.
    const cog_vec3 turned = cog_quat_rotate(cog_quat_from_euler(0, 1e-5f, 0), direction);
    const scene_sun_view before = scene_fit_sun_view(&slice, direction, side, border),
                         after = scene_fit_sun_view(&slice, turned, side, border);
    CHECK(find_shift(&before, &after, place) < .15);
}

TEST(a_spot_lights_map_holds_its_cone_with_a_border_from_near_of_its_range_to_its_end_and_no_wider_than_it_may) {
    static const float half_angles[] = {.1f, 1, 1.3f, 1.55f}; // the last wider than a map may be
    constexpr float widest = 1.4f;
    for (size_t i = 0; i < sizeof half_angles / sizeof *half_angles; i++) {
        const cog_vec3 axis = cog_vec3_normalize((cog_vec3){.3f, -.8f, .5f}), place = {70, 3, -20};
        const scene_light light = {.position = place, .direction = axis, .range = 20,
                                   .outer_cos = cosf(half_angles[i])};
        const scene_spot_view spot = scene_fit_spot_view(&light, .01f, widest, 1024, border);
        const gpu_shadow_map map = scene_make_gpu_shadow_map(&spot.view, &spot.projection, spot.texel);
        // On the rim of the cone, along each side of the map, and along the axis.
        const cog_vec3 right = {spot.view.m[0], spot.view.m[4], spot.view.m[8]};
        const float half = fminf(half_angles[i], widest);
        static const float distances[] = {.2f, 5, 20}, depths[] = {0, .97f, 1};
        for (int d = 0; d < 3; d++) {
            const cog_vec3 along = cog_vec3_add(place, cog_vec3_scale(axis, distances[d]));
            const cog_vec3 rim = cog_vec3_add(along, cog_vec3_scale(right, tanf(half) * distances[d]));
            const float *m = map.from_world.m;
            const float w = m[3] * rim.x + m[7] * rim.y + m[11] * rim.z + m[15];
            const cog_vec3 at = cog_mat4_transform_point(map.from_world, rim);
            CHECK_EQ_FLOAT(distances[d], w, 1e-3f);
            CHECK_EQ_FLOAT(1 - border / 1024, at.x / w, 1e-3f);
            CHECK_EQ_FLOAT(.5f, at.y / w, 1e-3f);
            CHECK_EQ_FLOAT(depths[d], at.z / w, 1e-3f);
        }
        // So many texels at 1 m are as wide as the cone.
        CHECK_EQ_FLOAT(2 * tanf(half) / (1024 - 2 * border), spot.texel, 1e-5f);
    }
}

// An orthographic camera that shows 46 by 16 to 9, from from to to along it.
static scene_view_slice make_straight_slice(cog_vec3 position, float pitch, float yaw, float from, float to) {
    const cog_quat rotation = cog_quat_from_euler(pitch, yaw, 0);
    const float high = 23, wide = high * 16 / 9;
    return (scene_view_slice){.is_orthographic = true,
                              .position = position,
                              .direction = cog_quat_rotate(rotation, (cog_vec3){0, 0, -1}),
                              .side = cog_quat_rotate(rotation, (cog_vec3){wide, 0, 0}),
                              .up = cog_quat_rotate(rotation, (cog_vec3){0, high, 0}),
                              .from = from, .to = to, .spread = high * high + wide * wide};
}

TEST(an_orthographic_cameras_map_holds_all_it_shows_by_few_sizes_and_stands_still_as_what_it_shows_changes_a_little) {
    const cog_vec3 position = {70, 1000, -20};
    for (size_t d = 0; d < sizeof directions / sizeof *directions; d++) {
        const cog_vec3 direction = cog_vec3_normalize(directions[d]);
        uint32_t size_count = 0;
        scene_sun_view last = {};
        for (int step = 0; step < 200; step++) {
            // As deep as 1 m, and in the end as 200, on the way and turning.
            const float by = (float)step;
            const scene_view_slice slice = make_straight_slice(
                cog_vec3_add(position, (cog_vec3){.37f * by, 0, -1.3f * by}), -1.5707963f + .003f * by, .1f * by,
                990 - .3f * by, 991 + .7f * by);
            const scene_sun_view sun = scene_fit_sun_view(&slice, direction, side, border);
            const float deep = (slice.to - slice.from) / 2, radius = sqrtf(slice.spread + deep * deep);
            const float least = 2 * radius / ((float)side - 2 * border);
            CHECK(sun.texel >= least * .9999f && sun.texel <= least * 1.2501f);
            CHECK(sun.texel >= last.texel);
            if (sun.texel != last.texel)
                size_count++;
            else
                CHECK(find_shift(&last, &sun, slice.position) < .05);
            last = sun;

            const cog_mat4 clip_from_world = cog_mat4_mul(sun.projection, sun.view);
            const float edge = 1 - 2 * (border - .51f) / side;
            for (int corner = 0; corner < 8; corner++) {
                const cog_vec3 across = cog_vec3_add(cog_vec3_scale(slice.side, corner & 1 ? -1 : 1),
                                                     cog_vec3_scale(slice.up, corner & 2 ? -1 : 1));
                const cog_vec3 along = cog_vec3_scale(slice.direction, corner & 4 ? slice.to : slice.from);
                const cog_vec3 place = cog_vec3_add(slice.position, cog_vec3_add(along, across));
                const cog_vec3 at = cog_mat4_transform_point(clip_from_world, place);
                CHECK(fabsf(at.x) <= edge && fabsf(at.y) <= edge && at.z <= 1);
            }
        }
        // 47 m, 48 to begin with, and 110 in the end: of 56, 64, 80, 96 and 112 too.
        CHECK_EQ_UINT(6, size_count);
    }
}

// Whether a light along direction, from place on and for no more than distance metres, 0 for however far, meets slice
// with each of its sides margin metres out.
static bool is_darkening(const scene_view_slice *slice, cog_vec3 direction, float distance, float margin,
                         cog_vec3 place) {
    const cog_vec3 from_eye = cog_vec3_sub(place, slice->position);
    const float ahead = cog_vec3_dot(from_eye, slice->direction), onward = cog_vec3_dot(direction, slice->direction);
    const cog_vec3 ways[] = {slice->side, slice->up};
    // How far inside each side the place is, and how much farther a metre of the light takes it.
    float insides[6] = {ahead - slice->from, slice->to - ahead}, gains[6] = {onward, -onward};
    for (int i = 0; i < 4; i++) {
        const cog_vec3 way = cog_vec3_scale(ways[i / 2], i % 2 ? 1 : -1);
        const float wide = cog_vec3_length(way), slant = slice->is_orthographic ? 1 : sqrtf(1 + wide * wide);
        insides[2 + i] = ((slice->is_orthographic ? 1 : ahead) * wide - cog_vec3_dot(from_eye, way) / wide) / slant;
        gains[2 + i] = ((slice->is_orthographic ? 0 : onward) * wide - cog_vec3_dot(direction, way) / wide) / slant;
    }
    float first = 0, last = distance ? distance : INFINITY;
    for (int i = 0; i < 6; i++) {
        if (fabsf(gains[i]) < 1e-6f) {
            if (insides[i] < -margin) return false;
        } else if (gains[i] > 0) {
            first = fmaxf(first, -(insides[i] + margin) / gains[i]);
        } else {
            last = fminf(last, -(insides[i] + margin) / gains[i]);
        }
    }
    return first <= last;
}

TEST(a_cascade_draws_all_that_can_darken_it_however_far_off_and_nothing_else) {
    // Along the view and against it, along an edge of its ends, and aslant.
    static const cog_vec3 lights[] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {.3f, -.1f, .7f}, {-.5f, -.8f, .2f},
                                      {1, -.2f, 0}};
    constexpr float margin = 2;
    uint32_t seed = 1, darkening_count = 0, other_count = 0;
    for (size_t l = 0; l < sizeof lights / sizeof *lights; l++)
        for (int turn = 0; turn < 24; turn++) {
            const cog_vec3 position = {70, 3, -20};
            const float pitch = .3f * (float)(turn % 4), yaw = .5f * (float)(turn % 6), from = turn % 2 ? 20 : .1f;
            scene_view_slice slice = turn < 12 ? make_slice(position, pitch, yaw, 60)
                                               : make_straight_slice(position, pitch, yaw, from, 60);
            slice.from = from;
            const cog_vec3 direction = cog_vec3_normalize(lights[l]);
            const float distance = turn % 3 ? 0 : 50;
            const scene_frustum swept = scene_sweep_slice(&slice, direction, distance, margin);
            CHECK(swept.count <= 16);
            for (int i = 0; i < 200; i++) {
                float shares[4];
                for (int s = 0; s < 4; s++) {
                    seed = seed * 1664525 + 1013904223;
                    shares[s] = (float)(seed >> 8) / (1 << 24);
                }
                // About the slice, and up to 300 m from there toward the light or 30 m the other way.
                const float ahead = 70 * shares[0], wide = 3 * (slice.is_orthographic ? 1 : ahead);
                const cog_vec3 about =
                    cog_vec3_add(cog_vec3_scale(slice.direction, ahead),
                                 cog_vec3_add(cog_vec3_scale(slice.side, wide * (shares[1] - .5f)),
                                              cog_vec3_scale(slice.up, wide * (shares[2] - .5f))));
                const cog_vec3 place = cog_vec3_add(
                    slice.position, cog_vec3_sub(about, cog_vec3_scale(direction, 330 * shares[3] - 30)));
                const bool is_drawn = scene_frustum_reaches_box(&swept, (cog_box){place, place});
                if (is_darkening(&slice, direction, distance, margin - .01f, place)) {
                    CHECK(is_drawn);
                    darkening_count++;
                } else if (!is_darkening(&slice, direction, distance, margin + .01f, place)) {
                    CHECK(!is_drawn);
                    other_count++;
                }
            }
        }
    CHECK(darkening_count > 1000 && other_count > 1000);
}

TEST(the_sphere_round_a_spot_light_holds_all_that_it_lights_and_is_no_larger_than_it_has_to_be) {
    static const float half_angles[] = {.1f, .6f, 1, 1.5f, 2.5f}; // the last a cone turned inside out
    for (size_t i = 0; i < sizeof half_angles / sizeof *half_angles; i++) {
        const cog_vec3 place = {7, 3, -20};
        const scene_light light = {.position = place, .direction = {0, -1, 0}, .range = 20,
                                   .outer_cos = cosf(half_angles[i])};
        const scene_cone_sphere sphere = scene_fit_cone_sphere(&light);
        float farthest = cog_vec3_length(cog_vec3_sub(place, sphere.middle));
        for (float angle = -half_angles[i]; angle <= half_angles[i]; angle += half_angles[i] / 32) {
            const cog_vec3 end = {place.x + 20 * sinf(angle), place.y - 20 * cosf(angle), place.z};
            farthest = fmaxf(farthest, cog_vec3_length(cog_vec3_sub(end, sphere.middle)));
        }
        CHECK_EQ_FLOAT(sphere.radius, farthest, .01f);
    }
}
