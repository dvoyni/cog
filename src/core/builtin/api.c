// core's register function, the api it registers and its loader (architecture.md, Plugins).

#include "core/builtin/core.h"
#include "cog.h"

// The metrics' functions while profiling is off: none does anything, whatever it is given. cog_core_metrics_register,
// in metrics.c, puts those that count in their place.

static cog_metric metric_get_while_off(const char *, cog_metric_unit, bool) {
    return 0;
}

static void metric_add_while_off(cog_metric, double) {}

static double metric_read_while_off(cog_metric) {
    return 0;
}

static uint32_t metrics_read_while_off(cog_metric_value *, uint32_t, uint64_t *out_frame) {
    if (out_frame) *out_frame = 0;
    return 0;
}

static void metrics_end_frame_while_off(void) {}

static void metrics_format_while_off(char *text, size_t size) {
    if (text && size) *text = 0;
}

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
    .fail_at_call = core_fail_at_call,
    .fail_later = core_fail_later,
    .fail_engine = core_fail_engine,
    .handle_make = core_handle_make,
    .handle_put = core_handle_put,
    .handle_retire = core_handle_retire,
    .handle_fail_stale = core_handle_fail_stale,
    .resource_id = core_resource_id,
    .new_resource_id = core_new_resource_id,
    .resource_fail = core_resource_fail,
    .on_resource_progress = core_on_resource_progress,
    .resources_load = core_resources_load,
    .resources_unload = core_resources_unload,
    .get_resource_state = core_get_resource_state,
    .data_create = core_data_create,
    .data_get = core_data_get,
    .resource_get = core_resource_get,
    .resource_put = core_resource_put,
    .resource_put_part = core_resource_put_part,
    .resource_managed = core_resource_managed,
    .resource_id_of = core_resource_id_of,
    .resource_ready = core_resource_ready,
    .resource_failed = core_resource_failed,
    .resource_object = core_resource_object,
    .resource_object_why = core_resource_object_why,
    .resource_destroy = core_resource_destroy,
    .resource_embed = core_resource_embed,
    .resource_lost = core_resource_lost,
    .resource_awaited = core_resource_awaited,
    .resource_keep = core_resource_keep,
    .resource_pending = core_resource_pending,
    .resource_reload = core_resource_reload,
    .resource_reload_lost = core_resource_reload_lost,
    .loader_register = core_loader_register,
    .metric_get = metric_get_while_off,
    .metric_add = metric_add_while_off,
    .metric_read = metric_read_while_off,
    .metrics_read = metrics_read_while_off,
    .metrics_end_frame = metrics_end_frame_while_off,
    .metrics_format = metrics_format_while_off,
    .resources_wait = core_resources_wait,
    .string_keep = core_string_keep,
    .job_is_in_background = core_job_is_in_background,
    .spend_background_time = core_spend_background_time,
    .resource_run = core_resource_run,
    .resource_alloc = core_resource_alloc,
};

// cog's core, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_CORE_API_VERSION;
    return (void *)&api;
}

void cog_core_builtin_register(void) {
    cog_api_register(COG_CORE_API, construct_api, nullptr);
    core_loader_register("*", COG_LOADER_READ_FILE, cog_data_load, nullptr);
}
