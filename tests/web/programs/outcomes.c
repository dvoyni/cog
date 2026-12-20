// The web's smoke run: a test program whose tests pass, fail, and log an error undeclared and declared, which
// smoke.js runs through runner.js, whole and filtered.

#include "cog.h"
#include "test.h"

TEST(passes) {
    CHECK(1 + 1 == 2);
}

TEST(fails) {
    CHECK(1 + 1 == 3);
}

TEST(logs_an_undeclared_error) {
    core_api->log(COG_LOG_ERROR, "an error no test declared");
}

TEST(logs_a_declared_error) {
    EXPECT_ERROR("an error this test declared");
    core_api->log(COG_LOG_ERROR, "an error this test declared");
}
