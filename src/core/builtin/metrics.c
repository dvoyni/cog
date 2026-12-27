// Metrics, a frame's named numbers, and the one call that has core count them (api.md, Metrics; architecture.md,
// Profiling).
//
// Nothing else names this file, so a static game that does not make the call links none of it: core's own metric
// functions, in api.c, do nothing.
//
// The list is in blocks that never move, each twice the one before, so an add finds its metric with no lock. The lock
// is for naming a metric, for ending a frame and for reading the last one. They are the system's malloc's, never
// core_api's, so that measuring is not in what it measures.

#include "core/builtin/core.h"
#include "cog.h"

#include <math.h>
#include <string.h>

typedef struct metric {
    char *name;
    cog_metric_unit unit;
    bool stands;
    double running;  // an atomic: what the running frame has added, or what stands with it
    double finished; // in the last finished frame, under the lock
} metric;

// The first block's metrics, as many as cog_grow_system_items first makes.
constexpr uint32_t first_block_size = 16;

static struct {
    cog_mutex lock;
    metric *blocks[28];      // together room for 2^32 - 16
    size_t last_block_size;  // 0 with none
    uint32_t count;          // an atomic, stored once its metric is whole
    uint32_t finished_count; // those there as the last finished frame ended
    uint64_t finished_frame_count;
} list;

// The metric at index, from 0, or, for index the count, where the next one goes, NULL without its block.
static metric *get_metric_at(uint32_t index) {
    uint32_t block = 31 - (uint32_t)__builtin_clz(index / first_block_size + 1);
    metric *metrics = list.blocks[block];
    return metrics ? &metrics[index - first_block_size * ((1u << block) - 1)] : nullptr;
}

// The metric of handle, or NULL, failing call, for a handle metric_get never gave.
static metric *find_metric(const char *call, cog_metric handle) {
    if (handle <= __atomic_load_n(&list.count, __ATOMIC_ACQUIRE)) return get_metric_at(handle - 1);
    core_fail_at_call(call, "metric %u is none that metric_get gave", handle);
    return nullptr;
}

// The handle of name's metric, made with unit and stands, for call, if there was none. Under the lock.
static cog_metric find_or_add_metric(const char *call, const char *name, cog_metric_unit unit, bool stands) {
    for (uint32_t i = 0; i < list.count; i++)
        if (strcmp(get_metric_at(i)->name, name) == 0) return i + 1;
    if (!get_metric_at(list.count)) {
        uint32_t block = 0;
        while (list.blocks[block]) block++;
        list.blocks[block] = cog_grow_system_items(call, nullptr, &list.last_block_size, sizeof(metric));
    }
    *get_metric_at(list.count) = (metric){.name = cog_copy_system_text(call, name), .unit = unit, .stands = stands};
    __atomic_store_n(&list.count, list.count + 1, __ATOMIC_RELEASE);
    return list.count;
}

static const char *const unit_names[] = {
    [COG_METRIC_COUNT] = "a count", [COG_METRIC_BYTES] = "bytes", [COG_METRIC_SECONDS] = "seconds"};

static cog_metric core_metric_get(const char *name, cog_metric_unit unit, bool stands) {
    static const char call[] = "core_api->metric_get";
    if (!name || !*name) {
        core_fail_at_call(call, "name is %s", !name ? "NULL" : "empty");
        return 0;
    }
    if ((uint32_t)unit > COG_METRIC_SECONDS) {
        core_fail_at_call(call, "\"%s\": unit is %d, none of cog_metric_unit's", name, (int)unit);
        return 0;
    }
    core_mutex_lock(&list.lock);
    cog_metric handle = find_or_add_metric(call, name, unit, stands);
    core_mutex_unlock(&list.lock);
    const metric *found = get_metric_at(handle - 1);
    // Its unit and whether it stands never change, so they are read, and a log sink called, with no lock.
    if (found->unit == unit && found->stands == stands) return handle;
    core_fail_at_call(call, "\"%s\" is %s%s already, not %s%s", name, unit_names[found->unit],
                      found->stands ? " that stands" : "", unit_names[unit], stands ? " that stands" : "");
    return 0;
}

static void core_metric_add(cog_metric handle, double value) {
    static const char call[] = "core_api->metric_add";
    if (!handle) return;
    metric *to = find_metric(call, handle);
    if (!to) return;
    if (!isfinite(value)) {
        core_fail_at_call(call, "\"%s\": value is %g, not finite", to->name, value);
        return;
    }
    __atomic_fetch_add(&to->running, value, __ATOMIC_RELAXED);
}

static double core_metric_read(cog_metric handle) {
    if (!handle) return 0;
    const metric *from = find_metric("core_api->metric_read", handle);
    if (!from) return 0;
    core_mutex_lock(&list.lock);
    double value = from->finished;
    core_mutex_unlock(&list.lock);
    return value;
}

uint32_t core_metrics_read(cog_metric_value *out_values, uint32_t capacity, uint64_t *out_frame) {
    if (!out_values && capacity) {
        core_fail_at_call("core_api->metrics_read", "out_values is NULL, with a capacity of %u", capacity);
        if (out_frame) *out_frame = 0;
        return 0;
    }
    core_mutex_lock(&list.lock);
    uint32_t count = list.finished_count;
    for (uint32_t i = 0; i < count && i < capacity; i++) {
        const metric *from = get_metric_at(i);
        out_values[i] = (cog_metric_value){from->name, from->unit, from->stands, from->finished};
    }
    if (out_frame) *out_frame = list.finished_frame_count;
    core_mutex_unlock(&list.lock);
    return count;
}

static void core_metrics_end_frame(void) {
    if (core_job_get_thread_index() != 0) {
        core_fail_at_call("core_api->metrics_end_frame", "valid only on the main thread");
        return;
    }
    core_mutex_lock(&list.lock);
    for (uint32_t i = 0; i < list.count; i++) {
        metric *ending = get_metric_at(i);
        // An add made meanwhile is in what is taken here or in what the next frame starts with.
        double zero = 0;
        if (ending->stands)
            __atomic_load(&ending->running, &ending->finished, __ATOMIC_RELAXED);
        else
            __atomic_exchange(&ending->running, &zero, &ending->finished, __ATOMIC_RELAXED);
    }
    list.finished_count = list.count;
    list.finished_frame_count++;
    core_mutex_unlock(&list.lock);
    core_metrics_gather_frame();
}

// The core there is, with the metrics' functions in the place of those that do nothing, and its allocation counted.
static void *construct_counting_core(void *, const void *current, uint32_t *out_version) {
    static cog_core_api counting;
    counting = *(const cog_core_api *)current;
    counting.metric_get = core_metric_get;
    counting.metric_add = core_metric_add;
    counting.metric_read = core_metric_read;
    counting.metrics_read = core_metrics_read;
    counting.metrics_end_frame = core_metrics_end_frame;
    counting.metrics_format = core_metrics_format;
    core_metrics_count_memory(&counting);
    *out_version = COG_CORE_API_VERSION;
    return &counting;
}

void cog_core_metrics_register(void) {
    static bool registered;
    if (cog_plugin_has_loop_started()) {
        core_fail_at_call(__func__, "called once the loop has started: call it in main(), before cog_run");
        return;
    }
    if (registered) return;
    if (!cog_core_api_get()) {
        core_fail_at_call(__func__, "no " COG_CORE_API " of this version is registered: compose first, with "
                                    "cog_plugin_register_builtins()");
        return;
    }
    registered = true;
    cog_api_register(COG_CORE_API, construct_counting_core, nullptr);
}
