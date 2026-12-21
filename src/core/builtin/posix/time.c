// The monotonic clock on Linux, Android, macOS and iOS (api.md, Time, random).

// clock_gettime, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/builtin/core.h"
#include "cog.h"

#include <time.h>

// Apple's CLOCK_MONOTONIC steps by microseconds; its CLOCK_UPTIME_RAW steps by tens of nanoseconds and, like Linux's
// CLOCK_MONOTONIC, stands still while the system sleeps.
#if defined(__APPLE__)
constexpr clockid_t clock_id = CLOCK_UPTIME_RAW;
#else
constexpr clockid_t clock_id = CLOCK_MONOTONIC;
#endif

// When the engine started: when the library loaded.
static struct timespec start;

[[gnu::constructor]] static void note_start(void) {
    clock_gettime(clock_id, &start);
}

double core_get_time(void) {
    struct timespec now;
    clock_gettime(clock_id, &now);
    return (double)(now.tv_sec - start.tv_sec) + (double)(now.tv_nsec - start.tv_nsec) * 1e-9;
}
