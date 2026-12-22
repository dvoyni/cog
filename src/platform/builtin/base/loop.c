// The main loop's frame, shared by every system: its four steps, updates at a fixed rate in a job, caught up to a lag
// limit, render between them, the main thread's work queue, and the plugins' lifetimes (api.md, Main loop;
// architecture.md, Main loop and Threading; base.h).
//
// The callbacks and the rate are set from any thread under one lock; the rest belongs to the main thread, except the
// updating flag, which the update job clears as it ends. Update k falls due at origin + k / rate, so the updates due
// at a frame are the slots passed since the last counted, however late the frame or long the previous update. Changing
// the rate moves the origin to the next slot under the old rate and counts again from there, and resuming moves it on
// by the time suspended.

#include "core/builtin/core.h"
#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

constexpr double default_rate = 60, default_max_lag = 0.25;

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

// gfx, audio and scene, each got from the registry at its first ask and kept once found, as src/*/api.h keep theirs;
// where the game composed none, each ask finds none again, since the registry never changes once cog_run or
// cog_test_run has started.
const cog_gfx_api *cog_loop_gfx_get(void) {
    static const cog_gfx_api *kept;
    const cog_gfx_api *api = __atomic_load_n(&kept, __ATOMIC_RELAXED);
    if (!api) __atomic_store_n(&kept, api = cog_gfx_api_get(), __ATOMIC_RELAXED);
    return api;
}

static const cog_audio_api *loop_audio_get(void) {
    static const cog_audio_api *kept;
    const cog_audio_api *api = __atomic_load_n(&kept, __ATOMIC_RELAXED);
    if (!api) __atomic_store_n(&kept, api = cog_audio_api_get(), __ATOMIC_RELAXED);
    return api;
}

static const cog_scene_api *loop_scene_get(void) {
    static const cog_scene_api *kept;
    const cog_scene_api *api = __atomic_load_n(&kept, __ATOMIC_RELAXED);
    if (!api) __atomic_store_n(&kept, api = cog_scene_api_get(), __ATOMIC_RELAXED);
    return api;
}

cog_gfx_texture cog_loop_acquire_window(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    return gfx ? gfx->acquire_window() : (cog_gfx_texture){};
}

// The main thread's, false from each frame's start until its present.
static bool waited_for_display;

void cog_loop_present_window(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    waited_for_display = gfx && gfx->present_window();
}

bool cog_loop_has_waited_for_display(void) {
    return waited_for_display;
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
    if (gfx && cog_hooks.acquire == cog_loop_acquire_window) gfx->open_window(window);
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
    cog_mutex lock; // guards the callbacks and the rate set
    cog_update_fn update;
    void *update_payload;
    cog_render_fn render;
    void *render_payload;
    double rate, max_lag; // as set: 0 for the default
    // Atomics.
    bool quit;
    bool updating; // the update job runs
    // The main thread's.
    double origin;   // when slot 0 fell due, under rate_used
    double rate_used;
    uint64_t counted; // slots run or dropped since origin
    uint32_t due;     // the updates the running job runs
    enum { awake, suspend_asked, suspended } lifecycle;
    double suspended_at;  // by cog_hooks.clock, while suspended
    double suspended_for; // the time spent suspended before
    uint64_t frames;      // frames and steps begun
} loop;

// One queued piece of work, its data's copy after it, aligned.
typedef struct queued {
    void (*fn)(void *data);
    size_t size; // the entry's, header and padding included
} queued;

// A size rounded up to keep what follows aligned for any C type.
static size_t aligned(size_t size) {
    return (size + alignof(max_align_t) - 1) / alignof(max_align_t) * alignof(max_align_t);
}

// The work queued for the next frame, under the lock, swapped with the spare buffer, the main thread's own, as a frame
// takes it.
static struct {
    cog_mutex lock;
    unsigned char *bytes;
    size_t length, capacity;
    unsigned char *spare;
    size_t spare_capacity;
} queue;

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

void platform_on_update(cog_update_fn fn, void *payload) {
    core_api->mutex_lock(&loop.lock);
    loop.update = fn;
    loop.update_payload = payload;
    core_api->mutex_unlock(&loop.lock);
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
    core_api->mutex_unlock(&queue.lock);
}

