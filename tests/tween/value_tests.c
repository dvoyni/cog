// The other value types read back: vectors lerped component by component, a colour in linear space and read back in
// sRGB, a quaternion slerped the shorter way round, each type's overlapping overrides blended by the weights floats
// blend by, and an address keeping its overrides' type. Every time is a sum of halves and quarters.

#include "test.h"

#include "cog.h"

#include <math.h>

static bool vec4_equal(cog_vec4 a, cog_vec4 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

static bool color_equal(cog_color a, cog_color b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static bool quat_equal(cog_quat a, cog_quat b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

// Whether a and b are one rotation, either sign, within 1e-6.
static bool same_rotation(cog_quat a, cog_quat b) {
    return fabsf(fabsf(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) - 1) < 1e-6f;
}

static float quat_length(cog_quat q) {
    return sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
}

// A linear channel as an sRGB byte.
static uint8_t srgb(double linear) {
    return (uint8_t)round(255 * (1.055 * pow(linear, 1 / 2.4) - 0.055));
}

TEST(vector_tweens_read_their_ends_exactly_and_lerp_each_component) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t at = tween_api->path("at"), size = tween_api->path("size"), corner = tween_api->path("corner");
    tween_api->vec2(timeline, at, nullptr, 0, (cog_vec2){0.1f, -3}, (cog_vec2){10.3f, 5}, 0, 1, COG_EASE_LINEAR);
    tween_api->vec3(timeline, size, nullptr, 0, (cog_vec3){0.1f, 2, -4}, (cog_vec3){4.7f, 6, 8}, 0, 1, COG_EASE_LINEAR);
    tween_api->vec4(timeline, corner, nullptr, 0, (cog_vec4){0.1f, 2, 4, -8}, (cog_vec4){8.9f, 6, 0, 8}, 0, 1,
                   COG_EASE_LINEAR);
    cog_vec2 two = tween_api->get_vec2(timeline, at, nullptr, 0, (cog_vec2){42, 42});
    cog_vec3 three = tween_api->get_vec3(timeline, size, nullptr, 0, (cog_vec3){42, 42, 42});
    cog_vec4 four = tween_api->get_vec4(timeline, corner, nullptr, 0, (cog_vec4){42, 42, 42, 42});
    CHECK(two.x == 0.1f && two.y == -3);
    CHECK(three.x == 0.1f && three.y == 2 && three.z == -4);
    CHECK(vec4_equal(four, (cog_vec4){0.1f, 2, 4, -8}));
    tween_api->timeline_step(timeline, 0.5);
    two = tween_api->get_vec2(timeline, at, nullptr, 0, (cog_vec2){42, 42});
    three = tween_api->get_vec3(timeline, size, nullptr, 0, (cog_vec3){42, 42, 42});
    four = tween_api->get_vec4(timeline, corner, nullptr, 0, (cog_vec4){42, 42, 42, 42});
    CHECK(two.x == (float)(((double)0.1f + 10.3f) / 2) && two.y == 1);
    CHECK(three.x == (float)(((double)0.1f + 4.7f) / 2) && three.y == 4 && three.z == 2);
    CHECK(vec4_equal(four, (cog_vec4){(float)(((double)0.1f + 8.9f) / 2), 4, 2, 0}));
    tween_api->timeline_step(timeline, 0.5);
    two = tween_api->get_vec2(timeline, at, nullptr, 0, (cog_vec2){42, 42});
    three = tween_api->get_vec3(timeline, size, nullptr, 0, (cog_vec3){42, 42, 42});
    four = tween_api->get_vec4(timeline, corner, nullptr, 0, (cog_vec4){42, 42, 42, 42});
    CHECK(two.x == 10.3f && two.y == 5);
    CHECK(three.x == 4.7f && three.y == 6 && three.z == 8);
    CHECK(vec4_equal(four, (cog_vec4){8.9f, 6, 0, 8}));
    tween_api->timeline_step(timeline, 0.25); // left: the model's values
    two = tween_api->get_vec2(timeline, at, nullptr, 0, (cog_vec2){42, 43});
    CHECK(two.x == 42 && two.y == 43);
    tween_api->timeline_destroy(timeline);
}

TEST(a_colour_lerps_in_linear_space_its_alpha_linearly_and_reads_back_in_srgb) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t tint = tween_api->path("tint");
    cog_color black = {0, 0, 0, 0}, white = {255, 255, 255, 200};
    tween_api->color(timeline, tint, nullptr, 0, black, white, 0, 1, COG_EASE_LINEAR);
    CHECK(color_equal(tween_api->get_color(timeline, tint, nullptr, 0, (cog_color){1, 2, 3, 4}), black));
    tween_api->timeline_step(timeline, 0.5);
    cog_color middle = tween_api->get_color(timeline, tint, nullptr, 0, (cog_color){1, 2, 3, 4});
    CHECK_EQ_UINT(srgb(0.5), middle.r); // 188, not 128
    CHECK(middle.r != 128 && middle.g == middle.r && middle.b == middle.r);
    CHECK_EQ_UINT(100, middle.a);
    tween_api->timeline_step(timeline, 0.5);
    CHECK(color_equal(tween_api->get_color(timeline, tint, nullptr, 0, (cog_color){1, 2, 3, 4}), white));
    tween_api->timeline_destroy(timeline);
}

TEST(a_colour_hold_reads_every_channel_value_exactly_under_any_easing) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t tints = tween_api->path("tints[]");
    for (uint64_t value = 0; value < 256; value++) {
        uint8_t channel = (uint8_t)value;
        cog_color color = {channel, (uint8_t)(255 - channel), channel, channel};
        tween_api->color(timeline, tints, &value, 1, color, color, 0, 1, COG_EASE_ELASTIC_IN_OUT);
    }
    tween_api->timeline_step(timeline, 0.25);
    for (uint64_t value = 0; value < 256; value++) {
        uint8_t channel = (uint8_t)value;
        cog_color color = {channel, (uint8_t)(255 - channel), channel, channel};
        CHECK(color_equal(tween_api->get_color(timeline, tints, &value, 1, (cog_color){}), color));
    }
    tween_api->timeline_destroy(timeline);
}

