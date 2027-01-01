// cog/core.h: core's api: basic types, handles, memory, jobs, sync, time, logging, errors, the version,
// resources and metrics. Transcribed from docs/api.md, core; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_CORE_H
#define COG_PUBLIC_CORE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "plugin.h"

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>   // cog_handle_get's lock, under MSVC
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_bytes { const void *ptr; size_t size; } cog_bytes;   // a view of memory owned elsewhere

#ifndef __cplusplus
#define COG_BYTES(x)  ((cog_bytes){ &(x), sizeof(x) })
#else
#define COG_BYTES(x)  (cog_bytes{ &(x), sizeof(x) })
#endif
// COG_BYTES and COG_GFX_SET_GROUP work in C and in C++, MSVC included: under __cplusplus, their headers give them forms C++ accepts.
#ifndef __cplusplus
#define COG_STATIC_ASSERT(condition, message) _Static_assert(condition, message)   // _Static_assert in C, static_assert in C++: locks scene's components' layouts
#else
#define COG_STATIC_ASSERT(condition, message) static_assert(condition, message)
#endif

// typedef struct cog_<name> { uint64_t id; } cog_<name>;   // the pattern every handle type follows

// Arenas: fast bump allocation, freed all at once. They grow by chaining blocks.
// An arena is used by one thread at a time.
typedef struct cog_arena cog_arena;

// Thread arena reset: before each unit of work (the update callback, the events delivered before it, or one
// call of a job item) the engine takes a mark, and afterwards resets the arena to it. Each of the updates run
// back to back to catch up is a unit of its own. Memory from the thread arena therefore lives only until the
// current unit of work returns. Work that runs nested on the same thread, such as job items run inside
// job_wait, resets only to its own mark, so the outer work's memory survives.
// A job item that returns false loses its thread-arena memory; state that must last until the next call
// belongs elsewhere.

#ifndef __cplusplus
#define COG_ARENA_ALLOC(arena, type)          ((type *)cog_core_api_get()->arena_alloc((arena), sizeof(type), _Alignof(type)))
#define COG_ARENA_ALLOC_ARRAY(arena, type, n) ((type *)cog_core_api_get()->arena_alloc((arena), sizeof(type) * (n), _Alignof(type)))
#else
#define COG_ARENA_ALLOC(arena, type)          (static_cast<type *>(cog_core_api_get()->arena_alloc((arena), sizeof(type), alignof(type))))
#define COG_ARENA_ALLOC_ARRAY(arena, type, n) (static_cast<type *>(cog_core_api_get()->arena_alloc((arena), sizeof(type) * (n), alignof(type))))
#endif
// The arena macros work in C and in C++, MSVC included: under __cplusplus, cog/core.h gives them forms with alignof.

typedef struct cog_job { uint64_t id; } cog_job;

typedef enum cog_job_priority { COG_JOB_HIGH, COG_JOB_BACKGROUND } cog_job_priority;

// Items with different indices run at once; the same index never runs twice at once.
typedef COG_THREADSAFE bool (*cog_job_fn)(void *payload, uint32_t index);   // true = item finished

// Mutex. Zero-initialised means unlocked; there is no init or destroy.
// Does nothing in single-thread mode, where try-lock returns true.
// Its layout is published for cog_handle_get, which takes the uncontended lock inline: state reads 0 unlocked,
// 1 locked and 2 locked with threads waiting.
typedef struct cog_mutex { uint32_t state; } cog_mutex;

// PCG32. Each caller owns its own generator, used by one thread at a time.
typedef struct cog_rng { uint64_t state, inc; } cog_rng;

// Handle tables: one type's handles, each a 64-bit id never reused, from any thread at once. An id is its slot's index
// in bits 0 to 31, its table's tag in bits 32 to 39, never 0, and its slot's counter in bits 40 to 63. A table starts
// zeroed but for name, silent and first_counter, and is never freed; the rest is the table's own.
typedef struct cog_handle_slot {
    void *object;
    uint32_t counter;     // its handle's while live; while free, the next handle's
    uint32_t next_free;   // while free: the next free slot's index plus 1, or 0 for none
} cog_handle_slot;

