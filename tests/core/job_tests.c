// Jobs on the workers: items run once each, waits that run items themselves, progress, cancelling and handle 0.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

#include <string.h>

// Workers are what most tests here need: single-thread mode and a machine of one core have none.
#define NEED_WORKERS()                                                                                                 \
    do {                                                                                                               \
        if (cog_job_get_worker_count() == 0) SKIP("no worker threads: single-thread mode or one core");                \
    } while (0)

// Holds items until opened, and counts the items that came to it.
static volatile uint32_t gate_open;
static _Atomic uint32_t at_gate;

static void close_gate(void) {
    gate_open = 0;
    at_gate = 0;
}

static void open_gate(void) {
    __atomic_store_n(&gate_open, 1, __ATOMIC_SEQ_CST);
}

#if !defined(__wasm__)
static void pass_gate(void) {
    at_gate++;
    while (!__atomic_load_n(&gate_open, __ATOMIC_SEQ_CST)) sleep_ms(1);
}

static bool held_at_gate(void *, uint32_t) {
    pass_gate();
    return true;
}

// Waits, for up to five seconds, until n items are at the gate.
static bool wait_at_gate(uint32_t n) {
    for (int i = 0; i < 5000 && at_gate < n; i++) sleep_ms(1);
    return at_gate == n;
}

// Polls job until it is done, for up to five seconds, without waiting on it, so only workers run its items.
static bool poll_until_done(cog_job job) {
    for (int i = 0; i < 5000 && !cog_job_is_done(job); i++) sleep_ms(1);
    return cog_job_is_done(job);
}
#endif

// ---- items run once each, with their payload

enum { many = 10000 };

static struct {
    _Atomic uint32_t calls[many];
    _Atomic uint32_t wrong_payloads;
} once;

static bool count_call(void *payload, uint32_t index) {
    if (payload != &once) once.wrong_payloads++;
    once.calls[index]++;
    return true;
}

TEST(a_job_of_ten_thousand_items_calls_each_index_once_with_its_payload) {
    memset(&once, 0, sizeof once);
    cog_job job = cog_job_run(count_call, &once, many, COG_JOB_HIGH);
    CHECK(job.id != 0);
    cog_job_wait(job);
    CHECK(cog_job_is_done(job));
    CHECK_EQ_UINT(many, cog_job_get_progress(job));
    CHECK_EQ_UINT(0, once.wrong_payloads);
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < many; i++) wrong += once.calls[i] != 1;
    CHECK_EQ_UINT(0, wrong);
}

TEST(a_job_of_no_items_is_done_at_once) {
    cog_job job = cog_job_run(count_call, &once, 0, COG_JOB_HIGH);
    CHECK(job.id != 0);
    CHECK(cog_job_is_done(job));
    CHECK_EQ_UINT(0, cog_job_get_progress(job));
    cog_job_wait(job);
}

TEST(a_null_fn_returns_job_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_job_run: fn is NULL");
    cog_job job = cog_job_run(nullptr, nullptr, 10, COG_JOB_HIGH);
    CHECK_EQ_UINT(0, job.id);
    CHECK(strstr(cog_get_last_error(), "cog_job_run: fn is NULL") != nullptr);
}

// ---- workers and thread indices

TEST(the_workers_are_the_cores_but_one_and_the_main_thread_is_index_0) {
#ifdef COG_SINGLE_THREAD
    CHECK_EQ_UINT(0, cog_job_get_worker_count());
#else
    // The system's own count, not cog_cpu_count, so the check holds cog to the system.
    CHECK_EQ_UINT((uint32_t)core_count() - 1, cog_job_get_worker_count());
#endif
    CHECK_EQ_UINT(0, cog_job_get_thread_index());
}

enum { max_workers = 1024 };

static struct {
    _Atomic uint32_t busy[max_workers + 1]; // items running on each thread index
    _Atomic uint32_t out_of_range, shared;
} indices;

static bool note_thread_index(void *, uint32_t) {
    uint32_t index = cog_job_get_thread_index();
    if (index < 1 || index > cog_job_get_worker_count()) {
        indices.out_of_range++;
        return true;
    }
    if (indices.busy[index]++ != 0) indices.shared++;
    for (volatile int i = 0; i < 2000; i++) {}
    indices.busy[index]--;
    return true;
}

TEST(items_on_workers_see_indices_1_to_the_worker_count_each_on_one_thread_at_a_time) {
    NEED_WORKERS();
#if !defined(__wasm__)
    if (cog_job_get_worker_count() > max_workers) SKIP("more than %d workers", max_workers);
    memset(&indices, 0, sizeof indices);
    cog_job job = cog_job_run(note_thread_index, nullptr, 20000, COG_JOB_HIGH);
    CHECK(poll_until_done(job));
    CHECK_EQ_UINT(0, indices.out_of_range);
    CHECK_EQ_UINT(0, indices.shared);
#endif
}

static _Atomic uint32_t off_main_thread;

