// How long frames take, by turns (bench.h): a turn is some frames drawn one after another as fast as they go, and what
// is compared takes turns, so that a clock of the GPU that changes, or another program, touches all alike. bench/shadows/
// has it too.

#include "bench.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Frames of a turn whose count of the GPU's may still be of the turn before: it trails by up to 4.
enum { TRAILING_FRAME_COUNT = 6 };

static cog_metric gpu_time, draw_count, triangle_count;

void find_metrics(void) {
    gpu_time = core_api->metric_get("cog.gpu", COG_METRIC_SECONDS, true);
    draw_count = core_api->metric_get("cog.gfx.draws", COG_METRIC_COUNT, false);
    triangle_count = core_api->metric_get("cog.gfx.triangles", COG_METRIC_COUNT, false);
}

static int compare_times(const void *a, const void *b) {
    const double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

double sort_and_get_median(double *times, uint32_t count) {
    qsort(times, count, sizeof *times, compare_times);
    return count ? times[count / 2] : 0;
}

void print_times(double times[ROUND_COUNT]) {
    const double median = sort_and_get_median(times, ROUND_COUNT);
    if (median) printf("  %7.3f %7.3f", times[0], median);
    else printf("  %7s %7s", "-", "-");
}

turn_times take_turn(uint32_t frame_count, void (*before_frame)(void *payload), void *payload) {
    static double counts[MOST_TURN_FRAMES], spent[MOST_TURN_FRAMES], drawing[MOST_TURN_FRAMES];
    uint32_t count = 0;
    run_frame();
    run_last_frame();
    const double began = core_api->get_time();
    for (uint32_t i = 0; i < frame_count; i++) {
        if (before_frame) before_frame(payload);
        const double frame_began = core_api->get_time();
        if (i + 1 == frame_count) {
            run_last_frame();
            break;
        }
        run_frame();
        spent[i] = (core_api->get_time() - frame_began) * 1e3;
        drawing[i] = get_scene_seconds() * 1e3;
        if (i >= TRAILING_FRAME_COUNT) counts[count++] = core_api->metric_read(gpu_time) * 1e3;
    }
    const double frame = (core_api->get_time() - began) / frame_count * 1e3;
    return (turn_times){frame, sort_and_get_median(counts, count), sort_and_get_median(spent, frame_count - 1),
                        sort_and_get_median(drawing, frame_count - 1)};
}

uint32_t choose_turn_frames(double frame) {
    return (uint32_t)cog_clamp((float)(150 / frame), LEAST_TURN_FRAMES, MOST_TURN_FRAMES);
}

bool wait_until_drawn(const char *name, uint32_t least_draws, double *draws, double *triangles) {
    const double began = core_api->get_time();
    double whole_since = began;
    while (core_api->get_time() - whole_since < .3) {
        run_last_frame();
        // The frames after it drew nothing, so it is told by one more, and the GPU's count with it.
        run_frame();
        const double drawn = core_api->metric_read(draw_count), drawn_triangles = core_api->metric_read(triangle_count);
        if (drawn >= fmax(least_draws, 1) && drawn == *draws && drawn_triangles == *triangles) continue;
        *draws = drawn, *triangles = drawn_triangles;
        whole_since = core_api->get_time();
        if (whole_since - began < 60) continue;
        printf("%s: not drawn whole in a minute\n", name);
        return false;
    }
    return true;
}