typedef struct cog_handles {
    const char *name;         // the type's name in messages, such as "job"
    bool silent;              // stale uses log nothing, for objects that end by themselves, such as voices
    uint32_t first_counter;   // the counter each new slot starts at: 0, or near its end in tests
    cog_mutex mutex;
    uint32_t tag;             // 0 until the first handle is made
    cog_handle_slot *slots;
    uint32_t count, capacity;
    uint32_t free;            // the first free slot's index plus 1, or 0 for none
} cog_handles;

#define COG_HANDLE_LAST_COUNTER ((1u << 24) - 1)   // the largest counter a slot reaches; at it, the slot retires with its handle

typedef enum cog_log_level {
    COG_LOG_TRACE, COG_LOG_DEBUG, COG_LOG_INFO, COG_LOG_WARN, COG_LOG_ERROR, COG_LOG_FATAL
} cog_log_level;

typedef COG_THREADSAFE void (*cog_log_fn)(void *payload, cog_log_level level, const char *message);

#ifndef NDEBUG
#define COG_ASSERT(cond)   ((cond) ? (void)0 : cog_core_api_get()->log(COG_LOG_FATAL, "assertion failed: %s at %s:%d", #cond, __FILE__, __LINE__))   // unless NDEBUG: logs the failed condition, file and line at COG_LOG_FATAL; with NDEBUG: nothing
#else
#define COG_ASSERT(cond)   ((void)0)
#endif

#define COG_VERSION_MAJOR 0
#define COG_VERSION_MINOR 2
#define COG_VERSION_PATCH 0
#define COG_VERSION COG_VERSION_NUM(COG_VERSION_MAJOR, COG_VERSION_MINOR, COG_VERSION_PATCH)   // this header's

typedef struct cog_resource { uint64_t id; } cog_resource;   // a handle a resource of any type is created into

typedef enum cog_resource_state {
    COG_RESOURCE_PENDING,   // still loading
    COG_RESOURCE_READY,     // loaded
    COG_RESOURCE_FAILED,    // could not be loaded, or not loaded
} cog_resource_state;

// A loader creates the id's resource into res, and a container's resources into its sub-ids' handles,
// core_api->resource_id("<id>#<label>"). It runs as a background job item and returns nothing: the id is done once the
// loader, every read it started (fs_api->resource_read), every wait (resources_wait) and every piece (resource_run) have
// returned, and ready once everything it created is.
// file: the bytes of the file at path id, valid until the id is done, when the loader was registered with
// COG_LOADER_READ_FILE; otherwise empty.
// traits: the bytes of the file's traits, "<id>.traits", valid as file's are, when the loader was registered with
// COG_LOADER_READ_TRAITS; ptr NULL where there is no such file, or without the flag. A module's reader makes its desc
// of them, as gfx_api->image_read_traits does, and a game's own are read with cog/json.h.
// reload: the id is being recreated (device loss) into the same handles, so do not write game state; its gets,
// loads and unloads then change no reference counts.
// Ids it gets or loads are its dependencies, held until it is unloaded or unloads them; it waits for none, but for
// those it gives resources_wait.
// Its own sub-ids are not: they load, unload and fail with its id, so getting one only gives its handle. A dependency
// that would close a cycle, its own id included, fails its id, and the cycle is logged.
typedef COG_THREADSAFE void (*cog_resource_loader_fn)(void *payload, cog_resource res, const char *id, cog_bytes file,
                                                      cog_bytes traits, bool reload);

// What a loader is given, the files read before it is called.
#define COG_LOADER_READ_FILE   (1u << 0)   // the file at path id
#define COG_LOADER_READ_TRAITS (1u << 1)   // its traits, the file at "<id>.traits", which may not be there

