// Jobs: worker threads running items, high priority before background, items that return false and run again later,
// waits that run items meanwhile, progress, cancelling, the thread arena's reset around each item, the background
// budget, and single-thread mode (api.md, Jobs and Memory; architecture.md, Main loop, Jobs and Threading).
//
// One lock guards the queues, one per priority, and every unfinished job's record. A job's handle holds its record
// until the job is done; then the record is freed and the handle holds the job's progress in its place, since a job
// never released answers done for good. Releasing a job retires its handle at once; a running one's record stays in its
// queue, detached, and is freed when the job finishes. Idle workers and waiters with nothing to run park on one word, bumped
// whenever items are queued or a job is done.
//
// An item that returns false waits for the next round, in its job's again list. A thread left with nothing else to
// run, while items wait, parks for again_delay_ms, or until the word moves, then starts the round, which makes every
// waiting item ready to call; one thread at a time parks so, the others until the word moves. A cancelled job still
// calls its waiting items until they return true: like running ones, they were started.
//
// Workers take high-priority items before background ones. A waiter takes its own job's items, whatever their
// priority, then other jobs' high-priority items, never their background ones; since it may take none of what it is
// woken for, every wake that matters to workers counts the parked waiters in.
//
// Nothing is logged under the lock, since the game's log sink may run jobs: a stale handle, a wait on a job whose item
// returned false and workers that did not start are reported once it is let go. Running out of memory, which ends the
// process, is the one exception.
//
// In single-thread mode there are no workers. A wait runs its job's items inline, and returns with the job unfinished
// once an item has returned false. The main loop calls cog_job_run_high_items after the update for the high-priority
// items left, and cog_job_run_background each frame for the background ones within the budget; each starts its own
// priority's round, so an item that returned false is called again in the next frame. Both run the same way on a
// machine of one core, which has no workers either.
//
// The budget is a frame's, which cog_job_renew_background_budget begins: core counts the time its background items take
// of it, and what a plugin tells it that its own background work took on the main thread, workers or none.
//
// While background work is kept on the main thread, as cog_test_run keeps it, workers take high-priority items alone
// and time the rounds of those alone: background items and their rounds are cog_job_run_background's, once a step. A
// wait ends once an item of its job has returned false, as in single-thread mode, since the item may wait for
// background work, which only the main thread's next step runs, and that step may wait for the waiter.

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>

// How long a thread left with only items that returned false waits before calling them again.
constexpr uint32_t again_delay_ms = 1;

// The main thread's time per frame for background work until the game sets its own: a quarter of a 60 Hz frame.
constexpr double default_budget = 0.004;

typedef struct record record;

// An unfinished job.
struct record {
    uint64_t id;
    cog_job_fn fn;
    void *payload;
    uint32_t count;    // cut to next when cancelled, so no more items start
    uint32_t next;     // the next index to start
    uint32_t running;  // items called and not yet returned
    uint32_t progress; // items that returned true
    uint32_t *again;   // indices that returned false: the first ready are callable, the rest wait for the next round
    uint32_t again_count, ready;
    size_t again_capacity;
    bool returned_false; // some item has, so waiting on the job is an error
    bool released;       // its handle is retired, so finishing frees the record and puts nothing
    cog_job_priority priority;
    bool background;     // a background job's, or started inside one's item: its items run in a background item
    record *queued_next; // the next unfinished job in its priority's queue
};

static struct {
    cog_mutex lock;
    record *queue[COG_JOB_BACKGROUND + 1]; // the unfinished jobs by priority, newest first, so a waiter's nested job comes before the outer
    volatile uint32_t signal;
    uint32_t parked, parked_waiters; // threads parked on signal, and those of them inside core_api->job_wait
    uint32_t waiting[COG_JOB_BACKGROUND + 1]; // items that returned false and wait for the next round, by priority
    bool background_on_main;         // cog_job_run_background alone takes background items for the queue
    bool timing;                     // a thread is parked until the next round
    bool started;
    uint32_t workers;
    double budget;       // seconds, set
    double budget_spent; // of the budget, since the frame began
} jobs = {.budget = default_budget};

static cog_handles handles = {.name = "job"};

