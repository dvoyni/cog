// Easings: every built-in curve at its ends and its quarters against Go's mux, Quad In through a tween, a game's curve
// registered and used, and logged refusals. The game's curves are kept for the whole process, so each test registers
// at numbers of its own.

#include "test.h"

#include "cog.h"

// Each built-in easing at a quarter, a half and three quarters of a span from 0 to 1, as Go's mux's easing_test.go has
// them at 6986f91c, computed there from easings.net's formulas apart from mux.
static const float penner_reference[][3] = {
    [COG_EASE_LINEAR] = {0.25f, 0.5f, 0.75f},
    [COG_EASE_QUAD_IN] = {0.0625f, 0.25f, 0.5625f},
    [COG_EASE_QUAD_OUT] = {0.4375f, 0.75f, 0.9375f},
    [COG_EASE_QUAD_IN_OUT] = {0.125f, 0.5f, 0.875f},
    [COG_EASE_CUBIC_IN] = {0.015625f, 0.125f, 0.421875f},
    [COG_EASE_CUBIC_OUT] = {0.578125f, 0.875f, 0.984375f},
    [COG_EASE_CUBIC_IN_OUT] = {0.0625f, 0.5f, 0.9375f},
    [COG_EASE_QUART_IN] = {0.00390625f, 0.0625f, 0.3164062f},
    [COG_EASE_QUART_OUT] = {0.6835938f, 0.9375f, 0.9960938f},
    [COG_EASE_QUART_IN_OUT] = {0.03125f, 0.5f, 0.96875f},
    [COG_EASE_QUINT_IN] = {0.0009765625f, 0.03125f, 0.2373047f},
    [COG_EASE_QUINT_OUT] = {0.7626953f, 0.96875f, 0.9990234f},
    [COG_EASE_QUINT_IN_OUT] = {0.015625f, 0.5f, 0.984375f},
    [COG_EASE_SINE_IN] = {0.07612047f, 0.2928932f, 0.6173166f},
    [COG_EASE_SINE_OUT] = {0.3826834f, 0.7071068f, 0.9238795f},
    [COG_EASE_SINE_IN_OUT] = {0.1464466f, 0.5f, 0.8535534f},
    [COG_EASE_EXPO_IN] = {0.005524272f, 0.03125f, 0.1767767f},
    [COG_EASE_EXPO_OUT] = {0.8232233f, 0.96875f, 0.9944757f},
    [COG_EASE_EXPO_IN_OUT] = {0.015625f, 0.5f, 0.984375f},
    [COG_EASE_CIRC_IN] = {0.03175416f, 0.1339746f, 0.3385622f},
    [COG_EASE_CIRC_OUT] = {0.6614378f, 0.8660254f, 0.9682458f},
    [COG_EASE_CIRC_IN_OUT] = {0.0669873f, 0.5f, 0.9330127f},
    [COG_EASE_BACK_IN] = {-0.06413656f, -0.0876975f, 0.1825903f},
    [COG_EASE_BACK_OUT] = {0.8174097f, 1.087697f, 1.064137f},
    [COG_EASE_BACK_IN_OUT] = {-0.09968184f, 0.5f, 1.099682f},
    [COG_EASE_ELASTIC_IN] = {-0.005524272f, -0.015625f, 0.08838835f},
    [COG_EASE_ELASTIC_OUT] = {0.9116117f, 1.015625f, 1.005524f},
    [COG_EASE_ELASTIC_IN_OUT] = {0.01196944f, 0.5f, 0.9880306f},
    [COG_EASE_BOUNCE_IN] = {0.02734375f, 0.234375f, 0.5273438f},
    [COG_EASE_BOUNCE_OUT] = {0.4726562f, 0.765625f, 0.9726562f},
    [COG_EASE_BOUNCE_IN_OUT] = {0.1171875f, 0.5f, 0.8828125f},
};

TEST(every_built_in_curve_starts_at_0_ends_at_1_and_follows_penner_between) {
    CHECK_EQ_UINT(COG_EASE_BOUNCE_IN_OUT + 1, sizeof penner_reference / sizeof *penner_reference);
    uint64_t value = tween_api->path("value");
    for (uint16_t easing = 0; easing <= COG_EASE_BOUNCE_IN_OUT; easing++) {
        cog_timeline timeline = tween_api->timeline_create();
        tween_api->f32(timeline, value, nullptr, 0, 0, 1, 0, 1, easing);
        CHECK(tween_api->get_float(timeline, value, nullptr, 0, 42) == 0);
        for (int quarter = 0; quarter < 3; quarter++) {
            tween_api->timeline_step(timeline, 0.25);
            CHECK_EQ_FLOAT(penner_reference[easing][quarter], tween_api->get_float(timeline, value, nullptr, 0, 42),
                           1e-6);
        }
        tween_api->timeline_step(timeline, 0.25);
        CHECK(tween_api->get_float(timeline, value, nullptr, 0, 42) == 1);
        tween_api->timeline_destroy(timeline);
    }
}

