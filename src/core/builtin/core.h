// core's private header: core's own, and what the loop takes of it until platform reaches it through the registry.
// What a game's plugin may take of core too is in its api, cog/core.h, which other modules reach through core/api.h.

#ifndef COG_CORE_H
#define COG_CORE_H

#include "core/promises.h"

#include "cog.h"

#include <stdarg.h>
#include <stdint.h>

// Errors (architecture.md, Errors). Each distinct message is logged at COG_LOG_ERROR at most once a second by core's
// clock, or the steps' under cog_test_run; the repeats in between are counted, and its next log carries "(repeated N
// times)".
//
// core_fail_at_call reports a call that fails at the call: the message, "<call>: <fmt's text>", names what the call
// was given, and becomes the calling thread's last error, every time. core_fail_later reports a failure found later,
// whose message starts with the id or path; it sets no last error, since no call failed.

[[gnu::format(printf, 2, 3)]] void core_fail_at_call(const char *call, const char *fmt, ...);
[[gnu::format(printf, 1, 2)]] void core_fail_later(const char *fmt, ...);

// The engine failing, when it cannot start or go on, as without a GPU device or a window: logs fmt's text at
// COG_LOG_ERROR, then exits the process with code 1, on Android without its static destructors. On the web, where a
// page cannot exit, cog.js stops the frames and shows the page's failure message in the canvas's place, and a trap ends
// what was running.
[[noreturn, gnu::format(printf, 1, 2)]] void core_fail_engine(const char *fmt, ...);

// What both do with their formatted message, at now, in seconds on the clock errors are counted by, which tests give.
void cog_report_error(const char *message, bool at_call, double now);

// Forgets when each message was last logged and its repeats, so each is logged at its next failure: for the test
// harness, between tests.
void cog_forget_logged_errors(void);

// Counts errors' repeats by clock, called from any thread, in seconds, or by core's own for NULL: for cog_test_run,
// whose steps' clock it is. Forgets those logged before, whose times are another clock's.
void cog_count_errors_by(double (*clock)(void));

// Parking threads on a 32-bit word, for the mutex and idle workers: a futex on Linux and Android, WaitOnAddress on
// Windows, a table of condition variables keyed by address on Apple. The web has no threads to park: there a wait
// returns at once and a wake does nothing.
//
// cog_wait parks the calling thread while *address holds expected. It may also return for no reason, so the caller
// reads the word again. cog_wait_for parks the same way for at most about milliseconds; Windows' timer may stretch
// it to its tick, some 16 ms. cog_wake_one and cog_wake_all wake one, or every, thread parked on address.

void cog_wait(volatile uint32_t *address, uint32_t expected);
void cog_wait_for(volatile uint32_t *address, uint32_t expected, uint32_t milliseconds);
void cog_wake_one(volatile uint32_t *address);
void cog_wake_all(volatile uint32_t *address);

// The system's malloc and realloc, never core_api's, for the registry's entries and the loaders' table, which are made
// before a game wraps core's allocation; running out of memory is fatal, naming call. cog_copy_system_text gives a
// copy of text. cog_grow_system_items grows items, *capacity items of item_size bytes each, to twice as many, 16 at
// first, and gives where they are now.

char *cog_copy_system_text(const char *call, const char *text);
void *cog_grow_system_items(const char *call, void *items, size_t *capacity, size_t item_size);

// Has counting, the core cog_core_metrics_register makes, count what is allocated through it, where its allocation is
// still core's own (architecture.md, Profiling: Memory). For metrics.c alone: whatever names it links what counts.

void core_metrics_count_memory(cog_core_api *counting);

// Whether the loop has started, as the registry knows by the plugins' init having run: what only main() may do before
// cog_run is refused after.

bool cog_plugin_has_loop_started(void);

// For the registry's folders of carried files, each system's own: folder, a relative path, joined with the current
// folder, in UTF-8 with "/" between names, from the system's malloc; NULL where the system cannot tell, failing call
// with why. The web has no current folder, so there it is folder alone.

char *cog_join_current_folder(const char *call, const char *folder);

// Threads, for the job system's workers (architecture.md, Threading) and network's own, native only. cog_cpu_count
// gives the CPU cores the system has online, at least 1. cog_thread_start starts a thread running fn(arg) that is never
// joined, false if it could not start. name, ASCII and copied, is what a profiler shows it by, cut to 15 characters,
// Linux's most.

uint32_t cog_cpu_count(void);
bool cog_thread_start(const char *name, void (*fn)(void *arg), void *arg);

#if defined(__ANDROID__)
#include <jni.h>