// Called once each of the count resources waited for holds something or has failed: failed[i], valid during the call,
// tells whether the i-th failed. See resources_wait.
typedef COG_THREADSAFE void (*cog_resources_wait_fn)(void *payload, cog_resource res, const bool *failed, uint32_t count);

// One piece of a loader's work. index is from 0 to one less than the count given. See resource_run.
typedef COG_THREADSAFE void (*cog_resource_run_fn)(void *payload, cog_resource res, uint32_t index);

// Event: overall progress of everything in flight, dependencies included, 0..1: what is done, ready or failed, over what
// started since loading began, each id, each piece of a loader's work (resource_run) and each resource an id creates
// counting as one, so it steps back as more start; once more with loading false when done.
typedef void (*cog_resource_progress_fn)(void *payload, bool loading, float progress);

// A plugin's type of resource, such as a texture, defined statically: its address tells types apart. destroy runs on
// the thread that unloads, fails or destroys the resource, or whose create was refused or dropped, with no lock of
// core's held; it may defer the work, such as to the main thread.
typedef struct cog_resource_type {
    const char *name;   // in messages
    void (*destroy)(void *object);
} cog_resource_type;

#define COG_RESOURCE_WHY_SIZE 256   // resource_object_why's why

// A metric: a named number a running game tells about its own work, one value for each frame. Dense, in the order named; 0 = none.
typedef uint32_t cog_metric;

typedef enum cog_metric_unit {
    COG_METRIC_COUNT,     // how many
    COG_METRIC_BYTES,
    COG_METRIC_SECONDS,
} cog_metric_unit;

typedef struct cog_metric_value {   // one metric in the last finished frame
    const char     *name;    // valid until the process ends
    cog_metric_unit unit;
    bool            stands;  // kept from frame to frame, as metric_get was given it
    double          value;   // in its unit
} cog_metric_value;

