// cog_test.h's steps, shared by every system: the desc checked and its defaults, the steps' clock, and cog_test_step
// (api.md, Tests; architecture.md, Testing; platform.h). Each system's cog_test_run starts its engine between
// cog_test_begin and cog_test_body.
//
// Time in a test is the loop's clock, which reads the frame time times the steps begun, so the updates each step runs
// repeat exactly. With a clock that stands still through a step, the background items of a round all run, whatever
// the budget, so their progress repeats too. cog_get_time stays the real clock.

#include "core/core.h"
#include "platform/platform.h"
#include "cog_test.h"

#include <math.h>
#include <stdint.h>

constexpr cog_size default_size = {1280, 720};
constexpr double default_frame_time = 1.0 / 60;

// How near a float's frame time must come to 1/n seconds, relative to n, to be taken as exactly that, as 1.0f / 60 is.
constexpr double whole_rate_tolerance = 1e-5;

// All of it is the thread's that cog_test_run was called on.
static struct {
    bool started;  // cog_test_run was called, which runs once per process
    bool may_step; // the body runs, outside a step: a callback stepping is refused
    uint64_t steps;
    double frame_time;
} test;

static double step_clock(void) {
    return (double)test.steps * test.frame_time;
}

// A frame time in seconds, as a double: 1/n exactly for a float rounded from it, so steps never drift from the slots.
static double exact_frame_time(float frame_time) {
    double rate = 1 / (double)frame_time;
    double whole = round(rate);
    return fabs(rate - whole) <= whole * whole_rate_tolerance ? 1 / whole : (double)frame_time;
}

bool cog_test_begin(const cog_test_desc *given, cog_test_fn body, cog_test_desc *desc) {
    static const char call[] = "cog_test_run";
    if (test.started) {
        cog_fail_at_call(call, "runs once per process");
        return false;
    }
    if (!given) {
        cog_fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!body) {
        cog_fail_at_call(call, "body is NULL");
        return false;
    }
    *desc = *given;
    if (!desc->size.w && !desc->size.h) desc->size = default_size;
    if (!cog_size_ok(call, desc->size)) return false;
    if (!(desc->frame_time >= 0 && isfinite(desc->frame_time))) {
        cog_fail_at_call(call, "frame_time is %g, not 0 or more", (double)desc->frame_time);
        return false;
    }
    test.started = true;
    test.frame_time = desc->frame_time > 0 ? exact_frame_time(desc->frame_time) : default_frame_time;
    cog_hooks.clock = step_clock;
    return true;
}

int cog_test_body(cog_test_fn body, void *payload) {
    test.may_step = true;
    int code = body(payload);
    test.may_step = false;
    return code;
}

bool cog_test_step(void) {
    if (!test.may_step || cog_job_get_thread_index() != 0) {
        cog_fail_at_call(__func__, "valid only in cog_test_run's body, outside callbacks and jobs");
        return false;
    }
    test.may_step = false;
    test.steps++;
    bool running = cog_loop_step();
    test.may_step = true;
    return running;
}
