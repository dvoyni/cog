// cog/core.h: core's part of the Cog API: basic types, handles, memory, jobs, sync, time, logging, errors, the version
// and resources. Transcribed from docs/api.md, core; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_CORE_H
#define COG_PUBLIC_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Exports a function from cog's dynamic library, which builds with COG_EXPORTS; nothing in a game.
#if defined(COG_EXPORTS) && defined(_WIN32)
#define COG_API __declspec(dllexport)
#elif defined(COG_EXPORTS)
#define COG_API __attribute__((visibility("default")))
#else
#define COG_API
#endif

#define COG_THREADSAFE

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

// General allocation. Never returns NULL: running out of memory, or a replacement allocator
// returning NULL, logs at COG_LOG_FATAL, which ends the process.
COG_API COG_THREADSAFE void *cog_alloc(size_t size);
COG_API COG_THREADSAFE void *cog_alloc_zero(size_t size);
COG_API COG_THREADSAFE void *cog_realloc(void *ptr, size_t size);
COG_API COG_THREADSAFE void  cog_free(void *ptr);

// A replacement allocator. cog and the C libraries compiled into it allocate through it; wgpu-native and
// the system's libraries keep their own. Its memory must be aligned for any C type, as malloc's is.
typedef struct cog_allocator {
    COG_THREADSAFE void *(*alloc)(void *payload, size_t size);
    COG_THREADSAFE void *(*realloc)(void *payload, void *ptr, size_t size);   // ptr NULL = alloc
    COG_THREADSAFE void  (*free)(void *payload, void *ptr);                   // ptr NULL = nothing
                   void   *payload;
} cog_allocator;

// Called first, from main(), before any other cog call. Once cog has allocated anything it does nothing and
// reports an error, since every block is freed by the allocator that gave it. The struct is copied; NULL
// restores the default.
COG_API void cog_set_allocator(const cog_allocator *allocator);

// Arenas: fast bump allocation, freed all at once. They grow by chaining blocks.
// An arena is used by one thread at a time.
typedef struct cog_arena cog_arena;

COG_API COG_THREADSAFE cog_arena *cog_arena_create(size_t block_size);
COG_API                void       cog_arena_destroy(cog_arena *arena);
COG_API                void      *cog_arena_alloc(cog_arena *arena, size_t size, size_t align);        // bumps a pointer; no individual free
COG_API                void      *cog_arena_alloc_zero(cog_arena *arena, size_t size, size_t align);
COG_API                size_t     cog_arena_mark(const cog_arena *arena);
COG_API                void       cog_arena_reset_to(cog_arena *arena, size_t mark);
COG_API                void       cog_arena_reset(cog_arena *arena);
COG_API COG_THREADSAFE cog_arena *cog_get_thread_arena(void);   // the calling thread's arena for temporary data

// Thread arena reset: before each unit of work (the update callback, or one call of a job item)
// the engine takes a mark, and afterwards resets the arena to it. Memory from the thread arena therefore
// lives only until the current unit of work returns. Work that runs nested on the same thread, such as job
// items run inside cog_job_wait, resets only to its own mark, so the outer work's memory survives.
// A job item that returns false loses its thread-arena memory; state that must last until the next call
// belongs elsewhere.

#ifndef __cplusplus
#define COG_ARENA_ALLOC(arena, type)          ((type *)cog_arena_alloc((arena), sizeof(type), _Alignof(type)))
#define COG_ARENA_ALLOC_ARRAY(arena, type, n) ((type *)cog_arena_alloc((arena), sizeof(type) * (n), _Alignof(type)))
#else
#define COG_ARENA_ALLOC(arena, type)          (static_cast<type *>(cog_arena_alloc((arena), sizeof(type), alignof(type))))
#define COG_ARENA_ALLOC_ARRAY(arena, type, n) (static_cast<type *>(cog_arena_alloc((arena), sizeof(type) * (n), alignof(type))))
#endif
// The arena macros work in C and in C++, MSVC included: under __cplusplus, cog/core.h gives them forms with alignof.

typedef struct cog_job { uint64_t id; } cog_job;

typedef enum cog_job_priority { COG_JOB_HIGH, COG_JOB_BACKGROUND } cog_job_priority;

// Items with different indices run at once; the same index never runs twice at once.
typedef COG_THREADSAFE bool (*cog_job_fn)(void *payload, uint32_t index);   // true = item finished

