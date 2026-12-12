// Jobs on the workers: items run once each, items that return false and run again, waits that run items themselves,
// progress, cancelling, releasing, the thread arena's reset around each item, and handle 0.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

#include <stdio.h>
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

// Holds n workers at the gate in the job *held, so only the others run items. False if they did not all come.
static bool hold_workers(uint32_t n, cog_job *held) {
    close_gate();
    *held = cog_job_run(held_at_gate, nullptr, n, COG_JOB_HIGH);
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

// ---- releasing

TEST(a_released_finished_jobs_handle_is_stale_reads_zero_values_and_logs_each_call_setting_the_last_error) {
    cog_job job = cog_job_run(count_inner, nullptr, 50, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    EXPECT_ERROR("cog_job_is_done: job 0x");
    CHECK(!cog_job_is_done(job));
    CHECK(strstr(cog_get_last_error(), "cog_job_is_done: job 0x") != nullptr);
    CHECK(strstr(cog_get_last_error(), "is stale") != nullptr);
    EXPECT_ERROR("cog_job_get_progress: job 0x");
    CHECK_EQ_UINT(0, cog_job_get_progress(job));
    CHECK(strstr(cog_get_last_error(), "cog_job_get_progress: job 0x") != nullptr);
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
    uint32_t workers = cog_job_get_worker_count();
    cog_job job = cog_job_run(held_then_counted, nullptr, count, COG_JOB_HIGH);
    CHECK(wait_at_gate(workers));
    cog_job_release(job);
    open_gate();
    for (int i = 0; i < 5000 && detached_returns < count; i++) sleep_ms(1);
    CHECK_EQ_UINT(count, detached_returns);
    CHECK_EQ_UINT(count, at_gate);
    // The next job takes the slot back under a new counter.
    cog_job next = cog_job_run(count_inner, nullptr, 1, COG_JOB_HIGH);
    CHECK_EQ_UINT((uint32_t)job.id, (uint32_t)next.id);
    CHECK(next.id > job.id);
    cog_job_wait(next);
    cog_job_release(next);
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
    cog_job_release((cog_job){});
    cog_job job = cog_job_run(count_inner, nullptr, 1, COG_JOB_HIGH);
    cog_job_wait(job);
    cog_job_release(job);
    heard.count = 0;
    cog_on_log(record_error, nullptr);
    cog_job_release(job);
    CHECK_EQ_INT(1, heard.count);
    CHECK(strstr(heard.last, "cog_job_release: job 0x") != nullptr);
    CHECK(strstr(heard.last, "is stale") != nullptr);
    CHECK(strstr(cog_get_last_error(), "cog_job_release: job 0x") != nullptr);
}

enum { million = 1000000, few_slots = 4 };

TEST(a_million_jobs_run_and_released_one_after_another_keep_a_few_slots_and_never_repeat_a_handle) {
    uint32_t slots[few_slots];
    uint64_t last[few_slots];
    uint32_t used = 0, beyond = 0, repeats = 0;
    for (uint32_t i = 0; i < million; i++) {
        // Most have no items, done at once, so the test takes a moment; every 1024th runs one.
        cog_job job = cog_job_run(count_inner, nullptr, i % 1024 == 0, COG_JOB_HIGH);
        cog_job_wait(job);
        cog_job_release(job);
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
    cog_job kept = cog_job_run(count_inner, nullptr, 70, COG_JOB_HIGH);
    cog_job_wait(kept);
    for (int i = 0; i < 200; i++) {
        cog_job job = cog_job_run(count_inner, nullptr, 10, COG_JOB_HIGH);
        cog_job_wait(job);
        cog_job_release(job);
    }
    CHECK(cog_job_is_done(kept));
    CHECK_EQ_UINT(70, cog_job_get_progress(kept));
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
    cog_job job = cog_job_run(true_on_fourth_call, nullptr, again_items, COG_JOB_HIGH);
    uint32_t progress_ahead = 0;
    for (int i = 0; i < 5000 && !cog_job_is_done(job); i++) {
        uint32_t progress = cog_job_get_progress(job);
        if (progress > again.returned_true) progress_ahead++;
        sleep_ms(1);
    }
    CHECK(cog_job_is_done(job));
    sleep_ms(20); // for calls that should not come
    uint32_t wrong_calls = 0;
    for (uint32_t i = 0; i < again_items; i++) wrong_calls += again.calls[i] != again_calls;
    CHECK_EQ_UINT(0, wrong_calls);
    CHECK_EQ_UINT(0, again.overlaps);
    CHECK_EQ_UINT(0, progress_ahead);
    CHECK_EQ_UINT(again_items, cog_job_get_progress(job));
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
    cog_job waiting = cog_job_run(false_until_released, nullptr, 1, COG_JOB_HIGH);
    for (int i = 0; i < 5000 && calls_until_released == 0; i++) sleep_ms(1);
    CHECK(calls_until_released > 0);
    memset(&once, 0, sizeof once);
    cog_job other = cog_job_run(count_call, &once, 1000, COG_JOB_HIGH);
    CHECK(poll_until_done(other));
    CHECK_EQ_UINT(1000, cog_job_get_progress(other));
    CHECK(!cog_job_is_done(waiting));
    CHECK_EQ_UINT(0, cog_job_get_progress(waiting));
    __atomic_store_n(&released, 1, __ATOMIC_SEQ_CST);
    CHECK(poll_until_done(waiting));
    CHECK_EQ_UINT(1, cog_job_get_progress(waiting));
#endif
}

TEST(a_cancelled_jobs_item_that_returned_false_is_called_until_it_returns_true) {
    NEED_WORKERS();
#if !defined(__wasm__)
    released = 0;
    calls_until_released = 0;
    cog_job job = cog_job_run(false_until_released, nullptr, 1, COG_JOB_HIGH);
    for (int i = 0; i < 5000 && calls_until_released == 0; i++) sleep_ms(1);
    cog_job_cancel(job);
    uint32_t calls = calls_until_released;
    for (int i = 0; i < 5000 && calls_until_released < calls + 2; i++) sleep_ms(1);
    CHECK(calls_until_released >= calls + 2);
    CHECK(!cog_job_is_done(job));
    __atomic_store_n(&released, 1, __ATOMIC_SEQ_CST);
    CHECK(poll_until_done(job));
    CHECK_EQ_UINT(1, cog_job_get_progress(job));
#endif
}

static _Atomic uint32_t wait_errors, other_errors;

static void count_wait_errors(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    if (strstr(message, "cog_job_wait") == message)
        wait_errors++;
    else
        other_errors++;
}

TEST(waiting_on_a_job_whose_item_returned_false_logs_once_sets_the_last_error_and_returns_once_done) {
    // In single-thread mode such a wait returns with the job unfinished, which the next ticket brings.
    NEED_WORKERS();
#if !defined(__wasm__)
    memset(&again, 0, sizeof again);
    wait_errors = 0;
    other_errors = 0;
    cog_on_log(count_wait_errors, nullptr);
    cog_job job = cog_job_run(true_on_fourth_call, nullptr, again_items, COG_JOB_HIGH);
    cog_job_wait(job);
    CHECK(cog_job_is_done(job));
    CHECK_EQ_UINT(again_items, cog_job_get_progress(job));
    CHECK_EQ_UINT(1, wait_errors);
    CHECK_EQ_UINT(0, other_errors);
    CHECK(strstr(cog_get_last_error(), "cog_job_wait: job 0x") == cog_get_last_error());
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
    uint32_t thread = cog_job_get_thread_index();
    if (thread > max_workers) {
        marks.out_of_range++;
        return true;
    }
    cog_arena *arena = cog_get_thread_arena();
    size_t mark = cog_arena_mark(arena);
    if (marks.first_mark[thread] == 0)
        marks.first_mark[thread] = mark + 1;
    else if (marks.first_mark[thread] != mark + 1)
        marks.moved++;
    size_t size = index % 5 == 0 ? 100 * 1024 : 100 + index;
    memset(cog_arena_alloc(arena, size, 16), 0xcd, size);
    return true;
}

TEST(the_thread_arenas_mark_is_the_same_before_and_after_each_item_call) {
    memset(&marks, 0, sizeof marks);
    cog_arena *arena = cog_get_thread_arena();
    size_t before = cog_arena_mark(arena);
    cog_arena_alloc(arena, 64, 8);
    size_t outer = cog_arena_mark(arena);
    cog_job job = cog_job_run(allocate_from_the_thread_arena, nullptr, arena_items, COG_JOB_HIGH);
    cog_job_wait(job);
    CHECK_EQ_UINT(arena_items, cog_job_get_progress(job));
    CHECK_EQ_UINT(0, marks.out_of_range);
    CHECK_EQ_UINT(0, marks.moved);
    CHECK_EQ_UINT(outer, cog_arena_mark(arena));
    if (marks.first_mark[0]) CHECK_EQ_UINT(outer + 1, marks.first_mark[0]);
    cog_arena_reset_to(arena, before);
}

static struct {
    _Atomic uint32_t inner_on_its_thread, damaged;
    uint32_t thread;
} nested;

static bool allocate_on_the_outer_thread(void *, uint32_t index) {
    if (cog_job_get_thread_index() == nested.thread) nested.inner_on_its_thread++;
    size_t size = index % 5 == 0 ? 100 * 1024 : 4000;
    memset(cog_arena_alloc(cog_get_thread_arena(), size, 16), 0xcd, size);
    return true;
}

// Allocates and fills memory from its thread arena, waits on a job whose items allocate too, then checks it.
static bool allocate_then_wait_on_allocating_items(void *, uint32_t) {
    nested.thread = cog_job_get_thread_index();
    cog_arena *arena = cog_get_thread_arena();
    enum { size = 1000 };
    unsigned char *mine = cog_arena_alloc(arena, size, 16);
    memset(mine, 0xab, size);
    size_t mark = cog_arena_mark(arena);
    cog_job_wait(cog_job_run(allocate_on_the_outer_thread, nullptr, 50, COG_JOB_HIGH));
    if (cog_arena_mark(arena) != mark) nested.damaged++;
    for (int i = 0; i < size; i++) nested.damaged += mine[i] != 0xab;
    return true;
}

TEST(an_item_waiting_on_items_run_on_its_thread_finds_its_thread_arena_memory_intact) {
    memset(&nested, 0, sizeof nested);
#if !defined(__wasm__)
    // With every worker held, the main thread's wait runs the item, and the item's wait runs the inner items.
    cog_job held;
    CHECK(hold_workers(cog_job_get_worker_count(), &held));
#endif
    cog_job outer = cog_job_run(allocate_then_wait_on_allocating_items, nullptr, 1, COG_JOB_HIGH);
    cog_job_wait(outer);
#if !defined(__wasm__)
    open_gate();
    cog_job_wait(held);
#endif
    CHECK(cog_job_is_done(outer));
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
    cog_arena *arena = cog_get_thread_arena();
    size_t mark = cog_arena_mark(arena);
    void *block = cog_arena_alloc(arena, 1000, 16);
    if (lost.calls++ == 0) {
        lost.first_mark = mark;
        lost.first_block = block;
        lost.first_thread = cog_job_get_thread_index();
        return false;
    }
    lost.same_thread = cog_job_get_thread_index() == lost.first_thread;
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
    CHECK(hold_workers(cog_job_get_worker_count() - 1, &held));
    cog_job job = cog_job_run(allocate_then_return_false_once, nullptr, 1, COG_JOB_HIGH);
    bool done = poll_until_done(job);
    open_gate();
    cog_job_wait(held);
    CHECK(done);
    CHECK_EQ_UINT(2, lost.calls);
    CHECK(lost.same_thread);
    CHECK(lost.released);
#endif
}
