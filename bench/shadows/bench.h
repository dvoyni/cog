// What the benchmark's parts share (README.md): bench.c, the tables of what frames take, and first_light.c, how long a
// frame stops as a scene's first light asks for shadows. The props, and how frames are timed, are bench/lods/'s.

#ifndef SHADOWS_BENCH_H
#define SHADOWS_BENCH_H

#include "../lods/bench.h"

// Has entity, a light, ask for shadows, or no longer.
void set_casting(const stage *of, cog_entity entity, bool is_casting);

// ---- first_light.c

bool time_first_light(void);

#endif // SHADOWS_BENCH_H
