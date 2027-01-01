// Where a shadow map lies (architecture.md, Scene, Shadows), by numbers, with no GPU: that the sun's holds all of the
// view it is for, wherever the camera looks, and tells how near to the sun that comes, and that its texels stand still
// in the world as the camera moves and turns, far from the world's origin too, and there hardly move while the sun
// turns a little.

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

TEST(the_suns_map_holds_all_of_a_slice_with_its_border_whichever_way_the_camera_looks) {
    for (size_t d = 0; d < sizeof directions / sizeof *directions; d++)
        for (int turn = 0; turn < 24; turn++) {
            const scene_view_slice slice = make_slice((cog_vec3){70, 3, -20}, .25f * (float)(turn % 7 - 3),
                                                      (float)turn * .2618f, 500);
            const scene_sun_view sun = scene_fit_sun_view(&slice, cog_vec3_normalize(directions[d]), side, border);
            // No more of it is spent than that takes: a sphere that reaches 500 m has a radius of some 589.
            CHECK_EQ_FLOAT(2 * 589.f / side, sun.texel, .005f);
            const cog_mat4 clip_from_world = cog_mat4_mul(sun.projection, sun.view);
            const float edge = 1 - 2 * (border - .51f) / side;
            float nearest = -INFINITY; // to the sun, of the slice's corners
            for (int corner = 0; corner < 8; corner++) {
                const cog_vec3 at = cog_mat4_transform_point(clip_from_world, get_corner(&slice, corner));
                CHECK(fabsf(at.x) <= edge && fabsf(at.y) <= edge && at.z <= 1);
                nearest = fmaxf(nearest, cog_mat4_transform_point(sun.view, get_corner(&slice, corner)).z);
            }
            CHECK_EQ_FLOAT(nearest, sun.toward, .01f);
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
