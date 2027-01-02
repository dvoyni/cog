// PROTOTYPE, throwaway, for cog #2550: what the next colour draws of scene do at cut-outs and fading levels, and the
// sky's numbers (CogScene, scene.wgsl). All zero is cog's own way.
#pragma once
#include "cog/math.h"
#include <stdint.h>
typedef struct look_numbers {
    uint32_t cuts;    // 0 whole pixels, as today; 1 by samples
    uint32_t fades;   // 0 whole pixels; 1 by samples
    uint32_t sky;     // 0 day, 1 night, 2 a slow dark gradient, 3 bright and plain, 4 grey
    float brightness; // the sky's
    cog_vec3 to_sun; float pad;
} look_numbers;
extern look_numbers look_now;
