// Jobs: worker threads running items, waits that run items meanwhile, progress and cancelling (api.md, Jobs;
// architecture.md, Jobs and Threading).
//
// One lock guards the queue and every unfinished job's record. A job's handle holds its record until the job is done;
// then the record is freed and the handle holds the job's progress in its place, since api.md has no call releasing a
// job and its handle answers done for good. Idle workers and waiters with nothing to run park on one word, bumped
// whenever items are queued or a job is done.
//
// Every item finishes when called and priorities are not told apart yet: items that return false, background jobs
// and single-thread mode's own rules are the next tickets'. In single-thread mode there are no workers, so a job's
// items run on the thread that waits for it.

#include "core/core.h"
#include "cog.h"

typedef struct record record;

// An unfinished job.
struct record {
    uint64_t id;
    cog_job_fn fn;
    void *payload;
    uint32_t count;    // cut to next when cancelled, so no more items start
    uint32_t next;     // the next index to start
    uint32_t running;  // items started and not yet finished
    uint32_t progress; // items finished
    record *queued_next; // while it has items to start: the next job in the queue
};

static struct {
    cog_mutex lock;
    record *queue; // the jobs with items to start, newest first, so a waiter's nested job comes before the outer one
    volatile uint32_t signal;
    uint32_t parked, parked_waiters; // threads parked on signal, and those of them inside cog_job_wait
    bool started;
    uint32_t workers;
} jobs;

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

// Whether j has no item running and none left to start.
static bool finished(const record *j) {
    return j->running == 0 && j->next == j->count;
}

static uint32_t held_progress(void *held) {
    if (!held) return 0;
    return is_record(held) ? ((record *)held)->progress : (uint32_t)((uintptr_t)held >> 1);
}

static void unqueue(record *j) {
    for (record **at = &jobs.queue; *at; at = &(*at)->queued_next) {
        if (*at == j) {
            *at = j->queued_next;
            return;
        }
    }
}

// Starts j's next item and gives its index. Under the lock, j queued.
static uint32_t take(record *j) {
    uint32_t item = j->next++;
    j->running++;
    if (j->next == j->count) unqueue(j);
    return item;
}

// Puts a finished job's progress into its handle, frees its record, and wakes the waiters. Under the lock.
static void finish_job(record *j) {
    if (fits_in_pointer(j->progress)) {
        cog_handle_put(&handles, j->id, done_value(j->progress), __func__);
        cog_free(j);
    }
    __atomic_fetch_add(&jobs.signal, 1, __ATOMIC_SEQ_CST);
#ifndef COG_SINGLE_THREAD
    if (jobs.parked_waiters) cog_wake_all(&jobs.signal);
#endif
}

// Runs j's next item, giving up the lock meanwhile, and finishes j once it was the last. Under the lock, j queued.
static void run_item(record *j) {
    uint32_t item = take(j);
    cog_mutex_unlock(&jobs.lock);
    j->fn(j->payload, item);
    cog_mutex_lock(&jobs.lock);
    j->running--;
    j->progress++;
    if (finished(j)) finish_job(j);
}

#ifndef COG_SINGLE_THREAD

static thread_local uint32_t thread_index;

// Parks the calling thread until signal moves. Under the lock, which it gives up while parked.
static void park(bool waiter) {
    uint32_t signal = jobs.signal;
    jobs.parked++;
    jobs.parked_waiters += waiter;
    cog_mutex_unlock(&jobs.lock);
    cog_wait(&jobs.signal, signal);
    cog_mutex_lock(&jobs.lock);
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

// Each worker runs the newest queued job's next item, parking while the queue is empty.
static void work(void *index) {
    thread_index = (uint32_t)(uintptr_t)index;
    cog_mutex_lock(&jobs.lock);
    for (;;) {
        if (jobs.queue)
            run_item(jobs.queue);
        else
            park(false);
    }
}

#endif

// Starts the workers on first use, one per core beyond the main thread, and gives their count.
static uint32_t start_workers(void) {
#ifdef COG_SINGLE_THREAD
    return 0;
#else
    if (__atomic_load_n(&jobs.started, __ATOMIC_ACQUIRE)) return jobs.workers;
    cog_mutex_lock(&jobs.lock);
    if (!jobs.started) {
        uint32_t wanted = cog_cpu_count() - 1;
        while (jobs.workers < wanted && cog_thread_start(work, (void *)(uintptr_t)(jobs.workers + 1))) jobs.workers++;
        if (jobs.workers < wanted)
            cog_log(COG_LOG_ERROR, "jobs: %u of %u worker threads could not start", wanted - jobs.workers, wanted);
        __atomic_store_n(&jobs.started, true, __ATOMIC_RELEASE);
    }
    cog_mutex_unlock(&jobs.lock);
    return jobs.workers;
#endif
}

cog_job cog_job_run(cog_job_fn fn, void *payload, uint32_t count, cog_job_priority) {
    if (!fn) {
        cog_fail_at_call(__func__, "fn is NULL");
        return (cog_job){};
    }
    start_workers();
    if (count == 0) return (cog_job){cog_handle_make(&handles, done_value(0))};
    record *j = cog_alloc(sizeof *j);
    *j = (record){.fn = fn, .payload = payload, .count = count};
    cog_mutex_lock(&jobs.lock);
    uint64_t id = j->id = cog_handle_make(&handles, j);
    j->queued_next = jobs.queue;
    jobs.queue = j;
    __atomic_fetch_add(&jobs.signal, 1, __ATOMIC_SEQ_CST);
#ifndef COG_SINGLE_THREAD
    uint32_t parked = jobs.parked;
#endif
    cog_mutex_unlock(&jobs.lock);
#ifndef COG_SINGLE_THREAD
    wake(count, parked);
#endif
    return (cog_job){id};
}

void cog_job_wait(cog_job job) {
    cog_mutex_lock(&jobs.lock);
    for (;;) {
        void *held = cog_handle_get(&handles, job.id, __func__, nullptr);
        if (!is_record(held) || finished(held)) break;
        // Its own items first, then any job's.
        record *own = held, *j = own->next < own->count ? own : jobs.queue;
        if (j) {
            run_item(j);
            continue;
        }
#ifdef COG_SINGLE_THREAD
        break; // nothing else could run them
#else
        park(true);
#endif
    }
    cog_mutex_unlock(&jobs.lock);
}

bool cog_job_is_done(cog_job job) {
    cog_mutex_lock(&jobs.lock);
    void *held = cog_handle_get(&handles, job.id, __func__, nullptr);
    bool done = held && (!is_record(held) || finished(held));
    cog_mutex_unlock(&jobs.lock);
    return done;
}

uint32_t cog_job_get_progress(cog_job job) {
    cog_mutex_lock(&jobs.lock);
    uint32_t progress = held_progress(cog_handle_get(&handles, job.id, __func__, nullptr));
    cog_mutex_unlock(&jobs.lock);
    return progress;
}

void cog_job_cancel(cog_job job) {
    cog_mutex_lock(&jobs.lock);
    void *held = cog_handle_get(&handles, job.id, __func__, nullptr);
    record *j = is_record(held) ? held : nullptr;
    if (j && j->next < j->count) {
        unqueue(j);
        j->count = j->next;
        if (j->running == 0) finish_job(j);
    }
    cog_mutex_unlock(&jobs.lock);
}

uint32_t cog_job_get_worker_count(void) {
    return start_workers();
}

uint32_t cog_job_get_thread_index(void) {
#ifdef COG_SINGLE_THREAD
    return 0;
#else
    return thread_index;
#endif
}
