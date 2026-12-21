// Timelines (architecture.md, Tween, Timelines): a handle to a timeline keeping its own time, moved only by its steps,
// each of which first lets go of the overrides that have ended and then, unless paused, brings due the markers it
// reaches, and by a skip to its last end.

#include "tween/builtin/tween.h"
#include "core/api.h"

static cog_handles timelines = {.name = "timeline"};

tween_timeline *tween_timeline_get(cog_timeline timeline, const char *call) {
    return cog_handle_get(&timelines, timeline.id, call, nullptr);
}

cog_timeline tween_timeline_create(void) {
    tween_timeline *timeline = core_api->alloc_zero(sizeof *timeline);
    timeline->speed = 1;
    return (cog_timeline){core_api->handle_make(&timelines, timeline)};
}

void tween_timeline_destroy(cog_timeline timeline) {
    tween_timeline *retired = core_api->handle_retire(&timelines, timeline.id, "tween_api->timeline_destroy");
    if (!retired) return;
    tween_overrides_free(retired);
    tween_markers_free(retired);
    core_api->free(retired);
}

void tween_timeline_step(cog_timeline handle, double seconds) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_step");
    if (!timeline) return;
    tween_overrides_leave(timeline);
    if (timeline->paused) return;
    timeline->now += seconds * timeline->speed;
    tween_markers_come_due(timeline);
}

void tween_timeline_pause(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_pause");
    if (timeline) timeline->paused = true;
}

void tween_timeline_resume(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_resume");
    if (timeline) timeline->paused = false;
}

void tween_timeline_set_speed(cog_timeline handle, double speed) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_set_speed");
    if (!timeline) return;
    if (!(speed >= 0)) {
        core_api->fail_at_call("tween_api->timeline_set_speed", "speed %g is not 0 or more", speed);
        return;
    }
    timeline->speed = speed;
}

double tween_timeline_get_now(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_get_now");
    return timeline ? timeline->now : 0;
}

// The later of the timeline's overrides' last end and its markers'.
static double last_end(const tween_timeline *timeline) {
    double overrides = tween_overrides_last_end(timeline), markers = tween_markers_last_end(timeline);
    return overrides > markers ? overrides : markers;
}

void tween_timeline_skip(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_skip");
    if (!timeline) return;
    timeline->now = last_end(timeline);
    tween_overrides_leave(timeline);
    tween_markers_come_due(timeline);
}

double tween_timeline_get_last_end(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_get_last_end");
    return timeline ? last_end(timeline) : 0;
}

bool tween_timeline_is_idle(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_is_idle");
    return timeline && !timeline->address_count && !timeline->marker_count;
}
