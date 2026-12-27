// How cog's sources reach core: through the registry's core api, as every plugin does (architecture.md, Plugins).
//
// `core_api` reads as the pointer the docs name core's functions by, `core_api->alloc`: each source file gets the
// registered core when it first calls it and keeps it, so a wrapper composed first is the one its calls go through.
// Without core registered it ends the process, since nothing of cog's works without it. Only cog's sources include
// this: a test names its own `core_api`, which the harness fills.

#ifndef COG_CORE_API_H
#define COG_CORE_API_H

#include "core/promises.h"

#include "cog.h"

#if !defined(__wasm__)
#include <stdio.h>
#endif
#include <stdlib.h>

static const cog_core_api *core_api_kept;

// The core this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_core_api *core_api_get(void) {
    const cog_core_api *api = __atomic_load_n(&core_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_core_api_get();
    if (!api) {
        // There is no core to log through: the console, where there is one, says why.
#if !defined(__wasm__)
        fputs("FATAL: cog requires " COG_CORE_API ", which is not registered: compose first, with "
              "cog_plugin_register_builtins()\n",
              stderr);
#endif
        abort();
    }
    __atomic_store_n(&core_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define core_api (core_api_get())

// How each module counts its metrics (architecture.md, How cog's modules count): while profiling is off, a test of one
// kept word, with no clock read. Nothing is counted in a plugin's register function, which gets core before the game
// turns profiling on.

// A metric one file adds to, a static of that file: {"cog.gfx.draws", COG_METRIC_COUNT, false}.
typedef struct cog_kept_metric {
    const char *name;
    cog_metric_unit unit;
    bool stands;
    uint32_t kept; // an atomic: 0 until asked for, UINT32_MAX where metric_get gave 0, else the metric
} cog_kept_metric;

// Whether metric is counted, so whether profiling is on: asks core the first time, from any thread, which puts it in
// the list, then tests what was kept.
static inline bool is_metric_on(cog_kept_metric *metric) {
    uint32_t kept = __atomic_load_n(&metric->kept, __ATOMIC_ACQUIRE);
    if (!kept) {
        kept = core_api->metric_get(metric->name, metric->unit, metric->stands);
        if (!kept) kept = UINT32_MAX;
        __atomic_store_n(&metric->kept, kept, __ATOMIC_RELEASE);
    }
    return kept != UINT32_MAX;
}

// Adds value to metric where it is on.
static inline void metric_count(cog_kept_metric *metric, double value) {
    if (is_metric_on(metric)) core_api->metric_add(__atomic_load_n(&metric->kept, __ATOMIC_RELAXED), value);
}

// The time now, for metric_end_timing, or 0 with no clock read while metric is off.
static inline double metric_begin_timing(cog_kept_metric *metric) {
    return is_metric_on(metric) ? core_api->get_time() : 0;
}

// Adds the time since began, which metric_begin_timing gave, where metric is on.
static inline void metric_end_timing(cog_kept_metric *metric, double began) {
    if (is_metric_on(metric)) metric_count(metric, core_api->get_time() - began);
}

#endif
