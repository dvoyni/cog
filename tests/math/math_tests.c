// math's tests: cog/math.h alone, without cog.h, against hand-worked values and the rules api.md writes onto each call.

#include "cog/math.h"
#include "test.h"

#define PI 3.14159265358979323846
#define TOLERANCE 1e-6

// Check each component of a vector against its hand-worked value.
#define CHECK_VEC2(x_, y_, actual)                \
    do {                                          \
        cog_vec2 v_ = (actual);                   \
        CHECK_EQ_FLOAT((x_), v_.x, TOLERANCE);    \
        CHECK_EQ_FLOAT((y_), v_.y, TOLERANCE);    \
    } while (0)

#define CHECK_VEC3(x_, y_, z_, actual)            \
    do {                                          \
        cog_vec3 v_ = (actual);                   \
        CHECK_EQ_FLOAT((x_), v_.x, TOLERANCE);    \
        CHECK_EQ_FLOAT((y_), v_.y, TOLERANCE);    \
        CHECK_EQ_FLOAT((z_), v_.z, TOLERANCE);    \
    } while (0)

// Scalars

TEST(clamp_gives_the_nearer_bound_outside_it) {
    CHECK_EQ_FLOAT(-1.0, cog_clamp(-5.0f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(2.0, cog_clamp(7.5f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_clamp(-0.5f, 0.0f, 1.0f), TOLERANCE);
}

TEST(clamp_gives_the_value_inside_its_bounds) {
    CHECK_EQ_FLOAT(1.5, cog_clamp(1.5f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(-0.25, cog_clamp(-0.25f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_clamp(0.0f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(-1.0, cog_clamp(-1.0f, -1.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(2.0, cog_clamp(2.0f, -1.0f, 2.0f), TOLERANCE);
}

TEST(lerp_interpolates_between_its_ends) {
    CHECK_EQ_FLOAT(2.0, cog_lerp(2.0f, 6.0f, 0.0f), TOLERANCE);
    CHECK_EQ_FLOAT(6.0, cog_lerp(2.0f, 6.0f, 1.0f), TOLERANCE);
    CHECK_EQ_FLOAT(3.0, cog_lerp(2.0f, 6.0f, 0.25f), TOLERANCE);
    CHECK_EQ_FLOAT(-1.0, cog_lerp(-4.0f, 2.0f, 0.5f), TOLERANCE);
}

TEST(lerp_extrapolates_outside_zero_to_one) {
    CHECK_EQ_FLOAT(10.0, cog_lerp(2.0f, 6.0f, 2.0f), TOLERANCE);
    CHECK_EQ_FLOAT(-2.0, cog_lerp(2.0f, 6.0f, -1.0f), TOLERANCE);
}

TEST(deg_to_rad_of_180_is_pi) {
    CHECK_EQ_FLOAT(PI, cog_deg_to_rad(180.0f), TOLERANCE);
    CHECK_EQ_FLOAT(-PI / 2, cog_deg_to_rad(-90.0f), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_deg_to_rad(0.0f), TOLERANCE);
}

TEST(rad_to_deg_of_pi_is_180) {
    CHECK_EQ_FLOAT(180.0, cog_rad_to_deg((float)PI), TOLERANCE);
    CHECK_EQ_FLOAT(-45.0 / PI, cog_rad_to_deg(-0.25f), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_rad_to_deg(0.0f), TOLERANCE);
}

TEST(degrees_and_radians_round_trip) {
    CHECK_EQ_FLOAT(0.5, cog_deg_to_rad(cog_rad_to_deg(0.5f)), TOLERANCE);
    CHECK_EQ_FLOAT(-2.0, cog_deg_to_rad(cog_rad_to_deg(-2.0f)), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_deg_to_rad(cog_rad_to_deg(0.0f)), TOLERANCE);
    CHECK_EQ_FLOAT(1.0, cog_rad_to_deg(cog_deg_to_rad(1.0f)), TOLERANCE);
    CHECK_EQ_FLOAT(-0.75, cog_rad_to_deg(cog_deg_to_rad(-0.75f)), TOLERANCE);
}

// cog_vec2

TEST(vec2_add_sums_each_component) {
    CHECK_VEC2(4.0, -1.0, cog_vec2_add((cog_vec2){1.0f, 2.0f}, (cog_vec2){3.0f, -3.0f}));
    CHECK_VEC2(1.0, 2.0, cog_vec2_add((cog_vec2){1.0f, 2.0f}, (cog_vec2){0.0f, 0.0f}));
}

TEST(vec2_sub_subtracts_each_component) {
    CHECK_VEC2(-2.0, 5.0, cog_vec2_sub((cog_vec2){1.0f, 2.0f}, (cog_vec2){3.0f, -3.0f}));
    CHECK_VEC2(0.0, 0.0, cog_vec2_sub((cog_vec2){1.0f, 2.0f}, (cog_vec2){1.0f, 2.0f}));
}

TEST(vec2_scale_multiplies_each_component) {
    CHECK_VEC2(3.0, -6.0, cog_vec2_scale((cog_vec2){1.0f, -2.0f}, 3.0f));
    CHECK_VEC2(-0.5, 1.0, cog_vec2_scale((cog_vec2){1.0f, -2.0f}, -0.5f));
    CHECK_VEC2(0.0, 0.0, cog_vec2_scale((cog_vec2){1.0f, -2.0f}, 0.0f));
}

TEST(vec2_dot_sums_the_products) {
    CHECK_EQ_FLOAT(-3.0, cog_vec2_dot((cog_vec2){1.0f, 2.0f}, (cog_vec2){3.0f, -3.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(11.0, cog_vec2_dot((cog_vec2){1.0f, 2.0f}, (cog_vec2){3.0f, 4.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_vec2_dot((cog_vec2){1.0f, 0.0f}, (cog_vec2){0.0f, 5.0f}), TOLERANCE);
}

TEST(vec2_length_is_euclidean) {
    CHECK_EQ_FLOAT(5.0, cog_vec2_length((cog_vec2){3.0f, 4.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(5.0, cog_vec2_length((cog_vec2){-3.0f, -4.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_vec2_length((cog_vec2){0.0f, 0.0f}), TOLERANCE);
}

TEST(vec2_normalize_gives_length_one) {
    CHECK_VEC2(0.6, 0.8, cog_vec2_normalize((cog_vec2){3.0f, 4.0f}));
    CHECK_VEC2(-0.6, -0.8, cog_vec2_normalize((cog_vec2){-3.0f, -4.0f}));
    CHECK_EQ_FLOAT(1.0, cog_vec2_length(cog_vec2_normalize((cog_vec2){-7.0f, 0.5f})), TOLERANCE);
}

TEST(vec2_normalize_of_zero_is_zero) {
    CHECK_VEC2(0.0, 0.0, cog_vec2_normalize((cog_vec2){0.0f, 0.0f}));
}

TEST(vec2_lerp_interpolates_and_extrapolates) {
    cog_vec2 a = {1.0f, -2.0f}, b = {3.0f, 2.0f};
    CHECK_VEC2(1.0, -2.0, cog_vec2_lerp(a, b, 0.0f));
    CHECK_VEC2(2.0, 0.0, cog_vec2_lerp(a, b, 0.5f));
    CHECK_VEC2(5.0, 6.0, cog_vec2_lerp(a, b, 2.0f));
    CHECK_VEC2(-1.0, -6.0, cog_vec2_lerp(a, b, -1.0f));
}

TEST(vec2_rotate_turns_counter_clockwise_for_a_positive_angle) {
    CHECK_VEC2(0.0, 1.0, cog_vec2_rotate((cog_vec2){1.0f, 0.0f}, (float)(PI / 2)));
    CHECK_VEC2(-1.0, 0.0, cog_vec2_rotate((cog_vec2){0.0f, 1.0f}, (float)(PI / 2)));
    CHECK_VEC2(0.0, -1.0, cog_vec2_rotate((cog_vec2){1.0f, 0.0f}, (float)(-PI / 2)));
    CHECK_VEC2(2.0, -3.0, cog_vec2_rotate((cog_vec2){2.0f, -3.0f}, 0.0f));
}

// cog_vec3

TEST(vec3_add_sums_each_component) {
    CHECK_VEC3(5.0, -1.0, 3.0,
               cog_vec3_add((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){4.0f, -3.0f, 0.0f}));
}

TEST(vec3_sub_subtracts_each_component) {
    CHECK_VEC3(-3.0, 5.0, 3.0,
               cog_vec3_sub((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){4.0f, -3.0f, 0.0f}));
}

TEST(vec3_scale_multiplies_each_component) {
    CHECK_VEC3(2.0, -4.0, 0.0, cog_vec3_scale((cog_vec3){1.0f, -2.0f, 0.0f}, 2.0f));
    CHECK_VEC3(-1.5, 3.0, 0.0, cog_vec3_scale((cog_vec3){1.0f, -2.0f, 0.0f}, -1.5f));
    CHECK_VEC3(0.0, 0.0, 0.0, cog_vec3_scale((cog_vec3){1.0f, -2.0f, 4.0f}, 0.0f));
}

TEST(vec3_dot_sums_the_products) {
    CHECK_EQ_FLOAT(32.0, cog_vec3_dot((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){4.0f, 5.0f, 6.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(-12.0, cog_vec3_dot((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){-4.0f, 5.0f, -6.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_vec3_dot((cog_vec3){1.0f, 0.0f, 0.0f}, (cog_vec3){0.0f, 1.0f, 0.0f}), TOLERANCE);
}

TEST(vec3_cross_of_x_and_y_is_z) {
    cog_vec3 x = {1.0f, 0.0f, 0.0f}, y = {0.0f, 1.0f, 0.0f}, z = {0.0f, 0.0f, 1.0f};
    CHECK_VEC3(0.0, 0.0, 1.0, cog_vec3_cross(x, y));
    CHECK_VEC3(1.0, 0.0, 0.0, cog_vec3_cross(y, z));
    CHECK_VEC3(0.0, 1.0, 0.0, cog_vec3_cross(z, x));
    CHECK_VEC3(0.0, 0.0, -1.0, cog_vec3_cross(y, x));
}

TEST(vec3_cross_of_general_vectors) {
    CHECK_VEC3(-3.0, 6.0, -3.0,
               cog_vec3_cross((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){4.0f, 5.0f, 6.0f}));
    CHECK_VEC3(0.0, 0.0, 0.0,
               cog_vec3_cross((cog_vec3){1.0f, 2.0f, 3.0f}, (cog_vec3){-2.0f, -4.0f, -6.0f}));
}

TEST(vec3_length_is_euclidean) {
    CHECK_EQ_FLOAT(3.0, cog_vec3_length((cog_vec3){1.0f, 2.0f, 2.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(3.0, cog_vec3_length((cog_vec3){-1.0f, -2.0f, 2.0f}), TOLERANCE);
    CHECK_EQ_FLOAT(0.0, cog_vec3_length((cog_vec3){0.0f, 0.0f, 0.0f}), TOLERANCE);
}

TEST(vec3_normalize_gives_length_one) {
    CHECK_VEC3(1.0 / 3, 2.0 / 3, -2.0 / 3, cog_vec3_normalize((cog_vec3){1.0f, 2.0f, -2.0f}));
    CHECK_VEC3(0.0, -1.0, 0.0, cog_vec3_normalize((cog_vec3){0.0f, -0.25f, 0.0f}));
    CHECK_EQ_FLOAT(1.0, cog_vec3_length(cog_vec3_normalize((cog_vec3){-7.0f, 0.5f, 12.0f})), TOLERANCE);
}

TEST(vec3_normalize_of_zero_is_zero) {
    CHECK_VEC3(0.0, 0.0, 0.0, cog_vec3_normalize((cog_vec3){0.0f, 0.0f, 0.0f}));
}

TEST(vec3_lerp_interpolates_and_extrapolates) {
    cog_vec3 a = {1.0f, -2.0f, 0.0f}, b = {3.0f, 2.0f, -4.0f};
    CHECK_VEC3(1.0, -2.0, 0.0, cog_vec3_lerp(a, b, 0.0f));
    CHECK_VEC3(2.0, 0.0, -2.0, cog_vec3_lerp(a, b, 0.5f));
    CHECK_VEC3(5.0, 6.0, -8.0, cog_vec3_lerp(a, b, 2.0f));
    CHECK_VEC3(-1.0, -6.0, 4.0, cog_vec3_lerp(a, b, -1.0f));
}

// Quaternions and matrices, by the conventions api.md sets: column-major, right-handed with Y up, clip depth 0 to 1.

#define ROTATION_TOLERANCE 1e-5

#define CHECK_VEC3_NEAR(expected, actual)                       \
    do {                                                        \
        cog_vec3 e_ = (expected), a_ = (actual);                \
        CHECK_EQ_FLOAT(e_.x, a_.x, ROTATION_TOLERANCE);         \
        CHECK_EQ_FLOAT(e_.y, a_.y, ROTATION_TOLERANCE);         \
        CHECK_EQ_FLOAT(e_.z, a_.z, ROTATION_TOLERANCE);         \
    } while (0)

#define CHECK_QUAT_NEAR(expected, actual)                       \
    do {                                                        \
        cog_quat e_ = (expected), a_ = (actual);                \
        CHECK_EQ_FLOAT(e_.x, a_.x, ROTATION_TOLERANCE);         \
        CHECK_EQ_FLOAT(e_.y, a_.y, ROTATION_TOLERANCE);         \
        CHECK_EQ_FLOAT(e_.z, a_.z, ROTATION_TOLERANCE);         \
        CHECK_EQ_FLOAT(e_.w, a_.w, ROTATION_TOLERANCE);         \
    } while (0)

#define CHECK_MAT4_NEAR(expected, actual)                       \
    do {                                                        \
        cog_mat4 e_ = (expected), a_ = (actual);                \
        for (int i_ = 0; i_ < 16; i_++)                         \
            CHECK_EQ_FLOAT(e_.m[i_], a_.m[i_], ROTATION_TOLERANCE); \
    } while (0)

static const cog_vec3 X_AXIS = {1.0f, 0.0f, 0.0f};
static const cog_vec3 Y_AXIS = {0.0f, 1.0f, 0.0f};
static const cog_vec3 Z_AXIS = {0.0f, 0.0f, 1.0f};
static const cog_vec3 FORWARD = {0.0f, 0.0f, -1.0f};

// A fixed sequence of pseudo-random numbers, the same on every run and machine.
static float random_float(uint32_t *state, float min, float max) {
    *state = *state * 1664525u + 1013904223u;
    return min + (max - min) * (float)(*state >> 8) / (float)(1u << 24);
}

static cog_quat random_rotation(uint32_t *state) {
    cog_vec3 axis = {random_float(state, -1, 1), random_float(state, -1, 1), random_float(state, -1, 1)};
    return cog_quat_from_axis_angle(axis, random_float(state, (float)-PI, (float)PI));
}

static cog_mat4 random_trs(uint32_t *state) {
    cog_vec3 t = {random_float(state, -5, 5), random_float(state, -5, 5), random_float(state, -5, 5)};
    cog_vec3 s = {random_float(state, 0.5f, 2), random_float(state, 0.5f, 2), random_float(state, 0.5f, 2)};
    return cog_mat4_trs(t, random_rotation(state), s);
}

// Where a point lands in normalized device coordinates: the matrix applied to (p, 1), then divided by w.
static cog_vec3 project(cog_mat4 m, cog_vec3 p) {
    float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    return cog_vec3_scale(cog_mat4_transform_point(m, p), 1.0f / w);
}

// cog_quat

TEST(quat_identity_leaves_a_vector_as_it_is) {
    cog_quat q = cog_quat_identity();
    CHECK_QUAT_NEAR(((cog_quat){0.0f, 0.0f, 0.0f, 1.0f}), q);
    CHECK_VEC3_NEAR(((cog_vec3){1.0f, -2.0f, 3.0f}), cog_quat_rotate(q, (cog_vec3){1.0f, -2.0f, 3.0f}));
}

TEST(quat_from_axis_angle_about_y_by_half_pi_turns_x_into_minus_z) {
    cog_quat q = cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 2));
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, -1.0f}), cog_quat_rotate(q, X_AXIS));
    CHECK_VEC3_NEAR(Y_AXIS, cog_quat_rotate(q, Y_AXIS));
}

TEST(quat_from_axis_angle_turns_counter_clockwise_looking_down_the_axis) {
    CHECK_VEC3_NEAR(Z_AXIS, cog_quat_rotate(cog_quat_from_axis_angle(X_AXIS, (float)(PI / 2)), Y_AXIS));
    CHECK_VEC3_NEAR(Y_AXIS, cog_quat_rotate(cog_quat_from_axis_angle(Z_AXIS, (float)(PI / 2)), X_AXIS));
}

TEST(quat_from_axis_angle_makes_the_axis_unit) {
    CHECK_QUAT_NEAR(cog_quat_from_axis_angle(Y_AXIS, 0.7f),
                    cog_quat_from_axis_angle((cog_vec3){0.0f, 5.0f, 0.0f}, 0.7f));
}

TEST(quat_from_axis_angle_of_a_zero_axis_is_the_identity) {
    CHECK_QUAT_NEAR(cog_quat_identity(), cog_quat_from_axis_angle((cog_vec3){0.0f, 0.0f, 0.0f}, 1.0f));
}

TEST(quat_rotate_and_mat4_from_quat_agree_on_random_rotations) {
    uint32_t state = 1474;
    for (int i = 0; i < 100; i++) {
        cog_quat q = random_rotation(&state);
        cog_vec3 v = {random_float(&state, -3, 3), random_float(&state, -3, 3), random_float(&state, -3, 3)};
        CHECK_VEC3_NEAR(cog_quat_rotate(q, v), cog_mat4_transform_point(cog_mat4_from_quat(q), v));
    }
}

TEST(quat_rotate_and_mat4_from_quat_make_q_unit) {
    cog_quat q = cog_quat_from_axis_angle((cog_vec3){1.0f, 2.0f, -1.0f}, 1.2f);
    cog_quat scaled = {q.x * 3, q.y * 3, q.z * 3, q.w * 3};
    cog_vec3 v = {0.5f, -1.0f, 2.0f};
    CHECK_VEC3_NEAR(cog_quat_rotate(q, v), cog_quat_rotate(scaled, v));
    CHECK_MAT4_NEAR(cog_mat4_from_quat(q), cog_mat4_from_quat(scaled));
}

TEST(quat_rotate_and_mat4_from_quat_of_a_zero_q_leave_a_vector_as_it_is) {
    cog_quat zero = {0.0f, 0.0f, 0.0f, 0.0f};
    cog_vec3 v = {0.5f, -1.0f, 2.0f};
    CHECK_VEC3_NEAR(v, cog_quat_rotate(zero, v));
    CHECK_MAT4_NEAR(cog_mat4_identity(), cog_mat4_from_quat(zero));
}

TEST(quat_mul_rotates_by_b_then_by_a) {
    cog_quat a = cog_quat_from_axis_angle(X_AXIS, (float)(PI / 2));
    cog_quat b = cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 2));
    // b turns +X into -Z, which a turns into +Y; the other way round, +X stays put, then turns into -Z.
    CHECK_VEC3_NEAR(Y_AXIS, cog_quat_rotate(cog_quat_mul(a, b), X_AXIS));
    CHECK_VEC3_NEAR(FORWARD, cog_quat_rotate(cog_quat_mul(b, a), X_AXIS));
    uint32_t state = 1;
    for (int i = 0; i < 100; i++) {
        cog_quat p = random_rotation(&state), q = random_rotation(&state);
        cog_vec3 v = {random_float(&state, -3, 3), random_float(&state, -3, 3), random_float(&state, -3, 3)};
        CHECK_VEC3_NEAR(cog_quat_rotate(p, cog_quat_rotate(q, v)), cog_quat_rotate(cog_quat_mul(p, q), v));
    }
}

TEST(quat_mul_by_the_identity_changes_nothing) {
    cog_quat q = cog_quat_from_axis_angle((cog_vec3){1.0f, 2.0f, 3.0f}, 0.9f);
    CHECK_QUAT_NEAR(q, cog_quat_mul(q, cog_quat_identity()));
    CHECK_QUAT_NEAR(q, cog_quat_mul(cog_quat_identity(), q));
}

TEST(quat_slerp_gives_its_ends_at_zero_and_one) {
    cog_quat a = cog_quat_from_axis_angle(X_AXIS, 0.3f);
    cog_quat b = cog_quat_from_axis_angle((cog_vec3){1.0f, 1.0f, 0.0f}, 1.4f);
    CHECK_QUAT_NEAR(a, cog_quat_slerp(a, b, 0.0f));
    CHECK_QUAT_NEAR(b, cog_quat_slerp(a, b, 1.0f));
}

TEST(quat_slerp_at_half_way_gives_the_half_way_rotation) {
    cog_quat a = cog_quat_identity();
    CHECK_QUAT_NEAR(cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 4)),
                    cog_quat_slerp(a, cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 2)), 0.5f));
    CHECK_QUAT_NEAR(cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 3)),
                    cog_quat_slerp(cog_quat_from_axis_angle(Y_AXIS, 0.0f),
                                   cog_quat_from_axis_angle(Y_AXIS, (float)(2 * PI / 3)), 0.5f));
}

TEST(quat_slerp_takes_the_shorter_way) {
    // Three quarters of a turn one way is a quarter turn the other, so half way is an eighth of a turn back.
    cog_quat b = cog_quat_from_axis_angle(Y_AXIS, (float)(3 * PI / 2));
    cog_quat half = cog_quat_slerp(cog_quat_identity(), b, 0.5f);
    cog_vec3 expected = cog_quat_rotate(cog_quat_from_axis_angle(Y_AXIS, (float)(-PI / 4)), X_AXIS);
    CHECK_VEC3_NEAR(expected, cog_quat_rotate(half, X_AXIS));
}

TEST(quat_slerp_of_nearly_equal_rotations_stays_unit) {
    cog_quat a = cog_quat_from_axis_angle(Z_AXIS, 0.5f), b = cog_quat_from_axis_angle(Z_AXIS, 0.5001f);
    cog_quat q = cog_quat_slerp(a, b, 0.5f);
    CHECK_EQ_FLOAT(1.0, q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, ROTATION_TOLERANCE);
    CHECK_QUAT_NEAR(cog_quat_from_axis_angle(Z_AXIS, 0.50005f), q);
}

TEST(quat_from_euler_pitch_alone_turns_forward_toward_up) {
    CHECK_VEC3_NEAR(Y_AXIS, cog_quat_rotate(cog_quat_from_euler((float)(PI / 2), 0.0f, 0.0f), FORWARD));
}

TEST(quat_from_euler_yaw_alone_turns_forward_toward_minus_x) {
    CHECK_VEC3_NEAR(((cog_vec3){-1.0f, 0.0f, 0.0f}),
                    cog_quat_rotate(cog_quat_from_euler(0.0f, (float)(PI / 2), 0.0f), FORWARD));
}

TEST(quat_from_euler_rolls_about_the_turned_forward_axis) {
    CHECK_VEC3_NEAR(Z_AXIS, cog_quat_rotate(cog_quat_from_euler(0.0f, (float)(PI / 2), (float)(PI / 2)), Y_AXIS));
}

TEST(quat_from_euler_is_yaw_then_pitch_then_roll) {
    float pitch = 0.4f, yaw = -1.1f, roll = 2.3f;
    cog_quat expected = cog_quat_mul(cog_quat_mul(cog_quat_from_axis_angle(Y_AXIS, yaw),
                                                  cog_quat_from_axis_angle(X_AXIS, pitch)),
                                     cog_quat_from_axis_angle(Z_AXIS, roll));
    CHECK_QUAT_NEAR(expected, cog_quat_from_euler(pitch, yaw, roll));
}

// cog_mat4

TEST(mat4_identity_is_ones_on_the_diagonal) {
    cog_mat4 m = cog_mat4_identity();
    for (int column = 0; column < 4; column++)
        for (int row = 0; row < 4; row++)
            CHECK_EQ_FLOAT(column == row ? 1.0 : 0.0, m.m[column * 4 + row], TOLERANCE);
}

TEST(mat4_translate_and_scale_are_column_major) {
    cog_mat4 t = cog_mat4_translate((cog_vec3){1.0f, 2.0f, 3.0f});
    CHECK_EQ_FLOAT(1.0, t.m[12], TOLERANCE);
    CHECK_EQ_FLOAT(2.0, t.m[13], TOLERANCE);
    CHECK_EQ_FLOAT(3.0, t.m[14], TOLERANCE);
    CHECK_VEC3(2.0, 1.0, 4.0, cog_mat4_transform_point(t, (cog_vec3){1.0f, -1.0f, 1.0f}));
    CHECK_VEC3(2.0, -3.0, 8.0,
               cog_mat4_transform_point(cog_mat4_scale((cog_vec3){2.0f, 3.0f, 4.0f}), (cog_vec3){1.0f, -1.0f, 2.0f}));
}

TEST(mat4_mul_transforms_by_b_then_by_a) {
    cog_mat4 t = cog_mat4_translate((cog_vec3){1.0f, 2.0f, 3.0f});
    cog_mat4 s = cog_mat4_scale((cog_vec3){2.0f, 2.0f, 2.0f});
    cog_vec3 p = {1.0f, 1.0f, 1.0f};
    CHECK_VEC3(3.0, 4.0, 5.0, cog_mat4_transform_point(cog_mat4_mul(t, s), p));
    CHECK_VEC3(4.0, 6.0, 8.0, cog_mat4_transform_point(cog_mat4_mul(s, t), p));
    CHECK_MAT4_NEAR(t, cog_mat4_mul(t, cog_mat4_identity()));
    CHECK_MAT4_NEAR(t, cog_mat4_mul(cog_mat4_identity(), t));
}

TEST(mat4_invert_times_m_is_the_identity_for_random_trs_matrices) {
    uint32_t state = 42;
    for (int i = 0; i < 100; i++) {
        cog_mat4 m = random_trs(&state);
        CHECK_MAT4_NEAR(cog_mat4_identity(), cog_mat4_mul(cog_mat4_invert(m), m));
        CHECK_MAT4_NEAR(cog_mat4_identity(), cog_mat4_mul(m, cog_mat4_invert(m)));
    }
}

TEST(mat4_invert_of_a_projection_undoes_it) {
    cog_mat4 m = cog_mat4_perspective(1.0f, 1.5f, 0.1f, 100.0f);
    CHECK_MAT4_NEAR(cog_mat4_identity(), cog_mat4_mul(cog_mat4_invert(m), m));
}

TEST(mat4_invert_of_a_singular_matrix_is_zeros) {
    cog_mat4 zero = {{0.0f}};
    CHECK_MAT4_NEAR(zero, cog_mat4_invert(cog_mat4_scale((cog_vec3){1.0f, 0.0f, 1.0f})));
    cog_mat4 repeated = {{1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 9, 1, 2, 3}};   // its first and third columns are equal
    CHECK_MAT4_NEAR(zero, cog_mat4_invert(repeated));
    CHECK_MAT4_NEAR(zero, cog_mat4_invert(zero));
}

TEST(mat4_trs_is_translate_times_rotate_times_scale) {
    uint32_t state = 7;
    for (int i = 0; i < 100; i++) {
        cog_vec3 t = {random_float(&state, -5, 5), random_float(&state, -5, 5), random_float(&state, -5, 5)};
        cog_vec3 s = {random_float(&state, -2, 2), random_float(&state, -2, 2), random_float(&state, -2, 2)};
        cog_quat r = random_rotation(&state);
        cog_mat4 expected = cog_mat4_mul(cog_mat4_translate(t), cog_mat4_mul(cog_mat4_from_quat(r), cog_mat4_scale(s)));
        CHECK_MAT4_NEAR(expected, cog_mat4_trs(t, r, s));
    }
}

TEST(mat4_perspective_puts_the_near_plane_at_depth_zero_and_the_far_at_one) {
    cog_mat4 m = cog_mat4_perspective((float)(PI / 2), 2.0f, 0.5f, 50.0f);
    CHECK_EQ_FLOAT(0.0, project(m, (cog_vec3){0.0f, 0.0f, -0.5f}).z, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(0.0, project(m, (cog_vec3){0.3f, -0.2f, -0.5f}).z, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(1.0, project(m, (cog_vec3){0.0f, 0.0f, -50.0f}).z, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(1.0, project(m, (cog_vec3){10.0f, 20.0f, -50.0f}).z, ROTATION_TOLERANCE);
}

TEST(mat4_perspective_looks_down_minus_z_with_fov_y_vertical) {
    // fov_y of a right angle reaches y = -z at the top edge; aspect 2 reaches x = -2z at the right.
    cog_mat4 m = cog_mat4_perspective((float)(PI / 2), 2.0f, 0.5f, 50.0f);
    CHECK_EQ_FLOAT(1.0, project(m, (cog_vec3){0.0f, 3.0f, -3.0f}).y, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(-1.0, project(m, (cog_vec3){0.0f, -3.0f, -3.0f}).y, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(1.0, project(m, (cog_vec3){6.0f, 0.0f, -3.0f}).x, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(-1.0, project(m, (cog_vec3){-6.0f, 0.0f, -3.0f}).x, ROTATION_TOLERANCE);
    float w = m.m[11] * -3.0f + m.m[15];
    CHECK(w > 0.0f);
}

TEST(mat4_ortho_puts_the_near_plane_at_depth_zero_and_the_far_at_one) {
    cog_mat4 m = cog_mat4_ortho(-4.0f, 2.0f, -1.0f, 3.0f, 0.5f, 50.0f);
    CHECK_EQ_FLOAT(0.0, project(m, (cog_vec3){1.0f, 2.0f, -0.5f}).z, ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(1.0, project(m, (cog_vec3){-3.0f, 0.0f, -50.0f}).z, ROTATION_TOLERANCE);
}

TEST(mat4_ortho_maps_its_box_onto_clip_space) {
    cog_mat4 m = cog_mat4_ortho(-4.0f, 2.0f, -1.0f, 3.0f, 0.5f, 50.0f);
    CHECK_VEC3_NEAR(((cog_vec3){-1.0f, -1.0f, 0.0f}), project(m, (cog_vec3){-4.0f, -1.0f, -0.5f}));
    CHECK_VEC3_NEAR(((cog_vec3){1.0f, 1.0f, 1.0f}), project(m, (cog_vec3){2.0f, 3.0f, -50.0f}));
}

TEST(mat4_look_at_takes_eye_to_the_origin_and_target_onto_minus_z) {
    cog_vec3 eye = {3.0f, 4.0f, 5.0f}, target = {-1.0f, 2.0f, 0.5f}, up = {0.0f, 1.0f, 0.0f};
    cog_mat4 view = cog_mat4_look_at(eye, target, up);
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, 0.0f}), cog_mat4_transform_point(view, eye));
    float distance = cog_vec3_length(cog_vec3_sub(target, eye));
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, -distance}), cog_mat4_transform_point(view, target));
    cog_vec3 above = cog_mat4_transform_direction(view, up);
    CHECK(above.y > 0.0f);
    CHECK_EQ_FLOAT(0.0, above.x, ROTATION_TOLERANCE);
}

TEST(mat4_look_at_along_up_falls_back_to_another_up) {
    cog_mat4 view = cog_mat4_look_at((cog_vec3){0.0f, 10.0f, 0.0f}, (cog_vec3){0.0f, 0.0f, 0.0f}, Y_AXIS);
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, -10.0f}), cog_mat4_transform_point(view, (cog_vec3){0.0f, 0.0f, 0.0f}));
    CHECK_EQ_FLOAT(1.0, cog_vec3_length(cog_mat4_transform_direction(view, X_AXIS)), ROTATION_TOLERANCE);
    CHECK_EQ_FLOAT(1.0, cog_vec3_length(cog_mat4_transform_direction(view, Z_AXIS)), ROTATION_TOLERANCE);
}

TEST(mat4_transform_point_applies_translation_without_dividing_by_w) {
    cog_mat4 m = cog_mat4_translate((cog_vec3){1.0f, 2.0f, 3.0f});
    m.m[15] = 2.0f;
    CHECK_VEC3(2.0, 3.0, 4.0, cog_mat4_transform_point(m, (cog_vec3){1.0f, 1.0f, 1.0f}));
}

TEST(mat4_transform_direction_ignores_translation) {
    cog_mat4 m = cog_mat4_trs((cog_vec3){5.0f, -6.0f, 7.0f}, cog_quat_from_axis_angle(Y_AXIS, (float)(PI / 2)),
                              (cog_vec3){2.0f, 2.0f, 2.0f});
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, -2.0f}), cog_mat4_transform_direction(m, X_AXIS));
    CHECK_VEC3_NEAR(((cog_vec3){0.0f, 0.0f, 0.0f}),
                    cog_mat4_transform_direction(cog_mat4_translate((cog_vec3){1.0f, 2.0f, 3.0f}), (cog_vec3){0, 0, 0}));
}