// The process's Java VM, which any module's thread attaches to. An app's activity gives it, before main() starts, since
// the system names a process's VM only from API 31. Without one kept, the get asks the system, for a program that runs
// a VM with no activity of cog's, and gives NULL where there is none or the system does not say.

void cog_android_java_vm_keep(JavaVM *vm);
JavaVM *cog_android_java_vm_get(void);
#endif

// Jobs (architecture.md, Main loop and Jobs), for the main loop, which calls them on the main thread. Where there are
// no workers, in single-thread mode or on one core, cog_job_run_high_items runs the high-priority items the update
// left, right after it; each that returns false is called again at the next call. cog_job_run_background is a frame's
// background step: where the main thread runs background work, it runs background items while what the frame has spent
// of the background budget is less than it, by clock, so an item it starts within the budget finishes past it, and each
// that returns false is called again in the next frame. Where workers run them, each does nothing.
// cog_job_renew_background_budget begins a frame's budget, workers or none, none of it spent.
//
// cog_job_keep_background_on_main keeps background work on the main thread though there are workers, which still run
// high-priority items, until called with false: cog_test_run's switch, on while it runs, so that loads take the same
// steps every run. An item a worker has started already ends there. cog_job_is_background_on_main tells, on the main
// thread, whether it runs the background work: kept so, or for want of workers.

void cog_job_run_high_items(void);
void cog_job_run_background(double (*clock)(void));
void cog_job_renew_background_budget(void);
void cog_job_keep_background_on_main(bool keep);
bool cog_job_is_background_on_main(void);

// Handles (api.md, Handles; architecture.md, Resources and Errors). A table holds one type's handles, each a 64-bit id
// never reused, from any thread at once. An id is its slot's index in bits 0 to 31, its table's tag in bits 32 to 39,
// and its slot's counter in bits 40 to 63, so the tag, never 0, keeps every id non-zero and the ids of two tables
// apart. A slot's counter grows each time its handle retires; a slot whose counter is at its end retires with it.
//
// A handle is live from core_handle_make until core_handle_retire, and stale after. A live handle may hold no object:
// one made before its object, or whose object was put away without retiring it. A call given that empty handle does
// nothing and logs nothing; one given a stale handle does nothing and fails the call, "<call>: <name> <id> is stale",
// unless the table is silent. Handle 0 is ignored silently, as free ignores NULL. A NULL call fails nothing, for a
// caller that holds a lock a log sink may need: it reports the stale handle with core_handle_fail_stale once it lets
// go.
//
// A table starts zeroed, but for its name and silence; it is never freed.

// The table's layout and its get, cog_handle_get, inline, are cog/core.h's; the rest are core's api's handle_ fields,
// core's own code calling them directly.

uint64_t core_handle_make(cog_handles *handles, void *object);
bool core_handle_put(cog_handles *handles, uint64_t id, void *object, const char *call);
void *core_handle_retire(cog_handles *handles, uint64_t id, const char *call);
void core_handle_fail_stale(const cog_handles *handles, uint64_t id, const char *call);

// Resources (api.md, Resources; architecture.md, Resources), for the modules' gets and creates. Every resource sits in
// one handle of core's table, which its create was given. An id's handle, its sub-ids' included, is reserved on its
// first use and kept for the life of the process; a sub-id, "<id>#<label>", belongs to the id before its first '#', and
// loads, unloads, fails and reads its state with it. A handle from core_api->new_resource_id holds an unmanaged resource.
//
// Loading an id neither loaded nor in flight starts a request: the patterns are matched once, then the loader runs once
// as a background job item, on its thread as the request's work. A loader registered with COG_LOADER_READ_FILE is
// given the file at the id's path, and one with COG_LOADER_READ_TRAITS the one at "<id>.traits", both asked of the file
// space at once by a background job item that returns false while either is pending, and closed once the
// request's work is done; a file not found, failed or at no valid path fails the id instead, logged as "\"<id>\": ...", with no loader
// called. Traits not found are given as none; traits that failed fail the id. An fs_api->resource_read is such an item
// too, holding the request's work open until its callback has returned, which runs as the request's work, and so is a
// core_api->resources_wait. A read's file stays open until all the work begun in its callback has ended too. The pieces of
// a core_api->resource_run hold the work open together, each run as the request's work. Unloading the id closes its
// pending reads and drops its waits and its pieces not begun, calling nothing, and its failing drops those pieces too.
// The request's work is done once the loader and all the work held open on it have returned. The id is then READY once every resource created under it is, or FAILED if it was failed,
// nothing was created under it or one of its resources failed, even after. Unloading the id to 0, or its failing,
// destroys every resource under it, and its handles hold nothing until it loads again; unloading also drops its
// request: a loader not yet started is never called, and the creates of its running work are dropped.
//
// Inside a request's work, every get or load of an id makes it a dependency of the request's id, once, whether it was
// loaded already or not: the dependency holds one reference for its dependent until the dependent is unloaded, and an
// unload of it inside the work ends it. The work never waits for a dependency: creates that take one wait for it in
// their modules. A get, load or unload of a sub-id of the request's own id changes nothing, since it loads, unloads and
// fails with its id. A dependency on the id itself, or on an id depending on it, would close a cycle: it fails the id
// that asked for it, logged with the cycle, and holds nothing. The work of a request dropped, or whose id failed, holds
// nothing.
//
// Reloading a loaded id starts a request again, its patterns matched again, whose loader gets reload true: the id
// reads PENDING and counts in flight again until its work is done and nothing under it is pending. Its work holds
// nothing, and its unloads release nothing. Its creates go into the handles its resources are in: one into a handle
// whose resource a module marked lost puts the new one in its place, one into a live resource's keeps it and drops the
// new one, and one into a handle holding nothing puts it as a first load does. A create into a handle holding another
// type fails the id, as does the work ending with a handle of the id not created into again, each logged as
// "\"<id>\": ..." naming the handle's id. Until a reload's create into a handle has landed, the handle reads
// reloading, so its module holds its updates to the resource and applies them after the create, in order.