typedef struct cog_core_api {
    // General allocation. Never returns NULL: running out of memory logs at COG_LOG_FATAL, which ends the process.
    // A game replaces allocation by wrapping alloc, realloc and free; cog and the C libraries compiled into it then
    // allocate through its wrapper, while wgpu-native and the system's libraries keep their own.
    COG_THREADSAFE void *(*alloc)(size_t size);
    COG_THREADSAFE void *(*alloc_zero)(size_t size);   // alloc's memory, zeroed
    COG_THREADSAFE void *(*realloc)(void *ptr, size_t size);   // ptr NULL = alloc
    COG_THREADSAFE void (*free)(void *ptr);   // ptr NULL = nothing

    // Arenas: allocate their blocks through alloc.
    COG_THREADSAFE cog_arena *(*arena_create)(size_t block_size);
    void (*arena_destroy)(cog_arena *arena);
    void *(*arena_alloc)(cog_arena *arena, size_t size, size_t align);   // bumps a pointer; no individual free
    void *(*arena_alloc_zero)(cog_arena *arena, size_t size, size_t align);
    size_t (*arena_mark)(const cog_arena *arena);
    void (*arena_reset_to)(cog_arena *arena, size_t mark);
    void (*arena_reset)(cog_arena *arena);
    COG_THREADSAFE cog_arena *(*get_thread_arena)(void);   // the calling thread's arena for temporary data

    // Jobs.
    COG_THREADSAFE cog_job (*job_run)(cog_job_fn fn, void *payload, uint32_t count, cog_job_priority priority);
    COG_THREADSAFE void (*job_wait)(cog_job job);   // the waiting thread runs the job's items and other high-priority ones meanwhile
    COG_THREADSAFE bool (*job_is_done)(cog_job job);
    COG_THREADSAFE uint32_t (*job_get_progress)(cog_job job);   // items finished so far
    COG_THREADSAFE void (*job_cancel)(cog_job job);   // items already started finish, those returning false too; no new ones start
    COG_THREADSAFE void (*job_release)(cog_job job);   // asks no more of the job: its handle goes stale, and a running one runs to the end
    COG_THREADSAFE void (*set_background_budget)(float seconds);   // main-thread time per frame for background work; 0.004 by default
    COG_THREADSAFE uint32_t (*job_get_worker_count)(void);   // 0 in single-thread mode
    COG_THREADSAFE uint32_t (*job_get_thread_index)(void);   // 0 = main thread, 1..n = workers

    // Atomics. Add returns the old value.
    // Values must be 8-byte aligned, which 32-bit targets do not guarantee by default.
    COG_THREADSAFE uint64_t (*atomic_load)(volatile uint64_t *p);
    COG_THREADSAFE void (*atomic_store)(volatile uint64_t *p, uint64_t v);
    COG_THREADSAFE uint64_t (*atomic_add)(volatile uint64_t *p, uint64_t v);
    COG_THREADSAFE bool (*atomic_cas)(volatile uint64_t *p, uint64_t expected, uint64_t desired);

    // Mutex.
    COG_THREADSAFE void (*mutex_lock)(cog_mutex *mutex);
    COG_THREADSAFE bool (*mutex_try_lock)(cog_mutex *mutex);   // false at once while the mutex is taken, which is not an error
    COG_THREADSAFE void (*mutex_unlock)(cog_mutex *mutex);

    // Time, random.
    COG_THREADSAFE double (*get_time)(void);   // seconds, monotonic, since engine start
    COG_THREADSAFE cog_rng (*rng_seed)(uint64_t seed);   // PCG's reference pcg32_srandom_r(seed, 54): every seed selects stream 54
    uint32_t (*rng_u32)(cog_rng *rng);
    float (*rng_float)(cog_rng *rng);   // 0 up to, not including, 1
    int32_t (*rng_range)(cog_rng *rng, int32_t min, int32_t max);   // min to max, both included, without bias; in either order

    // Logging: log formats nothing itself but calls the registered core's vlog, so a wrapper of vlog alone sees every line.
    COG_THREADSAFE void (*log)(cog_log_level level, const char *fmt, ...);
    COG_THREADSAFE void (*vlog)(cog_log_level level, const char *fmt, va_list args);
    COG_THREADSAFE void (*set_log_level)(cog_log_level min_level);   // drops messages below min_level; COG_LOG_INFO until set
    COG_THREADSAFE void (*on_log)(cog_log_fn fn, void *payload);   // replaces the default output

    // Errors and version.
    // The calling thread's last error; "" if none. Set only by a call that fails at the call,
    // and valid until this thread's next failing call.
    COG_THREADSAFE const char *(*get_last_error)(void);
    COG_THREADSAFE int (*get_version)(void);   // the linked library's, as COG_VERSION_NUM gives it
    // A call that fails at the call: logs "<call>: <fmt's text>", and makes it the calling thread's last error.
    COG_THREADSAFE void (*fail_at_call)(const char *call, const char *fmt, ...);
    COG_THREADSAFE void (*fail_later)(const char *fmt, ...);   // a failure found later, starting with the id or path: logged, no last error
    COG_THREADSAFE void (*fail_engine)(const char *fmt, ...);   // the engine cannot start or go on: logs, then exits with 1; never returns

    // Handle tables. A stale handle fails call, "<call>: <name> 0x<id> is stale", unless the table is silent or call
    // is NULL; handle 0 is ignored silently. cog_handle_get, outside the struct, reads one.
    COG_THREADSAFE uint64_t (*handle_make)(cog_handles *handles, void *object);   // a new live handle holding object, which may be NULL
    COG_THREADSAFE bool (*handle_put)(cog_handles *handles, uint64_t id, void *object, const char *call);   // false for 0 and a stale handle
    COG_THREADSAFE void *(*handle_retire)(cog_handles *handles, uint64_t id, const char *call);   // stale from now on; gives the object it held
    COG_THREADSAFE void (*handle_fail_stale)(const cog_handles *handles, uint64_t id, const char *call);

    // Resources.
    COG_THREADSAFE cog_resource (*resource_id)(const char *id);   // the id's handle, reserved on first use; loads nothing
    COG_THREADSAFE cog_resource (*new_resource_id)(void);   // a handle for an unmanaged resource
    COG_THREADSAFE void (*resource_fail)(cog_resource res, const char *fmt, ...);   // fails the id; the reason is logged with it
    COG_THREADSAFE void (*on_resource_progress)(cog_resource_progress_fn fn, void *payload);
    // Preloading: gets load on first use by themselves, holding the id as one load would.
    COG_THREADSAFE void (*resources_load)(const char *const *ids, uint32_t count);   // reference count +1 each
    COG_THREADSAFE void (*resources_unload)(const char *const *ids, uint32_t count);   // -1; destroyed at 0, handles kept; an id not loaded is an error
    // READY once its work is done and all it created is; FAILED if any fails. A sub-id gives its id's state. A "cog:"
    // id reads READY always, though what it holds may be pending, as before there is a device or while a device loss
    // reloads it: its own state is read through its handle, as by gfx_api->font_get_state.
    COG_THREADSAFE cog_resource_state (*get_resource_state)(const char *id);
    // CPU data: bytes kept in memory as a resource. The built-in "*" loader makes one for ids no other loader matches.
    COG_THREADSAFE void (*data_create)(cog_resource res, cog_bytes data);   // copied
    COG_THREADSAFE cog_bytes (*data_get)(const char *id);   // loads on first use; empty until ready
    // Resource types: a plugin's gets and creates, as cog's modules make theirs. call names the caller in failures.
    // A get: the id's handle at once, loading it on first use; 0 for a NULL id and one holding another type.
    // ready, when given, gets the object once its id is READY, NULL otherwise.
    COG_THREADSAFE cog_resource (*resource_get)(const char *id, const cog_resource_type *type, const char *call, void **ready);
    // A create's end: puts object, PENDING or READY, into res, giving res's handle, or 0 where the create is refused;
    // refused or dropped, object is destroyed before this returns.
    COG_THREADSAFE uint64_t (*resource_put)(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state, const char *call);
    // resource_put for a part of another resource, which its owner destroys with itself: res from new_resource_id.
    COG_THREADSAFE uint64_t (*resource_put_part)(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state, const char *call);
    COG_THREADSAFE bool (*resource_managed)(uint64_t handle);   // an id's or a sub-id's handle
    COG_THREADSAFE const char *(*resource_id_of)(uint64_t handle);   // the id or sub-id of a managed handle, for the process's life; NULL otherwise
    COG_THREADSAFE void (*resource_ready)(uint64_t handle, const void *object);   // a pending resource turned ready
    // A pending resource failed: a managed one fails its id, destroying all it holds before this returns.
    COG_THREADSAFE void (*resource_failed)(uint64_t handle, const void *object, const char *fmt, ...);
    // The object of type handle holds, and its state when given; reloading, when given, says its id's reload has not
    // created into it yet, so updates are held until it has.
    COG_THREADSAFE void *(*resource_object)(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state, bool *reloading);
    // resource_object for a call refusing a FAILED handle: why gets the reason to fail the call with, "" when none.
    COG_THREADSAFE void *(*resource_object_why)(uint64_t handle, const cog_resource_type *type, const char *call, cog_resource_state *state, char why[COG_RESOURCE_WHY_SIZE]);
    COG_THREADSAFE void (*resource_destroy)(uint64_t handle, const cog_resource_type *type, const char *call);   // an unmanaged resource's, or its handle's where nothing was made into it; type NULL = of any type; an id's is refused
    // Embeds id, a "cog:" one, for good, fn its loader, which no pattern replaces: what fn creates is in place on return.
    COG_THREADSAFE void (*resource_embed)(const char *id, cog_resource_loader_fn fn, void *payload);
    // Device loss: a resource whose contents are gone reads PENDING, and the next create into its handle replaces it.
    COG_THREADSAFE void (*resource_lost)(uint64_t handle, const void *object);
    // Inside handle's id's reload, not yet created into: the object it holds, and whether it is lost; NULL otherwise.
    COG_THREADSAFE void *(*resource_awaited)(uint64_t handle, const cog_resource_type *type, bool *lost);
    COG_THREADSAFE bool (*resource_keep)(uint64_t handle, const void *object);   // inside that reload, keeps object as its create; false otherwise
    COG_THREADSAFE void (*resource_pending)(uint64_t handle, const void *object);   // an unmanaged resource its module makes again in place
    COG_THREADSAFE void (*resource_reload)(const char *id);   // requests a loaded id again, its loader given reload true
    COG_THREADSAFE void (*resource_reload_lost)(void);   // requests again every loaded id holding a lost resource
    // Registers the loader for ids matching pattern: a path where * matches any characters, including '/'
    // (e.g. "*.png", "levels/*.json", "ui/logo.png"). The most specific match wins: the most literal characters.
    // Replaces a previous loader for the same pattern, built-in ones included; NULL fn removes it.
    // An id no pattern matches fails, and is logged.
    // Built-in, each reading its file: "*.png", "*.jpg", "*.jpeg" and "*.webp" make textures (sRGB, full mip chain), "*.ktx2" too
    // (sRGB, the file's mips), "*.opus", "*.ogg", "*.mp3" and "*.wav" sounds, "*.wgsl" shaders, "*.ttf" and "*.otf" SDF fonts, "*.bin"
    // buffers of every usage, "*.strings.json" string tables, "*.prefab.json" prefabs, and "*" CPU data; gfx's plugin registers gfx's, so a composition without gfx has none of them.
    // Those of images, sounds and fonts read the file's traits too, which say otherwise.
    // flags: COG_LOADER_READ_*, the files the engine reads first, both asked for at once; 0 for generated resources. A
    // file not found, one that fails to be read, its traits among them, or an id that is no valid path, fails the id
    // without calling the loader. Traits not found are none, and nothing is logged.
    // Called from any thread, before cog_run or after; the pattern is copied.
    COG_THREADSAFE void (*loader_register)(const char *pattern, uint32_t flags, cog_resource_loader_fn fn, void *payload);
    // Gets: the id's handle at once, loading the id on first use and holding it as one resources_load would;
    // 0 only if the id already holds a resource of another type.
    // Also: gfx_api->buffer_get, gfx_api->texture_get, gfx_api->sampler_get, gfx_api->shader_get, gfx_api->pipeline_get,
    // gfx_api->atlas_get, gfx_api->sprite_get, gfx_api->font_get (gfx); audio_api->sound_get (audio); scene_api->mesh_get,
    // scene_api->material_get, scene_api->animation_get, scene_api->mesh_lods_get,
    // scene_api->material_lods_get (scene); ecs_api->prefab_get (ecs).

    // Metrics (cog_core_metrics_register). While profiling is off each does nothing, whatever it is given: no error, no
    // log, no clock read, and 0, or "" for the text.

    // The metric of that name, made the first time; asked for once and kept. "cog." is reserved for cog's names; the
    // part before the last '.' is the group it is shown in. stands: its value is kept as a frame ends, such as units
    // alive, where another's starts each frame at 0. The name is copied and never removed. The same name with another
    // unit or stands, a NULL or empty name and a unit that is none give 0 and set the last error.
    // Ask through the core got after cog_core_metrics_register: one got before gives 0 always.
    COG_THREADSAFE cog_metric (*metric_get)(const char *name, cog_metric_unit unit, bool stands);
    // Adds value, which may be negative, to the frame's, or to what stands. Metric 0 does nothing; a value that is not
    // finite does nothing and sets the last error. An atomic add: a loop over many rows adds its total once, at its end.
    COG_THREADSAFE void (*metric_add)(cog_metric metric, double value);
    // In the last finished frame: 0 for metric 0, for one named since, and before the first frame ends.
    COG_THREADSAFE double (*metric_read)(cog_metric metric);
    // Every metric in the last finished frame, all of one frame, in the order named: fills up to capacity, and returns
    // how many there are; 0 before the first frame ends, and while profiling is off. A metric keeps its place, new ones
    // at the end. out_values may be NULL where capacity is 0, and otherwise gives 0 and sets the last error.
    // out_frame, when given, gets the frame's number, 1 for the first, 0 for none yet.
    COG_THREADSAFE uint32_t (*metrics_read)(cog_metric_value *out_values, uint32_t capacity, uint64_t *out_frame);
    // Ends the frame: what was added is what a read gives from now on. cog_run calls this, and cog_test_run each step, on
    // the main thread, once the render is over or skipped and before the plugins' between_updates; a game does not.
    // A platform of a game's own calls it, having added the frame's time to "cog.frame", in seconds, not standing.
    void (*metrics_end_frame)(void);

    // 2.2.0. The mean and the highest value of each metric over the last whole second of frames, as a few short lines,
    // times in milliseconds, bytes in KB or MB; changes once a second. "" until the first second is over, and while
    // profiling is off. What does not fit in size bytes, the ending zero among them, is left out, a metric at a time. A
    // NULL text or a size of 0 does nothing.
    COG_THREADSAFE void (*metrics_format)(char *text, size_t size);

    // 2.3.0. Inside a loader: waits for what is inside other resources, which a get's handle does not tell. fn runs once,
    // as a background job item, as the loader does, when each of ids has its own resource made, READY or still PENDING,
    // or has failed; it creates, reads, waits again or fails res, which stays PENDING until it returns.
    // The ids become res's dependencies, held as those a loader gets are. One that would close a cycle, res's own id or a
    // sub-id of it included, fails res, logged, and fn is still called. An id whose work ends with nothing in its own
    // handle, as a container's may, counts as failed. In a reload no id is loaded or held anew, so one that res's load
    // did not keep counts as failed.
    // Unloading res drops the wait: fn is never called, so payload holds nothing that only fn would free.
    // A resource may be made a moment before its id is READY: fn reads it by its handle, as resource_object does, since
    // a call that gives contents only once the id is READY, such as data_get, may still give none. fn may then wait
    // again: a wait begun in fn first looks in the next round of background items, so one repeated until then, as for a
    // shader's reflection, blocks nothing.
    // Outside res's id's loader, its callbacks and its pieces, or with a NULL fn or id, it does nothing and sets the last
    // error.
    COG_THREADSAFE void (*resources_wait)(cog_resource res, const char *const *ids, uint32_t count, cog_resources_wait_fn fn, void *payload);

    // 2.3.0. The one copy core keeps of text until the game exits: the same pointer for equal strings, from any thread.
    // Never written nor freed. NULL gives NULL. Each distinct string stays, so it is for names, not for text that keeps
    // changing.
    COG_THREADSAFE const char *(*string_keep)(const char *text);

    // 2.3.0. Whether the calling thread runs an item of a background job, a loader's work among it, or of a job started
    // inside such an item, whatever its priority. An item of a job started elsewhere, as by the update, run by a thread
    // that waits inside a background item, is not.
    COG_THREADSAFE bool (*job_is_in_background)(void);

    // 2.3.0. For a plugin that does on the main thread what background work left it, as gfx does its uploads: takes
    // seconds, 0 or more, that it spent there, or has a browser spend, from this frame's background budget, which the
    // background items on the main thread take theirs from too, and tells whether any is left. 0 only asks; with a
    // budget of 0 none ever is. The main thread's alone.
    bool (*spend_background_time)(double seconds);

    // 2.3.0. Inside a loader: splits its work. fn is called once for each index below count, in any order and at once from
    // several threads, as background job items, so in single-thread mode within the background budget of each frame. It
    // creates, reads, waits, runs more or fails res, as the loader may, and res stays PENDING until all have returned.
    // Once res fails or is unloaded, the calls not begun are dropped, so payload holds nothing that only fn would free. The
    // bytes of the file the loader or a read's callback was given stay valid until then.
    // Outside res's id's loader, its callbacks and its pieces, or with a NULL fn, it does nothing and sets the last error;
    // with a count of 0 it does nothing, silently.
    COG_THREADSAFE void (*resource_run)(cog_resource res, cog_resource_run_fn fn, void *payload, uint32_t count);

    // 2.3.0. Inside a loader, as resource_run: zeroed memory for what its pieces share, aligned for any type and freed by
    // core once all of res's work has ended, done, failed or unloaded, when none of it runs any more. NULL, setting the
    // last error, anywhere else.
    COG_THREADSAFE void *(*resource_alloc)(cog_resource res, size_t size);
} cog_core_api;

