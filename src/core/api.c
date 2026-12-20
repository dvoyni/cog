// core's plugin constructor and the api it registers (architecture.md, Plugins).

#include "core/core.h"
#include "cog.h"

static const cog_core_api api = {
    .alloc = core_alloc,
    .alloc_zero = core_alloc_zero,
    .realloc = core_realloc,
    .free = core_free,
    .arena_create = core_arena_create,
    .arena_destroy = core_arena_destroy,
    .arena_alloc = core_arena_alloc,
    .arena_alloc_zero = core_arena_alloc_zero,
    .arena_mark = core_arena_mark,
    .arena_reset_to = core_arena_reset_to,
    .arena_reset = core_arena_reset,
    .get_thread_arena = core_get_thread_arena,
    .job_run = core_job_run,
    .job_wait = core_job_wait,
    .job_is_done = core_job_is_done,
    .job_get_progress = core_job_get_progress,
    .job_cancel = core_job_cancel,
    .job_release = core_job_release,
    .set_background_budget = core_set_background_budget,
    .job_get_worker_count = core_job_get_worker_count,
    .job_get_thread_index = core_job_get_thread_index,
    .atomic_load = core_atomic_load,
    .atomic_store = core_atomic_store,
    .atomic_add = core_atomic_add,
    .atomic_cas = core_atomic_cas,
    .mutex_lock = core_mutex_lock,
    .mutex_try_lock = core_mutex_try_lock,
    .mutex_unlock = core_mutex_unlock,
    .get_time = core_get_time,
    .rng_seed = core_rng_seed,
    .rng_u32 = core_rng_u32,
    .rng_float = core_rng_float,
    .rng_range = core_rng_range,
    .log = core_log,
    .vlog = core_vlog,
    .set_log_level = core_set_log_level,
    .on_log = core_on_log,
    .get_last_error = core_get_last_error,
    .get_version = core_get_version,
    .resource_id = core_resource_id,
    .new_resource_id = core_new_resource_id,
    .resource_fail = core_resource_fail,
    .on_resource_progress = core_on_resource_progress,
    .resources_load = core_resources_load,
    .resources_unload = core_resources_unload,
    .get_resource_state = core_get_resource_state,
    .data_create = core_data_create,
    .data_get = core_data_get,
};

void *cog_core_plugin(const void *current, uint32_t *out_version) {
    (void)current; // cog's core replaces whatever is there
    *out_version = COG_CORE_API_VERSION;
    return (void *)&api;
}
