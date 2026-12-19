// Timelines (architecture.md, Tween, Timelines): a handle to a timeline keeping its own time, moved only by its steps,
// each of which first lets go of the overrides that have ended.

#include "core/core.h"
#include "tween/tween.h"

static cog_handles timelines = {.name = "timeline"};

tween_timeline *tween_timeline_get(cog_timeline timeline, const char *call) {
    return cog_handle_get(&timelines, timeline.id, call, nullptr);
}

cog_timeline cog_timeline_create(void) {
    tween_timeline *timeline = cog_alloc_zero(sizeof *timeline);
    timeline->speed = 1;
    return (cog_timeline){cog_handle_make(&timelines, timeline)};
}

void cog_timeline_destroy(cog_timeline timeline) {
    tween_timeline *retired = cog_handle_retire(&timelines, timeline.id, "cog_timeline_destroy");
    if (!retired) return;
    tween_overrides_free(retired);
    cog_free(retired);
}

void cog_timeline_step(cog_timeline handle, double seconds) {
    tween_timeline *timeline = tween_timeline_get(handle, "cog_timeline_step");
    if (!timeline) return;
    tween_overrides_leave(timeline);
    if (!timeline->paused) timeline->now += seconds * timeline->speed;
}

void cog_timeline_pause(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "cog_timeline_pause");
    if (timeline) timeline->paused = true;
}

void cog_timeline_resume(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "cog_timeline_resume");
    if (timeline) timeline->paused = false;
}

void cog_timeline_set_speed(cog_timeline handle, double speed) {
    tween_timeline *timeline = tween_timeline_get(handle, "cog_timeline_set_speed");
    if (!timeline) return;
    if (!(speed >= 0)) {
        cog_fail_at_call("cog_timeline_set_speed", "speed %g is not 0 or more", speed);
        return;
    }
    timeline->speed = speed;
}

double cog_timeline_get_now(cog_timeline handle) {
    tween_timeline *timeline = tween_timeline_get(handle, "cog_timeline_get_now");
    return timeline ? timeline->now : 0;
}