COG_API COG_THREADSAFE cog_job  cog_job_run(cog_job_fn fn, void *payload, uint32_t count, cog_job_priority priority);
COG_API COG_THREADSAFE void     cog_job_wait(cog_job job);                // the waiting thread runs the job's items and other high-priority ones meanwhile
COG_API COG_THREADSAFE bool     cog_job_is_done(cog_job job);
COG_API COG_THREADSAFE uint32_t cog_job_get_progress(cog_job job);        // items finished so far
COG_API COG_THREADSAFE void     cog_job_cancel(cog_job job);              // items already started finish, those returning false too; no new ones start
COG_API COG_THREADSAFE void     cog_job_release(cog_job job);             // asks no more of the job: its handle goes stale, and a running one runs to the end
COG_API COG_THREADSAFE void     cog_set_background_budget(float seconds); // main-thread time per frame for background work; 0.004 by default
COG_API COG_THREADSAFE uint32_t cog_job_get_worker_count(void);           // 0 in single-thread mode
COG_API COG_THREADSAFE uint32_t cog_job_get_thread_index(void);           // 0 = main thread, 1..n = workers

// Atomics. Add returns the old value.
// Values must be 8-byte aligned, which 32-bit targets do not guarantee by default.
COG_API COG_THREADSAFE uint64_t cog_atomic_load(volatile uint64_t *p);
COG_API COG_THREADSAFE void     cog_atomic_store(volatile uint64_t *p, uint64_t v);
COG_API COG_THREADSAFE uint64_t cog_atomic_add(volatile uint64_t *p, uint64_t v);
COG_API COG_THREADSAFE bool     cog_atomic_cas(volatile uint64_t *p, uint64_t expected, uint64_t desired);

// Mutex. Zero-initialised means unlocked; there is no init or destroy.
// Does nothing in single-thread mode, where try-lock returns true.
typedef struct cog_mutex { uint32_t state; } cog_mutex;

COG_API COG_THREADSAFE void cog_mutex_lock(cog_mutex *mutex);
COG_API COG_THREADSAFE bool cog_mutex_try_lock(cog_mutex *mutex);   // false at once while the mutex is taken, which is not an error
COG_API COG_THREADSAFE void cog_mutex_unlock(cog_mutex *mutex);

COG_API COG_THREADSAFE double cog_get_time(void);   // seconds, monotonic, since engine start

// PCG32. Each caller owns its own generator, used by one thread at a time.
typedef struct cog_rng { uint64_t state, inc; } cog_rng;

COG_API COG_THREADSAFE cog_rng  cog_rng_seed(uint64_t seed);   // PCG's reference pcg32_srandom_r(seed, 54): every seed selects stream 54
COG_API                uint32_t cog_rng_u32(cog_rng *rng);
COG_API                float    cog_rng_float(cog_rng *rng);                          // 0 up to, not including, 1
COG_API                int32_t  cog_rng_range(cog_rng *rng, int32_t min, int32_t max);  // min to max, both included, without bias; in either order

typedef enum cog_log_level {
    COG_LOG_TRACE, COG_LOG_DEBUG, COG_LOG_INFO, COG_LOG_WARN, COG_LOG_ERROR, COG_LOG_FATAL
} cog_log_level;

typedef COG_THREADSAFE void (*cog_log_fn)(void *payload, cog_log_level level, const char *message);

COG_API COG_THREADSAFE void cog_log(cog_log_level level, const char *fmt, ...);
COG_API COG_THREADSAFE void cog_set_log_level(cog_log_level min_level);   // drops messages below min_level; COG_LOG_INFO until set
COG_API COG_THREADSAFE void cog_on_log(cog_log_fn fn, void *payload);   // replaces the default output

#ifndef NDEBUG
#define COG_ASSERT(cond)   ((cond) ? (void)0 : cog_log(COG_LOG_FATAL, "assertion failed: %s at %s:%d", #cond, __FILE__, __LINE__))   // unless NDEBUG: logs the failed condition, file and line at COG_LOG_FATAL; with NDEBUG: nothing
#else
#define COG_ASSERT(cond)   ((void)0)
#endif

// The calling thread's last error; "" if none. Set only by a call that fails at the call,
// and valid until this thread's next failing call.
COG_API COG_THREADSAFE const char *cog_get_last_error(void);

#define COG_VERSION_MAJOR 0
#define COG_VERSION_MINOR 1
#define COG_VERSION_PATCH 0
#define COG_VERSION_NUM(major, minor, patch) ((major) * 1000000 + (minor) * 1000 + (patch))
#define COG_VERSION COG_VERSION_NUM(COG_VERSION_MAJOR, COG_VERSION_MINOR, COG_VERSION_PATCH)   // this header's

