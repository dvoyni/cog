// The main loop's frame, shared by every system: its four steps, updates at a fixed rate in a job, caught up to a lag
// limit, render between them, the pause and its steps, the main thread's work queue, and the plugins' lifetimes
// (api.md, Main loop and The loop paused and stepped; architecture.md, Main loop and Threading; base.h).
//
// The callbacks, the rate, the pause and the loop's time are any thread's, under one lock; the rest belongs to the main
// thread, except the updating flag, which the update job clears as it ends. Update k falls due at origin + k / rate, so
// the updates due at a frame are the slots passed since the last counted, however late the frame or long the previous
// update. Changing the rate moves the origin to the next slot under the old rate and counts again from there, and
// resuming from a suspend moves it on by the time suspended. While paused, slots pass with no update run, each a time
// to deliver events at, a step takes one update a frame whatever the slots, and a resume drops the slots before it.

#include "core/builtin/core.h"
#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

constexpr double default_rate = 60, default_max_lag = 0.25;

// The longest a frame waits for the update it started, in seconds, by cog_hooks.clock, before it leaves the drawing to
// a later one, so that a long update holds up neither the window's events nor the work queued for long. It is several
// of a display's frames, since where ticks pace the frames an update left to a later one is drawn a tick late.
constexpr double longest_update_wait = 0.1;

// How far below a whole slot a time may fall and still reach it, so frames at k / 60 s count slots at 1 / 30 s
// exactly despite rounding.
constexpr double slot_tolerance = 1e-6;

// core's clock, the loop's unless a test replaces it.
static double core_clock(void) {
    return core_api->get_time();
}

cog_loop_hooks cog_hooks = {.clock = core_clock};

volatile uint32_t cog_loop_signal;

// ---- the modules reached

// gfx and scene, each got from the registry at its first ask and kept once found, as src/*/api.h keep theirs;
// where the game composed none, each ask finds none again, since the registry never changes once cog_run or
// cog_test_run has started.
const cog_gfx_api *cog_loop_gfx_get(void) {
    static const cog_gfx_api *kept;
    const cog_gfx_api *api = __atomic_load_n(&kept, __ATOMIC_RELAXED);
    if (!api) __atomic_store_n(&kept, api = cog_gfx_api_get(), __ATOMIC_RELAXED);
    return api;
}

static const cog_scene_api *loop_scene_get(void) {
    static const cog_scene_api *kept;
    const cog_scene_api *api = __atomic_load_n(&kept, __ATOMIC_RELAXED);
    if (!api) __atomic_store_n(&kept, api = cog_scene_api_get(), __ATOMIC_RELAXED);
    return api;
}

static void wait_for_surface(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx) gfx->wait_for_surface();
}

static cog_gfx_texture acquire_window(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    return gfx ? gfx->acquire_window() : (cog_gfx_texture){};
}

// While the window is minimised, in place of cog_hooks.acquire.
static cog_gfx_texture acquire_unseen(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    return gfx ? gfx->acquire_unseen() : (cog_gfx_texture){};
}

// The main thread's, false from each frame's start until its present.
static bool presented;

static void present_window(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    presented = gfx && gfx->present_window();
}

void cog_loop_use_window_frames(void) {
    if (!cog_hooks.acquire) {
        cog_hooks.wait_for_surface = wait_for_surface;
        cog_hooks.acquire = acquire_window;
    }
    if (!cog_hooks.present) cog_hooks.present = present_window;
}

bool cog_loop_has_presented(void) {
    return presented;
}

cog_gfx_texture cog_loop_acquire_offscreen(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    return gfx ? gfx->acquire_offscreen() : (cog_gfx_texture){};
}

void cog_loop_present_offscreen(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx) gfx->present_offscreen();
}

void cog_loop_open_window(const cog_gfx_window *window) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx && cog_hooks.acquire == acquire_window) gfx->open_window(window);
}

void cog_loop_drop_surface(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx) gfx->drop_surface();
}

void cog_loop_open_offscreen(cog_size (*pixels)(void)) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx && cog_hooks.acquire == cog_loop_acquire_offscreen) gfx->open_offscreen(pixels);
}

