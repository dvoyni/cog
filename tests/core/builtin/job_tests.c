// Jobs on the workers: items run once each, items that return false and run again, waits that run items themselves,
// progress, cancelling, releasing, the thread arena's reset around each item, handle 0, priorities, the background
// budget and single-thread mode.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"

#include <stdio.h>
#include <string.h>

// Workers are what most tests here need: single-thread mode and a machine of one core have none.
#define NEED_WORKERS()                                                                                                 \
    do {                                                                                                               \
        if (core_api->job_get_worker_count() == 0) SKIP("no worker threads: single-thread mode or one core");                \
    } while (0)

// The main thread's steps run items only where there are no workers to.
#define NEED_NO_WORKERS()                                                                                              \
    do {                                                                                                               \
        if (core_api->job_get_worker_count() != 0) SKIP("workers run the items: single-thread mode or one core only");       \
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

// Waits until n items are at the gate, however long that takes, and gives whether no more than n came.
static bool wait_at_gate(uint32_t n) {
    while (at_gate < n) sleep_ms(1);
    return at_gate == n;
}

// Polls job until it is done, however long that takes, without waiting on it, so only workers run its items.
static void poll_until_done(cog_job job) {
    while (!core_api->job_is_done(job)) sleep_ms(1);
}

// Holds n workers at the gate in the job *held, so only the others run items. False if they did not all come.
static bool hold_workers(uint32_t n, cog_job *held) {
    close_gate();
    *held = core_api->job_run(held_at_gate, nullptr, n, COG_JOB_HIGH);
    return wait_at_gate(n);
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
    cog_job job = core_api->job_run(count_call, &once, many, COG_JOB_HIGH);
    CHECK(job.id != 0);
    core_api->job_wait(job);
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(many, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, once.wrong_payloads);
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < many; i++) wrong += once.calls[i] != 1;
    CHECK_EQ_UINT(0, wrong);
}

TEST(a_job_of_no_items_is_done_at_once) {
    cog_job job = core_api->job_run(count_call, &once, 0, COG_JOB_HIGH);
    CHECK(job.id != 0);
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(0, core_api->job_get_progress(job));
    core_api->job_wait(job);
}

TEST(a_null_fn_returns_job_0_and_sets_the_last_error) {
    EXPECT_ERROR("core_api->job_run: fn is NULL");
    cog_job job = core_api->job_run(nullptr, nullptr, 10, COG_JOB_HIGH);
    CHECK_EQ_UINT(0, job.id);
    CHECK(strstr(core_api->get_last_error(), "core_api->job_run: fn is NULL") != nullptr);
}

TEST(a_priority_neither_high_nor_background_returns_job_0_and_sets_the_last_error) {
    EXPECT_ERROR("core_api->job_run: priority 2 is not a cog_job_priority");
    cog_job job = core_api->job_run(count_call, &once, 10, (cog_job_priority)2);
    CHECK_EQ_UINT(0, job.id);
    CHECK(strstr(core_api->get_last_error(), "core_api->job_run: priority 2") != nullptr);
}

// ---- workers and thread indices

TEST(the_workers_are_the_cores_but_one_and_the_main_thread_is_index_0) {
#ifdef COG_SINGLE_THREAD
    CHECK_EQ_UINT(0, core_api->job_get_worker_count());
#else
    // The system's own count, not cog_cpu_count, so the check holds cog to the system.
    CHECK_EQ_UINT((uint32_t)core_count() - 1, core_api->job_get_worker_count());
#endif
    CHECK_EQ_UINT(0, core_api->job_get_thread_index());
}

enum { max_workers = 1024 };

static struct {
    _Atomic uint32_t busy[max_workers + 1]; // items running on each thread index
    _Atomic uint32_t out_of_range, shared;
} indices;