TEST(a_colour_overshooting_its_ends_reads_clamped) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t tint = tween_api->path("tint");
    tween_api->color(timeline, tint, nullptr, 0, (cog_color){0, 0, 0, 0}, (cog_color){255, 255, 255, 255}, 0, 1,
                    COG_EASE_BACK_IN);
    tween_api->timeline_step(timeline, 0.25); // Back dips below 0 early on
    CHECK(color_equal(tween_api->get_color(timeline, tint, nullptr, 0, (cog_color){}), (cog_color){0, 0, 0, 0}));
    tween_api->timeline_destroy(timeline);
}

TEST(a_quaternion_tween_reads_its_ends_exactly_and_slerps_between) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t turn = tween_api->path("turn");
    cog_quat from = cog_quat_identity(), to = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 1.5f);
    tween_api->quat(timeline, turn, nullptr, 0, from, to, 0, 1, COG_EASE_LINEAR);
    CHECK(quat_equal(tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){}), from));
    tween_api->timeline_step(timeline, 0.5);
    cog_quat middle = tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){});
    CHECK(same_rotation(middle, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.75f)));
    CHECK_EQ_FLOAT(1, quat_length(middle), 1e-6);
    tween_api->timeline_step(timeline, 0.5);
    CHECK(quat_equal(tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){}), to));
    tween_api->timeline_destroy(timeline);
}