// A done job's handle holds its progress shifted left and tagged in bit 0, which no record's address has. A pointer
// too narrow for the progress, on 32-bit targets only, keeps the record instead.
static void *done_value(uint32_t progress) {
    return (void *)((uintptr_t)progress << 1 | 1);
}

static bool fits_in_pointer(uint32_t progress) {
    return (uintptr_t)progress << 1 >> 1 == progress;
}

// Whether a handle holds a record rather than a done job's progress.
static bool is_record(void *held) {
    return held && !((uintptr_t)held & 1);
}

// Whether j has no item running and none left to call.
static bool finished(const record *j) {
    return j->running == 0 && j->next == j->count && j->again_count == 0;
}

// Whether j has an item to call now.
static bool startable(const record *j) {
    return j->next < j->count || j->ready > 0;
}

static uint32_t held_progress(void *held) {
    if (!held) return 0;
    return is_record(held) ? ((record *)held)->progress : (uint32_t)((uintptr_t)held >> 1);
}

// The newest job of priority with an item to call now, or NULL. Under the lock.
static record *startable_job(cog_job_priority priority) {
    record *j = jobs.queue[priority];
    while (j && !startable(j)) j = j->queued_next;
    return j;
}

static void unqueue(record *j) {
    for (record **at = &jobs.queue[j->priority]; *at; at = &(*at)->queued_next) {
        if (*at == j) {
            *at = j->queued_next;
            return;
        }
    }
}

// Starts one of j's items, a ready one called again before a new one, and gives its index. Under the lock, j
// startable.
static uint32_t take(record *j) {
    j->running++;
    if (j->ready == 0) return j->next++;
    uint32_t item = j->again[--j->ready];
    // The last waiting index fills the gap, which is now on the waiting side.
    j->again[j->ready] = j->again[--j->again_count];
    return item;
}

// Puts item, which returned false, in j's again list for the next round. Under the lock.
static void call_again(record *j, uint32_t item) {
    if (j->again_count == j->again_capacity) {
        j->again_capacity = j->again_capacity ? j->again_capacity * 2 : 4;
        j->again = core_api->realloc(j->again, j->again_capacity * sizeof *j->again);
    }
    j->again[j->again_count++] = item;
    j->returned_false = true;
    jobs.waiting[j->priority]++;
}

// Makes every item of priority that returned false callable again, and gives how many. Under the lock.
static uint32_t start_round(cog_job_priority priority) {
    uint32_t ready = 0;
    for (record *j = jobs.queue[priority]; j; j = j->queued_next) {
        ready += j->again_count - j->ready;
        j->ready = j->again_count;
    }
    jobs.waiting[priority] -= ready;
    return ready;
}

// Unqueues a finished job, puts its progress into its handle unless released, frees its record, and wakes the waiters.
// Under the lock.
static void finish_job(record *j) {
    unqueue(j);
    core_api->free(j->again);
    if (j->released || fits_in_pointer(j->progress)) {
        // Unreleased, its handle is live, so the put reports nothing under the lock.
        if (!j->released) core_handle_put(&handles, j->id, done_value(j->progress), nullptr);
        core_api->free(j);
    }
    __atomic_fetch_add(&jobs.signal, 1, __ATOMIC_SEQ_CST);
#ifndef COG_SINGLE_THREAD
    if (jobs.parked_waiters) cog_wake_all(&jobs.signal);
#endif
}

#ifndef COG_SINGLE_THREAD

// Parks the calling thread until signal moves, or for at most milliseconds unless 0. Under the lock, which it gives
// up while parked.
static void park(bool waiter, uint32_t milliseconds) {
    uint32_t signal = jobs.signal;
    jobs.parked++;
    jobs.parked_waiters += waiter;
    core_mutex_unlock(&jobs.lock);
    if (milliseconds)
        cog_wait_for(&jobs.signal, signal, milliseconds);
    else
        cog_wait(&jobs.signal, signal);
    core_mutex_lock(&jobs.lock);
    jobs.parked--;
    jobs.parked_waiters -= waiter;
}

// Wakes n of the threads parked on signal, every one when n covers them.
static void wake(uint32_t n, uint32_t parked) {
    if (n >= parked) {
        if (parked) cog_wake_all(&jobs.signal);
        return;
    }
    for (uint32_t i = 0; i < n; i++) cog_wake_one(&jobs.signal);
}