static bool note_thread_index(void *, uint32_t) {
    uint32_t index = core_api->job_get_thread_index();
    if (index < 1 || index > core_api->job_get_worker_count()) {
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
    if (core_api->job_get_worker_count() > max_workers) SKIP("more than %d workers", max_workers);
    memset(&indices, 0, sizeof indices);
    cog_job job = core_api->job_run(note_thread_index, nullptr, 20000, COG_JOB_HIGH);
    poll_until_done(job);
    CHECK_EQ_UINT(0, indices.out_of_range);
    CHECK_EQ_UINT(0, indices.shared);
#endif
}

static _Atomic uint32_t off_main_thread;

static bool note_off_main_thread(void *, uint32_t) {
    if (core_api->job_get_thread_index() != 0) off_main_thread++;
    return true;
}

TEST(with_every_worker_held_the_main_threads_wait_runs_the_job_itself_at_index_0) {
    NEED_WORKERS();
#if !defined(__wasm__)
    close_gate();
    uint32_t workers = core_api->job_get_worker_count();
    cog_job held = core_api->job_run(held_at_gate, nullptr, workers, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    off_main_thread = 0;
    cog_job job = core_api->job_run(note_off_main_thread, nullptr, 100, COG_JOB_HIGH);
    core_api->job_wait(job);
    open_gate();
    core_api->job_wait(held);
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(100, core_api->job_get_progress(job));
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
    cog_job inner = core_api->job_run(count_inner, nullptr, 100, COG_JOB_HIGH);
    core_api->job_wait(inner);
    if (!core_api->job_is_done(inner) || core_api->job_get_progress(inner) != 100) inner_unfinished++;
    return true;
}

TEST(items_that_start_jobs_and_wait_on_them_finish) {
    inner_calls = 0;
    inner_unfinished = 0;
    cog_job outer = core_api->job_run(run_and_wait_inner, nullptr, 64, COG_JOB_HIGH);
    core_api->job_wait(outer);
    CHECK(core_api->job_is_done(outer));
    CHECK_EQ_UINT(64, core_api->job_get_progress(outer));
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
    cog_job job = core_api->job_run(sleep_a_moment, nullptr, count, COG_JOB_HIGH);
    uint32_t last = 0, decreases = 0;
    while (!core_api->job_is_done(job)) {
        uint32_t progress = core_api->job_get_progress(job);
        if (progress < last || progress > count) decreases++;
        last = progress;
        sleep_ms(1);
    }
    core_api->job_wait(job);
    CHECK_EQ_UINT(0, decreases);
    CHECK_EQ_UINT(count, core_api->job_get_progress(job));
#endif
}

// ---- cancelling

TEST(a_cancelled_job_finishes_its_started_items_starts_no_more_and_is_done) {
    NEED_WORKERS();
#if !defined(__wasm__)
    enum { count = 1000 };
    close_gate();
    uint32_t workers = core_api->job_get_worker_count();
    cog_job job = core_api->job_run(held_at_gate, nullptr, count, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    core_api->job_cancel(job);
    CHECK(!core_api->job_is_done(job));
    open_gate();
    core_api->job_wait(job);
    CHECK(core_api->job_is_done(job));
    uint32_t started = at_gate;
    CHECK(started < count);
    CHECK_EQ_UINT(started, core_api->job_get_progress(job));
#endif
}

// ---- handles

TEST(job_0_is_not_done_has_no_progress_and_waits_return_at_once_silently) {
    cog_job none = {};
    CHECK(!core_api->job_is_done(none));
    CHECK_EQ_UINT(0, core_api->job_get_progress(none));
    core_api->job_wait(none);
    core_api->job_cancel(none);
}

TEST(a_finished_jobs_handle_reads_done_with_full_progress_later_without_a_log) {
    cog_job first = core_api->job_run(count_inner, nullptr, 300, COG_JOB_HIGH);
    core_api->job_wait(first);
    for (int i = 0; i < 200; i++) core_api->job_wait(core_api->job_run(count_inner, nullptr, 10, COG_JOB_HIGH));
    CHECK(core_api->job_is_done(first));
    CHECK_EQ_UINT(300, core_api->job_get_progress(first));
    core_api->job_cancel(first);
    core_api->job_wait(first);
    CHECK(core_api->job_is_done(first));
    CHECK_EQ_UINT(300, core_api->job_get_progress(first));
}

TEST(a_job_id_no_run_returned_is_stale_and_logged) {
    EXPECT_ERROR("core_api->job_is_done: job 0x");
    CHECK(!core_api->job_is_done((cog_job){0x123456789}));
}

// ---- releasing

TEST(a_released_finished_jobs_handle_is_stale_reads_zero_values_and_logs_each_call_setting_the_last_error) {
    cog_job job = core_api->job_run(count_inner, nullptr, 50, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    EXPECT_ERROR("core_api->job_is_done: job 0x");
    CHECK(!core_api->job_is_done(job));
    CHECK(strstr(core_api->get_last_error(), "core_api->job_is_done: job 0x") != nullptr);
    CHECK(strstr(core_api->get_last_error(), "is stale") != nullptr);
    EXPECT_ERROR("core_api->job_get_progress: job 0x");
    CHECK_EQ_UINT(0, core_api->job_get_progress(job));
    CHECK(strstr(core_api->get_last_error(), "core_api->job_get_progress: job 0x") != nullptr);
}

static _Atomic uint32_t detached_returns;

static bool held_then_counted(void *, uint32_t) {
#if !defined(__wasm__)
    pass_gate();
#endif
    detached_returns++;
    return true;
}

TEST(a_released_running_job_runs_every_item_to_the_end_without_a_log_and_gives_up_its_slot) {
    NEED_WORKERS();
#if !defined(__wasm__)
    enum { count = 200 };
    close_gate();
    detached_returns = 0;
    uint32_t workers = core_api->job_get_worker_count();
    cog_job job = core_api->job_run(held_then_counted, nullptr, count, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    core_api->job_release(job);
    open_gate();
    while (detached_returns < count) sleep_ms(1);
    CHECK_EQ_UINT(count, detached_returns);
    CHECK_EQ_UINT(count, at_gate);
    // The next job takes the slot back under a new counter.
    cog_job next = core_api->job_run(count_inner, nullptr, 1, COG_JOB_HIGH);
    CHECK_EQ_UINT((uint32_t)job.id, (uint32_t)next.id);
    CHECK(next.id > job.id);
    core_api->job_wait(next);
    core_api->job_release(next);
#endif
}

// What a test's own sink heard at COG_LOG_ERROR: how many errors, and the last.
static struct {
    int count;
    char last[256];
} heard;

static void record_error(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR) return;
    heard.count++;
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

TEST(releasing_job_0_does_nothing_silently_and_releasing_a_job_twice_logs_one_stale_use) {
    core_api->job_release((cog_job){});
    cog_job job = core_api->job_run(count_inner, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    heard.count = 0;
    core_api->on_log(record_error, nullptr);
    core_api->job_release(job);
    CHECK_EQ_INT(1, heard.count);
    CHECK(strstr(heard.last, "core_api->job_release: job 0x") != nullptr);
    CHECK(strstr(heard.last, "is stale") != nullptr);
    CHECK(strstr(core_api->get_last_error(), "core_api->job_release: job 0x") != nullptr);
}

// Runs a job of ten items, waits on it and releases it, as a log sink writing its log out on a job would.
static void run_a_job(void) {
    cog_job job = core_api->job_run(count_inner, nullptr, 10, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

static void record_error_running_a_job(void *, cog_log_level level, const char *message) {
    record_error(nullptr, level, message);
    if (level >= COG_LOG_ERROR) run_a_job();
}

typedef void (*stale_call)(cog_job job);

static void call_is_done(cog_job job) {
    core_api->job_is_done(job);
}

static void call_get_progress(cog_job job) {
    core_api->job_get_progress(job);
}

static void call_cancel(cog_job job) {
    core_api->job_cancel(job);
}

static void call_wait(cog_job job) {
    core_api->job_wait(job);
}

static void call_release(cog_job job) {
    core_api->job_release(job);
}

TEST(a_log_sink_running_jobs_hears_each_job_calls_stale_use_with_the_last_error_set) {
    static const struct {
        stale_call call;
        const char *message;
    } calls[] = {
        {call_is_done, "core_api->job_is_done: job 0x"}, {call_get_progress, "core_api->job_get_progress: job 0x"},
        {call_cancel, "core_api->job_cancel: job 0x"}, {call_wait, "core_api->job_wait: job 0x"},
        {call_release, "core_api->job_release: job 0x"},
    };
    enum { call_count = sizeof calls / sizeof calls[0] };
    cog_job job = core_api->job_run(count_inner, nullptr, 10, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    heard.count = 0;
    core_api->on_log(record_error_running_a_job, nullptr);
    for (int i = 0; i < call_count; i++) {
        calls[i].call(job);
        CHECK_EQ_INT(i + 1, heard.count);
        CHECK(strstr(heard.last, calls[i].message) == heard.last);
        CHECK(strstr(heard.last, "is stale") != nullptr);
        CHECK(strstr(core_api->get_last_error(), calls[i].message) == core_api->get_last_error());
    }
    // Repeats set the last error too.
    for (int i = 0; i < call_count; i++) {
        calls[i].call(job);
        CHECK(strstr(core_api->get_last_error(), calls[i].message) == core_api->get_last_error());
    }
}

enum { million = 1000000, few_slots = 4 };

TEST(a_million_jobs_run_and_released_one_after_another_keep_a_few_slots_and_never_repeat_a_handle) {
    uint32_t slots[few_slots];
    uint64_t last[few_slots];
    uint32_t used = 0, beyond = 0, repeats = 0;
    for (uint32_t i = 0; i < million; i++) {
        // Most have no items, done at once, so the test takes a moment; every 1024th runs one.
        cog_job job = core_api->job_run(count_inner, nullptr, i % 1024 == 0, COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
        // A slot's handles come back under a counter grown past the one before, so they only rise.
        uint32_t slot = (uint32_t)job.id, at = 0;
        while (at < used && slots[at] != slot) at++;
        if (at == used) {
            if (used == few_slots) {
                beyond++;
                continue;
            }
            slots[used++] = slot;
        } else if (job.id <= last[at]) {
            repeats++;
        }
        last[at] = job.id;
    }
    CHECK_EQ_UINT(0, beyond);
    CHECK_EQ_UINT(0, repeats);
}

TEST(a_job_never_released_reads_done_with_its_count_while_others_are_released_without_a_log) {
    cog_job kept = core_api->job_run(count_inner, nullptr, 70, COG_JOB_HIGH);
    core_api->job_wait(kept);
    for (int i = 0; i < 200; i++) {
        cog_job job = core_api->job_run(count_inner, nullptr, 10, COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
    }
    CHECK(core_api->job_is_done(kept));
    CHECK_EQ_UINT(70, core_api->job_get_progress(kept));
}

// ---- items that return false

enum { again_items = 16, again_calls = 4 };

static struct {
    _Atomic uint32_t calls[again_items];
    _Atomic uint32_t busy[again_items];
    _Atomic uint32_t overlaps, returned_true;
} again;

// Returns false three times, then true, each call taking a moment so that a second call at once would show.
static bool true_on_fourth_call(void *, uint32_t index) {
    if (again.busy[index]++ != 0) again.overlaps++;
    uint32_t call = ++again.calls[index];
#if !defined(__wasm__)
    sleep_ms(1);
#endif
    again.busy[index]--;
    if (call < again_calls) return false;
    again.returned_true++;
    return true;
}

TEST(an_item_returning_false_three_times_is_called_four_times_never_at_once_and_counted_once) {
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&again, 0, sizeof again);
    cog_job job = core_api->job_run(true_on_fourth_call, nullptr, again_items, COG_JOB_HIGH);
    uint32_t progress_ahead = 0;
    while (!core_api->job_is_done(job)) {
        uint32_t progress = core_api->job_get_progress(job);
        if (progress > again.returned_true) progress_ahead++;
        sleep_ms(1);
    }
    uint32_t wrong_calls = 0;
    for (uint32_t i = 0; i < again_items; i++) wrong_calls += again.calls[i] != again_calls;
    CHECK_EQ_UINT(0, wrong_calls);
    CHECK_EQ_UINT(0, again.overlaps);
    CHECK_EQ_UINT(0, progress_ahead);
    CHECK_EQ_UINT(again_items, core_api->job_get_progress(job));
#endif
}

static volatile uint32_t released;
static _Atomic uint32_t calls_until_released;

static bool false_until_released(void *, uint32_t) {
    calls_until_released++;
    return __atomic_load_n(&released, __ATOMIC_SEQ_CST) != 0;
}

TEST(while_an_item_waits_to_be_called_again_another_jobs_items_run_to_completion) {
    NEED_WORKERS();
#if !defined(__wasm__)
    released = 0;
    calls_until_released = 0;
    cog_job waiting = core_api->job_run(false_until_released, nullptr, 1, COG_JOB_HIGH);
    while (calls_until_released == 0) sleep_ms(1);
    memset(&once, 0, sizeof once);
    cog_job other = core_api->job_run(count_call, &once, 1000, COG_JOB_HIGH);
    poll_until_done(other);
    CHECK_EQ_UINT(1000, core_api->job_get_progress(other));
    CHECK(!core_api->job_is_done(waiting));
    CHECK_EQ_UINT(0, core_api->job_get_progress(waiting));
    __atomic_store_n(&released, 1, __ATOMIC_SEQ_CST);
    poll_until_done(waiting);
    CHECK_EQ_UINT(1, core_api->job_get_progress(waiting));
#endif
}

TEST(a_cancelled_jobs_item_that_returned_false_is_called_until_it_returns_true) {
    NEED_WORKERS();
#if !defined(__wasm__)
    released = 0;
    calls_until_released = 0;
    cog_job job = core_api->job_run(false_until_released, nullptr, 1, COG_JOB_HIGH);
    while (calls_until_released == 0) sleep_ms(1);
    core_api->job_cancel(job);
    uint32_t calls = calls_until_released;
    while (calls_until_released < calls + 2) sleep_ms(1);
    CHECK(!core_api->job_is_done(job));
    __atomic_store_n(&released, 1, __ATOMIC_SEQ_CST);
    poll_until_done(job);
    CHECK_EQ_UINT(1, core_api->job_get_progress(job));
#endif
}

static _Atomic uint32_t wait_errors, other_errors;

// Counts the errors core_api->job_wait logs and the others, running a job on each as a sink writing its log out on one would.
static void count_wait_errors(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    if (strstr(message, "core_api->job_wait") == message)
        wait_errors++;
    else
        other_errors++;
    run_a_job();
}

TEST(waiting_on_a_job_whose_items_return_false_returns_once_done_logging_no_error_but_the_waits) {
    // In single-thread mode such a wait returns with the job unfinished, tested below. The wait logs only if it finds
    // an item's false return before the job is done, and the workers may finish it first, so its log goes unchecked.
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&again, 0, sizeof again);
    other_errors = 0;
    core_api->on_log(count_wait_errors, nullptr);
    cog_job job = core_api->job_run(true_on_fourth_call, nullptr, again_items, COG_JOB_HIGH);
    core_api->job_wait(job);
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(again_items, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, other_errors);
#endif
}

// ---- the thread arena

enum { arena_items = 200 };

static struct {
    size_t first_mark[max_workers + 1]; // each thread's mark when its first item came, plus 1; 0 for none yet
    _Atomic uint32_t moved;             // items that found their thread's mark moved since its first
    _Atomic uint32_t out_of_range;
} marks;

// Notes the thread arena's mark it was called at, then allocates, every fifth item more than a block.
static bool allocate_from_the_thread_arena(void *, uint32_t index) {
    uint32_t thread = core_api->job_get_thread_index();
    if (thread > max_workers) {
        marks.out_of_range++;
        return true;
    }
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    if (marks.first_mark[thread] == 0)
        marks.first_mark[thread] = mark + 1;
    else if (marks.first_mark[thread] != mark + 1)
        marks.moved++;
    size_t size = index % 5 == 0 ? 100 * 1024 : 100 + index;
    memset(core_api->arena_alloc(arena, size, 16), 0xcd, size);
    return true;
}

TEST(the_thread_arenas_mark_is_the_same_before_and_after_each_item_call) {
    memset(&marks, 0, sizeof marks);
    cog_arena *arena = core_api->get_thread_arena();
    size_t before = core_api->arena_mark(arena);
    core_api->arena_alloc(arena, 64, 8);
    size_t outer = core_api->arena_mark(arena);
    cog_job job = core_api->job_run(allocate_from_the_thread_arena, nullptr, arena_items, COG_JOB_HIGH);
    core_api->job_wait(job);
    CHECK_EQ_UINT(arena_items, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, marks.out_of_range);
    CHECK_EQ_UINT(0, marks.moved);
    CHECK_EQ_UINT(outer, core_api->arena_mark(arena));
    if (marks.first_mark[0]) CHECK_EQ_UINT(outer + 1, marks.first_mark[0]);
    core_api->arena_reset_to(arena, before);
}

static struct {
    _Atomic uint32_t inner_on_its_thread, damaged;
    uint32_t thread;
} nested;

static bool allocate_on_the_outer_thread(void *, uint32_t index) {
    if (core_api->job_get_thread_index() == nested.thread) nested.inner_on_its_thread++;
    size_t size = index % 5 == 0 ? 100 * 1024 : 4000;
    memset(core_api->arena_alloc(core_api->get_thread_arena(), size, 16), 0xcd, size);
    return true;
}

// Allocates and fills memory from its thread arena, waits on a job whose items allocate too, then checks it.
static bool allocate_then_wait_on_allocating_items(void *, uint32_t) {
    nested.thread = core_api->job_get_thread_index();
    cog_arena *arena = core_api->get_thread_arena();
    enum { size = 1000 };
    unsigned char *mine = core_api->arena_alloc(arena, size, 16);
    memset(mine, 0xab, size);
    size_t mark = core_api->arena_mark(arena);
    core_api->job_wait(core_api->job_run(allocate_on_the_outer_thread, nullptr, 50, COG_JOB_HIGH));
    if (core_api->arena_mark(arena) != mark) nested.damaged++;
    for (int i = 0; i < size; i++) nested.damaged += mine[i] != 0xab;
    return true;
}

TEST(an_item_waiting_on_items_run_on_its_thread_finds_its_thread_arena_memory_intact) {
    memset(&nested, 0, sizeof nested);
#if !defined(__wasm__)
    // With every worker held, the main thread's wait runs the item, and the item's wait runs the inner items.
    cog_job held;
    CHECK(hold_workers(core_api->job_get_worker_count(), &held));
#endif
    cog_job outer = core_api->job_run(allocate_then_wait_on_allocating_items, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(outer);
#if !defined(__wasm__)
    open_gate();
    core_api->job_wait(held);
#endif
    CHECK(core_api->job_is_done(outer));
    CHECK_EQ_UINT(50, nested.inner_on_its_thread);
    CHECK_EQ_UINT(0, nested.damaged);
}

static struct {
    _Atomic uint32_t calls;
    size_t first_mark;
    void *first_block;
    uint32_t first_thread;
    bool released, same_thread;
} lost;

static bool allocate_then_return_false_once(void *, uint32_t) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    void *block = core_api->arena_alloc(arena, 1000, 16);
    if (lost.calls++ == 0) {
        lost.first_mark = mark;
        lost.first_block = block;
        lost.first_thread = core_api->job_get_thread_index();
        return false;
    }
    lost.same_thread = core_api->job_get_thread_index() == lost.first_thread;
    lost.released = mark == lost.first_mark && block == lost.first_block;
    return true;
}

TEST(an_item_returning_false_finds_its_earlier_thread_arena_memory_released_on_its_next_call) {
    // The item is polled, not waited on, so a worker calls it.
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&lost, 0, sizeof lost);
    // Every worker but one held, so that one makes both calls.
    cog_job held;
    CHECK(hold_workers(core_api->job_get_worker_count() - 1, &held));
    cog_job job = core_api->job_run(allocate_then_return_false_once, nullptr, 1, COG_JOB_HIGH);
    poll_until_done(job);
    open_gate();
    core_api->job_wait(held);
    CHECK_EQ_UINT(2, lost.calls);
    CHECK(lost.same_thread);
    CHECK(lost.released);
#endif
}

// ---- priorities

enum { ordered_items = 50 };

static struct {
    volatile uint32_t opened;     // items of held_until_opened below this index pass
    _Atomic uint32_t high_calls;  // high-priority items called so far
    _Atomic uint32_t early;       // background items called while a high-priority one was left
    _Atomic uint32_t on_waiter;   // background items called on the main thread
} order;

// Counted at the gate like held_at_gate's, but let through by index.
static bool held_until_opened(void *, uint32_t index) {
    at_gate++;
#if !defined(__wasm__)
    while (__atomic_load_n(&order.opened, __ATOMIC_SEQ_CST) <= index) sleep_ms(1);
#endif
    return true;
}

static bool count_high_call(void *, uint32_t) {
    order.high_calls++;
    return true;
}

static bool note_background_call(void *, uint32_t) {
    if (order.high_calls < ordered_items) order.early++;
    if (core_api->job_get_thread_index() == 0) order.on_waiter++;
    return true;
}

TEST(a_worker_takes_every_high_priority_item_before_a_background_one_queued_before_them) {
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&order, 0, sizeof order);
    // Every worker held, then one let go, so the order is that one's.
    uint32_t workers = core_api->job_get_worker_count();
    close_gate();
    cog_job held = core_api->job_run(held_until_opened, nullptr, workers, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    cog_job background = core_api->job_run(note_background_call, nullptr, ordered_items, COG_JOB_BACKGROUND);
    cog_job high = core_api->job_run(count_high_call, nullptr, ordered_items, COG_JOB_HIGH);
    __atomic_store_n(&order.opened, 1, __ATOMIC_SEQ_CST);
    poll_until_done(background);
    poll_until_done(high);
    __atomic_store_n(&order.opened, workers, __ATOMIC_SEQ_CST);
    core_api->job_wait(held);
    CHECK_EQ_UINT(ordered_items, order.high_calls);
    CHECK_EQ_UINT(0, order.early);
#endif
}

TEST(a_thread_waiting_on_a_high_priority_job_runs_no_background_item) {
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&order, 0, sizeof order);
    cog_job held;
    CHECK(hold_workers(core_api->job_get_worker_count(), &held));
    cog_job background = core_api->job_run(note_background_call, nullptr, ordered_items, COG_JOB_BACKGROUND);
    cog_job high = core_api->job_run(count_high_call, nullptr, ordered_items, COG_JOB_HIGH);
    core_api->job_wait(high);
    uint32_t background_progress = core_api->job_get_progress(background);
    open_gate();
    core_api->job_wait(held);
    CHECK(core_api->job_is_done(high));
    CHECK_EQ_UINT(0, background_progress);
    poll_until_done(background);
    CHECK_EQ_UINT(0, order.on_waiter);
#endif
}

TEST(a_wait_on_a_background_job_runs_its_items_itself_when_no_worker_is_free) {
    off_main_thread = 0;
#if !defined(__wasm__)
    cog_job held = {};
    if (core_api->job_get_worker_count() > 0) CHECK(hold_workers(core_api->job_get_worker_count(), &held));
#endif
    cog_job job = core_api->job_run(note_off_main_thread, nullptr, 100, COG_JOB_BACKGROUND);
    core_api->job_wait(job);
#if !defined(__wasm__)
    open_gate();
    core_api->job_wait(held);
#endif
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(100, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, off_main_thread);
}

// ---- single-thread mode's waits and the high-priority items an update left

TEST(in_single_thread_mode_items_run_at_index_0_and_a_waited_high_priority_job_is_done) {
    NEED_NO_WORKERS();
    off_main_thread = 0;
    cog_job job = core_api->job_run(note_off_main_thread, nullptr, 100, COG_JOB_HIGH);
    core_api->job_wait(job);
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(100, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, off_main_thread);
    CHECK_EQ_UINT(0, core_api->job_get_worker_count());
}

TEST(in_single_thread_mode_a_wait_on_a_job_whose_item_returned_false_logs_once_and_returns_it_unfinished) {
#ifndef COG_SINGLE_THREAD
    SKIP("single-thread mode only");
#endif
    memset(&again, 0, sizeof again);
    wait_errors = 0;
    other_errors = 0;
    core_api->on_log(count_wait_errors, nullptr);
    cog_job job = core_api->job_run(true_on_fourth_call, nullptr, again_items, COG_JOB_HIGH);
    core_api->job_wait(job);
    CHECK(!core_api->job_is_done(job));
    CHECK_EQ_UINT(0, core_api->job_get_progress(job));
    CHECK_EQ_UINT(1, wait_errors);
    CHECK_EQ_UINT(0, other_errors);
    CHECK(strstr(core_api->get_last_error(), "core_api->job_wait: job 0x") == core_api->get_last_error());
    // The items the update left run after it, those that return false once per call.
    for (int i = 0; i < again_calls + 1 && !core_api->job_is_done(job); i++) cog_job_run_high_items();
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(again_items, core_api->job_get_progress(job));
}

TEST(without_workers_high_priority_items_left_unwaited_run_at_the_next_run_high_items_call) {
    NEED_NO_WORKERS();
    memset(&once, 0, sizeof once);
    cog_job high = core_api->job_run(count_call, &once, 100, COG_JOB_HIGH);
    cog_job background = core_api->job_run(count_call, &once, 1, COG_JOB_BACKGROUND);
    CHECK_EQ_UINT(0, core_api->job_get_progress(high));
    cog_job_run_high_items();
    CHECK(core_api->job_is_done(high));
    CHECK_EQ_UINT(100, core_api->job_get_progress(high));
    CHECK_EQ_UINT(0, core_api->job_get_progress(background));
    core_api->job_wait(background);
    CHECK(core_api->job_is_done(background));
}

// ---- the background budget, on a clock the items move

static _Atomic double fake_now;     // the clock's time, in seconds
static volatile double item_seconds; // how far each item moves it

static double fake_clock(void) {
    return fake_now;
}

static bool take_item_seconds(void *, uint32_t) {
    fake_now += item_seconds;
    return true;
}

// Sets the budget, how long each item takes, and the clock's start.
static void time_items(float budget, double seconds) {
    core_api->set_background_budget(budget);
    item_seconds = seconds;
    fake_now = 1000;
}

// A frame's background step, with a budget of its own.
static void run_background_step(void) {
    cog_job_renew_background_budget();
    cog_job_run_background(fake_clock);
}

// Runs frames until job is done, up to 100, and gives how many.
static uint32_t frames_until_done(cog_job job) {
    uint32_t frames = 0;
    while (!core_api->job_is_done(job) && frames < 100) {
        run_background_step();
        frames++;
    }
    return frames;
}

TEST(without_workers_a_frames_background_step_runs_items_until_the_budget_is_spent) {
    NEED_NO_WORKERS();
    time_items(4, 1);
    cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    CHECK_EQ_UINT(0, core_api->job_get_progress(job));
    run_background_step();
    CHECK_EQ_UINT(4, core_api->job_get_progress(job));
    CHECK_EQ_FLOAT(1004, fake_now, 0);
    run_background_step();
    CHECK_EQ_UINT(8, core_api->job_get_progress(job));
    run_background_step();
    CHECK(core_api->job_is_done(job));
    CHECK_EQ_UINT(10, core_api->job_get_progress(job));
}

TEST(without_workers_an_item_started_within_the_budget_finishes_past_it) {
    NEED_NO_WORKERS();
    time_items(4, 3);
    cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    run_background_step();
    CHECK_EQ_UINT(2, core_api->job_get_progress(job));
    CHECK_EQ_FLOAT(1006, fake_now, 0);
    CHECK_EQ_UINT(4, frames_until_done(job));
}

TEST(without_workers_two_background_jobs_together_take_one_budget_per_frame) {
    NEED_NO_WORKERS();
    time_items(4, 1);
    cog_job first = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    cog_job second = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    run_background_step();
    CHECK_EQ_UINT(4, core_api->job_get_progress(first) + core_api->job_get_progress(second));
    // Items of 3 s cross the budget with the second.
    item_seconds = 3;
    double before = fake_now;
    run_background_step();
    CHECK_EQ_UINT(6, core_api->job_get_progress(first) + core_api->job_get_progress(second));
    CHECK_EQ_FLOAT(before + 6, fake_now, 0);
    frames_until_done(first);
    frames_until_done(second);
    CHECK_EQ_UINT(20, core_api->job_get_progress(first) + core_api->job_get_progress(second));
}

TEST(a_background_job_polled_across_frames_finishes_its_progress_reaching_its_count) {
    time_items(4, 1);
    cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    uint32_t last = 0, decreases = 0, frames = 0;
    for (; !core_api->job_is_done(job); frames++) {
        run_background_step();
        uint32_t progress = core_api->job_get_progress(job);
        if (progress < last) decreases++;
        last = progress;
#if !defined(__wasm__)
        if (core_api->job_get_worker_count() > 0) sleep_ms(1);
#endif
    }
    CHECK_EQ_UINT(10, core_api->job_get_progress(job));
    CHECK_EQ_UINT(0, decreases);
    if (core_api->job_get_worker_count() == 0) CHECK_EQ_UINT(3, frames);
}

TEST(without_workers_a_background_item_returning_false_is_called_again_in_the_next_frame) {
    NEED_NO_WORKERS();
    memset(&again, 0, sizeof again);
    time_items(1000, 1);
    cog_job job = core_api->job_run(true_on_fourth_call, nullptr, 1, COG_JOB_BACKGROUND);
    CHECK_EQ_UINT(again_calls, frames_until_done(job));
    CHECK_EQ_UINT(again_calls, again.calls[0]);
}

TEST(a_negative_budget_changes_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("core_api->set_background_budget: seconds is -1, not 0 or more");
    time_items(4, 1);
    core_api->set_background_budget(-1);
    CHECK(strstr(core_api->get_last_error(), "core_api->set_background_budget: seconds is -1") == core_api->get_last_error());
    if (core_api->job_get_worker_count() != 0) return; // the budget shows only without workers
    cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    run_background_step();
    CHECK_EQ_UINT(4, core_api->job_get_progress(job));
    frames_until_done(job);
}

TEST(time_a_plugin_spends_comes_off_the_frames_budget_before_its_items_and_the_next_frame_begins_anew) {
    EXPECT_ERROR("core_api->spend_background_time: seconds is -1, not 0 or more");
    time_items(4, 1);
    cog_job_renew_background_budget();
    CHECK(core_api->spend_background_time(3));
    CHECK(!core_api->spend_background_time(-1));
    CHECK(core_api->spend_background_time(0));
    if (core_api->job_get_worker_count() == 0) {
        cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
        cog_job_run_background(fake_clock);
        CHECK_EQ_UINT(1, core_api->job_get_progress(job));
        CHECK(!core_api->spend_background_time(0));
        frames_until_done(job);
    } else {
        CHECK(!core_api->spend_background_time(1));
    }
    cog_job_renew_background_budget();
    CHECK(core_api->spend_background_time(0));
    core_api->set_background_budget(0);
    CHECK(!core_api->spend_background_time(0));
}

// Takes a second, and spends another that the clock does not see.
static bool spend_unseen_second(void *, uint32_t) {
    fake_now += 1;
    core_api->spend_background_time(1);
    return true;
}

TEST(without_workers_time_an_item_spends_comes_off_the_budget_beside_what_it_took) {
    NEED_NO_WORKERS();
    time_items(4, 1);
    cog_job job = core_api->job_run(spend_unseen_second, nullptr, 10, COG_JOB_BACKGROUND);
    run_background_step();
    CHECK_EQ_UINT(2, core_api->job_get_progress(job));
    frames_until_done(job);
}

TEST_CHILD(runs_a_background_step_on_the_default_budget) {
    cog_plugin_register_builtins();
    test_get_apis();
    // Items of 1/1024 s, never setting the budget: 4 ms takes 4.096 of them, so the fifth crosses it.
    item_seconds = 1.0 / 1024;
    cog_job job = core_api->job_run(take_item_seconds, nullptr, 10, COG_JOB_BACKGROUND);
    run_background_step();
    CHECK_EQ_UINT(5, core_api->job_get_progress(job));
}

TEST(without_workers_the_default_budget_is_4_ms) {
    NEED_NO_WORKERS();
    struct test_child child;
    SPAWN(runs_a_background_step_on_the_default_budget, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// What a background job's item, and the item of a high-priority job it starts and waits for, saw of
// core_job_is_in_background.
static bool in_background, in_nested_high, in_background_after_wait;

static bool note_in_high(void *, uint32_t) {
    in_nested_high = core_job_is_in_background();
    return true;
}

static bool note_in_background(void *, uint32_t) {
    in_background = core_job_is_in_background();
    cog_job inner = core_api->job_run(note_in_high, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(inner);
    core_api->job_release(inner);
    in_background_after_wait = core_job_is_in_background();
    return true;
}

TEST(a_background_jobs_items_and_the_items_of_jobs_they_start_run_in_a_background_item_and_nothing_else_does) {
    CHECK(!core_job_is_in_background());
    cog_job job = core_api->job_run(note_in_background, nullptr, 1, COG_JOB_BACKGROUND);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK(in_background);
    CHECK(in_nested_high);
    CHECK(in_background_after_wait);
    CHECK(!core_job_is_in_background());
    job = core_api->job_run(note_in_high, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK(!in_nested_high);
}