// Step 2's first half: the work queued before it, in order. What it queues in turn waits for the next frame.
static void apply_queue(void) {
    core_api->mutex_lock(&queue.lock);
    unsigned char *bytes = queue.bytes;
    size_t length = queue.length, capacity = queue.capacity;
    queue.bytes = queue.spare;
    queue.capacity = queue.spare_capacity;
    queue.length = 0;
    core_api->mutex_unlock(&queue.lock);
    for (size_t at = 0; at < length; at += ((queued *)(bytes + at))->size)
        ((queued *)(bytes + at))->fn(bytes + at + aligned(sizeof(queued)));
    queue.spare = bytes;
    queue.spare_capacity = capacity;
}

// Delivers the events taken, then runs the updates due, each reading the callback anew, so one set meanwhile is the
// one called, and taking the input snapshot and clearing the debug shapes as it starts; each is followed by the
// high-priority items it left where there are no workers. As a job's item, or inline.
static bool run_updates(void *, uint32_t) {
    cog_events_deliver();
    for (uint32_t i = 0; i < loop.due && !quitting(); i++) {
        core_api->mutex_lock(&loop.lock);
        cog_update_fn fn = loop.update;
        void *payload = loop.update_payload;
        core_api->mutex_unlock(&loop.lock);
        if (!fn) break;
        cog_input_snapshot();
        const cog_scene_api *scene = loop_scene_get();
        if (scene) scene->debug_update(1 / loop.rate_used);
        cog_resource_deliver_progress();
        fn(payload);
        cog_job_run_high_items();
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

// How many updates are due at now, counting them as run, with those beyond max_lag's worth dropped. With before, only
// the slots before now are due, not one falling at it: a test's step runs those of the frame time it advances over.
static uint32_t count_due(double now, bool before) {
    double rate, max_lag;
    get_rate(&rate, &max_lag);
    if (rate != loop.rate_used) {
        loop.origin += (double)loop.counted / loop.rate_used;
        loop.counted = 0;
        loop.rate_used = rate;
    }
    double slots = (now - loop.origin) * rate;
    double passed = before ? ceil(slots - slot_tolerance) : floor(slots + slot_tolerance) + 1;
    uint64_t owed = passed > (double)loop.counted ? (uint64_t)passed - loop.counted : 0;
    uint64_t most = (uint64_t)fmin(UINT32_MAX, fmax(1, floor(max_lag * rate + slot_tolerance)));
    if (owed > most) {
        loop.counted += owed - most;
        owed = most;
    }
    loop.counted += owed;
    return (uint32_t)owed;
}

static bool has_update(void) {
    core_api->mutex_lock(&loop.lock);
    bool has = loop.update;
    core_api->mutex_unlock(&loop.lock);
    return has;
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

// Step 4: starts the updates due. Without a callback, slots pass with nothing run, but a job still starts to deliver
// the events recorded.
static void start_updates(bool before) {
    loop.due = count_due(cog_hooks.clock(), before);
    if (loop.due && (has_update() || cog_events_recorded())) start_job();
}

void cog_loop_wait_for_update(void) {
#ifndef COG_SINGLE_THREAD
    // Not core_api->job_wait, which would run the update on this thread if no worker had taken it yet.
    for (;;) {
        uint32_t signal = __atomic_load_n(&cog_loop_signal, __ATOMIC_SEQ_CST);
        if (!updating()) return;
        cog_wait(&cog_loop_signal, signal);
    }
#endif
}

void cog_loop_start(void) {
    int version = core_api->get_version();
    core_api->log(COG_LOG_INFO, "cog %d.%d.%d", version / 1000000, version / 1000 % 1000, version % 1000);
    double rate, max_lag;
    get_rate(&rate, &max_lag);
    loop.origin = cog_hooks.clock();
    loop.rate_used = rate;
    const cog_audio_api *audio = loop_audio_get();
    if (audio) audio->start(!cog_test_no_audio());
    cog_plugin_run_phase(COG_PLUGIN_INIT);
}

void cog_loop_stop(void) {
    cog_loop_wait_for_update();
    cog_file_wait_for_writes();
    const cog_audio_api *audio = loop_audio_get();
    if (audio) audio->stop();
    cog_plugin_run_phase(COG_PLUGIN_SHUTDOWN);
    cog_test_end();
}

void cog_loop_suspend(void) {
    // Atomic, as an update reads it through platform_loop_time.
    if (loop.lifecycle == awake) __atomic_store_n(&loop.lifecycle, suspend_asked, __ATOMIC_RELAXED);
}

// The frame's step 4 when a suspend was asked: the last update, the slots due counted as run, and the writes it left,
// waited for.
static void suspend(bool before) {
    cog_loop_wait_for_update();
    cog_event_record((cog_event){COG_EVENT_SUSPEND});
    count_due(cog_hooks.clock(), before);
    loop.due = 1;
    start_job();
    cog_loop_wait_for_update();
    cog_file_wait_for_writes();
    loop.lifecycle = suspended;
    loop.suspended_at = cog_hooks.clock();
    const cog_audio_api *audio = loop_audio_get();
    if (audio) audio->suspend();
    cog_plugin_run_phase(COG_PLUGIN_SUSPEND);
}

void cog_loop_resume(void) {
    if (loop.lifecycle != suspended) return;
    double away = cog_hooks.clock() - loop.suspended_at;
    loop.origin += away;
    loop.suspended_for += away;
    loop.lifecycle = awake;
    const cog_audio_api *audio = loop_audio_get();
    if (audio) audio->resume();
    cog_plugin_run_phase(COG_PLUGIN_RESUME);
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

double platform_loop_time(void) {
    // An update runs only while awake or asked to suspend, so it reads suspended_for while nothing writes it.
    if (__atomic_load_n(&loop.lifecycle, __ATOMIC_RELAXED) == suspended) return loop.suspended_at - loop.suspended_for;
    return cog_hooks.clock() - loop.suspended_for;
}

// The render callback where the game sets none: scene's default render, or nothing without scene.
static void render_default(void *, cog_gfx_texture target) {
    const cog_scene_api *scene = loop_scene_get();
    if (scene) scene->render_default(target);
}

// Step 3: the render callback given the frame's target, if there is one and the window is not minimised, then
// presenting it.
static void render(void) {
    if (cog_window_reported()->minimized) return;
    cog_gfx_texture target = cog_hooks.acquire ? cog_hooks.acquire() : (cog_gfx_texture){};
    if (!target.id) return;
    core_api->mutex_lock(&loop.lock);
    cog_render_fn fn = loop.render ? loop.render : render_default;
    void *payload = loop.render_payload;
    core_api->mutex_unlock(&loop.lock);
    fn(payload, target);
    if (cog_hooks.present) cog_hooks.present();
}

uint64_t platform_loop_frames(void) {
    return loop.frames;
}

bool cog_loop_frame(void) {
    if (quitting()) return false;
    loop.frames++;
    waited_for_display = false;
    if (cog_hooks.begin_frame) cog_hooks.begin_frame();
    apply_queue();
    if (loop.lifecycle != suspended) cog_plugin_run_phase(COG_PLUGIN_FRAME);
    cog_job_run_background(cog_hooks.clock);
    if (loop.lifecycle == suspend_asked) suspend(false);
    if (updating() || loop.lifecycle == suspended) return !quitting();
    render();
    if (!quitting()) start_updates(false);
    return !quitting();
}

// False once the engine has quit, the writes in flight waited for.
static bool step_ends(void) {
    if (!quitting()) return true;
    cog_file_wait_for_writes();
    return false;
}

bool cog_loop_step(void) {
    if (quitting()) return step_ends();
    loop.frames++;
    waited_for_display = false;
    if (cog_hooks.begin_frame) cog_hooks.begin_frame();
    apply_queue();
    if (loop.lifecycle != suspended) cog_plugin_run_phase(COG_PLUGIN_FRAME);
    if (loop.lifecycle == suspend_asked) {
        suspend(true);
    } else if (loop.lifecycle == awake) {
        start_updates(true);
        cog_loop_wait_for_update();
    }
    apply_queue();
    cog_job_run_background(cog_hooks.clock);
    if (loop.lifecycle == awake && !quitting()) render();
    return step_ends();
}

double cog_loop_next_frame_time(void) {
    if (quitting()) return -INFINITY;
    // A running update's end moves the signal; until then, a frame a step on runs the background work.
    if (updating()) return cog_hooks.clock() + 1 / loop.rate_used;
    return loop.origin + (double)loop.counted / loop.rate_used;
}