TEST(a_quaternion_tween_takes_the_shorter_way_round) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t turn = tween_api->path("turn");
    // A quarter turn about z, given with its sign flipped: the same rotation, the long way round as written.
    cog_quat quarter = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 1.5707963f);
    cog_quat flipped = {-quarter.x, -quarter.y, -quarter.z, -quarter.w};
    tween_api->quat(timeline, turn, nullptr, 0, cog_quat_identity(), flipped, 0, 1, COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 0.5);
    cog_quat middle = tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){});
    CHECK(same_rotation(middle, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.78539816f))); // an eighth, not 3/8
    CHECK(same_rotation(middle, cog_quat_slerp(cog_quat_identity(), flipped, 0.5f)));
    tween_api->timeline_destroy(timeline);
}

TEST(a_quaternion_hold_a_hair_from_unit_reads_exactly_under_any_easing) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t turn = tween_api->path("turn");
    cog_quat held = {0, 0, 0.7071f, 0.7071f}; // as a game might write a quarter turn by hand
    tween_api->quat(timeline, turn, nullptr, 0, held, held, 0, 1, COG_EASE_ELASTIC_IN_OUT);
    for (int step = 0; step < 4; step++) {
        tween_api->timeline_step(timeline, 0.25);
        CHECK(quat_equal(tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){}), held));
    }
    tween_api->timeline_destroy(timeline);
}

TEST(overlapping_quaternion_tweens_blend_by_slerp_to_a_unit_quaternion) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t turn = tween_api->path("turn");
    cog_vec3 z = {0, 0, 1};
    tween_api->quat(timeline, turn, nullptr, 0, cog_quat_identity(), cog_quat_from_axis_angle(z, 1), 0, 2,
                   COG_EASE_LINEAR);
    tween_api->quat(timeline, turn, nullptr, 0, cog_quat_from_axis_angle(z, 2), cog_quat_from_axis_angle(z, 3), 1, 2,
                   COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 1.5); // at 0.75 and at 2.25 radians, each weighing 0.5: halfway between
    cog_quat blended = tween_api->get_quat(timeline, turn, nullptr, 0, (cog_quat){});
    CHECK(same_rotation(blended, cog_quat_from_axis_angle(z, 1.5f)));
    CHECK_EQ_FLOAT(1, quat_length(blended), 1e-6);
    tween_api->timeline_destroy(timeline);
}

// Go's three overlapping overrides, as address_tests.c reads them for floats, on a vector of each type and on a float,
// each component scaled: every component reads as the float does, scaled alike.
TEST(overlapping_vector_tweens_blend_by_the_weights_floats_blend_by) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health"), at = tween_api->path("at"), size = tween_api->path("size"),
             corner = tween_api->path("corner");
    static const struct {
        float from, to;
        double start, length;
        uint16_t easing;
    } overrides[] = {{0, 8, 0, 4, COG_EASE_LINEAR}, {0, 16, 0.75, 1, COG_EASE_QUAD_IN}, {20, 20, 0.5, 1, COG_EASE_LINEAR}};
    for (int i = 0; i < 3; i++) {
        float from = overrides[i].from, to = overrides[i].to;
        double start = overrides[i].start, length = overrides[i].length;
        uint16_t easing = overrides[i].easing;
        tween_api->f32(timeline, health, nullptr, 0, from, to, start, length, easing);
        tween_api->vec2(timeline, at, nullptr, 0, (cog_vec2){from, -from}, (cog_vec2){to, -to}, start, length, easing);
        tween_api->vec3(timeline, size, nullptr, 0, (cog_vec3){from, 2 * from, -from}, (cog_vec3){to, 2 * to, -to},
                       start, length, easing);
        tween_api->vec4(timeline, corner, nullptr, 0, (cog_vec4){from, 2 * from, -from, 4 * from},
                       (cog_vec4){to, 2 * to, -to, 4 * to}, start, length, easing);
    }
    for (int step = 0; step < 3; step++) {
        tween_api->timeline_step(timeline, step ? 0.75 : 1);
        float value = tween_api->get_float(timeline, health, nullptr, 0, 42);
        cog_vec2 two = tween_api->get_vec2(timeline, at, nullptr, 0, (cog_vec2){});
        cog_vec3 three = tween_api->get_vec3(timeline, size, nullptr, 0, (cog_vec3){});
        cog_vec4 four = tween_api->get_vec4(timeline, corner, nullptr, 0, (cog_vec4){});
        CHECK(two.x == value && two.y == -value);
        CHECK(three.x == value && three.y == 2 * value && three.z == -value);
        CHECK(vec4_equal(four, (cog_vec4){value, 2 * value, -value, 4 * value}));
    }
    tween_api->timeline_destroy(timeline);
}

