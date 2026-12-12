// COG_ASSERT under NDEBUG, as in the release libraries and a game's release build.

#ifndef NDEBUG
#define NDEBUG
#endif

#include "test.h"

#include "cog.h"

TEST(under_ndebug_an_assert_does_nothing_and_leaves_its_argument_unevaluated) {
    int evaluated = 0;
    // Were it evaluated, it would fail, and COG_LOG_FATAL would end this program.
    COG_ASSERT(++evaluated == 2);
    CHECK_EQ_INT(0, evaluated);
}