// Moves signal and wakes n of the threads parked on it. Under the lock.
static void wake_parked(uint32_t n) {
    __atomic_fetch_add(&jobs.signal, 1, __ATOMIC_SEQ_CST);
    wake(n, jobs.parked);
}

#endif

// Whether the calling thread runs an item of a background job, or of a job started inside one's item.
static thread_local bool in_background_item;

bool core_job_is_in_background(void) {
    return in_background_item;
}

// Runs one of j's items, giving up the lock meanwhile, and finishes j once it was the last. The item's thread-arena
// memory is released when it returns, back to the mark taken before it, so the work it runs nested within keeps its
// own. Under the lock, j startable.
static void run_item(record *j) {
    uint32_t item = take(j);
    core_mutex_unlock(&jobs.lock);
    cog_arena *arena = core_get_thread_arena();
    size_t mark = core_arena_mark(arena);
    bool outer = in_background_item;
    in_background_item = j->background;
    bool done = j->fn(j->payload, item);
    in_background_item = outer;
    core_arena_reset_to(arena, mark);
    core_mutex_lock(&jobs.lock);
    j->running--;
    if (done) {
        j->progress++;
        if (finished(j)) finish_job(j);
        return;
    }
    call_again(j, item);
}

#ifndef COG_SINGLE_THREAD

// Whether items wait for a round that idle threads time and none is timing. Under the lock.
static bool has_round_to_time(void) {
    if (jobs.timing) return false;
    return jobs.waiting[COG_JOB_HIGH] || (jobs.waiting[COG_JOB_BACKGROUND] && !jobs.background_on_main);
}

// For a thread with no item to call: while items wait for the next round and no other thread is timing it, waits
// again_delay_ms, or until signal moves, then starts the round, waking threads for the items it readied; otherwise
// parks until signal moves. Under the lock.
static void idle(bool waiter) {
    if (!has_round_to_time()) {
        park(waiter, 0);
        return;
    }
    jobs.timing = true;
    park(waiter, again_delay_ms);
    jobs.timing = false;
    uint32_t high = start_round(COG_JOB_HIGH);
    uint32_t background = jobs.background_on_main ? 0 : start_round(COG_JOB_BACKGROUND);
    if (!high && !background) return;
    // This thread runs one readied item itself, unless it is a waiter and they are all background; parked waiters
    // take no background item, so they count in when there are some.
    uint32_t others = high + background - (high || !waiter) + (background ? jobs.parked_waiters : 0);
    if (others) wake_parked(others);
}

static thread_local uint32_t thread_index;

// Each worker runs the newest high-priority job's next item, else the newest background job's unless the main thread
// keeps them, idling while there is neither.
static void work(void *index) {
    thread_index = (uint32_t)(uintptr_t)index;
    core_mutex_lock(&jobs.lock);
    for (;;) {
        record *j = startable_job(COG_JOB_HIGH);
        if (!j && !jobs.background_on_main) j = startable_job(COG_JOB_BACKGROUND);
        if (j)
            run_item(j);
        else
            idle(false);
    }
}

#endif

// Starts the workers on first use, one per core beyond the main thread, and gives their count.
static uint32_t start_workers(void) {
#ifdef COG_SINGLE_THREAD
    return 0;
#else
    if (__atomic_load_n(&jobs.started, __ATOMIC_ACQUIRE)) return jobs.workers;
    core_mutex_lock(&jobs.lock);
    uint32_t wanted = 0;
    if (!jobs.started) {
        wanted = cog_cpu_count() - 1;
        while (jobs.workers < wanted) {
            uint32_t index = jobs.workers + 1;
            char name[32];
            snprintf(name, sizeof name, "cog worker %u", index);
            if (!cog_thread_start(name, work, (void *)(uintptr_t)index)) break;
            jobs.workers++;
        }
        __atomic_store_n(&jobs.started, true, __ATOMIC_RELEASE);
    }
    core_mutex_unlock(&jobs.lock);
    if (jobs.workers < wanted)
        core_log(COG_LOG_ERROR, "jobs: %u of %u worker threads could not start", wanted - jobs.workers, wanted);
    return jobs.workers;
#endif
}

