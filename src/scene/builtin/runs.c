// Runs of slots (scene.h), given out of buffers of many owners' rows, the mirror's and the glyphs'.

#include "scene/builtin/scene.h"
#include "core/api.h"

#include <string.h>

uint32_t scene_runs_take(scene_runs *runs, uint32_t count) {
    for (uint32_t i = 0; i < runs->free_count; i++) {
        scene_run *r = &runs->free[i];
        if (r->count < count) continue;
        uint32_t start = r->start;
        r->start += count;
        r->count -= count;
        if (!r->count) memmove(r, r + 1, (--runs->free_count - i) * sizeof *r);
        return start;
    }
    uint32_t start = runs->end;
    runs->end += count;
    return start;
}

void scene_runs_give_back(scene_runs *runs, uint32_t start, uint32_t count) {
    uint32_t i = 0;
    while (i < runs->free_count && runs->free[i].start < start) i++;
    bool after = i > 0 && runs->free[i - 1].start + runs->free[i - 1].count == start;
    bool before = i < runs->free_count && start + count == runs->free[i].start;
    if (after && before) {
        runs->free[i - 1].count += count + runs->free[i].count;
        memmove(&runs->free[i], &runs->free[i + 1], (--runs->free_count - i) * sizeof *runs->free);
    } else if (after) {
        runs->free[i - 1].count += count;
    } else if (before) {
        runs->free[i].start = start;
        runs->free[i].count += count;
    } else {
        if (runs->free_count == runs->free_capacity) {
            runs->free_capacity = runs->free_capacity ? runs->free_capacity * 2 : 16;
            runs->free = core_api->realloc(runs->free, runs->free_capacity * sizeof *runs->free);
        }
        memmove(&runs->free[i + 1], &runs->free[i], (runs->free_count++ - i) * sizeof *runs->free);
        runs->free[i] = (scene_run){start, count};
    }
}

void scene_runs_free(scene_runs *runs) {
    core_api->free(runs->free);
    *runs = (scene_runs){};
}