TEST(a_tween_eased_by_quad_in_reads_a_quarter_of_the_way_at_its_midpoint) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 2, 6, 0, 1, COG_EASE_QUAD_IN);
    tween_api->timeline_step(timeline, 0.5);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 3);
    tween_api->timeline_destroy(timeline);
}

TEST(a_hold_is_exact_under_any_easing) {
    uint64_t value = tween_api->path("value");
    for (uint16_t easing = 0; easing <= COG_EASE_BOUNCE_IN_OUT; easing++) {
        cog_timeline timeline = tween_api->timeline_create();
        tween_api->f32(timeline, value, nullptr, 0, 0.1f, 0.1f, 0, 1, easing);
        for (int quarter = 0; quarter < 4; quarter++) {
            tween_api->timeline_step(timeline, 0.25);
            CHECK(tween_api->get_float(timeline, value, nullptr, 0, 42) == 0.1f);
        }
        tween_api->timeline_destroy(timeline);
    }
}

static float jump_halfway(float t) {
    return t < 0.5f ? 0 : 1;
}

static float jump_at_start(float) {
    return 1;
}

TEST(a_registered_curve_eases_a_tween) {
    tween_api->register_easing(256, jump_halfway);
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 2, 6, 0, 1, 256);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 2);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 6);
    tween_api->timeline_destroy(timeline);
}

TEST(curves_register_at_numbers_of_their_own_in_any_order) {
    tween_api->register_easing(1000, jump_at_start);
    tween_api->register_easing(999, jump_halfway);
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t first = tween_api->path("first"), second = tween_api->path("second");
    tween_api->f32(timeline, first, nullptr, 0, 2, 6, 0, 1, 1000);
    tween_api->f32(timeline, second, nullptr, 0, 2, 6, 0, 1, 999);
    tween_api->timeline_step(timeline, 0.25);
    CHECK(tween_api->get_float(timeline, first, nullptr, 0, 42) == 6);
    CHECK(tween_api->get_float(timeline, second, nullptr, 0, 42) == 2);
    tween_api->timeline_destroy(timeline);
}

TEST(registering_below_256_twice_or_null_does_nothing_and_logs) {
    EXPECT_ERROR("tween_api->register_easing: easing 255 is below 256, which are cog's");
    tween_api->register_easing(255, jump_at_start);
    EXPECT_ERROR("tween_api->register_easing: easing 0 is below 256, which are cog's");
    tween_api->register_easing(COG_EASE_LINEAR, jump_at_start);
    tween_api->register_easing(257, jump_halfway);
    EXPECT_ERROR("tween_api->register_easing: easing 257 is registered already");
    tween_api->register_easing(257, jump_at_start);
    EXPECT_ERROR("tween_api->register_easing: easing 258 is given a NULL curve");
    tween_api->register_easing(258, nullptr);

    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    tween_api->f32(timeline, health, nullptr, 0, 2, 6, 0, 1, COG_EASE_LINEAR); // Linear is still cog's
    tween_api->f32(timeline, health, nullptr, 0, 2, 6, 1, 1, 257);             // the first curve kept
    tween_api->timeline_step(timeline, 0.5);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 4);
    tween_api->timeline_step(timeline, 0.75);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 2);
    EXPECT_ERROR("tween_api->f32: easing 258 has no curve");
    tween_api->f32(timeline, health, nullptr, 0, 2, 6, 0, 1, 258);
    tween_api->timeline_destroy(timeline);
}

TEST(a_tween_naming_a_number_with_nothing_registered_schedules_nothing_and_logs) {
    cog_timeline timeline = tween_api->timeline_create();
    uint64_t health = tween_api->path("health");
    EXPECT_ERROR("tween_api->f32: easing 300 has no curve");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0, 1, 300);
    EXPECT_ERROR("tween_api->f32: easing 31 has no curve");
    tween_api->f32(timeline, health, nullptr, 0, 0, 10, 0, 1, 31);
    CHECK(tween_api->get_float(timeline, health, nullptr, 0, 42) == 42);
    tween_api->timeline_destroy(timeline);
}