TEST(overlapping_colour_tweens_blend_by_the_weights_floats_blend_by_in_linear_space) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t tint = tween_api->path("tint");
    tween_api->color(timeline, tint, nullptr, 0, (cog_color){0, 0, 0, 0}, (cog_color){255, 255, 255, 200}, 0, 2,
                    COG_EASE_LINEAR);
    tween_api->color(timeline, tint, nullptr, 0, (cog_color){255, 0, 255, 100}, (cog_color){255, 0, 255, 100}, 1, 2,
                    COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 1.5); // linear 0.75 and alpha 150, each weighing 0.5, with the hold's 1 or 0 and 100
    cog_color blended = tween_api->get_color(timeline, tint, nullptr, 0, (cog_color){});
    CHECK_EQ_UINT(srgb(0.875), blended.r);
    CHECK_EQ_UINT(srgb(0.375), blended.g);
    CHECK_EQ_UINT(srgb(0.875), blended.b);
    CHECK_EQ_UINT(125, blended.a);
    tween_api->timeline_destroy(timeline);
}

TEST(an_override_or_a_read_of_another_type_does_nothing_and_logs) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t units = tween_api->path("units[].position");
    uint64_t unit[] = {7};
    tween_api->f32(timeline, units, unit, 1, 0, 10, 0, 1, COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->vec2: the address has float overrides");
    tween_api->vec2(timeline, units, unit, 1, (cog_vec2){0, 0}, (cog_vec2){4, 8}, 0, 1, COG_EASE_LINEAR);
    tween_api->timeline_step(timeline, 0.5);
    EXPECT_ERROR("tween_api->get_vec2: the address has float overrides");
    cog_vec2 read = tween_api->get_vec2(timeline, units, unit, 1, (cog_vec2){42, 43});
    CHECK(read.x == 42 && read.y == 43);
    CHECK(tween_api->get_float(timeline, units, unit, 1, 42) == 5); // the float tween alone, unharmed
    tween_api->quat(timeline, tween_api->path("turn"), nullptr, 0, cog_quat_identity(), cog_quat_identity(), 0, 1,
                   COG_EASE_LINEAR);
    EXPECT_ERROR("tween_api->get_float: the address has quat overrides");
    CHECK(tween_api->get_float(timeline, tween_api->path("turn"), nullptr, 0, 42) == 42);
    EXPECT_ERROR("tween_api->color: the address has quat overrides");
    tween_api->color(timeline, tween_api->path("turn"), nullptr, 0, (cog_color){}, (cog_color){}, 0, 1, COG_EASE_LINEAR);
    tween_api->timeline_destroy(timeline);
}

TEST(no_timeline_reads_the_model_for_every_type) {
    cog_timeline none = {};
    uint64_t path = tween_api->path("value");
    CHECK(tween_api->get_vec2(none, path, nullptr, 0, (cog_vec2){1, 2}).y == 2);
    CHECK(tween_api->get_vec3(none, path, nullptr, 0, (cog_vec3){1, 2, 3}).z == 3);
    CHECK(tween_api->get_vec4(none, path, nullptr, 0, (cog_vec4){1, 2, 3, 4}).w == 4);
    CHECK(tween_api->get_color(none, path, nullptr, 0, (cog_color){1, 2, 3, 4}).a == 4);
    CHECK(tween_api->get_quat(none, path, nullptr, 0, (cog_quat){1, 2, 3, 4}).w == 4);
}