// A module's type of resource is cog/core.h's cog_resource_type, and the calls below core's api's resource_ fields.

// Core's get, which every module's get wraps: the id's handle at once, starting its id's request and holding it as one
// core_api->resources_load would when it is not loaded. 0 for a NULL id and, when type is given, for an id whose handle
// holds a resource of another type, failing call. ready, when given, gets the object the handle holds once its id is
// READY, and while it reloads, once that object is READY; NULL otherwise.
cog_resource core_resource_get(const char *id, const cog_resource_type *type, const char *call, void **ready);

// What a create does once it has made object, a resource of type that starts in state, PENDING or READY: puts it into
// res, and gives what the create returns, res's handle or 0. Inside a request's work, res must be its id's handle or a
// sub-id's, holding nothing, or as the Resources section says in a reload; outside any, a handle from
// core_api->new_resource_id holding nothing or a lost resource; for any other the create is refused, giving 0 and failing
// call. A stale handle is refused the same way, handle 0 silently. Into a request's id that was unloaded or failed
// since, the create is dropped silently, giving res's handle. Refused or dropped, object is destroyed before this
// returns.
uint64_t core_resource_put(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                          const char *call);

// core_resource_put for a resource that is part of another, such as an atlas's texture, which its owner destroys with
// itself, so it never outlives it: res is a handle from core_api->new_resource_id, refused as core_resource_put refuses
// one outside any request's work, whatever request's work the calling thread runs.
uint64_t core_resource_put_part(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                               const char *call);

// Whether handle is an id's or a sub-id's, managed: false for one from core_api->new_resource_id, for 0 and for a stale one.
bool core_resource_managed(uint64_t handle);

// The id whose handle, or sub-id's, handle is, as core_api->resource_id was given it: valid for the life of the process,
// since an id keeps its handle. NULL for a handle from core_api->new_resource_id, for 0 and for a stale one.
const char *core_resource_id_of(uint64_t handle);

// A pending resource turned ready, or failed for the reason fmt gives. A managed one failing fails its id, logged
// once as "\"<id>\": <type>: <reason>", which destroys every resource of the id, object included, before this
// returns; an unmanaged one is logged as "<type> <handle>: <reason>" and kept, reading failed. Each does nothing
// unless handle still holds object.
void core_resource_ready(uint64_t handle, const void *object);
[[gnu::format(printf, 3, 4)]] void core_resource_failed(uint64_t handle, const void *object, const char *fmt, ...);

// The object of type that handle holds, and its state when state is given. NULL and FAILED for 0 silently, and for a
// stale handle or one holding another type, failing call. A handle holding nothing gives NULL silently, PENDING while
// its id loads and FAILED otherwise. The object stays until its type's destroy is called with it. reloading, when
// given, says whether handle's id is reloading and its reload has not created into handle yet: the module holds its
// updates to the resource until that create has landed, and applies them after its data, in order.
void *core_resource_object(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state,
                          bool *reloading);

