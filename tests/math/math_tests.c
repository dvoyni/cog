// math's tests: cog_math.h alone, without cog.h, against hand-worked values.

#include "cog_math.h"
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
