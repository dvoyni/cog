// The clock of a run and the scene's random numbers, for the engines in C. Every other engine's code has the same.
//
// A run's loads are chosen outside the engine: after each LOAD_SECONDS of frames, their times in milliseconds go out and
// the next number of sprites comes back, 0 to end. On desktop the times are a line on stdout, "BENCH 1.234,1.301,...",
// and the number a line on stdin; on the web both are a call of the page's own function, benchNext.

#include <stdio.h>
#include <stdlib.h>

#define LOAD_SECONDS 6

// Park and Miller's generator, whose products fit a double's 53 bits, so each engine makes the same sprites: 0 to 1.
static float random_next(void) {
    static double state = 1;
    state = (double)((long long)(state * 16807) % 2147483647);
    return (float)(state / 2147483647);
}

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
EM_JS(int, ask_next, (const double *times, int count), { return window["benchNext"](HEAPF64.subarray(times >> 3, (times >> 3) + count)); });
#elif defined(__wasm__)
__attribute__((import_module("bench"), import_name("next"))) int ask_next(const double *times, int count);
#else
static int ask_next(const double *times, int count) {
    fputs("BENCH ", stdout);
    for (int i = 0; i < count; i++) printf(i ? ",%.4f" : "%.4f", times[i]);
    putchar('\n');
    fflush(stdout);
    int next;
    return scanf("%d", &next) == 1 ? next : 0;
}
#endif

// Called once as each frame begins, now in seconds: the number of sprites from this frame on, 0 to end, or -1 for as
// many as before. A load's first frame, which makes its sprites, is not timed.
static int clock_frame(double now) {
    static double *times, start = -1, last;
    static int count, capacity;
    if (times && start < 0) {
        start = last = now;
        return -1;
    }
    if (times) {
        if (count == capacity) times = realloc(times, (size_t)(capacity *= 2) * sizeof *times);
        times[count++] = (now - last) * 1000;
        last = now;
        if (now - start < LOAD_SECONDS) return -1;
    } else {
        times = malloc((size_t)(capacity = 4096) * sizeof *times);
    }
    int next = ask_next(times, count);
    count = 0;
    start = -1;
    return next;
}
