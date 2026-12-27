// What gfx's resource tests share: a resource's state read through its type, two sprites' infos compared, and a
// background job run to its end.

#pragma once

#include "cog.h"
#include "test.h"

#include <stddef.h>
#include <string.h>

// The state of handle, read through its type.
static inline cog_resource_state state_of(uint64_t handle, const cog_resource_type *type) {
    cog_resource_state state;
    core_api->resource_object(handle, type, "test", &state, nullptr);
    return state;
}

// Whether two sprites' infos are the same, but for the padding after them.
static inline bool is_same_info(const cog_gfx_sprite_info *a, const cog_gfx_sprite_info *b) {
    return !memcmp(a, b, offsetof(cog_gfx_sprite_info, desc) + sizeof a->desc);
}

// Runs fn's count items as a background job to their end, in the body's steps, which run background items after
// applying the queue, so nothing they create in the last is uploaded yet.
static inline void run_job(cog_job_fn fn, void *payload, uint32_t count) {
    cog_job job = core_api->job_run(fn, payload, count, COG_JOB_BACKGROUND);
    while (!core_api->job_is_done(job)) platform_api->test_step();
    core_api->job_release(job);
}
