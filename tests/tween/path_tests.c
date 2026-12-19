// Paths hashed into numbers: pure, the same for the same string, and fixed, so a change of hash fails here.

#include "test.h"

#include "cog.h"

TEST(a_path_hashes_alike_each_time) {
    char copy[] = "units[].position";
    CHECK_EQ_UINT(tween_api->path("units[].position"), tween_api->path(copy));
}

TEST(different_paths_hash_apart) {
    CHECK(tween_api->path("units[].position") != tween_api->path("units[].colour"));
    CHECK(tween_api->path("units[].position") != tween_api->path("units[]"));
    CHECK(tween_api->path("") != tween_api->path("units[]"));
}

TEST(a_path_hashes_to_its_fixed_number) {
    CHECK_EQ_UINT(0xb3132a8b26ea9a0dull, tween_api->path("units[].position"));
    CHECK_EQ_UINT(0xcbf29ce484222325ull, tween_api->path(""));
    CHECK_EQ_UINT(0x0ac21707b7181e01ull, tween_api->path("é")); // bytes above 127 read as unsigned
}

TEST(a_null_path_is_zero_and_logged) {
    EXPECT_ERROR("tween_api->path: path is NULL");
    CHECK_EQ_UINT(0, tween_api->path(nullptr));
}
