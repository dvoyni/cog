// PCG32.

#include "test.h"

#include "cog.h"

TEST(a_seed_gives_the_recorded_first_ten_numbers) {
    // PCG's pcg32-demo prints the first six for its seed 42 and stream 54, which every seed selects here.
    static const uint32_t recorded[10] = {0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b,
                                          0xcbed606e, 0xbfc6a3ad, 0x812fff6d, 0xe61f305a, 0xf9384b90};
    cog_rng rng = core_api->rng_seed(42);
    for (int i = 0; i < 10; i++) CHECK_EQ_UINT(recorded[i], core_api->rng_u32(&rng));
}

TEST(different_seeds_give_different_numbers) {
    cog_rng a = core_api->rng_seed(1), b = core_api->rng_seed(2);
    CHECK(core_api->rng_u32(&a) != core_api->rng_u32(&b));
}

TEST(a_million_floats_stay_in_zero_to_one_and_reach_both_halves) {
    cog_rng rng = core_api->rng_seed(7);
    int low = 0;
    for (int i = 0; i < 1000000; i++) {
        float f = core_api->rng_float(&rng);
        CHECK(f >= 0.0f && f < 1.0f);
        if (f < 0.5f) low++;
    }
    CHECK(low > 490000 && low < 510000);
}

TEST(a_range_gives_every_value_from_min_to_max_and_no_other) {
    cog_rng rng = core_api->rng_seed(3);
    int seen[5] = {};
    for (int i = 0; i < 10000; i++) {
        int32_t v = core_api->rng_range(&rng, -2, 2);
        CHECK(v >= -2 && v <= 2);
        seen[v + 2]++;
    }
    for (int v = 0; v < 5; v++) CHECK(seen[v] > 1800 && seen[v] < 2200);
}

TEST(a_range_of_one_value_gives_it) {
    cog_rng rng = core_api->rng_seed(3);
    for (int i = 0; i < 100; i++) CHECK_EQ_INT(5, core_api->rng_range(&rng, 5, 5));
}

TEST(a_range_takes_min_and_max_in_either_order) {
    cog_rng a = core_api->rng_seed(9), b = core_api->rng_seed(9);
    for (int i = 0; i < 100; i++) CHECK_EQ_INT(core_api->rng_range(&a, -3, 10), core_api->rng_range(&b, 10, -3));
}

TEST(the_whole_int32_range_is_min_plus_one_draw) {
    cog_rng a = core_api->rng_seed(11), b = core_api->rng_seed(11);
    for (int i = 0; i < 100; i++)
        CHECK_EQ_INT((int32_t)(core_api->rng_u32(&a) + 0x80000000u), core_api->rng_range(&b, INT32_MIN, INT32_MAX));
}

TEST(a_null_generator_gives_zero_and_logs) {
    EXPECT_ERROR("core_api->rng_u32: rng is NULL");
    EXPECT_ERROR("core_api->rng_float: rng is NULL");
    EXPECT_ERROR("core_api->rng_range: rng is NULL");
    CHECK_EQ_UINT(0, core_api->rng_u32(nullptr));
    CHECK_EQ_FLOAT(0, core_api->rng_float(nullptr), 0);
    CHECK_EQ_INT(0, core_api->rng_range(nullptr, 1, 4));
}