static struct {
    cog_mutex lock; // guards what is here down to lifecycle
    cog_update_fn update;
    void *update_payload;
    cog_render_fn render;
    void *render_payload;
    double rate, max_lag; // as set: 0 for the default
    bool paused;
    uint32_t steps_left;  // the updates of a step still to run: 0 unless paused, with an update callback
    double resumed_at;    // by cog_hooks.clock: updates due before it are owed no more
    double held_time;     // the loop's time while it stands still, paused or suspended
    double skipped;       // how far the loop's time is behind cog_hooks.clock while it moves
    // The main thread's to change, which reads it without the lock.
    enum lifecycle { awake, suspend_asked, suspended } lifecycle;
    // Atomics.
    bool quit;
    bool updating; // the update job runs
    // The main thread's.
    bool running;    // from cog_loop_start until cog_loop_stop has run the plugins' shutdown
    double origin;   // when slot 0 fell due, under rate_used
    double rate_used;
    uint64_t counted; // slots run or dropped since origin
    uint32_t due;     // the updates the running job runs
    uint64_t updates_run; // since the loop started; the update job's while it runs
    bool undrawn;     // an update outlasted the frame that started it: the frame after its end draws it, starting none
    double suspended_at; // by cog_hooks.clock, while suspended
    uint64_t frames;     // frames and steps begun
    // By core_api->get_time, 0 while metrics are off.
    double metrics_began; // when the frame they are counted for began
    double round_ended;   // when the last frame or step, whether it drew or not, returned to its driver
    double update_ended;  // when the last update did: the update job's while it runs
    double process_bytes_due; // when the process's bytes are read next
    double process_bytes;     // as last read
} loop;

// The frame's metrics, listed in this order.
enum { frame_time, wait_time, upload_time, background_time, update_time, update_count, render_time, present_time };

static cog_kept_metric frame_metrics[] = {
    [frame_time] = {"cog.frame", COG_METRIC_SECONDS, false},
    [wait_time] = {"cog.wait", COG_METRIC_SECONDS, false},
    [upload_time] = {"cog.uploads", COG_METRIC_SECONDS, false},
    [background_time] = {"cog.background", COG_METRIC_SECONDS, false},
    [update_time] = {"cog.update", COG_METRIC_SECONDS, false},
    [update_count] = {"cog.updates", COG_METRIC_COUNT, false},
    [render_time] = {"cog.render", COG_METRIC_SECONDS, false},
    [present_time] = {"cog.present", COG_METRIC_SECONDS, false},
};

// Apart from the frame's own, since it is in the list only where the system tells it.
static cog_kept_metric process_bytes_metric = {"cog.platform.process_bytes", COG_METRIC_BYTES, true};

// Has the process's bytes stand as they are now, at the first frame's end and then once a second, since a read costs
// more than a frame's other counting together.
static void count_process_bytes(double now) {
    if (!is_metric_on(&frame_metrics[frame_time]) || now < loop.process_bytes_due) return;
    loop.process_bytes_due = now + 1;
    double bytes = (double)cog_system_read_process_bytes();
    if (!bytes) return;
    metric_count(&process_bytes_metric, bytes - loop.process_bytes);
    loop.process_bytes = bytes;
}

// Ends the frame its metrics are counted for, its render over or skipped, and begins the next. The rounds that draw
// nothing while an update runs do not end one, so they belong to the frame that draws it.
static void end_metrics_frame(void) {
    double now = metric_begin_timing(&frame_metrics[frame_time]);
    count_process_bytes(now);
    metric_count(&frame_metrics[frame_time], now - loop.metrics_began);
    loop.metrics_began = now;
    core_api->metrics_end_frame();
}

// Whether this thread runs the updates due: a worker, or the main thread, as where there are no workers.
static thread_local bool is_in_update;

// One queued piece of work, its data's copy after it, aligned.
typedef struct queued {
    void (*fn)(void *data);
    size_t size; // the entry's, header and padding included
} queued;

// A size rounded up to keep what follows aligned for any C type.
static size_t aligned(size_t size) {
    return (size + alignof(max_align_t) - 1) / alignof(max_align_t) * alignof(max_align_t);
}

// The work queued to the main thread, under the lock, swapped with the spare buffer, the main thread's own, as a frame
// takes it.
static struct {
    cog_mutex lock;
    unsigned char *bytes;
    size_t length, capacity;
    bool wakes_main; // the main thread sleeps until an update ends, and applies what is queued meanwhile
    // The main thread's.
    unsigned char *spare;
    size_t spare_capacity;
    // Some of the work last applied queued itself again, as a text's does while its font loads. Beside an update the
    // rest then waits for its end, or the main thread would be kept at it until then.
    bool requeued;
} queue;