// core_resource_object for a call that refuses a handle reading FAILED, as playing a failed sound is refused: why gets
// the reason for the call to fail with, logged once the caller's locks are let go, or "" where the read logged it
// already, for a stale handle or one holding another type, and for 0 and a handle not reading FAILED. An id's handle
// reads "\"<id>\" is not loaded", "\"<id>\" holds no <type>" when its id is READY without creating into it, and
// "\"<id>\" failed" otherwise; an unmanaged one "<type> 0x<handle> failed", or "resource 0x<handle> holds no <type>"
// while it holds nothing.
void *core_resource_object_why(uint64_t handle, const cog_resource_type *type, const char *call,
                              cog_resource_state *state, char why[COG_RESOURCE_WHY_SIZE]);

// The game's destroy of what handle holds, which must be of type: an unmanaged resource is destroyed, and its handle
// retired, so it is stale after; destroying an id's resource is refused, failing call. 0 and a handle of an id holding
// nothing do nothing silently; a stale handle fails call.
void core_resource_destroy(uint64_t handle, const cog_resource_type *type, const char *call);

// A module's resource whose contents are gone, such as a GPU object after device loss: it reads PENDING, and the next
// create into its handle, its id's reload's or the game's for an unmanaged one, puts the new resource in its place.
// Does nothing unless handle still holds object, not failed nor lost already.
void core_resource_lost(uint64_t handle, const void *object);

// Inside the work of handle's id's reload, the object of type that handle holds while the reload has not created into
// it yet, as core_resource_object's reloading says, with whether it is lost in *lost: NULL otherwise, silently, for any
// handle, and at once outside any reload's work. A module whose objects keep what a loss leaves, such as an atlas's
// sprite its place, keeps it with core_resource_keep.
void *core_resource_awaited(uint64_t handle, const cog_resource_type *type, bool *lost);

// A create that keeps object, which handle holds, in place of a new one: inside the work of handle's id's reload, not
// yet created into handle, it counts as that create, and a lost object is no longer lost, reading PENDING until its
// module makes it ready or fails it. False, doing nothing, otherwise, as for an object handle no longer holds.
bool core_resource_keep(uint64_t handle, const void *object);

// An unmanaged resource its module makes again in place, such as a font's glyph after device loss: it reads PENDING
// until the module makes it ready or fails it. Does nothing unless handle holds object, unmanaged, not failed nor lost.
void core_resource_pending(uint64_t handle, const void *object);

// Requests the id of id, or of its sub-id, again: its loader runs again with reload true, as this section's opening
// says. An id not loaded, or failed, is not requested. An id whose loader has not started yet needs
// no reload; one whose work is running is requested again once it ends.
void core_resource_reload(const char *id);

// Requests again, as core_resource_reload does, every loaded id holding a resource marked lost, its sub-ids' included.
void core_resource_reload_lost(void);

// Delivers core_api->on_resource_progress's event, once at the start of each update, on its thread, before the update
// callback: while ids are in flight, what is done over what started since loading began: ids, landed once ready,
// failed or unloaded, the pieces of their loaders' work, and the resources they create, an id that lands taking what it
// waited for with it; then once with loading false and 1; with nothing loaded since, nothing.
void cog_resource_deliver_progress(void);

// A request whose work stays open after its loader returns, such as a read the loader started.
typedef struct cog_resource_request cog_resource_request;

// Holds open the request whose work the calling thread runs, so the id is not done until cog_resource_work_done is
// called with what it gave, and the files its loader was given with it; NULL outside any request's work.
cog_resource_request *cog_resource_work_hold(void);
void cog_resource_work_done(cog_resource_request *request);

// fs_api->resource_read, which files' api holds over the requests kept here: reads path through the file
// space for res's id, from inside its loader, its callbacks or its pieces, as api.md, Files, says.
void core_resource_read(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload);

// core_api->resources_wait: calls fn as the work of res's id's request, held open until then, once each of ids holds a
// resource in its own handle, in whatever state, or can get none, being failed, not loaded or with no work running.
void core_resources_wait(cog_resource res, const char *const *ids, uint32_t count, cog_resources_wait_fn fn,
                         void *payload);

// core_api->resource_run and resource_alloc, a loader's work in pieces and the memory they share, as api.md says.
void core_resource_run(cog_resource res, cog_resource_run_fn fn, void *payload, uint32_t count);
void *core_resource_alloc(cog_resource res, size_t size);

// Loads id, an embedded "cog:" one, for good, with fn as its loader, which no pattern matched or registered replaces:
// its request runs at once on the calling thread, so what fn creates is in the id's handles when this returns, and
// its reloads call fn again. Gets, loads and unloads of it change nothing. Embedding an id again does nothing.
void core_resource_embed(const char *id, cog_resource_loader_fn fn, void *payload);

// The type of CPU data, data.c's.
extern const cog_resource_type cog_data_type;

