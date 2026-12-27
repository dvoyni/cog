// A stretch of frames' metrics (metrics_stretch.h). Its memory is the system's malloc's, never core_api's, so that
// measuring is not in what it measures.

#include "core/metrics_stretch.h"

#include "core/builtin/core.h"

#include <string.h>

static double find_frame_time(const cog_metric_value *values, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (strcmp(values[i].name, "cog.frame") == 0) return values[i].value;
    return 0;
}

void core_metrics_stretch_add_frame(core_metrics_stretch *stretch, const cog_metric_value *values, uint32_t count) {
    while (stretch->capacity < count)
        stretch->metrics = cog_grow_system_items("core_metrics_stretch_add_frame", stretch->metrics,
                                                 &stretch->capacity, sizeof *stretch->metrics);
    double time = find_frame_time(values, count);
    bool is_longest = !stretch->frame_count || time > stretch->longest;
    for (uint32_t i = 0; i < count; i++) {
        core_stretched_metric *metric = &stretch->metrics[i];
        double value = values[i].value;
        if (i >= stretch->metric_count)
            *metric = (core_stretched_metric){
                .name = values[i].name, .unit = values[i].unit, .stands = values[i].stands, .highest = value};
        metric->frame_count++;
        metric->sum += value;
        if (value > metric->highest) metric->highest = value;
        if (is_longest) metric->in_longest = value;
    }
    stretch->metric_count = count;
    stretch->frame_count++;
    stretch->seconds += time;
    if (is_longest) {
        stretch->longest = time;
        stretch->metrics_in_longest = count;
    }
}

void core_metrics_stretch_clear(core_metrics_stretch *stretch) {
    *stretch = (core_metrics_stretch){.metrics = stretch->metrics, .capacity = stretch->capacity};
}