// The queued work this thread, the main one, runs now, else NULL.
static thread_local void (*applying)(void *data);

static void bump_signal(void) {
    __atomic_fetch_add(&cog_loop_signal, 1, __ATOMIC_SEQ_CST);
#ifndef COG_SINGLE_THREAD
    // A driver may sleep on it; in single-thread mode nothing sleeps while game code runs.
    cog_wake_all(&cog_loop_signal);
#endif
}

// iOS apps never quit themselves, so there it does nothing: the loop runs on, and platform_api->test_step never returns false.
void platform_quit(void) {
#if !TARGET_OS_IOS
    __atomic_store_n(&loop.quit, true, __ATOMIC_SEQ_CST);
    bump_signal();
#endif
}

static bool quitting(void) {
    return __atomic_load_n(&loop.quit, __ATOMIC_SEQ_CST);
}

static bool updating(void) {
    return __atomic_load_n(&loop.updating, __ATOMIC_ACQUIRE);
}

// Adds the main thread's time since began to metric, but for what of it an update ran beside, which is the update's
// alone, and none while suspended.
static void count_main_thread_time(cog_kept_metric *metric, double began) {
    if (!is_metric_on(metric)) return;
    double now = core_api->get_time();
    if (updating() || loop.lifecycle == suspended) return;
    // An update that ended since the clock was read ended after now.
    metric_count(metric, fmax(0, now - fmax(began, loop.update_ended)));
}

void platform_on_update(cog_update_fn fn, void *payload) {
    core_api->mutex_lock(&loop.lock);
    loop.update = fn;
    loop.update_payload = payload;
    if (!fn) loop.steps_left = 0;
    core_api->mutex_unlock(&loop.lock);
}

bool platform_has_update_callback(void) {
    core_api->mutex_lock(&loop.lock);
    bool has_callback = loop.update;
    core_api->mutex_unlock(&loop.lock);
    return has_callback;
}

void platform_on_render(cog_render_fn fn, void *payload) {
    core_api->mutex_lock(&loop.lock);
    loop.render = fn;
    loop.render_payload = payload;
    core_api->mutex_unlock(&loop.lock);
}

void platform_set_update_rate(float rate, float max_lag) {
    if (!(rate >= 0 && isfinite(rate))) {
        core_api->fail_at_call("platform_api->set_update_rate", "rate is %g, not 0 or more", (double)rate);
        return;
    }
    if (!(max_lag >= 0 && isfinite(max_lag))) {
        core_api->fail_at_call("platform_api->set_update_rate", "max_lag is %g, not 0 or more", (double)max_lag);
        return;
    }
    core_api->mutex_lock(&loop.lock);
    loop.rate = rate;
    loop.max_lag = max_lag;
    core_api->mutex_unlock(&loop.lock);
}

void platform_loop_queue(void (*fn)(void *data), const void *data, size_t size) {
    size_t entry = aligned(sizeof(queued)) + aligned(size);
    core_api->mutex_lock(&queue.lock);
    if (queue.length + entry > queue.capacity) {
        queue.capacity = queue.capacity * 2 > queue.length + entry ? queue.capacity * 2 : queue.length + entry;
        queue.bytes = core_api->realloc(queue.bytes, queue.capacity);
    }
    unsigned char *at = queue.bytes + queue.length;
    *(queued *)at = (queued){fn, entry};
    if (size) memcpy(at + aligned(sizeof(queued)), data, size);
    queue.length += entry;
    bool wakes_main = queue.wakes_main;
    queue.wakes_main = false;
    core_api->mutex_unlock(&queue.lock);
    if (fn == applying) queue.requeued = true;
    if (wakes_main) bump_signal();
}

