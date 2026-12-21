// The monotonic clock on Windows (api.md, Time, random).

#include "core/builtin/core.h"
#include "cog.h"

#include <windows.h>

// When the engine started, when the library loaded, and the counter's ticks per second.
static LARGE_INTEGER start, frequency;

[[gnu::constructor]] static void note_start(void) {
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
}

double core_get_time(void) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - start.QuadPart) / (double)frequency.QuadPart;
}
