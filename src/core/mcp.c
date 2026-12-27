// core's tool for an agent, core_metrics: what the next frames cost (architecture.md, Profiling: An agent's tool). Over
// core's api and the stretch it shares with the metrics' text, and in an object file that nothing else of cog's names
// but cog_plugin_register_builtin_mcp_tools, so a game without it links none of it. What it keeps of a call is the
// system's malloc's, never core_api's, so that measuring is not in what it measures.

#include "core/api.h"
#include "core/metrics_stretch.h"
#include "mcp/api.h"
#include "cog.h"

#include <math.h>
#include <stdlib.h>

// A stretch stops at so many seconds of its frames, so that a slow game's call answers within its 30.
constexpr double most_seconds = 25;

typedef struct metrics_watch {
    uint32_t wanted_frames; // 0 until the call has begun
    core_metrics_stretch stretch;
    cog_metric_value *values; // the frame being added
    uint32_t capacity;
} metrics_watch;

static const char *const unit_names[] = {
    [COG_METRIC_COUNT] = "count",
    [COG_METRIC_BYTES] = "bytes",
    [COG_METRIC_SECONDS] = "seconds",
};

static void drop_watch(void *, void *state) {
    metrics_watch *watch = state;
    free(watch->stretch.metrics);
    free(watch->values);
}

static void add_last_frame(metrics_watch *watch) {
    uint32_t count;
    // Another thread may name more between two reads.
    while ((count = core_api->metrics_read(watch->values, watch->capacity, nullptr)) > watch->capacity) {
        watch->values = realloc(watch->values, count * sizeof *watch->values);
        if (!watch->values) core_api->log(COG_LOG_FATAL, "core_metrics: out of memory for %u metrics", count);
        watch->capacity = count;
    }
    core_metrics_stretch_add_frame(&watch->stretch, watch->values, count);
}

// Writes a time to a nanosecond, since the digits past it are the clock's rounding alone.
static void write_value(cog_mcp_call call, const char *name, cog_metric_unit unit, double value) {
    mcp_api->call_write_number(call, name, unit == COG_METRIC_SECONDS ? round(value * 1e9) / 1e9 : value);
}

static void write_stretch(cog_mcp_call call, const core_metrics_stretch *stretch) {
    mcp_api->call_write_number(call, "frames", stretch->frame_count);
    write_value(call, "seconds", COG_METRIC_SECONDS, stretch->seconds);
    mcp_api->call_begin_list(call, "metrics");
    for (uint32_t i = 0; i < stretch->metric_count; i++) {
        const core_stretched_metric *metric = &stretch->metrics[i];
        mcp_api->call_begin_object(call, nullptr);
        mcp_api->call_write_string(call, "name", metric->name);
        mcp_api->call_write_string(call, "unit", unit_names[metric->unit]);
        mcp_api->call_write_bool(call, "stands", metric->stands);
        if (metric->frame_count < stretch->frame_count)
            mcp_api->call_write_number(call, "frames", metric->frame_count);
        write_value(call, "mean", metric->unit, metric->sum / metric->frame_count);
        write_value(call, "highest", metric->unit, metric->highest);
        if (i < stretch->metrics_in_longest) write_value(call, "in_longest", metric->unit, metric->in_longest);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
}

// Runs once a frame, each time after a frame has ended: the first call's was over before the call came.
static bool watch_frames(void *, void *state, cog_mcp_call call) {
    metrics_watch *watch = state;
    if (!watch->wanted_frames) {
        if (!core_api->metrics_read(nullptr, 0, nullptr))
            return mcp_api->call_fail(call, "profiling is off, so nothing is counted: the game turns it on by calling "
                                            "cog_core_metrics_register() in main(), right after it registers cog's "
                                            "plugins");
        double frames = mcp_api->call_get_number(call, "frames", 120);
        if (!(frames >= 1 && frames <= UINT32_MAX && frames == (uint32_t)frames))
            return mcp_api->call_fail(call, "frames must be a whole number from 1 to 4294967295");
        watch->wanted_frames = (uint32_t)frames;
        return false;
    }
    add_last_frame(watch);
    if (watch->stretch.frame_count < watch->wanted_frames && watch->stretch.seconds < most_seconds) return false;
    write_stretch(call, &watch->stretch);
    drop_watch(nullptr, watch);
    return true;
}

void cog_core_mcp_register(void) {
    static const cog_mcp_parameter parameters[] = {
        {.name = "frames",
         .type = COG_MCP_NUMBER,
         .description = "How many frames to watch, 1 or more; 120 when left out. It stops after 25 seconds of them."},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "core_metrics",
        .description =
            "Tells what the game's frames cost: it watches the next ones, 120 unless told otherwise, and then gives "
            "every metric, cog's and the game's own. frames is how many it watched, seconds how long they took. Each "
            "of metrics has its name; its unit, count, bytes or seconds, which its values are in; its mean over the "
            "frames; its highest value; and in_longest, its value in the longest frame, which tells what made that "
            "frame long. cog.frame is the whole frame's time. One that stands keeps its value from frame to frame, "
            "such as bytes held; another counts each frame from 0. One that was not there from the start has frames "
            "of its own, how many it was there for, and no in_longest where it was not in that frame. To judge a "
            "change, call it before and after, with the game doing the same, and compare. It works while the game is "
            "paused, whose frames then run no updates. It fails while the game has profiling off.",
        .parameters = parameters,
        .parameter_count = sizeof parameters / sizeof *parameters,
        .call = watch_frames,
        .cancel = drop_watch,
        .state_size = sizeof(metrics_watch),
        .is_read_only = true,
    });
}
