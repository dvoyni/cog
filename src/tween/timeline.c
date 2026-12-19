// Timelines (architecture.md, Tween, Timelines): a handle to a timeline keeping its own time, moved only by its steps.

#include "core/core.h"

typedef struct tween_timeline {
    double now;   // seconds since it was made, on its own time
    double speed; // what each step's seconds are scaled by
    bool paused;
} tween_timeline;

static cog_handles timelines = {.name = "timeline"};

static tween_timeline *timeline_get(cog_timeline timeline, const char *call) {
    return cog_handle_get(&timelines, timeline.id, call, nullptr);
}

cog_timeline cog_timeline_create(void) {
    tween_timeline *timeline = cog_alloc_zero(sizeof *timeline);
    timeline->speed = 1;
    return (cog_timeline){cog_handle_make(&timelines, timeline)};
}

void cog_timeline_destroy(cog_timeline timeline) {
    cog_free(cog_handle_retire(&timelines, timeline.id, "cog_timeline_destroy"));
}

void cog_timeline_step(cog_timeline handle, double seconds) {
    tween_timeline *timeline = timeline_get(handle, "cog_timeline_step");
    if (timeline && !timeline->paused) timeline->now += seconds * timeline->speed;
}

void cog_timeline_pause(cog_timeline handle) {
    tween_timeline *timeline = timeline_get(handle, "cog_timeline_pause");
    if (timeline) timeline->paused = true;
}

void cog_timeline_resume(cog_timeline handle) {
    tween_timeline *timeline = timeline_get(handle, "cog_timeline_resume");
    if (timeline) timeline->paused = false;
}

void cog_timeline_set_speed(cog_timeline handle, double speed) {
    tween_timeline *timeline = timeline_get(handle, "cog_timeline_set_speed");
    if (!timeline) return;
    if (!(speed >= 0)) {
        cog_fail_at_call("cog_timeline_set_speed", "speed %g is not 0 or more", speed);
        return;
    }
    timeline->speed = speed;
}

double cog_timeline_get_now(cog_timeline handle) {
    tween_timeline *timeline = timeline_get(handle, "cog_timeline_get_now");
    return timeline ? timeline->now : 0;
}