cog_job core_job_run(cog_job_fn fn, void *payload, uint32_t count, cog_job_priority priority) {
    if (!fn) {
        core_fail_at_call("core_api->job_run", "fn is NULL");
        return (cog_job){};
    }
    if (priority != COG_JOB_HIGH && priority != COG_JOB_BACKGROUND) {
        core_fail_at_call("core_api->job_run", "priority %d is not a cog_job_priority", (int)priority);
        return (cog_job){};
    }
    start_workers();
    if (count == 0) return (cog_job){core_handle_make(&handles, done_value(0))};
    record *j = core_api->alloc(sizeof *j);
    *j = (record){
        .fn = fn,
        .payload = payload,
        .count = count,
        .priority = priority,
        .background = priority == COG_JOB_BACKGROUND || in_background_item,
    };
    // Before the lock, since a full handle table is logged; no other thread has the id until it is returned.
    uint64_t id = j->id = core_handle_make(&handles, j);
    core_mutex_lock(&jobs.lock);
    j->queued_next = jobs.queue[priority];
    jobs.queue[priority] = j;
    __atomic_fetch_add(&jobs.signal, 1, __ATOMIC_SEQ_CST);
#ifndef COG_SINGLE_THREAD
    // Parked waiters may be woken in place of workers, and take no background item.
    uint32_t parked = jobs.parked, n = count + (priority == COG_JOB_BACKGROUND ? jobs.parked_waiters : 0);
#endif
    core_mutex_unlock(&jobs.lock);
#ifndef COG_SINGLE_THREAD
    wake(n, parked);
#endif
    return (cog_job){id};
}

// Whether held, what job's handle gave, means job is stale: a job's handle is never empty, so NULL is job 0 or a stale
// job.
static bool is_stale(cog_job job, void *held) {
    return !held && job.id != 0;
}

// What job's handle holds: NULL for job 0 and a stale job, setting *stale for a stale one, which unlock_reporting
// reports once the lock is let go. Under the lock.
static void *held_by(cog_job job, bool *stale) {
    void *held = cog_handle_get(&handles, job.id, nullptr, nullptr);
    *stale = is_stale(job, held);
    return held;
}

// Lets the lock go, then fails call for job's stale use, if any.
static void unlock_reporting(cog_job job, bool stale, const char *call) {
    core_mutex_unlock(&jobs.lock);
    if (stale) core_handle_fail_stale(&handles, job.id, call);
}

void core_job_wait(cog_job job) {
    bool logged = false, stale;
    core_mutex_lock(&jobs.lock);
    for (;;) {
        void *held = held_by(job, &stale);
        if (!is_record(held) || finished(held)) break;
        record *own = held;
        if (own->returned_false && !logged) {
            // Logged outside the lock, since the game's log callback may run jobs.
            logged = true;
            core_mutex_unlock(&jobs.lock);
            core_fail_at_call("core_api->job_wait",
                             "job 0x%016" PRIx64 " has an item that returned false, which would hang the web build: "
                             "poll it with core_api->job_is_done instead",
                             job.id);
            core_mutex_lock(&jobs.lock);
            continue;
        }
        // Its own items first, then any job's of high priority.
        record *j = startable(own) ? own : startable_job(COG_JOB_HIGH);
#ifdef COG_SINGLE_THREAD
        // Nothing else could run them, and an item that returned false may wait for what comes only once control
        // returns to the browser.
        if (!j || own->returned_false) break;
#else
        if (jobs.background_on_main && own->returned_false) break;
        if (!j) {
            idle(true);
            continue;
        }
#endif
        run_item(j);
    }
#ifndef COG_SINGLE_THREAD
    // A thread that leaves never comes to time the next round, so a parked one does, should items wait for it.
    if (has_round_to_time()) wake_parked(1);
#endif
    unlock_reporting(job, stale, "core_api->job_wait");
}

bool core_job_is_done(cog_job job) {
    bool stale;
    core_mutex_lock(&jobs.lock);
    void *held = held_by(job, &stale);
    bool done = held && (!is_record(held) || finished(held));
    unlock_reporting(job, stale, "core_api->job_is_done");
    return done;
}

