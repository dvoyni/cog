// What gfx's resource tests share: a resource's state read through its type, and a background job run to its end.

#pragma once

#include "core/core.h"
#include "cog.h"
#include "cog_test.h"

// The state of handle, read through its type.
static inline cog_resource_state state_of(uint64_t handle, const cog_resource_type *type) {
    cog_resource_state state;
    cog_resource_object(handle, type, "test", &state, nullptr);
    return state;
}

// Runs fn's count items as a background job to their end: on the workers, which the body waits for without stepping,
// so nothing they create is uploaded meanwhile, or where there are none, in steps, which run background items after
// applying the queue.
static inline void run_job(cog_job_fn fn, void *payload, uint32_t count) {
    cog_job job = cog_job_run(fn, payload, count, COG_JOB_BACKGROUND);
    while (!cog_job_is_done(job))
        if (!cog_job_get_worker_count()) cog_test_step();
    cog_job_release(job);
}
