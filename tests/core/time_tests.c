// The monotonic clock.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

TEST(time_counts_from_engine_start) {
    double t = cog_get_time();
    CHECK(t >= 0);
    // This program started it moments ago, not at boot.
    CHECK(t < 600);
}

TEST(time_grows_by_about_the_time_slept) {
#if defined(__wasm__)
    SKIP("no sleeping on the web");
#else
    double before = cog_get_time();
    sleep_ms(50);
    double grown = cog_get_time() - before;
    CHECK(grown >= 0.05);
    CHECK(grown <= 0.5);
#endif
}

#if !defined(__wasm__)
static _Atomic int decreases;

static void read_clock(int) {
    double last = cog_get_time();
    for (int i = 0; i < 1000000; i++) {
        double now = cog_get_time();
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
