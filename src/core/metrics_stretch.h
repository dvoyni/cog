// What gathers a stretch of frames' metrics, for the text (builtin/metrics_text.c) and for core's tool for an agent, so
// a mean and a highest value are reckoned here alone (architecture.md, How cog's modules count).

#ifndef COG_CORE_METRICS_STRETCH_H
#define COG_CORE_METRICS_STRETCH_H

#include "core/promises.h"

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// One metric over the frames of a stretch it was in the list for; its mean is sum / frame_count.
typedef struct core_stretched_metric {
    const char *name;
    cog_metric_unit unit;
    bool stands;
    uint32_t frame_count;
    double sum, highest;
    double in_longest; // its value in the longest frame, for those there then
} core_stretched_metric;

// All zeros is one with no frame.
typedef struct core_metrics_stretch {
    core_stretched_metric *metrics; // in the list's order, from the system's malloc, the caller's to free
    size_t capacity;
    uint32_t metric_count;
    uint32_t metrics_in_longest; // the first so many were there in the longest frame, since new ones come at the end
    uint32_t frame_count;
    double seconds; // of the frames, by cog.frame
    double longest; // the longest frame's
} core_metrics_stretch;

// Adds a frame, its count values as core_api->metrics_read gives them.
void core_metrics_stretch_add_frame(core_metrics_stretch *stretch, const cog_metric_value *values, uint32_t count);

// Takes every frame out, keeping the memory for the next.
void core_metrics_stretch_clear(core_metrics_stretch *stretch);

#endif