// The work queued before it, in order: step 2's first half, and what the updates queued, as they run and once they have
// ended. What it queues in turn waits for the next time. Whether there was any: where there was none and sleeps is set,
// the main thread sleeps next, and the next work queued moves cog_loop_signal.
static bool apply_queue(bool sleeps) {
    double began = metric_begin_timing(&frame_metrics[upload_time]);
    core_api->mutex_lock(&queue.lock);
    unsigned char *bytes = queue.bytes;
    size_t length = queue.length, capacity = queue.capacity;
    queue.bytes = queue.spare;
    queue.capacity = queue.spare_capacity;
    queue.length = 0;
    queue.wakes_main = sleeps && !length;
    core_api->mutex_unlock(&queue.lock);
    queue.requeued = false;
    for (size_t at = 0; at < length; at += ((queued *)(bytes + at))->size) {
        applying = ((queued *)(bytes + at))->fn;
        applying(bytes + at + aligned(sizeof(queued)));
    }
    applying = nullptr;
    queue.spare = bytes;
    queue.spare_capacity = capacity;
    count_main_thread_time(&frame_metrics[upload_time], began);
    return length;
}

static void run_background_items(void) {
    double began = metric_begin_timing(&frame_metrics[background_time]);
    cog_job_run_background(cog_hooks.clock);
    count_main_thread_time(&frame_metrics[background_time], began);
}

// Takes the job's update number index, from 0, if it still runs, with the callback set now: with none set, none does,
// and while paused only a job's first, as one update of a step, which moves the loop's time by its length.
static bool take_update(uint32_t index, cog_update_fn *fn, void **payload) {
    core_api->mutex_lock(&loop.lock);
    *fn = loop.update;
    *payload = loop.update_payload;
    bool runs = *fn && (!loop.paused || (index == 0 && loop.steps_left));
    if (runs && loop.paused) {
        loop.steps_left--;
        loop.held_time += 1 / loop.rate_used;
    }
    core_api->mutex_unlock(&loop.lock);
    return runs;
}

// Delivers the events taken, then runs the updates due, each reading the callback anew, so one set meanwhile is the
// one called, and taking the input snapshot and clearing the debug shapes as it starts; each is followed by the
// high-priority items it left where there are no workers. A pause meanwhile leaves out those after it. The thread's
// arena is reset after the events and after each update: the job's own reset comes only after them all, and without
// workers there is no job. As a job's item, or inline.
static bool run_updates(void *, uint32_t) {
    is_in_update = true;
    cog_arena *arena = core_api->get_thread_arena();
    size_t mark = core_api->arena_mark(arena);
    cog_events_deliver();
    core_api->arena_reset_to(arena, mark);
    uint32_t updates = 0;
    double began = 0;
    for (; updates < loop.due && !quitting(); updates++) {
        cog_update_fn fn;
        void *payload;
        if (!take_update(updates, &fn, &payload)) break;
        if (updates == 0) began = metric_begin_timing(&frame_metrics[update_time]);
        mark = core_api->arena_mark(arena);
        cog_input_snapshot();
        const cog_scene_api *scene = loop_scene_get();
        if (scene) scene->debug_update(1 / loop.rate_used);
        cog_resource_deliver_progress();
        fn(payload);
        loop.updates_run++;
        cog_job_run_high_items();
        core_api->arena_reset_to(arena, mark);
    }
    is_in_update = false;
    // Added before the flag is cleared, so to the frame that draws the updates, which waits for it.
    if (updates && is_metric_on(&frame_metrics[update_time])) {
        loop.update_ended = core_api->get_time();
        metric_count(&frame_metrics[update_time], loop.update_ended - began);
        metric_count(&frame_metrics[update_count], updates);
    }
    __atomic_store_n(&loop.updating, false, __ATOMIC_RELEASE);
    bump_signal();
    return true;
}

// The update rate and lag limit in use: the defaults for 0.
static void get_rate(double *rate, double *max_lag) {
    core_api->mutex_lock(&loop.lock);
    *rate = loop.rate > 0 ? loop.rate : default_rate;
    *max_lag = loop.max_lag > 0 ? loop.max_lag : default_max_lag;
    core_api->mutex_unlock(&loop.lock);
}

double cog_loop_max_lag_get(void) {
    double rate, max_lag;
    get_rate(&rate, &max_lag);
    return max_lag;
}

// The slots since origin that time has reached, or, with before, those before it.
static double count_slots(double time, bool before) {
    double slots = (time - loop.origin) * loop.rate_used;
    return before ? ceil(slots - slot_tolerance) : floor(slots + slot_tolerance) + 1;
}