#define COG_CORE_API         "cog.core"
#define COG_CORE_API_VERSION COG_VERSION_NUM(2, 3, 0)

static inline const cog_core_api *cog_core_api_get(void);   // the registered core at this header's version, or NULL

// The object id holds: NULL for 0, a live handle holding nothing and a stale one, failing call for a stale one.
// *failed, when given, says whether id is 0 or stale. Takes the table's lock inline, reaching core only when another
// thread holds it or id is stale. Zig cannot call it, since it uses the compiler's atomics.
static inline void *cog_handle_get(cog_handles *handles, uint64_t id, const char *call, bool *failed);

// Registers core's plugin, which cog_plugin_register_builtins does first: cog's core, under COG_CORE_API, in the place
// of whatever is there, and core's loader for "*". Requires fs, platform's, for its file reads.
COG_API void cog_core_builtin_register(void);

// Turns profiling on, for good: from here on cog counts its metrics, and core_api's metric calls work. Off until called,
// when nothing is counted. Called in main() right after the builtins, before MCP's registering and Steam's and before
// the game gets core_api, since it registers a core over the one there is, and whoever got core before it keeps one that
// counts nothing. Once the loop has started, or with no core at this header's version registered, it does nothing and
// sets the last error; a second call does nothing. Where the game has already replaced core's allocation,
// cog.core.allocated_bytes and cog.core.allocations are not counted.
COG_API void cog_core_metrics_register(void);