uint32_t core_job_get_progress(cog_job job) {
    bool stale;
    core_mutex_lock(&jobs.lock);
    uint32_t progress = held_progress(held_by(job, &stale));
    unlock_reporting(job, stale, "core_api->job_get_progress");
    return progress;
}

void core_job_cancel(cog_job job) {
    bool stale;
    core_mutex_lock(&jobs.lock);
    void *held = held_by(job, &stale);
    record *j = is_record(held) ? held : nullptr;
    if (j && j->next < j->count) {
        j->count = j->next;
        if (finished(j)) finish_job(j);
    }
    unlock_reporting(job, stale, "core_api->job_cancel");
}

void core_job_release(cog_job job) {
    core_mutex_lock(&jobs.lock);
    void *held = core_handle_retire(&handles, job.id, nullptr);
    bool stale = is_stale(job, held);
    if (is_record(held)) {
        record *j = held;
        // A finished job's record is still held only where its progress did not fit the handle.
        if (finished(j))
            core_api->free(j);
        else
            j->released = true;
    }
    unlock_reporting(job, stale, "core_api->job_release");
}

void core_set_background_budget(float seconds) {
    if (!(seconds >= 0)) {
        core_fail_at_call("core_api->set_background_budget", "seconds is %g, not 0 or more", (double)seconds);
        return;
    }
    core_mutex_lock(&jobs.lock);
    jobs.budget = seconds;
    core_mutex_unlock(&jobs.lock);
}

void cog_job_renew_background_budget(void) {
    core_mutex_lock(&jobs.lock);
    jobs.budget_spent = 0;
    core_mutex_unlock(&jobs.lock);
}

bool core_spend_background_time(double seconds) {
    static const char call[] = "core_api->spend_background_time";
    if (core_job_get_thread_index() != 0) {
        core_fail_at_call(call, "valid only on the main thread");
        return false;
    }
    if (!(seconds >= 0)) {
        core_fail_at_call(call, "seconds is %g, not 0 or more", seconds);
        return false;
    }
    core_mutex_lock(&jobs.lock);
    jobs.budget_spent += seconds;
    bool left = jobs.budget_spent < jobs.budget;
    core_mutex_unlock(&jobs.lock);
    return left;
}

void cog_job_keep_background_on_main(bool keep) {
    core_mutex_lock(&jobs.lock);
    jobs.background_on_main = keep;
#ifndef COG_SINGLE_THREAD
    // Let go, the items queued and the rounds waiting are the workers' again, parked as they may be.
    if (!keep) wake_parked(jobs.parked);
#endif
    core_mutex_unlock(&jobs.lock);
}

bool cog_job_is_background_on_main(void) {
    core_mutex_lock(&jobs.lock);
    bool kept = jobs.background_on_main;
    core_mutex_unlock(&jobs.lock);
    return kept || start_workers() == 0;
}

// Starts priority's round and runs its items on the calling thread, while the frame's budget lasts by clock, or until
// none is left for a NULL clock, which spends nothing.
static void run_round(cog_job_priority priority, double (*clock)(void)) {
    core_mutex_lock(&jobs.lock);
    start_round(priority);
    double before = clock ? clock() : 0;
    for (record *j; (!clock || jobs.budget_spent < jobs.budget) && (j = startable_job(priority));) {
        run_item(j);
        if (!clock) continue;
        // Added, since the item may have spent some itself, on what it starts and the main thread does later.
        const double after = clock();
        jobs.budget_spent += after - before;
        before = after;
    }
    core_mutex_unlock(&jobs.lock);
}

void cog_job_run_high_items(void) {
    if (start_workers() == 0) run_round(COG_JOB_HIGH, nullptr);
}

void cog_job_run_background(double (*clock)(void)) {
    if (cog_job_is_background_on_main()) run_round(COG_JOB_BACKGROUND, clock);
}

uint32_t core_job_get_worker_count(void) {
    return start_workers();
}

uint32_t core_job_get_thread_index(void) {
#ifdef COG_SINGLE_THREAD
    return 0;
#else
    return thread_index;
#endif
}
