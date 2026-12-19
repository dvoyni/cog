// Paths hashed into numbers: pure, the same for the same string, and fixed, so a change of hash fails here.

#include "test.h"

#include "cog.h"

TEST(a_path_hashes_alike_each_time) {
    char copy[] = "units[].position";
    CHECK_EQ_UINT(cog_tween_path("units[].position"), cog_tween_path(copy));
}

TEST(different_paths_hash_apart) {
    CHECK(cog_tween_path("units[].position") != cog_tween_path("units[].colour"));
    CHECK(cog_tween_path("units[].position") != cog_tween_path("units[]"));
    CHECK(cog_tween_path("") != cog_tween_path("units[]"));
}

TEST(a_path_hashes_to_its_fixed_number) {
    CHECK_EQ_UINT(0xb3132a8b26ea9a0dull, cog_tween_path("units[].position"));
    CHECK_EQ_UINT(0xcbf29ce484222325ull, cog_tween_path(""));
    CHECK_EQ_UINT(0x0ac21707b7181e01ull, cog_tween_path("é")); // bytes above 127 read as unsigned
}

TEST(a_null_path_is_zero_and_logged) {
    EXPECT_ERROR("cog_tween_path: path is NULL");
    CHECK_EQ_UINT(0, cog_tween_path(nullptr));
}
