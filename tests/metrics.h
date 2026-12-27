// A metric looked up in core's list, as a game reads it (architecture.md, Testing: profiling). A test's child composes
// with test_register_headless or test_register_builtins, then calls cog_core_metrics_register, then test_get_apis.

#pragma once

#include "test.h"

#include "cog.h"

#include <string.h>

// The metric of name in the last finished frame, read from the whole list; its name is NULL where it is not there.
static inline cog_metric_value find_metric(const char *name) {
    cog_metric_value values[256];
    uint32_t count = core_api->metrics_read(values, 256, nullptr);
    for (uint32_t i = 0; i < count && i < 256; i++)
        if (strcmp(values[i].name, name) == 0) return values[i];
    return (cog_metric_value){};
}

// A clock that moves by a step each time it is read, so a time measured is above 0 however coarse the real one is.
static inline double step_clock(void) {
    static uint64_t reads;
    return (double)__atomic_add_fetch(&reads, 1, __ATOMIC_RELAXED) / 1024;
}

static inline void *construct_stepped_core(void *, const void *current, uint32_t *) {
    static cog_core_api stepped;
    stepped = *(const cog_core_api *)current;
    stepped.get_time = step_clock;
    return &stepped;
}

// Puts step_clock in core's clock's place: called after cog_core_metrics_register, before test_get_apis.
static inline void register_stepped_clock(void) {
    cog_api_register(COG_CORE_API, construct_stepped_core, nullptr);
}
