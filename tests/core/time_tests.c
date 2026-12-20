// The monotonic clock.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

TEST(time_is_never_negative) {
    CHECK(core_api->get_time() >= 0);
}

#if !defined(__wasm__)
static _Atomic int decreases;

static void read_clock(int) {
    double last = core_api->get_time();
    for (int i = 0; i < 1000000; i++) {
        double now = core_api->get_time();
        if (now < last) decreases++;
        last = now;
    }
}
#endif

TEST(time_never_decreases_across_a_million_calls_on_each_of_four_threads) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    decreases = 0;
    CHECK(run_threads(4, read_clock));
    CHECK_EQ_INT(0, decreases);
#endif
}