// How many updates are due at now, counting them as run, with those before a resume and those beyond max_lag's worth
// dropped. With before, only the slots before now are due, not one falling at it: a test's step runs those of the frame
// time it advances over.
static uint32_t count_due(double now, bool before) {
    double rate, max_lag;
    get_rate(&rate, &max_lag);
    if (rate != loop.rate_used) {
        loop.origin += (double)loop.counted / loop.rate_used;
        loop.counted = 0;
        loop.rate_used = rate;
    }
    core_api->mutex_lock(&loop.lock);
    double dropped = count_slots(loop.resumed_at, true);
    core_api->mutex_unlock(&loop.lock);
    if (dropped > (double)loop.counted) loop.counted = (uint64_t)dropped;
    double passed = count_slots(now, before);
    uint64_t owed = passed > (double)loop.counted ? (uint64_t)passed - loop.counted : 0;
    uint64_t most = (uint64_t)fmin(UINT32_MAX, fmax(1, floor(max_lag * rate + slot_tolerance)));
    if (owed > most) {
        loop.counted += owed - most;
        owed = most;
    }
    loop.counted += owed;
    return (uint32_t)owed;
}

// Starts a job running loop.due updates, on a worker, or inline where there is none, with the snapshot and the events
// recorded taken for it.
static void start_job(void) {
    cog_window_snapshot();
    cog_events_take();
    __atomic_store_n(&loop.updating, true, __ATOMIC_RELAXED);
    if (core_api->job_get_worker_count() == 0) {
        run_updates(nullptr, 0);
        return;
    }
    // Asked nothing of: the updating flag tells when it ends.
    core_api->job_release(core_api->job_run(run_updates, nullptr, 1, COG_JOB_HIGH));
}

// Step 3: starts the updates due, or, paused, one of a step's. Without a callback, and paused with no step, slots pass
// with nothing run, but a job still starts to deliver the events recorded.
static void start_updates(bool before) {
    // Read before the slots are counted, so that a resume meanwhile leaves none of them owed.
    core_api->mutex_lock(&loop.lock);
    bool has_update = loop.update, paused = loop.paused, stepping = loop.steps_left;
    core_api->mutex_unlock(&loop.lock);
    uint32_t slots = count_due(cog_hooks.clock(), before);
    loop.due = paused ? stepping : slots;
    if ((loop.due && has_update) || (slots && cog_events_recorded())) start_job();
}

// Waits for the running update job, if any, until cog_hooks.clock reads until at most, and where applies is set applies
// the work queued meanwhile: whether no update runs any more. Not by core_api->job_wait, which would run the update on
// this thread if no worker had taken it yet.
static bool wait_for_update_until(double until, bool applies) {
#ifndef COG_SINGLE_THREAD
    for (;;) {
        uint32_t signal = __atomic_load_n(&cog_loop_signal, __ATOMIC_SEQ_CST);
        if (!updating()) break;
        double left = until - cog_hooks.clock();
        if (left <= 0) return false;
        if (applies && !queue.requeued && apply_queue(true)) continue;
        cog_wait_for(&cog_loop_signal, signal, (uint32_t)ceil(left * 1000));
    }
#endif
    return true;
}

void cog_loop_wait_for_update(void) {
    while (!wait_for_update_until(cog_hooks.clock() + longest_update_wait, false)) {}
}

void cog_loop_start(void) {
    int version = core_api->get_version();
    core_api->log(COG_LOG_INFO, "cog %d.%d.%d", version / 1000000, version / 1000 % 1000, version % 1000);
    double rate, max_lag;
    get_rate(&rate, &max_lag);
    // Named at once, so that the first frame has them all.
    for (size_t i = 0; i < sizeof frame_metrics / sizeof *frame_metrics; i++) is_metric_on(&frame_metrics[i]);
    loop.metrics_began = metric_begin_timing(&frame_metrics[frame_time]);
    loop.origin = cog_hooks.clock();
    loop.rate_used = rate;
    loop.running = true;
    // A resume before the start may have been by another clock.
    core_api->mutex_lock(&loop.lock);
    loop.resumed_at = loop.origin;
    core_api->mutex_unlock(&loop.lock);
    cog_plugin_run_phase(COG_PLUGIN_INIT, 0);
    loop.round_ended = metric_begin_timing(&frame_metrics[wait_time]);
}

void cog_loop_stop(void) {
    cog_loop_wait_for_update();
    if (cog_hooks.hide_window) cog_hooks.hide_window();
    cog_file_wait_for_writes();
    cog_plugin_run_phase(COG_PLUGIN_SHUTDOWN, 0);
    loop.running = false;
    cog_test_end();
}

