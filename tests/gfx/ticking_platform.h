// A platform for a test's child whose clock ticks each time gfx reads it, registered over the one there by
// construct_ticking_platform, so that what waits for the background budget is uploaded one thing a step.

#pragma once

#include "cog.h"

static const cog_platform_api *wrapped_platform;
static cog_platform_api ticking_platform;

// The steps' clock, a second later each time it is read, so that every upload takes a second: gfx's alone, the
// background items keeping to the steps' own.
static double read_ticking_clock(void) {
    static double ticks;
    return wrapped_platform->clock() + ticks++;
}

static void *construct_ticking_platform(void *, const void *current, uint32_t *) {
    wrapped_platform = current;
    ticking_platform = *wrapped_platform;
    ticking_platform.clock = read_ticking_clock;
    return &ticking_platform;
}
