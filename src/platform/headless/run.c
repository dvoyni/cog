// Headless platform's frames under cog_run, on every system: one update each over a clock that moves one step a frame,
// and the schedule in wall time that paces them, which the clock never reads (architecture.md, Headless platform;
// headless.h).

#include "core/api.h"
#include "platform/headless/headless.h"
#include "cog.h"

#include <math.h>

static struct {
    double time; // the loop's, an atomic: jobs read it as frames move it
    double due;  // the main thread's: when the next frame falls due, by core_api->get_time
} run;

static double read_time(void) {
    double time;
    __atomic_load(&run.time, &time, __ATOMIC_RELAXED);
    return time;
}

void cog_platform_headless_start_run(void) {
    cog_hooks.clock = read_time;
    cog_loop_start();
    run.due = core_api->get_time();
}

double cog_platform_headless_schedule_next_frame(void) {
    double now = core_api->get_time();
    run.due = fmax(run.due, now - cog_loop_max_lag_get());
    return run.due - now;
}

bool cog_platform_headless_run_frame(void) {
    cog_loop_frame();
    cog_loop_wait_for_update();
    // Where the loop's next update falls due, exactly one step on, at the rate this frame's ran at.
    double next_update_time = cog_loop_next_frame_time();
    if (next_update_time == -INFINITY) return false;
    run.due += next_update_time - run.time;
    __atomic_store(&run.time, &next_update_time, __ATOMIC_RELAXED);
    return true;
}