// Registers core's tool for an agent, core_metrics: what the next frames cost. It does not turn profiling on. Called
// before cog_run, after cog_mcp_builtin_register. cog_plugin_register_builtin_mcp_tools calls it too.
COG_API void cog_core_mcp_register(void);

static inline const cog_core_api *cog_core_api_get(void) {
    return (const cog_core_api *)cog_api_get(COG_CORE_API, COG_CORE_API_VERSION);
}

static inline void *cog_handle_get(cog_handles *handles, uint64_t id, const char *call, bool *failed) {
    if (id == 0) {
        if (failed) *failed = true;
        return NULL;
    }
#if defined(_MSC_VER) && !defined(__clang__)
    if (_InterlockedCompareExchange((volatile long *)&handles->mutex.state, 1, 0) != 0)
#else
    uint32_t unlocked = 0;
    if (!__atomic_compare_exchange_n(&handles->mutex.state, &unlocked, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
#endif
        cog_core_api_get()->mutex_lock(&handles->mutex);
    uint32_t index = (uint32_t)id;
    bool live = ((uint32_t)(id >> 32) & 0xff) == handles->tag && index < handles->count &&
                handles->slots[index].counter == (uint32_t)(id >> 40);
    void *object = live ? handles->slots[index].object : NULL;
#if defined(_MSC_VER) && !defined(__clang__)
    if (_InterlockedCompareExchange((volatile long *)&handles->mutex.state, 0, 1) != 1)
#else
    uint32_t locked = 1;
    if (!__atomic_compare_exchange_n(&handles->mutex.state, &locked, 0u, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
#endif
        cog_core_api_get()->mutex_unlock(&handles->mutex);
    if (failed) *failed = !live;
    if (!live) cog_core_api_get()->handle_fail_stale(handles, id, call);
    return object;
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_CORE_H
