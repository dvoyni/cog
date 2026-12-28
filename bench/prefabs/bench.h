// What the benchmark's two parts share: bench.c, copies of a prefab, and saves.c, a world's save.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

// Got right after the composition.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;

// Prints the least and the median of count times, which it sorts.
void print_times(double *times, int count);

// Times a world's save, written, read and drained, and prints a row for each count of entities; false where one loads
// wrongly.
bool time_saves(void);

#endif // BENCH_H
