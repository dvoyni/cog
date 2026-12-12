// core's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Memory
void *cog_alloc(size_t) { return NULL; }
void *cog_alloc_zero(size_t) { return NULL; }
void *cog_realloc(void *, size_t) { return NULL; }
void cog_free(void *) {}
void cog_set_allocator(const cog_allocator *) {}
cog_arena *cog_arena_create(size_t) { return NULL; }
void cog_arena_destroy(cog_arena *) {}
void *cog_arena_alloc(cog_arena *, size_t, size_t) { return NULL; }
void *cog_arena_alloc_zero(cog_arena *, size_t, size_t) { return NULL; }
size_t cog_arena_mark(const cog_arena *) { return 0; }
void cog_arena_reset_to(cog_arena *, size_t) {}
void cog_arena_reset(cog_arena *) {}
cog_arena *cog_get_thread_arena(void) { return NULL; }

// Jobs
cog_job cog_job_run(cog_job_fn, void *, uint32_t, cog_job_priority) { return (cog_job){}; }
void cog_job_wait(cog_job) {}
bool cog_job_is_done(cog_job) { return false; }
uint32_t cog_job_get_progress(cog_job) { return 0; }
void cog_job_cancel(cog_job) {}
void cog_set_background_budget(float) {}
uint32_t cog_job_get_worker_count(void) { return 0; }
uint32_t cog_job_get_thread_index(void) { return 0; }

// Sync
uint64_t cog_atomic_load(volatile uint64_t *) { return 0; }
void cog_atomic_store(volatile uint64_t *, uint64_t) {}
uint64_t cog_atomic_add(volatile uint64_t *, uint64_t) { return 0; }
bool cog_atomic_cas(volatile uint64_t *, uint64_t, uint64_t) { return false; }
void cog_mutex_lock(cog_mutex *) {}
bool cog_mutex_try_lock(cog_mutex *) { return false; }
void cog_mutex_unlock(cog_mutex *) {}

// Time, random
double cog_get_time(void) { return 0; }
cog_rng cog_rng_seed(uint64_t) { return (cog_rng){}; }
uint32_t cog_rng_u32(cog_rng *) { return 0; }
float cog_rng_float(cog_rng *) { return 0; }
int32_t cog_rng_range(cog_rng *, int32_t, int32_t) { return 0; }

// Logging
void cog_log(cog_log_level, const char *, ...) {}
void cog_set_log_level(cog_log_level) {}
void cog_on_log(cog_log_fn, void *) {}

// Errors and version
const char *cog_get_last_error(void) { return ""; }
int cog_get_version(void) { return 0; }

// Resources
cog_resource cog_resource_id(const char *) { return (cog_resource){}; }
cog_resource cog_new_resource_id(void) { return (cog_resource){}; }
void cog_resource_fail(cog_resource, const char *, ...) {}
void cog_on_resource_request(const char *, bool, cog_resource_loader_fn, void *) {}
void cog_on_resource_progress(cog_resource_progress_fn, void *) {}
void cog_resources_load(const char *const *, uint32_t) {}
void cog_resources_unload(const char *const *, uint32_t) {}
cog_resource_state cog_get_resource_state(const char *) { return 0; }
void cog_data_create(cog_resource, cog_bytes) {}
cog_bytes cog_data_get(const char *) { return (cog_bytes){}; }