static bool note_off_main_thread(void *, uint32_t) {
    if (cog_job_get_thread_index() != 0) off_main_thread++;
    return true;
}

TEST(with_every_worker_held_the_main_threads_wait_runs_the_job_itself_at_index_0) {
    NEED_WORKERS();
#if !defined(__wasm__)
    close_gate();
    uint32_t workers = cog_job_get_worker_count();
    cog_job held = cog_job_run(held_at_gate, nullptr, workers, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    off_main_thread = 0;
    cog_job job = cog_job_run(note_off_main_thread, nullptr, 100, COG_JOB_HIGH);
    cog_job_wait(job);
    open_gate();
    cog_job_wait(held);
    CHECK(cog_job_is_done(job));
    CHECK_EQ_UINT(100, cog_job_get_progress(job));
    CHECK_EQ_UINT(0, off_main_thread);
#endif
}

// ---- waits inside items

static _Atomic uint32_t inner_calls, inner_unfinished;

static bool count_inner(void *, uint32_t) {
    inner_calls++;
    return true;
}

static bool run_and_wait_inner(void *, uint32_t) {
    cog_job inner = cog_job_run(count_inner, nullptr, 100, COG_JOB_HIGH);
    cog_job_wait(inner);
    if (!cog_job_is_done(inner) || cog_job_get_progress(inner) != 100) inner_unfinished++;
    return true;
}

TEST(items_that_start_jobs_and_wait_on_them_finish) {
    inner_calls = 0;
    inner_unfinished = 0;
    cog_job outer = cog_job_run(run_and_wait_inner, nullptr, 64, COG_JOB_HIGH);
    cog_job_wait(outer);
    CHECK(cog_job_is_done(outer));
    CHECK_EQ_UINT(64, cog_job_get_progress(outer));
    CHECK_EQ_UINT(64 * 100, inner_calls);
    CHECK_EQ_UINT(0, inner_unfinished);
}

// ---- progress

#if !defined(__wasm__)
static bool sleep_a_moment(void *, uint32_t) {
    sleep_ms(1);
    return true;
}
#endif

TEST(progress_never_decreases_while_a_job_runs) {
    NEED_WORKERS();
#if !defined(__wasm__)
    enum { count = 500 };
    cog_job job = cog_job_run(sleep_a_moment, nullptr, count, COG_JOB_HIGH);
    uint32_t last = 0, decreases = 0, readings = 0;
    for (int i = 0; i < 5000 && !cog_job_is_done(job); i++) {
        uint32_t progress = cog_job_get_progress(job);
        if (progress < last || progress > count) decreases++;
        last = progress;
        readings++;
        sleep_ms(1);
    }
    cog_job_wait(job);
    CHECK(readings > 1);
    CHECK_EQ_UINT(0, decreases);
    CHECK_EQ_UINT(count, cog_job_get_progress(job));
#endif
}

// ---- cancelling

TEST(a_cancelled_job_finishes_its_started_items_starts_no_more_and_is_done) {
    NEED_WORKERS();
#if !defined(__wasm__)
    enum { count = 1000 };
    close_gate();
    uint32_t workers = cog_job_get_worker_count();
    cog_job job = cog_job_run(held_at_gate, nullptr, count, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    cog_job_cancel(job);
    CHECK(!cog_job_is_done(job));
    open_gate();
    cog_job_wait(job);
    CHECK(cog_job_is_done(job));
    uint32_t started = at_gate;
    CHECK(started < count);
    CHECK_EQ_UINT(started, cog_job_get_progress(job));
    sleep_ms(20);
    CHECK_EQ_UINT(started, at_gate);
    CHECK_EQ_UINT(started, cog_job_get_progress(job));
#endif
}

// ---- handles

TEST(job_0_is_not_done_has_no_progress_and_waits_return_at_once_silently) {
    cog_job none = {};
    CHECK(!cog_job_is_done(none));
    CHECK_EQ_UINT(0, cog_job_get_progress(none));
    cog_job_wait(none);
    cog_job_cancel(none);
}

TEST(a_finished_jobs_handle_reads_done_with_full_progress_later_without_a_log) {
    cog_job first = cog_job_run(count_inner, nullptr, 300, COG_JOB_HIGH);
    cog_job_wait(first);
    for (int i = 0; i < 200; i++) cog_job_wait(cog_job_run(count_inner, nullptr, 10, COG_JOB_HIGH));
    CHECK(cog_job_is_done(first));
    CHECK_EQ_UINT(300, cog_job_get_progress(first));
    cog_job_cancel(first);
    cog_job_wait(first);
    CHECK(cog_job_is_done(first));
    CHECK_EQ_UINT(300, cog_job_get_progress(first));
}

TEST(a_job_id_no_run_returned_is_stale_and_logged) {
    EXPECT_ERROR("cog_job_is_done: job 0x");
    CHECK(!cog_job_is_done((cog_job){0x123456789}));
}