// The loop's time where cog_hooks.clock reads now, under the lock.
static double get_loop_time(double now) {
    return loop.paused || loop.lifecycle == suspended ? loop.held_time : now - loop.skipped;
}

double platform_loop_time(void) {
    core_api->mutex_lock(&loop.lock);
    double time = get_loop_time(cog_hooks.clock());
    core_api->mutex_unlock(&loop.lock);
    return time;
}

// Changes whether the loop is paused and where the app's lifecycle is, the loop's time going on from where it is:
// standing still where either holds it, else moving with the clock. Under the lock.
static void change_state(bool paused, enum lifecycle lifecycle) {
    double now = cog_hooks.clock();
    loop.held_time = get_loop_time(now);
    loop.skipped = now - loop.held_time;
    loop.paused = paused;
    loop.lifecycle = lifecycle;
}

static void change_lifecycle(enum lifecycle lifecycle) {
    core_api->mutex_lock(&loop.lock);
    change_state(loop.paused, lifecycle);
    core_api->mutex_unlock(&loop.lock);
}

void platform_loop_pause(void) {
    platform_loop_step(0);
}

void platform_loop_step(uint32_t updates) {
    core_api->mutex_lock(&loop.lock);
    bool pauses = !loop.paused;
    if (pauses) change_state(true, loop.lifecycle);
    uint32_t room = UINT32_MAX - loop.steps_left;
    if (loop.update) loop.steps_left += updates < room ? updates : room;
    core_api->mutex_unlock(&loop.lock);
    if (pauses) core_api->log(COG_LOG_INFO, "the loop is paused");
}

void platform_loop_resume(void) {
    core_api->mutex_lock(&loop.lock);
    bool resumes = loop.paused;
    if (resumes) {
        change_state(false, loop.lifecycle);
        loop.steps_left = 0;
        loop.resumed_at = cog_hooks.clock();
    }
    core_api->mutex_unlock(&loop.lock);
    if (resumes) core_api->log(COG_LOG_INFO, "the loop is resumed");
}

bool platform_is_loop_paused(void) {
    core_api->mutex_lock(&loop.lock);
    bool paused = loop.paused;
    core_api->mutex_unlock(&loop.lock);
    return paused;
}

uint32_t platform_loop_get_steps_left(void) {
    core_api->mutex_lock(&loop.lock);
    uint32_t left = loop.steps_left;
    core_api->mutex_unlock(&loop.lock);
    return left;
}

void cog_loop_suspend(void) {
    if (loop.lifecycle == awake) change_lifecycle(suspend_asked);
}

// The frame's steps 3 and 4 when a suspend was asked: the last update, the slots due counted as run, and the writes it
// left, waited for. Paused, no update runs, the events alone delivered.
static void suspend(bool before) {
    cog_loop_wait_for_update();
    cog_event_record((cog_event){COG_EVENT_SUSPEND});
    count_due(cog_hooks.clock(), before);
    loop.due = platform_is_loop_paused() ? 0 : 1;
    start_job();
    cog_loop_wait_for_update();
    cog_file_wait_for_writes();
    end_metrics_frame();
    change_lifecycle(suspended);
    loop.suspended_at = cog_hooks.clock();
    cog_plugin_run_phase(COG_PLUGIN_SUSPEND, 0);
}

void cog_loop_resume(void) {
    if (loop.lifecycle != suspended) return;
    loop.origin += cog_hooks.clock() - loop.suspended_at;
    change_lifecycle(awake);
    loop.metrics_began = metric_begin_timing(&frame_metrics[frame_time]);
    cog_plugin_run_phase(COG_PLUGIN_RESUME, 0);
    loop.round_ended = metric_begin_timing(&frame_metrics[wait_time]);
    cog_event_record_first((cog_event){COG_EVENT_RESUME});
}

static void record_low_memory(void *) {
    cog_event_record((cog_event){COG_EVENT_LOW_MEMORY});
}

void cog_loop_low_memory(void) {
    platform_loop_queue(record_low_memory, nullptr, 0);
    bump_signal();
}

double platform_clock(void) {
    return cog_hooks.clock();
}

// The render callback where the game sets none: scene's default render, or nothing without scene.
static void render_default(void *, cog_gfx_texture target) {
    const cog_scene_api *scene = loop_scene_get();
    if (scene) scene->render_default(target);
}

