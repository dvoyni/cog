// The metrics as text, their means and highest values over the last whole second (api.md, Metrics; architecture.md, As
// text). metrics.c alone names this file, so a static game without cog_core_metrics_register links none of it.

#include "core/builtin/core.h"
#include "core/metrics_stretch.h"
#include "cog.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct {
    core_metrics_stretch running; // the second frames are being added to, on the main thread alone
    cog_metric_value *values;     // the frame being added, on the main thread alone
    size_t capacity;
    cog_mutex lock;
    core_metrics_stretch last; // the last whole second, under the lock
} seconds;

void core_metrics_gather_frame(void) {
    uint32_t count;
    while ((count = core_metrics_read(seconds.values, (uint32_t)seconds.capacity, nullptr)) > seconds.capacity)
        seconds.values = cog_grow_system_items("core_api->metrics_end_frame", seconds.values, &seconds.capacity,
                                               sizeof *seconds.values);
    core_metrics_stretch_add_frame(&seconds.running, seconds.values, count);
    if (seconds.running.seconds < 1) return;
    core_mutex_lock(&seconds.lock);
    core_metrics_stretch finished = seconds.running;
    seconds.running = seconds.last;
    seconds.last = finished;
    core_mutex_unlock(&seconds.lock);
    core_metrics_stretch_clear(&seconds.running);
}

// The most bytes of a line before its comma, which a phone held sideways has room for at debug text's size; one metric
// alone may be longer.
constexpr size_t line_size = 64;

typedef struct text_writer {
    char *text;
    size_t size, length;
    size_t line_start;
} text_writer;

// Appends fmt's text, or, false, nothing where it does not fit whole.
[[gnu::format(printf, 2, 3)]] static bool append_text(text_writer *writer, const char *fmt, ...) {
    size_t room = writer->size - writer->length;
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(writer->text + writer->length, room, fmt, args);
    va_end(args);
    if (written < 0 || (size_t)written >= room) {
        writer->text[writer->length] = 0;
        return false;
    }
    writer->length += (size_t)written;
    return true;
}

// The decimals value is written with: about three digits in all, down to thousandths, but none for a whole number.
static int pick_decimals(double value) {
    double size = fabs(value);
    if (size == floor(size) || size >= 99.95) return 0;
    if (size >= 9.995) return 1;
    return size >= 0.0995 ? 2 : 3;
}

// Appends "<name> <mean>/<highest><unit>" after separator, or, false, nothing where it does not fit whole.
static bool append_metric(text_writer *writer, const char *separator, const char *name,
                          const core_stretched_metric *metric) {
    double scale = 1;
    const char *unit = "";
    if (metric->unit == COG_METRIC_SECONDS) {
        scale = 1e3;
        unit = "ms";
    } else if (metric->unit == COG_METRIC_BYTES) {
        bool is_large = fabs(metric->highest) >= 1024 * 1024;
        scale = is_large ? 1.0 / (1024 * 1024) : 1.0 / 1024;
        unit = is_large ? "MB" : "KB";
    }
    double mean = metric->sum / metric->frame_count * scale, highest = metric->highest * scale;
    return append_text(writer, "%s%s %.*f/%.*f%s", separator, name, pick_decimals(mean), mean,
                       pick_decimals(highest), highest, unit);
}

// The length of the group name is in, its part before its last dot, 0 for none.
static size_t measure_group(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot ? (size_t)(dot - name) : 0;
}

static bool is_in_group(const char *name, const char *group, size_t group_length) {
    return measure_group(name) == group_length && memcmp(name, group, group_length) == 0;
}

// Appends the group of the metric at first and of those after it, beginning a line, or, false, as much of it as fits.
static bool append_group(text_writer *writer, const core_metrics_stretch *stretch, uint32_t first) {
    const char *group = stretch->metrics[first].name;
    size_t group_length = measure_group(group), before = writer->length;
    writer->line_start = before ? before + 1 : 0;
    if (!append_text(writer, "%s%.*s", before ? "\n" : "", (int)group_length, group)) return false;
    const char *separator = group_length ? ": " : "";
    for (uint32_t i = first; i < stretch->metric_count; i++) {
        const core_stretched_metric *metric = &stretch->metrics[i];
        if (!is_in_group(metric->name, group, group_length)) continue;
        const char *name = metric->name + (group_length ? group_length + 1 : 0);
        size_t end = writer->length;
        if (!append_metric(writer, separator, name, metric)) {
            // No group is named with none of its metrics.
            if (i == first) writer->text[before] = 0;
            return false;
        }
        if (i != first && writer->length - writer->line_start > line_size) {
            writer->length = end;
            writer->line_start = end + 2;
            if (!append_metric(writer, ",\n  ", name, metric)) return false;
        }
        separator = ", ";
    }
    return true;
}

void core_metrics_format(char *text, size_t size) {
    if (!text || !size) return;
    *text = 0;
    text_writer writer = {.text = text, .size = size};
    core_mutex_lock(&seconds.lock);
    const core_metrics_stretch *stretch = &seconds.last;
    for (uint32_t i = 0; i < stretch->metric_count; i++) {
        const char *name = stretch->metrics[i].name;
        size_t group_length = measure_group(name);
        bool is_written = false;
        for (uint32_t earlier = 0; earlier < i && !is_written; earlier++)
            is_written = is_in_group(stretch->metrics[earlier].name, name, group_length);
        if (!is_written && !append_group(&writer, stretch, i)) break;
    }
    core_mutex_unlock(&seconds.lock);
}
