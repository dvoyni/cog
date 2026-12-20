// Markers (architecture.md, Tween, Markers): the game's numbers kept in one store, in no order, brought due by steps
// and drained one per call by the earliest time, then the earliest scheduled. A drain or a cancel moves the store's
// last marker into the hole, so once the store has grown nothing allocates.

#include "core/core.h"
#include "tween/tween.h"
#include "core/api.h"

uint64_t tween_mark(cog_timeline handle, double at, uint64_t value) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->mark");
    if (!timeline) return 0;
    if (timeline->marker_count == timeline->marker_capacity) {
        timeline->marker_capacity = timeline->marker_capacity ? timeline->marker_capacity * 2 : 16;
        timeline->markers = core_api->realloc(timeline->markers, timeline->marker_capacity * sizeof *timeline->markers);
        tween_count_allocation();
    }
    uint64_t id = ++timeline->last_marker_id;
    timeline->markers[timeline->marker_count++] = (tween_marker){.at = at, .value = value, .id = id};
    return id;
}

// Removes the marker at index, moving the store's last into its place.
static void marker_remove(tween_timeline *timeline, uint32_t index) {
    timeline->markers[index] = timeline->markers[--timeline->marker_count];
}

void tween_unmark(cog_timeline handle, uint64_t id) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->unmark");
    if (!timeline) return;
    for (uint32_t i = 0; i < timeline->marker_count; i++) {
        if (timeline->markers[i].id != id) continue;
        if (!timeline->markers[i].due) marker_remove(timeline, i);
        return;
    }
}

bool tween_timeline_next_marker(cog_timeline handle, uint64_t *value, double *due) {
    tween_timeline *timeline = tween_timeline_get(handle, "tween_api->timeline_next_marker");
    if (!timeline) return false;
    uint32_t next = UINT32_MAX;
    for (uint32_t i = 0; i < timeline->marker_count; i++) {
        const tween_marker *marker = &timeline->markers[i];
        if (!marker->due) continue;
        if (next == UINT32_MAX || marker->at < timeline->markers[next].at ||
            (marker->at == timeline->markers[next].at && marker->id < timeline->markers[next].id))
            next = i;
    }
    if (next == UINT32_MAX) return false;
    if (value) *value = timeline->markers[next].value;
    if (due) *due = timeline->markers[next].at;
    marker_remove(timeline, next);
    return true;
}

void tween_markers_come_due(tween_timeline *timeline) {
    for (uint32_t i = 0; i < timeline->marker_count; i++)
        if (timeline->markers[i].at <= timeline->now) timeline->markers[i].due = true;
}

double tween_markers_last_end(const tween_timeline *timeline) {
    double last_end = timeline->now;
    for (uint32_t i = 0; i < timeline->marker_count; i++)
        if (timeline->markers[i].at > last_end) last_end = timeline->markers[i].at;
    return last_end;
}

void tween_markers_free(tween_timeline *timeline) {
    core_api->free(timeline->markers);
}