// Step 4: the render callback given the frame's target, if there is one, then presenting it. While the window is
// minimised there is one only for a frame gfx_api->read_frame asked for.
static void render(void) {
    cog_gfx_texture target = {};
    double began = metric_begin_timing(&frame_metrics[wait_time]);
    if (cog_window_reported()->minimized)
        target = acquire_unseen();
    else if (cog_hooks.acquire)
        target = cog_hooks.acquire();
    metric_end_timing(&frame_metrics[wait_time], began);
    if (!target.id) return;
    core_api->mutex_lock(&loop.lock);
    cog_render_fn fn = loop.render ? loop.render : render_default;
    void *payload = loop.render_payload;
    core_api->mutex_unlock(&loop.lock);
    began = metric_begin_timing(&frame_metrics[render_time]);
    fn(payload, target);
    metric_end_timing(&frame_metrics[render_time], began);
    began = metric_begin_timing(&frame_metrics[present_time]);
    if (cog_hooks.present) cog_hooks.present();
    metric_end_timing(&frame_metrics[present_time], began);
}

bool cog_loop_is_ready_for_input(void) {
    return core_api->job_get_thread_index() == 0 && loop.running && !is_in_update;
}

uint64_t platform_loop_frames(void) {
    return loop.frames;
}

static bool run_frame(void) {
    if (quitting()) return false;
    loop.frames++;
    presented = false;
    bool draws = !updating() && loop.lifecycle == awake && !cog_window_reported()->minimized;
    if (draws && cog_hooks.wait_for_surface) cog_hooks.wait_for_surface();
    count_main_thread_time(&frame_metrics[wait_time], loop.round_ended);
    if (cog_hooks.begin_frame) cog_hooks.begin_frame();
    cog_job_renew_background_budget();
    apply_queue(false);
    if (loop.lifecycle != suspended) cog_plugin_run_phase(COG_PLUGIN_FRAME, 0);
    run_background_items();
    if (loop.lifecycle == suspend_asked) suspend(false);
    if (quitting()) return false;
    if (updating() || loop.lifecycle == suspended) return true;
    // Read before the update starts, so that all of its time counts.
    double until = cog_hooks.clock() + longest_update_wait;
    if (!loop.undrawn) start_updates(false);
    loop.undrawn = !wait_for_update_until(until, true);
    if (quitting()) return false;
    if (loop.undrawn) return true;
    apply_queue(false);
    render();
    end_metrics_frame();
    cog_plugin_run_phase(COG_PLUGIN_BETWEEN_UPDATES, loop.updates_run);
    return !quitting();
}

bool cog_loop_frame(void) {
    bool runs_on = run_frame();
    loop.round_ended = metric_begin_timing(&frame_metrics[wait_time]);
    return runs_on;
}

// False once the engine has quit, the writes in flight waited for.
static bool step_ends(void) {
    if (!quitting()) return true;
    cog_file_wait_for_writes();
    return false;
}

static bool run_step(void) {
    if (quitting()) return step_ends();
    loop.frames++;
    presented = false;
    count_main_thread_time(&frame_metrics[wait_time], loop.round_ended);
    if (cog_hooks.begin_frame) cog_hooks.begin_frame();
    cog_job_renew_background_budget();
    apply_queue(false);
    if (loop.lifecycle != suspended) cog_plugin_run_phase(COG_PLUGIN_FRAME, 0);
    if (loop.lifecycle == suspend_asked) {
        suspend(true);
    } else if (loop.lifecycle == awake) {
        start_updates(true);
        cog_loop_wait_for_update();
    }
    apply_queue(false);
    run_background_items();
    if (loop.lifecycle == awake && !quitting()) {
        render();
        end_metrics_frame();
        cog_plugin_run_phase(COG_PLUGIN_BETWEEN_UPDATES, loop.updates_run);
    }
    return step_ends();
}

bool cog_loop_step(void) {
    bool runs_on = run_step();
    loop.round_ended = metric_begin_timing(&frame_metrics[wait_time]);
    return runs_on;
}

double cog_loop_next_frame_time(void) {
    if (quitting()) return -INFINITY;
    // A running update's end moves the signal; until then, a frame a step on runs the background work.
    if (updating()) return cog_hooks.clock() + 1 / loop.rate_used;
    return loop.origin + (double)loop.counted / loop.rate_used;
}

