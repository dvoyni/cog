// A metric looked up in core's list, as a game reads it (architecture.md, Testing: profiling), and two clocks for
// core's place: one only the test moves, so that times are exact, and one each read moves, so that a time measured is
// above 0. A test's child composes with test_register_headless or test_register_builtins, then calls
// cog_core_metrics_register, then register_spent_clock or register_stepped_clock where it wants that clock, then
// test_get_apis.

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

// The bytes allocated now, ending the frame.
static inline double count_bytes(void) {
    core_api->metrics_end_frame();
    return find_metric("cog.core.allocated_bytes").value;
}

static double spent_time; // an atomic: what core_api->get_time gives once register_spent_clock has run

static inline double read_spent_time(void) {
    double time;
    __atomic_load(&spent_time, &time, __ATOMIC_SEQ_CST);
    return time;
}

// Moves the clock on, from any thread. Whole seconds add up exactly.
static inline void spend_time(double seconds) {
    __atomic_fetch_add(&spent_time, seconds, __ATOMIC_SEQ_CST);
}

static inline void *construct_core_of_spent_clock(void *, const void *current, uint32_t *) {
    static cog_core_api wrapper;
    wrapper = *(const cog_core_api *)current;
    wrapper.get_time = read_spent_time;
    return &wrapper;
}

static inline void register_spent_clock(void) {
    cog_api_register(COG_CORE_API, construct_core_of_spent_clock, nullptr);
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

static inline void register_stepped_clock(void) {
    cog_api_register(COG_CORE_API, construct_stepped_core, nullptr);
}
