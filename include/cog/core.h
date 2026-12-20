// cog/core.h: core's api: basic types, handles, memory, jobs, sync, time, logging, errors, the version
// and resources. Transcribed from docs/api.md, core; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_CORE_H
#define COG_PUBLIC_CORE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "plugin.h"

#ifdef __cplusplus
extern "C" {
#endif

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

// Thread arena reset: before each unit of work (the update callback, or one call of a job item)
// the engine takes a mark, and afterwards resets the arena to it. Memory from the thread arena therefore
// lives only until the current unit of work returns. Work that runs nested on the same thread, such as job
// items run inside job_wait, resets only to its own mark, so the outer work's memory survives.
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
typedef struct cog_mutex { uint32_t state; } cog_mutex;

// PCG32. Each caller owns its own generator, used by one thread at a time.
typedef struct cog_rng { uint64_t state, inc; } cog_rng;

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
#define COG_VERSION_MINOR 1
#define COG_VERSION_PATCH 0
#define COG_VERSION COG_VERSION_NUM(COG_VERSION_MAJOR, COG_VERSION_MINOR, COG_VERSION_PATCH)   // this header's

typedef enum cog_resource_state {
    COG_RESOURCE_PENDING,   // still loading
    COG_RESOURCE_READY,     // loaded
    COG_RESOURCE_FAILED,    // could not be loaded, or not loaded
} cog_resource_state;

// Event: overall progress of everything in flight, dependencies included, 0..1: the ids done loading, ready or failed,
// over those that started loading since loading began, so it steps back as more start; once more with loading false
// when done.
typedef void (*cog_resource_progress_fn)(void *payload, bool loading, float progress);

#define COG_SOUND_STREAM_SIZE (1024 * 1024)   // built-in sound loaders: files larger than this are streamed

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

    // Resources.
    COG_THREADSAFE cog_resource (*resource_id)(const char *id);   // the id's handle, reserved on first use; loads nothing
    COG_THREADSAFE cog_resource (*new_resource_id)(void);   // a handle for an unmanaged resource
    COG_THREADSAFE void (*resource_fail)(cog_resource res, const char *fmt, ...);   // fails the id; the reason is logged with it
    COG_THREADSAFE void (*on_resource_progress)(cog_resource_progress_fn fn, void *payload);
    // Preloading: gets load on first use by themselves, holding the id as one load would.
    COG_THREADSAFE void (*resources_load)(const char *const *ids, uint32_t count);   // reference count +1 each
    COG_THREADSAFE void (*resources_unload)(const char *const *ids, uint32_t count);   // -1; destroyed at 0, handles kept; an id not loaded is an error
    COG_THREADSAFE cog_resource_state (*get_resource_state)(const char *id);   // READY once its work is done and all it created is; FAILED if any fails. A sub-id gives its id's state
    // CPU data: bytes kept in memory as a resource. The built-in "*" loader makes one for ids no other loader matches.
    COG_THREADSAFE void (*data_create)(cog_resource res, cog_bytes data);   // copied
    COG_THREADSAFE cog_bytes (*data_get)(const char *id);   // loads on first use; empty until ready
    // Gets: the id's handle at once, loading the id on first use and holding it as one resources_load would;
    // 0 only if the id already holds a resource of another type.
    // Also: cog_gfx_buffer_get, cog_gfx_texture_get, cog_gfx_sampler_get, cog_gfx_shader_get, cog_gfx_pipeline_get,
    // cog_gfx_atlas_get, cog_gfx_sprite_get, cog_gfx_font_get (gfx); cog_sound_get (audio); cog_mesh_get,
    // cog_material_get, cog_animation_get (scene).
} cog_core_api;

#define COG_CORE_API         "cog.core"
#define COG_CORE_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_core_api *cog_core_api_get(void);   // the registered core at this header's version, or NULL

// core's plugin constructor, which cog_plugin_register_builtins registers under COG_CORE_API, first: it replaces
// current with cog's core. Requires nothing.
COG_API void *cog_core_plugin(const void *current, uint32_t *out_version);

static inline const cog_core_api *cog_core_api_get(void) {
    return (const cog_core_api *)cog_plugin_get(COG_CORE_API, COG_CORE_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_CORE_H