// The built-in "*" loader, data.c's, which cog_core_builtin_register registers: the file's bytes as CPU data.
void cog_data_load(void *payload, cog_resource res, const char *id, cog_bytes file, cog_bytes traits,
                   bool reload);

// What core_api->loader_register registered for a pattern.
typedef struct cog_loader {
    cog_resource_loader_fn fn;
    void *payload;
    uint32_t flags; // COG_LOADER_READ_*
} cog_loader;

// The loader whose pattern matches id best, by Resources' rules, into *out: false with none. Two matching equally well
// write into tie, tie_size long, what to log, the later one winning; otherwise tie is left as it was. Takes the
// loaders' lock, never Resources', so Resources calls it under its own. tie may be NULL where tie_size is 0.
bool cog_match_loader(const char *id, cog_loader *out, char *tie, size_t tie_size);

// The functions cog_core_builtin_register puts in core's api, each named core_ and its field, in the struct's order,
// but for the errors', handles' and resource types' above, with their contracts. Core's own code calls them directly,
// but for alloc, alloc_zero, realloc, free and log, which it calls through the registered core, core_api's, so a wrapper
// of them sees core's allocations and lines too.
void *core_alloc(size_t size);
void *core_alloc_zero(size_t size);
void *core_realloc(void *ptr, size_t size);
void core_free(void *ptr);
cog_arena *core_arena_create(size_t block_size);
void core_arena_destroy(cog_arena *arena);
void *core_arena_alloc(cog_arena *arena, size_t size, size_t align);
void *core_arena_alloc_zero(cog_arena *arena, size_t size, size_t align);
size_t core_arena_mark(const cog_arena *arena);
void core_arena_reset_to(cog_arena *arena, size_t mark);
void core_arena_reset(cog_arena *arena);
cog_arena *core_get_thread_arena(void);
cog_job core_job_run(cog_job_fn fn, void *payload, uint32_t count, cog_job_priority priority);
void core_job_wait(cog_job job);
bool core_job_is_done(cog_job job);
uint32_t core_job_get_progress(cog_job job);
void core_job_cancel(cog_job job);
void core_job_release(cog_job job);
void core_set_background_budget(float seconds);
uint32_t core_job_get_worker_count(void);
uint32_t core_job_get_thread_index(void);
bool core_job_is_in_background(void);
bool core_spend_background_time(double seconds);
uint64_t core_atomic_load(volatile uint64_t *p);
void core_atomic_store(volatile uint64_t *p, uint64_t v);
uint64_t core_atomic_add(volatile uint64_t *p, uint64_t v);
bool core_atomic_cas(volatile uint64_t *p, uint64_t expected, uint64_t desired);
void core_mutex_lock(cog_mutex *mutex);
bool core_mutex_try_lock(cog_mutex *mutex);
void core_mutex_unlock(cog_mutex *mutex);
double core_get_time(void);
cog_rng core_rng_seed(uint64_t seed);
uint32_t core_rng_u32(cog_rng *rng);
float core_rng_float(cog_rng *rng);
int32_t core_rng_range(cog_rng *rng, int32_t min, int32_t max);
void core_log(cog_log_level level, const char *fmt, ...);
void core_vlog(cog_log_level level, const char *fmt, va_list args);
void core_set_log_level(cog_log_level min_level);
void core_on_log(cog_log_fn fn, void *payload);
const char *core_get_last_error(void);
int core_get_version(void);
cog_resource core_resource_id(const char *id);
cog_resource core_new_resource_id(void);
void core_resource_fail(cog_resource res, const char *fmt, ...);
void core_on_resource_progress(cog_resource_progress_fn fn, void *payload);
void core_resources_load(const char *const *ids, uint32_t count);
void core_resources_unload(const char *const *ids, uint32_t count);
cog_resource_state core_get_resource_state(const char *id);
void core_data_create(cog_resource res, cog_bytes data);
cog_bytes core_data_get(const char *id);
void core_loader_register(const char *pattern, uint32_t flags, cog_resource_loader_fn fn, void *payload);

// The metrics' functions that metrics.c, which cog_core_metrics_register alone links, shares with their text's,
// metrics_text.c, and that takes of it. core_metrics_gather_frame, on the main thread as each frame ends, adds the
// finished one to the second that core_metrics_format gives once it is whole.
uint32_t core_metrics_read(cog_metric_value *out_values, uint32_t capacity, uint64_t *out_frame);
void core_metrics_gather_frame(void);
void core_metrics_format(char *text, size_t size);

// core_api->string_keep: the one copy kept of text until the process ends.
const char *core_string_keep(const char *text);

#endif // COG_CORE_H