COG_API COG_THREADSAFE int cog_get_version(void);   // the linked library's, as COG_VERSION_NUM gives it

typedef struct cog_resource { uint64_t id; } cog_resource;   // a handle a resource of any type is created into

typedef enum cog_resource_state {
    COG_RESOURCE_PENDING,   // still loading
    COG_RESOURCE_READY,     // loaded
    COG_RESOURCE_FAILED,    // could not be loaded, or not loaded
} cog_resource_state;

COG_API COG_THREADSAFE cog_resource cog_resource_id(const char *id);   // the id's handle, reserved on first use; loads nothing
COG_API COG_THREADSAFE cog_resource cog_new_resource_id(void);         // a handle for an unmanaged resource

// A loader creates the id's resource into res, and a container's resources into its sub-ids' handles,
// cog_resource_id("<id>#<label>"). It runs as a background job item and returns nothing: the id is done once the
// loader and every read it started (cog_resource_read) have returned, and ready once everything it created is.
// file: the bytes of the file at path id, valid during the call, when the loader was registered with read_file; otherwise empty.
// reload: the id is being recreated (device loss) into the same handles, so do not write game state; its gets,
// loads and unloads then change no reference counts.
// Ids it gets or loads are its dependencies, held until it is unloaded or unloads them; it never waits for them.
// Its own sub-ids are not: they load, unload and fail with its id, so getting one only gives its handle. A dependency
// that would close a cycle, its own id included, fails its id, and the cycle is logged.
typedef COG_THREADSAFE void (*cog_resource_loader_fn)(void *payload, cog_resource res, const char *id, cog_bytes file,
                                                      bool reload);

COG_API COG_THREADSAFE void cog_resource_fail(cog_resource res, const char *fmt, ...);   // fails the id; the reason is logged with it

// Event: overall progress of everything in flight, dependencies included, 0..1: the ids done loading, ready or failed,
// over those that started loading since loading began, so it steps back as more start; once more with loading false
// when done.
typedef void (*cog_resource_progress_fn)(void *payload, bool loading, float progress);

// Registers the loader for ids matching pattern: a path where * matches any characters, including '/'
// (e.g. "*.png", "levels/*.json", "ui/logo.png"). The most specific match wins: the most literal characters.
// Replaces a previous loader for the same pattern, built-in ones included; NULL fn removes it.
// An id no pattern matches fails, and is logged.
// Built-in, each reading its file: "*.png" and "*.jpg" make textures (sRGB, full mip chain), "*.ogg", "*.mp3" and
// "*.wav" sounds, "*.wgsl" shaders, "*.ttf" and "*.otf" SDF fonts, "*.bin" buffers of every usage, and "*" CPU data.
// read_file: the engine reads the file at path id first; false for generated resources. A file not found or failed,
// or an id that is no valid path, fails the id without calling the loader.
COG_API COG_THREADSAFE void cog_on_resource_request(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload);
COG_API COG_THREADSAFE void cog_on_resource_progress(cog_resource_progress_fn fn, void *payload);

// Preloading: gets load on first use by themselves, holding the id as one load would.
COG_API COG_THREADSAFE void               cog_resources_load(const char *const *ids, uint32_t count);     // reference count +1 each
COG_API COG_THREADSAFE void               cog_resources_unload(const char *const *ids, uint32_t count);   // -1; destroyed at 0, handles kept; an id not loaded is an error
COG_API COG_THREADSAFE cog_resource_state cog_get_resource_state(const char *id);   // READY once its work is done and all it created is; FAILED if any fails. A sub-id gives its id's state

#define COG_SOUND_STREAM_SIZE (1024 * 1024)   // built-in sound loaders: files larger than this are streamed

// CPU data: bytes kept in memory as a resource. The built-in "*" loader makes one for ids no other loader matches.
COG_API COG_THREADSAFE void      cog_data_create(cog_resource res, cog_bytes data);   // copied
COG_API COG_THREADSAFE cog_bytes cog_data_get(const char *id);                         // loads on first use; empty until ready

// Gets: the id's handle at once, loading the id on first use and holding it as one cog_resources_load would;
// 0 only if the id already holds a resource of another type.
// Also: cog_gfx_buffer_get, cog_gfx_texture_get, cog_gfx_sampler_get, cog_gfx_shader_get, cog_gfx_pipeline_get,
// cog_gfx_atlas_get, cog_gfx_sprite_get, cog_gfx_font_get (gfx); cog_sound_get (audio); cog_mesh_get, cog_material_get,
// cog_animation_get (scene).

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_CORE_H
