# Cog API

The public contract: everything games use, in `cog.h`, which includes every header under `include/cog/`. `include/cog/` itself holds what every plugin is built on and what is no api: the headers of core, the registry, the decoders, the JSON reader and writer, math and the tests. `include/cog/plugins/` holds the header of every api but core's. Each is transcribed from its section below in its order: registry, core, math, platform, fs, locale, browser, text_input, gfx, audio, decoder, json, ecs, scene, mesh_anim, terrain, ui, tween, storefront, network, localization, mcp, and Tests, which drive the engine (see Tests, at the end). Each header includes only those whose types it names, so a game may include one alone, and math's compiles with no other. Behaviour is described in [architecture.md](architecture.md).

All names start with `cog_` (functions, types) or `COG_` (macros, constants).

Every function in the headers is declared with `COG_API`, which exports it from cog's dynamic library and expands to nothing in a game. The declarations below leave it out.

## registry

In `cog/plugin.h`, which includes no other of cog's headers. `cog/core.h` includes it, and so every header but math's, for `COG_API`, `COG_THREADSAFE` and `COG_VERSION_NUM`. It names no type of theirs.

The registry is where the apis live: an API constructor is given to it under an api's name, and the game and plugins get an api from it by name and version. There is one, cog's own, for the whole process, empty when it starts. A plugin is an ordinary function the game calls, `cog_<module>_<implementation>_register()` for each of cog's, which registers each api it implements with `cog_api_register` and, where it needs one, its lifetime with `cog_plugin_register_lifetime`. See architecture.md, Plugins.

The game composes first, at the top of `main()`, before any other call of cog's: `cog_plugin_register_builtins()`, or the builtins it wants one by one, each by its register function, then its own plugins, in the order they wrap each other in, and beside them the decoders of its images and sounds, `cog_decoder_register_builtins()` for all of cog's (see decoder). `cog_api_register` and `cog_plugin_register_lifetime` are called only on the thread running `main()`, before `cog_run` or `cog_test_run`; the apis then never change, so `cog_api_get` works from any thread at any time, and what it returns stays valid until the process ends, through later overrides too. An api has no start, no stop and no frame: what a plugin does as the loop starts, at each frame, between updates, as the app suspends and resumes and as the loop ends is its lifetime, which the main loop runs through `cog_plugin_run_phase`, under `cog_run` and `cog_test_run` alike. A game's own platform calls it the same way.

A plugin calls others at a moment of its own work through a hook: it gets the hook by name, `cog_hook_get`, and triggers it, `cog_hook_trigger`, and each plugin that subscribed to that name while the game composed, `cog_hook_subscribe`, is called. See architecture.md, Hooks.

The folders of the files the game and its plugins carry are registered through it as well, `cog_plugin_register_files("files")`, from which the game reads its `res` files while it is developed, with nothing copied. See architecture.md, Files a plugin carries.

An api's version is packed by `COG_VERSION_NUM`. Appending a function at the struct's end bumps the minor; removing, reordering or changing one bumps the major; a fix bumps the patch or nothing. Each is counted from the version in cog's last release, so an api's version moves at most once per release. A wrapper reports no higher than its own header's version, and no higher than `current`'s unless it fills the newer functions itself; given a `current` of another major, it keeps it with `*out_version` as given, or replaces it whole.

```c
#define COG_THREADSAFE   // see core, Thread safety

// An api's version, and cog's: 1.2.3 is 1002003.
#define COG_VERSION_NUM(major, minor, patch) ((major) * 1000000 + (minor) * 1000 + (patch))

// Given the payload it was registered with and the api registered under the name, or NULL, with its version in
// *out_version, 0 for none, returns what takes its place: current to keep it, a struct of its own calling into current
// to wrap it, one ignoring it to replace it, or NULL to drop it, setting *out_version to the version of what it
// returns.
typedef void *(*cog_api_constructor)(void *payload, const void *current, uint32_t *out_version);

// Runs constructor at once with payload and the api registered under name, and registers what it returns in its place.
// Overriding is never an error. Called only on main()'s thread, before cog_run or cog_test_run; the name is copied.
void cog_api_register(const char *name, cog_api_constructor constructor, void *payload);

// The api registered under name when its major is version's and its minor at least version's, the patch ignored;
// otherwise NULL, a miss, which logs nothing. Valid until the process ends, through later overrides too.
COG_THREADSAFE const void *cog_api_get(const char *name, uint32_t version);

// A plugin's own, never an api's: every lifetime registered runs, whoever implements its plugin's apis by then. Each is
// given the payload it was registered with, on the main thread; a NULL field is not called.
typedef struct cog_plugin_lifetime {
    void (*init)(void *payload);       // as the loop starts, before the first window
    void (*frame)(void *payload);      // once each frame, after the work queued to the main thread; not while suspended
    // Once each frame in which no update is running, after the render and before the next updates start, so it may read
    // and change what an update may; while minimised too, not while suspended. An update longer than a frame is waited
    // out: the frames it spans have none. updates: how many the game has run, each one counted.
    void (*between_updates)(void *payload, uint64_t updates);
    void (*suspend)(void *payload);    // after the suspend's last update and its writes
    void (*resume)(void *payload);     // as the app comes back, before that frame's work
    void (*shutdown)(void *payload);   // after the last update and its writes; never on iOS, whose loop never ends
} cog_plugin_lifetime;

// Registers a plugin's lifetime, which is copied. init, frame, between_updates and resume run in the order registered,
// suspend and shutdown in reverse. Called only on main()'s thread, before cog_run or cog_test_run.
void cog_plugin_register_lifetime(const cog_plugin_lifetime *lifetime, void *payload);

typedef enum cog_plugin_phase {
    COG_PLUGIN_INIT, COG_PLUGIN_FRAME, COG_PLUGIN_BETWEEN_UPDATES, COG_PLUGIN_SUSPEND, COG_PLUGIN_RESUME,
    COG_PLUGIN_SHUTDOWN
} cog_plugin_phase;

// Runs phase of every lifetime registered. A platform's loop calls this, on the main thread; a game does not.
// updates: how many the game has run, which COG_PLUGIN_BETWEEN_UPDATES alone reads.
void cog_plugin_run_phase(cog_plugin_phase phase, uint64_t updates);

// A moment in a plugin's work at which it calls whoever subscribed to it by its name (see Hooks in architecture.md).
// {0} is none, whose trigger does nothing.
typedef struct cog_hook { uint64_t id; } cog_hook;

// payload is the subscriber's own, as it gave it. data is the triggering plugin's, a struct its header describes beside
// the hook's name, valid during the call; a subscriber may write an answer into it where that header says so.
typedef void (*cog_hook_fn)(void *payload, void *data);

// Has fn called each time the hook named name is triggered, on the thread that triggers it, after those that subscribed
// before. The plugin that triggers it may be registered later, or never, which nothing tells. Names are as apis' are,
// "cog." being cog's. Nothing unsubscribes. Called only on main()'s thread, before cog_run or cog_test_run: later it
// does nothing and sets the last error, as with a NULL name or fn. The name is copied.
void cog_hook_subscribe(const char *name, cog_hook_fn fn, void *payload);

// The hook named name, which the plugin that triggers it gets once and keeps. {0} once the loop has started where
// nobody subscribed, since nobody can any more: its owner may then leave out making what it would have given. Before
// that, called only on main()'s thread, it is never {0}; from then on any thread may call it. A NULL name gives {0} and
// sets the last error.
cog_hook cog_hook_get(const char *name);

// Calls every subscriber of hook in the order they subscribed, on this thread, and returns once all have. It takes no
// lock, and costs next to nothing where there are none.
void cog_hook_trigger(cog_hook hook, void *data);

// Registers a folder of the files a plugin or the game carries, by a plain path relative to the current folder at the
// call, "files", the same in every language. It holds all/, <os>/ and <os>-<cpu>/, named as cog's zips are, such as
// linux-x86_64/, each with lib/ for libraries and res/ for other files. A target takes the three that match it as one.
// res/ is read through fs_api below everything mounted, a file the game ships winning; the same file in two folders, or
// in two of one's three, fails its read and its stat, logged naming both. Called before any plugin that opens a library
// as it registers. A NULL, empty or absolute path does nothing and sets the last error; a folder that is not there
// breaks nothing, so a bundled game, whose files cogtool has put with its own, runs without it. The web looks in none.
// Called only on main()'s thread, before cog_run or cog_test_run; the path is copied.
void cog_plugin_register_files(const char *folder);

// The full path of the index-th folder registered, without a trailing slash, or NULL past the last; on the web, which
// has no current folder, the path given. Valid until the process ends. For what implements cog.fs and cog.platform,
// which look the folders up at each read and load; a game does not need it.
COG_THREADSAFE const char *cog_plugin_get_files(uint32_t index);

// Registers every builtin in dependency order, and nothing more: the game's first call in main(), or it registers the
// builtins it wants one by one.
void cog_plugin_register_builtins(void);

// Registers what of cog's only a 3D game needs, after cog_plugin_register_builtins, or after the plugins of core, ecs
// and scene: skeletal animation, cog_mesh_anim_builtin_register, then the loader of materials' files,
// cog_material_loader_register, then that of glTF models, cog_gltf_loader_register, then shadows, cog_shadows_register.
// No more than those calls, and those later 3D work adds. A game with terrain calls cog_terrain_builtin_register too.
void cog_plugin_register_builtins_3d(void);

// Registers the tools for an agent of each of cog's modules the game registered, each as its cog_<module>_mcp_register
// does, leaving out those of a module it did not. Called before cog_run, after the composition and
// cog_mcp_builtin_register, without which the first tool ends the process with a fatal log.
void cog_plugin_register_builtin_mcp_tools(void);
```

`cog_plugin_register_builtins` registers every module's builtin, core's first, then platform's, gfx's, network's, audio's, ecs's, scene's, ui's, tween's, storefront's, `standalone`, and localization's, right after gfx's its default font, by `cog_gfx_default_font_register`, and right after ecs's the loader of prefabs' files, by `cog_prefab_loader_register`. `cog_plugin_register_builtins_3d`, which that one leaves out, registers what a 3D game alone needs, by `cog_mesh_anim_builtin_register` (see mesh_anim), then `cog_material_loader_register` (see scene), then `cog_gltf_loader_register` (see gltf) and then `cog_shadows_register` (see scene). gfx's, audio's and localization's register their loaders with core, as that one does, so each comes after it: before core, the process ends at once, the console saying that core is missing. A NULL name, constructor, lifetime or subscriber's function, a subscription once the loop has started, or a phase that is none of the enum's, does nothing and sets the last error (see core, Errors and version), as does a NULL, empty or absolute folder.

## core

The api's header, in `cog/core.h`, which includes only `cog/plugin.h`.

Basic types, handles, memory, jobs, sync primitives, time, random numbers, logging, errors, the version, resources and metrics. Time and log output have one backend per platform. core is an api, `cog_core_api`, got as `core_api` from the registry by `cog_core_api_get()`, its fields named in this section by that pointer, `core_api->alloc`. A call's log lines name it by its field, as `core_api->job_wait: ...`. Every module reaches core through the registry, so a wrapper of core sees every module's allocations, logs and jobs. See architecture.md, Plugins.

### Thread safety

Functions marked `COG_THREADSAFE` may be called from any thread, including several threads at once on the same object. The macro, in `cog/plugin.h`, expands to nothing; it only documents the guarantee.

Unmarked functions work from any thread, but the caller must make sure no two threads use the same object at once (an arena, a random generator). `cog_run` is the exception: it is called once, from `main()`.

The same macro marks callbacks the game implements. A marked callback may be called by the engine from any thread, several at once, so its implementation must be thread-safe. An unmarked callback is never called by two threads at once, though successive calls may come from different threads.

### Types

```c
typedef struct cog_bytes { const void *ptr; size_t size; } cog_bytes;   // a view of memory owned elsewhere
#define COG_BYTES(x)  ((cog_bytes){ &(x), sizeof(x) })
// COG_BYTES and COG_GFX_SET_GROUP work in C and in C++, MSVC included: under __cplusplus, their headers give them forms C++ accepts.
#define COG_STATIC_ASSERT(condition, message)   // _Static_assert in C, static_assert in C++: locks scene's components' layouts
```

### Handles

A handle is a 64-bit id that is never reused: every new object gets a new id, so a handle to a destroyed object never matches anything again. Id 0 is always invalid: a create that fails at the call returns it, and every call ignores it silently. Games treat handles as opaque values.

Each handle type is a struct wrapping the id, so the compiler rejects passing one kind of handle where another is expected. `cog.h` writes each one out in full; there is no macro for defining handle types.

```c
typedef struct cog_<name> { uint64_t id; } cog_<name>;   // the pattern every handle type follows
```

### Its types and constants

Outside the struct, by area. The arena macros and `COG_ASSERT` call through `cog_core_api_get()`, so they work wherever core is registered.

Memory: arenas, and their reset around each unit of work.

```c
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

#define COG_ARENA_ALLOC(arena, type)          ((type *)cog_core_api_get()->arena_alloc((arena), sizeof(type), _Alignof(type)))
#define COG_ARENA_ALLOC_ARRAY(arena, type, n) ((type *)cog_core_api_get()->arena_alloc((arena), sizeof(type) * (n), _Alignof(type)))
// The arena macros work in C and in C++, MSVC included: under __cplusplus, cog/core.h gives them forms with alignof.
```

Jobs, the mutex and random numbers:

```c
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
```

Handle tables, which a plugin makes its handles with, as cog's modules make theirs. Their layout is published so that `cog_handle_get`, after the struct, reads one inline: it takes the table's mutex with an atomic compare-and-swap on its word, reaching core's `mutex_lock` and `mutex_unlock` only while another thread holds it, and `handle_fail_stale` only for a stale handle. So the mutex's word is published too, and a wrapper of core's mutex keeps its meaning. Making, putting and retiring are the api's `handle_` fields.

```c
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
```

Logging, and the version:

```c
typedef enum cog_log_level {
    COG_LOG_TRACE, COG_LOG_DEBUG, COG_LOG_INFO, COG_LOG_WARN, COG_LOG_ERROR, COG_LOG_FATAL
} cog_log_level;

typedef COG_THREADSAFE void (*cog_log_fn)(void *payload, cog_log_level level, const char *message);

#define COG_ASSERT(cond)   // unless NDEBUG: logs the failed condition, file and line at COG_LOG_FATAL; with NDEBUG: nothing

#define COG_VERSION_MAJOR 0
#define COG_VERSION_MINOR 2
#define COG_VERSION_PATCH 0
#define COG_VERSION COG_VERSION_NUM(COG_VERSION_MAJOR, COG_VERSION_MINOR, COG_VERSION_PATCH)   // this header's
```

Resources:

```c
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
```

Metrics:

```c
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
```

### Memory

Its struct, by area, starting here.

`alloc`, `realloc` and `free` are malloc's family with running out of memory fatal. A game replaces allocation by wrapping them in its composition, first thing in `main()`, keeping the rest of core: cog's own code, its arenas and `alloc_zero` among it, and the C libraries compiled into it then allocate through its wrapper, while wgpu-native and the system's libraries keep their own. A replacement's memory must be aligned for any C type, as malloc's is, and it must never return NULL: running out, it logs at `COG_LOG_FATAL`, as core's does. See architecture.md, Errors.

```c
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
```

### Jobs

A job runs a function `count` times, once per index, spread across worker threads. An item returns true when finished, or false to be called again later. High-priority jobs split work inside an update; background jobs spread work such as loading across frames. See architecture.md.

Never wait on a job whose items can return false: in the single-threaded web build that hangs forever. Poll it instead. A wait that finds an item's false return before the job is done logs it, and in single-thread mode, or under `cog_test_run`, returns with the job unfinished; where workers finish the job first, nothing is logged.

A job's handle answers until the game releases it with `job_release`: a finished job never released reads done with its count for good, and keeps 16 bytes for it, so a game that runs jobs every frame releases each once it no longer asks about it. Releasing a running job detaches it, as `pthread_detach` detaches a thread: its items run to the end, and its memory goes when it finishes. From the release on the handle is stale (see Handles): a call given it does nothing, returns its zero value and logs the stale use. Releasing job 0 does nothing; releasing a job twice is a stale use.

The background budget is the main thread's time per frame for background work, 4 ms by default: for uploading what background jobs and loaders made for gfx, at least one upload a frame, then for background items. It is soft: an upload or an item started within it finishes past it. With 0 nothing background work made is uploaded, and no background item runs on the main thread, so in single-thread mode background jobs never progress; a negative budget does nothing and sets the last error. Under `cog_test_run` background items run on the main thread, inside each step, with worker threads too (see Tests).

```c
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
```

### Sync

The atomics and the mutex are functions, not `<stdatomic.h>`: the headers compile as C++ and under MSVC's C, where it is not dependable.

```c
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
```

### Time, random

```c
    // Time, random.
    COG_THREADSAFE double (*get_time)(void);   // seconds, monotonic, since engine start
    COG_THREADSAFE cog_rng (*rng_seed)(uint64_t seed);   // PCG's reference pcg32_srandom_r(seed, 54): every seed selects stream 54
    uint32_t (*rng_u32)(cog_rng *rng);
    float (*rng_float)(cog_rng *rng);   // 0 up to, not including, 1
    int32_t (*rng_range)(cog_rng *rng, int32_t min, int32_t max);   // min to max, both included, without bias; in either order
```

### Logging

Messages are formatted with `vsnprintf` and written by the platform backend: the console on desktop and in a plain Android executable, such as a test run through `adb shell`; on iOS both the console, for `xcrun simctl spawn` and launches with `--console`, and the unified log, for Xcode and Console.app, under the subsystem `com.dvoyni.cog`: the console's line, `COG_LOG_TRACE` and `COG_LOG_DEBUG` as debug entries, `COG_LOG_INFO` and `COG_LOG_WARN` as default ones, `COG_LOG_ERROR` as errors and `COG_LOG_FATAL` as faults, cut past the unified log's limit of about 1 KB, which the console's line is not; in an Android app, Android's log under the tag `cog`, each level at its priority and a line longer than an entry takes in pieces of at most 4000 bytes; and the browser's console on web, through the method of the message's level: `console.debug` for `COG_LOG_TRACE` and `COG_LOG_DEBUG`, then `console.info`, `console.warn`, and `console.error` for `COG_LOG_ERROR` and `COG_LOG_FATAL`. A replacement callback may be called from any thread. `COG_LOG_FATAL` ends the process with `abort()` once its message is written. On iOS an executable linked by Zig 0.17.1, as `zig build examples` links cog's examples, writes to the console alone: its linker merges `__TEXT,__oslogstring`, where the unified log reads each entry's format, into `__cstring`. One linked by Apple's toolchain, as the zip's README line links a game, writes to both.

`log` formats nothing itself: it calls the registered core's `vlog`, which formats, filters by level and writes, so a wrapper replacing `vlog` alone sees every line, core's own errors and every module's included. `log` still ends the process at `COG_LOG_FATAL` whatever a wrapper of `vlog` did with the line. `on_log` stays the output's callback.

```c
    // Logging: log formats nothing itself but calls the registered core's vlog, so a wrapper of vlog alone sees every line.
    COG_THREADSAFE void (*log)(cog_log_level level, const char *fmt, ...);
    COG_THREADSAFE void (*vlog)(cog_log_level level, const char *fmt, va_list args);
    COG_THREADSAFE void (*set_log_level)(cog_log_level min_level);   // drops messages below min_level; COG_LOG_INFO until set
    COG_THREADSAFE void (*on_log)(cog_log_fn fn, void *payload);   // replaces the default output
```

### Errors and version

A call that fails at the call returns handle 0 or false or, if it returns nothing, does nothing; a failure found later shows in the object's state. Either way the error is logged. Debug and release builds behave the same. See architecture.md, Errors.

```c
    // Errors and version.
    // The calling thread's last error; "" if none. Set only by a call that fails at the call,
    // and valid until this thread's next failing call.
    COG_THREADSAFE const char *(*get_last_error)(void);
    COG_THREADSAFE int (*get_version)(void);   // the linked library's, as COG_VERSION_NUM gives it
```

A plugin reports its errors as cog's modules do, through the same limiter: each distinct message is logged at `COG_LOG_ERROR` at most once a second, its repeats counted and reported with the next one. `fail_at_call` is for a call that fails at the call, its message `"<call>: <fmt's text>"`, which also becomes the calling thread's last error, every time; `fail_later` for a failure found later, its message starting with the id or path, setting no last error; `fail_engine` for an engine that cannot start or go on, which logs its message and exits the process with code 1, or on the web stops the frames and shows the page's failure message, and never returns.

```c
    // A call that fails at the call: logs "<call>: <fmt's text>", and makes it the calling thread's last error.
    COG_THREADSAFE void (*fail_at_call)(const char *call, const char *fmt, ...);
    COG_THREADSAFE void (*fail_later)(const char *fmt, ...);   // a failure found later, starting with the id or path: logged, no last error
    COG_THREADSAFE void (*fail_engine)(const char *fmt, ...);   // the engine cannot start or go on: logs, then exits with 1; never returns
```

Until 1.0, a minor release may break the API; a patch release never does.

### Handle tables

A table holds one type's handles, as Handles above describes them, and its type's name for messages: a call given a stale handle does nothing and fails, `"<call>: <name> 0x<id> is stale"`, unless the table is silent, for objects that end by themselves, such as voices, or the call's name is NULL, for a caller holding a lock a log sink may need, which reports the stale handle with `handle_fail_stale` once it lets go. A live handle may hold no object, one made before its object or whose object was put away, and a call given it does nothing and logs nothing. `cog_handle_get`, after the struct, reads one inline.

```c
    // Handle tables. A stale handle fails call, "<call>: <name> 0x<id> is stale", unless the table is silent or call
    // is NULL; handle 0 is ignored silently. cog_handle_get, outside the struct, reads one.
    COG_THREADSAFE uint64_t (*handle_make)(cog_handles *handles, void *object);   // a new live handle holding object, which may be NULL
    COG_THREADSAFE bool (*handle_put)(cog_handles *handles, uint64_t id, void *object, const char *call);   // false for 0 and a stale handle
    COG_THREADSAFE void *(*handle_retire)(cog_handles *handles, uint64_t id, const char *call);   // stale from now on; gives the object it held
    COG_THREADSAFE void (*handle_fail_stale)(const cog_handles *handles, uint64_t id, const char *call);
```

### Resources

Every resource is created into a handle that exists before it does. An id, a name the game chooses, usually a path, gets its handle the first time it is used and keeps it for the life of the process: gets return it at once and load the id on first use, and the id's loader creates into it, and a container's loader into its sub-ids', `"<id>#<label>"`, each belonging to the id before its first `#`. An unmanaged resource is created into a handle from `new_resource_id`. A create into any other handle, or into one holding a resource already, fails at the call, as does a get of an id holding a resource of another type, which gives 0. Using a resource before it is ready is never an error: draws skip it, creates that take it wait for it, and updates to it are held until it exists. See architecture.md.

Loaders are registered by pattern with `loader_register`, from any thread at any time once core is registered, before `cog_run` or after: core's register function registers the `"*"` loader, and gfx's and audio's theirs. A plugin wrapping core sees each registration made after it, and hands it on. A NULL pattern does nothing and sets the last error.

```c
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
```

Resource types: a plugin makes its own resources as cog's modules make theirs, with a `cog_resource_type` of its own, defined statically. Its get calls `resource_get`, which gives the id's handle at once and starts loading it as above. Its create makes the object and ends with `resource_put`, which puts it into the handle it was given, or refuses it as Resources above says, destroying it; inside a loader, into the loading id's handle or a sub-id's, and outside one into a handle from `new_resource_id`. A resource made later, such as a texture decoding, is put PENDING, and turned ready or failed by `resource_ready` and `resource_failed`; a managed one failing fails its id, and every resource under it is destroyed. Its other calls read the object a handle holds with `resource_object`, which logs a stale handle or one holding another type, and `resource_destroy` an unmanaged one. A device loss marks a resource lost with `resource_lost` and requests its ids again with `resource_reload_lost`; inside a reload, `resource_awaited` gives the object a handle still holds and `resource_keep` keeps it as the reload's create. `resource_embed` makes a `cog:` id's resources at once, for good, as each builtin embeds its own. See architecture.md, Resources.

```c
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
```

Embedded resources: ids starting with `cog:` are reserved, built into the engine and always loaded. Get them as usual, such as `scene_api->mesh_get("cog:meshes/quad")`.

| Id | Type | Contents |
|---|---|---|
| `cog:textures/white`, `cog:textures/black` | texture | 1×1, RGBA8 |
| `cog:textures/normal` | texture | 1×1 flat normal (0.5, 0.5, 1), linear |
| `cog:textures/white_array`, `cog:textures/white_cube`, `cog:textures/white_3d` | texture | white, RGBA8, 1×1: a 2D array of one layer, a cube and a 3D texture of one slice |
| `cog:samplers/linear_clamp`, `cog:samplers/linear_repeat`, `cog:samplers/linear_mirror` | sampler | linear filtering and mips |
| `cog:samplers/nearest_clamp`, `cog:samplers/nearest_repeat`, `cog:samplers/nearest_mirror` | sampler | nearest filtering, for pixel art |
| `cog:shaders/unlit`, `cog:shaders/lit`, `cog:shaders/sprite`, `cog:shaders/text` | shader | built-in scene shaders; lit is metallic-roughness. unlit and lit have a pass named `depth` too, which has a fragment stage only where there is a cutoff or a fade to cut out |
| `cog:shaders/terrain` | shader | a terrain's, painted by its splat maps with a material's set of grounds, and far away by its colour picture where it has one, through `cog:wgsl/ground` and lit through `cog:wgsl/lighting`, with a pass named `depth` too, which has a fragment stage only where there are holes to cut; there, as terrain's others here are, once `terrain_api->create`, `terrain_api->get`, the loading of a terrain's file or, with terrain registered, `scene_api->update` has first run |
| `cog:shaders/debug` | shader | debug lines and text, for `scene_api->draw_debug`; not a material shader |
| `cog:shaders/clear` | shader | a camera's clear over a viewport that leaves part of its target out, for `scene_api->render_forward`; not a material shader |
| `cog:shaders/fog_background` | shader | what a camera clears to, in its `cog_fog` that thins with height, over its viewport, for `scene_api->render_forward` and for a pass with `fogs_background`; not a material shader |
| `cog:shaders/morph_dispatch`, `cog:pipelines/morph_dispatch` | shader, pipeline | the compute dispatch that moves vertices by morph targets, there once the first mesh with targets is made; not a material shader |
| `cog:wgsl/scene` | WGSL source | group 0 of the scene shader contract: `CogScene`, `CogAnimation`, `CogAnimations`, `CogLight`, their bindings and the mirror's helpers |
| `cog:wgsl/lighting` | WGSL source | the metallic-roughness lighting functions of `cog:shaders/lit` |
| `cog:wgsl/shadows` | WGSL source | `cog_shadow`, how much of a light reaches a point; included by `cog:wgsl/lighting` |
| `cog:wgsl/material` | WGSL source | `CogLitMaterial`, the struct of `cog:shaders/lit`'s `material` |
| `cog:wgsl/moved` | WGSL source | the binding in group 0 of what moves meshes' vertices, joints' matrices and moved vertices, the one `cog:wgsl/sprite` and `cog:wgsl/text` give theirs; included by the two below, and by no shader itself |
| `cog:wgsl/morph` | WGSL source | `cog_morph`, a vertex's position, normal and tangent, a `CogShape`, as its entity's morph targets have it; it includes `cog:wgsl/moved` and `cog:wgsl/packed_normal` |
| `cog:wgsl/skin` | WGSL source | `cog_skin`, the matrix an instance's joints bend a vertex by; it includes `cog:wgsl/moved` |
| `cog:wgsl/face_camera` | WGSL source | `cog_face_camera`, an entity's world transform turned so that its card, a flat mesh, faces the camera, and `cog_face_camera_fully`, the same about all axes; it includes `cog:wgsl/scene` |
| `cog:wgsl/fade` | WGSL source | `cog_fade`, which drops the pixels that one of two levels of detail leaves to the other while an entity fades between them, or those that one too small to be drawn has lost; it includes `cog:wgsl/scene` |
| `cog:wgsl/fog` | WGSL source | `cog_fog`, a colour in the fog of the pass's camera, and the two it is made of, `cog_fog_get`, how much fog there is at a place, and `cog_fog_mix`, a colour in so much, and `cog_fog_far`, a sky's in that of the far plane; it includes `cog:wgsl/scene` |
| `cog:wgsl/packed_normal` | WGSL source | `cog_pack_normal` and `cog_unpack_normal`, a normal in 4 bytes, as a `cog_moved_vertex` has it, and `cog_no_normal`; with no binding, for a compute shader that writes moved vertices too |
| `cog:wgsl/sprite` | WGSL source | `CogSprite`, an entity's `cog_sprite_data`, its binding in group 0, the atlas in group 3, and functions for its place, color, UV, 9-slice, wrapping and flipbook frame |
| `cog:wgsl/text` | WGSL source | `CogText`, an entity's `cog_text_data`, its binding in group 0, the font's and the icons' atlases in group 3, and functions for SDF, bitmap and pixel glyphs and for icons |
| `cog:wgsl/terrain` | WGSL source | `cog_terrain_place`, where a vertex of a terrain stands in the world, `cog_terrain_normal`, the land's smooth normal at a pixel, for the fragment stage in uniform control flow, `cog_terrain_splat`, a `CogSplat`, the numbers in the material's set of the grounds there and their weights, which add up to 1, `COG_SPLAT_GROUNDS` of each, 4, or 8 for a terrain with two splat maps, called as `cog_terrain_normal` is, `cog_terrain_picture`, its colour picture's colour, linear, and in `a` how much of the grounds' place it takes, 0 near by and without one, called so too, `cog_terrain_cut_holes`, which discards a fragment in a hole, called after anything taking derivatives, and terrain's bindings in group 3; it includes `cog:wgsl/scene` |
| `cog:wgsl/ground` | WGSL source | `cog_ground_place`, how the grounds lie at a pixel, for the fragment stage in uniform control flow, `cog_ground_blend`, the blend of any `texture_2d_array<f32>` with a layer for each ground, `cog_ground_blend_normals`, the land's normal with an array of normal maps on it, `cog_ground_weigh`, a splat with its weights changed by the grounds' heights, and bindings 0 and 1 of group 1, `ground_material`, a `CogGroundMaterial`, the struct of the vars `repeat_every`, `height_blend`, `triplanar_sharpness` and `out_of_fog`, and `material_sampler`; the features `HIDE_REPEATS` and `TRIPLANAR` of a shader that includes it are read here; it includes `cog:wgsl/terrain` and `cog:wgsl/lighting` |
| `cog:sprites/white` | sprite | 1×1 white, in an atlas of its own, so a `cog_sprite` of it in a colour draws a rectangle of its size in that colour; ready from the first update |
| `cog:materials/default` | material | `cog:shaders/lit`, white; used by an entity with a mesh and no material |
| `cog:materials/terrain` | material | `cog:shaders/terrain`, white and rough; given to an entity with a `cog_terrain` and no material |
| `cog:meshes/quad` | mesh | 1×1 in the XY plane, centered, facing +Z |
| `cog:meshes/plane` | mesh | 1×1 in the XZ plane, centered, facing +Y |
| `cog:meshes/cube` | mesh | 1×1×1, centered |
| `cog:meshes/sphere` | mesh | diameter 1, centered |
| `cog:fonts/default` | font | JetBrains Mono, Latin-1, SDF at 32 pixels per em, so text works with nothing loaded; there once `cog_gfx_default_font_register` has registered it, as `cog_plugin_register_builtins` does, else the id fails; under the OFL, so a shipped game that links it carries its notice |

The built-in scene shaders read group 1 of their materials by these names. A binding left unset takes its default, and values are linear:

- `material`: a uniform struct with these fields in this order: `base_color: vec4<f32>`, default white; for `cog:shaders/lit` also `emissive: vec3<f32>`, default black, `metallic: f32`, default 0, `roughness: f32`, default 1, and `normal_scale: f32` and `occlusion_strength: f32`, default 1, where lit reads 0 as 1, so data that leaves them zero draws right, and `out_of_fog: f32`, below: 48 bytes, `CogLitMaterial` of `cog:wgsl/material`, which a custom shader may include for its own `material`. A shader that includes it and is to heed its `out_of_fog` multiplies what `cog_fog_get` gives by `1.0 - material.out_of_fog`, since `cog_fog` knows of no material. So `cog:materials/default` is matte white, not glTF's dark metal.
- `base_color_texture`, default white; for lit also `metallic_roughness_texture`, with roughness in G and metallic in B as glTF has them, default white, `normal_texture`, in tangent space, default flat, whose Z lit works out from its X and Y, so that one of two channels works, `emissive_texture`, times `emissive`, default white, and `occlusion_texture`, whose R darkens the ambient light alone, default white. One left unset is not sampled at all. The first time one is set on a material already drawn, its meshes may be missing for a few frames; `cog:textures/white` or `cog:textures/black` set from the start counts as set and avoids it. One that reads FAILED, its image missing, not decoded or unloaded, is drawn as its default. A mesh without UV draws without these textures, and one without normals, UV or tangents without `normal_texture`; lit shades a mesh without normals flat, each triangle by its own normal.
- `material_sampler`, for every texture above; default `cog:samplers/linear_repeat`.
- `out_of_fog: f32`, how much of a camera's `cog_fog` the surface is spared, from 0, the default, all the fog, to 1, none; one outside that counts as the nearest in it. It is a var, set by `scene_api->material_set_var(material, "out_of_fog", (float[]){0.7f}, 1)` or in a material's file, which changes while the game runs and compiles nothing. For `cog:shaders/lit` it is the last field of `material`, so a struct given whole gives it too; for `cog:shaders/unlit` it is a uniform of its own, and `material` is the 16 bytes of `base_color`.
- Where the material's desc has an `alpha_cutoff`, both leave out the fragments whose alpha is below it: the alpha of `material`'s `base_color` times `base_color_texture`'s, the vertex colour's and the entity's `cog_tint`'s.
- Under the feature `FACE_CAMERA` both turn a card, a flat mesh with plain normals, to the camera, about the world's upright axis alone, as `cog_face_camera` below does, its normals and tangents with it; a mesh without normals stays as it is. Under `FACE_CAMERA_FULLY` they turn it about all axes, its top to the top of the view, as `cog_face_camera_fully` does. A material with both features has the full turn.
- A material is a shader, its state and its own bindings, with no atlas. Sprite and text materials, scene's own and custom ones, read the atlas from group 3, `cog_atlas`, a `texture_2d_array<f32>` with a layer per page, and `cog_atlas_sampler`, which `cog:wgsl/sprite` and `cog:wgsl/text` declare. Scene binds them itself for each batch, its sprites' atlas or its text's font's, with a sampler of the atlas's filter, nearest for pixel art and pixel fonts, so one material serves every atlas, and a batch breaks where the atlas changes. For a text it binds its icons' atlas beside them the same way, `cog_icon_atlas` and `cog_icon_atlas_sampler`, which `cog:wgsl/text` alone declares, `cog:sprites/white`'s where the text has none, and a batch breaks where that one changes too. A render pipeline's own group 2 stays its own beside it.
- A custom sprite shader reads an instance's `CogSprite` with `cog:wgsl/sprite`'s `cog_sprite(instance)`, places its quad with `cog_sprite_position(instance, position)` and samples its atlas with `cog_sprite_sample(instance, uv)`, which reads `cog_atlas` and `cog_atlas_sampler` itself, with no binding of the material's; both slice and wrap the sprite as the built-in shader does, and show a flipbook's current frame while its entity plays one; `cog_sprite_sample` also clips it by its entity's `cog_clip`. `cog_sprite_sample` takes derivatives, so the fragment stage calls it in uniform control flow, before any `discard`. A shader reading the sprite's UV itself, through `cog_sprite_uv(sprite, uv)` or `cog_sprite_pixel(sprite, uv)`, first takes `cog_sprite_frame(instance)`, the sprite its entity shows. `cog_sprite_pixel` gives the point of the sprite in its design pixels, and `cog_sprite_design_size(sprite)` how many it has, so a shader counting in them draws alike whatever size its image is packed at. Its own fields are its material's instance component, read as `instances[cog_slot(instance)]`.
- A custom text shader includes `cog:wgsl/text` after `cog:wgsl/scene`, reads an instance's `CogText` with its `cog_text(instance)`, and takes each fragment's colour from `cog_text_sample(text, uv, page)`, which samples the font's atlas or the icons', a letter's colour in `text`'s colour and outline and an icon's its own at `text`'s alpha, so a shader that changes `text.color` first, such as a gradient, leaves icons their colours. It takes derivatives, so the fragment stage calls it in uniform control flow, before any `discard`. The glyph mesh holds each corner's position at location 0, its UV at location 2 and its page, a `u32`, at location 7, whose top bit, `COG_TEXT_ICON`, says it is a page of the icons' atlas; the shader passes the UV and the page, flat, on to the fragment stage as they are. One that samples `cog_atlas` itself, whose red channel holds the letters, and gives it to `cog_text_color(text, sample)` draws a text without icons right, and icons wrongly. It clips by passing the position on to the fragment stage and calling `cog:wgsl/scene`'s `cog_clip(instance, position.xy)` after `cog_text_sample`, as a custom mesh shader clips with its own vertex positions. Its own fields are its material's instance component, read as `instances[cog_slot(instance)]`.

`cog:wgsl/lighting` includes `cog:wgsl/scene` and gives a custom shader `cog:shaders/lit`'s lighting: `CogSurface`, a point's world position, unit world normal, linear base colour, metallic, roughness and occlusion, how much of the ambient light reaches it, 1 where nothing darkens it; `cog_lighting(surface, layers)`, the light it sends toward the pass's viewer, the ambient light times its base colour and its occlusion, which a metal reflects as a sky, a horizon and a ground (architecture.md, Scene), plus each visible light sharing a bit with `layers`, an entity's, emission left to the shader; and the pieces lit is made of: `cog_handedness(world)`, `cog_normal_to_world(world, normal)`, `cog_tangent_to_world(world, tangent)`, `cog_flat_normal(position)`, `cog_normal_from_map(normal, tangent, texel, scale)`, which takes a normal texture's RG and works out its Z, `cog_view_direction(position)`, `cog_light_sample(light, position)` and `cog_brdf(surface, view, to_light)`. It brings `cog:wgsl/shadows` too, whose `cog_shadow(light, position, normal)` gives how much of the light at place `light` in `lights` reaches a point, from 0, in shadow, to 1, lit, `normal` being the surface's there, of length 1, in the world: with the cascades, the soft edge, the bias and the fades in it, so a shader does nothing about them. It gives 1 for a light that casts none, past where a light's shadows reach, in any pass without shadows and in a game that registers none, so one shader serves every pipeline. It says nothing of the light's range, its cone or its layers, nor whether the surface faces it, which `cog_light_sample`, `layers` and the normal do. It is called in the fragment stage alone, and may stand in a loop or a branch. A whole shader over it is in architecture.md, Scene, Shadows. What `cog:wgsl/shadows` declares in group 2, at bindings 4 to 7, is cog's own, and only under the flag `IS_SHADOWED`, which scene sets in a pass that `scene_api->draw_shadows` has given them. With no ambient light, the default, a metal that no light's highlight falls on is near black.

`cog:wgsl/skin` includes `cog:wgsl/scene` and bends a mesh on a custom shader as `cog:shaders/lit` does, by one call: `let world = cog_world(instance) * cog_skin(instance, joints, weights);`, with the vertex's joints, a `vec4u` at location 5, and their weights, a `vec4f` at 6. The position, `cog_normal_to_world` and `cog_tangent_to_world` then take `world`. `cog_skin` divides the weights by their sum, and gives the matrix that moves nothing for weights that are all 0 and for an entity given no joints' matrices, so such a mesh stands as it is. A mesh without locations 5 and 6 gives zeros there, so one shader draws every mesh of a model, those with no joints too. A shader that does not call it draws every mesh so. A shader includes one of it, `cog:wgsl/sprite` and `cog:wgsl/text` at most, as they share a binding.

`cog:wgsl/morph` includes `cog:wgsl/scene` and draws a mesh in the shape its morph targets give it, as `cog:shaders/lit` does, by one call before `cog_skin`: `let shape = cog_morph(instance, vertex, CogShape(position, normal, tangent));`, with the entry point's own `@builtin(instance_index)` and `@builtin(vertex_index)`. `shape.position`, `shape.normal` and `shape.tangent`, its `w` the sign it had, then stand for the vertex's own; a shader that needs less gives zeros for the rest. A mesh without targets, whose flag `HAS_MORPH_TARGETS` it tests itself, and an entity given no moved vertices come back as they are, so one shader draws every mesh of a model. A shader that does not call it draws every mesh in its own shape. It stands beside `cog:wgsl/skin`, and with `cog:wgsl/sprite` or `cog:wgsl/text` no more than that does.

`cog:wgsl/face_camera` includes `cog:wgsl/scene` and turns a card, a flat mesh, to the camera on a custom shader as `cog:shaders/lit` does under `FACE_CAMERA`, by one call: `let world = cog_face_camera(cog_world(instance), normal);`, with the vertex's own normal. The world transform it gives is the entity's, turned about the world's upright axis through the entity's place until the normal points to the camera's place, or against the way an orthographic camera looks; in a light's view, whose pass gives its camera's detail, to that camera. The position, `cog_normal_to_world` and `cog_tangent_to_world` then take `world`, and `cog_skin` is multiplied in after it. Where the normal stands upright or is zeros, and where the camera is straight above, the transform comes back as it is. `cog_face_camera_fully(world, normal)`, called in its place, turns the card about all axes, as `cog:shaders/lit` does under `FACE_CAMERA_FULLY`: the normal points to the camera's place from above and below too, or against the way an orthographic camera looks, and the card's top, the mesh's +Y, or -Z where the normal lies along Y, to the top of that camera's view, `scene.up`. Nothing is left of the entity's own turn, and its scale stays, one that mirrors, along whichever axis, showing the card's picture with left and right changed over. Where the normal is zeros, and where the camera is at the card's very place, the transform comes back as it is. Neither tests a flag, so the shader calls it under one of its own, or always.

`cog:wgsl/fade` includes `cog:wgsl/scene` and fades a mesh from one level of detail into the next on a custom shader as `cog:shaders/lit` does, by one call in the fragment stage, after anything that takes derivatives: `cog_fade(instance, position.xy);`, with the fragment's `@builtin(position)` and the instance, which the vertex stage passes on flat. While an entity fades scene draws both levels, each in the variant with the flag `IS_FADING`, and each keeps the pixels that the other drops, told by blue noise fixed to the screen. What gets too small to be drawn goes alone, in the same variant, and loses pixels by the same noise. The call tests the flag itself and does nothing without it, so what does not fade has no `discard` of it. A shader that does not call it has its levels switched at once. It writes no alpha, so blended materials fade by it too.

`cog:wgsl/fog` includes `cog:wgsl/scene` and gives a custom shader the fog of its pass's camera, as `cog:shaders/lit` and `cog:shaders/unlit` have it, by one call, last in the fragment stage, after the light and what glows: `return cog_fog(color, world_position);`, with the colour linear and the fragment's place in the world. The alpha stays as it was. Where the camera has a `cog_fog` scene draws by the variant with the flag `IS_FOGGED`, which the call tests itself, and without it the colour comes back as it is, so one shader serves every camera. It fades a colour by its material's `blend`, which scene tells it beside that flag, so the shader says nothing of it: to the fog's colour where the material does not blend, or by alpha or premultiplied alpha, covering as much of what is behind it as before, to nothing where it adds, and to white, which changes nothing, where it multiplies. `cog_fog_get(world_position)`, how much fog there is at a place, from 0 to 1, in either stage, and `cog_fog_mix(color, fog)`, the colour in so much fog, in the fragment stage, are the two it is made of. The first called in the vertex stage, and passed on, costs far less, as `cog:shaders/sprite` and `cog:shaders/text` do it, and is right for what faces the camera and is up to about a third of the picture wide. A shader that calls none of them stays clear in the fog. All test the feature `NO_FOG`, by which a material of a shader with this include, sprites' and texts' among them, takes no fog, and is compiled once for passes with fog and without.

`cog:shaders/terrain` reads these of its material, each an array with a ground's number as its layer, and each only where it is set: `base_color_texture`, white where it is not, `normal_texture`, `metallic_roughness_texture`, rough and no metal where it is not, whose red darkens the ambient light under the feature `OCCLUSION`, and `height_texture`, whose red is how high a ground stands, by which grounds meet as sharply as `height_blend` says; under the feature `HIDE_REPEATS` each is read a second time, laid larger; ground steeper than 45° is laid from the side, from the nearest of 8 directions, or under the feature `TRIPLANAR` mixed from up to three sides; `material_sampler`, as the shaders above; and `ground_material`, a uniform struct with these fields in this order, each of which `scene_api->material_set_var` sets by its own name, and which has its default where it is not set, in a game's shader over `cog:wgsl/ground` too: `repeat_every`, 256 numbers, how many metres of land one copy of each ground's textures covers, 4 where it is 0 or not set; `height_blend: f32`, default 12, the power of 2 that a whole height multiplies a ground's weight by, so that at 0 grounds meet by the splat maps alone; `triplanar_sharpness: f32`, default 4, above 0 and at most 64, the power that how much the land faces each side is raised to under `TRIPLANAR`; and `out_of_fog: f32`, default 0, how much of a camera's `cog_fog` the land is spared, as `cog:shaders/lit` has it: 1040 bytes in all. The land takes that fog for each pixel, and under the feature `NO_FOG` none. A game's shader over `cog:wgsl/ground` takes fog by `cog:wgsl/fog`, and heeds the var by multiplying what `cog_fog_get` gives by `1.0 - saturate(ground_material.out_of_fog)`.

Built-in meshes have position, normal, UV and tangent, at the locations the built-in shaders read (see scene). WGSL sources are for `#include`; they are not shaders on their own. Scene embeds its own, `cog:wgsl/scene`, `cog:wgsl/lighting`, `cog:wgsl/shadows`, `cog:wgsl/material`, `cog:wgsl/moved`, `cog:wgsl/packed_normal`, `cog:wgsl/morph`, `cog:wgsl/skin`, `cog:wgsl/face_camera`, `cog:wgsl/fade`, `cog:wgsl/fog`, `cog:wgsl/sprite` and `cog:wgsl/text`, through `gfx_api->embed_wgsl` at its first call that may need them, `scene_api->create`, `scene_api->mesh_get`, `scene_api->material_create` or `scene_api->material_get`: a game's shader including them is created after one of those. terrain embeds `cog:wgsl/terrain` and `cog:wgsl/ground` the same way, and `cog:shaders/terrain` with them, at the first `terrain_api->create`, `terrain_api->get`, terrain's file loaded or `scene_api->update` once it is registered: a material's file on that shader is had after a terrain, not before.

### Metrics

What a frame cost, as named numbers, cog's, a plugin's and the game's own in one list, off until the game calls `cog_core_metrics_register`, and the game's code the same either way. What cog's own are, and what each means, is in architecture.md, Profiling.

```c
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
```

### Waiting for other resources

A loader called again once the resources it needs the inside of are there, as `fs_api->resource_read` calls it with a file (see Files). Appended at the struct's end in 2.3.0. See architecture.md, Resources.

```c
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
```

### Strings kept

One copy of each distinct string for the whole process, for a component's `const char *` (see ecs, A component's fields). Appended at the struct's end in 2.3.0. See architecture.md, Described components.

```c
    // 2.3.0. The one copy core keeps of text until the game exits: the same pointer for equal strings, from any thread.
    // Never written nor freed. NULL gives NULL. Each distinct string stays, so it is for names, not for text that keeps
    // changing.
    COG_THREADSAFE const char *(*string_keep)(const char *text);
```

### Background work on the main thread

```c
    // 2.3.0. Whether the calling thread runs an item of a background job, a loader's work among it, or of a job started
    // inside such an item, whatever its priority. An item of a job started elsewhere, as by the update, run by a thread
    // that waits inside a background item, is not.
    COG_THREADSAFE bool (*job_is_in_background)(void);

    // 2.3.0. For a plugin that does on the main thread what background work left it, as gfx does its uploads: takes
    // seconds, 0 or more, that it spent there, or has a browser spend, from this frame's background budget, which the
    // background items on the main thread take theirs from too, and tells whether any is left. 0 only asks; with a
    // budget of 0 none ever is. The main thread's alone.
    bool (*spend_background_time)(double seconds);
```

### A loader's work in pieces

A loader with much to do, as a model's, splits it, so that a large file holds no frame, and natively its pieces run on the workers at once. Appended at the struct's end in 2.3.0. A piece that has started is not interrupted, so a loader cuts its work small: one mesh, one image. No piece can know that it is the last, and a dropped one is never called, so what they share lies in `resource_alloc`'s memory. See architecture.md, Resources.

```c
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
```

### Its name, version and getter

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls first, with the call that turns profiling on, which nothing of cog's makes. `cog_core_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss; so is `cog_handle_get`, a handle table's reader (see Handle tables).

```c
#define COG_CORE_API         "cog.core"
#define COG_CORE_API_VERSION COG_VERSION_NUM(2, 3, 0)

const cog_core_api *cog_core_api_get(void);   // the registered core at this header's version, or NULL

// The object id holds: NULL for 0, a live handle holding nothing and a stale one, failing call for a stale one.
// *failed, when given, says whether id is 0 or stale. Takes the table's lock inline, reaching core only when another
// thread holds it or id is stale. Zig cannot call it, since it uses the compiler's atomics.
void *cog_handle_get(cog_handles *handles, uint64_t id, const char *call, bool *failed);

// Registers core's plugin, which cog_plugin_register_builtins does first: cog's core, under COG_CORE_API, in the place
// of whatever is there, and core's loader for "*". Requires fs, platform's, for its file reads.
void cog_core_builtin_register(void);

// Turns profiling on, for good: from here on cog counts its metrics, and core_api's metric calls work. Off until called,
// when nothing is counted. Called in main() right after the builtins, before MCP's registering and Steam's and before
// the game gets core_api, since it registers a core over the one there is, and whoever got core before it keeps one that
// counts nothing. Once the loop has started, or with no core at this header's version registered, it does nothing and
// sets the last error; a second call does nothing. Where the game has already replaced core's allocation,
// cog.core.allocated_bytes and cog.core.allocations are not counted.
void cog_core_metrics_register(void);

// Registers core's tool for an agent, core_metrics: what the next frames cost. It does not turn profiling on. Called
// before cog_run, after cog_mcp_builtin_register. cog_plugin_register_builtin_mcp_tools calls it too.
void cog_core_mcp_register(void);
```

`core_metrics`, the tool, watches the next frames, 120 or as many as the agent asks for, and tells each metric's mean, highest value and value in the longest frame. It fails while profiling is off. See An agent's tool, in Profiling, in architecture.md.

**Requires:** fs, which platform's plugins implement, whose file space a loader's file and `fs_api->resource_read` are read through and whose path validation checks an id. **Uses if present:** platform's system log output, which the default log output writes through where the system keeps a log of its own; before platform is registered, it writes to the console alone. `cog_core_mcp_register`, and nothing else of core's, requires MCP. Every other module requires core.

## math

Vectors, quaternions and matrices, in `cog/math.h`, which includes no other header and can be included alone. All functions are `static inline` and pure, so all are thread-safe; the module has no dependencies.

- Matrices are column-major, matching WGSL.
- 3D space is right-handed with Y up. Clip-space depth is 0 to 1, as in WebGPU.
- Angles are in radians.

```c
typedef struct cog_vec2 { float x, y; }        cog_vec2;
typedef struct cog_vec3 { float x, y, z; }     cog_vec3;
typedef struct cog_vec4 { float x, y, z, w; }  cog_vec4;
typedef struct cog_quat { float x, y, z, w; }  cog_quat;
typedef struct cog_mat4 { float m[16]; }       cog_mat4;
typedef struct cog_rect { float x, y, w, h; }  cog_rect;
typedef struct cog_box  { cog_vec3 min, max; } cog_box;    // axis-aligned bounds
typedef struct cog_ray  { cog_vec3 origin, direction; } cog_ray;   // direction is normalized
typedef struct cog_insets { float left, top, right, bottom; } cog_insets;   // distances in from each edge
typedef struct cog_size { int32_t w, h; }      cog_size;   // pixel sizes: windows, textures, render targets
typedef struct cog_color { uint8_t r, g, b, a; } cog_color;   // sRGB-encoded, as colour pickers give it, with linear alpha; made linear wherever it reaches a shader or a clear

// Scalars
COG_THREADSAFE float cog_clamp(float value, float min, float max);
COG_THREADSAFE float cog_lerp(float a, float b, float t);
COG_THREADSAFE float cog_deg_to_rad(float deg);
COG_THREADSAFE float cog_rad_to_deg(float rad);

// cog_vec2
COG_THREADSAFE cog_vec2 cog_vec2_add(cog_vec2 a, cog_vec2 b);
COG_THREADSAFE cog_vec2 cog_vec2_sub(cog_vec2 a, cog_vec2 b);
COG_THREADSAFE cog_vec2 cog_vec2_scale(cog_vec2 v, float s);
COG_THREADSAFE float    cog_vec2_dot(cog_vec2 a, cog_vec2 b);
COG_THREADSAFE float    cog_vec2_length(cog_vec2 v);
COG_THREADSAFE cog_vec2 cog_vec2_normalize(cog_vec2 v);   // a zero vector gives the zero vector, not NaN
COG_THREADSAFE cog_vec2 cog_vec2_lerp(cog_vec2 a, cog_vec2 b, float t);
COG_THREADSAFE cog_vec2 cog_vec2_rotate(cog_vec2 v, float angle);

// cog_vec3
COG_THREADSAFE cog_vec3 cog_vec3_add(cog_vec3 a, cog_vec3 b);
COG_THREADSAFE cog_vec3 cog_vec3_sub(cog_vec3 a, cog_vec3 b);
COG_THREADSAFE cog_vec3 cog_vec3_scale(cog_vec3 v, float s);
COG_THREADSAFE float    cog_vec3_dot(cog_vec3 a, cog_vec3 b);
COG_THREADSAFE cog_vec3 cog_vec3_cross(cog_vec3 a, cog_vec3 b);
COG_THREADSAFE float    cog_vec3_length(cog_vec3 v);
COG_THREADSAFE cog_vec3 cog_vec3_normalize(cog_vec3 v);   // a zero vector gives the zero vector, not NaN
COG_THREADSAFE cog_vec3 cog_vec3_lerp(cog_vec3 a, cog_vec3 b, float t);

// cog_quat
COG_THREADSAFE cog_quat cog_quat_identity(void);
COG_THREADSAFE cog_quat cog_quat_from_axis_angle(cog_vec3 axis, float angle);   // counter-clockwise looking down the axis, which need not be unit; a zero axis gives the identity
COG_THREADSAFE cog_quat cog_quat_from_euler(float pitch, float yaw, float roll);   // radians: yaw about Y, then pitch about X, then roll about Z
COG_THREADSAFE cog_quat cog_quat_mul(cog_quat a, cog_quat b);   // the Hamilton product: rotates by b, then by a
COG_THREADSAFE cog_quat cog_quat_slerp(cog_quat a, cog_quat b, float t);   // the shorter way round
COG_THREADSAFE cog_vec3 cog_quat_rotate(cog_quat q, cog_vec3 v);   // q need not be unit; a zero q leaves v as it is

// cog_mat4
COG_THREADSAFE cog_mat4 cog_mat4_identity(void);
COG_THREADSAFE cog_mat4 cog_mat4_mul(cog_mat4 a, cog_mat4 b);   // transforms by b, then by a
COG_THREADSAFE cog_mat4 cog_mat4_invert(cog_mat4 m);   // a singular matrix gives zeros
COG_THREADSAFE cog_mat4 cog_mat4_translate(cog_vec3 t);
COG_THREADSAFE cog_mat4 cog_mat4_scale(cog_vec3 s);
COG_THREADSAFE cog_mat4 cog_mat4_from_quat(cog_quat q);   // q need not be unit; a zero q gives the identity
COG_THREADSAFE cog_mat4 cog_mat4_trs(cog_vec3 t, cog_quat r, cog_vec3 s);   // translate × rotate × scale
COG_THREADSAFE cog_mat4 cog_mat4_perspective(float fov_y, float aspect, float near_plane, float far_plane);   // fov_y is vertical; looks down -Z, the near plane at depth 0 and the far at 1
COG_THREADSAFE cog_mat4 cog_mat4_ortho(float left, float right, float bottom, float top, float near_plane, float far_plane);   // looks down -Z, the near plane at depth 0 and the far at 1
COG_THREADSAFE cog_mat4 cog_mat4_look_at(cog_vec3 eye, cog_vec3 target, cog_vec3 up);   // the view matrix: eye to the origin, target onto -Z, up toward +Y; an up along the view falls back to +Y, then +Z
COG_THREADSAFE cog_vec3 cog_mat4_transform_point(cog_mat4 m, cog_vec3 p);   // applies translation, without dividing by w
COG_THREADSAFE cog_vec3 cog_mat4_transform_direction(cog_mat4 m, cog_vec3 direction);   // ignores translation
```

## platform

The api's header, in `cog/plugins/platform.h`, which includes `cog/core.h` and `cog/math.h`.

Main loop, window, events and lifecycle, input, platform info, device features, libraries loaded at run time, and what other plugins reach of platform. Files and text input, which platform's plugins implement too, are apis of their own (see fs and text_input). platform is an api, `cog_platform_api`, got as `platform_api` from the registry by `cog_platform_api_get()`, its fields named in this section by that pointer, `platform_api->set_window_size`. A call's log lines name it by its field, as `platform_api->vibrate: ...`. `cog_run`, which the game calls once from `main()`, stays a plain export, calling the registered platform's `run`, as `cog_test_run` calls its `test_run` (see The loop's run). Every other module reaches platform through the registry, so a wrapper of platform sees what gfx, audio, scene and ui ask of it, and a game's plugin in their place gets from it what they get. See architecture.md, Plugins.

### Its types and constants

Outside the struct, by area.

```c
// Main loop
typedef void (*cog_update_fn)(void *payload);   // one fixed step of 1/rate seconds; see set_update_rate
// Main thread, never during an update. target: the window's surface texture.
typedef void (*cog_render_fn)(void *payload, cog_gfx_texture target);

// Window
typedef enum cog_orientation { COG_ORIENTATION_ANY, COG_ORIENTATION_LANDSCAPE, COG_ORIENTATION_PORTRAIT } cog_orientation;

// Cursor; does not create the window
typedef enum cog_cursor {
    COG_CURSOR_ARROW, COG_CURSOR_TEXT, COG_CURSOR_HAND, COG_CURSOR_CROSSHAIR,
    COG_CURSOR_RESIZE_H, COG_CURSOR_RESIZE_V, COG_CURSOR_NOT_ALLOWED, COG_CURSOR_WAIT,
    COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST, COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST, COG_CURSOR_MOVE
} cog_cursor;

// Window events and lifecycle
typedef void (*cog_event_fn)(void *payload);
typedef void (*cog_window_resize_fn)(void *payload, cog_size size);
typedef void (*cog_window_focus_fn)(void *payload, bool focused);

// Keyboard: physical keys, named after their position on the US layout
typedef enum cog_key {
    COG_KEY_UNKNOWN,
    COG_KEY_A, /* ... */ COG_KEY_Z,
    COG_KEY_0, /* ... */ COG_KEY_9,
    COG_KEY_F1, /* ... */ COG_KEY_F12,
    COG_KEY_ESCAPE, COG_KEY_ENTER, COG_KEY_TAB, COG_KEY_BACKSPACE, COG_KEY_SPACE,
    COG_KEY_INSERT, COG_KEY_DELETE, COG_KEY_HOME, COG_KEY_END, COG_KEY_PAGE_UP, COG_KEY_PAGE_DOWN,
    COG_KEY_LEFT, COG_KEY_RIGHT, COG_KEY_UP, COG_KEY_DOWN,
    COG_KEY_GRAVE, COG_KEY_MINUS, COG_KEY_EQUAL, COG_KEY_LEFT_BRACKET, COG_KEY_RIGHT_BRACKET, COG_KEY_BACKSLASH,
    COG_KEY_INTL_BACKSLASH,   // the key ISO keyboards add between left Shift and Z
    COG_KEY_SEMICOLON, COG_KEY_APOSTROPHE, COG_KEY_COMMA, COG_KEY_PERIOD, COG_KEY_SLASH,
    COG_KEY_LEFT_SHIFT, COG_KEY_RIGHT_SHIFT, COG_KEY_LEFT_CTRL, COG_KEY_RIGHT_CTRL,
    COG_KEY_LEFT_ALT, COG_KEY_RIGHT_ALT, COG_KEY_LEFT_SUPER, COG_KEY_RIGHT_SUPER, COG_KEY_MENU,
    COG_KEY_CAPS_LOCK, COG_KEY_NUM_LOCK, COG_KEY_SCROLL_LOCK, COG_KEY_PRINT_SCREEN, COG_KEY_PAUSE,
    COG_KEY_KP_0, /* ... */ COG_KEY_KP_9,
    COG_KEY_KP_DECIMAL, COG_KEY_KP_DIVIDE, COG_KEY_KP_MULTIPLY, COG_KEY_KP_SUBTRACT, COG_KEY_KP_ADD, COG_KEY_KP_ENTER,
    COG_KEY_COUNT
} cog_key;

// Mouse: window pixels, origin at the top left
typedef enum cog_mouse_button {
    COG_MOUSE_LEFT, COG_MOUSE_RIGHT, COG_MOUSE_MIDDLE, COG_MOUSE_BACK, COG_MOUSE_FORWARD,
    COG_MOUSE_BUTTON_COUNT
} cog_mouse_button;

// Touch
typedef struct cog_touch {
    uint64_t id;          // same while the finger is down; never reused
    cog_vec2 position;    // window pixels
    bool     pressed;     // went down since the previous update
    bool     released;    // lifted since the previous update; listed this one last time
} cog_touch;

// Ordered input: the update's events in the order they happened, beside the snapshot. A finger driving the mouse is
// listed once, mouse set. A focus loss cancels every key, button and finger held, as does a cancelled touch its finger,
// and turning touch driving the mouse off cancels the left button the finger held, touch 0. A key held lists its press,
// the system's repeats and its release, and typed text comes between them as the system types it. A wheel's turn is the
// mouse's, at its position; precise where the system says it comes from a precise device, as macOS, Wayland and the web
// do, and elsewhere where it turned a fraction of a notch. A key an IME takes is withheld: neither listed nor read
// pressed. Each change of the composition is listed, after the text it commits.
typedef enum cog_input_event_kind {
    COG_INPUT_POINTER_PRESS, COG_INPUT_POINTER_RELEASE, COG_INPUT_POINTER_MOVE,
    COG_INPUT_POINTER_CANCEL,   // a hold lost without a release
    COG_INPUT_KEY_PRESS, COG_INPUT_KEY_REPEAT, COG_INPUT_KEY_RELEASE,
    COG_INPUT_KEY_CANCEL,       // a key held as focus is lost
    COG_INPUT_TEXT,             // typed text
    COG_INPUT_WHEEL,            // a turn of the wheel, by notches
    COG_INPUT_COMPOSITION,      // the composition changed, whole: "" once committed or cancelled
} cog_input_event_kind;

#define COG_MODIFIER_SHIFT (1u << 0)
#define COG_MODIFIER_CTRL  (1u << 1)
#define COG_MODIFIER_ALT   (1u << 2)
#define COG_MODIFIER_SUPER (1u << 3)

typedef struct cog_input_event {
    uint8_t  kind;       // cog_input_event_kind
    uint8_t  button;     // cog_mouse_button; a finger's is the left one
    bool     mouse;      // the mouse's: its own, or the first finger's while it drives the mouse
    uint64_t touch;      // the finger's cog_touch id; 0 for the mouse's own
    cog_vec2 position;   // window pixels; a move the cursor lock keeps in place is not listed
    uint8_t modifiers;   // COG_MODIFIER_* bits in force
    uint16_t key;        // a key event's cog_key
    const char *text;    // typed text's UTF-8, terminated, control characters dropped, or the composition's; NULL for the other kinds
    cog_vec2 notches;    // the wheel's turn; +Y = away from the user, +X = right
    bool precise;        // the wheel's turn came from a precise device, such as a trackpad
    uint32_t selection_start, selection_end;   // the composition's caret or selected range in text, in bytes
} cog_input_event;

// Gamepads: four slots, one standard layout. On macOS, pads are read once the window is open; on the web, a pad
// connects only once it has been used on the page, as browsers show it.
#define COG_GAMEPAD_COUNT 4

typedef enum cog_gamepad_button {
    COG_GAMEPAD_SOUTH, COG_GAMEPAD_EAST, COG_GAMEPAD_WEST, COG_GAMEPAD_NORTH,   // Xbox A B X Y
    COG_GAMEPAD_LEFT_SHOULDER, COG_GAMEPAD_RIGHT_SHOULDER,
    COG_GAMEPAD_LEFT_STICK, COG_GAMEPAD_RIGHT_STICK,                             // stick clicks
    COG_GAMEPAD_BACK, COG_GAMEPAD_START, COG_GAMEPAD_GUIDE,
    COG_GAMEPAD_DPAD_UP, COG_GAMEPAD_DPAD_DOWN, COG_GAMEPAD_DPAD_LEFT, COG_GAMEPAD_DPAD_RIGHT,
    COG_GAMEPAD_BUTTON_COUNT
} cog_gamepad_button;

typedef enum cog_gamepad_axis {
    COG_GAMEPAD_LEFT_X, COG_GAMEPAD_LEFT_Y, COG_GAMEPAD_RIGHT_X, COG_GAMEPAD_RIGHT_Y,   // -1..1, +Y = down
    COG_GAMEPAD_LEFT_TRIGGER, COG_GAMEPAD_RIGHT_TRIGGER,                               // 0..1
    COG_GAMEPAD_AXIS_COUNT
} cog_gamepad_axis;

// Whose button art a pad's player most likely expects, not who made the pad: the buttons stay by position.
typedef enum cog_gamepad_family {
    COG_GAMEPAD_FAMILY_UNKNOWN,   // cog cannot tell, or the slot has no pad: the game picks its own art
    COG_GAMEPAD_FAMILY_XBOX,
    COG_GAMEPAD_FAMILY_PLAYSTATION,
    COG_GAMEPAD_FAMILY_SWITCH,
    COG_GAMEPAD_FAMILY_STEAM,     // the Steam Deck's own controls and the Steam Controllers
    COG_GAMEPAD_FAMILY_COUNT
} cog_gamepad_family;

// Event: a gamepad connected or disconnected
typedef void (*cog_gamepad_fn)(void *payload, uint32_t slot, bool connected);

// Platform info
typedef enum cog_platform {
    COG_PLATFORM_WINDOWS, COG_PLATFORM_LINUX, COG_PLATFORM_MACOS,
    COG_PLATFORM_IOS, COG_PLATFORM_ANDROID, COG_PLATFORM_WEB
} cog_platform;

// Strings are owned by the engine and stay valid until cog_run returns. Unknown values are "" or 0.
typedef struct cog_platform_info {
    cog_platform platform;
    const char  *os_name;         // "Windows", "Android", ...; on web, the user's OS when the browser tells
    const char  *os_version;
    const char  *device_vendor;   // "Apple", "Samsung", ...
    const char  *device_name;     // model
    const char  *cpu_name;
    uint32_t     cpu_cores;       // logical cores
    const char  *gpu_vendor;      // "" until the window, and with it the GPU device, exists, and without gfx
    const char  *gpu_name;
    uint64_t     ram_total;       // bytes
    uint64_t     ram_available;   // bytes, when the info was taken
} cog_platform_info;
```

### Main loop

Its struct, by area, starting here. The game sets its callbacks with `on_update` and `on_render` after its composition, then calls `cog_run`, a plain export, which is given with platform's name and version at the end of this section.

On iOS `cog_run` never returns: it hands the process to UIKit, whose app and scene delegates are cog's, so the bundle's scene manifest names cog's scene delegate, `CogSceneDelegate`, as `cogtool bundle ios` writes it, and `platform_api->quit` does nothing, since iOS apps never quit themselves. On Android the engine calls the game's `main()` on a thread of its own. A game shipping `libcog.so` beside its library exports `main` from it, since `libcog.so` finds it there at run time (architecture.md, Entry points).

```c
typedef struct cog_platform_api {
    // Main loop.
    COG_THREADSAFE void (*quit)(void);   // cog_run returns once the running update ends and the writes in flight complete
    COG_THREADSAFE void (*on_update)(cog_update_fn fn, void *payload);   // NULL stops updates
    COG_THREADSAFE void (*on_render)(cog_render_fn fn, void *payload);   // NULL = default: every scene with scene_api->render_forward
    // Updates per second, each one fixed step of 1/rate seconds. Behind schedule, the updates due run back to back;
    // lag beyond max_lag seconds is dropped, so the game slows down rather than spiralling. rate 0 = 60; max_lag 0 = 0.25.
    COG_THREADSAFE void (*set_update_rate)(float rate, float max_lag);
```

### Window

One window, created by the first window setter call. All setters are applied at the start of the next frame; getters read the update snapshot, so before the first update, as in `main()` before `cog_run`, they read zeros, the display's included. Sizes are in pixels; a size set in fullscreen is applied once the window leaves it. Where the system animates fullscreen, as macOS does, `platform_api->is_window_fullscreen` changes once the animation ends, and on macOS a window whose application is not active goes fullscreen once it becomes key. The cursor setters open no window: set before it opens, they apply as it opens. `platform_api->get_cursor` reads the shape last set at once, not the snapshot, so code that sets its own shape for a while gives the one before back. A cursor lock is held only while the window has focus: asked without it, it waits for it, and losing focus lets it go, so `platform_api->is_cursor_locked` reads false until the game locks again. On Wayland a lock needs the compositor's pointer-constraints, without which `platform_api->is_cursor_locked` reads false. On X11 fullscreen is the window manager's, so on a bare X server it is never entered, and the display's refresh rate reads 0 where the display's mode gives none, as a virtual X server's such as Xvfb. On the web the window is the page's canvas: its size is its box times the device pixel ratio, a change of either a resize, and `platform_api->set_window_size` sizes the box; the title stays the page's own until set, and the minimum size and resizability are ignored. Fullscreen and the cursor lock are asked of the browser at the next click or key press but Escape, which alone allow them, and their getters follow the browser, so the user's Escape, or a refusal, which is logged, reads false; the cursor is the canvas's CSS cursor; the display is the screen, and its refresh rate is measured from the animation frames, 0 until two have come. On iOS the window is the whole screen, its size the screen's in pixels, its scale the view's, such as 3, and its safe area what UIKit's safe-area insets leave; its orientation is locked within those the bundle's `Info.plist` lists, and one sharing none with them keeps the bundle's and logs an error. A window locked before it opens to orientations the bundle lists among others reads turned from the first update, its safe area and the display following a moment later where UIKit turns the scene only then, as iOS 27 does, so a game locked from the start bundles with its lock's orientations alone, as `cogtool bundle ios --orientation` writes them. The display's rate is its maximum, which ProMotion iPhones reach above 60 Hz only where the bundle's `Info.plist` sets `CADisableMinimumFrameDurationOnPhone`, as `cogtool bundle ios` does. On Android the window is the activity's, its size the activity's native window's in pixels: a turn the manifest handles in place is a resize, and while the app is away and has no native window the size stays, so its return gives a resize at most. Its orientation is asked within the player's rotation lock, fullscreen hides the status and navigation bars, which a swipe shows for a moment, and reads true from the next update, and the scale is the density over 160. See architecture.md.

```c
    // Window setters; the first one called creates the window.
    COG_THREADSAFE void (*set_window_title)(const char *title);   // the string is copied; default: empty
    COG_THREADSAFE void (*set_window_size)(cog_size size);   // desktop and web only; until set, the window opens at 1280×720 pixels
    COG_THREADSAFE void (*set_window_min_size)(cog_size size);   // desktop only; default: none; a smaller window grows to it
    COG_THREADSAFE void (*set_window_resizable)(bool resizable);   // desktop only; default: true
    COG_THREADSAFE void (*set_window_fullscreen)(bool fullscreen);   // reads true once the system has entered it
    COG_THREADSAFE void (*set_window_orientation)(cog_orientation orientation);   // mobile only; default: any

    COG_THREADSAFE bool (*is_window_created)(void);
    COG_THREADSAFE cog_size (*get_window_size)(void);
    COG_THREADSAFE bool (*is_window_fullscreen)(void);
    COG_THREADSAFE cog_rect (*get_window_safe_area)(void);   // pixels not covered by notches, rounded corners or system bars

    // Cursor; does not create the window.
    COG_THREADSAFE void (*set_cursor)(cog_cursor cursor);   // default: arrow
    COG_THREADSAFE cog_cursor (*get_cursor)(void);   // the shape last set, at once
    COG_THREADSAFE void (*set_cursor_visible)(bool visible);   // over the window; default: true
    COG_THREADSAFE void (*set_cursor_locked)(bool locked);   // hidden, held in place; mouse delta keeps working
    COG_THREADSAFE bool (*is_cursor_locked)(void);   // the user or the OS can release a lock

    // Display the window is on, or the main display when there is no window.
    COG_THREADSAFE cog_size (*get_display_size)(void);
    COG_THREADSAFE float (*get_display_refresh_rate)(void); // Hz; a game that wants an update per display frame sets its rate from it
```

### Window events and lifecycle

Events are callbacks, called on the update's thread at the start of the next update, before the update callback, in the order they happened, each to the callback set when it is delivered; with no update callback, they are still delivered when an update would have run. Resize comes whenever the size in pixels changes, but not as the window opens. They are never called concurrently. State is read with getters from the update snapshot. On the web, focus is the page's, the scale is the device pixel ratio, a hidden tab suspends the app, its last update run inside the visibility change, and closing the tab calls no close callback, since it cannot be intercepted. On Android, the activity's stop suspends the app, waiting for the last update's writes for a few seconds at most, and its start resumes it, while a trip to the recent apps suspends nothing; Back is a close request; from Android 14 low memory is a trim of memory at `TRIM_MEMORY_BACKGROUND` or above, which comes only once the app is in the background; and once `main()` returns the process ends, so the next launch runs `main()` again. On iOS, the scene's trip to the background suspends the app, its last update run and its writes waited for before UIKit's background handler returns, after which nothing renders until it is back, and its return resumes it; the scene's resigning active, as for the app switcher, is a focus loss; the system's memory warning is low memory; and no close request comes. See architecture.md.

```c
    // Events. Each setter replaces the previous callback; NULL removes it.
    COG_THREADSAFE void (*on_window_close)(cog_event_fn fn, void *payload);   // while set, closing does not quit
    COG_THREADSAFE void (*on_window_resize)(cog_window_resize_fn fn, void *payload);
    COG_THREADSAFE void (*on_window_focus)(cog_window_focus_fn fn, void *payload);
    COG_THREADSAFE void (*on_app_suspend)(cog_event_fn fn, void *payload);   // save now: the writes started are waited for; updates stop after it
    COG_THREADSAFE void (*on_app_resume)(cog_event_fn fn, void *payload);
    COG_THREADSAFE void (*on_app_low_memory)(cog_event_fn fn, void *payload);

    // State.
    COG_THREADSAFE bool (*has_window_focus)(void);
    COG_THREADSAFE bool (*is_window_minimized)(void);
    COG_THREADSAFE float (*get_window_scale)(void);   // display scale factor; sizes stay in pixels
```

### Input

Polled from a snapshot taken when each update starts. Down is the state at that moment; pressed and released mean it happened at least once since the previous update. Beside it, `platform_api->get_input_events` lists the update's pointer presses, releases, moves and cancels, key presses, repeats, releases and cancels, typed text, the wheel's turns and the composition's changes, each with the modifiers in force, in the order they happened, so two clicks within one update are two, a Backspace between two letters stays between them, and a commit and the composition after it keep their order. The composition is the IME's text not yet committed, whole each time, with its caret or selected range in UTF-8 bytes; keys the IME takes are withheld, from `platform_api->is_key_pressed` and the list alike, so the Enter that commits a composition submits nothing. Typed text and the composition as they stand are read from text input's api, `cog.text_input` (see text_input). See architecture.md.

On Android, `platform_api->gamepad_rumble` needs the `VIBRATE` permission in the game's manifest, as `platform_api->vibrate` does: without it, Android's refusal is logged once and no pad rumbles. See architecture.md.

On iOS, no key reads repeated, since UIKit repeats none, and a key's label is its US one until the key has gone down once with no modifier, since iOS tells no hardware layout. See architecture.md.

On iOS, pads are read from `cog_run`'s start, windowless or not. iOS tells of no pad that comes or goes while the app is in the background, so such a pad connects or disconnects, with its event, at the first update after the resume. See architecture.md.

```c
    // Keyboard.
    COG_THREADSAFE bool (*is_key_down)(cog_key key);
    COG_THREADSAFE bool (*is_key_pressed)(cog_key key);
    COG_THREADSAFE bool (*is_key_released)(cog_key key);
    COG_THREADSAFE bool (*is_key_repeated)(cog_key key);   // the system repeated the held key since the previous update; a repeat is never a press
    COG_THREADSAFE const char *(*key_get_label)(cog_key key);   // UTF-8 label in the current layout, or the US name, such as "F1", of a key typing nothing; valid until the next update

    // Mouse.
    COG_THREADSAFE bool (*is_mouse_button_down)(cog_mouse_button button);
    COG_THREADSAFE bool (*is_mouse_button_pressed)(cog_mouse_button button);
    COG_THREADSAFE bool (*is_mouse_button_released)(cog_mouse_button button);
    COG_THREADSAFE cog_vec2 (*get_mouse_position)(void);
    COG_THREADSAFE cog_vec2 (*get_mouse_delta)(void);   // movement since the previous update; works while the cursor is locked
    COG_THREADSAFE cog_vec2 (*get_mouse_wheel)(void);   // notches since the previous update; +Y = away from the user, +X = right

    // Touch.
    COG_THREADSAFE const cog_touch *(*get_touches)(uint32_t *count);   // valid until the update returns
    COG_THREADSAFE void (*set_touch_drives_mouse)(bool enabled);   // default on: the first finger drives the mouse
    // The first finger is one that goes down while no other is down: it moves the mouse and holds the left button until
    // it lifts, and a finger down beside it never takes over. Turned off, a finger holding the left button lets it go.

    // Ordered input.
    COG_THREADSAFE const cog_input_event *(*get_input_events)(uint32_t *count);   // valid until the next update

    // Gamepads.
    COG_THREADSAFE bool (*is_gamepad_connected)(uint32_t slot);
    COG_THREADSAFE const char *(*gamepad_get_name)(uint32_t slot);   // device name; valid until the next update
    COG_THREADSAFE cog_gamepad_family (*gamepad_get_family)(uint32_t slot);   // whose button art to show, a best guess; it can change while the pad stays connected, so read it as you draw
    COG_THREADSAFE bool (*is_gamepad_button_down)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_pressed)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_released)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE float (*gamepad_get_axis)(uint32_t slot, cog_gamepad_axis axis);   // raw, no dead zone
    COG_THREADSAFE void (*gamepad_rumble)(uint32_t slot, float low, float high, float seconds);   // strengths clamped to 0..1, seconds below 0 read as 0; at the next frame; ignored by a pad without motors, as DirectInput's on Windows
    COG_THREADSAFE void (*on_gamepad_connect)(cog_gamepad_fn fn, void *payload);
```

### Platform info

```c
    // Platform info.
    COG_THREADSAFE cog_platform_info (*get_platform_info)(void);
```

### Device

On Android, `platform_api->vibrate` needs the `VIBRATE` permission in the game's manifest: without it, Android's refusal is logged once and nothing vibrates. See architecture.md.

```c
    // Device.
    COG_THREADSAFE void (*set_keep_awake)(bool awake);   // default true: the screen does not sleep while the game runs
    COG_THREADSAFE void (*vibrate)(float strength, float seconds);   // phone haptics; strength 0..1; nothing where unsupported
```

### Libraries

A library a plugin needs, such as a store's, loaded by its file's name, never a path: a name that is NULL, empty or holds `/`, `\` or `:` does nothing and sets the last error, as a NULL library or name does for `platform_api->library_get_symbol`. The same library in two registered folders, or two parts of one, is an error too. See Libraries loaded at run time in architecture.md.

```c
    // Libraries loaded at run time.
    // A library by its plain file name, such as "libsteam_api.so", from where cogtool puts it, then from the registered
    // folders' lib/; NULL, with every path tried logged, where it is not found, and always on the web and iOS, where
    // libraries are linked statically. Works in main() before cog_run too. Never unloaded.
    COG_THREADSAFE void *(*library_load)(const char *name);
    COG_THREADSAFE void *(*library_get_symbol)(void *library, const char *name);   // NULL, logging nothing, where it has none
```

### Tests

What a test's body, which `cog_test_run` calls (see Tests, at the end), drives the engine with, one frame at a time in place of `cog_run`'s loop (see Testing in architecture.md). Offscreen, the window's getters read the target as a focused window at scale 1, all of it safe, the display getters give 0, keys show their US labels, and an injected resize resizes the target. A resize or focus injected that changes nothing delivers no event. A suspend runs its last update at the next step; one injected while suspended, or a resume while running or before that step, is ignored. Every build of the libraries has these fields, so games may test their own code with them. On iOS `platform_api->quit` does nothing, so `platform_api->test_step` never returns false. On the web each step waits for the browser's next animation frame, and for the files and image decodes its background jobs ask for, so one the browser never answers hangs the test. It waits through JSPI, which Chrome and Edge have since 137, and in a browser without JSPI the first step traps. The calls that inject input, keys, text, a composition, the mouse, the wheel, touch and gamepads, work in a real game too, under `cog_run` (see Injected input, in Input in architecture.md): on the main thread while the loop runs, outside an update, failing otherwise. A press and a release with no update between them read pressed and released but not down, as a player's quick tap does, so what moves while a key is down needs an update or more between them. A gamepad is injected into a slot without one, by its number or, by `platform_api->test_gamepad_connect_free_slot`, at the struct's end, into the first free, and its buttons, axes and disconnection work on an injected one alone: the slot of a real pad fails, since its backend would go on taking it for connected. The rest are called from the test's body, on the thread `cog_test_run` calls it on, failing otherwise, except `platform_api->test_lose_device`, which works from any thread and under `cog_run` too, so a game can bind it to a debug key; it asks the registry's gfx, by its `lose_device`, and does nothing without gfx.

```c
    // Tests: cog_test_run's body drives the engine with these, in place of cog_run's loop.
    // One display frame: the injected events, every update due (waited for), a round of background jobs, render
    // and present, which draws what the updates left. Time advances by frame_time, and the updates due are those whose
    // slots fall within it. false once the engine has quit; the step whose update quit renders nothing.
    bool (*test_step)(void);

    COG_THREADSAFE void (*test_lose_device)(void);   // the device is lost at the next step, or the next frame under cog_run, as a real loss

    // Injected events: queued as if the system sent them; the next step's update sees them. No real gamepad is read.
    // Those of input, down to test_gamepad_axis, work under cog_run too, on the main thread while the loop runs, outside
    // an update: in the render callback or a plugin's lifetime. They mix with the player's, and the next update to run
    // sees them, paused or not.
    void (*test_key_down)(cog_key key);                        // of a key already down: the system's repeat
    void (*test_key_up)(cog_key key);
    void (*test_text)(const char *utf8);                       // typed text, as an IME commits it
    void (*test_composition)(const char *utf8, uint32_t start, uint32_t end);   // the IME's composition, whole, its caret or range in bytes; "" ends it
    void (*test_mouse_move)(cog_vec2 position);                // window pixels; the delta is the move from the last
    void (*test_mouse_button_down)(cog_mouse_button button);
    void (*test_mouse_button_up)(cog_mouse_button button);
    // A wheel's turn of a fraction of a notch on either axis is listed precise, as on a system that does not tell.
    void (*test_mouse_wheel)(cog_vec2 notches);                // +Y = away from the user, +X = right
    void (*test_touch_down)(uint64_t id, cog_vec2 position);
    void (*test_touch_move)(uint64_t id, cog_vec2 position);
    void (*test_touch_up)(uint64_t id);
    void (*test_gamepad_connect)(uint32_t slot, cog_gamepad_family family);   // into a slot without a pad: named "", without motors
    void (*test_gamepad_disconnect)(uint32_t slot);            // this and the three below: of an injected pad, not a real one
    void (*test_gamepad_button_down)(uint32_t slot, cog_gamepad_button button);
    void (*test_gamepad_button_up)(uint32_t slot, cog_gamepad_button button);
    void (*test_gamepad_axis)(uint32_t slot, cog_gamepad_axis axis, float value);
    void (*test_window_resize)(cog_size size);
    void (*test_window_focus)(bool focused);
    void (*test_window_close)(void);                           // the user asked to close it
    void (*test_window_minimize)(bool minimized);
    void (*test_window_scale)(float scale);
    void (*test_window_safe_area)(cog_rect area);
    void (*test_window_keyboard_area)(cog_rect area);
    void (*test_app_suspend)(void);
    void (*test_app_resume)(void);
    void (*test_app_low_memory)(void);
```

### What other plugins reach

What cog's gfx, audio, scene, ui and core take of platform, public so that a game's plugin in their place takes the same (architecture.md, Plugins: No privileged reaches): the main thread's queue, which resource uploads and whatever else belongs on the main thread go through; the loop's time, less the time spent suspended or paused, which scene's clocks advance by and ui's glides, carets and double clicks go by, and its frame count; the loop's clock, which goes on while the loop is paused and a test's steps replace; the window's size as the system last reported it, which the surface follows; the size check the window's setters make; recording an event, delivered with the system's in order at the start of the next update, as gfx's device loss is; the system log's output, which core's default log output writes through where the system keeps a log of its own; the check that a call runs in a test's body, which audio's `test_render` makes; and whether that test asked for no sound card, which audio asks as its mix starts.

```c
    // What other plugins reach of platform, as cog's gfx, audio, scene and ui do, so a plugin in their place does the
    // same. The main thread's queue: fn runs on the main thread, before the next render, after the work queued before
    // it, with a copy of size bytes from data, aligned for any C type, which lives until fn returns. It runs as the
    // next frame starts, or while this frame's updates run or once they have ended, whichever comes first: so what an
    // update queues may run beside the rest of that update, and touches nothing the update does without a lock. Work
    // queued before cog_run runs in its first frame, before the first update and render.
    COG_THREADSAFE void (*loop_queue)(void (*fn)(void *data), const void *data, size_t size);
    // The loop's clock less the time spent suspended or paused, each update of a step moving it by its length.
    COG_THREADSAFE double (*loop_time)(void);
    uint64_t (*loop_frames)(void);   // the main thread's: the frames, or cog_test_run's steps, begun so far
    COG_THREADSAFE double (*clock)(void);   // the loop's clock, in seconds: core_api->get_time, or the steps' time under cog_test_run
    cog_size (*window_reported_size)(void);   // the main thread's: the window's size as the system last reported it, not the snapshot's
    COG_THREADSAFE bool (*size_ok)(const char *call, cog_size size);   // whether both sides are above 0; if not, fails call
    // The main thread's: records an event, delivered with the system's in the order they were recorded: fn is called
    // with payload on the update's thread at the start of the next update, before the update callback.
    void (*event_record)(cog_event_fn fn, void *payload);
    // The system log's output: writes line, "LEVEL: message", to the system's own log, where it keeps one beside the
    // console: logcat in an Android app, in the console's place, which it returns true for; the unified log on iOS. False
    // where the console still gets the line, which core's default output then writes it to.
    COG_THREADSAFE bool (*log_write)(cog_log_level level, const char *line);
    // Whether call runs where the tests' calls but input's may, in cog_test_run's body, outside callbacks and jobs; if
    // not, fails call. Checked by what a plugin gives tests, as audio's test_render.
    bool (*test_body_ok)(const char *call);
    // Whether cog_test_run's desc asked for no_audio, from its start on; false under cog_run. What plays sound asks it
    // as the loop starts, and then opens no audio device.
    bool (*is_test_without_audio)(void);
```

### The loop's run

The loop itself, appended at the struct's end in 1.1.0. `cog_run` and `cog_test_run` stay plain exports, in this header and `cog/test.h`: each gets core and platform from the registry, ending the process where either is missing, the console saying why, and calls the registered platform's `run`, or `test_run` with its own arguments. So the loop is whichever platform the game composed, and a game's plugin wrapping platform sees `cog_run` or `cog_test_run` arrive and passes it on to the one it wraps, as with any other field. The types they take are `cog/test.h`'s, which this header declares too.

```c
    // The loop: cog_run calls run, and cog_test_run test_run with its arguments, so the loop is the registered
    // platform's, and a plugin wrapping them sees each arrive. cog_run and cog_test_run call these; a game does not.
    void (*run)(void);
    int (*test_run)(const cog_test_desc *desc, cog_test_fn body, void *payload);
```

### The loop paused and stepped

The loop's updates stopped, run a few at a time and let go on, by a game or by an agent, appended at the struct's end in 2.1.0, as is a test's call that connects a gamepad (see Tests). See Pausing and stepping, in Main loop in architecture.md. While paused, `platform_api->loop_time` stands still, and each update of a step moves it by exactly one update's length, 1 / the update rate, whatever the frame took; `platform_api->clock` and `core_api->get_time` go on, so a game that is to be paused moves by its updates or by `platform_api->loop_time`, and what it moves by the wall clock is not stopped. Input is kept for the next update that runs, so a key can pause the loop but can neither step nor resume it: a game does that from what still runs, as its render callback, a window event's callback, a plugin's `frame` or another thread. A pause asked while a step runs leaves the step to end. A suspend leaves the loop paused, and calls `platform_api->on_app_suspend` but no update callback.

```c
    // The loop paused: its updates stop, and nothing else does, so the window, drawing, loading and the plugins'
    // lifetimes go on, and the window's and the app's events are still delivered. Asked while an update runs, it holds
    // once that one ends. Each pause and each resume logs a line; one of a loop paused already, or running, does nothing.
    COG_THREADSAFE void (*loop_pause)(void);
    // Pauses a loop that runs, then has updates run, one a frame drawn, added to those left of a step before, the loop
    // paused still after them; with no update callback there is none to run, so it is over at once.
    COG_THREADSAFE void (*loop_step)(uint32_t updates);
    COG_THREADSAFE void (*loop_resume)(void);   // drops what is left of a step; no update is owed for the time paused
    COG_THREADSAFE bool (*is_loop_paused)(void);   // true while a step runs too
    COG_THREADSAFE uint32_t (*loop_get_steps_left)(void);   // the updates of a step not yet begun; 0 once the last has
    COG_THREADSAFE bool (*has_update_callback)(void);   // whether on_update gave one; with none no update runs, so none is waited for

    // An injected gamepad, called where test_gamepad_connect may be, into the first slot without a pad: that slot, or
    // COG_GAMEPAD_COUNT where each has one.
    uint32_t (*test_gamepad_connect_free_slot)(cog_gamepad_family family);
} cog_platform_api;
```

### Its name, version and getter

Its name, version and getter, `cog_run`, and its plugins' register functions, each registering text input's api too, builtin's, which `cog_plugin_register_builtins` calls after core's, and headless's, called in builtin's place (see Headless in architecture.md); and the register function of its tools for an agent. `cog_platform_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_PLATFORM_API         "cog.platform"
#define COG_PLATFORM_API_VERSION COG_VERSION_NUM(2, 1, 0)

const cog_platform_api *cog_platform_api_get(void);   // the registered platform at this header's version, or NULL

// Calls the registered platform's run; without core or platform registered, ends the process saying why. If the engine
// cannot start or go on (no GPU device, no window), it logs the error and exits the process with code 1.
void cog_run(void);   // called once from the game's main(), after the composition; see architecture.md

// Registers platform's plugin, which cog_plugin_register_builtins does after core's: cog's platform, under
// COG_PLATFORM_API, its files, under COG_FS_API, its language, under COG_LOCALE_API, its links, under COG_BROWSER_API,
// and its text input, under COG_TEXT_INPUT_API, each in the place of whatever is there. Requires core.
void cog_platform_builtin_register(void);

// Registers headless platform's plugin, called in the builtin's place, never after it, and under the same names: a
// platform that has no window system, for a server, a tool or a test with none. Its window is virtual, 1280×720 until
// set, and its frames render into gfx's offscreen target; its input is only what is injected, by a test or by an agent;
// its files, platform info and language are the machine's own; its links open nothing. On desktop, under cog_run,
// SIGINT, SIGTERM and the Windows console's close do what a window's close button does: on_window_close's callback, or
// a quit. Each of cog_run's frames runs one update, so on the web a rate above the display's slows the game down; in
// single-thread mode a background budget above 0 bounds no frame. Requires core.
void cog_platform_headless_register(void);

// Registers platform's tools for an agent, which pause the loop, step it and resume it, send input and tell what is
// held: platform_pause, platform_step, platform_resume, platform_input and platform_input_state (see MCP in
// architecture.md). Called before cog_run, after cog_mcp_builtin_register, without which it ends the process with a
// fatal log. cog_plugin_register_builtin_mcp_tools calls it where platform is registered.
void cog_platform_mcp_register(void);
```

**Requires:** core. **Uses if present:** gfx and scene, which `cog_run` and `cog_test_run` reach through the registry, each by what its section's What `cog_run` calls gives: without gfx they run with no window opening, but for headless's virtual one, and nothing rendered, and a windowed `cog_test_run` runs offscreen; without scene the default render draws nothing and there are no debug shapes. `cog_run` and `cog_test_run` require core and platform, and stop at once where either is missing: without core, a line on the console names it; without platform, a fatal log. `cog_platform_mcp_register`, and nothing else of platform's, requires MCP.

## fs

The api's header, in `cog/plugins/fs.h`, which includes `cog/core.h`.

File systems, their mounts and the files read, listed and written through them. fs is an api, `cog_fs_api`, got as `fs_api` from the registry by `cog_fs_api_get()`, its fields named in this section by that pointer, `fs_api->read`. A call's log lines name it by its field, as `fs_api->read: ...`. Platform's plugins implement it, builtin's and headless's, whose register functions are in `cog/plugins/platform.h`. Every other module reaches it through the registry, core's resources and gfx's includes among them, so a wrapper of fs sees what they read. See architecture.md, Files and Plugins.

### Its types and constants

Outside the struct.

```c
// File systems
typedef struct cog_fs         { uint64_t id; } cog_fs;      // read-only
typedef struct cog_fs_rw      { uint64_t id; } cog_fs_rw;   // read-write
typedef struct cog_fs_request { uint64_t id; } cog_fs_request;

typedef enum cog_fs_result { COG_FS_OK, COG_FS_NOT_FOUND, COG_FS_ERROR } cog_fs_result;

typedef struct cog_fs_entry {
    const char *name;      // for list: the name inside the directory; for stat: NULL
    bool        is_directory;
    uint64_t    size;      // bytes; 0 for directories
} cog_fs_entry;

// Callbacks of a game-provided file system. Each operation is started by the engine and finished by the
// backend calling the matching complete_* function, at once or later, from any thread. The path it is given
// stays valid until then.
typedef struct cog_fs_reader {
    COG_THREADSAFE void (*read)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*stat)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*list)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*release)(void *payload, cog_fs_request request);   // frees data handed over by a read; may be NULL
                   void (*destroy)(void *payload);                           // called once no request is pending; may be NULL
} cog_fs_reader;

typedef struct cog_fs_writer {
    cog_fs_reader reader;
    COG_THREADSAFE void (*write)(void *payload, cog_fs_request request, const char *path, cog_bytes data);   // data valid until completed
    COG_THREADSAFE void (*remove)(void *payload, cog_fs_request request, const char *path);
} cog_fs_writer;

// Files
typedef struct cog_file { uint64_t id; } cog_file;

typedef enum cog_file_state { COG_FILE_PENDING, COG_FILE_READY, COG_FILE_NOT_FOUND, COG_FILE_FAILED } cog_file_state;

// resource_read's callback: see resource_read.
typedef COG_THREADSAFE void (*cog_resource_read_fn)(void *payload, cog_resource res, cog_file_state state, cog_bytes data);
```

### File systems

A file system is created read-only or read-write, either built in or provided by the game as a set of callbacks, and then mounted at a path with a priority. Suspending and quitting wait for pending writes and removes, so a game's writer completes them through its own work, such as a background job, never by waiting for a later update or frame. See architecture.md.

On Android, an app's read-only disk reads its APK's assets, and its read-write disk writes into its internal storage. A plain executable, such as a test run through `adb shell`, has neither, so both disks are rooted at its own folder.

```c
typedef struct cog_fs_api {
    // File systems: a game-provided one's backend completes each operation.
    COG_THREADSAFE void (*complete_read)(cog_fs_request request, cog_fs_result result, cog_bytes data);   // data valid until released
    COG_THREADSAFE void (*complete_stat)(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
    COG_THREADSAFE void (*complete_list)(cog_fs_request request, cog_fs_result result,
        const cog_fs_entry *entries, uint32_t count);   // copied by the engine
    COG_THREADSAFE void (*complete)(cog_fs_request request, cog_fs_result result);   // write and remove

    // Read-only file systems. Destroying one unmounts it; it is freed once no request is pending.
    COG_THREADSAFE cog_fs (*create_disk)(const char *root);   // native: a folder; web: HTTP from a base URL, fetching each read; cannot list
    COG_THREADSAFE cog_fs (*create_memory)(cog_bytes pack);   // a pack file in memory; must stay valid until destroyed; 0 if malformed
    // A pack file, found through the file space on the first operation, past every pack file system, when its table is read.
    // Natively, a pack on a disk of cog's is never in memory whole: each read takes its file from the disk, a copy held until
    // closed, and fails once the pack is changed, replaced or removed. On the web, and in a game's own file system, the pack
    // is held in memory until destroyed. To hold one in memory everywhere, read it with read and give create_memory its bytes,
    // and close that read once the file system is destroyed.
    COG_THREADSAFE cog_fs (*create_pack)(const char *path);
    COG_THREADSAFE cog_fs (*create)(const cog_fs_reader *reader, void *payload);   // the struct is copied
    COG_THREADSAFE void (*destroy)(cog_fs fs);

    // Read-write file systems
    // root is relative to the app's user data folder; NULL app_name means "cog-engine". Web: an IndexedDB database named after the app.
    COG_THREADSAFE cog_fs_rw (*rw_create_disk)(const char *app_name, const char *root);
    // A disk root that is absolute or contains .., or an app name that is empty or contains / or .., makes its create return 0,
    // with the reason in core_api->get_last_error; on Windows, so does either holding \ or :, a separator and a drive there.
    COG_THREADSAFE cog_fs_rw (*rw_create)(const cog_fs_writer *writer, void *payload);   // the struct is copied
    COG_THREADSAFE void (*rw_destroy)(cog_fs_rw fs);

    // Mounting. A file system is mounted at most once; mounting it again moves it.
    // Higher priority is asked first; with equal priority, the later mount is asked first.
    COG_THREADSAFE void (*mount_read_only)(cog_fs fs, const char *mount_path, int32_t priority);
    COG_THREADSAFE cog_fs (*get_default)(void);   // the read-only disk cog mounts at the root at start, priority 0; unmount it for another layout
    COG_THREADSAFE void (*mount_read_write)(cog_fs_rw fs, const char *mount_path, int32_t priority);   // also readable
    COG_THREADSAFE void (*unmount)(cog_fs fs);
    COG_THREADSAFE void (*rw_unmount)(cog_fs_rw fs);
```

### Files

Every operation is asynchronous, because on web reads go through `fetch` and custom backends may be remote. A job item starts an operation, returns false, and polls on later calls.

A list is ready, sorted by name, when any matching mount lists the directory or a mount path lies beneath it; not found when every mount answers so; failed otherwise, a failing mount left out while another lists it. Closing a pending write or remove abandons its result, not the change, which its file system still completes.

```c
    // One file space made of all mounts. Paths include mount paths, e.g. "saves/slot1.bin". Below every mount lie the
    // res files of the folders cog_plugin_register_files was given, where one in two folders fails its read and stat.
    COG_THREADSAFE cog_file (*read)(const char *path);   // first mount that has the file
    COG_THREADSAFE cog_file (*stat)(const char *path);   // first mount that has the path
    COG_THREADSAFE cog_file (*list)(const char *path);   // merged from all matching mounts
    COG_THREADSAFE cog_file (*write)(const char *path, cog_bytes data);   // data is copied; first matching read-write mount
    COG_THREADSAFE cog_file (*remove)(const char *path);   // first matching read-write mount
    // A path that is absolute or contains .. makes any of them return 0, with the reason in core_api->get_last_error.
    // Paths are UTF-8. On Windows, a disk file system fails a path holding \ or :, logging why.

    COG_THREADSAFE cog_file_state (*poll)(cog_file file);   // file 0 reads COG_FILE_FAILED

    // Inside a loader: reads a file through the file space for res's id. fn runs as a background job item, as the loader
    // does, and gets the bytes, valid until fn and all the reads, waits and pieces begun in it have ended, or the NOT_FOUND
    // or FAILED state, and does the rest; the reads it starts and the ids it gets count for the id too. Unloading the id
    // while the read is pending closes it, and fn is not called. Outside res's id's loader, its callbacks and its pieces,
    // or with a path that is absolute or contains .., it does nothing and sets the last error. A loader waits for other
    // resources with core_api->resources_wait.
    COG_THREADSAFE void (*resource_read)(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload);

    // Results, valid once READY, until closed
    COG_THREADSAFE cog_bytes (*get_data)(cog_file file);   // after a read
    COG_THREADSAFE cog_fs_entry (*get_info)(cog_file file);   // after a stat
    COG_THREADSAFE const cog_fs_entry *(*get_entries)(cog_file file, uint32_t *count);   // after a list

    COG_THREADSAFE void (*close)(cog_file file);   // releases the results, or abandons a pending operation
```

### What other plugins reach

The file space's path validation, public so that a plugin in the place of one of cog's takes the same: core checks a resource's id and a loader's read with it.

```c
    // Path validation: why path, not NULL, names no file or mount, absolute or holding "..", or NULL where it may.
    COG_THREADSAFE const char *(*get_path_problem)(const char *path);
    COG_THREADSAFE bool (*check_path)(const char *call, const char *path);   // fails call with the reason, or for NULL, where not
} cog_fs_api;
```

### Its name, version and getter

Its name, version and getter. `cog_fs_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_FS_API         "cog.fs"
#define COG_FS_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_fs_api *cog_fs_api_get(void);   // the registered files at this header's version, or NULL
```

**Requires:** core.

## locale

The api's header, in `cog/plugins/locale.h`, which includes `cog/plugin.h`.

The player's language. locale is an api, `cog_locale_api`, got as `locale_api` from the registry by `cog_locale_api_get()`, which platform's plugins, builtin and headless, implement with the first of the languages the system's user prefers, and a store's plugin takes the place of with the one the player picked in the store. It works from any thread, and in `main()` after the composition, before `cog_run`. See architecture.md, Platform info and device.

```c
typedef struct cog_locale_api {
    COG_THREADSAFE const char *(*get_language)(void);   // a tag such as "pt-BR", "" for none; valid until the process ends
} cog_locale_api;
```

Its name, version and getter. platform's register functions register it. `cog_locale_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_LOCALE_API         "cog.locale"
#define COG_LOCALE_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_locale_api *cog_locale_api_get(void);   // the registered locale at this header's version, or NULL
```

**Requires:** core. **Uses if present:** none.

## browser

The api's header, in `cog/plugins/browser.h`, which includes `cog/plugin.h`.

Links. browser is an api, `cog_browser_api`, got as `browser_api` from the registry by `cog_browser_api_get()`, which platform's plugins, builtin and headless, implement, builtin with the system's browser and headless opening nothing, and a store's plugin takes the place of with its overlay's. platform's opens the same browser with `COG_BROWSER_EXTERNAL` as without. It works from any thread, the URL opened on the main thread at the next frame; a URL that is NULL, empty or without a scheme, or a flag that is none of `COG_BROWSER_*`, does nothing and sets the last error. A call's log lines name it by its field, as `browser_api->open_url: ...`. See architecture.md, Platform info and device.

```c
#define COG_BROWSER_EXTERNAL (1u << 0)   // the system's browser, where a store's would open

typedef struct cog_browser_api {
    // url with its scheme ("https:"); flags 0 or COG_BROWSER_*. On web a new tab, of the last url
    // asked: at once within half a second of a click or key press, as in the update that hears of it, else at the next.
    COG_THREADSAFE void (*open_url)(const char *url, uint32_t flags);
} cog_browser_api;
```

Its name, version and getter. platform's register functions register it. `cog_browser_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_BROWSER_API         "cog.browser"
#define COG_BROWSER_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_browser_api *cog_browser_api_get(void);   // the registered browser at this header's version, or NULL
```

**Requires:** core. **Uses if present:** none.

## text_input

The api's header, in `cog/plugins/text_input.h`, which includes `cog/core.h` and `cog/math.h`.

Typed text, an IME's composition and the on-screen keyboard, for a text field. text_input is an api, `cog_text_input_api`, got as `text_input_api` from the registry by `cog_text_input_api_get()`, its fields named in this section by that pointer, `text_input_api->set_text_input`. A call's log lines name it by its field, as `text_input_api->set_text_input: ...`. Platform's plugins, builtin and headless, implement it beside platform's own api, so it has no register function of its own, and a store's plugin or a game's may wrap it alone: ui calls it for its fields through the registry, so the wrapper sees each request and passes it on. See architecture.md, Input and Plugins.

### Its types and constants

Outside the struct.

```c
// Text input's kinds: each chooses the on-screen keyboard and what the IME offers, where the system has kinds
typedef enum cog_text_input {
    COG_TEXT_INPUT_OFF,
    COG_TEXT_INPUT_TEXT, COG_TEXT_INPUT_NUMBER, COG_TEXT_INPUT_DECIMAL, COG_TEXT_INPUT_EMAIL, COG_TEXT_INPUT_URL,
    COG_TEXT_INPUT_PASSWORD
} cog_text_input;

// The composition: the text an IME is composing and has not committed, whole, as it stands when the update starts
typedef struct cog_text_composition {
    const char *text;           // UTF-8, terminated; "" for none; valid until the update returns
    uint32_t selection_start;   // the caret, or the selected range, in bytes into text; equal for a caret
    uint32_t selection_end;
} cog_text_composition;
```

### Its calls

The getters read the snapshot taken when each update starts. The composition is the IME's text not yet committed, whole each time, with its caret or selected range in UTF-8 bytes; typed text and the composition's changes are also in the ordered events `platform_api->get_input_events` lists. Text input turned on or off, or to another kind, takes effect at the next frame, and turning it off commits a composition rather than dropping it: its text comes as typed text, in that update or a later one. `text_input_api->set_text_input_area` is recorded as the window's setters are and sent on at the next frame only where it changed; each system places its own candidates by it. The on-screen keyboard's area is the part of the window the keyboard covers, which the safe area never leaves out: empty while it is hidden, where there is none, and on macOS and Linux, which tell none. On Windows it is read through WinRT, so the main thread is made a single-threaded COM apartment while the window is open, unless the game initialised COM there first. See architecture.md.

On iOS, the on-screen keyboard offers cog's text field every keyboard and language but no suggestions or autocorrection, and an input method's marked text is the composition. See architecture.md.

```c
typedef struct cog_text_input_api {
    COG_THREADSAFE void (*set_text_input)(cog_text_input kind);   // default off; on enables the IME, shows the on-screen keyboard; the kind it has asks for the keyboard again
    COG_THREADSAFE void (*set_text_input_area)(cog_rect area, float caret_x);   // window pixels: the field's line, the caret in from its left; places the candidates
    COG_THREADSAFE const char *(*get_text_input)(void);   // UTF-8 typed since the previous update, without control keys; valid until the update returns
    COG_THREADSAFE cog_text_composition (*get_text_composition)(void);
    COG_THREADSAFE cog_rect (*get_keyboard_area)(void);   // window pixels the on-screen keyboard covers; empty where none shows
} cog_text_input_api;
```

### Its name, version and getter

`cog_text_input_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_TEXT_INPUT_API         "cog.text_input"
#define COG_TEXT_INPUT_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_text_input_api *cog_text_input_api_get(void);   // the registered text input at this header's version, or NULL
```

**Requires:** core, and the platform that registers it. **Uses if present:** none.

## gfx

The api's header, in `cog/plugins/gfx.h`, which includes `cog/core.h`, `cog/math.h` and `cog/plugins/platform.h`.

Handle-based GPU layer over `webgpu.h`. Resource functions are thread-safe and queued, and GPU resources created before the window opens read PENDING until it, and with it the device, exists, as does an id holding one; in a windowless run they never become ready. Every create function takes the handle it creates into first: an id's, or one from `core_api->new_resource_id` for an unmanaged resource (see core, Resources). Drawing functions are valid only inside the render callback, on the main thread, and go straight into WebGPU's command encoder; elsewhere they do nothing and set the last error. Zero-initialised fields in a desc mean the default. The device has WebGPU's default limits, each held to what the adapter has, so a shader or pipeline past one, such as a ninth storage buffer in a stage, fails, its reason logged. See architecture.md. gfx is an api, `cog_gfx_api`, got as `gfx_api` from the registry by `cog_gfx_api_get()`, its fields named in this section by that pointer, `gfx_api->texture_create`. A call's log lines name it by its field, as `gfx_api->texture_create: ...`. Every other module reaches gfx through the registry, its loaders included, so a wrapper of gfx sees what scene and ui ask of it and what the files of its types load into. See architecture.md, Plugins.

### Its types and constants

Outside the struct, by area.

```c
// Handles and formats
typedef struct cog_gfx_buffer   { uint64_t id; } cog_gfx_buffer;
typedef struct cog_gfx_texture  { uint64_t id; } cog_gfx_texture;
typedef struct cog_gfx_sampler  { uint64_t id; } cog_gfx_sampler;
typedef struct cog_gfx_shader   { uint64_t id; } cog_gfx_shader;
typedef struct cog_gfx_pipeline { uint64_t id; } cog_gfx_pipeline;

typedef enum cog_gfx_format {
    COG_GFX_FORMAT_NONE,
    COG_GFX_FORMAT_R8, COG_GFX_FORMAT_RG8, COG_GFX_FORMAT_RGBA8, COG_GFX_FORMAT_RGBA8_SRGB,
    COG_GFX_FORMAT_BGRA8, COG_GFX_FORMAT_BGRA8_SRGB, COG_GFX_FORMAT_RGB10A2,
    COG_GFX_FORMAT_R16F, COG_GFX_FORMAT_RG16F, COG_GFX_FORMAT_RGBA16F,
    COG_GFX_FORMAT_R32F, COG_GFX_FORMAT_RG32F, COG_GFX_FORMAT_RGBA32F, COG_GFX_FORMAT_R32U,
    COG_GFX_FORMAT_DEPTH16, COG_GFX_FORMAT_DEPTH32F, COG_GFX_FORMAT_DEPTH24_STENCIL8,
    COG_GFX_FORMAT_BC1, COG_GFX_FORMAT_BC1_SRGB, COG_GFX_FORMAT_BC4, COG_GFX_FORMAT_BC5,       // desktop
    COG_GFX_FORMAT_BC7, COG_GFX_FORMAT_BC7_SRGB,
    COG_GFX_FORMAT_ASTC_4X4, COG_GFX_FORMAT_ASTC_4X4_SRGB, COG_GFX_FORMAT_ASTC_6X6,            // mobile
    COG_GFX_FORMAT_ASTC_6X6_SRGB, COG_GFX_FORMAT_ASTC_8X8, COG_GFX_FORMAT_ASTC_8X8_SRGB,
} cog_gfx_format;

// Buffers
#define COG_GFX_BUFFER_ALL      0u          // every usage below the device has
#define COG_GFX_BUFFER_VERTEX   (1u << 0)
#define COG_GFX_BUFFER_INDEX    (1u << 1)
#define COG_GFX_BUFFER_UNIFORM  (1u << 2)
#define COG_GFX_BUFFER_STORAGE  (1u << 3)   // read-only or, in compute, read-write; decided by the WGSL declaration
#define COG_GFX_BUFFER_INDIRECT (1u << 4)   // draw and dispatch arguments, usually written by compute

// Textures
typedef enum cog_gfx_texture_type {
    COG_GFX_TEXTURE_2D, COG_GFX_TEXTURE_2D_ARRAY, COG_GFX_TEXTURE_CUBE, COG_GFX_TEXTURE_3D
} cog_gfx_texture_type;

#define COG_GFX_ALL_MIPS UINT32_MAX

typedef struct cog_gfx_texture_desc {
    cog_gfx_texture_type type;
    cog_gfx_format       format;
    cog_size             size;            // {0, 0}: follows the screen size (render targets only)
    float                screen_scale;    // for screen-sized textures; 0 = 1
    uint32_t             layers;          // array layers or 3D depth; 0 = 1; cube: 0 or 6, faces +X, -X, +Y, -Y, +Z, -Z
    uint32_t             mips;            // 0 = 1; COG_GFX_ALL_MIPS = full chain
    uint32_t             samples;         // 0 = 1; 4 = MSAA
    bool                 render_target;
    bool                 storage;         // writable from compute shaders
    cog_bytes            data;            // mip 0 of every layer, tightly packed, copied; optional; none for DEPTH32F, DEPTH24_STENCIL8 or MSAA
} cog_gfx_texture_desc;

typedef struct cog_gfx_texture_region {
    uint32_t mip, layer;   // layer: an array layer, a cube face or a 3D slice
    int32_t  x, y;
    cog_size size;   // {0, 0} = the whole mip level; compressed: whole blocks of its format, 4, 6 or 8 pixels a side
} cog_gfx_texture_region;

// Samplers
typedef enum cog_gfx_filter  { COG_GFX_FILTER_LINEAR, COG_GFX_FILTER_NEAREST } cog_gfx_filter;
typedef enum cog_gfx_address { COG_GFX_ADDRESS_REPEAT, COG_GFX_ADDRESS_CLAMP, COG_GFX_ADDRESS_MIRROR } cog_gfx_address;
typedef enum cog_gfx_compare {
    COG_GFX_COMPARE_DEFAULT, COG_GFX_COMPARE_NEVER, COG_GFX_COMPARE_LESS, COG_GFX_COMPARE_LESS_EQUAL,
    COG_GFX_COMPARE_EQUAL, COG_GFX_COMPARE_GREATER, COG_GFX_COMPARE_GREATER_EQUAL,
    COG_GFX_COMPARE_NOT_EQUAL, COG_GFX_COMPARE_ALWAYS,
} cog_gfx_compare;

typedef struct cog_gfx_sampler_desc {
    cog_gfx_filter  filter;        // magnification and minification
    cog_gfx_filter  mip_filter;
    cog_gfx_address address;       // u, v and w
    cog_gfx_compare compare;       // DEFAULT = none; set for shadow-map comparison samplers
    uint32_t        anisotropy;    // 0 or 1 = off; above 1 needs filter and mip_filter LINEAR
} cog_gfx_sampler_desc;

// Atlases
typedef struct cog_gfx_atlas  { uint64_t id; } cog_gfx_atlas;    // a resource
typedef struct cog_gfx_sprite { uint64_t id; } cog_gfx_sprite;   // an image in an atlas

typedef struct cog_gfx_atlas_desc {
    cog_gfx_format format;      // uncompressed: R8 (SDF, masks), RG8, RGBA8, RGBA8_SRGB, RGBA16F...
    cog_gfx_filter filter;      // how its sprites are sampled: LINEAR, or NEAREST for pixel art
    uint32_t       page_size;   // square pages, pixels; 0 = 2048; at most 8192
    uint32_t       mips;        // 0 = 1 (none); up to a page's full chain, a color format's but R32U's; N aligns
                                // sprites to 2^(N-1) pixels so no level bleeds, mips regenerated once a frame
    uint32_t       padding;     // pixels around each sprite, filled from its edges; at least what filtering and mips
                                // need, 1 and 2^(N-1); 0 = that
} cog_gfx_atlas_desc;

// An image file's as a texture, which its traits give too. NULL or all zero = defaults: an sRGB image, a full mip chain
typedef struct cog_gfx_image_desc {
    bool linear;    // it is data and not colour, such as a normal map: RGBA8, not RGBA8_SRGB, or a KTX2's format in its
                    // linear form, as BC4 and BC5 are always
    bool no_mips;   // mip 0 alone. Not read for a KTX2, whose own mips it has
} cog_gfx_image_desc;

// A prebaked atlas's. NULL or all zero = defaults: LINEAR, an sRGB image, no mips
typedef struct cog_gfx_atlas_image_desc {
    cog_gfx_filter filter;   // how its sprites are sampled: LINEAR, or NEAREST for pixel art
    bool           linear;   // the image is RGBA8, not RGBA8_SRGB, as cog_gfx_image_desc's linear says
    uint32_t       mips;     // what cog generates, mip 0 counted: 0 = 1 (none); COG_GFX_ALL_MIPS = full chain; more than
                             // the image's full chain fails the atlas. Not read for a KTX2, whose own mips it has. The
                             // sheet pads its sprites for N by 2^(N-1)
} cog_gfx_atlas_image_desc;

#define COG_GFX_SPRITE_NONE 0u
#define COG_GFX_SPRITE_WRAP (1u << 0)   // repeats seamlessly: its padding is filled from the opposite edges; a 9-slice
                                        // one repeats only its edges and centre, between its corners

// Which the traits of its image's file give too. NULL or all zero = defaults: no flags, pivot at the center, no 9-slice,
// its image's own size
typedef struct cog_gfx_sprite_desc {
    uint32_t   flags;        // COG_GFX_SPRITE_*
    cog_vec2   pivot;        // from the center, in sprite sizes, +Y up: (0, -0.5) = bottom center
    cog_insets nine_slice;   // design pixels from each edge that keep their size when stretched, shrunk alike to meet
                             // when drawn smaller than both together; all 0 = none
    float      scale;        // how many times its image's own pixels it draws at, 2 for art shrunk to half, which gives
                             // its design size; 0 = 1
} cog_gfx_sprite_desc;

// Makes a sprite's pixels from its decoded image: rgba, RGBA8, rows from the top, tightly packed, straight alpha, valid
// for the call. Gives the pixels, tightly packed in the atlas's format, from core_api->alloc, which gfx frees, and their
// size, the sprite's; NULL fails the sprite. Called in a background job item, so on any thread, and again by a reload.
typedef void *(*cog_gfx_image_transform_fn)(void *payload, const uint8_t *rgba, cog_size size, cog_size *out_size);

typedef struct cog_gfx_sprite_info {
    cog_gfx_atlas       atlas;
    uint32_t            layer;   // page
    cog_rect            uv;      // 0..1 within the page
    cog_size            size;    // its image's own pixels, which sprite_update takes; 0 until an image is decoded
    cog_size            design_size;   // the size it draws at where none is given, for laying out and drawing: size × its
                                 // desc's scale, each side rounded to a whole pixel, at least 1; 0 while size is
    cog_gfx_sprite_desc desc;    // as given
} cog_gfx_sprite_info;

// Fonts
typedef struct cog_gfx_font { uint64_t id; } cog_gfx_font;   // a resource

typedef enum cog_gfx_font_rendering {
    COG_GFX_FONT_SDF,      // distance field: sharp at any drawn size, cheap outlines
    COG_GFX_FONT_BITMAP,   // antialiased coverage: sharpest when drawn at raster_size
    COG_GFX_FONT_PIXEL,    // hard edges and nearest filtering: pixel fonts, crisp at whole multiples of raster_size
} cog_gfx_font_rendering;

typedef struct cog_gfx_font_desc {
    cog_gfx_font_rendering rendering;     // default SDF
    float                  raster_size;   // em size in pixels glyphs are rasterized at; 0 = 48 for SDF, 16 otherwise
    float                  max_outline;   // SDF: widest outline, in ems, which sets the field's spread; 0 = 1/8
} cog_gfx_font_desc;                      // NULL or zero = defaults

typedef enum cog_gfx_text_align {
    COG_GFX_TEXT_ALIGN_LEFT,
    COG_GFX_TEXT_ALIGN_CENTER,
    COG_GFX_TEXT_ALIGN_RIGHT,
} cog_gfx_text_align;

typedef struct cog_gfx_text_style {
    float              size;             // em size, in the caller's units: world units for text entities
    float              max_width;        // wraps at spaces and beside Chinese and Japanese characters, and is the block's width; 0 = only at '\n'
    cog_gfx_text_align align;
    float              line_height;      // times the font's line height; 0 = 1
    float              letter_spacing;   // extra advance of each character, in ems
    cog_vec2           pivot;            // as for sprites: from the block's center, in block sizes, +Y up
    uint32_t           mask;             // a code point laid out for each character, a line break too, as for a
                                         // password, the real ones never looked up; carets and info keep the real
                                         // string; 0 = none
    bool               markup;           // the string holds markers: `\i{food}` shows the icon gfx_api->icon_register
                                         // named food, `\l{ja}` has the letters after it come from the font
                                         // gfx_api->font_register named ja, until another, `\l{}` or the end, `\_` is
                                         // a space no line breaks at, and `\\` one backslash, so a player's own words
                                         // go into it with each backslash doubled. Any other backslash shows as
                                         // written, as does an icon or a font that cannot be shown, logged once for
                                         // each string and reason. Leave it off for a text field's text, whose player
                                         // types them. A mask reads none
} cog_gfx_text_style;

typedef struct cog_gfx_font_metrics { float ascent, descent, line_height; } cog_gfx_font_metrics;   // in ems: ascent above the baseline and descent below it, both positive; line_height between baselines

typedef struct cog_gfx_text_glyph {
    cog_gfx_sprite sprite;        // 0 for spaces; an icon's own, whose info names its atlas, not the font's
    cog_rect       rect;          // in the block, in the units of size
    uint32_t       byte_offset;   // of its code point, into the text, or of the marker that shows it or starts its run
} cog_gfx_text_glyph;

// Laid-out text as a resource, usable without scene: string and style, copied, laid out by font as
// gfx_api->font_layout_text lays them out, on the main thread before the next render. PENDING while its font's id, or a
// run's, loads and until every glyph it needs, fallbacks' and its icons' sprites included, is uploaded; READY then. An
// update keeps the layout before, READY, until the new one is whole. Once its font has failed or gone it is FAILED, and
// logged; but one in an id's handle or a sub-id's, which would fail its id with it, is READY, the font logged once: it
// draws nothing and measures 0, and an update lays it out again if the font is there by then.
typedef struct cog_gfx_text { uint64_t id; } cog_gfx_text;   // a resource

// A text measured, as a sprite's size is the sprite's: at once, on any thread, from the string and style last asked
// for, not from the layout drawn, kept until either changes, or what its markers name. Its measures are in the units of
// its style's size and max_width, so a height is lines times line height times size, and 0 while its font loads or once
// it has failed.
typedef struct cog_gfx_text_info {
    cog_gfx_font       font;
    cog_gfx_text_style style;            // as last asked for
    cog_vec2           size;             // at its style: max_width wide when it wraps
    cog_vec2           unwrapped_size;   // the exact string's, broken only at '\n', whatever max_width
    float              word_width;       // its widest word, what lies between two places a line may break: the least it wraps to with no word broken
    float              baseline;         // its first baseline, down from its top
    uint64_t           revision;         // moves on each change of its string, its style or what its markers name, and on nothing else
    const char        *string;           // UTF-8, as last asked for; valid until its string changes or it is destroyed
} cog_gfx_text_info;

// Carets, on the layout a text draws, in its units, once READY, and all 0 before: they stand between its characters,
// each a code point with the combining marks (Mn) after it, or an icon, and at its end; a run's marker, `\l{ja}`, is part
// of the character after it. An offset inside a character stands for the character's start, and one past the end, or in
// a run's marker with no character after it, for the end. A caret is 0 wide, at the pen, as high as its line.
typedef struct cog_gfx_text_line {
    uint32_t first, last;   // its first and last caret places, the last before its line break, before its last space where it wraps at one, after its last character where it breaks with none, or at the text's end
    uint32_t index;         // from 0 at the top
} cog_gfx_text_line;

// Shaders
typedef struct cog_gfx_slot { uint32_t group, binding; } cog_gfx_slot;

// Pipelines
// Named as in WebGPU. UNORM/SNORM read as floats 0..1 / -1..1; UINT/SINT as u32/i32; FLOAT16 as f32.
// No 3-component 8- or 16-bit formats. Every value fits in a byte (see cog_mesh_layout).
typedef enum cog_gfx_vertex_format {
    COG_GFX_VERTEX_NONE,
    COG_GFX_VERTEX_FLOAT32,   COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X4,
    COG_GFX_VERTEX_FLOAT16X2, COG_GFX_VERTEX_FLOAT16X4,
    COG_GFX_VERTEX_UNORM8X2,  COG_GFX_VERTEX_UNORM8X4,  COG_GFX_VERTEX_SNORM8X2,  COG_GFX_VERTEX_SNORM8X4,
    COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_UNORM16X4, COG_GFX_VERTEX_SNORM16X2, COG_GFX_VERTEX_SNORM16X4,
    COG_GFX_VERTEX_UINT8X2,   COG_GFX_VERTEX_UINT8X4,   COG_GFX_VERTEX_SINT8X2,   COG_GFX_VERTEX_SINT8X4,
    COG_GFX_VERTEX_UINT16X2,  COG_GFX_VERTEX_UINT16X4,  COG_GFX_VERTEX_SINT16X2,  COG_GFX_VERTEX_SINT16X4,
    COG_GFX_VERTEX_UINT32,    COG_GFX_VERTEX_UINT32X2,  COG_GFX_VERTEX_UINT32X3,  COG_GFX_VERTEX_UINT32X4,
    COG_GFX_VERTEX_SINT32,    COG_GFX_VERTEX_SINT32X2,  COG_GFX_VERTEX_SINT32X3,  COG_GFX_VERTEX_SINT32X4,
    COG_GFX_VERTEX_UNORM10_10_10_2,
} cog_gfx_vertex_format;

typedef struct cog_gfx_vertex_attribute {
    uint32_t              location;   // @location in the shader, below 16; each used once in a pipeline
    cog_gfx_vertex_format format;     // NONE ends the list
    uint32_t              offset;
} cog_gfx_vertex_attribute;

typedef struct cog_gfx_vertex_layout {
    uint32_t            stride;        // 0 = buffer slot unused; a multiple of 4 holding every attribute
    bool                per_instance;
    bool                per_draw;      // every vertex and instance reads the buffer's first element, of stride bytes; not with per_instance
    cog_gfx_vertex_attribute attributes[8];
} cog_gfx_vertex_layout;

typedef enum cog_gfx_primitive {
    COG_GFX_TRIANGLES, COG_GFX_TRIANGLE_STRIP, COG_GFX_LINES, COG_GFX_LINE_STRIP, COG_GFX_POINTS
} cog_gfx_primitive;

typedef enum cog_gfx_cull  { COG_GFX_CULL_NONE, COG_GFX_CULL_BACK, COG_GFX_CULL_FRONT } cog_gfx_cull;

// Colour: ALPHA src·α + dst·(1−α); PREMULTIPLIED src + dst·(1−α); ADD src·α + dst; MULTIPLY src·dst.
// Alpha: α + dst·(1−α) for ALPHA and PREMULTIPLIED; the target's own for ADD and MULTIPLY.
typedef enum cog_gfx_blend {
    COG_GFX_BLEND_NONE, COG_GFX_BLEND_ALPHA, COG_GFX_BLEND_PREMULTIPLIED, COG_GFX_BLEND_ADD, COG_GFX_BLEND_MULTIPLY
} cog_gfx_blend;

typedef struct cog_gfx_pipeline_desc {
    cog_gfx_shader        shader;
    const char           *vertex;          // entry points, copied
    const char           *fragment;        // NULL = depth only, e.g. shadow maps; colour targets given are left as they are
    const char           *compute;         // set = a compute pipeline; vertex, fragment and everything below are ignored
    cog_gfx_vertex_layout buffers[4];      // per vertex buffer slot
    cog_gfx_primitive     primitive;
    cog_gfx_cull          cull;
    bool                  front_clockwise; // true = faces wound clockwise are in front, as a mirrored mesh's are; false = counter-clockwise
    cog_gfx_format        color[4];        // target formats; NONE = unused; at least one, or a depth
    cog_gfx_blend         blend[4];        // an R32U target takes only NONE
    cog_gfx_format        depth;           // NONE = no depth
    cog_gfx_compare       depth_compare;   // DEFAULT = LESS
    bool                  depth_write;
    float                 depth_bias, depth_bias_slope;   // triangles only
    uint32_t              samples;         // 0 = 1; 1 or 4; must match the targets
} cog_gfx_pipeline_desc;

// Passes
typedef struct cog_gfx_attachment {
    cog_gfx_texture texture;   // a render-target texture, or the render callback's target
    uint32_t        mip;
    uint32_t        layer;     // array layer, cube face (+X, -X, +Y, -Y, +Z, -Z) or 3D slice
    cog_gfx_texture resolve;   // MSAA: texture to resolve into, at mip and layer; 0 = none
    bool            keep;      // false: clear first; true: keep the contents
    cog_vec4        clear;     // clear color; for depth, clear.x
} cog_gfx_attachment;

typedef struct cog_gfx_pass {
    cog_gfx_attachment color[4];   // unused ones have texture 0
    cog_gfx_attachment depth;      // texture 0 = no depth
} cog_gfx_pass;

// Drawing
// One binding: set exactly one of buffer, texture, sampler, data.
typedef struct cog_gfx_bind {
    cog_gfx_buffer  buffer;           // uniform or storage buffer
    uint64_t        offset, size;     // range of buffer; size 0 = to the end
    cog_gfx_texture texture;          // sampled or storage texture
    cog_gfx_sampler sampler;
    cog_bytes       data;             // small uniform data, copied into the frame's uniform memory
} cog_gfx_bind;

typedef enum cog_gfx_index_format { COG_GFX_INDEX_U16, COG_GFX_INDEX_U32 } cog_gfx_index_format;

#define COG_GFX_SET_GROUP(group, ...) \
    cog_gfx_api_get()->set_group((group), (cog_gfx_bind[]){ __VA_ARGS__ }, \
                                 sizeof((cog_gfx_bind[]){ __VA_ARGS__ }) / sizeof(cog_gfx_bind))

// Readback
typedef struct cog_gfx_readback { uint64_t id; } cog_gfx_readback;

typedef enum cog_gfx_readback_state {
    COG_GFX_READBACK_PENDING, COG_GFX_READBACK_READY, COG_GFX_READBACK_FAILED
} cog_gfx_readback_state;

// What other plugins reach
// gfx's resource types, which gfx_api->resource_type gives: a handle's type checked, and its object got, with
// core_api->resource_object.
typedef enum cog_gfx_resource {
    COG_GFX_RESOURCE_BUFFER, COG_GFX_RESOURCE_TEXTURE, COG_GFX_RESOURCE_SAMPLER, COG_GFX_RESOURCE_ATLAS,
    COG_GFX_RESOURCE_SPRITE, COG_GFX_RESOURCE_FONT, COG_GFX_RESOURCE_TEXT, COG_GFX_RESOURCE_SHADER,
    COG_GFX_RESOURCE_PIPELINE,
} cog_gfx_resource;

// What the pass begun draws into, which the pipelines set in it must match: each colour attachment's format, NONE for
// none, the depth attachment's, NONE for none, and their samples.
typedef struct cog_gfx_targets {
    cog_gfx_format color[4];
    cog_gfx_format depth;
    uint32_t       samples;
} cog_gfx_targets;

// A resource holding GPU objects of the device, listed for a device loss with gfx_api->made_add: released by release,
// which says whether the resource is lost, false where it made its objects again on the new device.
typedef struct cog_gfx_made {
    struct cog_gfx_made *prev, *next;   // NULL while not listed
    uint64_t             handle;
    void                *object;
    bool               (*release)(void *object);
} cog_gfx_made;

// A shader's reflection: what its preprocessed WGSL declares, read at the level of declarations.
typedef enum cog_wgsl_kind {
    COG_WGSL_UNIFORM,              // var<uniform>
    COG_WGSL_STORAGE_READ,         // var<storage> or var<storage, read>
    COG_WGSL_STORAGE_READ_WRITE,   // var<storage, read_write>
    COG_WGSL_TEXTURE,              // sampled: texture_2d<f32>, texture_depth_cube, texture_multisampled_2d<u32>...
    COG_WGSL_STORAGE_TEXTURE,      // texture_storage_2d<rgba8unorm, write>, its _2d_array and _3d
    COG_WGSL_SAMPLER,              // sampler, filtering: declarations don't show how a texture is sampled
    COG_WGSL_SAMPLER_COMPARISON,   // sampler_comparison
} cog_wgsl_kind;

typedef enum cog_wgsl_dimension {   // a texture's or storage texture's view dimension
    COG_WGSL_NO_DIMENSION, COG_WGSL_2D, COG_WGSL_2D_ARRAY, COG_WGSL_CUBE, COG_WGSL_3D,
} cog_wgsl_dimension;

// A sampled texture's sample type. An f32 one is filterable, since declarations don't show how it is sampled, but a
// multisampled one, which WebGPU never filters.
typedef enum cog_wgsl_sample {
    COG_WGSL_NO_SAMPLE, COG_WGSL_F32, COG_WGSL_I32, COG_WGSL_U32,
    COG_WGSL_DEPTH,   // texture_depth_*
} cog_wgsl_sample;

typedef enum cog_wgsl_texel {   // a storage texture's texel format: WGSL's own, which every device takes
    COG_WGSL_NO_TEXEL,
    COG_WGSL_RGBA8UNORM, COG_WGSL_RGBA8SNORM, COG_WGSL_RGBA8UINT, COG_WGSL_RGBA8SINT,
    COG_WGSL_RGBA16UINT, COG_WGSL_RGBA16SINT, COG_WGSL_RGBA16FLOAT,
    COG_WGSL_R32UINT, COG_WGSL_R32SINT, COG_WGSL_R32FLOAT,
    COG_WGSL_RG32UINT, COG_WGSL_RG32SINT, COG_WGSL_RG32FLOAT,
    COG_WGSL_RGBA32UINT, COG_WGSL_RGBA32SINT, COG_WGSL_RGBA32FLOAT,
    COG_WGSL_BGRA8UNORM,
} cog_wgsl_texel;

typedef enum cog_wgsl_access { COG_WGSL_NO_ACCESS, COG_WGSL_READ, COG_WGSL_WRITE, COG_WGSL_READ_WRITE } cog_wgsl_access;

typedef struct cog_wgsl_binding {
    uint32_t           group, binding;
    const char        *name;
    cog_wgsl_kind      kind;
    const char        *type;           // as declared, without spaces: "Camera", "array<vec4f>", "texture_2d<f32>", "sampler"
    cog_wgsl_dimension dimension;      // a texture's or storage texture's, NO_DIMENSION for the other kinds
    cog_wgsl_sample    sample;         // a texture's, NO_SAMPLE for the other kinds
    bool               multisampled;   // a texture's
    cog_wgsl_texel     format;         // a storage texture's, NO_TEXEL for the other kinds
    cog_wgsl_access    access;         // a storage texture's, NO_ACCESS for the other kinds
} cog_wgsl_binding;

typedef enum cog_wgsl_stage { COG_WGSL_VERTEX, COG_WGSL_FRAGMENT, COG_WGSL_COMPUTE } cog_wgsl_stage;

typedef struct cog_wgsl_input {
    uint32_t    location;
    const char *name;   // the parameter's, or the struct member's
    const char *type;   // as declared, without spaces
} cog_wgsl_input;

typedef struct cog_wgsl_entry {
    cog_wgsl_stage        stage;
    const char           *name;
    const cog_wgsl_input *inputs;   // a vertex entry point's @location parameters and struct members, in order; none for the other stages
    uint32_t              input_count;
} cog_wgsl_entry;

// What a uniform's field holds.
typedef enum cog_wgsl_scalar {
    COG_WGSL_NO_SCALAR,   // a matrix, a struct, or an array of either or of arrays: not to be set by its name
    COG_WGSL_SCALAR_F32, COG_WGSL_SCALAR_I32, COG_WGSL_SCALAR_U32
} cog_wgsl_scalar;

// A field of a uniform's struct, one that came by an #include too; or a uniform that is no struct, as one field of its
// own name, at 0. A struct within a struct is one field, NO_SCALAR. Where cog cannot work out how a uniform lies, as
// where an array's count is more than integers and consts under + - * /, each of its fields is NO_SCALAR, all else but
// its slot and name 0.
typedef struct cog_wgsl_field {
    uint32_t        group, binding;   // its uniform's
    const char     *name;
    cog_wgsl_scalar scalar;
    uint32_t        components;     // 1, or 2 to 4 for a vector; 0 = NO_SCALAR
    uint32_t        offset;         // from the uniform's start, in bytes
    uint32_t        count;          // an array's; 0 = no array
    uint32_t        stride;         // bytes from one item of an array to the next; 0 = no array
    uint32_t        uniform_size;   // the whole uniform's, in bytes
} cog_wgsl_field;

// A name that a shader's source, or anything it includes, tests in an #if, or gives a default to by a #const.
typedef struct cog_wgsl_flag {
    const char *name;
    bool        has_value;   // a #const's: given as "NAME=VALUE"
} cog_wgsl_flag;

typedef struct cog_wgsl_reflection {
    const cog_wgsl_binding *bindings;   // the module-scope variables with @group and @binding, in the order declared
    uint32_t                binding_count;
    const cog_wgsl_entry   *entries;    // the @vertex, @fragment and @compute functions, in the order declared
    uint32_t                entry_count;
    uint32_t                group_count;   // groups 0 to the last a binding is in, a bind group layout each; 0 for none
    const char             *error;         // NULL, or the declaration it cannot read, and why
    uint32_t                error_line;    // the module's line of it, from 1
    cog_arena              *arena;         // holds all of it
    const cog_wgsl_field   *fields;        // every uniform's, in the order declared
    uint32_t                field_count;
    const cog_wgsl_flag    *flags;         // each once, in the order first met
    uint32_t                flag_count;
} cog_wgsl_reflection;

// What the objects of gfx's sprite, atlas and font resources begin with, published for the inline readers after the
// struct, which read them from the object core_api->resource_object gives for the type gfx_api->resource_type gives.
typedef struct cog_gfx_sprite_head {
    uint32_t            placed;   // 0 until the sprite is placed in its atlas, then 1, for good, atomically
    cog_gfx_sprite_info info;     // once placed
} cog_gfx_sprite_head;

typedef struct cog_gfx_atlas_head {
    cog_gfx_texture texture;   // as gfx_api->atlas_get_texture gives it
    cog_gfx_filter  filter;
} cog_gfx_atlas_head;

typedef struct cog_gfx_face cog_gfx_face;   // a font file's face, gfx's own

// How a font rasterizes its glyphs: its face, NULL if its file could not be read; its rendering; the pixels to its em;
// and the spread of its SDF, in pixels.
typedef struct cog_gfx_font_face {
    const cog_gfx_face    *face;
    cog_gfx_font_rendering rendering;
    float                  raster_size;
    float                  spread;
} cog_gfx_font_face;

// A place a caret stands in a text's layout: before a character, at the text's end, or at the end of a line broken
// with no space, after its last character.
typedef struct cog_gfx_caret_place {
    uint32_t offset;   // the character's byte offset, the string's length at its end, or the next line's first
    uint32_t line;     // the line it is on, from 0 at the top
    float    x;        // its pen, the place's own character's kerning taken, in the block placed, in the text's units
} cog_gfx_caret_place;

// Where a glyph's sprite lies in its font's atlas, which it keeps for good: all 0 for a glyph that draws nothing, an
// icon, and one not uploaded yet as it was laid out, whose sprite tells it.
typedef struct cog_gfx_glyph_place {
    cog_rect uv;
    uint32_t layer;
} cog_gfx_glyph_place;

// A text's whole layout, which never changes once whole: its glyphs, and its caret places, every character's start
// and the text's end, by offset and so line by line, every line holding one at least. A line broken with no space
// ends with a place at the offset the next line starts at, which stands for that next line's start.
typedef struct cog_gfx_text_layout {
    cog_gfx_font                font;          // the text's font, which laid it out; 0 where it had failed or gone
    uint64_t                    generation;    // 1 for the text's first whole layout, and one more for each after
    uint32_t                    refs;          // its text's and each gfx_api->text_hold_layout's, atomically
    float                       top, line_height;   // its block's top, +Y up, and each line's height, in the text's units
    uint32_t                    place_count;   // 0 only where its font failed or went before it was laid out
    const cog_gfx_caret_place  *places;
    uint32_t                    count;
    const cog_gfx_text_glyph   *glyphs;        // as gfx_api->font_layout_text gives them
    const cog_gfx_glyph_place  *glyph_places;  // one for each glyph
} cog_gfx_text_layout;

// What the system's window gives gfx to draw into, for gfx_api->open_window: its native surface, and its size now.
typedef struct cog_gfx_window {
    void     *metal_layer;       // macOS and iOS: the CAMetalLayer the window's view hosts
    void     *xlib_display;      // Linux on X11: the window's Display, opened after XInitThreads
    uint64_t  xlib_window;       // and its Window
    void     *wayland_display;   // Linux on Wayland: the window's wl_display
    void     *wayland_surface;   // and its wl_surface
    void     *hwnd, *hinstance;  // Windows: the window's HWND, and the HINSTANCE of the module that registered its class
    void     *android_window;    // Android: the activity's ANativeWindow
    cog_size (*pixels)(void);    // the window's drawable size in pixels now
} cog_gfx_window;
```

### Handles and formats

Its struct, by area, starting here.

```c
typedef struct cog_gfx_api {
    // Handles and formats.
    COG_THREADSAFE bool (*is_format_supported)(cog_gfx_format format);   // false until the device exists; compressed formats vary by device
    COG_THREADSAFE cog_gfx_format (*get_screen_format)(void);   // BGRA8_SRGB or RGBA8_SRGB by platform; NONE until the window exists, or a test's offscreen target

    // Event: the GPU device was lost and recreated, at the start of the first update after the new device exists,
    // before the update callback; the frame of the loss renders nothing. Managed resources reload by themselves;
    // unmanaged ones are lost, and the game creates them again into the same handles; until then, calls with them do
    // nothing. Atlases keep their sprites: managed ones come back through their ids, and the game refills unmanaged
    // ones with gfx_api->sprite_update, but for a prebaked atlas's, which come back with its image: an unmanaged one's
    // the game gives again with gfx_api->atlas_create_image into the same handle. Font atlases are refilled by their
    // fonts. Changes made after loading (buffer, texture, sprite and mesh updates, what the GPU wrote) are lost with
    // the device: make them again here. Updates to a resource still reloading are held and applied after its loader's
    // data.
    COG_THREADSAFE void (*on_lost)(cog_event_fn fn, void *payload);
```

### Buffers

```c
    // Buffers.
    // usage: COG_GFX_BUFFER_* flags, or COG_GFX_BUFFER_ALL. A device without indirect execution, as the iOS Simulator's
    // Metal is, fails an INDIRECT buffer, its reason logged, and makes an ALL one, as a "*.bin" file's, without
    // INDIRECT, silently: indirect draws and dispatches refuse it there. The web's device has indirect execution.
    // data: initial contents, copied; size is data.size. data.ptr NULL = zero-filled buffer of data.size bytes.
    COG_THREADSAFE cog_gfx_buffer (*buffer_create)(cog_resource res, uint32_t usage, cog_bytes data);
    // Writes data, copied, at offset: both offset and data.size multiples of 4, within the buffer. An update to a
    // buffer still loading, or reloading, is held and applied after its loader's data, in order.
    COG_THREADSAFE void (*buffer_update)(cog_gfx_buffer buffer, uint64_t offset, cog_bytes data);
    COG_THREADSAFE cog_gfx_buffer (*buffer_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*buffer_destroy)(cog_gfx_buffer buffer);   // freed once the GPU is done with it
```

### Textures

```c
    // Textures.
    // Returns 0 for a desc WebGPU forbids: a compressed render target, storage or MSAA texture; MSAA other than a 2D
    // render target of one mip; storage in an sRGB, depth or other format no storage texture takes; 3D in a compressed
    // or depth format; compressed sizes off whole blocks of the format, 4, 6 or 8 pixels a side, though a mip below
    // the top may end inside one, stored whole. Size {0, 0} follows the screen, the window or a test's offscreen
    // target, times screen_scale, made again at each resize under the same handle, cleared: only for a render target
    // that is no cube, of one mip and no data, and 0 for a screen_scale below 0. Until there is a screen, its size
    // reads {0, 0}.
    COG_THREADSAFE cog_gfx_texture (*texture_create)(cog_resource res, const cog_gfx_texture_desc *desc);
    // From an image file, copied, read by the decoders the game registered: RGBA8_SRGB, full mip chain, but as desc
    // says. Decoded in the background: PENDING, of size {0, 0}, until then, and FAILED, logged with its id, if it does
    // not decode, or if no registered decoder takes it, naming the call to add. An empty file returns 0.
    // A KTX2's blocks are uploaded as they are, in its format, BC1, BC4, BC5, BC7 or ASTC 4x4, 6x6 or 8x8, with the mips
    // it holds and no others: desc's linear says which form, sRGB or not, whatever the file says, but for BC4 and BC5,
    // which are linear always. It fails, naming the format, where is_format_supported is false for it.
    COG_THREADSAFE cog_gfx_texture (*texture_create_image)(cog_resource res, cog_bytes file, const cog_gfx_image_desc *desc);
    // Reads the traits of the image at path, a loader's traits or "<path>.traits" read by fs_api->resource_read, into
    // desc: JSON, {"linear": true, "mips": false}, each left out leaving desc's own. traits.ptr NULL, as where there
    // are none, leaves it whole. What cog does not know is skipped, logged as a warning with its line, but for a game's
    // own traits, under "game", and a sprite's, "scale", "pivot", "nine_slice" and "wrap". False where they are no JSON
    // or hold a wrong value: res's id has failed, logged with the traits' path and the line, desc is of no use, and a
    // create into the id makes nothing.
    COG_THREADSAFE bool (*image_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_image_desc *desc);
    // Writes data, tightly packed and copied, into region (NULL: the whole of mip 0, layer 0). DEPTH16 takes a whole
    // mip at a time; DEPTH32F, DEPTH24_STENCIL8 and MSAA textures take none. An update to a texture still loading, or
    // reloading, is held and applied after its loader's data, in order.
    COG_THREADSAFE void (*texture_update)(cog_gfx_texture texture, const cog_gfx_texture_region *region, cog_bytes data);
    // Fills every mip below mip 0, of each layer, from the one above, averaged in linear space. Queued in order with
    // the texture's updates, and like them applied before the frame's draws. A compressed, integer, depth, MSAA or 3D
    // texture takes none: it does nothing and sets the last error.
    COG_THREADSAFE void (*texture_generate_mips)(cog_gfx_texture texture);
    COG_THREADSAFE cog_size (*texture_get_size)(cog_gfx_texture texture);   // current size, also for screen-sized
    COG_THREADSAFE cog_resource_state (*texture_get_state)(cog_gfx_texture texture);   // PENDING while an image decodes; FAILED if it did not
    COG_THREADSAFE cog_gfx_texture (*texture_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*texture_destroy)(cog_gfx_texture texture);
```

### Samplers

```c
    // Samplers.
    COG_THREADSAFE cog_gfx_sampler (*sampler_create)(cog_resource res, const cog_gfx_sampler_desc *desc);
    COG_THREADSAFE cog_gfx_sampler (*sampler_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*sampler_destroy)(cog_gfx_sampler sampler);
```

### Atlases

Many images packed into one texture, so what draws from them batches. An atlas has one uncompressed format and grows by pages, the layers of a 2D texture array. A sprite is one image in an atlas, with how it is meant to be drawn. A prebaked atlas is one image packed ahead, whose sprites are rectangles of it. Fonts keep their glyphs as sprites in an atlas too. See architecture.md.

```c
    // Atlases.
    COG_THREADSAFE cog_gfx_atlas (*atlas_create)(cog_resource res, const cog_gfx_atlas_desc *desc);
    COG_THREADSAFE cog_gfx_texture (*atlas_get_texture)(cog_gfx_atlas atlas);   // 2D array, a layer per page; same handle as it grows; destroyed with the atlas, never on its own
    COG_THREADSAFE cog_gfx_atlas (*atlas_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*atlas_destroy)(cog_gfx_atlas atlas);   // and its sprites

    // A prebaked atlas: its pixels are one image, a sheet packed ahead by the game's own tool, its one page, and its
    // sprites rectangles of it. file: any image texture_create_image takes, copied and decoded in the background; one
    // that does not decode fails the atlas and its sprites, logged. The pixels never change: the inserts below and
    // sprite_update refuse it. What cog fills in an atlas it packs is the tool's to bake in: the border around each
    // sprite, from its own edges, or a WRAP one's from its opposite edges, 1 pixel, or 2^(N-1) for N mips. Several
    // sheets are several atlases. After a device loss a managed one's id is loaded again, and an unmanaged one is
    // created again into its handle by the game: either keeps its handle, sprites, rectangles and first desc, and an
    // image of another size, or a KTX2 of another format or other mips, fails it.
    COG_THREADSAFE cog_gfx_atlas (*atlas_create_image)(cog_resource res, cog_bytes file, const cog_gfx_atlas_image_desc *desc);
    // A sprite of a prebaked atlas: rect, whole pixels of its image from the top left. Copies nothing. At any time,
    // before the image has decoded or after: until then its size is 0, and it reads PENDING until the image is
    // uploaded; a rect that leaves the image fails it, logged. 0 for a rect of parts of pixels or of a side below 1,
    // and for an atlas cog packs, whose sprite fails instead where the atlas's id still loads. Destroying the sprite
    // forgets its rect and changes no pixel. After a device loss it reads PENDING until its atlas's image is back; a
    // managed one's id is loaded again, and another rect then fails it.
    COG_THREADSAFE cog_gfx_sprite (*atlas_add_region)(cog_resource res, cog_gfx_atlas atlas, cog_rect rect,
        const cog_gfx_sprite_desc *desc);

    // pixels: tightly packed, in the atlas format. Returns at once; the upload follows. Placed on the first page with
    // room for it, adding a page when none has; 0 for a sprite larger than a page, and once all 256 pages are full.
    // This, the two below and atlas_add_region return 0 for a scale below 0 or not finite. A design size above 65535 a
    // side returns 0 here, and in those fails the sprite, logged.
    // res: a sprite is a resource, managed in an id's handle and unmanaged in one from core_api->new_resource_id; its
    // atlas may be another id's.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert)(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
        const cog_gfx_sprite_desc *desc);
    // file: an image, decoded in the background, as texture_create_image's is, into an atlas of 8-bit channels (R8, RG8,
    // RGBA8 or BGRA8, sRGB or not), its channels kept in order (R, RG or RGBA). Placed once decoded: until then its size
    // is 0 and it reads PENDING. A KTX2 has no pixels, so it fails the sprite, here and below: atlas_create_image takes
    // it.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert_image)(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
        const cog_gfx_sprite_desc *desc);
    // atlas_insert_image, but the sprite is what transform makes of the decoded image, in a background job item: its
    // size, and pixels in the atlas's format, so any uncompressed atlas takes one. NULL, or a size larger than a page,
    // fails the sprite, logged. desc describes the sprite made: its pivot, nine_slice and scale are that sprite's,
    // not the file's. payload is not copied: it stays valid until the sprite reads READY or FAILED, and where the
    // sprite, its id or its atlas goes while it is PENDING, for good, since a transform may still be running.
    COG_THREADSAFE cog_gfx_sprite (*atlas_insert_image_transformed)(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
        cog_gfx_image_transform_fn transform, void *payload,
        const cog_gfx_sprite_desc *desc);
    // A transform for an R8 atlas alone, ready to pass above, or for a transform of the game's own to call: the image's
    // SDF, the distance to the edge of its alpha, inside from half up. payload: const float *, the spread, above 0: how
    // far the field reaches, in the image's pixels. A side of the field is half the image's, rounded up, plus the
    // spread, rounded up, which leaves the spread's room past every side of the image. A byte of it is 128 on the edge,
    // 0 the spread or more outside it and 255 the spread or more inside it.
    COG_THREADSAFE void *(*image_make_sdf)(void *payload, const uint8_t *rgba, cog_size size, cog_size *out_size);
    // image_read_traits for a sprite, whose loader is a game's own, since only a game knows its atlas: {"scale": 2,
    // "pivot": [0, -0.5], "nine_slice": [6, 6, 6, 6], "wrap": true}, "nine_slice" being the left, top, right and bottom,
    // in design pixels, and "wrap" COG_GFX_SPRITE_WRAP. What it skips silently is a texture's, "linear" and "mips".
    COG_THREADSAFE bool (*sprite_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_sprite_desc *desc);
    COG_THREADSAFE cog_gfx_sprite (*sprite_get)(const char *id);   // loads on first use; 0 if the id holds another type
    // pixels: in the atlas format, of its info's size, not the design size. An update of a sprite not placed yet, its
    // image decoding or its atlas loading, is held and applied in order once it is placed, its size checked then.
    // Refused for a prebaked atlas's.
    COG_THREADSAFE void (*sprite_update)(cog_gfx_sprite sprite, cog_bytes pixels);   // refills an unmanaged sprite after device loss
    COG_THREADSAFE void (*sprite_destroy)(cog_gfx_sprite sprite);   // frees its space once its writes have landed

    COG_THREADSAFE cog_gfx_sprite_info (*sprite_get_info)(cog_gfx_sprite sprite);
    COG_THREADSAFE cog_resource_state (*sprite_get_state)(cog_gfx_sprite sprite);   // PENDING while an image decodes or, after device loss, until refilled; FAILED if that fails
```

### Fonts

A font is a TTF or OTF file whose glyphs are rasterized into its own atlas when first needed, as sprites, by `stb_truetype`: not CFF2 fonts, a variable font's axes (its default instance is drawn), hinting or embedded bitmaps. A font is ready once its file is read, with no device needed, unlike the GPU resources above; its glyphs' sprites are ready once uploaded. Layout and measuring use only the font's metrics, so they are exact at once. Text is UTF-8, laid out left to right with the font's kerning. It breaks at every `'\n'` and, within `max_width`, at spaces and beside Chinese and Japanese characters, but not before one that may not start a line, such as `。`, `」` or a small kana, nor after one that may not end it, such as `「`; Korean breaks at its spaces. A word, what lies between two such places, too wide for a line of its own breaks between characters, and only a character wider than `max_width` reaches past it. So a wrapping Chinese or Japanese label's `word_width` is a character or two, and where its room is short it may shrink to a column that narrow, which a minimum width prevents. The block is `max_width` wide when it wraps, else as wide as its widest line; a line's trailing spaces widen nothing, and its alignment places it within the block. A `cog_gfx_text` is such a layout kept as a resource, laid out on the main thread, ready once its glyphs are, and measured at once, on any thread, from the string and style last asked for: its measures are 0 while its font loads, and the string `gfx_api->text_get_info` gives stays valid until the text's string changes or the text is destroyed. Fonts have no measuring call: a string is measured by making a text of it. A character is a code point with the combining marks (Mn) after it, which layout keeps together, letter spacing following the last; a text's caret calls stand between characters, on the layout it draws, once it is ready, and at its origin before. An IME's composition set on a text is laid out and drawn inserted in it, and its caret calls answer on the text as shown, while its info keeps the committed string. A text whose style sets `markup` has its string read for markers, `\i{food}` the icon registered as `food`, `\_` a space no line breaks at and `\\` a backslash, each one character to its layout and its carets, and `\l{ja}` the letters after it from the font registered as `ja`, until another `\l{…}`, `\l{}` or the text's end. A run's marker is part of the character after it. See architecture.md.

```c
    // Fonts.
    COG_THREADSAFE cog_gfx_font (*font_create)(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc);   // copied
    // image_read_traits for a font: {"rendering": "sdf", "raster_size": 48, "max_outline": 0.125}, "rendering" being
    // "sdf", "bitmap" or "pixel", and the numbers cog_gfx_font_desc's.
    COG_THREADSAFE bool (*font_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_gfx_font_desc *desc);
    COG_THREADSAFE cog_gfx_font (*font_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*font_destroy)(cog_gfx_font font);   // and its atlas
    // For the glyphs font lacks, drawn from font's atlas; chains. 0 removes it; one closing a cycle is refused.
    // An id's font may be one, loaded or not, giving glyphs while loaded; any other destroyed leaves every chain, its
    // own fallback taking its place.
    COG_THREADSAFE void (*font_set_fallback)(cog_gfx_font font, cog_gfx_font fallback);
    COG_THREADSAFE cog_gfx_atlas (*font_get_atlas)(cog_gfx_font font);
    COG_THREADSAFE cog_resource_state (*font_get_state)(cog_gfx_font font);   // FAILED if the file is not a font it can read
    COG_THREADSAFE void (*font_preload)(cog_gfx_font font, const char *text);   // rasterizes its glyphs ahead, in the background, fallbacks' included

    COG_THREADSAFE cog_gfx_font_metrics (*font_get_metrics)(cog_gfx_font font);
    // Glyph by glyph, for code drawing glyphs its own way, a marker's as the one character it shows, and none for a
    // run's; carets come from a text's caret calls. Returns the count, at most max_glyphs.
    COG_THREADSAFE uint32_t (*font_layout_text)(cog_gfx_font font, const char *text,
        const cog_gfx_text_style *style,
        cog_gfx_text_glyph *glyphs, uint32_t max_glyphs);

    // Names sprite for a text whose style sets markup to show, `\i{food}`, in a text of any font: as tall as the font's
    // line, whatever the style's line_height, and as wide as its design size's shape makes it, a square while its size
    // is not known. A text's icons are all in the atlas of the first it shows. Naming another sprite replaces it, and
    // sprite 0 removes the name; a name is not empty and holds no `}`. Every text whose markers hold the name follows,
    // measured and laid out again with no other call, as it does once the sprite's size is known, and where the sprite
    // fails or is destroyed.
    COG_THREADSAFE void (*icon_register)(const char *name, cog_gfx_sprite sprite);
    // Names font for a text whose style sets markup to take a run of its letters from, `\l{ja}...\l{}`, in a text of any
    // font, which keeps its own line height, baselines and atlas. A character font and its fallbacks lack comes from the
    // text's own, as the whole run does while font loads. Naming another font replaces it, and font 0 removes the name;
    // a name is not empty and holds no `}`, and may be an icon's too. The texts whose markers hold the name follow, as
    // they do an icon's, once font has loaded too, and where it fails or is destroyed.
    COG_THREADSAFE void (*font_register)(const char *name, cog_gfx_font font);

    COG_THREADSAFE cog_gfx_text (*text_create)(cog_resource res, cog_gfx_font font, const char *string,
        const cog_gfx_text_style *style);
    // A NULL string keeps the text's own, as a NULL style keeps its style.
    COG_THREADSAFE void (*text_update)(cog_gfx_text text, const char *string,
        const cog_gfx_text_style *style);
    COG_THREADSAFE void (*text_destroy)(cog_gfx_text text);
    COG_THREADSAFE cog_resource_state (*text_get_state)(cog_gfx_text text);

    COG_THREADSAFE cog_gfx_text_info (*text_get_info)(cog_gfx_text text);   // a string is measured by making a text of it

    COG_THREADSAFE cog_rect (*text_get_caret)(cog_gfx_text text, uint32_t byte_offset);
    COG_THREADSAFE uint32_t (*text_get_offset_at)(cog_gfx_text text, cog_vec2 point);   // the nearest caret place on the nearest line: its last past its end
    COG_THREADSAFE cog_gfx_text_line (*text_get_line)(cog_gfx_text text, uint32_t byte_offset);   // the line holding that caret

    // An IME's composition shown in place: the text laid out, drawn and answering its caret calls with utf8 inserted at
    // byte_offset, an offset inside a character standing for its start and one past the end for the end, while its
    // info, string and measures, stays the committed text's. NULL, or "", clears it; an update keeps it.
    COG_THREADSAFE void (*text_set_composition)(cog_gfx_text text, uint32_t byte_offset, const char *utf8);
```

### Shaders

One WGSL module with any number of entry points, preprocessed first. Includes are read in the background, so a shader becomes ready later; it can be used at once, and pipelines made from it draw nothing until it is ready.

Directives, on their own line, starting with `#` or `//#` (the second keeps a file valid WGSL for editors):

| Directive | Effect |
|---|---|
| `#include path` | splices a file once; `./` or `../` is relative to the including file, `cog:` names an embedded source, anything else is a path in the file system |
| `#define NAME` | declares a flag for `#if` |
| `#const NAME=VALUE` | emits `const NAME = VALUE;`; a define given at creation overrides the value |
| `#if`, `#elif`, `#else`, `#endif` | keep or drop lines by a condition over flags: `!`, `&`, `\|`, parentheses; `&` and `\|` don't mix without parentheses |

WGSL's `enable`, `requires` and `diagnostic` directives are moved to the top. Every line keeps its number, so errors point into the right file and line.

A shader's bind group layouts hold every binding it declares. An `f32` texture binding is filterable, unless it is multisampled, so an R32F, RG32F or RGBA32F texture binds only where the device has `float32-filterable`, which cog requests wherever the adapter offers it. A texture of a dimension cog's textures don't have, such as `texture_1d` or `texture_cube_array`, or a storage texture of a format outside WGSL's own, fails the shader.

```c
    // Shaders.
    // wgsl: copied until compiled; the shader keeps only its reflection, and its source where that has flags. Relative
    // includes resolve against the handle's id, the part before '#' for a sub-id, or the file system's root for an
    // unmanaged shader.
    // defines: "NAME" (a flag) or "NAME=VALUE" (overrides a #const); WGSL text, not interpreted: "16" and "16u" differ.
    // An empty name or value, or a newline, fails the call. Preprocessing and compile errors are logged with file and
    // line, and the shader fails.
    COG_THREADSAFE cog_gfx_shader (*shader_create)(cog_resource res, const char *wgsl,
        const char *const *defines, uint32_t define_count);
    COG_THREADSAFE cog_gfx_shader (*shader_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE cog_resource_state (*shader_get_state)(cog_gfx_shader shader);   // PENDING while includes load and it compiles, and until there is a device, as before the window opens
    COG_THREADSAFE void (*shader_destroy)(cog_gfx_shader shader);
```

### Pipelines

A pipeline picks entry points from a shader, plus fixed state. Several pipelines from one shader give one geometry several passes, such as shadow and color.

```c
    // Pipelines.
    COG_THREADSAFE cog_gfx_pipeline (*pipeline_create)(cog_resource res, const cog_gfx_pipeline_desc *desc);
    COG_THREADSAFE cog_gfx_pipeline (*pipeline_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE cog_resource_state (*pipeline_get_state)(cog_gfx_pipeline pipeline);   // PENDING until its shader is ready; FAILED with it
    COG_THREADSAFE void (*pipeline_destroy)(cog_gfx_pipeline pipeline);
```

### Passes

A pass draws into up to four colour attachments and a depth attachment, all of one size and one sample count: each a texture made with `render_target`, or the render callback's target, at one mip and one layer. A four-sample attachment has one mip and one layer, so with `resolve` set, `mip` and `layer` pick where in `resolve`, a plain texture of its format, it lands as the pass ends. A pass is checked as it begins, before anything is encoded: one refused for its attachments, such as one without `render_target`, a mip or layer out of range, sizes that differ or a resolve of another format or size, logs why and draws nothing until it ends; one with no attachment, or a texture not ready yet, draws nothing silently. The frame's other passes still draw. A texture a pass renders into cannot be sampled in it; a later pass samples it.

```c
    // Passes.
    void (*pass_begin)(const cog_gfx_pass *pass);   // one at a time: fails while a pass is begun
    void (*pass_end)(void);   // fails with no pass begun; a pass the render callback leaves begun ends with it
```

### Drawing

Valid only inside the render callback. Pipeline, buffers and bindings stay set until replaced or the pass ends. A draw draws only inside a pass, and builds the bind groups its pipeline's shader declares from the bindings set. One whose pipeline, vertex buffers or bindings are not ready yet, such as a texture whose id still loads, draws nothing and logs nothing; one missing a vertex buffer or a binding the shader declares draws nothing and logs which, as does one binding a texture its pass renders into. A draw with a binding WebGPU would refuse draws nothing, sets the last error and logs the binding: one of another kind than declared, a buffer without the `UNIFORM` or `STORAGE` usage its declaration needs, a range whose offset is not a multiple of 256 or that runs past its buffer, a texture of another dimension or sample type than declared, or a storage texture not created with `storage`, of another format or of several mips. A bind setting more than one of buffer, texture, sampler and `data`, or `data` over 64 KiB, does nothing and sets the last error, and so does `gfx_api->set_group` for any of its array; a bind setting nothing is ignored. `data` is copied as it is set, so each draw reads its own bytes. Inside a pass refused at its begin, they all do nothing, silently.

An indexed draw reads the index buffer set, which needs the `INDEX` usage, and a strip drawn indexed takes its index format. A pipeline's per-draw vertex layout gives every vertex and instance its buffer's first element, so its buffer needs no more than that one. Instances step a pipeline's per-instance vertex layouts, and WGSL's `instance_index` numbers them, both from the draw's `first_instance`, so draws can share one buffer of per-instance data with nothing bound again between them. On D3D12 `instance_index`, and `vertex_index` with a draw's first vertex, count so only where the vertex entry point itself reads them: a function given its whole input struct sees them counted from 0, so give it the number as an argument of its own. An indirect draw or dispatch reads its arguments from a buffer with the `INDIRECT` usage, usually written by a dispatch, at an offset that is a multiple of 4, as `uint32_t`s laid out as WebGPU lays them out: a draw's vertex count, instance count, first vertex and first instance, 16 bytes; an indexed draw's index count, instance count, first index, base vertex and first instance, 20 bytes; a dispatch's workgroups along x, y and z, 12 bytes. An indirect draw's first instance stays 0. A dispatch runs the compute pipeline set outside passes, with the bindings set there, at most 65535 workgroups along each dimension, in order with the passes around it, which see what it wrote with no barriers. A draw or dispatch WebGPU would refuse does nothing, sets the last error and logs why, and the frame's other draws still show: a draw outside a pass or with a compute pipeline, a dispatch inside a pass or with a render pipeline, an indexed draw with no index buffer set or one without `INDEX`, a draw reading past its index buffer or vertex buffers, a per-instance or per-draw one's included, an indirect buffer without `INDIRECT`, as one of `ALL` usage on a device without indirect execution, an offset not a multiple of 4 or arguments past the buffer's end, and a dispatch of more workgroups than that.

```c
    // Drawing.
    void (*set_pipeline)(cog_gfx_pipeline pipeline);   // one not matching the pass's target formats and samples is refused: in a pass at once, else by each draw
    void (*set_vertex_buffers)(const cog_gfx_buffer *buffers, uint32_t count);
    void (*set_index_buffer)(cog_gfx_buffer buffer, cog_gfx_index_format format);
    void (*set_binding)(cog_gfx_slot slot, cog_gfx_bind bind);
    void (*set_group)(uint32_t group, const cog_gfx_bind *binds, uint32_t count);   // array index = @binding
    void (*set_viewport)(cog_rect rect);   // pixels from the target's top left, +Y down, inside it; each pass starts with the whole target
    void (*set_scissor)(cog_rect rect);   // as the viewport; its edges rounded to whole pixels

    void (*draw)(uint32_t first_vertex, uint32_t vertex_count, uint32_t first_instance, uint32_t instance_count);
    void (*draw_indexed)(uint32_t first_index, uint32_t index_count, uint32_t first_instance, uint32_t instance_count);
    void (*draw_indirect)(cog_gfx_buffer buffer, uint64_t offset);
    void (*draw_indexed_indirect)(cog_gfx_buffer buffer, uint64_t offset);

    // Compute: outside passes, with the pipeline and bindings set outside passes.
    void (*dispatch)(uint32_t x, uint32_t y, uint32_t z);
    void (*dispatch_indirect)(cog_gfx_buffer buffer, uint64_t offset);
```

### Readback

Copies texture pixels or buffer contents back to the CPU, for screenshots, picking or compute results. Started in the render callback, outside passes, but for a whole frame, which `read_frame` asks for from anywhere on the main thread; polled from any thread, like files.

```c
    // Readback.
    // Render callback only, outside passes: the region as drawn so far this frame. Elsewhere they return 0.
    // Uncompressed color formats and DEPTH32F; not multisampled textures (read the resolve texture). The region lies
    // inside its mip (NULL: the whole of mip 0, layer 0). A buffer's offset and size are multiples of 4, the range
    // inside it.
    cog_gfx_readback (*read_texture)(cog_gfx_texture texture, const cog_gfx_texture_region *region);
    cog_gfx_readback (*read_buffer)(cog_gfx_buffer buffer, uint64_t offset, uint64_t size);

    COG_THREADSAFE cog_gfx_readback_state (*readback_poll)(cog_gfx_readback readback);   // FAILED for one pending when the device was lost
    COG_THREADSAFE cog_bytes (*readback_get_data)(cog_gfx_readback readback);   // rows tightly packed; valid until closed
    COG_THREADSAFE void (*readback_close)(cog_gfx_readback readback);   // frees the data, or abandons a pending read
```

### What other plugins reach

What cog's scene and ui take of gfx, public so that a renderer in scene's place takes the same (architecture.md, Plugins: No privileged reaches): gfx's resource types, which a plugin checks a handle against and gets its object with through core's `resource_object`; a mesh's buffers, made as parts of it; a texture's readiness and size, and the render callback's target's; whether rendering is under way; the pass's targets, which a pipeline set in it must match; device loss, asked by a count of one's own and listed for as a callback registration; a shader's reflection, with its bindings found by name, and its variants, made of the source it keeps where that tests a flag; embedding WGSL sources for shaders to include; and a text's whole layout, held and dropped, with whether its glyphs are still pending. Per entity and per glyph nothing here is called: a sprite's placement, an atlas's texture and filter and a font's raster parameters are read inline from the object core gives, a text layout's glyphs from its published struct, and UTF-8 is stepped inline (see Its name, version and getter). The objects of gfx's sprite, atlas and font resources begin with `cog_gfx_sprite_head`, `cog_gfx_atlas_head` and `cog_gfx_font_face`; a sprite's placement is set once, its flag stored last, so it reads with no lock.

```c
    // What other plugins reach of gfx, as cog's scene and ui do, so a renderer in scene's place does the same.
    // gfx's resource types: a handle checked, and its object got for the inline readers, with core_api->resource_object.
    COG_THREADSAFE const cog_resource_type *(*resource_type)(cog_gfx_resource resource);
    // A buffer that is part of another resource, which its owner destroys with itself: res from
    // core_api->new_resource_id. As buffer_create otherwise.
    COG_THREADSAFE cog_gfx_buffer (*buffer_create_part)(cog_resource res, uint32_t usage, cog_bytes data);
    // The main thread's: whether texture is ready and made, the render callback's target included, with its mip's size
    // in *size and its samples in *samples, either NULL where not asked for; false while it is not, and for 0 and a
    // failed one silently, and for a stale one, failing call.
    bool (*texture_ready)(cog_gfx_texture texture, uint32_t mip, const char *call, cog_size *size, uint32_t *samples);
    cog_size (*target_size)(void);   // the main thread's: the render callback's target's, the window's or a test's offscreen one
    bool (*rendering)(void);   // the main thread's: whether the render callback runs
    // The main thread's: what the pass begun draws into, all NONE outside one, and while the one begun draws nothing,
    // refused or waiting for a texture.
    cog_gfx_targets (*pass_targets)(void);
    // The main thread's: whether a device loss has been taken since *seen, the count of losses taken when last asked,
    // starting at 0, which this brings up to date. Objects no id's reload makes again are made again when it says so.
    bool (*lost_since)(uint64_t *seen);
    // The main thread's: lists made, the entry of object, the resource in handle, as holding GPU objects of the device
    // now, released by release at a loss, which takes it off the list first and marks the resource lost with
    // core_api->resource_lost unless release made its objects again; made_remove takes it off as the resource releases
    // them, and does nothing for an entry not listed.
    void (*made_add)(cog_gfx_made *made, uint64_t handle, void *object, bool (*release)(void *object));
    void (*made_remove)(cog_gfx_made *made);
    // A ready shader's reflection, NULL until it is ready, and for 0 and a failed shader; valid until it is destroyed.
    COG_THREADSAFE const cog_wgsl_reflection *(*shader_reflection)(cog_gfx_shader shader);
    COG_THREADSAFE const cog_wgsl_binding *(*wgsl_find_binding)(const cog_wgsl_reflection *reflection, const char *name);   // NULL for none and a NULL reflection
    // Registers text as the embedded WGSL source at path, a "cog:" name, for shaders to include; registering a path
    // again replaces its text. Both stay valid for good.
    COG_THREADSAFE void (*embed_wgsl)(const char *path, const char *text);
    // The whole layout text draws, held until text_layout_drop: NULL before its first, and for 0, a failed text silently
    // and a stale one, failing call. *settled says whether no other is to come for what it was last asked for. NULL is
    // dropped silently.
    COG_THREADSAFE const cog_gfx_text_layout *(*text_hold_layout)(cog_gfx_text text, const char *call, bool *settled);
    COG_THREADSAFE void (*text_layout_drop)(const cog_gfx_text_layout *layout);
    COG_THREADSAFE uint64_t (*text_layouts_made)(void);   // the whole layouts texts have taken so far: unmoved, no text has a new one
    // Whether a glyph of layout is pending, as until it is uploaded or after a device loss until rasterized again, a
    // failed one drawn as none. The main thread's: a layout found whole answers at once until the next loss.
    bool (*text_layout_pending)(const cog_gfx_text_layout *layout);
```

### What `cog_run` calls

The device and the frames, which `cog_run` and `cog_test_run` call as the window opens and each frame renders, the offscreen target in a test, the adapter's strings, which platform's `get_platform_info` gives, and the device's loss, which platform's `test_lose_device` asks for. They are in the api so that a gfx in cog's place draws the frames as cog's does; the wait for the GPU as the loop ends is in builtin's lifetime instead (see architecture.md, A plugin's lifetime). Without gfx, `cog_run` and `cog_test_run` run headless: no window opens and nothing renders.

```c
    // The device and the frames, the main thread's but for the adapter's strings: cog_run and cog_test_run call these;
    // a game does not. open_window makes the device and window's surface once the system's window has opened, or, after
    // drop_surface, which lets go of the surface and keeps the device, only the new surface; acquire_window gives the
    // frame's target, 0 to render nothing, and present_window submits and presents it, returning whether the window's
    // surface took it. On Windows and Linux, and on macOS with vsync off, the next frame follows one it took at once,
    // paced by wait_for_surface, below, and after any other the loop sleeps until the next has something to do;
    // elsewhere the display's ticks pace the frames and nothing reads it. While the window is minimised a frame calls
    // acquire_unseen in place of its acquire: a target drawn offscreen, at the window's size, where read_frame asked
    // for a frame, and else 0; what follows is as ever, but that present_window shows it nowhere and returns false.
    // acquire_window gives such a target itself where the system gives no picture to draw into. open_offscreen makes
    // the device and a target of pixels' size for an offscreen cog_test_run, which acquire_offscreen gives and
    // present_offscreen submits, its readbacks landed. Where the device cannot be made, the engine cannot go on: the
    // reason is logged and the process exits with code 1. has_device says whether the device is made. adapter_vendor
    // and adapter_name are "" until the device exists, then fixed.
    void (*open_window)(const cog_gfx_window *window);
    void (*drop_surface)(void);
    cog_gfx_texture (*acquire_window)(void);
    bool (*present_window)(void);
    void (*open_offscreen)(cog_size (*pixels)(void));
    cog_gfx_texture (*acquire_offscreen)(void);
    void (*present_offscreen)(void);
    bool (*has_device)(void);
    COG_THREADSAFE const char *(*adapter_vendor)(void);
    COG_THREADSAFE const char *(*adapter_name)(void);
    // From any thread: the device is lost at the next acquire, as a real loss; platform_api->test_lose_device asks it.
    COG_THREADSAFE void (*lose_device)(void);
```

### A whole frame read back

The window's next finished frame, read without a render callback of the game's, for a screenshot or an agent (see gfx_capture, below), appended at the struct's end in 2.1.0.

```c
    // A whole frame read back.
    // The main thread's, inside the render callback or out of it: the window's next finished frame, whole, as
    // read_texture gives the target once all of the frame is drawn, in the screen's format. While the window is
    // minimised, or the system gives no picture to draw into, as macOS while it is covered, that one frame is drawn
    // offscreen at the window's size, so the render callback runs though nothing shows it. PENDING until a frame is
    // drawn, however long none is, as while the app is suspended. An update runs on a worker, and queues it with
    // platform_api->loop_queue. On a worker, and on headless gfx, which draws nothing, it returns 0, the reason logged.
    cog_gfx_readback (*read_frame)(void);
    COG_THREADSAFE cog_size (*readback_get_size)(cog_gfx_readback readback);   // a texture's region's or a frame's, in pixels, from its drawing on, PENDING still; {0, 0} before, once FAILED and for a buffer's
    // The loop's, as acquire_window: a minimised window's frame.
    cog_gfx_texture (*acquire_unseen)(void);
```

### Vsync

Whether the window's frames wait for the display, a game's settings menu's to offer. See Main loop in architecture.md.

```c
    // Vsync, on by default: each frame waits for the display, so none tears and no more are drawn than it shows. Off,
    // the frames follow one another as fast as they are drawn, with nothing to limit them, so the GPU is kept fully
    // busy: for a benchmark, or a player who wants the least delay, who may see tearing. Asked at any time, before the
    // window opens too, and taken at the next frame the window draws. On Windows, Linux and macOS alone: on the web, on
    // phones and on headless gfx set_vsync does nothing, silently.
    COG_THREADSAFE void (*set_vsync)(bool on);
    COG_THREADSAFE bool (*is_vsync_on)(void);   // what holds, not what was asked: true until a frame has taken it off, and where the window's surface offers no other way
```

### The wait for the display

What a frame waits for before it reads its input, appended at the struct's end in 4.2.0. See Main loop in architecture.md.

```c
    // The loop's, as a frame begins, before it reads input: waits until the window's surface can take a frame, for the
    // display while is_vsync_on reads true, so that what the frame draws is as new as its input. acquire_window then
    // waits for nothing, but where the window or vsync has changed since. Called again before it, it does nothing, as
    // on the web and on headless gfx. An acquire_window with no wait before it waits itself.
    void (*wait_for_surface)(void);

    // The format a texture is in, sRGB or not, so that a loader sees whether an image came out as colour or as data.
    // COG_GFX_FORMAT_NONE for a texture not made yet, failed, or not there. An image's is known before it is decoded,
    // but for a KTX2's.
    COG_THREADSAFE cog_gfx_format (*texture_get_format)(cog_gfx_texture texture);

    // Images.
    // How many bytes the pixels of images being decoded may take, for textures and sprites alike, from the decode's
    // start to the upload: 128 MB until set. The rest wait their turn, in order. At least one always decodes, however
    // large, so 0 is one at a time. At any time: what is decoding goes on, and the next follow it.
    COG_THREADSAFE void (*set_image_decode_memory)(size_t bytes);

    // A 2D array made of image files, a layer for each in their order: 1 to 256, one giving an array of one layer. As
    // texture_create_image in all else: the files are copied, desc's linear and no_mips hold for all of them, and it is
    // PENDING, of size {0, 0}, until every layer is in, updates held meanwhile. All are of one size, one format and one
    // number of mips, and nothing is resized or converted: PNG, JPEG and WebP mix, and a KTX2 goes only with its like.
    // One that differs, or does not decode, fails the whole, logged with res's id and the image's number, from 0: "its
    // image 3 is 512x512, not 1024x1024 as image 0". An empty file, no files or more than 256 return 0 and set the last
    // error.
    COG_THREADSAFE cog_gfx_texture (*texture_create_image_array)(cog_resource res, const cog_bytes *files,
        uint32_t file_count, const cog_gfx_image_desc *desc);
    // A cube made of six image files, faces +X, -X, +Y, -Y, +Z, -Z, each square. As texture_create_image_array in all
    // else, a face named by its number.
    COG_THREADSAFE cog_gfx_texture (*texture_create_cubemap)(cog_resource res, const cog_bytes faces[6],
        const cog_gfx_image_desc *desc);
    // A texture's array layers, 6 for a cube, or a 3D one's depth; 0 for 0, for a stale one and until an image has decoded.
    COG_THREADSAFE uint32_t (*texture_get_layers)(cog_gfx_texture texture);
    // Another shader of shader's source and includes, with defines beside those it was created with, one of the same
    // name taking the place of the old. Only a shader whose reflection has flags keeps its source: of any other, and of
    // one not ready, it returns 0 and sets the last error. defines are shader_create's. It outlives shader.
    COG_THREADSAFE cog_gfx_shader (*shader_create_variant)(cog_resource res, cog_gfx_shader shader,
        const char *const *defines, uint32_t define_count);
} cog_gfx_api;
```

### Its name, version and getter

Its name, version and getter, and its plugins' register functions, builtin's, which `cog_plugin_register_builtins` calls after platform's, and headless's, called in builtin's place (see Headless in architecture.md), each of which registers gfx's loaders, by Resources' rules: `"*.png"`, `"*.jpg"`, `"*.jpeg"` and `"*.webp"` as images, sRGB textures with their full mip chains, and `"*.ktx2"`, with the file's mips; `"*.wgsl"` as shaders, their relative includes resolved beside the file; `"*.ttf"` and `"*.otf"` as SDF fonts of the defaults; and `"*.bin"` as buffers of every usage. An image's traits and a font's, read by `image_read_traits` and `font_read_traits`, say otherwise. Each loader gets gfx from the registry, so a gfx composed in cog's place is the one whose creates it calls; a composition without gfx registers none of them. The default font is registered by a call of its own, `cog_gfx_default_font_register`, builtin's gfx and headless's alike. `cog_gfx_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss; so are gfx's readers, which read what gfx publishes with no call of gfx, since they run per entity or glyph, and UTF-8 stepping.

```c
#define COG_GFX_API         "cog.gfx"
#define COG_GFX_API_VERSION COG_VERSION_NUM(7, 0, 0)

const cog_gfx_api *cog_gfx_api_get(void);   // the registered gfx at this header's version, or NULL

// gfx's inline readers, outside the struct, since they run per entity or glyph. object is what core_api->resource_object
// gave for a handle of the type gfx_api->resource_type gives, NULL for none.
bool cog_gfx_sprite_placement(const void *object, cog_gfx_sprite_info *info);   // whether the sprite is placed, its info then in *info; Zig cannot call it, since it uses the compiler's atomics
cog_gfx_texture cog_gfx_atlas_texture(const void *object);   // 0 for NULL
cog_gfx_filter cog_gfx_atlas_filter(const void *object);   // LINEAR for NULL
cog_gfx_font_face cog_gfx_font_raster(const void *object);   // all 0 for NULL and a font whose file could not be read

// UTF-8 stepping. The code point text starts with, moving text past it: U+FFFD for a byte that starts none, which it
// moves past. And the character text starts with, moving text past it, and its first code point: a code point with the
// combining marks (Mn) after it, which a control character, a line break included, keeps none of.
uint32_t cog_gfx_next_codepoint(const char **text);
uint32_t cog_gfx_next_character(const char **text);

// Registers gfx's plugin, which cog_plugin_register_builtins does after platform's: cog's gfx, under COG_GFX_API, in
// the place of whatever is there, and gfx's loaders for "*.png", "*.jpg", "*.jpeg", "*.webp", "*.ktx2", "*.wgsl", "*.ttf",
// "*.otf" and "*.bin". Requires core and platform.
void cog_gfx_builtin_register(void);

// Registers headless gfx's plugin, called in the builtin's place, never after it: a gfx that has no GPU, for a server,
// a tool or a test with none, and the same loaders. Resources are decoded and laid out as builtin's
// and READY at the next frame, with a window or without one, and shaders and pipelines once preprocessed and reflected.
// In a real window it draws and presents nothing. Requires core and platform.
void cog_gfx_headless_register(void);

// Registers "cog:fonts/default", JetBrains Mono, which debug text is drawn in: cog_plugin_register_builtins does it
// after gfx's plugin, and a game that registers its plugins one by one where it wants the font. Without it the id fails
// as it is first asked for, logged once with this call's name, and what would be drawn in it draws nothing; a static or
// web game then links none of it. Called only on main()'s thread, before cog_run or cog_test_run, before or after the
// plugins, and before anything asks for the font: after, it does nothing and sets the last error. Registering it again
// does nothing.
void cog_gfx_default_font_register(void);

// Registers gfx's tool for an agent, gfx_capture, which gives it the window's next finished frame as a PNG. A game
// calls it after it registers MCP and gfx, whichever gfx it is, under the same flag as MCP, or
// cog_plugin_register_builtin_mcp_tools for every module's; a static game that calls neither links none of it, the
// PNG's encoder included. Requires core, gfx and MCP.
void cog_gfx_mcp_register(void);
```

`gfx_capture`, the tool `cog_gfx_mcp_register` registers, gives an agent the window's next finished frame, as `read_frame` reads it, as a PNG of the window's full size: in the answer, or at the absolute `path` the agent gives, written over what is there. See A picture in architecture.md.

**Requires:** core, platform, and fs, which a shader's includes are read through; `gfx_capture` requires MCP too. **Uses if present:** none.

## audio

The api's header, in `cog/plugins/audio.h`, which includes `cog/core.h` and `cog/math.h`.

Sounds, voices and buses. Every function is thread-safe and queued; the game never waits on audio. On the web, audio starts at the first click or key press, since browsers allow it only then: voices played before begin at that input, from their start. A hidden tab pauses audio with the app, and a paused loop (see The loop paused and stepped, in platform) holds it, each voice going on from its place as the loop resumes or steps. On iOS, sound mixes with other apps' audio and follows the silent switch, and an interruption, such as a call, pauses it until it ends. See architecture.md. audio is an api, `cog_audio_api`, got as `audio_api` from the registry by `cog_audio_api_get()`, its fields named in this section by that pointer, `audio_api->sound_play`. A call's log lines name it by its field, as `audio_api->sound_create: ...`. Every other module reaches audio through the registry, its loaders included, so a wrapper of audio sees the voices scene's emitters move, the listener scene's listener entity sets and what the sound files load into. The mix starts, stops, suspends and resumes in the plugin's lifetime, not through the api, so an audio in cog's place registers a lifetime of its own. See architecture.md, Plugins.

### Its types and constants

Outside the struct.

```c
typedef struct cog_sound { uint64_t id; } cog_sound;   // a resource: audio data
typedef struct cog_voice { uint64_t id; } cog_voice;   // one instance of a sound, playing or kept to play
typedef struct cog_bus   { uint64_t id; } cog_bus;     // a mixing group; 0 = master

#define COG_SOUND_STREAM_SECONDS 10.0f   // sounds longer than this are streamed by their length

// Whether a sound is kept compressed and decoded while playing, as music is, or decoded once up front, as effects are.
typedef enum cog_sound_streaming {
    COG_SOUND_STREAM_BY_LENGTH,   // streamed where it is longer than COG_SOUND_STREAM_SECONDS
    COG_SOUND_STREAM_ALWAYS,
    COG_SOUND_STREAM_NEVER,
} cog_sound_streaming;

// A sound file's, which its traits give too. NULL or all zero = defaults: streamed by its length
typedef struct cog_sound_desc {
    cog_sound_streaming streaming;
} cog_sound_desc;

// Voices. A played voice ends by itself unless looping, and its handle is then stale; a created one is the game's own,
// played whenever it likes, until it destroys it. A voice plays one sound at a time: overlapping sounds are several voices.
typedef struct cog_voice_desc {
    cog_bus  bus;            // 0 = master
    float    volume;         // 0 = default 1
    float    pitch;          // 0 = default 1
    float    pan;            // -1..1: equal power for mono sounds, a balance for stereo ones; ignored when spatial
    bool     loop;
    bool     spatial;        // positioned in 3D relative to the listener
    cog_vec3 position;       // where a spatial voice is, in the listener's space
    float    min_distance;   // full volume up to here; 0 = default 1
    float    max_distance;   // no further attenuation beyond here, not below min_distance; 0 = default 100
} cog_voice_desc;
```

### Sounds

Its struct, by area, starting here.

```c
// A voice as the mix last left it, but for is_playing, which is audio_api->voice_is_playing's: a change made since, or
// while the loop is paused, shows once the mix has taken it.
typedef struct cog_voice_info {
    cog_sound sound;
    cog_bus   bus;
    float     place;        // seconds into the sound; 0 while it does not play, or waits to begin; on the web a streamed sound's is up to 0.1 s behind, a pause through
    float     volume;       // its own, the last set, whatever fades and its bus's volume
    bool      is_playing;   // from its play until it ends, paused or not
    bool      is_looping;
    bool      is_paused;    // itself, or by a bus it is under
} cog_voice_info;

typedef struct cog_audio_api {
    // Sounds. data: an encoded file, copied, read by the registered decoders; one none takes, or of more than
    // 2 channels, fails.
    COG_THREADSAFE cog_sound (*sound_create)(cog_resource res, cog_bytes data, const cog_sound_desc *desc);
    // Reads the traits of the sound at path, a loader's traits or "<path>.traits" read by fs_api->resource_read, into
    // desc: JSON, {"stream": true}, always streamed, or false, never; left out, desc's own stays. traits.ptr NULL, as
    // where there are none, leaves it whole. What cog does not know is skipped, logged as a warning with its line, but
    // for a game's own traits, under "game". False where they are no JSON or hold a wrong value: res's id has failed,
    // logged with the traits' path and the line, desc is of no use, and a create into the id makes nothing.
    COG_THREADSAFE bool (*sound_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_sound_desc *desc);
    COG_THREADSAFE float (*sound_get_duration)(cog_sound sound);   // seconds; 0 until it reads READY
    COG_THREADSAFE cog_resource_state (*sound_get_state)(cog_sound sound);   // PENDING until decoded, or opened if streamed; FAILED if not
    COG_THREADSAFE cog_sound (*sound_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*sound_destroy)(cog_sound sound);   // stops its voices
```

### Voices

```c
    // Voices. While the loop is paused and no step runs, all that plays holds its place, and the calls made meanwhile,
    // a play or a stop among them, take effect once the loop goes on or steps.
    COG_THREADSAFE cog_voice (*sound_play)(cog_sound sound, const cog_voice_desc *desc);   // desc may be NULL; a voice of a sound still loading starts once it is ready; 0 if the sound failed or the bus is destroyed
    COG_THREADSAFE cog_voice (*voice_create)(cog_sound sound, const cog_voice_desc *desc);   // as sound_play, but silent until played; it stays when its sound ends, until destroyed
    COG_THREADSAFE void (*voice_play)(cog_voice voice);   // from the start, at its volume, also while playing, cutting what it played; its pitch, pan, position and pause kept
    COG_THREADSAFE void (*voice_destroy)(cog_voice voice);   // stops it at once; its handle goes stale
    COG_THREADSAFE void (*voice_stop)(cog_voice voice, float fade_seconds);   // fades to silence, then ends it, a created one ready to play again; at once if paused or not yet started
    COG_THREADSAFE void (*voice_set_volume)(cog_voice voice, float volume, float fade_seconds);   // fades from the volume now; ignored while a stop fades
    COG_THREADSAFE void (*voice_set_pitch)(cog_voice voice, float pitch);   // more than 0: 2 is an octave up, in half the time
    COG_THREADSAFE void (*voice_set_pan)(cog_voice voice, float pan);
    COG_THREADSAFE void (*voice_set_position)(cog_voice voice, cog_vec3 position);   // a spatial voice's; never its pitch: no doppler
    COG_THREADSAFE void (*voice_set_paused)(cog_voice voice, bool paused);   // silent, holding its place and its fade
    COG_THREADSAFE bool (*voice_is_playing)(cog_voice voice);   // from its play until it ends, paused or not
```

### Buses

```c
    // Buses: a tree under the master bus.
    COG_THREADSAFE cog_bus (*bus_create)(cog_bus parent);   // 0 = under master; 0 if parent is destroyed
    COG_THREADSAFE void (*bus_destroy)(cog_bus bus);   // stops its voices; child buses move to its parent; 0, the master, stays
    COG_THREADSAFE void (*bus_set_volume)(cog_bus bus, float volume, float fade_seconds);   // 0 = master; a voice plays at its volume times its buses'
    COG_THREADSAFE void (*bus_set_paused)(cog_bus bus, bool paused);   // holds every voice and bus under it; their own pauses stay
```

### Listener

```c
    // Listener for spatial voices, facing -Z with +Y up as a camera does; usually the camera.
    COG_THREADSAFE void (*set_listener)(cog_vec3 position, cog_quat orientation);
```

### Tests

The mix a test with `cog_test_desc`'s `no_audio` pulls, from its body (see Tests, at the end, and Testing in architecture.md). Each call applies the queued calls first. Outside the body, as `platform_api->test_body_ok` checks, without `no_audio`, or on headless audio, which mixes nothing, it fails and renders nothing. On the web it waits for the browser to render the mix through JSPI, and in a browser without JSPI it traps.

```c
    // Tests: with cog_test_desc's no_audio, renders the next frames of the mix into samples, interleaved stereo at
    // 48 kHz, from cog_test_run's body. Silence while the app is suspended, or the loop paused, its voices holding
    // their places. Returns the frames written.
    uint32_t (*test_render)(float *samples, uint32_t frames);
```

### What plays

The voices there are and what each plays, for a game's own list of them or an agent's (see audio_voices, below), appended at the struct's end in 2.1.0.

```c
    // What there is to hear. A bus or a sound destroyed takes its voices off at once.
    COG_THREADSAFE uint32_t (*get_voices)(cog_voice *out_voices, uint32_t capacity);   // those there are, in the order made, created ones that are silent too: fills up to capacity, 0 for none, and returns how many there are
    COG_THREADSAFE bool (*voice_get_info)(cog_voice voice, cog_voice_info *out_info);   // false for a voice that is gone, out_info left as it was
    COG_THREADSAFE bool (*has_output)(void);   // a device to play on: true until the first voice, which opens it, finds none; false on headless, in a test with no_audio and in native single-thread mode
} cog_audio_api;
```

### Its name, version and getter

Its name, version and getter, and its plugins' register functions, builtin's, which `cog_plugin_register_builtins` calls after network's, and headless's, called in builtin's place (see Headless in architecture.md), each of which registers audio's loaders, by Resources' rules: `"*.opus"`, `"*.ogg"`, `"*.mp3"` and `"*.wav"` as sounds, streamed when the sound is longer than `COG_SOUND_STREAM_SECONDS`, whatever its format, or as the file's traits say, read by `sound_read_traits`. Each loader gets audio from the registry, so an audio composed in cog's place is the one whose creates it calls; a composition without audio registers none of them, and its sound files load as core's `"*"` loads any file. `cog_audio_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_AUDIO_API         "cog.audio"
#define COG_AUDIO_API_VERSION COG_VERSION_NUM(3, 0, 0)

const cog_audio_api *cog_audio_api_get(void);   // the registered audio at this header's version, or NULL

// Registers audio's plugin, which cog_plugin_register_builtins does after network's: cog's audio, under COG_AUDIO_API,
// in the place of whatever is there, and audio's loaders for "*.opus", "*.ogg", "*.mp3" and "*.wav". Requires core and platform.
void cog_audio_builtin_register(void);

// Registers headless audio's plugin, called in the builtin's place, never after it: an audio that plays nothing, for a
// server, a tool or a test with no sound card, and the same loaders. Sounds decode, and voices start,
// loop, fade, pause and end as builtin's, moving on by platform_api->loop_time once a frame. Requires core and platform.
void cog_audio_headless_register(void);

// Registers audio's tool for agents, audio_voices, with MCP: called after MCP's plugin is registered and before cog_run;
// without MCP registered it ends the game with a fatal log. A game that does not call it links none of it. Requires
// audio and mcp.
void cog_audio_mcp_register(void);
```

`audio_voices`, the tool, tells an agent what plays, each voice with its sound's file, its place and its length, and the last 32 that ended, each with the updates it began and ended at. It keeps those itself, looking once a frame between updates, so a sound shorter than a frame may be missed. See architecture.md, MCP, cog's tools.

**Requires:** core, platform, and for its tool mcp. **Uses if present:** none.

## decoder

In `cog/decoder.h`, which includes `cog/core.h` and, for `cog_gfx_format`, `cog/plugins/gfx.h`.

The decoders, each of which reads one format of image or sound. They are no api and no plugins: plain exports, with nothing to get from the registry and no version. A game registers those it needs beside its plugins, all of cog's with `cog_decoder_register_builtins()` or one by one, `cog_decoder_register_png()`, and a static or web game then links no other. It may add one of its own, asked before cog's, and it reads files through them itself. A decoder tells a file by its bytes, never by a name. See architecture.md, Decoders.

```c
typedef enum cog_decoder_answer {
    COG_DECODER_NOT_MINE,   // the bytes are another format's: the next decoder is asked
    COG_DECODER_BROKEN,     // its format, but it cannot be read: why holds the reason
    COG_DECODER_WORKING,    // not yet: the same call is made again later, with the same arguments
    COG_DECODER_DONE
} cog_decoder_answer;

#define COG_DECODER_WHY_SIZE 256

// What a read of an image gives. All zero before the first call. One thread's at a time.
typedef struct cog_decoded_image {
    cog_size       size;            // the top mip's
    cog_gfx_format format;          // RGBA8, straight alpha, rows from the top; or a compressed one, never an sRGB form
    uint32_t       mip_count;       // 1 for RGBA8; what the file holds for a compressed one
    uint8_t       *data;            // the mips one after another, the largest first, tightly packed, from core_api->alloc;
                                    // NULL while the browser keeps the image
    size_t         data_size;
    uint32_t       browser_image;   // on the web, cog.js's number of the image the browser keeps; else 0. cog's alone sets it
    void          *state;           // the decoder's own, from its first call to its release
    const void    *decoder;         // cog's: which decoder reads it
    char           why[COG_DECODER_WHY_SIZE];   // a phrase, for any answer but WORKING and DONE
} cog_decoded_image;

// A decoder of images, a game's own. Its functions are called from any thread, for several files at once.
typedef struct cog_image_decoder {
    const char *name;               // the format's, "AVIF"
    void       *payload;
    // Looks at the file's first bytes, never empty, and answers. NOT_MINE leaves image as it was, and after WORKING is
    // BROKEN. BROKEN writes why; one left empty reads "the AVIF does not decode". WORKING keeps what it needs in state,
    // and sets nothing else. DONE fills size to data_size.
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_bytes file, cog_decoded_image *image);
    // Lets state go, once, after any answer but NOT_MINE; cog frees data. NULL where it keeps none.
    COG_THREADSAFE void (*release)(void *payload, cog_decoded_image *image);
} cog_image_decoder;

// What a read of a whole sound gives. All zero before the first call. One thread's at a time.
typedef struct cog_decoded_sound {
    uint32_t channels;              // 1 or 2
    uint32_t sample_rate;           // the file's
    uint64_t frame_count;           // exact, at sample_rate
    float   *samples;               // frame_count of channels, interleaved, from core_api->alloc; NULL while the browser
                                    // keeps the sound
    uint32_t browser_sound;         // on the web, cog.js's number of the sound the browser keeps; else 0. cog's alone sets it
    void    *state;                 // cog's, while it reads or the browser keeps the sound
    char     why[COG_DECODER_WHY_SIZE];     // a phrase, for any answer but WORKING and DONE
} cog_decoded_sound;

// A sound open to be read on. All zero before the first call, but for a frame_count already known, which is taken as it
// is, so that a second stream of a file does not look for its length again. One thread's at a time.
typedef struct cog_sound_stream {
    uint32_t    channels;           // 1 or 2
    uint32_t    sample_rate;        // the file's
    uint64_t    frame_count;        // exact, at sample_rate, though a damaged file may give fewer, or more
    void       *state;              // the decoder's own, from its open to its close
    const void *decoder;            // cog's: which decoder reads it
    char        why[COG_DECODER_WHY_SIZE];  // a phrase, for any answer but WORKING and DONE, and for a rewind that fails
} cog_sound_stream;

// A decoder of sounds, a game's own, which reads a whole sound through the same four. Its functions are called from any
// thread, for several files at once, but one stream's one at a time.
typedef struct cog_sound_decoder {
    const char *name;               // the format's, "FLAC"
    void       *payload;
    // Looks at the file's first bytes, never empty, and answers. The file stays where it is until close. NOT_MINE leaves
    // stream as it was, and after WORKING is BROKEN. BROKEN writes why; one left empty reads "the FLAC does not decode".
    // WORKING keeps what it needs in state, and sets nothing else. DONE fills channels, the file's own, however many,
    // since cog refuses more than 2, sample_rate, and frame_count, but one there already is kept.
    COG_THREADSAFE cog_decoder_answer (*open)(void *payload, cog_bytes file, cog_sound_stream *stream);
    // Writes the next frames to out, which holds frames of them, at least 1, interleaved, and to out_frames, 0 before the
    // call, how many. DONE gives 1 or more, or 0 at the end; WORKING none yet; and BROKEN, with why, those before the
    // fault. NOT_MINE is taken as BROKEN.
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                              uint32_t *out_frames);
    // Goes back to the first frame, at once: the reads after it may be WORKING. False, with why, where it cannot.
    COG_THREADSAFE bool (*rewind)(void *payload, cog_sound_stream *stream);
    // Lets state go, once, after any answer of open's but NOT_MINE. NULL where it keeps none.
    COG_THREADSAFE void (*close)(void *payload, cog_sound_stream *stream);
} cog_sound_decoder;

// Registering: called only on main()'s thread, before cog_run or cog_test_run, before or after the plugins.

// Registers every decoder of cog's, each as its own call below does. cog_plugin_register_builtins registers none.
void cog_decoder_register_builtins(void);

// Registers one of cog's alone, and a static or web game links no other. On the web an image's is the browser's, but for
// KTX2's, which decodes nothing: it gives the file's blocks, BC1, BC4, BC5, BC7 or ASTC 4x4, 6x6 or 8x8, with the mips
// it holds, and never whether the file says sRGB. Its KTX2 is one 2D image of whole blocks, with no zstd or zlib inside.
// A sound's reads a whole one by the browser there, and a stream too, which needs a secure context, but for a WAV's,
// which cog reads from the file. Registering one again does nothing.
void cog_decoder_register_png(void);
void cog_decoder_register_jpeg(void);
void cog_decoder_register_webp(void);
void cog_decoder_register_ktx2(void);
void cog_decoder_register_opus(void);     // Ogg Opus, preferred; not in WebM or MP4
void cog_decoder_register_vorbis(void);   // Ogg Vorbis
void cog_decoder_register_mp3(void);      // on the web not one of Layer I or II, nor of a free format's bitrate
void cog_decoder_register_wav(void);      // and RIFX, RF64, Wave64 and AIFF

// Registers the game's own, asked in the order registered, before any of cog's. The struct is copied; its name and what
// its payload points to are not, and stay valid until the process ends, since a background job may still be reading as
// cog_run returns. One with no name or no read does nothing and sets the last error.
void cog_decoder_register_image(const cog_image_decoder *decoder);

// Registers the game's own decoder of sounds, as cog_decoder_register_image does one of images. One with no name, open,
// read or rewind does nothing and sets the last error.
void cog_decoder_register_sound(const cog_sound_decoder *decoder);

// Reads a whole image through the first decoder that takes it. file stays valid until the answer is not WORKING, which
// on the web it is until the browser has answered, but under cog_test_run, which waits for it in place.
// NOT_MINE: no registered decoder takes it, why naming the call to add where cog knows the format.
// After WORKING and DONE the caller releases image; after NOT_MINE and BROKEN it holds nothing but why. The answer and
// why are the caller's: nothing is logged, and no last error is set. A JPEG's EXIF orientation is applied on the web, by
// the browser, and not natively, so art is saved without one. An animated WebP is BROKEN natively, and on the web may
// read as its first frame.
COG_THREADSAFE cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image);

// Has a DONE image's data in the game's memory: at once true where it is there, as it always is natively; on the web
// copied from the browser, which lets its image go, alpha exact and the colours of nearly transparent pixels rounded.
// False, with why, where the browser does not give it, or image holds none.
COG_THREADSAFE bool cog_decoder_take_pixels(cog_decoded_image *image);

// Lets go of what a read gave, once, or gives up one still WORKING, and zeroes image. data goes with it: to keep it, set
// the field NULL first, and free it with core_api->free. An image all zero is left so.
COG_THREADSAFE void cog_decoder_release_image(cog_decoded_image *image);

// Reads an 8-bit PNG, RGB or RGBA, to its exact bytes on every system, for numbers kept in a picture, such as a splat
// map's weights: a browser's decoder, and so cog_decoder_read_image on the web, may have multiplied its first three
// channels by the fourth. Needs no decoder registered. RGBA8, one mip, its data in the game's memory; a fourth channel
// the file lacks reads 0. The answers, and what is valid until when and released, are cog_decoder_read_image's: on the
// web it is WORKING until the browser has unpacked the file. NOT_MINE for what is no PNG. BROKEN, with why, for a
// palette, a grey, a 16-bit or an interlaced one, and for one that is damaged.
COG_THREADSAFE cog_decoder_answer cog_decoder_read_exact_png(cog_bytes file, cog_decoded_image *image);

// Reads a whole sound through the first decoder that takes it, as cog_decoder_read_image reads an image: the same
// answers, and what the caller releases after each. A file that ends short of the length it told has the frame_count
// that came. BROKEN too: a sound of more than 2 channels, whichever decoder read it, since cog mixes none down, or of
// a sample rate of 0, neither of which the browser is handed on the web. There frame_count and sample_rate are the file's
// own, read from its header, until the samples are taken; the browser may give others of a damaged file.
COG_THREADSAFE cog_decoder_answer cog_decoder_read_sound(cog_bytes file, cog_decoded_sound *sound);

// Has a DONE sound's samples in the game's memory: at once true where they are there, as they always are natively; on the
// web copied from the browser, which lets its sound go. The browser's are at 48 kHz, and sample_rate and frame_count
// become theirs. False, with why, where memory does not hold them, or sound holds none.
COG_THREADSAFE bool cog_decoder_take_samples(cog_decoded_sound *sound);

// Lets go of what a read gave, once, or gives up one still WORKING, and zeroes sound. samples go with it: to keep them,
// set the field NULL first, and free them with core_api->free. A sound all zero is left so.
COG_THREADSAFE void cog_decoder_release_sound(cog_decoded_sound *sound);

// Opens a sound to be read on in pieces, through the first decoder that takes it. The answers are a read's, but file
// stays valid until the stream is closed. After WORKING and DONE the caller closes stream; after NOT_MINE and BROKEN,
// which a sound of more than 2 channels or of a sample rate of 0 is, there is nothing to close.
COG_THREADSAFE cog_decoder_answer cog_decoder_open_sound(cog_bytes file, cog_sound_stream *stream);

// Reads the next frames of an open stream into out, which holds frames of them, at least 1, times its channels: how many
// in out_frames. DONE gives 1 or more, fewer than asked being no end, and 0 at the end; WORKING gives 0, and is called
// again later. BROKEN, with why, gives those before the fault, and the stream is then only closed. Nothing stops it at
// frame_count: the caller does, as a whole read and audio do.
COG_THREADSAFE cog_decoder_answer cog_decoder_read_stream(cog_sound_stream *stream, float *out, uint32_t frames,
                                                          uint32_t *out_frames);

// Goes back to an open stream's first frame, so that the reads after it give the same frames again, though they may be
// WORKING first. False, with why, where the decoder cannot.
COG_THREADSAFE bool cog_decoder_rewind_stream(cog_sound_stream *stream);

// Closes a stream, open or still WORKING, once, and zeroes it. One all zero is left so.
COG_THREADSAFE void cog_decoder_close_stream(cog_sound_stream *stream);
```

A read that may still be working is called again later with the same arguments, usually the next frame: natively only a decoder of the game's own answers so, on the web each of cog's does for a whole file, but KTX2's. A job's item returns false meanwhile, and runs again.

**Requires:** core, for a read. **Uses if present:** none.

## json

In `cog/json.h`, which includes `cog/core.h`.

A reader and a writer of JSON for a game's own files, its levels, its server's answers, and for cog's modules. They are no api and no plugin: plain exports, as the decoders are, with nothing to register, and a static or web game that calls none of them links none. The caller walks the file once, in its order, and reads or skips each value where it stands. Nothing is kept and nothing allocated: the bytes stay the caller's, and outlive the reading. The first thing wrong stops it, so the caller checks once, at the end. The writer adds one value after another to a text of its own, which the caller frees. See architecture.md, JSON.

```c
typedef enum cog_json_type {
    COG_JSON_NONE,   // no value: none is due, or what is there begins none
    COG_JSON_NULL,
    COG_JSON_BOOL,
    COG_JSON_NUMBER,
    COG_JSON_STRING,
    COG_JSON_ARRAY,
    COG_JSON_OBJECT
} cog_json_type;

#define COG_JSON_MAX_DEPTH 64   // how many objects and arrays may be inside one another; one more is a problem
#define COG_JSON_PROBLEM_SIZE 256

// A string or a field's name as it stands in the file: the bytes between its quotes, not terminated, its escapes not
// read. cog_json_is_equal and cog_json_copy_string read them. It points into the file.
typedef struct cog_json_string { const char *ptr; size_t size; } cog_json_string;

// A reading of one file: where it stands, and the first problem. A game reads problem alone. It is a plain value with
// nothing to free, and a copy of it reads on by itself from where it was copied, with the same lines, so a copy made
// where a value is due keeps the value's place, to be read later and in any order.
typedef struct cog_json {
    char        problem[COG_JSON_PROBLEM_SIZE];   // "line 12: expected , or }", cut to fit; "" while nothing is wrong
    const char *file, *file_end; // its bytes. This and the rest are cog's
    const char *at;              // what is not read yet
    const char *latest;          // what cog_json_get_line gives the line of
    uint64_t    objects;         // a bit for each object or array at is inside, the innermost lowest: 1 for an object
    uint32_t    depth;           // how many they are
    bool        is_first;        // nothing of the innermost has been taken yet, so no comma is due
    bool        is_value_due;    // the next call reads or skips a value
} cog_json;

// Begins reading a file, its one value due. Nothing is copied or allocated: the bytes stay valid until the last call on
// the reading, and for as long as a cog_json_string it gave is used. One thread's at a time.
COG_THREADSAFE cog_json cog_json_open(cog_bytes file);

// Ends the reading, and is where it is checked: true where the file held one value, read or skipped to its end, with
// nothing after it but spaces. False with problem set by the first thing wrong, whenever it was. After that every read
// has given zero and every loop has ended, so a caller checks nothing before.
COG_THREADSAFE bool cog_json_close(cog_json *in);

// Begins the object or the array that is due, whose fields or items are then taken one after another, until there is no
// other: a loop left early leaves the reading inside, and what follows is a problem.
COG_THREADSAFE void cog_json_begin_object(cog_json *in);
COG_THREADSAFE void cog_json_begin_array(cog_json *in);

// Takes the next field's name, its value then due: read or skipped, once, before the next is taken, else that is a
// problem. False at the object's end, which it takes, or once something is wrong. The fields come in the file's order,
// one of a name given twice coming twice.
COG_THREADSAFE bool cog_json_take_field(cog_json *in, cog_json_string *name);

// Takes the array's next item, a value then due, as cog_json_take_field takes an object's field.
COG_THREADSAFE bool cog_json_take_item(cog_json *in);

// What kind of value is due, which stays so.
COG_THREADSAFE cog_json_type cog_json_get_type(cog_json *in);

// Each reads the value due. One of another kind is a problem, and gives false, 0 or an empty string.
COG_THREADSAFE void cog_json_read_null(cog_json *in);
COG_THREADSAFE bool cog_json_read_bool(cog_json *in);
// The nearest float or, rarely, the one beside it; one written with 9 digits, as "%.9g" does, reads back the same. One
// past a float's range is a problem, and one too small for it is 0.
COG_THREADSAFE float cog_json_read_float(cog_json *in);
// The nearest double, as strtod gives; one written with 17 digits, as "%.17g" does, reads back the same. One past a
// double's range is a problem, and one too small for it is 0. Slower than a float's, and a static or web game that does
// not call it links none of it.
COG_THREADSAFE double cog_json_read_double(cog_json *in);
// Exact. One the type does not hold is a problem, and so is one written with a fraction or an exponent, such as 1.0.
COG_THREADSAFE int64_t cog_json_read_int64(cog_json *in);
COG_THREADSAFE uint64_t cog_json_read_uint64(cog_json *in);
// As it stands in the file, its escapes not read: see cog_json_string.
COG_THREADSAFE cog_json_string cog_json_read_string(cog_json *in);

// Passes over the value due, whatever it is, with all inside it, checked to be JSON as what is read is.
COG_THREADSAFE void cog_json_skip(cog_json *in);

// Whether a string or a name, its escapes read, is text, which is terminated and in UTF-8. Nothing is copied.
COG_THREADSAFE bool cog_json_is_equal(cog_json_string string, const char *text);

// Copies a string or a name that in gave, its escapes read, terminated, into copy, which holds size bytes, at least 1,
// and returns how many it took but for the terminator. string.size + 1 always hold it. One that does not fit, or holds
// what no terminated UTF-8 does, a \u0000 or half a surrogate pair, is a problem, and gives "" and 0, as any string
// does once something is wrong.
COG_THREADSAFE size_t cog_json_copy_string(cog_json *in, cog_json_string string, char *copy, size_t size);

// Adds a problem of the caller's, formatted as printf does, which stops the reading as any other: "line 40: no component
// named 'turet'", the line cog_json_get_line's. Where one was found before, it does nothing.
COG_THREADSAFE void cog_json_fail(cog_json *in, const char *fmt, ...);

// The line, from 1, of what was reached last: a field's name, an item, a value, an object's or an array's end, or the
// problem. For a warning, which stops nothing. It counts from the file's start at each call.
COG_THREADSAFE uint32_t cog_json_get_line(const cog_json *in);

// A text of JSON being written: one value, most often an object or an array, and what is inside it, with no spaces. It
// begins zeroed, with nothing to open, and a game reads ptr and size once it has ended what it began. ptr is
// core_api->alloc's, NULL until something is written, and the game's to free with core_api->free. One thread's at a
// time.
//
// Each call below adds one value, after a comma where one is due. name is its field's in an object, and NULL in an
// array and for the outermost value. Both strings are terminated and in UTF-8. What does not fit where it is written, a
// name in an array, none in an object, an end of what is not begun, one more than COG_JSON_MAX_DEPTH inside one
// another, or a second outermost value, is left out and sets the last error.
typedef struct cog_json_writer {
    char    *ptr;        // what is written so far, terminated
    size_t   size;       // but for the terminator
    size_t   capacity;   // this and the rest are cog's
    uint64_t objects;    // a bit for each object or array that is open, the innermost lowest: 1 for an object
    uint32_t depth;      // how many they are
} cog_json_writer;

// Begins an object or an array, whose fields or items the calls after it add until it is ended.
COG_THREADSAFE void cog_json_writer_begin_object(cog_json_writer *out, const char *name);
COG_THREADSAFE void cog_json_writer_end_object(cog_json_writer *out);
COG_THREADSAFE void cog_json_writer_begin_array(cog_json_writer *out, const char *name);
COG_THREADSAFE void cog_json_writer_end_array(cog_json_writer *out);

COG_THREADSAFE void cog_json_write_null(cog_json_writer *out, const char *name);
COG_THREADSAFE void cog_json_write_bool(cog_json_writer *out, const char *name, bool value);
// In few digits, that read back as the same number: 0.1 is written 0.1. NaN and the infinities, which JSON lacks, are
// written null.
COG_THREADSAFE void cog_json_write_float(cog_json_writer *out, const char *name, float value);
COG_THREADSAFE void cog_json_write_double(cog_json_writer *out, const char *name, double value);
// Every digit. Another reader than cog's may lose the last ones of a number past 2 to the 53rd.
COG_THREADSAFE void cog_json_write_int64(cog_json_writer *out, const char *name, int64_t value);
COG_THREADSAFE void cog_json_write_uint64(cog_json_writer *out, const char *name, uint64_t value);
// Escaped as JSON asks, and null for NULL. A byte that is not UTF-8 is written as U+FFFD.
COG_THREADSAFE void cog_json_write_string(cog_json_writer *out, const char *name, const char *value);
// A value that is JSON already, copied as it is and not checked.
COG_THREADSAFE void cog_json_write_json(cog_json_writer *out, const char *name, cog_bytes json);
```

**Requires:** core, for a writer; none to read. **Uses if present:** none.

## gltf

In `cog/gltf.h`, which includes `cog/core.h` and `cog/plugins/scene.h`.

The loader of glTF models, `.glb` and `.gltf`. It is no api and no plugin: three plain exports, the first of which `cog_plugin_register_builtins_3d` calls and `cog_plugin_register_builtins` does not, and a static or web game that does not register it links none of it. A model is had and put into a world as any prefab (see ecs, Prefabs). See architecture.md, Models.

```c
// Registers the loader of glTF 2.0 models with core, for "*.gltf" and "*.glb": each a prefab, had by
// ecs_api->prefab_get, with its meshes, materials and the images inside it under sub-ids, "hero.glb#mesh/3/0",
// "hero.glb#material/2" and "hero.glb#image/3", with its skeletons, its skins and its motions, "hero.glb#skeleton/0",
// "hero.glb#skin/0" and "hero.glb#motion/Walk", with the lists of its levels of detail, the artist's or cog's,
// "hero.glb#mesh_lods/3/0" and "hero.glb#material_lods/3/0", and with its lights, a cog_light each, their intensities
// times light_scale, of cog_gltf_settings below. cog_plugin_register_builtins_3d calls it.
// It needs core registered before it, and ecs, scene and gfx by the time a model loads. Without mesh_anim a model's
// bones are plain nodes, and its meshes have no morph targets. Images are read by the decoders the game registers. See
// architecture.md, Models.
void cog_gltf_loader_register(void);

// How models load, for the whole game. What a new game has is beside each field. A model's traits have a key for each,
// of the same name and range, which stands in its place for that model, "mesh_lods" an object of its fields, one by one,
// whose "errors" is an array as long as its count: {"mesh_lods": {"errors": [0.01, 0.05], "least_triangles": 500}}.
typedef struct cog_gltf_settings {
    bool                   make_mesh_lods;   // whether simpler levels of detail are made of meshes that have none; true
    cog_mesh_lods_settings mesh_lods;        // how
    // What the intensities of a file's lights are multiplied by, 0 or more, 0 = they are left out: 1/683 makes Blender's
    // watts of glTF's lumens, and 1 is for a file exported as Unitless. 1/683
    float                  light_scale;
    // How bright a white surface that faces a lamp with no range of its own is, as a part of full white, where its range
    // is made to end, above 0 and up to 1: at a hundredth of it the lamp reaches 10 times as far. 0.01
    float                  light_range_end;
    // How much of what is behind it the clearest glass still covers, 0 to 1: at 0 it is not seen, its highlights gone
    // with it, and at 1 no glass is see-through. 0.25
    float                  least_glass_cover;
    // Keys a second that a CUBICSPLINE curve is turned into, above 0, and no more than 31 between two of the file's. 60
    float                  curve_rate;
} cog_gltf_settings;

COG_STATIC_ASSERT(sizeof(cog_gltf_settings) == 64 && offsetof(cog_gltf_settings, mesh_lods) == 4 &&
                  offsetof(cog_gltf_settings, light_scale) == 48, "cog_gltf_settings' layout");

// For models whose file is read from now on: one still loading as it is called may go by either, and one loaded stays as
// it is, through a device loss too. Refused whole, with the last error and nothing changed, for a field outside its
// range, not finite, and for NULL. A struct filled from nothing is not the defaults: begin from
// cog_gltf_loader_get_settings. Both need core registered, and no loader. See architecture.md, Models.
COG_THREADSAFE void cog_gltf_loader_set_settings(const cog_gltf_settings *settings);
COG_THREADSAFE cog_gltf_settings cog_gltf_loader_get_settings(void);   // what was last set, or the defaults
```

**Requires:** core, as it registers; ecs, scene and gfx as a model loads, which fails, naming the one missing, in a composition without it; and fs, through which its files are read. **Uses if present:** none.

## ecs

The api's header, in `cog/plugins/ecs.h`, which includes `cog/core.h`, `cog/json.h` and `cog/math.h`.

Worlds of entities and their components, stored in archetype tables of 16 KiB chunks, walked by queries a chunk at a time, and changed in batches through command buffers. ecs knows nothing of drawing, of scenes or of scene's components, which scene registers and whose tree it keeps. A world is not thread-safe: no world call runs beside another on the same world, nor beside a walk or a render that reads it; taking, discarding and submitting a command buffer are the exceptions, sharing a mutex per world with draining. ecs is an api, `cog_ecs_api`, got as `ecs_api` from the registry by `cog_ecs_api_get()`, its fields named in this section by that pointer, `ecs_api->query_chunks`. A call's log lines name it by its field, as `ecs_api->world_drain_buffers: ...`. Every other module reaches ecs through the registry, so a wrapper of ecs sees the queries scene and ui walk and the commands they record. See architecture.md, ECS and Plugins.

### Its types and constants

Outside the struct. `cog_chunk_column` and `cog_chunk_ids` are `static inline`, readers of a chunk the game calls per chunk and term, which cross no registry, and so is `cog_entity_equal`. ecs publishes its storage too, for its readers of a world's records, tables and chunks and its stamps (see Its name, version and getter), which a plugin over a world, as scene and ui are, runs per entity, where a call through the api would cost too much: a world's head, which `ecs_api->world_head` gives, its index of records, each an entity's table, chunk and row, a table's layout, the same in each of its chunks, and a chunk's head, its row count and its versions. Only ecs writes them, but for a component's values, which may be written as a query's are, and a chunk's versions, which a plugin raises with `cog_chunk_stamp` and `cog_record_stamp` at a version it took with `ecs_api->world_take_version`.

```c
typedef struct cog_world          { uint64_t id; } cog_world;
typedef struct cog_entity         { uint32_t index, generation; } cog_entity;   // {0} = none
typedef uint32_t                  cog_component;   // dense, in registration order; 0 = none
typedef struct cog_query          { uint64_t id; } cog_query;
typedef struct cog_command_buffer { uint64_t id; } cog_command_buffer;
typedef struct cog_prefab         { uint64_t id; } cog_prefab;   // a resource's handle; {0} = none

// Queries: kept, made once. A term without flags requires its component.
#define COG_TERM_OPTIONAL (1u << 0)   // may lack it
#define COG_TERM_WITHOUT  (1u << 1)   // must lack it
#define COG_TERM_READONLY (1u << 2)   // its column is not stamped
#define COG_TERM_CHANGED  (1u << 3)   // only chunks where it changed since the query's previous walk
#define COG_TERM_REMOVED  (1u << 4)   // only rows that lost it, with their last values

typedef struct cog_term {
    cog_component component;
    uint32_t      flags;   // COG_TERM_*
} cog_term;

#define COG_NO_COLUMN UINT32_MAX   // a term's offset where the chunk's table lacks it, or excludes it

// A chunk of rows: the entity ids' column, then each term's, at offsets from base fixed per table. A term's stride is
// its component's size; a tag's column has size 0, at offset 0.
typedef struct cog_chunk {
    void           *base;        // the chunk's block
    uint32_t        count;       // rows 0..count-1, all live
    const uint32_t *offsets;     // from base: the ids' column, then each term's in order; COG_NO_COLUMN where it has none
    uint8_t         unchanged;   // set by the game before its next world call: the chunk is not stamped
} cog_chunk;

void *cog_chunk_column(const cog_chunk *chunk, uint32_t term);   // the term's column; NULL for COG_NO_COLUMN
cog_entity *cog_chunk_ids(const cog_chunk *chunk);   // its rows' entity ids

bool cog_entity_equal(cog_entity a, cog_entity b);   // the same index and generation

// ecs's storage, published for the inline readers after the struct, which a plugin over a world runs per entity, where
// a call through the api would cost too much: a world's head, its records, its tables and their chunks. ecs alone
// writes them, but for a component's values, written as a query's are, and a chunk's versions, which cog_chunk_stamp
// and cog_record_stamp raise.
#define COG_WORLD_PAGE_RECORDS 1024u   // records per page of a world's index

typedef struct cog_table cog_table;

// What a chunk's block, a cog_chunk's base, begins with: its row count and its versions, one per component of its
// table, in the table's order, each the world's version at the last stamp of that column.
typedef struct cog_chunk_head {
    void     *allocation;         // ecs's own
    uint32_t  count;              // rows 0..count-1, all live
    uint32_t  version_capacity;   // ecs's own
    uint64_t *versions;
} cog_chunk_head;

// A table's layout, the same in each of its chunks: its components, ascending, each column's offset from a chunk's
// block and its component's size, and the rows a chunk holds.
struct cog_table {
    cog_component *components;        // ascending
    uint32_t      *offsets;           // each component's column, in components' order; 0 for a tag
    uint32_t      *sizes;             // each component's size, in components' order; 0 for a tag
    uint32_t       component_count;
    uint16_t      *columns;           // by component id, up to its last component's: its index in components plus 1, 0 for none
    uint32_t       capacity;          // rows per chunk
};

// An entity's record in its world's index: where its row is.
typedef struct cog_record {
    uint32_t        generation;   // its entity's while reserved or alive, 0 while free
    uint32_t        row;          // in its chunk
    cog_table      *table;        // NULL while reserved: a drain places it
    cog_chunk_head *chunk;
} cog_record;

// What a world begins with: its index, an entity's index to its record, COG_WORLD_PAGE_RECORDS a page; and its
// version, which each world call and ecs_api->world_take_version raise.
typedef struct cog_world_head {
    cog_record **pages;        // published atomically, as reserving ids grows them from any thread
    uint32_t     next_index;   // the first index never given, published atomically after pages
    uint64_t     version;      // the last version a call took
} cog_world_head;

// Copies of a prefab, for ecs_api->command_buffer_instantiate_prefab.
typedef struct cog_prefab_copies {
    cog_prefab           prefab;
    uint32_t             count;
    cog_entity           from;         // {0} = the whole prefab; else one of its entities, which is each copy's root, and all below it
    const cog_component *components;   // given to each copy's root, over the prefab's own
    const void *const   *values;       // values[i]: count values of components[i], packed at its size; NULL, or values NULL, = zeroed
    uint32_t             component_count;
    cog_entity          *roots;        // filled with count ids; NULL = not wanted
    const cog_entity    *parts;        // entities of the prefab, whose ids in each copy are wanted
    uint32_t             part_count;
    cog_entity          *part_ids;     // filled with count * part_count ids, copy by copy in the order of parts; NULL = not wanted
} cog_prefab_copies;
```

### A component's fields

Outside the struct: what a component's fields are, told once to ecs, so that files, saves, an agent's tools and a prefab's copies can hold its values. A table is plain data, which the macros fill in C and C++, and which another language's binding, or a game by hand, may fill as well. See architecture.md, Described components, which has an example.

```c
typedef enum cog_field_kind {
    COG_FIELD_KIND_FLOAT, COG_FIELD_KIND_DOUBLE, COG_FIELD_KIND_BOOL,
    COG_FIELD_KIND_INT8, COG_FIELD_KIND_INT16, COG_FIELD_KIND_INT32, COG_FIELD_KIND_INT64,
    COG_FIELD_KIND_UINT8, COG_FIELD_KIND_UINT16, COG_FIELD_KIND_UINT32, COG_FIELD_KIND_UINT64,
    COG_FIELD_KIND_VEC2, COG_FIELD_KIND_VEC3, COG_FIELD_KIND_VEC4, COG_FIELD_KIND_QUAT, COG_FIELD_KIND_MAT4,
    COG_FIELD_KIND_RECT, COG_FIELD_KIND_INSETS, COG_FIELD_KIND_COLOR,
    COG_FIELD_KIND_ENUM, COG_FIELD_KIND_BITS,
    COG_FIELD_KIND_ENTITY, COG_FIELD_KIND_RESOURCE, COG_FIELD_KIND_STRUCT,
    COG_FIELD_KIND_SPAWN_TIME,
    COG_FIELD_KIND_STRING_REF, COG_FIELD_KIND_STRING_COPY,
    COG_FIELD_KIND_PREFAB
} cog_field_kind;

// One field of a component, or of a struct inside one: a row of its table. The COG_FIELD_* macros below fill it.
typedef struct cog_field {
    const char             *name;
    uint32_t                offset;        // in the component, or in the struct whose table this is
    uint32_t                size;          // of one item
    uint32_t                count;         // 1, or how many items its array has
    uint8_t                 kind;          // a cog_field_kind
    bool                    is_parent;     // this entity is the parent of the one that has the component
    bool                    is_next_sibling;   // this entity is the next one below the same parent
    const char *const      *names;         // an enum's, of 0, 1 and on; bits', of the lowest and on. NULL where one has none
    uint32_t                name_count;
    const struct cog_field *fields;        // a nested struct's own table
    uint32_t                field_count;
    const struct cog_resource_form *form;  // how a file writes a resource in place; NULL = by its id alone
} cog_field;

// What a resource is made from, which a file writes as an object where the resource's id would stand: a text's font,
// string and style. A plugin or a game gives one for a resource of its own by COG_FIELD_RESOURCE_FORM. It all lasts
// until the process ends, as a component's description does.
//
// value is a struct of its giver's own, which fields describes; a field a file leaves out is zero. Its resources are
// loaded for the id being loaded, and may be pending still. Its strings are COG_FIELD_STRING_REF, valid during make
// alone, so make copies what it keeps, and, as read gives them, until the resource changes or goes.
typedef struct cog_resource_form {
    const char      *label;         // names its sub-ids: "text" for "turret.prefab.json#text/0"
    const cog_field *fields;
    uint32_t         field_count;
    uint32_t         size;          // of value
    void            *payload;
    // Creates the resource into res, a sub-id of the id being loaded, inside its loader: a reload calls it again for
    // the same sub-id. False where value makes none, saying why through core_api->fail_at_call, which fails the load at
    // the object's line. One that fails later fails the whole id, as any of its sub-ids does. A world's save read makes
    // one in no loader, into a handle of core_api->new_resource_id with no id, and false leaves the field none.
    COG_THREADSAFE bool (*make)(void *payload, cog_resource res, const void *value);
    // Fills value, zeroed, with what the resource is made from now; false where it cannot tell, as for one gone.
    COG_THREADSAFE bool (*read)(void *payload, uint64_t resource, void *value);
} cog_resource_form;

// What a component's bytes hold. ecs keeps the pointers and copies nothing they point at, so it all lasts until the
// process ends. {0} describes a tag, so that files hold it.
typedef struct cog_component_desc {
    const cog_field *fields;            // what files, saves and copies know of: every entity field the game fills among them
    uint32_t         field_count;
    const cog_field *inspected;         // what tools may read besides, and no file, save or copy knows of
    uint32_t         inspected_count;
    const void      *default_value;     // the whole component's, which a field no file gives takes, kept and not copied; NULL = zeros
} cog_component_desc;

// A row of a component's table, from its struct's type and the field, its name the field's: the field is of the C type
// the macro takes, or an array of it, whose items it counts, and another does not compile, where the compiler can tell.
#define COG_FIELD_FLOAT(type, field)        // float
#define COG_FIELD_DOUBLE(type, field)       // double
#define COG_FIELD_BOOL(type, field)         // bool
#define COG_FIELD_INT8(type, field)         // int8_t
#define COG_FIELD_INT16(type, field)        // int16_t
#define COG_FIELD_INT32(type, field)        // int32_t
#define COG_FIELD_INT64(type, field)        // int64_t
#define COG_FIELD_UINT8(type, field)        // uint8_t
#define COG_FIELD_UINT16(type, field)       // uint16_t
#define COG_FIELD_UINT32(type, field)       // uint32_t
#define COG_FIELD_UINT64(type, field)       // uint64_t
#define COG_FIELD_VEC2(type, field)         // cog_vec2
#define COG_FIELD_VEC3(type, field)         // cog_vec3
#define COG_FIELD_VEC4(type, field)         // cog_vec4
#define COG_FIELD_QUAT(type, field)         // cog_quat
#define COG_FIELD_MAT4(type, field)         // cog_mat4
#define COG_FIELD_RECT(type, field)         // cog_rect
#define COG_FIELD_INSETS(type, field)       // cog_insets
#define COG_FIELD_COLOR(type, field)        // cog_color
#define COG_FIELD_ENTITY(type, field)       // cog_entity
// A cog_entity that is the parent of the one that has the component: one field of the whole process, in the main table
// by itself, in no array and no nested struct.
#define COG_FIELD_PARENT(type, field)
// A cog_entity that is the next one below the same parent, by which a world's save keeps the order: one field of the
// whole process, in the inspected table of the component that has the parent, by itself, in no array and no nested
// struct.
#define COG_FIELD_NEXT_SIBLING(type, field)
// The handle of any resource but a prefab, whatever its type. C's compiler refuses the types of the other macros alone,
// not another struct; C++'s refuses all but another struct of one uint64_t, its id.
#define COG_FIELD_RESOURCE(type, field)
// COG_FIELD_RESOURCE, but a file may write the resource in place, by a pointer to its cog_resource_form, as well as by
// its id.
#define COG_FIELD_RESOURCE_FORM(type, field, form)
// A cog_prefab, naming another prefab whole: held, it loads nothing (ecs_api->prefabs_load).
#define COG_FIELD_PREFAB(type, field)
// An enum, or an integer of any width that holds one, the names of its values 0, 1 and on after the field, NULL where a
// value has none; and an integer of bits, or an enum of them, the names of its bits from the lowest. In C a table with
// names stands at file scope, since they last as long as what is around them.
#define COG_FIELD_ENUM(type, field, ...)
#define COG_FIELD_BITS(type, field, ...)
// A const char *, shared by all that hold it: a literal, or what core_api->string_keep gives. ecs copies the pointer
// and frees nothing.
#define COG_FIELD_STRING_REF(type, field)
// A char *, the entity's own: every command given a value copies its characters, NULL staying NULL, so a literal may be
// given and the caller keeps what it gave; each copy of a prefab has its own; and ecs frees them as the entity, the
// component or the world goes, or a command sets the component. In either table of the desc. In a living entity only
// ecs_api->string_set changes one: what its pointer points at is freed, so a literal, or another entity's, is never
// written there, alone or with the whole value.
#define COG_FIELD_STRING_COPY(type, field)
// A nested struct: its type, and its own table, an array defined before, whose offsets are in that struct.
#define COG_FIELD_STRUCT(type, field, item, table)
// A float ecs fills with the world's time, ecs_api->world_get_time's, as its component comes onto an entity, by a
// creation, an addition or a copy, whatever value was given, as the drain applies it; a set by command, or a write,
// keeps what it is given. A world's save has it as how many seconds ago it was; a prefab's file has none, and its loader
// passes one over. It stands in the main table, in an array or a nested struct too, and its component is described
// before a world's first entity with it.
#define COG_FIELD_SPAWN_TIME(type, field)
```

### Worlds and entities

Its struct, by area, starting here.

```c
// Whether its giver put component on entity itself, as ui a cog_sprite on an element, and not the game. Never called for
// an entity that lacks it. It reads the world and changes nothing.
typedef bool (*cog_component_is_derived_fn)(void *payload, cog_world world, cog_entity entity, cog_component component);

typedef struct cog_ecs_api {
    // Worlds
    cog_world (*world_create)(void);
    void (*world_destroy)(cog_world world);   // and everything it holds; its queries and command buffers go stale;
                                              // a scene over it, which it leaves, is destroyed first
    void (*world_shrink)(cog_world world);    // frees the pooled chunks and the empty tables, moving nothing live
    // The world's head, for the inline readers, its pending stamps landed, as at any world call: NULL for {0} silently,
    // and for a stale world, failing call, unless it is NULL. It stays where it is until the world is destroyed.
    const cog_world_head *(*world_head)(cog_world world, const char *call);
    // Takes the world's next version, for stamps of a plugin's own made with cog_chunk_stamp and cog_record_stamp
    // before its next call: every query walked before sees them as changes, and none walked after. 0 for a stale world.
    uint64_t (*world_take_version)(cog_world world);

    // Entities: an id of another world, or a stale one, is never alive, nor one a command buffer reserved until a drain
    // applies its creation
    bool (*entity_is_alive)(cog_world world, cog_entity entity);
```

### Components

```c
    // Components, registered once per process, so any world may hold any of them; registering is not thread-safe.
    // name: unique, copied, for logs, tools and saves; size: bytes, 0 for a tag, at most what a chunk holds beside its
    // ids. Columns start 64 bytes aligned, so no alignment is given. 0 if the name is NULL, empty or taken, or one a
    // prefab's file uses, "entity", "name", "prefab", "part" and "of", or the size does not fit.
    cog_component (*component_register)(const char *name, uint32_t size);
    bool (*component_info)(cog_component component, const char **name, uint32_t *size);   // false for 0 or an id not registered; either pointer may be NULL
```

### Queries

```c
    // Queries
    cog_query (*query_create)(cog_world world, const cog_term *terms, uint32_t count);   // terms copied; 0 for a component not registered, or a REMOVED term's query whose terms but excluded ones do not fit a chunk's row
    void (*query_destroy)(cog_query query);
    // Every matching chunk that holds rows, in one call, in no promised order; stamps them in each term without
    // COG_TERM_READONLY. A query of a COG_TERM_REMOVED term hands out instead the rows that lost its component since its
    // previous call, or any of its components with several, from a buffer of its own, stamping nothing; one never
    // called grows without bound. The array and what it points to stay valid until the world's next drain or scene
    // update, this query's next call, or the query's or world's destruction.
    // A COG_FIELD_STRING_COPY in a removed row is NULL, whatever it was: its characters went with the component, or are
    // still the living entity's.
    cog_chunk *(*query_chunks)(cog_query query, uint32_t *count);
```

### An entity's components

```c
    // One entity's component: a pointer into its chunk, valid as a query's, or NULL for a stale entity or one without it
    const void *(*entity_read)(cog_world world, cog_entity entity, cog_component component);
    void *(*entity_write)(cog_world world, cog_entity entity, cog_component component);   // stamps as a term would
```

### Command buffers

```c
    // Command buffers: every structural change, recorded by one thread at a time and applied by a drain, in submission
    // order, each in its recording order. Every command takes arrays; a command on an entity no longer alive is dropped.
    COG_THREADSAFE cog_command_buffer (*world_get_command_buffer)(cog_world world);   // from the world's pool
    COG_THREADSAFE void (*command_buffer_discard)(cog_command_buffer buffer);   // unapplied; its reserved ids come free
    // count entities, each with every component given. values[i]: count values of components[i], packed at its size;
    // NULL, or values NULL, = zeroed. entities: given count real ids at once, alive once drained; may be NULL. Refused,
    // entities {0}, for a component not registered or given twice, or a row of them more than a chunk holds beside its
    // id.
    void (*command_buffer_create_entities)(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                           const void *const *values, uint32_t component_count, cog_entity *entities);
    void (*command_buffer_destroy_entities)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count);   // rows only; a node's children become roots
    // values: count values packed at the component's size; NULL = zeroed. Each touches only what it names: adding a
    // component an entity has, or removing or setting one it lacks, does nothing; set_or_add sets it where the entity
    // has it and adds it where it lacks it. An addition making a row more than a chunk holds beside its id is left
    // undone, failing the drain.
    void (*command_buffer_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_remove)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component);
    void (*command_buffer_set)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_set_or_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    COG_THREADSAFE void (*world_submit)(cog_world world, cog_command_buffer buffer);   // queues it for the next drain
    uint32_t (*world_drain_buffers)(cog_world world);   // applies every queued buffer; the number of commands dropped, one per entity
    // Applies a taken buffer's commands at once, as a drain would apply it alone, leaving the world's queue as it is,
    // and empties it, still taken: for a plugin whose calls on entities act at once, applying its own buffer as it
    // records. The number of commands dropped; 0 for a stale buffer, failing call, unless it is NULL.
    uint32_t (*command_buffer_apply)(cog_command_buffer buffer, const char *call);
    // command_buffer_add of several components at once, moving each entity's row once: values[i]: count values of
    // components[i], packed at its size; NULL, or values NULL, = zeroed. One an entity has keeps its value. An addition
    // making a row more than a chunk holds beside its id is left undone whole, none of its components added, failing the
    // drain. Refused for a component not registered or given twice, or a row of them more than a chunk holds.
    void (*command_buffer_add_components)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                          const cog_component *components, const void *const *values, uint32_t component_count);
```

### Components described

```c
    // Components described, once per process each, on the thread that registers: the tables and the default value are
    // kept, not copied. False, the last error saying why and nothing described, for a component not registered or
    // described already, a row outside the component, two rows of one name in one table or across both, a parent where
    // another component has one or a row that cannot be it, and a COG_FIELD_STRING_COPY in one a command has named, whose
    // strings ecs did not copy.
    bool (*component_describe)(cog_component component, const cog_component_desc *desc);
    // A component's description as given, but for default_value, which is the whole component's always, zeros where none
    // was given and NULL for a tag; false for one not described, desc left as it is.
    bool (*component_get_desc)(cog_component component, cog_component_desc *desc);
    // The component registered under that name, for a file that names components; 0 for none, silently, and for NULL.
    cog_component (*component_find)(const char *name);
```

### Prefabs

A prefab is recorded by the commands that put entities into a world, so a function that records into a world's buffer records into a prefab's. See architecture.md, Prefabs, which has an example.

```c
    // Prefabs: entities with their components' values, kept outside any world under one root, which never change once
    // made (architecture.md, Prefabs).
    // A buffer of no world, for prefab_create, or command_buffer_discard: every command records into it as into a
    // world's. world_submit and command_buffer_apply refuse it.
    COG_THREADSAFE cog_command_buffer (*prefab_get_command_buffer)(void);
    // Names an entity of a prefab for prefab_find: copied, the last one given standing, NULL or "" for none. Names may
    // repeat, and a copy carries them into another prefab alone. On a world's buffer it does nothing, silently, so one
    // function records for both.
    void (*command_buffer_set_entity_name)(cog_command_buffer buffer, cog_entity entity, const char *name);
    // Closes a prefab's buffer into a prefab, and takes it whether that fails or not; a world's is refused, and stays the
    // caller's. res: the loader's id's handle, or one from core_api->new_resource_id, then freed by prefab_destroy. The
    // ids given while recording stay good for prefab_find and prefab_read, and are no living entity's. Commands on an
    // entity not of the buffer are dropped, as a drain drops them. {0}, logged with the entity's number, from 1 in the
    // order recorded, and its name, where root is not one of its entities, one is neither the root nor below it by the
    // field described with COG_FIELD_PARENT, parents go round, or a described entity field names an entity that is not
    // the prefab's, a living one included: a target in the world is set on the copy. A loader's id then fails.
    COG_THREADSAFE cog_prefab (*prefab_create)(cog_resource res, cog_command_buffer buffer, cog_entity root);
    COG_THREADSAFE void (*prefab_destroy)(cog_prefab prefab);   // an unmanaged one; an id's is refused
    COG_THREADSAFE cog_prefab (*prefab_get)(const char *id);   // loading the id on first use
    // READY though its meshes are not. recursive: of every prefab it names in a described field too, and those they name:
    // PENDING while any is, then READY, or FAILED where any failed or is not loaded, as those it names are not until
    // prefabs_load is given true.
    COG_THREADSAFE cog_resource_state (*prefab_get_state)(cog_prefab prefab, bool recursive);
    // The first entity of that name in tree order, a parent before its children and siblings in the order recorded:
    // below {0} in the whole prefab, its root included, else among those below that entity, itself left out. {0} for
    // none, and where the prefab is not there or below is not its. One loaded again has new ids, so find them again.
    COG_THREADSAFE cog_entity (*prefab_find)(cog_prefab prefab, cog_entity below, const char *name);
    // An entity's value of a component, {0} standing for the root: never written, and valid until the prefab is
    // unloaded or destroyed. NULL where the entity lacks it or is not the prefab's, and where the prefab is not there;
    // for a tag it has, a pointer with nothing to read at it.
    COG_THREADSAFE const void *(*prefab_read)(cog_prefab prefab, cog_entity entity, cog_component component);
    // Copies of a prefab, or of an entity of it and all below it, with every value, siblings in the order recorded:
    // their roots' ids and those of the parts named at once, alive once drained, and tied to the prefab no longer. A
    // component given replaces the root's whole value, and one the root lacks is added; with no parent given, a copy's
    // root has none, a part's too. A described entity field that names an entity copied names the copy's own, and
    // becomes {0} where that one is left out; one not described keeps the prefab's id, which names nothing alive. from
    // {0} is the whole prefab, so check what prefab_find gave before it goes there; a part {0}, another prefab's or
    // outside what is copied gets {0}. In another prefab's buffer the copies' entities are that prefab's, their names
    // with them, for commands to change as any it recorded, and in a world's they have no names. The command holds the
    // prefab, which may be unloaded or destroyed before the drain, or before the other prefab is closed.
    // False, with nothing recorded and roots and part_ids {0}: silently where the prefab failed, or is not loaded, which
    // starts loading it as prefab_get does, so a later call works; failing the call for a stale prefab or buffer, a from
    // that is not the prefab's, parts NULL for a part_count, a component not registered or given twice, or a root's row
    // more than a chunk holds.
    bool (*command_buffer_instantiate_prefab)(cog_command_buffer buffer, const cog_prefab_copies *copies);

    // A world's time, in seconds, which a COG_FIELD_SPAWN_TIME field takes: 0 until set, and nothing in ecs moves it.
    // scene sets it to its clock as it is made and at each scene_api->update, over what a game gave it; a game without
    // scene sets it before its drain.
    void (*world_set_time)(cog_world world, double seconds);
    double (*world_get_time)(cog_world world);   // 0 for {0} silently, and for a stale world

    // Sets a component's COG_FIELD_STRING_COPY field, ecs_api->string_set(&player->name, "Bob"), through a pointer
    // entity_write or a query gave, or an element of an array of them: copies text, which may be part of what is there,
    // and frees what was there. NULL for none. For a living entity's alone: one set in a value of the caller's own is
    // the caller's to set to NULL again, since a command given that value copies it.
    void (*string_set)(char **string, const char *text);

    // Loads prefabs by their handles, as a component holds them, each held as core_api->resources_load holds an id
    // and let go of by prefabs_unload with the same recursive. One made in code, not by an id, is there already. {0} is
    // passed over. recursive: also every prefab each names in a described field, as it arrives, and those they name, each
    // once, so prefabs may name each other or themselves; ask prefab_get_state with true for when all are there, since
    // core_api->on_resource_progress may say all is loaded between one's arrival and the loading of those it names.
    // Never called in a loader, where what it loads becomes the loading id's dependency.
    void (*prefabs_load)(const cog_prefab *prefabs, uint32_t count, bool recursive);
    // Lets go of what one prefabs_load with the same recursive reached, though it is still arriving, a prefab of it
    // failed, or the one given, made in code, was destroyed since; what anything else holds stays. recursive for one not
    // so loaded fails the call.
    void (*prefabs_unload)(const cog_prefab *prefabs, uint32_t count, bool recursive);

    // Adds a function that component_is_derived asks, for a plugin that puts components a game sets too on entities:
    // once, as the plugin is registered, and for good. A NULL one fails the call.
    void (*derived_check_register)(cog_component_is_derived_fn fn, void *payload);
    // Whether a module, and not the game, put the component on the entity: true where any function registered says so, by
    // its module's last update. False where the entity is stale or lacks it.
    bool (*component_is_derived)(cog_world world, cog_entity entity, cog_component component);

    // Every world there is, in the order made; valid until the next ecs_api->world_create or ecs_api->world_destroy.
    const cog_world *(*get_worlds)(uint32_t *count);
} cog_ecs_api;
```

### Its name, version and getter

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls after audio's. ecs's own registers no loader: that of prefabs' files is registered apart (see A prefab's file). `cog_ecs_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss; so are ecs's readers of its storage, which read what ecs publishes with no call of ecs, since they run per entity: an entity's record in a world's head, a component's index, size and column in a table, an entity's value, a chunk's and a row's version, and stamps. A record, and a table's chunks, are as the world's last call left them, so a plugin reads them between its own calls, never across a drain.

```c
#define COG_ECS_API         "cog.ecs"
#define COG_ECS_API_VERSION COG_VERSION_NUM(1, 1, 0)

const cog_ecs_api *cog_ecs_api_get(void);   // the registered ecs at this header's version, or NULL

// Registers ecs's plugin, which cog_plugin_register_builtins does after audio's: cog's ecs, under COG_ECS_API, in the
// place of whatever is there. Requires core.
void cog_ecs_builtin_register(void);

// ecs's inline readers of its storage, outside the struct, since they run per entity. A record's table and chunk, and
// a table's columns, are as the world's last call left them: a drain moves rows.
const cog_record *cog_world_record(const cog_world_head *world, cog_entity entity);   // a reserved or alive entity's; NULL for {0}, a stale id or another world's; Zig cannot call it, since it uses the compiler's atomics
uint64_t cog_world_version(const cog_world_head *world);   // the last version a call took
uint32_t cog_table_find(const cog_table *table, cog_component component);   // its index in the table's components; UINT32_MAX where it lacks it
uint32_t cog_table_size(const cog_table *table, cog_component component);   // its size; 0 where the table lacks it, and for a tag
void *cog_table_column(const cog_table *table, const cog_chunk_head *chunk, cog_component component);   // its column in a chunk of the table, the chunk's block for a tag; NULL where the table lacks it
void *cog_record_value(const cog_record *record, cog_component component);   // the entity's value, its chunk's block for a tag; NULL for a NULL record, an entity not placed and one without it
// Changes: a chunk's version of a component, the last stamp of its column, 0 where its table lacks it; and stamping
// it at version, from ecs_api->world_take_version, never lowering it, as a write through a query's chunk does at the
// next world call.
uint64_t cog_chunk_version(const cog_table *table, const cog_chunk_head *chunk, cog_component component);
uint64_t cog_record_version(const cog_record *record, cog_component component);   // its row's chunk's; 0 for a NULL record or one not placed
void cog_chunk_stamp(const cog_table *table, cog_chunk_head *chunk, cog_component component, uint64_t version);
void cog_record_stamp(const cog_record *record, cog_component component, uint64_t version);   // nothing for a NULL record or one not placed
```

### A prefab's file

Plain exports, no part of `cog_ecs_api`. A game that lists its plugins and leaves `cog_prefab_loader_register` out carries neither the loader nor, by it, the JSON reader, and may still call `cog_component_read_json` in a loader of its own. `cog_prefab_serialize` and `cog_component_write_json`, and by them the JSON writer, are carried by their callers alone. See architecture.md, A prefab's file.

```c
// A prefab's file, "*.prefab.json": plain exports, which a static or web game carries only where it calls them.
// Registers the loader of "*.prefab.json" with core, which cog_plugin_register_builtins does after ecs's plugin, for
// ecs_api->prefab_get and the rest that load an id: an array of entities, each an object from its described components'
// names to their fields, with its number, "entity", from 1 and unique in the file, by which the others' entity fields
// name it, and its "name" for prefab_find where it has one. "prefab", an id, makes one a copy of that prefab, which the
// load waits for, and "part", a name, with "of", a number, names one inside a copy, below the entity of that number;
// the fields written beside either change what the copy has, and null for a component removes it. What a changed game
// or model no longer fits is warned of, with its line, and skipped: a component or a field not known, a value of the
// wrong kind, a prefab inside that failed to load, a part it lacks; an entity whose parent is not there is dropped with
// all below it. A spawn time, which a save has, is passed over silently. A game registers and describes its components
// before it loads such a file. Requires core, registered before it, fs and ecs. See architecture.md, A prefab's file.
void cog_prefab_loader_register(void);

// The JSON of a prefab's file, "*.prefab.json", which loaded makes the same prefab: every entity, numbered in its
// order, with every field of its described components, a default's too, but spawn times. So a tool records a prefab by
// commands and writes its file; ecs writes none. The string is terminated and the caller's, freed with
// core_api->free; NULL, failing the call, for a prefab not made: {0}, destroyed, failed or not loaded yet, which starts
// no load.
//
// A component not described, or with inspected fields alone, is left out, with no warning. What was a copy of another
// prefab comes out as ordinary entities. A resource whose field has a cog_resource_form is written in place, any other
// by its id, and one with neither, as a mesh made in code, as null. NaN is written as 0 and an infinity as the largest
// number of its type. Each of these last three logs a warning naming the entity and the field.
COG_THREADSAFE char *cog_prefab_serialize(cog_prefab prefab);

// How a file's components are read: one for all of them, zeroed but for payload, read_entity, warn and either res, in a
// loader, or keep_made, in none.
typedef struct cog_component_reading {
    cog_resource res;       // the id being loaded, whose loader calls: a resource named becomes its dependency, and one made in place its sub-id
    void        *payload;
    cog_entity (*read_entity)(void *payload, cog_json *in);              // reads an entity field's value, as its file writes one; never called for a null, which is {0}. A problem it leaves in in is a wrong value's
    void       (*warn)(void *payload, cog_json *in, const char *text);   // of what was skipped: cog_json_get_line(in) is its line, and text names the component
    uint32_t     made;      // how many resources were made in place so far; cog's
    // Given where no id is being loaded, res then unused, and NULL in a loader: a resource written in place is made under
    // a handle of its own, core_api->new_resource_id's, told here before the reading returns and the caller's to destroy,
    // one that cannot be made is warned of and none, and one named by its id is held as by its get.
    void       (*keep_made)(void *payload, cog_resource made);
} cog_component_reading;

// Reads one component from a loader's own JSON, by its description, as a prefab's file writes it: the object due, over
// value, whose fields it does not name stay as they are. So value begins as the component's default, which
// component_get_desc gives, or as a copy's. A field given twice takes the last. False, with the object skipped and no
// warning, for a component not registered, not described or with inspected fields alone, and, failing the call, for a
// reading without its functions.
//
// What a field cannot take is passed over whole and warned of, no problem of in, and what is beside it is read: a value
// of the wrong kind, a number out of its range, a vector of another count or a name an enum lacks leaves what value
// has, one item of an array that item alone, and one of a list of bits is left out. An object that is none leaves all
// of value. A spawn time, which a save has, is passed over with no warning. What is no JSON is a problem of in, as is a
// resource written in place where the field takes none, with no id being loaded, or that cannot be made: true, value
// then partly read, and cog_json_close tells.
//
// A resource named by its id is loaded, a prefab named is not, and neither needs to be there; one written in place is
// made under the id being loaded, "<id>#<label>/0" and on. A COG_FIELD_STRING_REF is core_api->string_keep's. A
// COG_FIELD_STRING_COPY read is the calling thread's arena's, so nobody frees it: record value with a command, which
// copies it, before the arena is reset or the job item returns. The pointer it replaces is not freed.
//
// With keep_made given no resource is a problem of in: one in place that the field takes none of, or that cannot be
// made, is warned of, as is the number that cog_component_write_json writes for one with no id, a value of the wrong
// kind.
COG_THREADSAFE bool cog_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading);

// How a component is written: one for all of them, zeroed but for what is used.
typedef struct cog_component_writing {
    void  *payload;
    void (*write_entity)(void *payload, cog_json_writer *out, const char *name, cog_entity entity);   // writes one value, an entity field's, name as the cog_json_write_ functions take it; never called for {0}, which is null
    double time;           // the world's, ecs_api->world_get_time's, which a spawn time is written as seconds before
    bool   is_inspected;   // the inspected fields, in the place of the main table's
} cog_component_writing;

// Writes a component's value as one object, by its description, into JSON being written: name as the cog_json_write_
// functions take it, value as entity_read or prefab_read gives it, any for a tag, which is {}. For one who looks, as an
// agent's tool: a resource whose field has a form is written in place even where it has an id, one with no id as its
// number, "0x0000000100000005", NaN and the infinities as "NaN", "Infinity" and "-Infinity", and nothing is warned of.
// Read over the component's default by cog_component_read_json it gives the same value, but for those numbers and spawn
// times, which that does not take. False, with nothing written, for a component not registered, not described or with
// no field in the table asked for, and, failing the call, for a writing without write_entity, for a value of NULL but a
// tag's, and where no object fits in out.
COG_THREADSAFE bool cog_component_write_json(cog_component component, cog_json_writer *out, const char *name,
                                             const void *value, const cog_component_writing *writing);
```

### A world's save

Plain exports too, `cog_world_write_json` and `cog_world_read_json`, each carried by its callers alone, the first with the JSON writer, the second with the reader. See architecture.md, A world's save.

```c
// A world's save: a plain export, which a static or web game carries only where it calls it. See architecture.md, A
// world's save.
// What cog_world_write_json writes. Zeroed it is the whole world.
typedef struct cog_world_writing {
    const cog_entity *entities;       // each with all below it; NULL = the whole world
    uint32_t          entity_count;   // 0 with entities given = none, written as []
    cog_component     unsaved;        // an entity with it, and all below it, is left out, one listed too; 0 = none
} cog_world_writing;

// Writes a world's entities as one value, an array in the form of a prefab's file with any number of roots, into JSON
// being written: name as the cog_json_write_ functions take it. writing NULL = the whole world. It goes into a file the
// game writes, beside data of its own; one entity with all below it, in a file "*.prefab.json" by itself, loads as a
// prefab.
//
// Every described component with every field of its main table, but for those component_is_derived tells; a spawn time
// as how many seconds ago it was; an entity not written as null, with no warning; a resource by its id, one without in
// place where its field has a form, and as null with a warning where neither can be, such as a text whose font has no
// id, which a loader gives it. NaN and an infinity are written, and warned of, as cog_prefab_serialize has them.
//
// Roots come as listed, one listed twice or below another once and a dead one not at all, and children in their tree's
// order. For the whole world the roots come in the tree's order too, then what stands in no tree, in the order it was
// made. Of parents that go round, one is written as a root.
//
// Commands not drained are not in it, and what scene and ui give and link is as their last updates left it, so call it
// once the game's drains, ui_api->update and scene_api->update are done. Nothing is written for {0}, silently, nor for a
// stale world, failing the call. As any call on a world, beside no other on the same one.
void cog_world_write_json(cog_json_writer *out, const char *name, cog_world world, const cog_world_writing *writing);

// What cog_world_read_json recorded.
typedef struct cog_world_recording {
    cog_command_buffer buffer;       // the caller's to submit or discard; {0} but where state is READY
    cog_resource_state state;        // READY: recorded. PENDING: it copies in a prefab not loaded yet, which now loads, so the same call works later. FAILED: refused
    const cog_entity  *roots;        // the ids of those with no parent, in the file's order, in the thread's arena
    uint32_t           root_count;
} cog_world_recording;

// Reads the value due, what cog_world_write_json wrote or the array of a prefab's file, with any number of roots, into
// a buffer taken from world, for the caller to submit: new entities, beside what the world holds, which stays as it is
// until the buffer is drained. Siblings keep the array's order. An empty array gives an empty buffer.
//
// Refused whole, nothing of it kept but what it had begun to load by then, where the text is no JSON, is cut off or is
// no such array, numbers two entities alike, has parents that go round, or for anything else that fails a prefab's file
// but its number of roots: the last error names the line, and in has the same problem, so cog_json_close is false too. A
// stale world, and {0} with no error, is a problem of in as well. While state is PENDING in has none, and reads on past
// the value, so check state.
//
// What a changed game no longer fits is warned of with its line and skipped, as in a prefab's file; an entity whose
// parent is not there is dropped with all below it, and fields naming any of them are none. A resource named is loaded
// and held as by its get, once however many name it, and stays until the game unloads it. One written in place, as a
// text the game made, is made under a handle of its own, the game's to destroy, or, where it cannot be made, warned of
// and none. A spawn time is the world's time as the buffer is drained, less the age written.
//
// Not in a loader, which makes a prefab. A buffer discarded leaves what was loaded and made in place as it is.
COG_THREADSAFE cog_world_recording cog_world_read_json(cog_world world, cog_json *in);
```

### Its tools for an agent

A plain export too, carried by its callers alone.

```c
// Registers ecs's tools for an agent, which look into the game's worlds and change them: ecs_worlds, ecs_entities,
// ecs_entity, ecs_change, ecs_create and ecs_destroy (see MCP in architecture.md). Called before cog_run, after
// cog_mcp_builtin_register, without which it ends the process with a fatal log. cog_plugin_register_builtin_mcp_tools
// calls it where ecs is registered. A game that calls neither links none of it. Requires ecs and mcp.
void cog_ecs_mcp_register(void);
```

The tools show and change what a game's components are described with, `ecs_api->component_describe`; of one that is not described they tell the name alone, and may only take it off an entity.

**Requires:** core, for the loader of prefabs' files fs, and for its tools mcp. **Uses if present:** none.

## scene

The api's header, in `cog/plugins/scene.h`, which includes `cog/core.h`, `cog/math.h`, `cog/plugins/gfx.h`, `cog/plugins/audio.h` and `cog/plugins/ecs.h`.

A scene over a world, one per world, and all rendering: the game writes scene's components on its entities as it writes its own, and `scene_api->update` derives what drawing needs from them, the frame's CPU work; the frame's first draw does its GPU work, drawing what the last update left. Game logic lives outside scene. Resource functions (meshes, materials, animations) are thread-safe and queued, like gfx's, so loaders can create them. Scene's other calls are not thread-safe: the game calls them from `main()` before `cog_run`, or from its update, and render reads the world, never at the same time. One called from a background job's item, or from an item of a job one started, does nothing and is logged. scene is an api, `cog_scene_api`, got as `scene_api` from the registry by `cog_scene_api_get()`, its fields named in this section by that pointer, `scene_api->sprite_component`. A call's log lines name it by its field, as `scene_api->draw: ...`. Every other module reaches scene through the registry, so a wrapper of scene sees what ui takes of it: its worlds, trees, viewports and materials' descriptions. See architecture.md, Scene and Plugins.

### Its types and constants

Outside the struct.

```c
typedef struct cog_scene { uint64_t id; } cog_scene;

typedef struct cog_mesh     { uint64_t id; } cog_mesh;       // a resource
typedef struct cog_material { uint64_t id; } cog_material;   // a resource
typedef struct cog_animation { uint64_t id; } cog_animation;  // a resource
typedef struct cog_mesh_lods { uint64_t id; } cog_mesh_lods;  // a resource, a thing's levels, its full mesh first
typedef struct cog_material_lods { uint64_t id; } cog_material_lods;  // a resource, their materials

// scene's tree of a world's nodes, which scene_api->get_tree gives and scene_api->tree_settle brings up to date: scene's
// own, read through the cog_node links and the roots.
typedef struct cog_scene_tree cog_scene_tree;

// Meshes. Vertex attribute i is read in the shader as @location(i); location 0 is the position.
typedef struct cog_mesh_layout {
    uint8_t formats[16];   // cog_gfx_vertex_format per location; NONE = location unused
} cog_mesh_layout;

// e.g. position, normal, uv, color:
//   scene_api->mesh_create(res, (cog_mesh_layout){{ COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM16X4,
//                COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_UNORM8X4 }}, vertices, indices);

// What another module puts on a mesh it makes: a flag for its shader, and data of its own. scene knows the meaning of
// neither. Two modules tell their data apart by release.
typedef struct cog_mesh_extra {
    const char *flag;   // the mesh counts as having it as its shader's variant is chosen, as the flags of its attributes:
                        // "HAS_" and a name in capitals; copied; NULL = none
    void       *data;   // the module's own
    void      (*release)(void *data);   // called with data once, on the main thread, when the mesh no longer has it: it
                        // was destroyed, unloaded, made again by a reload, refused, or lost with its device, whose
                        // reload then brings the mesh, and its data, anew; or the game quits. NULL = nothing to let go of
} cog_mesh_extra;

// One level of detail: a mesh, and how large a thing with the list stands in a view where that mesh takes over.
typedef struct cog_mesh_lod {
    cog_mesh mesh;     // 0 = nothing is drawn at this level; not for the first
    float    pixels;   // it is drawn under this size, in pixels (cog_scene_detail): the diagonal of the first mesh's own
                       // box, times the entity's largest scale in the world, at the nearest point of the entity's box. 0 =
                       // where the triangles of the level before would cover less than about triangle_pixels each, by the
                       // cog_detail_settings there were as the list was made. Not read of the first
} cog_mesh_lod;

#define COG_MESH_MAX_LODS 8   // in a list, the full mesh among them

// How cog makes the simpler levels of a mesh, each from the one before: for cog_mesh_lods_make, cog_morph_mesh_lods_make
// and the loader of models. The defaults are beside each field, and NULL to those two; a struct filled from nothing is
// not the defaults, so fill all, or begin from cog_gltf_loader_get_settings().mesh_lods.
typedef struct cog_mesh_lods_settings {
    float    errors[7];            // how far each level is off, as a part of the diagonal of the mesh's box, each above 0 and
                                   // below 1 and above the one before: it takes over where that is a pixel, at 1 over it.
                                   // Those past error_count are not looked at; 0.005, 0.01, 0.02, 0.05, 0.1
    uint32_t error_count;          // 0 to 7, 0 = no simpler level; 5
    uint32_t least_triangles;      // a mesh with fewer gets none; 100
    float    most_triangles_kept;  // a level with more than this part of the last kept one's triangles is skipped, 0 to 1;
                                   // 0.6
    float    least_area_kept;      // a level with less than this part of the mesh's area is refused, and no more are made,
                                   // 0 to 1; 0.8
} cog_mesh_lods_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_lods_settings) == 44 && offsetof(cog_mesh_lods_settings, error_count) == 28,
                  "cog_mesh_lods_settings' layout");

// A value of a shader's, by its name there, as scene_api->material_set_var takes it.
typedef struct cog_material_var {
    const char  *name;
    const float *values;
    uint32_t     count;   // of values
} cog_material_var;

// A texture and a sampler of a shader's, each by its name there, as scene_api->material_set_binding takes them.
typedef struct cog_material_texture { const char *name; cog_gfx_texture texture; } cog_material_texture;
typedef struct cog_material_sampler { const char *name; cog_gfx_sampler sampler; } cog_material_sampler;

// Materials: a shader following the scene shader contract, its render state and its bindings.
// Built-in shaders are shader resources with reserved ids: "cog:shaders/unlit", "cog:shaders/lit" (metallic-roughness), "cog:shaders/sprite",
// "cog:shaders/text".
// They read vertex attributes at these locations, any float, unorm or snorm format, and adapt to the ones a mesh has:
//   0 position, 1 normal, 2 UV, 3 tangent, 4 color, 5 joints, 6 weights.
// Joints, 4 a vertex, are UINT8X4 or UINT16X4, and their weights any of those formats of 4 components: unlit and lit
// bend a mesh that has both, by the matrices a subscriber of COG_SCENE_DRAW_HOOK gives its entity. Under the feature
// FACE_CAMERA both turn a card, a flat mesh with normals, to the camera, about the world's upright axis alone, and under
// FACE_CAMERA_FULLY, which goes before it, about all axes, its top to the view's. Under the feature NO_FOG a material of
// any of them, or of any shader that includes cog:wgsl/fog, takes none of its camera's cog_fog.
// Any shader, cog's or a game's, is compiled once for each set of the flags it tests that what it draws has: a variant.
// A flag counts where an #if tests it, or a #const gives it a default, in the shader or in what it includes, so a
// shader that tests none is compiled once. From the mesh: HAS_NORMAL, HAS_UV, HAS_TANGENT, HAS_COLOR, HAS_JOINTS and
// HAS_WEIGHTS, for an attribute it has at its location above, in a format read there. From the material: HAS_<NAME>
// for each texture of group 1 that it sets, HAS_PAINT for "paint", and HAS_ALPHA_CUTOFF for an alpha_cutoff, whose
// float's bits are in ALPHA_CUTOFF_BITS, a u32, and its features. Group 1's bindings stand outside every #if. A texture
// not set whose flag is tested is white of its shape, or unlit's and lit's default; another not set is an error, and
// nothing is drawn. A sampler not set is "cog:samplers/linear_repeat", but a sampler_comparison, which is an error too.
// Each variant is compiled in the background the first time something is drawn with it, so a mesh draws a few frames
// after its material reads READY, once its variant is ready, and is missing for a few after its material is first given
// a texture. A texture not set costs nothing; one set from the start, "cog:textures/white" say, may be replaced with no
// such gap.
typedef struct cog_material_desc {
    cog_gfx_shader  shader;
    cog_gfx_blend   blend;           // NONE = opaque; opaque draws front to back, the rest back to front
    float           alpha_cutoff;    // 0 = none; below it a fragment is not drawn. For a shader that tests
                                     // HAS_ALPHA_CUTOFF, as lit and unlit do; with another it does nothing, which is
                                     // warned of once. Each value is compiled into variants of its own, so use few
    cog_gfx_cull    cull;            // a mesh its world transform mirrors shows and hides the faces it would unmirrored
    cog_gfx_compare depth_compare;   // DEFAULT = LESS; ALWAYS = no depth test
    bool            no_depth_write;  // writing depth, a blended entity hides those drawn after it at its depth; sprites and text write none
    cog_component   instance_component;   // its bytes on each entity drawn are its instance data, zeros for one lacking
                                          // it; laid out as the shader's instance struct; 0 = none; one not
                                          // registered, or of size 0, refuses the desc
    const char *const *features;     // flags the shader tests, "HIDE_REPEATS", or with a value for its #const,
    uint32_t        feature_count;   // "RAIN=0.5"; copied. Fixed once the material is made. One the shader
                                     // never tests is warned of once. Each set is compiled apart, so use few values
    const cog_material_var *vars;    // what the shader's vars start at, copied, as scene_api->material_set_var sets them,
    uint32_t        var_count;       // before anything set by it or by material_set_binding, while the id loads too
    const cog_material_texture *textures;   // what its textures and its samplers start at, copied, as
    uint32_t        texture_count;          // scene_api->material_set_binding sets them, before anything set by a call,
    const cog_material_sampler *samplers;   // as the vars are. None may be 0
    uint32_t        sampler_count;
} cog_material_desc;

// Scene shader contract (WGSL):
//   @group(0) @binding(0) var<uniform> scene: CogScene;           // view, projection, camera position, scene time,
//                                                                 // ambient light, light count, measure of detail,
//                                                                 // the way its top points
//   @group(0) @binding(1) var<storage> indices: array<u32>;       // each instance's slot in the mirror, a draw's
//                                                                 // from its first instance_index, not from 0;
//                                                                 // cog's own numbers may follow them
//   @group(0) @binding(2) var<storage> instances: array<T>;       // the mirror, by slot: the material's instance
//                                                                 // component; declared by the shader, with its
//                                                                 // own T, of the component's size
//   @group(0) @binding(3) var<storage> lights: array<CogLight>;   // lights visible to the pass's view, with their layers
//   @group(0) @binding(4) var<storage> animation_data: array<u32>; // every animation's data
//   @group(0) @binding(5) var<storage> world_transforms: array<mat4x4f>; // the mirror, by slot: world transforms;
//   @group(0) @binding(6) var<storage> entities: array<CogEntity>; // each entity's clip, its corners in its local
//                                                                 // space, what it plays, animation and previous
//                                                                 // animation: data offset, start, speed, duration
//                                                                 // (0 = none), loop; fade start and length, its
//                                                                 // layers and its tint;
//   @group(0) @binding(7) var<storage> sprites: array<CogSprite>; // the mirror, by slot: cog_sprite_data, declared
//                                                                 // by #include cog:wgsl/sprite; or, sharing it,
//   @group(0) @binding(7) var<storage> texts: array<CogText>;     // cog_text_data, declared by #include cog:wgsl/text;
//                                                                 // or, in place of both,
//   @group(0) @binding(7) var<storage> moved: array<vec4u>;       // the joints' matrices and the moved vertices of
//                                                                 // the frame's meshes, declared by
//                                                                 // #include cog:wgsl/skin, for its cog_skin, and
//                                                                 // by #include cog:wgsl/morph, for its cog_morph
//   @group(1) ...                                                 // the material's bindings
//   @group(2) ...                                                 // the render pipeline's bindings, 0 to 3 its own; 4
//                                                                 // to 7 are scene's shadows', declared by
//                                                                 // #include cog:wgsl/lighting under IS_SHADOWED
//   @group(3) @binding(0) var cog_atlas: texture_2d_array<f32>;   // the batch's atlas, of its sprites or its texts'
//   @group(3) @binding(1) var cog_atlas_sampler: sampler;         // font, set by scene for each batch; declared by
//                                                                 // cog:wgsl/sprite and by cog:wgsl/text
//   @group(3) @binding(2) var cog_icon_atlas: texture_2d_array<f32>; // the atlas of its texts' icons, the white
//   @group(3) @binding(3) var cog_icon_atlas_sampler: sampler;    // sprite's where they have none; declared by
//                                                                 // cog:wgsl/text alone, whose cog_text_sample(text,
//                                                                 // uv, page) gives a letter's or an icon's colour
//   @group(3) ...                                                 // or, for neither a sprite nor a text, what a
//                                                                 // subscriber of COG_SCENE_DRAW_HOOK gives with the
//                                                                 // entity's drawing; declared outside every #if
//   Pass <name> uses entry points vs_<name> and fs_<name>; without fs_<name> it draws depth only. A material
//   without vs_<name> is skipped in that pass, but in "depth" (cog_scene_pass). A mesh without locations 5 and 6, the
//   joints and the weights, gives a shader that reads them, as a vec4u and a vec4f, zeros, so cog_skin leaves it as it
//   is; one lacking any other location vs_<name> reads is not drawn, which is logged. Index instances with
//   @builtin(instance_index), and find an instance's data in the mirror through the helpers, which follow its indices.
//   @builtin(front_facing) is true on a mesh's front faces, mirrored by its world transform or not; a sprite's or a
//   text's read false where it is flipped.
//   #include cog:wgsl/scene declares group 0 except instances, the helpers cog_slot(instance), the instance's
//   slot, read as instances[cog_slot(instance)], cog_world(instance), cog_layers(instance),
//   cog_animations(instance) and cog_tint_get(instance), its cog_tint in linear RGB with its alpha, a vec4f, white
//   for none, cog_number_get(instance), the number a subscriber of COG_SCENE_DRAW_HOOK gave this drawing of the
//   entity by scene_api->drawing_add, and four functions: cog_detail_pixels(place), how many pixels a metre covers at
//   place, in the world, in the pass's view, as cog_scene_detail_get_pixels; cog_animation_time(animation), the seconds
//   into an animation as scene_api->animation_get_time gives them, cog_animation_fade(playing), from 0 to 1, to mix
//   from the previous animation to the current one by, and cog_clip(instance, position), which discards a fragment
//   whose position in the entity's local space lies outside its cog_clip, called in the fragment stage after anything
//   taking derivatives. The built-in sprite and text shaders clip, and cog:wgsl/sprite's cog_sprite_sample does.
//   #include cog:wgsl/face_camera gives cog_face_camera(world, normal), which turns an entity's world transform so that
//   its card faces the camera, as lit and unlit do under FACE_CAMERA, and cog_face_camera_fully(world, normal), as they
//   do under FACE_CAMERA_FULLY.
//   #include cog:wgsl/fade gives cog_fade(instance, position), by which a shader fades from a level of detail into the
//   next, as lit and unlit do: it discards a fragment, whose @builtin(position) is position, that is the other level's,
//   called in the fragment stage after anything taking derivatives, under the flag IS_FADING, which scene sets for what
//   fades.
//   #include cog:wgsl/fog gives cog_fog(color, world_position), a linear colour in the fog of the pass's camera at a
//   place in the world, its alpha as it was, and the colour itself where there is no fog: called last in the fragment
//   stage, after the light and what glows, as lit and unlit do. What blends by COG_GFX_BLEND_ADD
//   fades to nothing in it and by COG_GFX_BLEND_MULTIPLY to white, all else to the fog's colour. It is made of two,
//   cog_fog_get(world_position), how much fog there is, 0 to 1, in either stage, and cog_fog_mix(color, fog), the
//   colour in so much, in the fragment stage: the first in the vertex stage costs far less, as sprites and texts do it.
//   For a sky cog_fog_far(color, direction) gives the colour in the fog of what stands at the far plane that way from
//   the camera. A shader that calls none of them stays clear, and of one that does, a material with the feature NO_FOG.

// Cameras: entities carrying cog_camera. The camera entity's world transform places it; it looks down its -Z axis, +Y up.
// A zero-filled cog_camera is a perspective camera that clears to black. Aspect comes from the viewport's pixel size.
typedef enum cog_camera_projection { COG_CAMERA_PERSPECTIVE, COG_CAMERA_ORTHOGRAPHIC } cog_camera_projection;

typedef struct cog_camera {
    cog_camera_projection projection;
    float           fov_y;          // perspective: vertical field of view, radians; 0 = default 60 degrees
    float           height;         // orthographic: world units visible vertically; 0 = viewport height in pixels
    float           near_plane, far_plane; // 0 = defaults 0.1 / 1000 (perspective), -1000 / 1000 (orthographic)
    cog_gfx_texture target;         // 0 = the target passed to the render pipeline
    cog_rect        viewport;       // 0..1 of the target, from its top left; all zero = whole target; clears only it
    uint32_t        layers;         // draws entities whose layers share a bit; 0 = default 1
    int32_t         order;          // cameras of a scene draw in ascending order
    cog_color       clear_color;
    bool            keep_color;     // don't clear color: draw over what is there
    bool            keep_depth;     // don't clear depth: test against the earlier cameras' on the target this frame
} cog_camera;

// How fog grows with distance.
typedef enum cog_fog_form {
    COG_FOG_SQUARED,       // what is near stays clear, and then it comes quickly
    COG_FOG_EXPONENTIAL,   // thick from the first step, and long in closing
    COG_FOG_LINEAR,        // as much with every metre, and all at twice half_distance, less start
} cog_fog_form;

// A component on a camera's entity: what it sees fades into color with distance. A camera without one has no fog. Every
// number means what it says, 0 among them, so one of all zeros is a camera with none: in code begin from
// scene_api->get_default_fog(). A number out of its range counts as the nearest in it, and one not finite as its
// default. A field that a prefab's file leaves out has the default, which is beside each. All may change at every frame:
// a shader is compiled for it only as a camera first has fog, and as thinning goes from 0 or to it.
typedef struct cog_fog {
    cog_fog_form form;         // COG_FOG_SQUARED
    float     half_distance;   // metres from the camera at which a thing is half hidden, above 0; 250. Of an orthographic
                               // camera, here and below, metres along its view from its own place
    float     start;           // metres from the camera before which there is no fog, 0 or more; 0
    float     most_cover;      // the most of a thing that fog covers, 0 to 1; 1, and 0 = no fog
    cog_color color;           // its alpha is not looked at; {188, 203, 220, 255}, a pale blue
    float     level;           // the height, in the world's Y, up to which fog is full; 0
    float     thinning;        // metres above level over which fog halves, 0 or more; 0 = the same at every height
    bool      keep_clear_color;   // the background takes no fog; false
} cog_fog;

COG_STATIC_ASSERT(sizeof(cog_fog) == 32 && offsetof(cog_fog, color) == 16 && offsetof(cog_fog, keep_clear_color) == 28,
                  "cog_fog's layout");

// Lights: entities carrying cog_light. The world transform scene_api->update derives places it, so its entity needs
// cog_transform; directional and spot lights shine down its -Z axis.
// A light only describes itself; how it is shaded and whether it casts shadows is up to the render pipeline. The first
// that asks for shadows in a scene has every shader that reads them compiled once more, whether its entity is shown or
// not.
// Its intensity is as Blender counts a light's strength: watts per square metre for a directional light, so that 1 lights
// a white surface facing it to 1/pi of full white, and watts per steradian for a point or a spot, a lamp of W watts
// being W / 4 pi.
// Its entity not shown, hidden or under a hidden node, switches it off at the next update: it gives no light and is
// listed by no camera.
typedef enum cog_light_type { COG_LIGHT_DIRECTIONAL, COG_LIGHT_POINT, COG_LIGHT_SPOT } cog_light_type;

typedef struct cog_light {
    cog_light_type type;
    cog_vec3 color;           // linear RGB; all zero = default white
    float    intensity;       // W/m2 for a directional one, W/sr for a point or a spot; 0 = default 1
    float    range;           // point, spot: no light beyond this distance; 0 = default 10
    float    inner_angle;     // spot: full light inside this half-angle, radians; 0 = default 30 degrees
    float    outer_angle;     // spot: no light outside this half-angle; 0 = default 45 degrees
    bool     cast_shadows;    // a request, which a directional or a spot light makes and a point light's is ignored;
                              // pipelines without shadows ignore it
    uint32_t layers;          // lights entities whose layers share a bit; 0 = default 1
} cog_light;

// Scene's components, public structs at fixed sizes and offsets, which a binding mirrors; an entity with a mesh and no
// material draws with "cog:materials/default".
// Written by the game:
typedef struct cog_transform {
    cog_vec3 position;   // relative to the parent
    cog_quat rotation;
    cog_vec3 scale;
} cog_transform;

// An entity without it is visible, on layer 1.
typedef struct cog_visibility {
    bool     visible;   // hidden also hides the nodes below it
    uint32_t layers;    // drawn by cameras whose layers share a bit
} cog_visibility;

// An entity's place among blended entities, which draw by order, then back to front, then in tree order; an entity
// without it has order 0. Opaque entities draw front to back whatever it says. Not a layer, which is a bitmask.
typedef struct cog_draw_order {
    int32_t order;   // a higher one draws later, on top
} cog_draw_order;

// What of the entity is drawn: only the fragments whose position in its local space, before its transform, lies in
// rect, from (x, y) to (x + w, y + h), so a clipped entity still batches with others and one turned in 3D is cut along
// its own axes. It cuts the entity alone, not the nodes below it; one whose bounds lie wholly outside it is not drawn.
// An entity without it is not clipped.
typedef struct cog_clip {
    cog_rect rect;
} cog_clip;

// A colour of the entity's own, which lit and unlit multiply into the base colour, its alpha too, so entities of
// different ones share a material and a draw. It darkens or colours, and cannot brighten. It is the entity's alone, not
// that of the nodes below it. An entity without it is white, and a sprite or a text, which has a colour, does not read it.
typedef struct cog_tint {
    cog_color color;
} cog_tint;

// A box in the entity's own space that takes the place of its mesh's bounds in working out cog_bounds, and so in
// culling, in the order of drawing and in picking: for an entity whose vertices its shader moves, as a flag's. An
// entity without it has its mesh's, and one with a mesh not ready has none. One with no mesh has its bounds by it, and
// is among a view's entities, so that a subscriber of COG_SCENE_DRAW_HOOK can have it drawn; picking leaves it out. A
// change counts at the next scene_api->update. On an entity with a cog_skin below a skeleton, and on one whose mesh has
// morph targets, mesh_anim writes it, and on one with a cog_terrain terrain does.
typedef struct cog_local_bounds {
    cog_box box;
} cog_local_bounds;

// The size under which this entity is not drawn in a view, in place of the game's, by scene_api->set_detail_settings. It
// counts for its entity alone, and not for those below it.
typedef struct cog_smallest_size {
    float pixels;   // 0 = drawn however small it stands
} cog_smallest_size;

// How levels of detail are picked and change, for the whole game. What a new game has is beside each field. Every number
// means what it says, 0 among them, and each is finite.
typedef struct cog_detail_settings {
    float detail;            // scales every size on the screen, terrain's too, above 0: at 0.5 everything counts as half as
                             // large, and so is drawn simpler sooner; 1
    float smallest_size;     // an entity with a mesh that stands under so many pixels in a view is not drawn there, 0 or
                             // more, unless it has a cog_smallest_size. Its size is as a cog_mesh_lod's, but of the box it
                             // is culled by, its cog_local_bounds where it has one. Sprites, texts, and a mesh whose box
                             // has no size, are always drawn; 1
    float fade;              // the part of its size over which a level fades into the next, and a thing too small
                             // vanishes, 0 or more and below 1: what begins at 200 pixels has ended at 160, and at the next
                             // level's size at the latest. 0 = at once, as where a shader does not call cog:wgsl/fade's
                             // cog_fade; 0.2
    float switch_margin;     // where levels switch at once, the part of its size that a thing has to fall below it by to go
                             // simpler, while it goes fuller at the size itself, 0 or more and below 1; 0.1
    float triangle_pixels;   // pixels that a triangle of the level before covers where a level given no size takes over,
                             // above 0, for lists made and models loaded after it is set; 8
} cog_detail_settings;

// Each update moves its voice to its entity's world position, visible or not, playing or not; on an entity without
// cog_transform the voice stays where it is. Nothing removes it, and removing it or destroying its entity leaves its
// voice playing, for the game to stop or destroy. It is not described (see cog_component_desc): no file or tool knows
// its voice, which is no resource.
typedef struct cog_sound_emitter {
    cog_voice voice;   // follows the entity
} cog_sound_emitter;

// What an entity plays, written through the animation calls, or given in a creation, an addition or a prefab, whose
// entities then play it from when each appears. Its times count from then, spawned: a track with a start of 0 is at its
// beginning there, and at a speed of 1 one of 0.5 begins half a second later, held at time 0 until then, or, where it
// loops, coming round to it. Laid out as WGSL reads it: a track as
// struct { animation: vec2u, start: f32, speed: f32, loop: u32 }, the handle's low half first.
typedef struct cog_animation_track {
    cog_animation animation;   // 0 = none
    float         start;       // the time since spawned, times speed, at which its own time was 0
    float         speed;       // 1 by default, kept for the animations played next
    uint32_t      loop;        // nonzero wraps it at its duration
} cog_animation_track;

typedef struct cog_animation_state {
    cog_animation_track current, previous;    // previous: what current fades from
    float               fade_start, fade_length;   // seconds since spawned; fade_length 0 = a cut
    float               spawned;   // the world's time it came onto its entity, filled by ecs: COG_FIELD_SPAWN_TIME; a set keeps what it is given
} cog_animation_state;

// A sprite drawn at the entity. On a change, scene_api->update gives the entity the quad mesh, scene's sprite material
// unless it has a material of its own, which stays, and cog_sprite_data; on its removal, it takes them away, a material
// of its own staying. Whatever its material, scene binds the sprite's atlas in group 3. A sprite not placed yet,
// decoding or its id loading, leaves the entity no mesh until the first update after it is placed. A 9-slice sprite
// stretches to its size, its borders at their design size, shrunk alike to meet where the size is less than both
// together; a COG_GFX_SPRITE_WRAP one repeats at its design size, only its edges and centre between its corners when it
// is 9-slice too; others scale. The pivot, from the sprite's desc, is where the entity is. A mesh the game sets holds
// until a change of cog_sprite changes what it shows.
typedef struct cog_sprite {
    cog_gfx_sprite sprite;
    cog_vec2       size;    // world units; {0, 0} = the sprite's design size, its info's design_size
    cog_color      color;   // multiplies the sprite: white shows it as it is, and {0} shows nothing
} cog_sprite;

// A text drawn at the entity: gfx's laid-out text, which any number of entities may show, in a colour and an outline of
// the entity's own. On a change, scene_api->update gives the entity the text's glyph mesh, which the scene keeps one of
// per text and shares between every entity showing it, scene's text material unless it has a material of its own, which
// stays, and cog_text_data; on its removal, it takes them away, a material of its own staying. Whatever its material,
// scene binds the font's atlas in group 3. A text not yet whole, its glyphs rasterizing or its font's id loading,
// leaves the entity no mesh until the first update after it is, and an update of the text keeps the glyphs drawn before
// until the new layout is whole. The mesh is the scene's to lay out: scene_api->mesh_update refuses it. The text's
// pivot places its block around the entity. A mesh the game sets holds until a change of cog_text changes what it
// shows. An entity shows a sprite or a text, not both: their data share group 0's binding 7.
typedef struct cog_text {
    cog_gfx_text text;
    cog_color    color;           // multiplies the text: white shows it as it is
    cog_color    outline_color;
    float        outline_width;   // SDF fonts only: ems, clamped to the font's max_outline; 0 = none
} cog_text;

// The tree, which the scene over a world keeps: a node is an entity carrying cog_node, plain links the game writes only
// through scene_api->node_* calls, which run on the game thread, act at once, and are not thread-safe; on a world with no
// scene over it they do nothing and log. A buffer creates or gives a node with its parent alone filled; once drained,
// it is linked last under that parent, in the order of the ids' generations, which is the order of recording, but for
// an entity given cog_node by an add: it keeps its older generation, going ahead of the nodes created in the same
// drain, and scene_api->node_set_parent_after reorders it. A node a buffer destroys, or strips of cog_node, leaves its
// siblings, and its children become roots in order. Overwriting an existing node's cog_node, by set, set_or_add or a
// pointer, is the game's error. A parent that is no node, or the node or below it, leaves a node a buffer gave a root,
// and logs.
typedef struct cog_node {
    cog_entity parent;                       // {0} for a root
    cog_entity first_child, last_child;
    cog_entity prev_sibling, next_sibling;   // among the roots, for a root
} cog_node;

// Derived by scene_api->update below what changed, which the game reads but never writes: cog_world_transform on each
// entity carrying cog_transform, and cog_bounds on each of those whose mesh is ready, or that has no mesh and a
// cog_local_bounds. Each is stamped only where its value changed.
typedef struct cog_world_transform {
    cog_mat4 matrix;
    bool     shown;   // visible, and every node above it visible
} cog_world_transform;

typedef struct cog_bounds {
    cog_box box;   // its mesh's bounds, or its cog_local_bounds, under its world transform
} cog_bounds;

// A sprite's CogSprite in "cog:wgsl/sprite", which the sprite shader reads, on each entity carrying cog_sprite whose
// sprite is placed.
typedef struct cog_sprite_data {
    cog_rect   uv;           // its place on its page, 0..1
    cog_insets nine_slice;   // design pixels
    cog_vec2   size;         // world units
    cog_vec2   pivot;        // from its centre, in sprite sizes, +Y up
    uint32_t   page;         // the layer of its atlas's texture
    uint32_t   flags;        // COG_GFX_SPRITE_*; bit 31: size is the sprite's design size, and a flipbook's frames' own
    cog_color  color;
    uint16_t   design_size[2];   // whole pixels, width then height
} cog_sprite_data;

// A text's CogText in "cog:wgsl/text", which the text shader reads, on each entity carrying cog_text whose text has
// been whole.
typedef struct cog_text_data {
    float    color[4];           // linear RGB and alpha
    float    outline_color[4];   // linear RGB and alpha
    float    outline_width;      // ems, up to max_outline
    float    max_outline;        // the font's widest outline in ems; 0 for bitmap and pixel fonts
    uint32_t rendering;          // the font's cog_gfx_font_rendering
    uint32_t reserved[5];        // so it fills a slot of group 0's binding 7, as cog_sprite_data does
} cog_text_data;

COG_STATIC_ASSERT(sizeof(cog_camera) == 64 && offsetof(cog_camera, target) == 24 && offsetof(cog_camera, viewport) == 32 &&
                  offsetof(cog_camera, layers) == 48 && offsetof(cog_camera, clear_color) == 56 &&
                  offsetof(cog_camera, keep_depth) == 61, "cog_camera's layout");
COG_STATIC_ASSERT(sizeof(cog_light) == 40 && offsetof(cog_light, color) == 4 && offsetof(cog_light, range) == 20 &&
                  offsetof(cog_light, cast_shadows) == 32 && offsetof(cog_light, layers) == 36, "cog_light's layout");
COG_STATIC_ASSERT(sizeof(cog_transform) == 40 && offsetof(cog_transform, rotation) == 12 &&
                  offsetof(cog_transform, scale) == 28, "cog_transform's layout");
COG_STATIC_ASSERT(sizeof(cog_visibility) == 8 && offsetof(cog_visibility, layers) == 4, "cog_visibility's layout");
COG_STATIC_ASSERT(sizeof(cog_draw_order) == 4, "cog_draw_order's layout");
COG_STATIC_ASSERT(sizeof(cog_clip) == 16, "cog_clip's layout");
COG_STATIC_ASSERT(sizeof(cog_tint) == 4, "cog_tint's layout");
COG_STATIC_ASSERT(sizeof(cog_local_bounds) == 24, "cog_local_bounds' layout");
COG_STATIC_ASSERT(sizeof(cog_smallest_size) == 4, "cog_smallest_size's layout");
COG_STATIC_ASSERT(sizeof(cog_detail_settings) == 20, "cog_detail_settings' layout");
COG_STATIC_ASSERT(sizeof(cog_mesh) == 8 && sizeof(cog_material) == 8, "cog_mesh's and cog_material's handles");
COG_STATIC_ASSERT(sizeof(cog_mesh_lods) == 8 && sizeof(cog_material_lods) == 8, "cog_mesh_lods' and cog_material_lods' handles");
COG_STATIC_ASSERT(sizeof(cog_mesh_lod) == 16 && offsetof(cog_mesh_lod, pixels) == 8, "cog_mesh_lod's layout");
COG_STATIC_ASSERT(sizeof(cog_sound_emitter) == 8, "cog_sound_emitter's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_track) == 24 && offsetof(cog_animation_track, start) == 8 &&
                  offsetof(cog_animation_track, loop) == 16, "cog_animation_track's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_state) == 64 && offsetof(cog_animation_state, previous) == 24 &&
                  offsetof(cog_animation_state, fade_start) == 48 && offsetof(cog_animation_state, spawned) == 56,
                  "cog_animation_state's layout");
COG_STATIC_ASSERT(sizeof(cog_world_transform) == 68 && offsetof(cog_world_transform, shown) == 64,
                  "cog_world_transform's layout");
COG_STATIC_ASSERT(sizeof(cog_bounds) == 24, "cog_bounds' layout");
COG_STATIC_ASSERT(sizeof(cog_sprite) == 24 && offsetof(cog_sprite, size) == 8 && offsetof(cog_sprite, color) == 16,
                  "cog_sprite's layout");
COG_STATIC_ASSERT(sizeof(cog_sprite_data) == 64 && offsetof(cog_sprite_data, nine_slice) == 16 &&
                  offsetof(cog_sprite_data, size) == 32 && offsetof(cog_sprite_data, pivot) == 40 &&
                  offsetof(cog_sprite_data, page) == 48 && offsetof(cog_sprite_data, flags) == 52 &&
                  offsetof(cog_sprite_data, color) == 56 && offsetof(cog_sprite_data, design_size) == 60,
                  "cog_sprite_data's layout");
COG_STATIC_ASSERT(sizeof(cog_text) == 24 && offsetof(cog_text, color) == 8 && offsetof(cog_text, outline_color) == 12 &&
                  offsetof(cog_text, outline_width) == 16, "cog_text's layout");
COG_STATIC_ASSERT(sizeof(cog_text_data) == 64 && offsetof(cog_text_data, outline_color) == 16 &&
                  offsetof(cog_text_data, outline_width) == 32 && offsetof(cog_text_data, rendering) == 40,
                  "cog_text_data's layout");

// How large a thing stands on the screen in a view, by which what gets simpler with distance chooses its form.
typedef struct cog_scene_detail {
    cog_vec3   position;          // the view's place in the world
    float      pixels;            // that a metre covers, one metre from there, or anywhere where is_orthographic, times
                                  // the detail of scene_api->set_detail_settings
    bool       is_orthographic;   // it is the same at any distance
    cog_vec3   direction;         // the way the view looks, of length 1: what a card turns against where
                                  // is_orthographic
    cog_vec3   up;                // the way the view's top points, of length 1: where a card's top goes under
                                  // FACE_CAMERA_FULLY; {0} = the world's
    cog_entity camera;            // whose it is: the levels this camera chose are the view's too; {0} = no camera's
} cog_scene_detail;

// How many pixels a metre covers at place, in the world, in detail's view: detail's pixels over its
// distance, or as they are where it is orthographic. Very large at the view's own place.
static inline float cog_scene_detail_get_pixels(const cog_scene_detail *detail, cog_vec3 place);

// How a pass picks among an entity's levels of detail. Its camera is the one its detail names, or else its own; with
// neither the pass picks by its own measure and keeps nothing from frame to frame.
typedef enum cog_scene_level_choice {
    COG_SCENE_LEVEL_FADING,      // as its camera does, two levels where one fades into the other
    COG_SCENE_LEVEL_SWITCHING,   // as its camera would where nothing faded: one level alone
    COG_SCENE_LEVEL_SIMPLEST     // the last level in the list that has a mesh, at any distance
} cog_scene_level_choice;

// A pass of a render pipeline, which scene_api->draw draws and scene_api->draw_debug draws the debug shapes of. What it
// draws is in its camera's cog_fog; one with matrices of its own has none, nor has one named "depth".
typedef struct cog_scene_pass {
    const char     *name;              // entry points vs_<name> and fs_<name>; a material whose shader lacks the first
                                       // is skipped. "depth" is for what is solid: blended materials, those with
                                       // no_depth_write, sprites and texts are left out of it, and no shader is
                                       // skipped: one without vs_depth draws by its vs_color, and one without fs_depth,
                                       // where its material has an alpha_cutoff or the thing fades, by its vs_color and
                                       // fs_color, for what they discard. It takes no colour attachment, and as any
                                       // pass it gives the group 2 that the shaders it draws by declare
    cog_entity      camera;            // view, projection, viewport and layers from this camera entity
    cog_mat4        view, projection;  // used when camera is {0}, e.g. a light's shadow view
    uint32_t        layers;            // used when camera is {0}; 0 = default 1
    cog_gfx_pass    targets;           // color and depth attachments; a clear covers the whole target, not the viewport
    cog_gfx_bind    bindings[8];       // group 2, array index = @binding: 0 to 3 are the pipeline's own, and 4 to 7
                                       // scene_api->draw_shadows's in a pass given to it. A place with nothing in it is
                                       // passed over
    uint32_t        binding_count;     // at most 8
    cog_scene_detail detail;   // pixels 0 = its own: its camera's, or by its matrices and its targets' size. A shadow's
                               // view gives that of the camera it serves, by scene_api->camera_get_detail
    cog_scene_level_choice level_choice;   // what is too small for the camera is left out by all three, and by the last
                                           // two goes at once
    bool  is_shadowed;        // materials draw by the variants that read shadows, IS_SHADOWED, from bindings 4 to 7.
                              // scene_api->draw_shadows sets it as it fills them; a game does not
    bool  shows_both_faces;   // both faces of everything are drawn, whatever a material's cull says
    float depth_bias;         // cog_gfx_pipeline_desc's two, for everything drawn: 0 = none. Finite, and not
                              // to be changed at every frame, since each material keeps a pipeline for each
    float depth_bias_slope;
    bool  fogs_background;    // where its camera has cog_fog, what targets.color[0] is cleared to takes the fog of the
                              // camera's far plane, over the camera's viewport. Nothing where that target is not
                              // cleared, where the fog has keep_clear_color, and in a pass with no camera
} cog_scene_pass;

// How a shadow's edge is read: samples by samples of the map round the point, spacing apart, each blending 4 texels.
typedef struct cog_shadow_edge {
    uint32_t samples;   // a side, 1 to 9: 1 is a hard edge; 3 by default
    float    spacing;   // texels between two, 0 to 16; 1 by default. 3 samples 1 apart cost the least but for 1
} cog_shadow_edge;

// Which shadows a camera shows: the whole game's, in cog_shadow_settings, and, as a component on a camera's entity, its
// own in their place. All zeros is a camera with none. Every number means what it says, 0 among them, but where 0 is said
// to be something else. In a component a number out of range counts as the nearest in it; a field that a prefab's file
// leaves out has the default here, and not the game's. In code begin from scene_api->get_shadow_settings().camera.
typedef struct cog_camera_shadows {
    uint32_t cascades;          // the parts the sun's shadow is split into by distance, 0 to 4, each with a map: 4 by
                                // default, 0 = the sun casts none, and nothing else here of the sun's is looked at. An
                                // orthographic camera has one map for any number above 0
    float    distance;          // metres from the camera to where the sun's shadows end, cut by its far plane, 0 or
                                // more: 500 by default, 0 = the sun casts none. An orthographic camera's do not end
    float    cascade_split;     // where each cascade ends, as a share of where the next does, above 0 and below 1: a
                                // third by default, so 18, 55, 166 and 500 m
    float    cascade_ends[3];   // the ends themselves, in metres and rising, in place of the share: of each cascade but
                                // the last, which ends at distance, and below that. Those past it are not looked at. All
                                // 0 = by the share, the default. In a component one that does not rise leaves its cascade
                                // out, and one past distance ends there
    float    cascade_blend;     // the last share of a cascade over which it goes over into the next, 0 to 1; 0.1 by
                                // default
    float    distance_fade;     // the last share of the last cascade over which the shadows end, 0 to 1; 0.1 by default
    float    caster_distance;   // metres toward the sun from what is seen within which things cast, 0 or more: 0 = all,
                                // the default
    uint32_t suns;              // how many directional lights that ask cast, the brightest first, 0 to 4; 1 by default.
                                // The others light without a shadow
    bool     spot_lights;       // whether spot lights cast; true by default
} cog_camera_shadows;

// The whole game's shadows, for every scene and pipeline. What a new game has is beside each field. Every number means
// what it says, 0 among them, but where 0 is said to be something else, and each float is finite.
typedef struct cog_shadow_settings {
    cog_camera_shadows camera;          // for each camera without a cog_camera_shadows of its own
    cog_shadow_edge    sun_edge, spot_edge;
    uint32_t           sun_size;        // texels a side of a cascade's map, 1 to 8192; 2048
    uint32_t           spot_size;       // and of a spot light's; 1024
    uint32_t           depth_bits;      // of a texel, 32 or 16; 32. 16 takes half the memory, and is no faster
    uint32_t           most_spots;      // spot lights that cast at once, those largest on the screen, 0 to 64; 8. More do
                                        // for spot_fade_time after it was lowered
    float              spot_takeover;   // how many times larger another has to be to take a light's map, 1 or more; 1.25
    float              spot_fade_time;  // seconds over which the shadow of a spot light in view that is lost or gained
                                        // fades, 0 or more: 0 = at once; 0.25. One that is gained waits for the one
                                        // lost. A light that comes into view has its own whole, where a place was to
                                        // spare in the frame before
    float              spot_near;       // the share of a spot light's range nearer than which nothing casts in it, above 0
                                        // and below 1; 0.01
    float              spot_widest_angle; // the widest half-angle a map covers, radians, above 0 and below a quarter
                                        // turn; 80 degrees. A wider light shines on past it, with no shadow there
    float              normal_bias;     // how far along its normal a point is moved before it is looked up, in texels,
                                        // times how far the edge's samples reach, the less the more it faces the
                                        // light; 1
    float              slope_bias;      // how much deeper a map's triangles are drawn, by their slope to the light, and
    float              constant_bias;   // by a constant, in whole steps, 2^24 either way at most: cog_scene_pass's
                                        // depth_bias_slope and depth_bias; 1, 0
    cog_scene_level_choice level_choice;   // the level of detail that casts; COG_SCENE_LEVEL_FADING
    float              smallest_size;   // a thing that stands under so many pixels in the camera's picture, by the
                                        // measure of cog_smallest_size, casts nothing, 0 or more; 0
    float              unused_time;     // seconds, by platform_api->loop_time, that the suns' maps, or the spot lights',
                                        // are kept once no light uses them, or not as many, 0 or more: 0 = let go of at
                                        // once; 5
    bool               always_redraw;   // every map is drawn in every frame, and none kept while nothing that it shows
                                        // changes, for what cog cannot tell of: a mesh's buffer or a cutout's texture
                                        // that a game writes through gfx_api; false
} cog_shadow_settings;

COG_STATIC_ASSERT(sizeof(cog_shadow_edge) == 8 && sizeof(cog_camera_shadows) == 44 && sizeof(cog_shadow_settings) == 120,
                  "the shadows' settings' layouts");

// Picking: nearest first; tests the ray against cog_bounds as the last scene_api->update left them, on the entities it
// derived shown whose layers share a bit with layers, one without cog_visibility on layer 1: an entity moved since is
// hit where it was. Bounds only, not triangles. The ray never enters bounds holding its origin, so they are not hit,
// a mesh not ready at the last update gave no bounds, and an entity with no mesh is left out.
typedef struct cog_scene_hit {
    cog_entity entity;
    float      distance;   // along the ray
    cog_vec3   position;   // world position where the ray enters the bounds
} cog_scene_hit;
```

### Hooks

scene calls whoever subscribed at two moments of its work, by `cog_hook_subscribe` (see registry, and architecture.md, Scene, scene's hooks).

```c
// scene's hooks, for cog_hook_subscribe, and what each gives.
// In scene_api->update, on its thread, right after the clock has moved and before anything is derived: what a
// subscriber writes there, a cog_transform or a new entity, counts in that same update. It may apply a command buffer
// of its own. data is a cog_scene_update_data.
#define COG_SCENE_UPDATE_HOOK "cog.scene.update"

// On the main thread, inside the render, once a frame for each view, a camera's or one with matrices of its own, its
// entities chosen and its first pass not begun. A subscriber reads the world and does not change it, and may give the
// entities joints' matrices, by first_joints, and moved vertices, by first_vertices, and have any of them drawn several
// times in the view, with textures, buffers and flags of their own, by scene_api->drawing_add. data is a
// cog_scene_draw_data.
#define COG_SCENE_DRAW_HOOK "cog.scene.draw"

// On the main thread, inside the render, for each view after COG_SCENE_DRAW_HOOK, where its subscribers asked for moved
// vertices, and before the view's first pass: a subscriber writes them, by a dispatch into the buffer given, or by
// gfx_api->buffer_update. No other subscriber asks for more until the frame's next view, so the buffer is the one this
// view draws from. It is called too where nobody asked in this view but its buffer is a new one, by is_new. data is a
// cog_scene_move_vertices_data.
#define COG_SCENE_MOVE_VERTICES_HOOK "cog.scene.move_vertices"

typedef struct cog_scene_update_data {
    cog_scene scene;
} cog_scene_update_data;

// What a joint does to the vertices that follow it, as cog:wgsl/skin's cog_skin reads it: the first three rows of the
// matrix that takes a vertex from where it stands in its mesh to where the joint has it, in its entity's own space.
typedef struct cog_joint_matrix {
    cog_vec4 rows[3];
} cog_joint_matrix;

// A vertex moved, as cog:wgsl/morph's cog_morph reads it: in its mesh's own space, before any joint bends it.
typedef struct cog_moved_vertex {
    cog_vec3 position;
    uint32_t normal;   // of length 1, packed as cog:wgsl/packed_normal's cog_pack_normal packs it; 0x80008000 = none, the
                       // mesh's own staying
} cog_moved_vertex;

typedef struct cog_scene_draw_data {
    cog_scene         scene;
    const cog_entity *entities;       // a row for each the view shows after culling, and two, one right after the
                                      // other, the fuller first, for one that fades from a level into the next; in no
                                      // particular order otherwise
    uint32_t          entity_count;   // the rows
    const cog_mesh     *meshes;       // what each row draws, its level's; 0 for an entity with no mesh
    const cog_material *materials;    // and the material it draws with
    uint32_t         *first_joints;   // for each row, where its joints' matrices begin, by
                                      // scene_api->joint_matrices_add: 0 = none, the mesh drawn as it is. A subscriber
                                      // writes it for one of an entity's two rows or both, which have the same, and
                                      // what it wrote stands for the entity in the frame's later views too
    uint32_t         *first_vertices;    // the same for where its moved vertices begin, by
                                         // scene_api->moved_vertices_add: 0 = none, the mesh drawn in its own shape. For
                                         // a mesh that has the flag HAS_MORPH_TARGETS, one for each vertex of it, in the
                                         // mesh's order. They are of this row's mesh, so 0 as each view begins; a place
                                         // given in an earlier view of the frame is still good
    cog_mat4         view, projection;   // the view's
    cog_scene_detail detail;             // its measure
    const cog_vec4     *planes;        // what the view is culled by, each an inward normal of length 1 and its offset: what
                                       // lies wholly where dot(normal, place) + offset < 0 for one of them is not drawn.
                                       // The six of its matrices, but for a light's view of scene_api->draw_shadows, which
                                       // shows only what can darken the picture
    uint32_t            plane_count;   // 16 at most
    uint64_t           *versions;      // for each row, a number that is another once what the subscriber writes to the GPU
                                       // for it alone is, its moved vertices or a buffer its drawing binds: by it a
                                       // shadow's map is kept while nothing in it changes. 0 as each view begins: where
                                       // it stays so, the row's shadow is what it was until something else in the map
                                       // changes. Joints' matrices, and what a drawing is given, cog compares itself
} cog_scene_draw_data;

typedef struct cog_scene_move_vertices_data {
    cog_scene      scene;
    cog_gfx_buffer buffer;   // where they go, a cog_moved_vertex each, bound whole
    bool           is_new;   // it is not the buffer of the frame's views before, which outgrew theirs: what was written
                             // for those is to be written again, into this one, at the same places
} cog_scene_move_vertices_data;

// How an entity is drawn in one view, given by a subscriber of COG_SCENE_DRAW_HOOK. All that is pointed at is copied
// as it is given.
typedef struct cog_scene_drawing {
    uint32_t             entity;     // its row in cog_scene_draw_data's entities
    cog_mesh             mesh;       // 0 = the row's, of cog_scene_draw_data's meshes
    uint32_t             count;      // how many times, all in one draw; 0 = not in this view
    const cog_gfx_bind  *bindings;   // group 3, array index = @binding; the subscriber keeps what they name until the
                                     // frame has been drawn
    uint32_t             binding_count;   // at most 8; 0 = none
    const char *const   *flags;      // choose its shader's variant, beside the mesh's and the material's: "HAS_HOLES"
    uint32_t             flag_count;
} cog_scene_drawing;

COG_STATIC_ASSERT(sizeof(cog_joint_matrix) == 48, "cog_joint_matrix's layout");
COG_STATIC_ASSERT(sizeof(cog_moved_vertex) == 16, "cog_moved_vertex's layout");
```

### Scenes

Its struct, by area, starting here.

```c
typedef struct cog_scene_api {
    // Scenes
    // One scene per world; 0 for a world that has one. The world knows nothing of it: whoever creates it destroys it,
    // before its world. Once its world is gone, every call on it but scene_api->destroy does nothing and logs.
    cog_scene (*create)(cog_world world);
    void (*destroy)(cog_scene scene);   // leaves its world's entities
    // The frame's CPU work: advances the clock by the loop's time since the previous update, or since the scene was made
    // for its first, times the time scale, moves sound emitters and the listener, and derives what drawing reads; a
    // structural point of the world, through scene's own buffer, but never drains the game's queue. The frame's first draw
    // does the GPU work, drawing what the last update left.
    void (*update)(cog_scene scene);
    // One entity's world transform now: its local transform and its ancestors', one lacking cog_transform counting as
    // none, composed at a cost of its depth, writing nothing, so it is what the next update derives. The identity for a
    // stale entity.
    cog_mat4 (*entity_world_transform)(cog_world world, cog_entity entity);
    void (*set_time_scale)(cog_scene scene, float scale);   // 0 = paused; default 1
    double (*get_time)(cog_scene scene);   // seconds; advanced by scene_api->update
    void (*set_ambient_light)(cog_scene scene, cog_vec3 color);   // linear RGB; default black
    // Audio's one listener follows entity, at each update of scene, to its world position and rotation, over what
    // audio_api->set_listener gave: taken from whichever scene had it; {0} gives up scene's, if scene has it. Logs for an
    // entity not alive in scene's world. A listener entity destroyed, or a scene not updated, leaves the listener where it
    // was.
    void (*set_listener)(cog_scene scene, cog_entity entity);
```

### Meshes

```c
    // Meshes.
    // vertices: one interleaved buffer, attributes in location order, each aligned to its size up to 4 bytes,
    // stride rounded up to 4. indices: uint32 triangle list, stored as 16-bit when they fit; empty = not indexed.
    COG_THREADSAFE cog_mesh (*mesh_create)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices);
    COG_THREADSAFE void (*mesh_update)(cog_mesh mesh, cog_bytes vertices, cog_bytes indices);   // same layout; sizes may change; drawn once uploaded;
                                       // refused for a mesh made with an extra (mesh_create_with_extra)
    COG_THREADSAFE cog_box (*mesh_get_bounds)(cog_mesh mesh);   // from the positions
    COG_THREADSAFE cog_mesh (*mesh_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*mesh_destroy)(cog_mesh mesh);
```

### Materials

```c
    // Materials, by cog_material_desc and the scene shader contract.
    COG_THREADSAFE cog_material (*material_create)(cog_resource res, const cog_material_desc *desc);
    // Any binding the shader declares in group 1, by name: uniform data, texture, sampler or storage buffer. Setting a
    // name again replaces it; name and data are copied. Resolved once the shader is ready; a name the shader does not
    // declare is logged then.
    COG_THREADSAFE void (*material_set_binding)(cog_material material, const char *name, cog_gfx_bind bind);
    COG_THREADSAFE cog_material (*material_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*material_destroy)(cog_material material);
```

### Cameras

```c
    // Picking and anchoring. Target pixels span the whole target: (0, 0) at its top left, +Y down, as mouse positions.
    // Both use the size of the camera's target at its last render; before its first, they return false and give zeros.
    // The camera's world transform is its entity's now, composed as scene_api->entity_world_transform composes it. Camera {0} gives
    // false and zeros silently; an entity without a camera in the scene's world, a stale one included, also sets the last
    // error.
    // true if the pixel is inside the camera's viewport; ray is given either way, extended past the viewport's edge,
    // from the near plane.
    bool (*camera_get_ray)(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray);
    // true if the camera shows the position: inside its viewport, between near and far. pixel is given either way;
    // for a position behind a perspective camera, mirrored back onto its side, for off-screen markers.
    bool (*camera_get_target_pixel)(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel);
```

### Animations

```c
    // Animations: data on the GPU plus a duration; the material's shader interprets the data, from the time
    // since the animation started. Nothing changes on the CPU while one plays.
    COG_THREADSAFE cog_animation (*animation_create)(cog_resource res, cog_bytes data, float duration);   // any format the shader reads; kept in CPU memory
    // Built-in formats, read by the built-in shaders. Skeletal: designed with the glTF loader.
    // Flipbook: frames are sprites of one atlas, played on an entity whose cog_sprite shows a sprite of that atlas:
    //   cog_sprite {frames[0], {0, 0}, white} on the entity, then scene_api->animation_play(scene, entity, run, true, 0);
    // While it plays, the sprite shader takes page, UV, size and pivot from the current frame; color and 9-slice still
    // come from its cog_sprite, and a custom material's fields from its instance component. Size {0, 0} = each frame's
    // design size. Flipbooks cut: fade_seconds is ignored. Culling uses the largest frame. The frame at a point in game
    // logic: scene_api->animation_get_flipbook_frame(run, scene_api->animation_get_time(scene, entity)).
    // durations: seconds per frame; NULL = 1 / fps for every frame. Returns at once and waits for frames not placed yet,
    // decoding or their id loading; one that fails, or frames then found in several atlases, fail the animation, logged
    // with no last error. Until it is ready, scene_api->animation_get_flipbook_frame gives 0.
    COG_THREADSAFE cog_animation (*animation_create_flipbook)(cog_resource res, const cog_gfx_sprite *frames, uint32_t count,
                                                         const float *durations, float fps);
    COG_THREADSAFE uint32_t (*animation_get_flipbook_frame)(cog_animation animation, float time);   // frame index at time seconds in; past the end = the last
    COG_THREADSAFE cog_animation (*animation_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*animation_destroy)(cog_animation animation);
```

### Components

```c
    // Scene's components' ids, there from cog_scene_builtin_register on, before any world, which registers and describes
    // them, then registers its own private ones. A game registers its own after:
    cog_component (*transform_component)(void);   // holds a cog_transform
    cog_component (*node_component)(void);   // holds a cog_node
    cog_component (*visibility_component)(void);   // holds a cog_visibility
    cog_component (*draw_order_component)(void);   // holds a cog_draw_order
    cog_component (*mesh_component)(void);   // holds a bare cog_mesh
    cog_component (*material_component)(void);   // holds a bare cog_material
    cog_component (*camera_component)(void);   // holds a cog_camera
    cog_component (*light_component)(void);   // holds a cog_light
    cog_component (*sprite_component)(void);   // holds a cog_sprite
    cog_component (*text_component)(void);   // holds a cog_text
    cog_component (*sound_emitter_component)(void);   // holds a cog_sound_emitter
    cog_component (*animation_state_component)(void);   // holds a cog_animation_state
    cog_component (*world_transform_component)(void);   // holds a cog_world_transform
    cog_component (*bounds_component)(void);   // holds a cog_bounds
    cog_component (*sprite_data_component)(void);   // holds a cog_sprite_data
    cog_component (*text_data_component)(void);   // holds a cog_text_data
    cog_component (*clip_component)(void);   // holds a cog_clip
```

### The tree

```c
    // The tree's calls, by cog_node's rules.
    // Both apply at once, rewriting links, not rows, stamp cog_node where links change, and keep the node's local
    // transform. Each does nothing, and logs, for a node or parent that is no node, a parent that is the node or below it,
    // or an after that is not parent's child.
    void (*node_set_parent)(cog_world world, cog_entity node, cog_entity parent);   // last under parent; {0} = a root
    void (*node_set_parent_after)(cog_world world, cog_entity node, cog_entity parent, cog_entity after);   // just after parent's child after; first for {0}
    // Records into buffer the destruction of node's whole subtree, children first, as the tree stands at the call; logs
    // for an entity that is no node
    void (*node_destroy_subtree)(cog_world world, cog_command_buffer buffer, cog_entity node);
    // The node's links; {0} for none, and for an entity that is no node
    cog_entity (*node_get_parent)(cog_world world, cog_entity node);
    cog_entity (*node_get_first_child)(cog_world world, cog_entity node);
    cog_entity (*node_get_last_child)(cog_world world, cog_entity node);
    cog_entity (*node_get_next_sibling)(cog_world world, cog_entity node);
    cog_entity (*node_get_prev_sibling)(cog_world world, cog_entity node);
    // The tree's roots, in order; {0} if none
    cog_entity (*world_first_root)(cog_world world);
    cog_entity (*world_last_root)(cog_world world);
```

### Animation on entities

```c
    // Animation on entities: each call takes the entity's scene, whose clock it plays by, and writes its
    // cog_animation_state at once, adding it where the entity has none, which moves the entity's row as a drain does,
    // so a walk's pointers into its chunks are not valid after. Nothing for scene 0 or an entity not alive in its world.
    // Starts at the scene's time; fades from what the entity played over fade_seconds: 0, or from nothing, is a cut
    void (*animation_play)(cog_scene scene, cog_entity entity, cog_animation animation, bool loop, float fade_seconds);
    // Default 1; continues from the current point; kept for the animations played next; 0 holds, < 0 reverses
    void (*animation_set_speed)(cog_scene scene, cog_entity entity, float speed);
    void (*animation_stop)(cog_scene scene, cog_entity entity);   // time 0; shaders see none
    // Seconds into the animation, looped, or held at its duration; computed on the CPU; 0 while it is not ready
    float (*animation_get_time)(cog_scene scene, cog_entity entity);
```

### Render pipelines

```c
    // Render pipelines: main thread, inside the render callback. A pipeline is a function that draws passes.
    // Built-in pipelines; a game's own pipeline is its own function made of the calls below.
    void (*render_forward)(cog_scene scene, cog_gfx_texture target);
    // Forward pipeline: one "color" pass per camera, in order, each after its shadows, by scene_api->draw_shadows. Of
    // group 2 it has what that call fills, bindings 4 to 7, and else nothing.

    // Culls, sorts and batches the visible entities, then draws them in one gfx pass, each material through its pipeline for
    // the pass's name, the mesh's layout and the targets' formats, made once. A NULL pass or name, more than 8 bindings or
    // a camera entity without a camera in the scene's world, a stale one included, does nothing and sets the last error.
    void (*draw)(cog_scene scene, const cog_scene_pass *pass);
    const cog_entity *(*get_cameras)(cog_scene scene, uint32_t *count);   // the camera entities, by order, then entity index; valid until the next update
    // The lights the last update found camera's view reaching, in no particular order; valid until the next update. A camera
    // entity without a camera, a stale one included, gives NULL and 0 and sets the last error.
    const cog_entity *(*get_visible_lights)(cog_scene scene, cog_entity camera, uint32_t *count);
    // Debug shapes for one camera, with "cog:shaders/debug"; scene_api->render_forward draws them last in each color pass.
    // Draws in a gfx pass of its own over what pass's targets hold, so call it after the pass's scene_api->draw, outside a gfx pass.
    void (*draw_debug)(cog_scene scene, const cog_scene_pass *pass);
```

### Picking

```c
    // Picking, nearest first, by cog_scene_hit's rules.
    bool (*raycast)(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit);   // false if nothing hit
    uint32_t (*raycast_all)(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max);
```

### Debug drawing

```c
    // Debug drawing: immediate shapes, collected during update and drawn by the following renders over the scene.
    // Thread-safe, so jobs can draw too. Cleared when the next update starts; seconds > 0 keeps a shape that long.
    // Depth-tested, with hidden parts drawn faint. Text uses "cog:fonts/default" at 16 pixels per em times the window's scale,
    // whatever its distance, its top left at its target pixel and its lines broken at '\n'; it is copied at the call.
    // Without that font, which cog_gfx_default_font_register registers, it draws nothing, logged once.
    // Drawn by cameras whose layers share a bit with the scene's debug layers; default all.
    COG_THREADSAFE void (*debug_line)(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds);
    COG_THREADSAFE void (*debug_box)(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds);   // wireframe
    COG_THREADSAFE void (*debug_sphere)(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds);   // wireframe
    COG_THREADSAFE void (*debug_text)(cog_scene scene, cog_vec3 position, const char *text, cog_color color, float seconds);   // faces the camera, its top left where position appears
    COG_THREADSAFE void (*debug_text_2d)(cog_scene scene, cog_vec2 target_pixel, const char *text, cog_color color, float seconds);   // overlay; the pixel spans the whole target, whatever the viewport
    void (*set_debug_layers)(cog_scene scene, uint32_t layers);
```

### What other plugins reach

What cog's ui takes of scene, public so that a plugin over a scene's world takes the same (architecture.md, Plugins: No privileged reaches): a scene's world; its tree, brought up to date with what the drains did before a plugin reads the `cog_node` links; a camera's viewport in a target, as scene draws it; and a material's description, as its create kept it.

```c
    // What other plugins reach of scene, as cog's ui does, so a plugin over a scene's world does the same.
    cog_world (*get_world)(cog_scene scene, const char *call);   // scene's world; {0} if scene cannot be used: silently for 0, failing call otherwise
    cog_scene_tree *(*get_tree)(cog_scene scene, const char *call);   // scene's tree; NULL if scene cannot be used, as get_world
    // Brings tree's links up to what the drains of world, its world's head, did since its last call: each departed node,
    // destroyed or stripped of cog_node, spliced out of its siblings, its children becoming roots in order; then each
    // node not yet linked, linked last under the parent its value names, in the order of the generations of their ids.
    // It stamps cog_node where links change. The node calls settle first, and so does scene_api->update.
    void (*tree_settle)(cog_scene_tree *tree, const cog_world_head *world);
    // camera's viewport in a target of size pixels: its fractions of the target from its top left, each edge rounded to
    // a whole pixel and clamped to the target, so viewports sharing an edge neither overlap nor leave a gap; the whole
    // target for all zero. Its width or height may be 0.
    cog_rect (*camera_viewport)(const cog_camera *camera, cog_size size);
    // The main thread's: material's desc as its create kept it, its depth_compare DEFAULT read as LESS: false for 0
    // silently, for a stale handle failing call, and for one whose id still loads. Its features are the material's own,
    // and go with it, and its vars, textures and samplers are none, since they are set by then.
    bool (*material_desc)(cog_material material, cog_material_desc *desc, const char *call);
```

### What `cog_run` calls

The default render and the debug update, which `cog_run` and `cog_test_run` call. They are in the api so that a scene in cog's place draws and keeps its debug shapes as cog's does.

```c
    // The main thread's: cog_run calls these; a game does not. render_default is the render where the game sets none:
    // every live scene through the forward pipeline into target, in the order they were created. debug_update runs as
    // each update starts, before its callback: the debug clock advanced by step, the update's 1/rate seconds, and the
    // shapes whose seconds have passed by it dropped, with those whose scene is gone.
    void (*render_default)(cog_gfx_texture target);
    void (*debug_update)(double step);

    // The id of one more of scene's components, as the others' above:
    cog_component (*tint_component)(void);   // holds a cog_tint
    cog_component (*local_bounds_component)(void);   // holds a cog_local_bounds

    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, while it is called: room for count joints' matrices more in
    // this frame's, which it writes before it returns, from any threads, and in *first where they begin, never 0, for
    // cog_scene_draw_data's first_joints. Several entities may have the same. Valid until its next call or the
    // subscriber's return. They go to the GPU once, however many views show the entity. Anywhere else, or for a count
    // of 0, it gives NULL, with 0 in *first, and sets the last error.
    cog_joint_matrix *(*joint_matrices_add)(cog_scene scene, uint32_t count, uint32_t *first);

    // Every field counts from the next frame drawn, but triangle_pixels. Refused whole, with the last error and nothing
    // changed, for a field outside its range and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_detail_settings.
    COG_THREADSAFE void (*set_detail_settings)(const cog_detail_settings *settings);
    COG_THREADSAFE cog_detail_settings (*get_detail_settings)(void);   // what was last set, or the defaults
    // The measure of detail of camera's view, as it stands now, in a target of size pixels: its viewport's height
    // counts. For the detail of a cog_scene_pass with matrices of its own. All zero for an entity without a camera,
    // which sets the last error, and, silently, where its viewport there has no size.
    cog_scene_detail (*camera_get_detail)(cog_scene scene, cog_entity camera, cog_size size);
    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: has an
    // entity's row drawn as drawing says in this view alone, and gives room for drawing's count numbers, one for each
    // drawing, which the subscriber writes before its next call here or its return, and the shader reads by
    // cog:wgsl/scene's cog_number_get. A second for the same row takes the place of the first. Each of the two rows of
    // an entity that fades has its own, a row given none being drawn as it is, and keeps its share of the fade. Not for
    // an entity given joints' matrices or moved vertices in this view, nor one that shows a sprite or a text. With
    // bindings, a shader that declares nothing in group 3 draws nothing, which is warned of once, naming the entity and
    // the shader. NULL for a count of 0; and anywhere else, or for a drawing that is wrong, NULL too, setting the last
    // error.
    uint32_t *(*drawing_add)(cog_scene scene, const cog_scene_drawing *drawing);
    // Sets one value that material's shader reads, by its name there: a uniform of group 1, or a field of a uniform
    // struct there, "roughness" and not "material.roughness". values: count floats, copied, turned into whole numbers
    // where the field is i32 or u32; an array is filled number by number, whatever its step, from its first, and what
    // is beyond count stays. The rest of the struct stays too. What was never set is the default of cog's shader, or of
    // its struct in a game's own, as CogLitMaterial has them, and else 0. Every entity with the material has it from the
    // next frame drawn. lit, unlit and the shader of terrains have "out_of_fog" too, how much of a camera's fog a thing
    // is spared, 0 to 1. Held while the material or its shader loads; then, or at once, a name the shader does not have
    // or two structs have, a matrix, one in a uniform bound to a buffer, and a count that is more than it holds are
    // each logged, and change nothing.
    COG_THREADSAFE void (*material_set_var)(cog_material material, const char *name, const float *values, uint32_t count);
    // material's binding of group 1 named name, as material_set_binding, material_set_var or its file set it, its data
    // valid until the next change of the material. False, with *bind zeroed, where none is set, or not yet, as the
    // material or its shader loads, silently, and for 0 or a stale material.
    bool (*material_get_binding)(cog_material material, const char *name, cog_gfx_bind *bind);
    // As mesh_create, for a module that gives the mesh a flag and data of its own, extra, copied; NULL = none, and then
    // it is mesh_create. mesh_update refuses such a mesh, saying to make a new one. extra's release is called however
    // this ends, for a mesh refused too, once a frame ends, with no update running, and never inside the call.
    COG_THREADSAFE cog_mesh (*mesh_create_with_extra)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_extra *extra);
    // What the mesh was made with, valid until the frame ends, or on another thread than the main one while the mesh is
    // known to live. NULL, silently, for a mesh made without, for one not READY and for 0; for a stale one NULL too,
    // setting the last error.
    COG_THREADSAFE const cog_mesh_extra *(*mesh_get_extra)(cog_mesh mesh);
    // Called by a subscriber of COG_SCENE_DRAW_HOOK alone, on the thread it is called on, while it is called: room for
    // count vertices, moved, in this frame's buffer, for cog_scene_draw_data's first_vertices, which gives where they
    // begin, counted in cog_moved_vertex. Nothing is in them until a subscriber of COG_SCENE_MOVE_VERTICES_HOOK writes
    // them, all of them. 0, silently, where the frame has no more room: the entity is then to be drawn in its mesh's
    // own shape. Anywhere else, or for a count of 0, it gives 0 too, and sets the last error.
    uint32_t (*moved_vertices_add)(cog_scene scene, uint32_t count);

    // Levels of detail. An entity has a cog_mesh_lods in place of its cog_mesh, and may have a cog_material_lods in
    // place of its cog_material. In each view it is drawn by the level its size there asks for.

    // Holds a bare cog_mesh_lods. Removing it leaves the entity's cog_mesh as it is, the list's first mesh or the one the
    // game sets, from then on the entity's own, drawn at every size and saved: to draw nothing, both are removed.
    cog_component (*mesh_lods_component)(void);
    // A list of count levels, copied, the full mesh first and each next one simpler. Any of its meshes may still be
    // loading, and the list does not keep them: a mesh is destroyed as any other. Refused, with 0 and the last error: no
    // level, more than COG_MESH_MAX_LODS, a first mesh of 0, and a size below 0 or not finite. Scene puts the first mesh in
    // the entity's cog_mesh, where it is derived: culling, picking and bounds go by it, and a save leaves it out.
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_create)(cog_resource res, const cog_mesh_lod *lods, uint32_t count);
    COG_THREADSAFE cog_mesh_lods (*mesh_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*mesh_lods_get_count)(cog_mesh_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*mesh_lods_destroy)(cog_mesh_lods lods);   // and its meshes, for one cog_mesh_lods_make gave

    // Holds a bare cog_material_lods. Removing it leaves the entity's cog_material as it is, as mesh_lods_component has
    // it: to draw with "cog:materials/default", both are removed.
    cog_component (*material_lods_component)(void);
    // The materials of count levels, copied, by their places in the list of meshes: where there are fewer, the last
    // stays. 0 = "cog:materials/default". With a cog_mesh and no list of them, the first is used. Refused, with 0 and
    // the last error: no material, and more than COG_MESH_MAX_LODS. Scene puts the first in the entity's cog_material,
    // where it is derived. While the list is not READY its entity is not drawn, and a level is drawn once its mesh and
    // its material both are READY, with the textures and buffers the material binds. At a level whose mesh is 0 the
    // material is that of what another entity draws in its place, which it waits for alike.
    COG_THREADSAFE cog_material_lods (*material_lods_create)(cog_resource res, const cog_material *materials, uint32_t count);
    COG_THREADSAFE cog_material_lods (*material_lods_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE uint32_t (*material_lods_get_count)(cog_material_lods lods);   // 0 for one not READY, and for 0
    COG_THREADSAFE void (*material_lods_destroy)(cog_material_lods lods);

    cog_component (*smallest_size_component)(void);   // holds a cog_smallest_size

    // Shadows. They need cog_shadows_register, which cog_plugin_register_builtins_3d calls.
    // A cog_light with cast_shadows, a directional or a spot light, casts the shadow of what it lights: each entity with a
    // mesh, and each terrain, that shares a layer with it, whatever layers the camera shows, by both faces, unless its
    // material is blended or writes no depth. The first such light a scene has, hidden or not, has every shader that
    // receives compiled once more: a lamp to be lit later is placed as the level loads, its entity hidden.
    cog_component (*no_shadow_component)(void);   // no data: its entity casts nothing. Not those below it. It still receives
    cog_component (*camera_shadows_component)(void);   // holds a cog_camera_shadows, on a camera's entity
    // Every field counts from the next frame drawn. Refused whole, with the last error and nothing changed, for a field
    // outside its range, for NULL, and where no shadows are registered. A struct filled from nothing is not the
    // defaults: begin from get_shadow_settings.
    // Each depth_bits, slope_bias and constant_bias that is new has each material make a pipeline, which it keeps, so
    // they are not for changing at every frame. While those compile, maps are drawn by the old ones.
    COG_THREADSAFE void (*set_shadow_settings)(const cog_shadow_settings *settings);
    COG_THREADSAFE cog_shadow_settings (*get_shadow_settings)(void);   // what was last set, or the defaults; all zeros where no shadows are registered
    // For a pipeline of the game's own, as scene_api->render_forward calls it: draws the maps that camera's picture
    // reads, a pass for each that shows another than it holds, and makes pass, its colour pass, read them, by
    // is_shadowed and bindings 4 to 7. Before the call pass has its camera, which is camera, its targets' textures,
    // whose size is size, and its detail and its level_choice where it gives them, since what it shows is found first:
    // a light that lights nothing in it has no map. And it has its own bindings, 0 to 3, which the maps' passes get
    // too, for the shaders that declare them: a spot light's map is drawn once in a frame, with those of one of the
    // cameras that see it, so all of a scene's give the same ones.
    // Called in the render, outside any pass, once for each camera, and that camera's pass is drawn before it is called for
    // the next, by scene_api->render_forward too, since cameras share the maps. In a scene that never had a light that
    // asks pass is left as it is, and where no shadows are registered the call does nothing. Refused, with the last error
    // and pass as it is, for an entity without a camera, for a pass of another camera or of matrices of its own, for one
    // that has one of those bindings set, as one given them before has, for another size than its targets', and inside a
    // pass.
    void (*draw_shadows)(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass);
    // For a plugin whose include declares a struct that materials' uniforms have: values are what such a uniform of group 1
    // holds where a material sets none of it, in every shader, by type, the struct's name in WGSL, its bytes as WGSL lays
    // them out, copied, and zeros past their end. Called once, before a shader with the struct is made. Refused, with the
    // last error, for a NULL type, and for values that are empty.
    COG_THREADSAFE void (*material_set_struct_defaults)(const char *type, cog_bytes values);

    cog_component (*fog_component)(void);              // cog_fog's, on a camera's entity
    COG_THREADSAFE cog_fog (*get_default_fog)(void);   // the defaults beside cog_fog's fields
} cog_scene_api;
```

### Its name, version and getter

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls after ecs's. scene registers no loader. `cog_scene_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_SCENE_API         "cog.scene"
#define COG_SCENE_API_VERSION COG_VERSION_NUM(2, 0, 0)

const cog_scene_api *cog_scene_api_get(void);   // the registered scene at this header's version, or NULL

// Registers scene's plugin, which cog_plugin_register_builtins does after ecs's: cog's scene, under COG_SCENE_API, in
// the place of whatever is there. Requires core, ecs, gfx, platform and audio. It registers scene's components with
// ecs, so ecs's plugin comes before it, and a game's own components after: without ecs, or with a component of one of
// their names, it ends the process with a fatal log.
void cog_scene_builtin_register(void);

// Registers the loader of materials' files with core, for "*.material.json": each a material, had by
// scene_api->material_get, with what is its own under sub-ids, "gold.material.json#base_color_texture". Its keys, all of
// which may be left out: "shader", "features", "textures", "samplers", "vars", "blend", "cull", "depth_compare",
// "depth_write", "alpha_cutoff" and "instance_component". See architecture.md, Scene, Materials.
// cog_plugin_register_builtins_3d calls it, and cog_plugin_register_builtins does not. It needs core registered before
// it, and scene, gfx and ecs by the time a material loads. A material is PENDING until its shader has compiled, and so
// until there is a device.
void cog_material_loader_register(void);

// Registers shadows with scene, after cog_scene_builtin_register and before any other call of scene's: after one that
// makes or gets a scene, a mesh or a material, it ends the process with a fatal log. cog_plugin_register_builtins_3d
// calls it, and cog_plugin_register_builtins does not: a static or web game that calls neither carries nothing of them,
// its lights cast none, and the first that asks is logged, once, with what to call.
void cog_shadows_register(void);

// A list whose first level is the mesh scene_api->mesh_create would make of the same arguments, and the rest made from it
// by settings, NULL = the defaults of a cog_mesh_lods_settings. They share its buffers and go with the list. A mesh of too
// few triangles, or one that loses too much of its area as it is simplified, as leaves and hair do, has fewer, or none, and
// the list is then of the mesh alone. It is worked out in the call, about 1 ms for 1000 triangles natively. Each level's
// triangles are in an order of cog's, so a mesh whose own order shows, a blended one, is better given levels of the game's.
// What joints bend is made so that it still bends, but its sizes go by its box as it is stored: one that its skin draws
// much larger or smaller is better stored as large as it is drawn. Refused as mesh_create is, and, with 0 and the last
// error, for settings out of their range; scene_api->mesh_update refuses its meshes. Needs scene and gfx registered. A
// static or web game that does not call it, and registers no loader of models, carries nothing of what makes them.
COG_THREADSAFE cog_mesh_lods cog_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_mesh_lods_settings *settings);
```

**Requires:** core, ecs, gfx, platform, audio. **Uses if present:** none.

## mesh_anim

The api's header, in `cog/plugins/mesh_anim.h`, which includes `cog/core.h`, `cog/math.h`, `cog/plugins/ecs.h` and `cog/plugins/scene.h`.

Characters that move by their joints. A skeleton is a resource, joints with their names, parents and rest poses, and an entity with a `cog_skeleton` is a character: nothing else makes it one, and its joints are no entities. A skin is a resource too, which ties a mesh's vertices to those joints, and an entity with a `cog_skin` beside its `cog_mesh` is drawn as the character it stands below stands. A motion is a resource too, keys for the joints of a skeleton, and what a character plays is its `cog_motion_state`. The joints the game turns after it are its `cog_joint_turns`. A joint is named by its name in every call. A mesh with morph targets is an ordinary `cog_mesh`, made here with other shapes of its own beside its vertices. mesh_anim is an api, `cog_mesh_anim_api`, got as `mesh_anim_api` from the registry by `cog_mesh_anim_api_get()`, its fields named in this section by that pointer, `mesh_anim_api->joint_get_transform`. A call's log lines name it by its field, as `mesh_anim_api->joint_get_transform: ...`. The calls on a character are the update's, as scene's are. `cog_plugin_register_builtins` leaves it out, and `cog_plugin_register_builtins_3d` registers it, so a static or web game that makes neither that call nor its own links none of it. See architecture.md, Skeletal animation and Morph targets.

### Its types and constants

```c
// A resource each. On an entity each is a component too, a bare handle: cog_skeleton makes the entity a character, and
// cog_skin, on a skinned mesh's entity, ties the mesh to the nearest skeleton at or above it in the tree.
typedef struct cog_skeleton { uint64_t id; } cog_skeleton;
typedef struct cog_skin     { uint64_t id; } cog_skin;
typedef struct cog_motion   { uint64_t id; } cog_motion;   // a resource alone, in the CPU's memory

// A skeleton: joints, in any order, each hanging from its parent.
typedef struct cog_joint {
    const char   *name;     // not empty, and no other joint's of the skeleton
    const char   *parent;   // a joint's name; NULL = none, the joint standing in the character's own space
    cog_transform rest;     // where it stands while nothing plays, in its parent's space
} cog_joint;

typedef struct cog_skeleton_desc {
    const cog_joint *joints;        // copied, their names too
    uint32_t         joint_count;   // 0 = none: a character whose motions move morph targets alone
} cog_skeleton_desc;

// A skin: what a mesh's joints, its shader location 5, count into.
typedef struct cog_skin_joint {
    const char *name;           // a joint of the skeleton's
    cog_mat4    inverse_bind;   // from the mesh's space, as its vertices are, to the joint's, as the two were bound
    cog_box     reach;          // the box, in the joint's space, of every vertex that gives it a weight above 0, so
                                // of each vertex under inverse_bind; all zeros = no vertex follows it
} cog_skin_joint;

typedef struct cog_skin_desc {
    cog_skeleton          skeleton;      // the one it was made for
    const cog_skin_joint *joints;        // in the order the mesh's joints count them; copied
    uint32_t              joint_count;   // at least 1
} cog_skin_desc;

// A motion: keys for some joints of a skeleton and for some morph targets. It runs from the first key of all its tracks
// to the last, and one whose keys are all at one time is a pose, 0 seconds long.
typedef enum cog_motion_track_kind {
    COG_MOTION_TRACK_TURN, COG_MOTION_TRACK_MOVE, COG_MOTION_TRACK_SCALE,   // a joint
    COG_MOTION_TRACK_MORPH                                                  // a morph target's weight
} cog_motion_track_kind;

typedef struct cog_motion_track {
    const char           *joint;        // of the skeleton's; one track of each kind for a joint; NULL for a target
    cog_motion_track_kind kind;
    bool                  is_stepped;   // each key holds until the next, in place of going over to it
    uint32_t              key_count;    // at least 1
    const float          *times;        // seconds, each later than the one before
    const float          *values;       // for each key x, y, z, w of a rotation for a turn, x, y, z for a move or a scale, in
                                        // the place of the joint's own rest values, in its parent's space, and for a
                                        // target one number, its weight, kept as given
    const char           *target;       // for COG_MOTION_TRACK_MORPH, the morph target's name, on every mesh of the
                                        // character that has it; one track for a target; else NULL
} cog_motion_track;

typedef struct cog_motion_desc {
    cog_skeleton            skeleton;      // the one it was made for
    const cog_motion_track *tracks;        // copied, their keys too
    uint32_t                track_count;   // 0 = the rest pose, 0 seconds long
} cog_motion_desc;

// What a motion does once it has played to its end.
typedef enum cog_motion_end {
    COG_MOTION_HOLD,        // keeps the last pose: a death, a lid held open
    COG_MOTION_LOOP,        // starts over
    COG_MOTION_GIVE_BACK    // fades out so that it ends with the motion, over the time it faded in, and what plays below
                            // it shows again: a shot, a hit
} cog_motion_end;

#define COG_MOTION_MAX_PLAYING 8   // on one character, those on their way out among them
#define COG_MOTION_MAX_MIXED   4   // in one mix

// Given where a body part's name is: the character's morph targets, over all that plays elsewhere on it. Of a motion
// played here only the targets show, never its joints. No joint is found by this name.
#define COG_BODY_PART_MORPHS "cog:morphs"

// One motion a character plays. Its times are seconds since cog_motion_state's spawned.
typedef struct cog_motion_playing {
    cog_motion     motion;        // {0} = a free place
    const char    *body_part;     // the name of the joint it plays on with all below; NULL = the whole body;
                                  // COG_BODY_PART_MORPHS = its morph targets alone
    cog_motion_end end;
    uint32_t       mix;           // those of one mix have one number, from 1; 0 = it plays alone
    float          weight;        // its share in its mix, beside the others' of that number
    float          speed;         // the same for all of a mix
    float          start;         // the time since spawned, times speed, at which its own time, or its mix's, was 0
    float          fade_start;    // since when its fade runs, in, or out once it leaves
    float          fade_length;   // 0 = a cut
    float          leaving;       // 0 while it is to stay; else what it weighed as it was told to leave, from which it
                                  // falls to 0, or more where a later fade took it over, so that it goes on from
                                  // what it weighed then
} cog_motion_playing;

// What a character plays, on the entity with its cog_skeleton: written by the calls below, or given in a creation, an
// addition or a prefab, which then plays from when the entity appears. By default each motion has a weight and a speed
// of 1 and zeros elsewhere, so a file names a motion, and an end.
typedef struct cog_motion_state {
    cog_motion_playing motions[COG_MOTION_MAX_PLAYING];   // in no particular order, but a mix's in its own
    float              spawned;   // as cog_animation_state's: COG_FIELD_SPAWN_TIME
} cog_motion_state;

// The space a joint's place or a turn is given in.
typedef enum cog_joint_space {
    COG_JOINT_SPACE_PARENT,      // of the joint above it, or the character's for one with none
    COG_JOINT_SPACE_CHARACTER,   // the character's entity's own
    COG_JOINT_SPACE_WORLD
} cog_joint_space;

typedef enum cog_joint_turn_way {
    COG_JOINT_TURN_REPLACE,   // the rotation in place of what plays: a head that looks at someone
    COG_JOINT_TURN_ADD        // the rotation after what plays, about the space's axes: a spine that pitches with the aim
} cog_joint_turn_way;

#define COG_JOINT_MAX_TURNS 8   // on one character

typedef struct cog_joint_turn {
    const char        *joint;      // NULL = a free place
    cog_quat           rotation;
    cog_joint_space    space;
    cog_joint_turn_way way;
    float              weight;     // 0 to 1, how far from what plays to the turned
} cog_joint_turn;

// The joints of a character the game turns, on the entity with its cog_skeleton, written by
// mesh_anim_api->joint_turn.
typedef struct cog_joint_turns {
    cog_joint_turn turns[COG_JOINT_MAX_TURNS];   // in no particular order
} cog_joint_turns;

// Has its entity follow a joint: mesh_anim writes the entity's cog_transform, which it needs, in each
// scene_api->update, so the game does not. The entity is a child of the character, or stands below the entity of a
// joint above its own, by a cog_joint_bind too. What it holds is its child, with a transform of its own. One that names
// no joint of the character's stands at the character's place, with one warning.
typedef struct cog_joint_bind {
    const char *joint;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's
} cog_joint_bind;

// A morph target of a mesh made by mesh_anim_api->morph_mesh_create: how far it moves each vertex at a weight of 1.
typedef struct cog_morph_target {
    const char *name;        // NULL = it goes by its number among the mesh's, "target/0"
    cog_bytes   positions;   // a cog_vec3 for each vertex, how far it is moved; empty = none is
    cog_bytes   normals;     // the same for its normal, a change and not the moved normal itself; empty = none
    float       weight;      // what it shows where nothing says otherwise
} cog_morph_target;

#define COG_MORPH_MAX_TARGETS 256   // on one mesh
#define COG_MORPH_MAX_WEIGHTS 64    // on one entity

typedef struct cog_morph_weight {
    const char *target;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's; NULL = a free
                          // place
    float       weight;   // kept as given, below 0 and above 1 too
} cog_morph_weight;

// The weights the game gives morph targets by their names, on a character's entity, on a mesh's or on any between,
// written by mesh_anim_api->morph_set_weight and morph_clear_weight, or by the game itself. For each of its targets a
// mesh takes the first given for that name on its own entity or going up from it, as far as the nearest entity with a
// cog_skeleton, or the top of the tree where there is none.
typedef struct cog_morph_weights {
    cog_morph_weight weights[COG_MORPH_MAX_WEIGHTS];   // in no particular order
} cog_morph_weights;
```

### Its settings

```c
// How the boxes of characters are made, and which morph targets are too small to show, for the whole game. What a new game
// has is beside each field.
typedef struct cog_mesh_anim_settings {
    float box_margin;       // what a character's box grows by on each side while motions mix, as a part of its height, 0 or
                            // more; 0.15
    float box_poses;        // poses for each second of a motion that its box is made from, above 0 and up to 1000, for boxes
                            // made after it is set, each at a motion's first play with a skin; 15
    float smallest_morph;   // pixels: a mesh none of whose vertices its targets move so far in a view is drawn there in its
                            // own shape, 0 or more; 1
} cog_mesh_anim_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_anim_settings) == 12, "cog_mesh_anim_settings' layout");
```

### Its struct

```c
typedef struct cog_mesh_anim_api {
    // mesh_anim's components' ids, there from cog_mesh_anim_builtin_register on, which registers and describes
    // them:
    cog_component (*skeleton_component)(void);       // holds a bare cog_skeleton
    cog_component (*skin_component)(void);           // holds a bare cog_skin
    cog_component (*motion_state_component)(void);   // holds a cog_motion_state
    cog_component (*joint_turns_component)(void);    // holds a cog_joint_turns
    cog_component (*joint_bind_component)(void);     // holds a cog_joint_bind
    cog_component (*morph_weights_component)(void);   // holds a cog_morph_weights

    // Skeletons. One may have no joints. A joint with no name, two of one name, a parent that is no joint of it or a
    // ring of parents gives 0 and sets the last error, which names them. READY at once.
    COG_THREADSAFE cog_skeleton (*skeleton_create)(cog_resource res, const cog_skeleton_desc *desc);
    COG_THREADSAFE cog_skeleton (*skeleton_get)(const char *id);   // "hero.glb#skeleton/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skeleton_destroy)(cog_skeleton skeleton);

    // Skins, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint.
    COG_THREADSAFE cog_skin (*skin_create)(cog_resource res, const cog_skin_desc *desc);
    COG_THREADSAFE cog_skin (*skin_get)(const char *id);   // "hero.glb#skin/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skin_destroy)(cog_skin skin);

    // Motions, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint; two
    // tracks of one kind for one joint, or for one morph target, no key, times that do not rise or a number that is not
    // finite give 0 and set the last error. A target that no mesh has is no error.
    COG_THREADSAFE cog_motion (*motion_create)(cog_resource res, const cog_motion_desc *desc);
    COG_THREADSAFE cog_motion (*motion_get)(const char *id);   // "hero.glb#motion/Walk"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*motion_destroy)(cog_motion motion);

    // What a character plays. Each call takes the character's scene, whose clock it plays by, and writes its
    // cog_motion_state at once, the two that play adding it where the entity has none, which moves the entity's row as a
    // drain does, so a walk's pointers into its chunks are not valid after. body_part is a joint's name, for it and all
    // below it, NULL for the whole body, or COG_BODY_PART_MORPHS for its morph targets alone; each has motions, fades
    // and a speed of its own, and where two overlap the deeper joint's shows, and over them all what plays on
    // COG_BODY_PART_MORPHS. The name is kept, as by core_api->string_keep. Each gives false, and sets the last error,
    // for an entity with no skeleton and for a joint the skeleton has not, and false alone for scene 0 or an entity not
    // alive in its world. While the skeleton still loads its joints are not known: a call goes by the name as given,
    // and one the skeleton turns out not to have shows nothing.

    // Plays motion from its first key, what played on that body part leaving meanwhile, both over fade_seconds of the
    // scene's clock: 0 is a cut, and so is the whole body's from nothing. A part's comes in over what plays below it. A
    // motion still loading is left out until it is READY, then joins at the time it would have reached. Past
    // COG_MOTION_MAX_PLAYING it takes the place of the oldest on its way out, the one that began to leave first, and
    // never of one that is to stay: with none on its way out it logs a warning that names the character and gives
    // false, nothing changed.
    bool (*motion_play)(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds);
    // Plays count motions as one, 1 to COG_MOTION_MAX_MIXED, looping and in step: they go through their cycles
    // together, in a length between theirs by their weights, one of no length counting for nothing in it. weights are
    // shares of their sum, one for each: none below 0, and not all 0. More motions, or such weights, give false and set
    // the last error. Past COG_MOTION_MAX_PLAYING it makes room as motion_play does, for all its motions or for none.
    bool (*motion_play_mix)(cog_scene scene, cog_entity character, const char *body_part, const cog_motion *motions, const float *weights, uint32_t count, float fade_seconds);
    // Gives the mix that plays there other weights, one for each of its count motions, where it is in its cycle, so it
    // may be called at each update. False, with the last error, where no mix of count plays there.
    bool (*motion_set_weights)(cog_scene scene, cog_entity character, const char *body_part, const float *weights, uint32_t count);
    // The speed of what plays there now, 1 as it is played, from where it stands: 0 holds it, and below 0 it goes back,
    // one held at its end from there. False, with the last error, where nothing plays there.
    bool (*motion_set_speed)(cog_scene scene, cog_entity character, const char *body_part, float speed);
    // What plays there leaves over fade_seconds, for what plays below it, or for the whole body its rest pose. True
    // where nothing played.
    bool (*motion_stop)(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds);
    // Seconds into the motion that plays there, looped, or held at its ends, and a mix's first motion's. 0 where
    // nothing plays there, and until the motion is READY.
    float (*motion_get_time)(cog_scene scene, cog_entity character, const char *body_part);

    // The character's joints, by their names. Both give false and set the last error for an entity with no skeleton and
    // for a joint the skeleton has not, and false alone for scene 0, for an entity not alive in its world and while the
    // skeleton still loads.

    // Where a joint is as the scene's clock stands, all that plays and every turn in it, in view or not, on headless
    // too: in the world by the character's place now, as scene_api->entity_world_transform gives it. As a transform, as
    // an entity there would have; a skewed place, by uneven scales above it, gives the nearest. The first ask works out
    // the character's whole pose, which is kept, and may write it, so no two threads ask of one character at once.
    // false leaves *transform the one that moves nothing.
    bool (*joint_get_transform)(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space, cog_transform *transform);
    // Turns a joint after all that plays, from the root down, the joints below following, until it is turned again:
    // another call for that joint takes this one's place. weight is from 0 to 1, clamped, and at 0 the joint is let go,
    // exactly as what plays has it. It writes cog_joint_turns at once, as the calls above their component. A joint past
    // COG_JOINT_MAX_TURNS gives false and sets the last error.
    bool (*joint_turn)(cog_scene scene, cog_entity character, const char *joint, cog_quat rotation, cog_joint_space space, cog_joint_turn_way way, float weight);

    // Morph targets.

    // A mesh with target_count targets, an ordinary cog_mesh, scene's, drawn and destroyed as any other, but that
    // scene_api->mesh_update refuses it. layout, vertices and indices are scene_api->mesh_create's; all that is pointed
    // at is copied. Each target keeps only the vertices it moves, a position's change to 16 bits of the largest in the
    // mesh and a normal's to 8. No target gives a plain mesh. Refused, with 0 and the last error, which names the
    // target: positions or normals that are not one for each vertex, normals for a mesh without, two targets of one
    // name, more than COG_MORPH_MAX_TARGETS, a number that is not finite, more than 4194240 vertices, and targets that
    // take over 128 MiB together.
    COG_THREADSAFE cog_mesh (*morph_mesh_create)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count);

    // Weights. Each gives false alone for scene 0 and for an entity not alive in its world. The first two write
    // cog_morph_weights at once, adding it where the entity has none, as the calls that play motions do their component.

    // Gives target, by its name, weight, on entity and for the meshes below it (cog_morph_weights), over whatever
    // motion moves it, until it is given another or let go. At 0 the target is off. A name no mesh has is kept: once the
    // meshes are ready and drawn, one warning names it and the entity. The name is kept, as by core_api->string_keep.
    // False, with the last error, for a weight that is not finite, for no name, and for one name more than
    // COG_MORPH_MAX_WEIGHTS.
    bool (*morph_set_weight)(cog_scene scene, cog_entity entity, const char *target, float weight);
    // Lets go of what entity itself was given for target, or for all with NULL: a weight above it, a motion, or the mesh's
    // default shows again. True where there was none.
    bool (*morph_clear_weight)(cog_scene scene, cog_entity entity, const char *target);
    // What target shows at entity as the scene's clock stands, whoever set it, in view or not: the game's nearest
    // weight, else what the character's motions give, else the default of the first mesh, in tree order, that takes its
    // weights from entity or through it. False, with 0 in *weight, where none of the three gives it.
    bool (*morph_get_weight)(cog_scene scene, cog_entity entity, const char *target, float *weight);
    // The names of the targets of the meshes that take their weights from entity or through it, each once, in the
    // meshes' tree order and each mesh's own: up to capacity of them into names, valid until the game exits. Gives how
    // many there are, so a capacity of 0, with NULL, asks. A mesh still loading has none. 0 for scene 0 and for an entity
    // not alive in its world.
    uint32_t (*morph_get_targets)(cog_scene scene, cog_entity entity, const char **names, uint32_t capacity);

    // Every field counts from the next frame drawn, but box_poses. Refused whole, with the last error and nothing changed,
    // for a field outside its range, not finite, and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_mesh_anim_settings *settings);
    COG_THREADSAFE cog_mesh_anim_settings (*get_settings)(void);   // what was last set, or the defaults
} cog_mesh_anim_api;
```

A joint's name, given in a call, is any string equal to it. `mesh_anim_api->skeleton_create` copies all of its desc and takes the joints in any order; its error names the first joint found wrong, and for a ring of parents the joints in it. A rest pose's rotation need not be unit, and one of all zeros turns nothing.

`mesh_anim_api->joint_get_transform` may be called for two characters on two threads at once, and in a scene that no update has reached yet. A NULL joint or transform, or a space that is none of the enum's, gives false and sets the last error too.

`mesh_anim_api->skin_create` copies all of its desc. With its skeleton READY the skin is READY, or FAILED, as the call returns; a skeleton that is 0, stale or another type's resource, no joint and a joint with no name give 0 and set the last error, and a skeleton that fails later fails the skin. A `reach` changes nothing of how the mesh is drawn.

A mesh with a `cog_skin` is placed by its own entity's transform, as any, and bent in the character's space, so its entity stands where the character does: directly below it with a transform that moves nothing, or on the character's own entity. Meshes of one skin below one character share its joints' matrices. One is drawn in its bind pose, with a warning once for each skin and skeleton, where no skeleton is at or above it and where the skin fits the nearest one in no joint, or was made for one that is destroyed; and silently while its skin or that nearest skeleton still loads. A skin made for another skeleton is matched by the joints' names, and a joint the character lacks is stiff on the nearest above it that the character has, or on the character itself.

`mesh_anim_api->joint_turn` keeps the joint's name, as by `core_api->string_keep`. Its rotation need not be unit, and one of all zeros turns nothing. In the character's space and the world's, `COG_JOINT_TURN_REPLACE` gives the joint the very rotation that `mesh_anim_api->joint_get_transform` then tells in that space, and only a skew, by uneven scales above it, has it come near. A NULL joint, a space or a way that is none of the enum's, a rotation that is not finite and a weight that is not a number give false, set the last error and change nothing. At weight 0 a joint that is not turned is let go too, true and nothing written. A `cog_joint_turns` given in a creation, an addition or a prefab is worth the same as one the call wrote, and a joint in it that the skeleton has not turns nothing. In a file a turn's `space` is `"parent"`, `"character"` or `"world"`, the first where it is left out, its `way` `"replace"` or `"add"`, the same, and its `weight` 0, so a file gives it.

`mesh_anim_api->motion_create` copies all of its desc and takes the tracks in any order. A joint's track that names a morph target too, and a target's that names a joint or no target, give 0 and set the last error. A turn's rotations need not be unit, and one of all zeros turns nothing. With its skeleton READY the motion is READY, or FAILED, as the call returns; a skeleton that is 0, stale or another type's resource gives 0 and sets the last error, and one that fails later fails the motion. A motion made for another skeleton than the character's is matched by the joints' names and keeps the character's proportions; one that fits it in no joint, or whose skeleton is destroyed, shows nothing, but for one that moves morph targets alone, which fits any skeleton. A target goes by its name on every mesh of the character, and one that no mesh has is passed over silently.

`mesh_anim_api->motion_get` with a name its file does not have gives a motion that has failed. The error lists the motions the file has: it is logged once the file has loaded, and set as the last error too where the file has loaded before the call, and by a call that would play the motion.

`mesh_anim_api->motion_play` with motion 0 does nothing and gives false, silently. A motion that is stale or has failed, an `end` that is none of the enum's, a speed that is not finite and a `fade_seconds` that is not a finite number of 0 or more give false, set the last error and change nothing. A motion destroyed, or whose load fails, while it plays shows nothing: others that play fill in for it, and with none the character stands at rest.

A fade cut short by `mesh_anim_api->motion_play` has all that is on its way out fall from what it weighs at that moment to 0 over the new `fade_seconds`. `mesh_anim_api->motion_stop` hurries what is on its way out already and never slows it, so a game may call it at each update. What is on its way out no longer counts as playing, nor does a `COG_MOTION_GIVE_BACK` past its end: `mesh_anim_api->motion_get_time` gives 0 for them. `COG_MOTION_GIVE_BACK` fades out over `fade_seconds` though it was played from nothing, and one whose speed changes on its way out goes on from what it weighs, and ends with the motion still. The motions of a `cog_motion_state` that a game or a file gives, of the same body part and none on its way out, are mixed in equal shares, a mix among them as one.

`mesh_anim_api->motion_play_mix` with a motion 0 among its own does nothing and gives false, silently. A mix is refused for the rest as one motion is, and for no motions or no weights. Its length is that of its motions by their weights, those of no length left out: a walk of 1 second and a run of 0.6 at equal weights go through their cycles in 0.8. While all the weight is on motions of no length it is the plain mean of the others, so a mix that stands still keeps going, and moves from there once it is given other weights. A motion still loading has no length yet, so as it joins the mix may jump to where it would have been. Every motion of a mix loops, whatever `end` a `cog_motion_state` given by a game or a file has for it. `mesh_anim_api->motion_set_weights` is of the mix that plays, never of one on its way out, which keeps its weights and its step as it fades.

A body part's motions share out its weight among themselves alone, so one that shows nothing has the others of its part fill in for it, and with none the part shows what plays below. A joint that a part's motion does not move stands at rest within the part. A morph target that it has no track for shows what plays below, by that motion's share of the part, and the mesh's default at last. A motion on `COG_BODY_PART_MORPHS` fits any skeleton, whatever joints it moves, since none of them shows, and one with no track of a target shows nothing there. `mesh_anim_api->motion_stop` with NULL stops what plays on the whole body, and leaves the parts as they are. With a joint the skeleton has not, `mesh_anim_api->motion_get_time` gives 0 and sets the last error. In a file `body_part` is a joint's name, or `"cog:morphs"` for `COG_BODY_PART_MORPHS`, and the whole body where it is left out.

An entity with a `cog_joint_bind` needs a `cog_node` and a `cog_transform`. Its character is the nearest entity with a skeleton above it, never itself, so a rider with a skeleton of its own may hang on its horse's joint. Entities between them that hang on no joint keep the places the game gave them, and the bound one is at its joint all the same. With no character above it, and while the character's skeleton still loads, its `cog_transform` is left as it is. Its `cog_transform` is stamped only where the place changed. A joint that is not there is warned of once for each skeleton and name, however many entities hang on it.

`mesh_anim_api->morph_set_weight` works on any entity, one with no mesh or no skeleton, and one whose model still loads. A target's name, given in a call, is any string equal to it, case included. A NULL target, or a NULL weight in `mesh_anim_api->morph_get_weight`, gives false and sets the last error too. One that is refused changes nothing. A `cog_morph_weights` given in a creation, an addition or a prefab is worth the same as one the calls wrote; where it gives one name twice the first place counts.

`mesh_anim_api->morph_get_weight` gives the weight a game set, or a motion that plays, though no mesh has the target, or none yet. A mesh still loading has no default to tell. `mesh_anim_api->morph_get_targets` with NULL names and a capacity above 0 gives 0 and sets the last error.

A name with a weight on an entity is looked for among the targets of the meshes that take theirs from it or through it, once they are all READY and a view shows one of them. One that none has is warned of once for the entity, though it is let go and given again, and a mesh that has it may come later all the same. A name that a game writes through a pointer into a `cog_morph_weights` its entity had already is not looked for.

### Its name, version and getter

Its name, version and getter, and its plugin's register function. It registers no loader. `cog_mesh_anim_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_MESH_ANIM_API         "cog.mesh_anim"
#define COG_MESH_ANIM_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_mesh_anim_api *cog_mesh_anim_api_get(void);   // the registered mesh_anim at this header's version, or NULL

// Registers skeletal animation's plugin, which cog_plugin_register_builtins_3d does before the loader of models: cog's,
// under COG_MESH_ANIM_API, in the place of whatever is there. Requires core, platform, ecs and scene. It registers
// its components with ecs and subscribes to scene's two hooks, so ecs's plugin comes before it, and a game's own
// components after: without ecs, or with a component of one of their names, it ends the process with a fatal log.
void cog_mesh_anim_builtin_register(void);

// cog_mesh_lods_make for a mesh with targets: its first level is what mesh_anim_api->morph_mesh_create would make of the
// same arguments, and each simpler one has the same targets, by their names, over its own vertices. Refused as that one
// is, and for settings as cog_mesh_lods_make is. Needs scene, gfx and mesh_anim registered, and with a mesh_anim of the
// game's in the place of cog's gives a list of the mesh alone. A static or web game that does not call it, and registers
// no loader of models, carries nothing of what makes levels.
COG_THREADSAFE cog_mesh_lods cog_morph_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count, const cog_mesh_lods_settings *settings);
```

**Requires:** core, platform, ecs, scene. **Uses if present:** none.

## terrain

The api's header, in `cog/plugins/terrain.h`, which includes `cog/plugin.h`, `cog/math.h`, `cog/core.h`, `cog/plugins/gfx.h` and `cog/plugins/ecs.h`.

Large land. A terrain is a resource, a square of heights, and an entity with a `cog_terrain` beside its `cog_transform` shows it. Land wider than one terrain is several, side by side. The game asks where the ground is, at any number of places at once, and where a ray meets it. terrain is an api, `cog_terrain_api`, got as `terrain_api` from the registry by `cog_terrain_api_get()`, its fields named in this section by that pointer, `terrain_api->get_points`. A call's log lines name it by its field, as `terrain_api->get_points: ...`. A game registers it by a call of its own, `cog_terrain_builtin_register`, which neither `cog_plugin_register_builtins` nor `cog_plugin_register_builtins_3d` makes, so a static or web game that does not call it links none of it. See architecture.md, Terrain.

### Its types

Outside the struct.

```c
// Large land: square terrains of heights, side by side with no seam, simpler with distance, with holes and painted
// grounds. All terrains of a scene are of one number of squares and one grid step, and none is turned or scaled, by its
// own transform or by one above it: cog assumes it, and warns once of a terrain that is not so, naming what differs, and
// draws it as it comes. See architecture.md, Terrain.

// A terrain: its heights, its holes and its splat maps, a resource which any number of entities may show, and the
// component by which an entity shows it, beside its cog_transform, whose place is the terrain's corner of least x and
// z. Its look is the entity's cog_material: scene_api->update gives one without it the terrain's own, or
// "cog:materials/terrain". Described, so prefabs, saves and an agent's tools hold its id, never its heights.
typedef struct cog_terrain { uint64_t id; } cog_terrain;

// The height, in metres, that stands for a hole, and for where there is no terrain.
#define COG_TERRAIN_HOLE (-1.0e30f)

// All that is pointed at is copied.
typedef struct cog_terrain_desc {
    uint32_t         squares;         // a side: a power of two, patch_squares to 4096
    float            grid_step;       // metres from one height to the next; above 0
    float            lowest;          // metres above the entity that 0 stands for, and 65535; for good
    float            highest;         // above lowest
    const uint16_t  *heights;         // (squares + 1)^2, rows towards +Z, each towards +X, the first at the entity
    bool             holes;           // 65535 is a hole, taking out every square that touches it; else a height
    uint32_t         patch_squares;   // 16, 32 or 64; 0 = 16. Larger ones are fewer to choose and more triangles
    uint32_t         splat_points;    // a side of each splat map: 2^n + 1, squares + 1 at most
    const uint8_t   *splat_maps[2];   // splat_points^2 of 4 bytes, a weight for each of 4 grounds, rows as heights';
                                      // the second may be NULL, and the first where there are none: the set's ground 0
    const uint32_t  *grounds;         // the number in the material's set of each channel, the first map's then the
                                      // second's; NULL = 0, 1, 2 and so on
    uint32_t         ground_count;    // how many channels count, 4 at most for each splat map; 0 = all
    cog_gfx_texture  color_picture;   // the whole land from above, for far away, its outermost pixels on the terrain's
                                      // edges; 0 = none. The game's to keep and destroy
} cog_terrain_desc;

// A place on the ground. All zero where there is no terrain, a hole, or one still loading.
typedef struct cog_terrain_point {
    cog_entity terrain;    // the entity that shows it
    cog_vec3   position;   // in the world, on the triangle that is drawn from close by
    cog_vec3   normal;     // unit, smooth: mixed from the four heights' around, as the light has it
    uint32_t   ground;     // the number in the material's set of the ground there is most of
} cog_terrain_point;

typedef struct cog_terrain_hit {
    cog_terrain_point point;
    float             distance;   // along the ray
} cog_terrain_hit;

// A rectangle of a world's grid points, counted in grid steps from the world's origin.
typedef struct cog_terrain_area {
    int32_t  x, z;           // its least corner
    uint32_t width, depth;   // points along x and along z
} cog_terrain_area;

// How land is drawn, for the whole game, since terrains side by side with other numbers would part along their edge.
// What a new game has is beside each field.
typedef struct cog_terrain_settings {
    float picture_start, picture_end;   // metres from the camera from where a colour picture is mixed in, 0 or more,
                                        // and from where it is alone, above picture_start; 200, 300
    float square_pixels;                // a square that covers fewer pixels doubles in size, above 0; 6
    float slide;                        // the last part of a level's range over which its vertices slide to the next,
                                        // above 0 and up to 0.5; 0.15
} cog_terrain_settings;

COG_STATIC_ASSERT(sizeof(cog_terrain_settings) == 16, "cog_terrain_settings' layout");
```

### The api

```c
typedef struct cog_terrain_api {
    cog_component (*component)(void);   // holds a cog_terrain

    // A size that is no 2^n squares, or fewer than a patch's, returns 0 and sets the last error, naming those that fit,
    // as every other value the desc does not allow does.
    COG_THREADSAFE cog_terrain (*create)(cog_resource res, const cog_terrain_desc *desc);
    COG_THREADSAFE cog_terrain (*get)(const char *id);   // "levels/hills.terrain.json"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*destroy)(cog_terrain terrain);

    // What is asked and changed is a world's land, whichever terrains it is made of, as their entities stand at the
    // call, before any scene_api->update, shown or not and on any layers. It is the true ground, never the simpler one
    // that is drawn far away, and needs no GPU. A terrain still loading is not there yet. The normals along an edge
    // alone are as the last scene_api->update left them: a neighbour counts in them from the first that finds it, and
    // stays once it has gone.

    // The ground under each of count places, or over it: a place's y is not read. points: count of them. From any
    // threads at once, while none makes another call on the world, writes it or changes a terrain.
    void (*get_points)(cog_world world, const cog_vec3 *places, cog_terrain_point *points, uint32_t count);
    // The nearest place where ray meets the ground, from above alone and through holes; false, with *hit zeroed, for
    // none. scene_api->raycast leaves terrains out: for the nearest of both, cast both and compare the distances. From
    // threads as get_points.
    bool (*raycast)(cog_world world, cog_ray ray, cog_terrain_hit *hit);

    // Heights in metres, in the world, of area's points, width * depth of them, rows towards +Z, each towards +X. A
    // read gives COG_TERRAIN_HOLE for a hole and where there is no terrain. A write changes every terrain under area,
    // the row that two share in both, and is seen in the same frame; a read after it gives what it wrote. A height
    // outside a terrain's lowest to highest is cut to them, and COG_TERRAIN_HOLE opens a hole, which a height closes, in
    // a terrain made with holes: in another the point stays, which is warned of once. Where there is no terrain a write
    // does nothing. A write to a terrain that loads again is held until it has. The changes live as long as the
    // terrain does: a save holds none, and core_api->resource_reload brings its file's back. Best kept to about
    // 256 x 256 points a frame.
    void (*read_heights)(cog_world world, cog_terrain_area area, float *heights);
    void (*write_heights)(cog_world world, cog_terrain_area area, const float *heights);
    // How much of ground, a number in the material's set, there is at area's points, 0 to 255, laid out as heights. A
    // write shares out what is left among the point's other grounds, in proportion, and where there are none ground has
    // the point whole, whatever is written. Where a splat map has fewer points than there are heights only those on its
    // points count, and a read between them mixes. A terrain that does not have ground reads 0, as where there is none,
    // and is not painted, which is warned of once: list it in grounds from the start. All else is as for heights.
    void (*read_ground)(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t *weights);
    void (*write_ground)(cog_world world, cog_terrain_area area, uint32_t ground, const uint8_t *weights);

    // Every field counts from the next frame drawn, and nothing is compiled for it. Refused whole, with the last error
    // and nothing changed, for a field outside its range, not finite, and for NULL. A struct filled from nothing is not
    // the defaults: begin from get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_terrain_settings *settings);
    COG_THREADSAFE cog_terrain_settings (*get_settings)(void);   // what was last set, or the defaults
} cog_terrain_api;
```

`terrain_api->create` copies all of its desc, and the terrain is READY as it returns. It refuses a number of squares that is no power of two from 16 to 4096, a `grid_step` that is not above 0, a `highest` that is not above `lowest`, a number that is not finite, NULL heights, and, where there is a splat map, a `splat_points` that is no power of two and one more, or more than the heights a side, a second splat map without a first, a `ground_count` above 4 for each splat map, and a `color_picture` that is stale or no texture: each gives 0 and sets the last error. A height `h` stands `lowest + (highest - lowest) * h / 65535` metres above the entity.

With `holes` a height of 65535 is no height but the mark of a hole, which takes out every square that touches it, so the least hole is 2 by 2 squares, and the highest height is 65534. Without `holes` 65535 is a height as any other, the highest peak.

A splat map says how much there is of each of 4 grounds at each of its points, a second one of 4 more, and the weights at a point count by their share of the sum of both. Points with no weight at all have the first channel's ground. A ground is a layer of the textures of the entity's `cog_material`, its set, most often one of `cog:shaders/terrain`, and `grounds` gives its number there. One the set does not have is drawn as its last, by the layers of the material's `base_color_texture`, which is warned of once, naming the terrain and the number. A channel past `ground_count` counts for nothing, whatever it holds. Without a splat map all of the land is the set's ground 0.

`color_picture`, a 2D texture of any size, takes the grounds' place far away: mixed in from `picture_start` metres from the camera and alone from `picture_end`, 200 and 300 by default (`terrain_api->set_settings`). Its first pixel is the land's corner of least x and z, its rows run towards +Z and each towards +X, and the middles of its outermost pixels stand on the terrain's edges, so terrains side by side have those in common. The terrain holds no more than its handle: it is drawn once the picture has loaded, and where that failed, or was destroyed, the grounds are drawn far away too.

`terrain_api->get` gives the terrain of a file, `*.terrain.json`, PENDING until it is whole:

```json
{"grid_step": 1, "lowest": -20, "highest": 480, "heights": "hills.r16", "holes": true,
 "splat_maps": ["hills_splat.png"], "grounds": [0, 3, 7, 12], "material": "materials/land.material.json",
 "color_picture": "hills_color.png"}
```

`grid_step`, `lowest`, `highest` and `heights` are needed. `holes` left out is `false`, as in `cog_terrain_desc`. `heights` names a file in the terrain's own folder, or in one below it, ending in `.r16`: the heights as 16-bit numbers one after another, little-endian, with no header, rows as `cog_terrain_desc`'s. Its size gives the squares, and one that is no 17, 33, 65, 129, 257, 513, 1025, 2049 or 4097 heights a side fails the id, naming those. `splat_maps` lists one or two splat maps, each an 8-bit PNG, RGB or RGBA, named as `heights` is, whose red, green, blue and alpha are its channels' weights, alpha 0 where it has none, read to the byte. Its side is `splat_points`, and one that does not fit the heights fails the id, naming those that do, as a second of another size than the first does, and a third. `grounds`, up to 4 numbers for each splat map, is `cog_terrain_desc`'s, and needs `splat_maps`. `material` is a material's whole id, not one from the file's folder: `scene_api->update` gives it to an entity that shows the terrain and has no `cog_material`, and an entity's own takes its place. `color_picture` is an image, named as `heights` is, got by `gfx_api->texture_get` once the other files are read: a texture by its id, with an image's traits. A key it does not know is logged as a warning with its line, and a wrong value fails the id with its line. `core_api->resource_reload` reads all of its files again, and the terrain is there as it was until they are read; an entity given the file's material then has the one the file names now.

`terrain_api->get_points` fills all of `points`, whatever it finds. Each call goes over the world's terrains once, so many places are best asked for in one. A place in a hole is on no ground of that terrain, by the same squares as are drawn. A place belongs to a terrain up to a hundredth of a grid step past its edges, so none falls between two that stand side by side, and where two terrains stand over one place the first in the world's order gives the point. Every square is cut in two by the diagonal from its corner at (x + 1, z) to that at (x, z + 1), and the height is the triangle's. The normal is mixed from those at the square's four corners, each worked out from the heights on both sides of it: x and z are mixed, and y is what makes them a unit, as in the light. `ground` is the number of the ground with the greatest weight, the splat maps' four points around mixed, as the terrain has it and whether the set has it or not. A terrain counts by its entity's place in the world, its ancestors' transforms among it, and never by a turn or a scale; an entity without a `cog_transform` shows none. A world of `{0}` gives points all zero silently, and a stale world, or an entity whose terrain was destroyed, does so and sets the last error. A NULL `points` does nothing and sets the last error, and NULL `places` gives points all zero and sets it.

`terrain_api->raycast` gives in `point` what `terrain_api->get_points` gives there, by the same squares, holes and triangles, and in `distance` how many lengths of the ray's direction away it is, so metres where that is a unit. A ray that starts under the ground comes out of it without a hit, and may meet it from above further on. Of terrains whose ground it meets at one distance the first in the world's order is hit. A ray of no direction, or with a number that is not finite, meets nothing. A world of `{0}`, a stale one and an entity whose terrain was destroyed are as for `terrain_api->get_points`, and a NULL `hit` gives `false` and sets the last error.

`terrain_api->read_heights` and `terrain_api->write_heights` count an area's points by the grid step of the world's first terrain. A terrain whose corner is at no whole step counts at the nearest, and one of another step is passed over. Where two terrains stand over one point the first in the world's order that has land there is read, and both are written. A height is kept as the terrain's nearest whole number, so a read gives it to within half of one, 4 mm over a range of 500 metres; in a terrain with holes the highest is 65534. A write counts by the entity's own height, so of two entities that show one terrain at two heights the second in the world's order says how high the land is. A terrain still loading for the first time is not there, so a write to it does nothing: wait until its id is READY. One that loads again reads as it was until it has loaded, and then has the file's heights with the writes held over them, in the order they came; unloaded meanwhile, or failed, it drops them. One that a loader of the game's own makes by `terrain_api->create` is kept as its id loads again, as any resource still alive is, so its changes stay. `get_points` has a write's heights at once, and its normals but along an edge that two terrains share, whose follow with the next `scene_api->update`. A world of `{0}` reads all holes and writes nothing, silently, and a stale one does so and sets the last error, as NULL `heights` does. Neither may be called beside another call on the world or on a world that shows the same terrain.

`terrain_api->read_ground` and `terrain_api->write_ground` take the same areas, find the same terrains and are held by the same reload, in one order with the heights' writes. `ground` is a number in the material's set, whichever channel of a terrain holds it; one that a terrain's `grounds` list more than once is one ground, which a write puts into the first of its channels. A weight read is the ground's share of all there is at the point, out of 255, as it is drawn: a point with no weight at all has the first channel's ground whole, and a terrain without a splat map ground 0, whole everywhere. A read after a write gives the number written, but where the point had no other ground: there it is 255, and to take a ground away the game paints another. A weight written where a read gives that already changes nothing. The others keep their proportion to a whole number, also where a ground is painted a little at a time; a ground of which so little is left that it comes to 0 is gone from the point. Where a splat map's points stand 2, 4 or more grid steps apart, counted from the terrain's corner, what is written between them is passed over, and what is read there is mixed from the points around. In a hole the grounds are as on land. Where two terrains stand over one point the first in the world's order that has the ground is read. A write of anything but 0 to a terrain that does not have the ground is warned of, once for that terrain. `get_points` has a write at once.

### Its name, version, getter and register function

`cog_terrain_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_TERRAIN_API         "cog.terrain"
#define COG_TERRAIN_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_terrain_api *cog_terrain_api_get(void);   // the registered terrain at this header's version, or NULL

// Registers terrain's plugin, which neither cog_plugin_register_builtins nor cog_plugin_register_builtins_3d does:
// cog's, under COG_TERRAIN_API, in the place of whatever is there, with the loader of "*.terrain.json". Requires core,
// platform, gfx, ecs and scene, and for a file that names a material, cog_material_loader_register. It registers its
// component with ecs and its loader with core, so their plugins come before it, and a game's own components after:
// without them, or with a component of its name, it ends the process with a fatal log.
void cog_terrain_builtin_register(void);
```

**Requires:** core, platform, gfx, ecs, scene. **Uses if present:** none.

## ui

The api's header, in `cog/plugins/ui.h`, which includes `cog/core.h`, `cog/math.h`, `cog/plugins/gfx.h`, `cog/plugins/ecs.h`, `cog/plugins/scene.h` and `cog/plugins/text_input.h`.

Layout and interaction for a game's interface on scene's tree. An element is an entity carrying `cog_ui_element` beside its `cog_node`, made, changed and destroyed through the game's own command buffers: ui has no elements, strings or creation calls of its own. An element hidden through `cog_visibility`, its own or a node's above it, is left out with all inside it: it takes no room, no pointer and no focus, and a focus keeper inside it goes, until it shows again. Each update `ui_api->update` lays the tree out and derives, through a command buffer of ui's own that it applies itself, what changed alone, so a still screen writes, stamps and uploads nothing. ui's calls are not thread-safe: the game calls them from its update, as scene's, never beside a walk or a render. ui is an api, `cog_ui_api`, got as `ui_api` from the registry by `cog_ui_api_get()`, its fields named in this section by that pointer, `ui_api->update`. A call's log lines name it by its field, as `ui_api->focus: ...`. ui reaches gfx, platform, text input, scene, ecs and core through the registry, so a wrapper of gfx sees the text infos its layout reads and the texts its fields write, and a wrapper of text input what it turns on and off. See architecture.md, UI and Plugins.

### Its types and constants

Outside the struct.

```c
typedef struct cog_ui { uint64_t id; } cog_ui;

// An element's flags, each a role ui gives it:
#define COG_UI_AUTO_WIDTH        (1u << 0)    // as wide as its content
#define COG_UI_AUTO_HEIGHT       (1u << 1)    // as high as its content
#define COG_UI_AUTO_SIZE         (COG_UI_AUTO_WIDTH | COG_UI_AUTO_HEIGHT)
#define COG_UI_LEFT              (1u << 2)    // that edge is set, at edges and edges_share
#define COG_UI_RIGHT             (1u << 3)
#define COG_UI_TOP               (1u << 4)
#define COG_UI_BOTTOM            (1u << 5)
#define COG_UI_FILL_X            (COG_UI_LEFT | COG_UI_RIGHT)   // both opposite edges set, giving the parent nothing
#define COG_UI_FILL_Y            (COG_UI_TOP | COG_UI_BOTTOM)
#define COG_UI_FILL              (COG_UI_FILL_X | COG_UI_FILL_Y)
#define COG_UI_WRAP              (1u << 6)    // a horizontal breaks into lines, a vertical of a set height into columns, a text wraps
#define COG_UI_FLOATING          (1u << 7)    // out of its parent's line
#define COG_UI_STAY_ON_SCREEN    (1u << 8)    // floating, and slid back into its root's area once placed
#define COG_UI_COVER_SCREEN      (1u << 9)    // a root that ignores the safe area
#define COG_UI_KEEP_WIDTH        (1u << 10)   // never shrunk
#define COG_UI_KEEP_HEIGHT       (1u << 11)
#define COG_UI_IGNORE_SPRITE     (1u << 12)   // its sprite gives it no size and no ratio
#define COG_UI_IGNORE_CHILDREN   (1u << 13)   // its children give it no size
#define COG_UI_TARGET            (1u << 14)   // gets interactions; what is inside it and no target gives it its presses
#define COG_UI_PASS_POINTER      (1u << 15)   // lets the pointer through to what lies beneath, though it draws, with what is inside it and no target
#define COG_UI_FOCUSABLE         (1u << 16)   // takes focus, and is a target
#define COG_UI_DRAGGABLE         (1u << 17)   // is dragged, and is a target: past the drag threshold COG_UI_DRAG_START, _DRAG and _DRAG_END, never a click
#define COG_UI_OWN_CURSOR        (1u << 18)   // the pointer has its cursor's shape over it and what is inside it; without, its parent's
#define COG_UI_SCROLL_X          (1u << 19)   // a scroll area along X, its content moved by its cog_ui_scroll
#define COG_UI_SCROLL_Y          (1u << 20)
#define COG_UI_CARET             (1u << 21)   // a text field's caret: at its caret, as high as its line, while it is edited and not blinking off; hidden otherwise
#define COG_UI_FOCUS_FIRST       (1u << 22)   // takes focus first inside the focus keeper around it
#define COG_UI_KEEP_FOCUS_INSIDE (1u << 23)   // a focus keeper, such as a dialog: navigation stays inside, and cancel dismisses it
#define COG_UI_ADJUSTABLE_X      (1u << 24)   // takes left and right as COG_UI_ADJUST while focused, not focusable by itself
#define COG_UI_ADJUSTABLE_Y      (1u << 25)   // takes up and down so
#define COG_UI_DRAG_SCROLL       (1u << 26)   // on a scroll area: the left button drags its content past the drag threshold, which then coasts
#define COG_UI_TRACK_X           (1u << 27)   // a child of a scroll area: its scrollbar's track along X, at its bottom, a target ui sizes, places and hides
#define COG_UI_TRACK_Y           (1u << 28)   // its track along Y, at its right
#define COG_UI_THUMB             (1u << 29)   // a child of a track: its thumb, a target ui sizes and places, dragged by the left button
#define COG_UI_SELECTION         (1u << 30)   // a child of a text field: a rectangle of its selection, the first, the block of whole lines or the last, in order, while it is edited; hidden otherwise. Drawn over the text, so translucent
#define COG_UI_COMPOSITION       (1u << 31)   // a child of a text field: a rectangle of the IME's composition, the first, the block of whole lines or the last, in order, while it is edited and composing; hidden otherwise. Its underline

// An element's states, rising: of two, the higher is later here, and the game's own are above them all. The game's are
// in cog_ui_element's states, ui's in cog_ui_state; an element is in its own, ui's and its parent's, a COG_UI_FLOATING
// one in none of its anchor's.
#define COG_UI_DISABLED   (1u << 0)   // the game's: switched off
#define COG_UI_ACTIVE     (1u << 1)   // the game's: switched on or chosen, as an open tab
#define COG_UI_FOCUSED    (1u << 2)   // ui's: what keys and gamepad buttons act on, while the focused look shows
#define COG_UI_HOVERED    (1u << 3)   // ui's: under the pointer
#define COG_UI_PRESSED    (1u << 4)   // ui's: held by a press
#define COG_UI_EDITING    (1u << 5)   // ui's: a text field being typed into
#define COG_UI_GAME_STATE (1u << 6)   // the lowest of the game's own; its others are the bits above it

// An element's layout, how it places its children: an overlay in its content box, a horizontal from left to right, a
// vertical from top to bottom, a grid in cells.
enum { COG_UI_OVERLAY, COG_UI_HORIZONTAL, COG_UI_VERTICAL, COG_UI_GRID };

// An alignment, where children sit in the room their parent has to spare along an axis and how it is spread among
// them; along a horizontal's or vertical's main axis its own, and across it, or in an overlay, each child's as a line
// of one. 0 is start in align_x and align_y, and the parent's in align_self_x and align_self_y.
enum {
    COG_UI_START = 1,
    COG_UI_CENTER,
    COG_UI_END,
    COG_UI_STRETCH,         // along: AUTO children with no share and no stretch weight stretch by 1; across: they fill
    COG_UI_SPACE_BETWEEN,   // across: stretch
    COG_UI_SPACE_AROUND,    // across: centre
    COG_UI_BASELINE,        // across a horizontal: on one baseline, one with none centred; elsewhere: centre
};

// How an element's sprite lies in its content box: stretched over it, contained, as large as fits with its ratio, in its
// middle, or covering it, as small as covers it with its ratio, in its middle, and cut to it.
enum { COG_UI_FIT_STRETCH, COG_UI_FIT_CONTAIN, COG_UI_FIT_COVER };

// Written by the game, beside cog_node. Sizes are in the world units of the camera its root is under. Zero is zero:
// with no COG_UI_AUTO_* flag a size of 0 is 0, so a zeroed element is 0×0. An element whose parent is an orthographic
// camera is a root, laid out in that camera's viewport, inside the window's safe area where the camera draws into the
// window.
typedef struct cog_ui_element {
    cog_gfx_sprite sprite;                     // shows one or the other
    cog_gfx_text   text;                       // the game's own: it makes, updates and destroys it
    cog_color      color;                      // multiplies them, 0 = white; with neither, a colour panel over its box
    uint32_t       flags;                      // COG_UI_*
    uint32_t       states;                     // the game's: COG_UI_DISABLED, COG_UI_ACTIVE and its own from COG_UI_GAME_STATE
    uint8_t        layout;                     // COG_UI_OVERLAY, _HORIZONTAL, _VERTICAL or _GRID; 0 = overlay
    uint8_t        align_x, align_y;           // its children's, COG_UI_START to COG_UI_BASELINE; 0 = start
    uint8_t        align_self_x, align_self_y; // its own across its parent's line; 0 = as its parent says
    uint16_t       columns, rows;              // a grid's; 0 = it chooses
    float          width, height, width_share, height_share;   // an exact value is added to its share of the parent
    float          min_width, min_height, min_width_share, min_height_share;   // 0 = its content's
    float          max_width, max_height, max_width_share, max_height_share;   // 0 = none
    cog_insets     padding, edges, edges_share;
    float          gap_x, gap_y, stretch_x, stretch_y;
    float          aspect;                     // width to height; 0 = its sprite's
    cog_vec2       pivot, offset;              // pivot: shares of its size; offset: slides it and all inside it after layout, unrounded
    cog_material   material;                   // for the sprites inside it, inherited down; 0 = its parent's
    cog_material   text_material;              // for the texts inside it, inherited down; 0 = its parent's
    cog_color      tint;                       // multiplies its colour and every colour inside it; 0 = white
    uint8_t        fit;                        // COG_UI_FIT_STRETCH, _CONTAIN or _COVER; 0 = stretch
    uint8_t        cursor;                     // a cog_cursor, the shape over it with COG_UI_OWN_CURSOR
} cog_ui_element;

// Derived by ui_api->update, which the game reads but never writes: an element's box in its root's space, +Y down from
// the top left of its root's area, under an orthographic camera its viewport's, and its content box, inside its
// padding. Stamped only where it changed; removing cog_ui_element takes it away. ui also writes the position alone of
// each element's cog_transform, adding one where it has none, turned over to +Y up: its box's top left, or where its
// sprite's or text's pivot lies where it shows one; scale and rotation stay the game's, and removing cog_ui_element
// leaves the transform.
typedef struct cog_ui_box {
    cog_rect rect;
    cog_rect content;
} cog_ui_box;

// Derived by ui_api->update, which the game reads but never writes: the element's own COG_UI_FOCUSED, _HOVERED,
// _PRESSED and _EDITING, stamped only where they change and kept out of the element, so a hover marks no element
// changed; an element without it is in none. Removing cog_ui_element takes it away.
typedef struct cog_ui_state {
    uint32_t states;
} cog_ui_state;

// Written by the game beside an element: what it shows in its states. An entry counts for every state in its mask, and
// the highest state the element is in with an entry wins, the last entry for it among several: its sprite replaces the
// sprite ui derives, a sprite's or a colour panel's, and its colour the element's, 0 keeping the element's own. A look
// never changes a size: layout reads the element's own sprite.
typedef struct cog_ui_look {
    uint32_t       states;   // COG_UI_DISABLED and the rest; 0 = an entry unused
    cog_color      color;    // times the tints it is in, as the element's
    cog_gfx_sprite sprite;   // nothing on a text
} cog_ui_look;

typedef struct cog_ui_looks {
    cog_ui_look looks[4];
} cog_ui_looks;

// Written by the game beside a focusable element where the laid-out rectangles mislead: the element each direction
// moves focus onto from it, {0} for the nearest that way. One focus cannot move onto counts as {0}; the element itself
// keeps focus there.
typedef struct cog_ui_neighbours {
    cog_entity up, down, left, right;
} cog_ui_neighbours;

// Written by the game beside an element, for an agent to find it by, whatever the language (see MCP): no player sees it,
// ui does nothing with it, and several elements may share one.
typedef struct cog_ui_name {
    const char *name;   // shared, not copied: a literal, or what core_api->string_keep gives
} cog_ui_name;

// On a scroll area, an element with COG_UI_SCROLL_X or _SCROLL_Y, added by ui_api->update as cog_ui_box is: how far its
// content is scrolled from its start, in its root's units, and how far it can go, which ui writes. The game writes
// position to jump, ending any glide or coast along that axis; ui holds it within range, a position past the end meaning the
// end, so FLT_MAX follows a log's end, and one not finite counts as 0, logged. Stamped only where it changed.
typedef struct cog_ui_scroll {
    cog_vec2 position;
    cog_vec2 range;
} cog_ui_scroll;

// What happened to a target, an element with COG_UI_TARGET, in the order it happened:
typedef enum cog_ui_interaction_kind {
    COG_UI_DOWN,           // a press on it
    COG_UI_UP,             // the release of a press on it, wherever the pointer is
    COG_UI_CLICK,          // a release over it, after its COG_UI_UP, unless the press became a long press or a drag
    COG_UI_DOUBLE_CLICK,   // after a COG_UI_CLICK: the second of two whose presses came within the double-click time and the drag threshold
    COG_UI_LONG_PRESS,     // a press held within the drag threshold for the long-press time
    COG_UI_IN,             // the pointer coming onto it
    COG_UI_OUT,            // the pointer leaving it, or it being disabled or gone under the pointer
    COG_UI_CANCEL,         // a press lost without a release: cancelled by platform, the target disabled or gone, the button pressed again, or a COG_UI_DRAG_SCROLL area's content dragged
    COG_UI_DWELL,          // once, when the pointer has rested on it for the dwell time
    COG_UI_FOCUS_IN,       // focus coming onto it
    COG_UI_FOCUS_OUT,      // focus leaving it
    COG_UI_DRAG_START,     // a COG_UI_DRAGGABLE target's hold first past the drag threshold, as an update ends or at its release
    COG_UI_DRAG,           // after COG_UI_DRAG_START, as each update ends until the release, though nothing moved
    COG_UI_DRAG_END,       // the release of a drag, before its COG_UI_UP, and no COG_UI_CLICK
    COG_UI_EDIT_START,     // a text field starting to be edited
    COG_UI_EDIT,           // a text field's string changed by editing
    COG_UI_SUBMIT,         // a text field submitted, by Enter or the press action, before its COG_UI_EDIT_END
    COG_UI_EDIT_END,       // a text field no longer edited
    COG_UI_DISMISS,        // cancel, or ui_api->dismiss, reaching it, the innermost focus keeper, not disabled
    COG_UI_ADJUST,         // a direction it took, focused and adjustable along it, at the press and each repeat
} cog_ui_interaction_kind;

typedef struct cog_ui_interaction {
    cog_entity entity;     // the target
    uint8_t    kind;       // cog_ui_interaction_kind
    uint8_t    button;     // cog_mouse_button; a finger is the left one; COG_UI_IN, _OUT, _DWELL, _FOCUS_*, _EDIT_*, _EDIT, _SUBMIT, _DISMISS and _ADJUST: 0
    cog_vec2   position;   // the pointer, in the target's root's units, +Y down from its top left, as cog_ui_box; a press by the bindings: the target's centre
    cog_vec2   moved;      // drags: since the last report, in the target's root's units; COG_UI_DRAG_START: 0; COG_UI_ADJUST: the direction, -1 or 1 along its axis
    cog_entity over;       // drags: the target under the pointer, disabled or not, the drop target; {0} for none
} cog_ui_interaction;

// What a player asks of focus, by the keys and gamepad buttons bound to it:
typedef enum cog_ui_action {
    COG_UI_ACTION_UP, COG_UI_ACTION_DOWN, COG_UI_ACTION_LEFT, COG_UI_ACTION_RIGHT,   // to the nearest that way
    COG_UI_ACTION_NEXT, COG_UI_ACTION_PREVIOUS,   // in tree order, wrapping; Shift held turns next into previous
    COG_UI_ACTION_PRESS,                          // a left press and release of what has focus
    COG_UI_ACTION_DISMISS,                        // cancel
    COG_UI_ACTION_PAGE_UP, COG_UI_ACTION_PAGE_DOWN,
    COG_UI_ACTION_COUNT
} cog_ui_action;

// A stick bound whole, to the directions or to scrolling:
enum { COG_UI_STICK_NONE, COG_UI_STICK_LEFT, COG_UI_STICK_RIGHT };

#define COG_UI_ANY_GAMEPAD UINT32_MAX   // the bindings' gamepad: a pad in any slot drives ui

typedef struct cog_ui_binding {
    uint16_t keys[4];   // cog_key; COG_KEY_UNKNOWN = none
    uint32_t buttons;   // 1 << cog_gamepad_button for each bound
} cog_ui_binding;

// ui's bindings, each action's keys and gamepad buttons, with no chords and no mouse buttons. Defaults: the arrows,
// the d-pad and the left stick move, Enter and COG_GAMEPAD_SOUTH press, Escape and COG_GAMEPAD_EAST dismiss, Tab is
// next and Shift+Tab previous, Page Up and Page Down page, the right stick scrolls, any gamepad. A held gamepad button
// or stick repeats its action on ui's timing, a key on the system's; press and dismiss act once a press.
typedef struct cog_ui_bindings {
    cog_ui_binding actions[COG_UI_ACTION_COUNT];   // by cog_ui_action
    uint8_t        move_stick, scroll_stick;       // COG_UI_STICK_NONE, _LEFT or _RIGHT
    uint32_t       gamepad;                        // a slot, or COG_UI_ANY_GAMEPAD
} cog_ui_bindings;

// ui's settings, each 0 for its default.
typedef struct cog_ui_settings {
    float drag_threshold;      // points, times the window's scale; 0 = 4
    float double_click_time;   // seconds from press to press; 0 = 0.5
    float long_press_time;     // seconds; 0 = off
    float dwell_time;          // seconds; 0 = off
    float focus_repeat_delay;      // seconds a held gamepad button or stick waits before its action repeats; 0 = 0.4
    float focus_repeat_interval;   // seconds between its repeats; 0 = 0.1
    float stick_threshold;         // how far a stick is pushed to count as a direction, 0 to 1; 0 = 0.5
    bool  always_show_focus;       // the focused look shows while the pointer is in use too
    float scroll_step;             // units a notch of the wheel scrolls; 0 = 60
    float scroll_glide;            // seconds a notch or ui_api->scroll_into_view glides for, slowing by the square of the time left; 0 = 0.1
    bool  instant;                 // nothing glides or coasts: a scroll is where it is headed at once
    float caret_blink_time;        // seconds a text field's caret shows, then hides, solid while typing; 0 = 0.53
    bool  steady_caret;            // the caret never blinks
    float stick_scroll_speed;      // units a second the scroll stick scrolls at, pushed to its end; 0 = 800
    float scroll_coast;            // seconds content dragged by COG_UI_DRAG_SCROLL coasts for once released, slowing evenly; 0 = 0.5
    float text_drag_scroll_time;   // seconds a drag past a text field's side takes to select on as far as the pointer is past it; 0 = 0.2
} cog_ui_settings;

// A text field: an element that also carries the game's cog_ui_field, focusable, and so a target, as though it had
// COG_UI_FOCUSABLE, and showing the text cursor shape unless it has COG_UI_OWN_CURSOR. Its string is its own: ui writes
// an edit into it and tells COG_UI_EDIT, so typing costs the game no calls; the game reads it when it cares, through
// ecs_api->entity_read, and may set it at any time by ecs_api->string_set, the caret staying where it was, or at the
// end where that is past it. The element's text gives the font and the style alone, its own string shown nowhere: any
// number of fields may share one, but no label that wraps, whose width ui writes into its style. From it ui makes each
// field the text it draws at the first ui_api->update to lay it out, follows a change of either, and destroys it once
// the field is gone or no field, or with the ui; a field whose element has no text shows none and cannot be edited.
// Typing, Backspace and Delete go by gfx's characters, a code point with the combining marks after it; control
// characters and line and paragraph separators are never typed. The text never sets its width, but sets its height: a
// single line sits in the middle of its content box and, while it is edited, slides across just far enough to keep the
// caret in view; a multi-line field's text sits at the top and wraps, as COG_UI_WRAP has it, and the field is a scroll
// area along Y, as COG_UI_SCROLL_Y has it, growing up to its maximum height and then scrolling, at once, just far
// enough to keep the caret in view as it is typed at or moved.
#define COG_UI_FIELD_MULTILINE       (1u << 0)   // many lines, wrapping and scrolling along Y; Enter breaks a line, a line break counting as a character
#define COG_UI_FIELD_SUBMIT_ON_ENTER (1u << 1)   // a multi-line field submits on Enter, and Shift+Enter breaks a line

typedef struct cog_ui_field {
    char    *string;       // UTF-8, what the player has typed, the entity's own, a COG_FIELD_STRING_COPY: changed in a living field by ecs_api->string_set alone; NULL = empty. A command and a prefab copy what they are given
    uint32_t flags;        // its COG_UI_FIELD_* flags; 0 for one line
    uint32_t max_length;   // in characters; 0 = none. An insert takes the whole characters that fit once the selection is gone; where none fit nothing changes
    uint8_t  kind;         // the cog_text_input turned on while it is edited; COG_TEXT_INPUT_OFF = text, or password where its text's style has a mask
    bool   (*allow)(void *payload, uint32_t code_point);   // asked of each code point typed, before ui writes; NULL allows everything. No file or tool knows of it or its payload, so the game gives them again to a field it loads
    void    *allow_payload;
} cog_ui_field;

// Added by ui to a field as it starts being edited, and written by the game to set it: the selection, in bytes into
// the string, equal for a bare caret. It is kept once editing ends, so editing resumes where it was. An offset past
// the end stands for the end, and one inside a character for its start.
typedef struct cog_ui_selection {
    uint32_t anchor, caret;
} cog_ui_selection;

COG_STATIC_ASSERT(sizeof(cog_ui_element) == 200 && offsetof(cog_ui_element, color) == 16 &&
                  offsetof(cog_ui_element, flags) == 20 && offsetof(cog_ui_element, states) == 24 &&
                  offsetof(cog_ui_element, layout) == 28 && offsetof(cog_ui_element, columns) == 34 &&
                  offsetof(cog_ui_element, width) == 40 && offsetof(cog_ui_element, min_width) == 56 &&
                  offsetof(cog_ui_element, max_width) == 72 && offsetof(cog_ui_element, padding) == 88 &&
                  offsetof(cog_ui_element, gap_x) == 136 && offsetof(cog_ui_element, aspect) == 152 &&
                  offsetof(cog_ui_element, pivot) == 156 && offsetof(cog_ui_element, offset) == 164 &&
                  offsetof(cog_ui_element, material) == 176 && offsetof(cog_ui_element, text_material) == 184 &&
                  offsetof(cog_ui_element, tint) == 192 && offsetof(cog_ui_element, fit) == 196 &&
                  offsetof(cog_ui_element, cursor) == 197, "cog_ui_element's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_box) == 32 && offsetof(cog_ui_box, content) == 16, "cog_ui_box's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_state) == 4 && sizeof(cog_ui_look) == 16 && offsetof(cog_ui_look, sprite) == 8 &&
                  sizeof(cog_ui_looks) == 64, "cog_ui_state's and cog_ui_looks' layout");
COG_STATIC_ASSERT(sizeof(cog_ui_interaction) == 36 && offsetof(cog_ui_interaction, kind) == 8 &&
                  offsetof(cog_ui_interaction, button) == 9 && offsetof(cog_ui_interaction, position) == 12 &&
                  offsetof(cog_ui_interaction, moved) == 20 && offsetof(cog_ui_interaction, over) == 28,
                  "cog_ui_interaction's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_neighbours) == 32 && sizeof(cog_ui_binding) == 12 && sizeof(cog_ui_bindings) == 128 &&
                  offsetof(cog_ui_bindings, move_stick) == 120 && offsetof(cog_ui_bindings, gamepad) == 124,
                  "cog_ui_neighbours' and cog_ui_bindings' layout");
COG_STATIC_ASSERT(sizeof(cog_ui_scroll) == 16 && offsetof(cog_ui_scroll, range) == 8, "cog_ui_scroll's layout");
COG_STATIC_ASSERT(sizeof(cog_ui_settings) == 64 && offsetof(cog_ui_settings, always_show_focus) == 28 &&
                  offsetof(cog_ui_settings, scroll_step) == 32 && offsetof(cog_ui_settings, instant) == 40 &&
                  offsetof(cog_ui_settings, caret_blink_time) == 44 && offsetof(cog_ui_settings, steady_caret) == 48 &&
                  offsetof(cog_ui_settings, stick_scroll_speed) == 52 &&
                  offsetof(cog_ui_settings, scroll_coast) == 56 &&
                  offsetof(cog_ui_settings, text_drag_scroll_time) == 60,
                  "cog_ui_settings' layout");
COG_STATIC_ASSERT(offsetof(cog_ui_field, flags) == sizeof(char *) &&
                  offsetof(cog_ui_field, max_length) == sizeof(char *) + 4 &&
                  offsetof(cog_ui_field, kind) == sizeof(char *) + 8 && sizeof(cog_ui_selection) == 8,
                   "cog_ui_field's and cog_ui_selection's layout");
```

Sizing: an exact value counts towards the parent, or the content with `COG_UI_AUTO_*`, and a share is taken of the parent once it is sized and added to the exact value, so `.width_share = 1, .width = -40` counts 0 and ends as the parent less 40. Two opposite edges always give the size, within the limits; one edge places, with the pivot counted in from its side. A parent's `COG_UI_STRETCH` reaches only children `COG_UI_AUTO_*` along the axis it stretches, so across a vertical it widens a child with `COG_UI_AUTO_WIDTH` but not one with `COG_UI_AUTO_HEIGHT` alone. Mistakes stop nothing: a negative size counts as 0 once its share is added, a negative limit or padding as 0, and NaN or infinity as 0, the first a ui object meets logged at `COG_LOG_ERROR` with its entity. See architecture.md, UI, Layout.

Text: an element showing a `cog_gfx_text` is as large as it with `COG_UI_AUTO_*`. With `COG_UI_WRAP` ui wraps the text at the element's content box's width, writing its style's `max_width` through `gfx_api->text_update(text, NULL, &style)` only when it changes, so the game changes the string with a `NULL` style, and a whole style from it loses ui's width only until ui writes it again. One text wrapped by two elements at two widths is overwritten each update, logged once: two widths need two texts. Without the flag the text is only read, so a `max_width` the game set holds. With `COG_UI_WRAP` and `COG_UI_AUTO_WIDTH`, `aspect` wraps it at the narrowest width whose block is at least that ratio, searched again only when the text or the room changes. A text in a larger box sits by the element's `align_x` and `align_y`. A text whose font still loads measures 0. See architecture.md, UI, Text in layout.

Drawing: ui derives `cog_sprite` or `cog_text` from what an element shows, in its `color`, white for 0, times its `tint` and that of every element it is in, 0 counting as white. A sprite draws in the content box as `fit` says, a cover cut to that box by a `cog_clip`; a text draws where layout puts its block; either sets where ui puts the entity, at the point its pivot names. An element with a `color` and neither a sprite nor a text is a colour panel, a sprite of `cog:sprites/white` over its whole box, which gives it no size. With both a sprite and a text the sprite draws, and that is logged. Every element clips what is inside it: ui gives an element whose box sticks out of the boxes around it a `cog_clip` of their intersection, in its own space, an empty one where it lies wholly outside, so scene culls it, and takes the clip away once the element fits again; a `COG_UI_FLOATING` element escapes every clip around it, and what is inside it is cut to it again. An element changed to show nothing, or losing `cog_ui_element`, loses what ui derived; a sprite, text or mesh of the game's own on an element that never showed anything is left alone.

States and looks: an element is in the game's `states`, ui's `cog_ui_state` and its parent's, a `COG_UI_FLOATING` one in none of its anchor's. ui stamps `cog_ui_state` only where it changes, so a still screen stamps nothing. A `cog_ui_looks` beside the element gives the highest state it is in with an entry a sprite and a colour in place of its own, each 0 keeping its own; a look's sprite never changes a size, since layout reads the element's own. Materials: `material` gives the sprites and colour panels inside an element a `cog_material`, and `text_material` its texts, inherited down to the nearest element that sets its own: ui derives `cog_material` on each element inside that shows one, copies onto it the instance component the material's desc names from the element that set it, stamped only where it changed, so a value set there reaches the whole subtree, and takes both away once no material is set above it, leaving a game's own `cog_material` on an element under none. See architecture.md, UI, Drawing.

The pointer: `ui_api->input` takes the update's ordered events (see Input) against the last layout, following the mouse alone, which the first finger drives, and gives what happened to the targets, the elements with `COG_UI_TARGET`, through `ui_api->get_interactions`. The pointer hits the topmost element that shows something or is a target, by scene's order reversed, where it is not clipped away; its target is the nearest target at or around it, so a button's label gives its presses to the button, and one with `COG_UI_PASS_POINTER` reached first lets the pointer through to what lies beneath. A disabled target takes the pointer and reports nothing, and a press it held is cancelled. Each press and release is tested where it happened, so two clicks in one update are two; the pointer's arriving, leaving and dwelling, and a hold kept for the long-press time, are told where the pointer is once the update's events are taken. When a finger lifts the pointer leaves until the mouse moves again, so nothing stays hovered after a tap. `ui_api->update` gives `cog_ui_state` hovered for the target under the pointer in the layout it makes, and pressed for what holds a press. Times are `core_api->get_time()`'s, and the steps' under `cog_test_run`. Cameras drawing into the window are tried topmost down, by `order`, those whose viewport holds the pointer and whose layers show the root; a root under an orthographic camera through that camera, a free root through each that shows it, by `scene_api->camera_get_ray` against its plane, z = 0 of its transform, so a panel in the 3D world takes clicks where it is drawn, the nearer of two on top. A `COG_UI_DRAGGABLE` target, settled as it is pressed, drags once its hold passes the drag threshold: `COG_UI_DRAG_START`, its `position` where the pointer is once past the threshold, not where it was pressed, then `COG_UI_DRAG` as each update ends, though nothing moved, and at the release `COG_UI_DRAG_END` before `COG_UI_UP`, and no click; `moved` is since the last report, in the root's units, and `over` the target under the pointer, disabled or not, so an item dragged under the pointer lets it through with `COG_UI_PASS_POINTER`, or is over itself. The cursor: `ui_api->update` sets the shape of the first held target, else of the topmost element under the pointer, each its own `cursor` where it has `COG_UI_OWN_CURSOR`, a text field's the text shape without it, else its parent's, through `platform_api->set_cursor`, and gives the game's own back, read with `platform_api->get_cursor`, where none gives one, the pointer leaves, or the ui is destroyed. See architecture.md, UI, Pointer and touch.

Focus: an element with `COG_UI_FOCUSABLE` takes focus, and is a target. One element of an object has it, from `ui_api->focus` until the game clears it; a click by any button moves it onto the focusable target clicked, but only where something has it or the target is a text field. While something has focus, `ui_api->input` reads ui's bindings among the update's events: a direction moves focus to the nearest focusable element that way by the laid-out rectangles in window pixels, preferring those in line, with no wrapping, or to the element `cog_ui_neighbours` names; next and previous move it in tree order, wrapping, through the roots in the order they draw; press is a left press and release of the focused element at its centre, told as `COG_UI_DOWN`, `COG_UI_UP` and `COG_UI_CLICK`, clicking only where the element still has focus at the release, two soon after each other a `COG_UI_DOUBLE_CLICK`. Navigation moves onto no disabled element, and a disabled one is not pressed. Each move is told as `COG_UI_FOCUS_OUT` and `COG_UI_FOCUS_IN`, and brings the newly focused element into view with `ui_api->scroll_into_view`. The focused look, `COG_UI_FOCUSED`, shows only while the bindings were the last input used, hiding as the pointer moves or a button is pressed, unless `always_show_focus`; while it is hidden, the first direction, next, previous or press only shows it and brings the focused element into view, while dismissing and scrolling act at once. A focus keeper, an element with `COG_UI_KEEP_FOCUS_INSIDE`, appears in the first `ui_api->update` that lays it out in sight with its flag, taking focus to the first element inside that navigation can move onto, or the first of those with `COG_UI_FOCUS_FIRST`, and bringing it into view, unless the game focused an element inside it since the last `ui_api->update`, which keeps focus; it goes once it is destroyed, out of sight or without its flag, giving focus back to what had it, or to the nearest where that is gone. Keepers stack, the innermost the last to appear or one inside another; while one is up navigation and clicks move focus only inside it, and `ui_api->focus` of an element outside it, or of {0}, says what has focus once it goes. With nothing inside to focus, the keeper itself has focus. Cancel tells `COG_UI_DISMISS` to the innermost keeper, unless it is disabled, and with none is the game's, showing nothing; `ui_api->dismiss` does the same for a close request. While an element with `COG_UI_ADJUSTABLE_X` or `_ADJUSTABLE_Y` has focus and is not disabled, directions along that axis are told as `COG_UI_ADJUST`, `moved` -1 or 1 along it, before any neighbour named for them. The scroll stick moves the innermost area around what has focus, itself included, that is not disabled and has a range along each axis, at once, ending a glide or coast along that axis, by how far it is pushed past `stick_threshold`, at its end at `stick_scroll_speed`; page up and down glide that along Y, else along X, by its content box's length, as a notch does; and a focused area with nothing inside to focus is scrolled by the directions a `scroll_step` each, until its end. See architecture.md, UI, Focus.

Scroll areas: an element with `COG_UI_SCROLL_X` or `COG_UI_SCROLL_Y` shows its content moved by the `cog_ui_scroll` ui adds beside it, its `position` from the content's start in its root's units and its `range`, how far it can go, which ui writes. Along a scrolled axis its parent sees its content's size and its minimum is 0, and its content is never shrunk. The game writes `position` to jump, ending any glide or coast along that axis; ui holds it within the range, a position past the end meaning the end, so a log follows its end by writing `FLT_MAX` as it adds a row. The wheel, in the update's ordered events, moves the innermost area from the topmost element under the pointer up that can still go that way and is not disabled, each axis on its own, a notch along Y going sideways where nothing there scrolls along Y, and Shift turning it sideways: a notch glides a `scroll_step` from where a glide is headed for `scroll_glide`, slowing by the square of the time left, and a precise turn applies at once. `ui_api->scroll_into_view` brings an element into view at the next `ui_api->update`, gliding every area around it from the innermost outwards just far enough; `instant` has nothing glide or coast. Glides and coasts step by the time passed between `ui_api->input`s. With `COG_UI_DRAG_SCROLL` the left button drags an area's content: pressed on it, or on anything in it, once the pointer is past the drag threshold the innermost such area around the press that is not disabled and can still move that way takes the drag, along both axes it scrolls, and what holds the button gets `COG_UI_CANCEL`, but a `COG_UI_DRAGGABLE` target or a text field, which keeps its hold; released, the content coasts on at the pointer's speed for `scroll_coast`, slowing evenly and stopping at an end, and a press by any button on the area or in it stops the coast and tells of nothing. Scrollbars are the game's own elements: a child of an area with `COG_UI_TRACK_X` or `COG_UI_TRACK_Y` is its track along that axis, lying over the area's bottom or right edge, as long as the area less the other bar where both show and as thick as its own width or height says, and a child of the track with `COG_UI_THUMB` its thumb, filling the track's content box across, as much of its length as shows of the content and no shorter than its own minimum or else the track's thickness, as far along as the area has scrolled. Both are targets, out of the area's layout and unmoved by its scroll, hidden with all inside them while there is nothing to scroll along their axis, and a track takes its area's states but hovered and pressed. The left button held on the thumb drags it, from the press, with no threshold; pressed on the track, it brings the thumb's middle there and drags it. An element wholly out of sight keeps its transform, so a scroll uploads only the rows in sight and at the area's edges. See architecture.md, UI, Scroll areas.

Text fields: a text field is an element that also carries the game's `cog_ui_field`, focusable as though it had `COG_UI_FOCUSABLE`. Its string is `cog_ui_field.string`, the entity's own: `ui_api->input` applies each edit of the update's ordered key and text events to it in their order and tells `COG_UI_EDIT`, so typing costs the game no calls; the game reads the string when it cares, usually on `COG_UI_EDIT` or `COG_UI_SUBMIT`, and may set it at any time by `ecs_api->string_set`, the caret's place kept until the text reaches it. The element's text gives the font and the style alone, so any number of fields may share one, and ui makes each the text it draws, which it destroys as the field goes: its changes, the shared text's font or style's or the string's, are followed at the next `ui_api->update`, and the field edited's at the next `ui_api->input` too. Typing, Backspace and Delete go by gfx's characters, a code point with the combining marks after it, over the selection, `cog_ui_selection` in bytes, which ui adds as editing starts, writes as it edits and keeps once editing ends, and the game writes to set it. Control characters and line and paragraph separators are never typed; `allow`, where set, is asked of each code point typed, and `max_length` takes the whole characters that fit once the selection is gone, where none fit changing nothing and keeping the selection, so a text the game set longer takes nothing new. Editing is apart from focus, one field at a time: a left press on a field starts it, `COG_UI_EDIT_START`, placing the caret at the nearest place, and the press action on a focused field at its release, the caret at the end; a click on a field moves focus onto it though nothing has it, and that focus goes back to what had it as editing ends. Enter, or the press action on the field edited, submits and ends it, `COG_UI_SUBMIT` then `COG_UI_EDIT_END`, a repeat never submitting, but in a field with `COG_UI_FIELD_MULTILINE`, where Enter breaks the line, held or not, and the press action ends editing unsubmitted, unless it has `COG_UI_FIELD_SUBMIT_ON_ENTER`, where Shift+Enter breaks it; dismiss, a press anywhere else, focus moving, and the field disabled, gone or out of sight end it without submitting. While a field is edited its keys are its own, so they move no focus, but for next and previous, which end editing and move focus, and a key held as editing starts types nothing until it is released; `ui_api->is_navigation_taken` is true. ui turns text input on, through `text_input_api->set_text_input`, as editing starts, of the field's `kind`, a masked text's a password's where it is `COG_TEXT_INPUT_OFF`, and off as it ends, and gives the field edited `COG_UI_EDITING`. `ui_api->start_editing` and `ui_api->stop_editing` move no focus, and what they do is told at the next `ui_api->input`. A child of a field with `COG_UI_CARET` stands at the caret, from gfx's caret calls on the layout the text draws, as high as its line and as wide as the game set it, cut to the field's box, while the field is edited, blinking each `caret_blink_time` and solid while typing unless `steady_caret`; otherwise ui hides it with an empty `cog_clip`. While a field is edited its keys follow the system's habits, Go's table, picked by `platform_api->get_platform_info()` as the ui object is created, and on the web by the browser's OS: macOS's on macOS and iOS, Windows' on Windows and Linux's elsewhere. The arrows move the caret by characters, and Up and Down by lines, keeping the column the first of several started from, Home and End to the line's ends; Ctrl on Windows and Linux, or Option and Cmd on macOS, moves by words and to the text's ends, deletes by words, and with A, by its key's place, selects all; Shift selects from where the caret was. Up from the first line and down from the last go nowhere, but to the text's ends on macOS, a word forward ends where the next one starts on Windows and where it ends elsewhere, and words split at spaces and punctuation, each ideograph one of its own. Nothing typed with Ctrl or Cmd held types, but with Ctrl and Alt, as AltGr; there is no clipboard, so copy, cut and paste change nothing. The left button places the caret at the nearest place on the line under it, a drag selects at once, by words after two clicks and by lines after three, two clicks select all of a masked field, Shift and a press on the field edited extend the selection, and a drag past the content box's side selects on by itself, as far in `text_drag_scroll_time` as the pointer is past it; a key that moves the caret or edits, or the game's `cog_ui_selection`, ends the drag. Children of a field with `COG_UI_SELECTION` cover its selection while it is edited, used in order, at most three: the rest of its first line, the block of whole lines between, as wide as the text's block, and the start of its last; ui hides the rest, and all of them for a bare caret. They draw over the text, as the tree draws a child after its parent, so the game gives them a translucent colour: an opaque one hides the text it selects. The text never sets the field's width, but sets its height, and is cut to the field's box where it sticks out. A single line sits in the middle of the content box and, while it is edited, slides across on whole pixels just far enough to keep the caret in view, with room for the caret behind its end. A multi-line field wraps, as `COG_UI_WRAP` has it, its text at the top, and is a scroll area along Y, as `COG_UI_SCROLL_Y` has it, growing up to its maximum height and then scrolling through `cog_ui_scroll`; typing, moving the caret, the game's selection and a press bring the caret into view at once, moving no area around the field, while the wheel and scrollbars move it freely until the caret moves. Page Up and Page Down move its caret by as many lines as show whole, at least one, no further than its first line or its last, and do nothing in a field of one line; a line break counts as a character and is put to `allow`; a drag past its top or bottom selects on by itself, scrolling it, and past a side stays on its line. A masked field, its text's style's `mask` set, shows a mask glyph for each character, which gfx alone lays out, so no password reaches the log. `ui_api->insert_text` and `ui_api->delete_backward` act as typing and Backspace do, limits included, at the next `ui_api->input` before the player's input, in the order called, telling `COG_UI_EDIT` in its interactions: at the caret of the field edited, at the selection a field edited before kept, which they then write, or at the end of a field with no `cog_ui_selection`, which they leave without one; a disabled field takes none. An IME's composition is set on the text of the field edited, at its caret, with `gfx_api->text_set_composition`, so the string never holds it and no `COG_UI_EDIT` is told for it; children with `COG_UI_COMPOSITION` underline it, in order, at most three as the selection's are, and the caret child stands at the composition's caret, at the end of its range. A caret, selection or composition child's own children are laid out within the box ui gives it and hidden with it, so a game draws an underline as a thin child, as wide as its composition child and at its bottom. A composition starting over a selection deletes the selection first, told as `COG_UI_EDIT`. Leaving a field mid-composition turns text input off, which commits the composition, and the committed text, coming while no field is edited, goes to the field left, at the selection it kept, told as `COG_UI_EDIT`, until another field starts editing or the composition changes again; other text typed while no field is edited goes nowhere. Each update ui gives text input the line of the field edited, across its content box, and its caret within it, in window pixels, through `text_input_api->set_text_input_area`. While a field is edited and `text_input_api->get_keyboard_area` covers part of it across, the scroll areas around it scroll it above the keyboard's top as `ui_api->scroll_into_view` would, and what still reaches below that top moves its root up by the rest, on whole pixels, until editing ends or the keyboard goes; a `COG_UI_COVER_SCREEN` root and a free root never move. See architecture.md, UI, Text fields.

### Its struct

ui's calls, by area.

```c
typedef struct cog_ui_api {
    // Objects and updates.
    // One ui object over a scene, one per scene; {0} for a scene that cannot be used or has one already. The scene
    // knows nothing of it: whoever creates it destroys it, before its scene. Destroying it leaves the entities as they
    // are, but takes off each text field the text ui made it.
    cog_ui (*create)(cog_scene scene);
    void (*destroy)(cog_ui ui);
    // An update with UI: ui_api->input, which takes the update's input against the last layout; the game, which reacts,
    // writes its elements and drains its buffers; ui_api->update, which lays the tree out and derives;
    // scene_api->update. Neither drains the game's buffers. ui_api->update may run twice in an update.
    void (*input)(cog_ui ui);
    void (*update)(cog_ui ui);

    // ui's components' ids, there from cog_ui_builtin_register on, before any world, which registers and describes them.
    // A game registers its own after:
    cog_component (*element_component)(void);   // holds a cog_ui_element
    cog_component (*box_component)(void);       // holds a cog_ui_box
    cog_component (*state_component)(void);     // holds a cog_ui_state
    cog_component (*looks_component)(void);     // holds a cog_ui_looks
    cog_component (*neighbours_component)(void); // holds a cog_ui_neighbours
    cog_component (*scroll_component)(void);    // holds a cog_ui_scroll
    cog_component (*field_component)(void);      // holds a cog_ui_field
    cog_component (*selection_component)(void);  // holds a cog_ui_selection

    // Interactions, the pointer and focus.
    // This update's interactions, as ui_api->input found them, in the order they happened; valid until the next
    // ui_api->input. Each press and release is tested where it happened against the last layout, and the pointer's
    // arriving and leaving where it is once the update's input is taken.
    const cog_ui_interaction *(*get_interactions)(cog_ui ui, uint32_t *count);
    // Whether the pointer is over something that blocks it, as the last ui_api->input left it, or a press is held on a
    // target: the game then keeps the click and the wheel from its world.
    bool (*is_pointer_taken)(cog_ui ui);
    // entity's visible box in window pixels, as the last ui_api->update laid it out: its box cut by its clip and its
    // camera's viewport; {0} where it is out of sight, wholly clipped away, drawn into a texture, or no element laid
    // out.
    cog_rect (*get_window_rect)(cog_ui ui, cog_entity entity);
    // The target the pointer would hit at window_point, as the last ui_api->update laid it out, disabled or not; {0}
    // where nothing takes the pointer there, or what does is in no target.
    cog_entity (*get_target_at)(cog_ui ui, cog_vec2 window_point);
    // Glides every scroll area around entity, from the innermost outwards, just far enough for it to show, at the next
    // ui_api->update, by where that update places it; at once with instant. Nothing for one not laid out.
    void (*scroll_into_view)(cog_ui ui, cog_entity entity);

    // Moves focus to entity, an element with COG_UI_FOCUSABLE, or a text field, as the world holds it now, disabled or
    // not, or clears it for {0}: fails for any other, changing nothing. Its COG_UI_FOCUS_OUT and COG_UI_FOCUS_IN are
    // told first at the next ui_api->input, as are those of focus passed on by a layout.
    void (*focus)(cog_ui ui, cog_entity entity);
    // What has focus, {0} for nothing. Each ui_api->update passes focus on an element destroyed, without its flag, or
    // out of sight to the nearest that navigation can move onto, by the straight distance between their rectangles.
    cog_entity (*get_focus)(cog_ui ui);
    // Whether something had focus during this update's ui_api->input, so ui read its bindings: true for the rest of the
    // update though the game clears focus. While it is true the game reads none of its own buttons, keys and
    // sticks.
    bool (*is_navigation_taken)(cog_ui ui);
    // Whether the focused look shows, cog_ui_state's COG_UI_FOCUSED on what has focus: while something has focus and
    // ui's bindings were the last input used, or always with always_show_focus.
    bool (*is_focus_shown)(cog_ui ui);
    // Sends COG_UI_DISMISS to the innermost focus keeper, told at the next ui_api->input, which a
    // platform_api->on_window_close callback, as Android's Back calls, comes before: whether there is one, so the
    // callback quits where there is none. A disabled keeper counts, and is told nothing.
    bool (*dismiss)(cog_ui ui);

    // Bindings.
    cog_ui_bindings (*get_bindings)(cog_ui ui);
    // A key past cog_key's, a button past cog_gamepad_button's, an unknown stick or a slot past the last fails the
    // call, which then changes nothing.
    void (*set_bindings)(cog_ui ui, const cog_ui_bindings *bindings);

    // Settings.
    cog_ui_settings (*get_settings)(cog_ui ui);
    // A setting below 0 or not finite fails the call, which then changes nothing.
    void (*set_settings)(cog_ui ui, const cog_ui_settings *settings);

    // Text fields.
    // Editing is apart from focus, one field at a time. A left press on a field starts it, placing the caret, and the
    // press action on a focused one at its release, the caret at the end. A press anywhere else, focus moving, dismiss,
    // and the field disabled, gone or out of sight end it; Enter, or the press action on the field edited, submits and
    // ends it, but in a multi-line field, where Enter breaks the line and the press action ends it unsubmitted, unless
    // it has COG_UI_FIELD_SUBMIT_ON_ENTER; a repeat never submits. A key held as it starts types nothing until it is
    // released. Focus a click gave the field goes back as editing ends. ui turns text input on, of the
    // field's kind, as editing starts, and off as it ends. ui_api->start_editing and ui_api->stop_editing move no
    // focus, and what they do is told at the next ui_api->input.
    void (*start_editing)(cog_ui ui, cog_entity entity);   // a field the last ui_api->update laid out in sight; nothing for a disabled one; fails for what is no field
    void (*stop_editing)(cog_ui ui);
    cog_entity (*get_editing)(cog_ui ui);   // the field edited, {0} for none

    // The game driving a field, as an on-screen keyboard of its own does: what typing and Backspace do, limits
    // included, at the caret of the field edited, the selection a field kept, or the end of one never edited, in the
    // order called, at the next ui_api->input, before the player's input, which tells each COG_UI_EDIT. A disabled
    // field takes none. Each fails for what is no field.
    void (*insert_text)(cog_ui ui, cog_entity entity, const char *utf8);
    void (*delete_backward)(cog_ui ui, cog_entity entity);
```

### Tests

An element clicked from a test's body (see Tests, at the end, and Testing in architecture.md), failing where something covers it.

```c
    // Tests: clicks entity's centre with the left button, as ui_api->get_window_rect gives it from the last layout:
    // injects a mouse move there, a press and a release, through platform_api's test_mouse_move,
    // test_mouse_button_down and test_mouse_button_up, which the next step's ui_api->input takes as a click in one
    // update. False, failing, injecting nothing, where entity is out of sight, or the pointer would hit another target
    // or none there.
    bool (*test_click)(cog_ui ui, cog_entity entity);
```

### The uis there are

Each ui and its scene, and the component that names an element for an agent (see ui_elements, below), appended at the struct's end in 1.1.0. 2.0.0 gave `cog_ui_field` its `string`.

```c
    // Every ui there is, in the order made; valid until the next ui_api->create or ui_api->destroy.
    const cog_ui *(*get_uis)(uint32_t *count);
    cog_scene (*get_scene)(cog_ui ui);   // the scene it was made over
    cog_component (*name_component)(void);   // holds a cog_ui_name; its id, as ui's other components'
} cog_ui_api;
```

### Its name, version and getter

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls after scene's. ui registers no loader. `cog_ui_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_UI_API         "cog.ui"
#define COG_UI_API_VERSION COG_VERSION_NUM(2, 0, 0)

const cog_ui_api *cog_ui_api_get(void);   // the registered ui at this header's version, or NULL

// Registers ui's plugin, which cog_plugin_register_builtins does after scene's: cog's ui, under COG_UI_API, in the
// place of whatever is there. Requires core, ecs, scene, gfx, platform and text_input. It registers ui's components with
// ecs, so ecs's and scene's plugins come before it, and a game's own components after: without either, or with a
// component of one of their names, it ends the process with a fatal log.
void cog_ui_builtin_register(void);

// Registers ui's tool for agents, ui_elements, with MCP: called after MCP's plugin is registered and before cog_run;
// without MCP registered it ends the game with a fatal log. A game that does not call it links none of it. Requires
// ui and mcp.
void cog_ui_mcp_register(void);
```

`ui_elements`, the tool, tells an agent of the elements that are visible and have a name, a `cog_ui_name`, or a text, or are targets, each with where to click it. It reads names and texts as the last `ui_api->update` left the tree, a text field's being what is typed in it, and gives no text whose style has a `mask`. A name is read where the game keeps it, so it stays valid as long as its element has the component. See architecture.md, MCP, cog's tools.

**Requires:** core, ecs, scene, gfx, platform, text_input, and for its tool mcp. **Uses if present:** none.

## tween

The api's header, in `cog/plugins/tween.h`, which includes `cog/core.h` and `cog/math.h`.

Timed overrides on the game's own model: tweens and holds of its values, sequences placing them, and markers coming due, on timelines the game steps, named by string paths cog only hashes. cog never sees the model: a view hands each value in and gets the shown one back. tween is an api, `cog_tween_api`, got as `tween_api` from the registry by `cog_tween_api_get()`, its fields named in this section by that pointer, `tween_api->timeline_step`. Every call given a stale timeline does nothing and logs, answering its zero value, or a read its model value. A call's log lines name it by its field, as `tween_api->timeline_step: ...`. Nothing on a frame's path, a step, its reads and draining markers, allocates once a timeline's stores have grown. See architecture.md, Tween.

Its types and constants, outside the struct:

```c
typedef struct cog_timeline { uint64_t id; } cog_timeline;

// Easings: a number naming a curve from t in 0..1 to its eased value. 0 to 255 are cog's: Penner's curves.
enum {
    COG_EASE_LINEAR,
    COG_EASE_QUAD_IN, COG_EASE_QUAD_OUT, COG_EASE_QUAD_IN_OUT,
    COG_EASE_CUBIC_IN, COG_EASE_CUBIC_OUT, COG_EASE_CUBIC_IN_OUT,
    COG_EASE_QUART_IN, COG_EASE_QUART_OUT, COG_EASE_QUART_IN_OUT,
    COG_EASE_QUINT_IN, COG_EASE_QUINT_OUT, COG_EASE_QUINT_IN_OUT,
    COG_EASE_SINE_IN, COG_EASE_SINE_OUT, COG_EASE_SINE_IN_OUT,
    COG_EASE_EXPO_IN, COG_EASE_EXPO_OUT, COG_EASE_EXPO_IN_OUT,
    COG_EASE_CIRC_IN, COG_EASE_CIRC_OUT, COG_EASE_CIRC_IN_OUT,
    COG_EASE_BACK_IN, COG_EASE_BACK_OUT, COG_EASE_BACK_IN_OUT,
    COG_EASE_ELASTIC_IN, COG_EASE_ELASTIC_OUT, COG_EASE_ELASTIC_IN_OUT,
    COG_EASE_BOUNCE_IN, COG_EASE_BOUNCE_OUT, COG_EASE_BOUNCE_IN_OUT,   // 30
};

typedef COG_THREADSAFE float (*cog_easing_fn)(float t);   // called from whatever thread reads or steps

// An address's state, as get_state answers it.
typedef enum cog_tween_state { COG_TWEEN_NONE, COG_TWEEN_PENDING, COG_TWEEN_ACTIVE } cog_tween_state;

// Sequences: a plain struct the game holds, storing nothing in cog; what it places are ordinary overrides and markers,
// scheduled as it places them.
typedef struct cog_tween_sequence {
    cog_timeline timeline;
    double       previous_start;   // the start of what was placed last, or the sequence's start before anything is
    double       end;              // when everything placed so far has ended, the waits after it included
} cog_tween_sequence;
```

Its struct, by area:

Timelines: each keeps its own time, moved only by the game's steps. A timeline is not thread-safe: its reads, `get_*`, `get_state`, `get_end`, `timeline_get_now`, `timeline_get_last_end` and `timeline_is_idle`, may run on several threads at once while nothing writes it, and every other call on it runs on one thread at a time, ordered by the game.

```c
typedef struct cog_tween_api {
    // Timelines: whoever creates one destroys it. Each keeps its own time in seconds, from 0 when made, moved only by
    // its steps: it reads no clock.
    cog_timeline (*timeline_create)(void);
    void (*timeline_destroy)(cog_timeline timeline);   // and everything scheduled on it; its handle goes stale
    void (*timeline_step)(cog_timeline timeline, double seconds);   // advances now by seconds times its speed; nothing while paused
    void (*timeline_pause)(cog_timeline timeline);    // its steps advance nothing and bring no marker due
    void (*timeline_resume)(cog_timeline timeline);   // from where it was
    void (*timeline_set_speed)(cog_timeline timeline, double speed);   // 1 by default; 0 holds time; a negative speed does nothing and logs
    void (*timeline_skip)(cog_timeline timeline);   // now moves to its last end: every override ends and every marker comes due
    double (*timeline_get_now)(cog_timeline timeline);   // the moment every read evaluates at, and an update schedules from
    double (*timeline_get_last_end)(cog_timeline timeline);   // the latest end of an override or due time of a marker not drained, or now when that is earlier
    bool (*timeline_is_idle)(cog_timeline timeline);   // no override active or yet to start, and no marker waiting to come due or to be drained
    // The markers come due, one per call, false when none is left: in time order, those due together in the order
    // scheduled, each once, those a skip passed included. value and due, when not NULL, get its value and when it was due.
    bool (*timeline_next_marker)(cog_timeline timeline, uint64_t *value, double *due);
```

Paths: a value of the model is named by a path's string and the holes filling it, hashed once by `path`.

```c
    // Paths: a path's string names one value of the model, with a hole, "[]", for each index or key on the way, such as
    // "units[].position". cog only hashes it: the same string gives the same number in every run, on every platform.
    // Every call naming an address takes the path's number and its holes, which fill the path's holes in order: an index,
    // an entity, an id of the game's. Nothing checks their count against the string.
    COG_THREADSAFE uint64_t (*path)(const char *path);   // 0 for NULL, logged
```

Easings: cog's are Penner's curves, 0 to 255; a game registers its own from 256.

```c
    // Easings: a game's curve at a number from 256, for every timeline, before any tween uses it, and not while
    // another thread reads or steps. A number below 256, one registered already, or a NULL curve does nothing and logs.
    void (*register_easing)(uint16_t number, cog_easing_fn easing);
```

Overrides: tweens and holds on an address, which blend where they overlap. The float setter is `f32`, since a field cannot be named `float` (architecture.md, Plugins).

```c
    // Overrides: a tween from one value to another over a span starting at start, absolute on the timeline's time, in
    // the past or the future, with an easing; a hold is one whose two ends are alike, exact under any easing. A length of
    // zero or less, an easing with no curve, or a value type other than the one the address's overrides have does nothing
    // and logs. A colour lerps in linear space, a quaternion slerps the shorter way round. Overrides on one address that
    // overlap blend; each leaves at the first step taken at or past its end, a read until then showing its end.
    void (*f32)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double start, double length, uint16_t easing);
    void (*vec2)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double start, double length, uint16_t easing);
    void (*vec3)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double start, double length, uint16_t easing);
    void (*vec4)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double start, double length, uint16_t easing);
    void (*color)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double start, double length, uint16_t easing);
    void (*quat)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double start, double length, uint16_t easing);
    void (*cancel)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // every override on the address, at once: the next read answers the model's value
    double (*get_end)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // when the address is next free: its last override's end, or now
    cog_tween_state (*get_state)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // ACTIVE while an override plays at now, or is past its end and not yet left, else PENDING while one is yet to start
```

Reads: a view hands each value of the model in and gets the shown one back.

```c
    // Reads: the address's shown value at the timeline's now, its active overrides blended, or model_value, the model's
    // value handed in, when none is. A read of another type than the address's overrides answers model_value and logs.
    float (*get_float)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float model_value);
    cog_vec2 (*get_vec2)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 model_value);
    cog_vec3 (*get_vec3)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 model_value);
    cog_vec4 (*get_vec4)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 model_value);
    cog_color (*get_color)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color model_value);
    cog_quat (*get_quat)(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat model_value);
```

Markers: numbers of the game's coming due on a timeline, drained once each.

```c
    // Markers: a number of the game's coming due at the first step reaching at, or at the next step for one at or before
    // now, drained by timeline_next_marker. It keeps its timeline from idle, and counts toward its last end, until
    // drained.
    uint64_t (*mark)(cog_timeline timeline, double at, uint64_t value);   // its id, unique on its timeline; 0 when refused
    void (*unmark)(cog_timeline timeline, uint64_t id);   // one not yet due; an id drained, cancelled or unknown does nothing
```

Sequences: a `cog_tween_sequence` placing overrides and markers one after another, its waits between them.

```c
    // Sequences: a tween or a marker is placed after everything placed so far, the waits after it included; a with is
    // placed alongside what was placed last, or at the sequence's start when nothing was. One refused, as its call on the
    // timeline would refuse it, places nothing and leaves the sequence as it was.
    cog_tween_sequence (*sequence_make)(cog_timeline timeline, double start);
    void (*sequence_float)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
    void (*sequence_vec2)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
    void (*sequence_vec3)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
    void (*sequence_vec4)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
    void (*sequence_color)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
    void (*sequence_quat)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
    void (*sequence_with_float)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
    void (*sequence_with_vec2)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
    void (*sequence_with_vec3)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
    void (*sequence_with_vec4)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
    void (*sequence_with_color)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
    void (*sequence_with_quat)(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
    void (*sequence_wait)(cog_tween_sequence *sequence, double seconds);   // a gap before what is placed next; a negative one does nothing and logs
    uint64_t (*sequence_mark)(cog_tween_sequence *sequence, uint64_t value);   // the marker's id; it has no length, so a with after it starts with it
} cog_tween_api;
```

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls. `cog_tween_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_TWEEN_API         "cog.tween"
#define COG_TWEEN_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_tween_api *cog_tween_api_get(void);   // the registered tween at this header's version, or NULL

// Registers tween's plugin, which cog_plugin_register_builtins does after ui's: cog's tween, under COG_TWEEN_API, in
// the place of whatever is there. Requires core.
void cog_tween_builtin_register(void);
```

**Requires:** core. **Uses if present:** none. tween names no other module.

## storefront

The api's header, in `cog/plugins/storefront.h`, which includes `cog/core.h`.

What a game tells the store it is sold on and asks of it: achievements, stats, the player's name and the store page. A game calls the same functions on every store and on none. storefront is an api, `cog_storefront_api`, got as `storefront_api` from the registry by `cog_storefront_api_get()`, its fields named in this section by that pointer, `storefront_api->set_stat`. Every call works from any thread, and in `main()` after the composition, before `cog_run`. A call's log lines name it by its field, as `storefront_api->set_stat: ...`. See architecture.md, Storefront.

The names of achievements and stats are the store's own configuration's. The game's own records are the truth: nothing is read back from the store, and sending again what it has does no harm. Nothing is scheduled by the game: the store's plugin sends what it is told in its own time, and what is left as it shuts down. A failure is not returned: a name the store refuses is logged as an error naming it, and a failed upload as a warning.

```c
typedef struct cog_storefront_api {
    // A NULL or empty name does nothing and sets the last error, in every implementation.
    COG_THREADSAFE void (*unlock_achievement)(const char *name);   // one already unlocked changes nothing
    COG_THREADSAFE void (*set_stat)(const char *name, int32_t value);   // absolute, never added to
    COG_THREADSAFE const char *(*get_player_name)(void);   // "" for none; valid and unchanged until the process ends
    COG_THREADSAFE bool (*has_store_page)(void);   // false on no store: a game hides its button
    COG_THREADSAFE void (*open_store_page)(const char *id);   // the store's id of a game; NULL: this game's own page
} cog_storefront_api;
```

Its name, version and getter, and the register functions of `standalone`, its builtin, which `cog_plugin_register_builtins` calls, and of Steam's plugin. `cog_storefront_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_STOREFRONT_API         "cog.storefront"
#define COG_STOREFRONT_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_storefront_api *cog_storefront_api_get(void);   // the registered storefront at this header's version, or NULL

// Registers standalone, storefront's builtin, which cog_plugin_register_builtins does after tween's: a game on no store,
// under COG_STOREFRONT_API, in the place of whatever is there. Requires core.
void cog_storefront_standalone_register(void);

// Puts the game on Steam, as the Steam app app_id: Steam opens inside the call, before any window. Called after the
// builtins, whose core and platform it calls, and after cog_plugin_register_files for the folder that holds Steam's
// library. Steam's storefront takes the place of whatever is there under COG_STOREFRONT_API, the language picked in
// Steam under COG_LOCALE_API, and Steam's overlay, for web links while it is on, under COG_BROWSER_API; the text input
// under COG_TEXT_INPUT_API is wrapped, so that Steam's keyboard comes beside a text field. Where Steam starts the game
// again through itself, logs so and calls exit(0). Without Steam it logs one warning why, and the game runs on. An
// app_id of 0 registers nothing and sets the last error. On the web, iOS and Android it does nothing, so standalone
// stays. Requires core and platform.
void cog_storefront_steam_register(uint32_t app_id);
```

Standalone is a game on no store: it accepts every unlock and stat and sends them nowhere, gives `""` for the player's name and false for the store page, and opens nothing.

Steam's plugin asks Steam to start a game that was started outside it again, only while Steam runs, and a `steam_appid.txt` holding the app id, in the current folder, turns that off while developing; it is never shipped. Its library is SDK 1.65's, loaded at run time; without it, without a function the plugin needs, with Steam closed or refusing, the language, links and text input stay platform's, unlocks and stats go nowhere, and the player's name is `""`, with no retry in the run. So it is on Windows arm64, for which Valve has no library. A Steam language cog has no tag for gives the system's language. A web link opens in Steam's overlay while it is on, which it is not for the first seconds of a run, and in the system's browser otherwise; the store page opens in the overlay, else in the Steam client, and with Steam missing on the store's site in the browser. A store page's id is Steam's number for the game, as text, `"480"`: any other text opens nothing and sets the last error. See Steam in architecture.md.

### Adding Steam's library

cog cannot carry Steam's library, since Valve's licence keeps it out of a public repository, so each game adds it. The steps put it in the folder `files/` at the game's project's root; any other name works too. `examples/storefront/`, which runs on Valve's test app, 480, takes the same steps in its README.

1. Sign in to [Valve's partner site](https://partner.steamgames.com/downloads/list) with a Steamworks account, and download the **Steamworks SDK 1.65**, no other version, which accepts Valve's licence.
2. Unpack it, and copy the library of each system the game ships for from `sdk/redistributable_bin/`:

   | The game's target | Copy, from `redistributable_bin/` | Into the game's |
   |---|---|---|
   | Windows x86_64 | `win64/steam_api64.dll` | `files/windows-x86_64/lib/` |
   | Linux x86_64, the Steam Deck too | `linux64/libsteam_api.so` | `files/linux-x86_64/lib/` |
   | Linux arm64 | `linuxarm64/libsteam_api.so` | `files/linux-aarch64/lib/` |
   | macOS | `osx/libsteam_api.dylib` | `files/macos-aarch64/lib/` |

   Windows arm64 has none, and the web, iOS and Android need none.
3. Add those `lib/` folders to the project's `.gitignore`. The licence lets a game ship the library, not publish it in a repository, so each developer copies it.
4. In `main()`, after the builtins, register the folder, `cog_plugin_register_files("files")`, and only then the plugin, `cog_storefront_steam_register(<app id>)`, which loads the library inside its call.
5. Write the app id, alone, into `steam_appid.txt` at the project's root, so that Steam does not start its own copy of the game in its place. Never ship that file.
6. Start Steam, sign in, and start the game from the project's root.
7. See that it worked: the log has no `the game runs without Steam`, a warning that says why, and `storefront_api->get_player_name` gives the player's name in Steam. Steam's overlay shows its notice as the game starts; on Linux and macOS it may do so only in a game Steam started itself.
8. When bundling, give `cogtool` the same path, `cogtool bundle <platform> --plugin-files files ...`, run from the project's root. It puts the library where the game finds it, and stops where the library is missing, naming the file and its folder.

**Requires:** core, and for Steam's plugin platform. **Uses if present:** none. No builtin calls storefront.

## network

The api's header, in `cog/plugins/network.h`, which includes `cog/core.h`.

What a game says to servers: HTTPS requests, and WebSockets held open, through each system's own client, with its certificates. network is an api, `cog_network_api`, got as `network_api` from the registry by `cog_network_api_get()`, its fields named in this section by that pointer, `network_api->request_send`. Every call works from any thread, and in `main()` after the composition, before `cog_run`. A call's log lines name it by its field, as `network_api->request_send: ...`. A game that uses neither pays nothing for it at run time. See architecture.md, Network.

A request works as a file read does: sent, polled by its handle, read, closed. There is no event and no callback, and a background job's item waits on one by returning false. Any answer is READY, a 404 or a 500 too, whole and unpacked; FAILED means none came, or not a whole one, or one past `max_answer`, and the reason is logged at `COG_LOG_WARN`, with the url but its query. Redirects are followed, and no cookies and no cache are kept. An answer's headers are not readable. A stale handle reads FAILED, status 0 and no body, and sets the last error; request 0 reads the same in silence.

A WebSocket is a handle too, polled and read from any thread. Its messages wait in a queue until the game takes them, each whole, and what came before a close is still read after it: a game that reads the state first, then every message, and only then acts on a CLOSED, misses none. A closed WebSocket stays closed, and dialling again is opening another (architecture.md, WebSockets, has the pattern). A stale handle reads CLOSED, with the code 1006, nothing unsent, and false to a receive and a send, and sets the last error; WebSocket 0 reads the same in silence.

```c
typedef struct cog_request { uint64_t id; } cog_request;

typedef enum cog_request_state { COG_REQUEST_PENDING, COG_REQUEST_READY, COG_REQUEST_FAILED } cog_request_state;

typedef struct cog_request_header { const char *name, *value; } cog_request_header;

typedef struct cog_request_desc {   // strings and bytes are copied at the call
    const char               *url;            // https://, or http:// where the system allows it
    const char               *method;         // NULL = "GET"
    const cog_request_header *headers;
    uint32_t                  header_count;
    cog_bytes                 body;           // none with a GET or a HEAD
    float                     timeout;        // seconds for the whole request, from the call; 0 = 30
    size_t                    max_answer;     // bytes of the answer's body; 0 = 16 MB
    float                     linger;         // seconds quitting and suspending wait for it; 0 = none
} cog_request_desc;

typedef struct cog_websocket { uint64_t id; } cog_websocket;

typedef enum cog_websocket_state { COG_WEBSOCKET_CONNECTING, COG_WEBSOCKET_OPEN, COG_WEBSOCKET_CLOSED } cog_websocket_state;

typedef struct cog_websocket_desc {   // the url is copied at the call
    const char *url;          // wss://, or ws:// where the system allows it
    float       timeout;      // seconds to connect in, from the call; 0 = 30
    size_t      max_unread;   // bytes of messages waiting for the game, so the largest one too; 0 = 16 MB
} cog_websocket_desc;

typedef struct cog_websocket_message {
    cog_bytes data;           // valid until the next receive on the WebSocket, or its close
    bool      is_text;        // UTF-8 text, not terminated; else binary
} cog_websocket_message;

typedef struct cog_network_api {
    // Sent off the calling thread, the desc copied. 0, with the last error set, for one refused, on every system alike:
    // a url that is none or holds a user's name; a body with a GET or a HEAD; a method but those, POST, PUT, PATCH,
    // DELETE and OPTIONS; a line break in a header; each header a browser forbids a page, such as Host, Cookie and
    // Content-Length; and the rest api.md lists.
    COG_THREADSAFE cog_request (*request_send)(const cog_request_desc *desc);
    COG_THREADSAFE cog_request_state (*request_get_state)(cog_request request);   // request 0 reads FAILED
    COG_THREADSAFE int (*request_get_status)(cog_request request);                // once READY, such as 200 or 404; 0 until then
    COG_THREADSAFE cog_bytes (*request_get_body)(cog_request request);            // once READY; valid until request_close
    COG_THREADSAFE void (*request_close)(cog_request request);                    // cancels one in flight

    // Connects off the calling thread, the desc copied. 0, with the last error set, for one refused, on every system
    // alike: a url that is none, holds a user's name or has a #, and the rest api.md lists.
    COG_THREADSAFE cog_websocket (*websocket_open)(const cog_websocket_desc *desc);
    COG_THREADSAFE cog_websocket_state (*websocket_get_state)(cog_websocket websocket);   // WebSocket 0 reads CLOSED
    // Takes the oldest message received, whole, into out_message; false, with an empty one there, for none. What came
    // before a close is still taken after it.
    COG_THREADSAFE bool (*websocket_receive)(cog_websocket websocket, cog_websocket_message *out_message);
    // Queues a copy of data, to go out once OPEN. false once CLOSED or past 16 MB unsent, which is no error; false, with
    // the last error set, for text that is not UTF-8.
    COG_THREADSAFE bool (*websocket_send)(cog_websocket websocket, cog_bytes data, bool is_text);
    COG_THREADSAFE size_t (*websocket_get_unsent)(cog_websocket websocket);     // bytes queued by websocket_send and not yet sent; 0 once CLOSED
    COG_THREADSAFE int (*websocket_get_close_code)(cog_websocket websocket);    // the server's, or 1006; 0 until CLOSED
    COG_THREADSAFE void (*websocket_close)(cog_websocket websocket);            // sends what is queued, then closes with 1000
} cog_network_api;
```

`request_send` refuses what a browser or another system's client would, so a mistake shows on every system: it returns 0 and sets the last error for each of these.

- **The url:** NULL; one that starts with neither `https://` nor `http://`; one with no host, or a port outside 1 to 65535; one holding a user's name or password; and one with a character a url holds percent-encoded alone, such as a space, `"`, `[` in a query, or any that is not ASCII, a host's name included, which goes in its `xn--` form.
- **The method:** any but `GET`, `HEAD`, `POST`, `PUT`, `PATCH`, `DELETE` and `OPTIONS`, since Android's client sends no other a browser allows. It may be written in any case, and is sent in capitals.
- **The body:** any bytes with a `GET` or a `HEAD`.
- **The headers:** a name that is none, or a NULL value; a line break in a value, or anything in it but printable ASCII and tabs; and each header [a browser forbids a page](https://fetch.spec.whatwg.org/#forbidden-request-header): `Accept-Charset`, `Accept-Encoding`, `Access-Control-Request-Headers`, `Access-Control-Request-Method`, `Connection`, `Content-Length`, `Cookie`, `Cookie2`, `Date`, `DNT`, `Expect`, `Host`, `Keep-Alive`, `Origin`, `Referer`, `Set-Cookie`, `TE`, `Trailer`, `Transfer-Encoding`, `Upgrade`, `Via`, those starting with `Proxy-` or `Sec-`, and `X-HTTP-Method`, `X-HTTP-Method-Override` and `X-Method-Override` where they name a forbidden method. `Authorization` and `Content-Encoding` are allowed.
- **The times:** a `timeout` or a `linger` below 0 or above 2 000 000 seconds, 23 days.

`websocket_open` refuses in the same way, returning 0 and setting the last error:

- **The url:** as a request's, but starting with `wss://` or `ws://`, and with no `#`, which a WebSocket's url may not have.
- **The time:** a `timeout` below 0 or above 2 000 000 seconds.

`websocket_send` returns false and sets the last error for data that is NULL with a size, and for text that is not UTF-8, which some systems refuse and others send.

What a game does outside cog, for its requests to arrive and its WebSockets to open:

- **On Android** its manifest asks for `android.permission.INTERNET`, which `cogtool bundle android --permission android.permission.INTERNET` writes; without it nothing connects.
- **`http://`** is refused by Android unless the manifest allows cleartext, by Apple's App Transport Security unless the `Info.plist` does, and by a page served over `https`, the last two but to localhost. **`ws://`** is refused by the last two alone.
- **On the web** the server allows the page's origin, by CORS: `Access-Control-Allow-Origin` in its answer, and an answer to the browser's preflight, an `OPTIONS` request, where a request has JSON's `Content-Type`, `Authorization`, `Content-Encoding` or a header of the game's own. A WebSocket has no CORS, but its handshake names the page's origin, and a server may refuse one it does not expect. A browser tells the game and the log only that either failed, never why.

A game that compresses a body sets `Content-Encoding` itself. A request with a `linger` is waited for, up to that many seconds, as the game quits or is suspended, a suspend waiting 4 seconds at most (see Quitting and suspending in architecture.md). `request_close` cancels a request in flight, its `linger` or not, though the server may have it already: to send and forget, a game keeps the handle until it is no longer PENDING.

A WebSocket takes no headers and no subprotocol, since a browser gives a page none: a token goes in its url or its first message. `websocket_send` works while CONNECTING too, its messages going out as it opens, in the order sent. Past 16 MB unsent a send returns false, while with less any one message is taken, however large. Past `max_unread` bytes waiting for the game, it closes. Under both limits each message already waiting counts with the few bytes cog keeps beside it, so empty ones without end meet them too. A quit closes each one with 1001, or 1000 on the web, where it waits for nothing, and natively waits at most 1 second for what was sent to go out (see Quitting and suspending in architecture.md). `websocket_get_close_code` gives the server's code, 1005 where its close had none, and 1006 where it dropped, never opened or was closed past `max_unread`, as browsers do; the reason is logged at `COG_LOG_WARN`, with the url but its query, unless the game closed it. Text from the server that is not UTF-8 closes it with 1006 too: the server is told so by a close, but by some versions of Windows, such as Windows 11 25H2 on ARM, which drop the connection. `websocket_close` is done with the handle at once, and what was sent still goes out, but on the web only while the page stays: as it goes, a small message just sent still arrives, but a large one, or one on a WebSocket still CONNECTING, may not. cog answers a server's pings and tells the game nothing of them, and has none of its own: a game notices a dead link by its server's messages stopping.

Its name, version and getter, and its plugins' register functions, builtin's, which `cog_plugin_register_builtins` calls after gfx's and before audio's, and headless's, called in builtin's place (see Headless in architecture.md). `cog_network_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_NETWORK_API         "cog.network"
#define COG_NETWORK_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_network_api *cog_network_api_get(void);   // the registered network at this header's version, or NULL

// Registers network's plugin, which cog_plugin_register_builtins does after gfx's: each system's own client, under
// COG_NETWORK_API, in the place of whatever is there. Requires core and platform.
void cog_network_builtin_register(void);

// Registers headless network's plugin, called in the builtin's place, never after it: a network that is always offline,
// for a tool or a test. What a call refuses it refuses as builtin's does, and nothing is ever sent: a request is PENDING
// until the next frame and then FAILED, and a WebSocket CONNECTING until then and CLOSED after, with the code 1006,
// with nothing logged. Requires core.
void cog_network_headless_register(void);
```

**Requires:** core, and for builtin's plugin platform. **Uses if present:** none. No builtin calls network.

## localization

The api's header, in `cog/plugins/localization.h`, which includes `cog/core.h`.

A game's strings in the player's language: string tables of its translations, each under its language and its string key, the files they are loaded from, the language the game chose, a translation by its key, and a game's values put in a text. localization is an api, `cog_localization_api`, got as `localization_api` from the registry by `cog_localization_api_get()`, its fields named in this section by that pointer, `localization_api->get`. Every call works from any thread, and in `main()` after the composition, before `cog_run`. A call's log lines name it by its field, as `localization_api->get: ...`. scene and ui know no string keys: the game gives them the finished string. See architecture.md, Localization.

`localization_api->load_translations` loads a file as any resource loads, by the loader its name matches: cog's own, for `"*.strings.json"`, reads an object with an object of keys and texts for each language, `{"en": {"menu.play": "Play"}, "ru": {"menu.play": "Играть"}}`, and a game registers its own for another format, which calls `localization_api->table_insert` with the `res` it is given. A file's texts show once its id is READY, and until then its keys do. One that is no JSON, or holds anything but texts under its languages, fails its id, logged with the line it is wrong at, and leaves nothing behind. Each call counts one, and a call for a file already loading or loaded leaves its place as it was. A reload keeps the table as it is. `core_api->resources_unload` takes the file's texts away.

A key inserted twice for a language keeps the later text. Among tables the later one's text shows, a file's place being its `localization_api->load_translations` call's, whatever order files finish in, and a table made in code having its first insert's; those it hid show again once it is gone. A tag matches whole, whatever its case: `pt-br` finds `pt-BR`, and `pt` does not. Only the chosen language is looked in: a key with no translation there, one whose text is empty, and every key while no language is chosen, give the key itself, logged as an error once for each key and language, though not while a file `localization_api->load_translations` was asked for is still loading. A text `localization_api->get` gave stays valid through later inserts, a change of language and another table's end. A NULL file, language, key or text does nothing, inserts none of the entries and sets the last error; `localization_api->get` of NULL gives `""`.

`localization_api->find_closest` reads a tag in any form a system or a store writes it, and gives the pointer the game gave, the first of those as near. It gives NULL where none is of the player's language, where `wanted` is empty and where there are no languages; a NULL `wanted`, `languages` or tag among them gives NULL too and sets the last error. See architecture.md, The closest language, for which is nearest.

`localization_api->format` takes any text, a table's or the game's own. A value is a string, put in untouched and never read for placeholders; a text may use one twice, or not at all. Braces that hold no number first, as gfx's `\i{food}`, stay as written, and a marker takes its name from a value and keeps its braces: `\i{0}` gives `\i{food}`. A placeholder whose value was not given or is NULL, one whose brace does not close and one cog cannot read show as written, logged as an error once for each text. A text no value is put in comes back as the same pointer. A NULL text gives `""` and sets the last error. The string is in the calling thread's arena (see Memory): it lasts until the update or the job item returns, and in the render callback, where nothing releases it, the call is not made.

`{0, number}` writes a value as the chosen language does, by Unicode CLDR for every language it has: `"1234567.8"` gives `1,234,567.8` in English and `1.234.567,8` in German. The tag's region's own way is taken where it has one, `de-CH`, else its language's; a tag CLDR does not know, or none chosen, gets CLDR's root's. Case makes no difference in the tag, and `_` counts as `-`. A number is an optional `-`, digits and, where it has decimals, a `.` and digits, as many as the game gave: `"1.50"` gives `1,50`. Its digits stay 0 to 9, minus is a plain `-`, and every kind of space is U+00A0. A value that is no number, such as `1e6`, is put in as given, logged as an error once for each text. `{0}` alone puts a number in as given, for years and ids.

`{0, plural, =0 {no coins} one {{0} coin} other {{0} coins}}` puts in the wording for its value: that of the exact number, `=0`, where there is one, else that of the plural form the value has in the chosen language, `zero`, `one`, `two`, `few`, `many` or `other`, by Unicode CLDR's rules for whole numbers, else `other`'s, else the last. The language is told as for a number, a region's own rule, `pt-PT`, before its language's, and one CLDR does not know, or none chosen, has `other` alone. A value that is not a whole number, `1.0` among them, has `other`, and a negative one its size's form; a number may be of any length. Placeholders in the wording are read, up to 8 plurals deep, and gfx's markers pass through. A plural with no wording, or with a name that is neither a form nor `=` and a whole number, is one cog cannot read.

```c
// One string key's text in one language.
typedef struct cog_translation { const char *key, *text; } cog_translation;

typedef struct cog_localization_api {
    // Loads a file's translations in the background, as core_api->resources_load does: counted, let go by core_api->resources_unload.
    COG_THREADSAFE void (*load_translations)(const char *file);

    // Puts keys and texts of one language into the table in res, copied: a loader's own res, or core_api->new_resource_id's.
    // The first makes the table, one of no entries too; each later one extends it, for the same language or another.
    // Into a file's table, only its loader inserts.
    COG_THREADSAFE void (*table_insert)(cog_resource res, const char *language, const cog_translation *entries, uint32_t count);
    COG_THREADSAFE void (*table_destroy)(cog_resource res);   // one the game made itself; a file's goes with core_api->resources_unload

    COG_THREADSAFE void (*set_language)(const char *language);   // a tag such as "pt-BR", its case ignored; "": none
    COG_THREADSAFE const char *(*get_language)(void);            // as it was set, "" until then; valid until the next set_language
    // The one of languages closest to wanted, or NULL: the same language in any script or region, never another.
    COG_THREADSAFE const char *(*find_closest)(const char *wanted, const char *const *languages, uint32_t count);

    // The key's text in the chosen language, valid until its file is unloaded or its table destroyed; the key itself where there is none.
    COG_THREADSAFE const char *(*get)(const char *key);
    // text with values put in at {0}, {1} and so on, each by its number, as given, as the chosen language writes a
    // number at {0, number}, or as the wording for its plural form at {0, plural, one {...} other {...}}. Valid until
    // the update or the job item returns, so never called in the render callback, where nothing releases it.
    COG_THREADSAFE const char *(*format)(const char *text, const char *const *values, uint32_t count);
} cog_localization_api;
```

Its name, version and getter, and its plugin's register function, which `cog_plugin_register_builtins` calls. `cog_localization_api_get` is `static inline`, calling `cog_api_get` with the name and version, NULL on a miss.

```c
#define COG_LOCALIZATION_API         "cog.localization"
#define COG_LOCALIZATION_API_VERSION COG_VERSION_NUM(1, 0, 0)

const cog_localization_api *cog_localization_api_get(void);   // the registered localization at this header's version, or NULL

// Registers localization's plugin, which cog_plugin_register_builtins does last, after storefront's: cog's localization,
// under COG_LOCALIZATION_API, in the place of whatever is there, and its loader for "*.strings.json". Requires core.
void cog_localization_builtin_register(void);
```

**Requires:** core. **Uses if present:** none. No builtin calls localization.

## mcp

MCP is an api, `cog_mcp_api`, got as `mcp_api` from the registry by `cog_mcp_api_get()`, in `cog/plugins/mcp.h`, which includes `cog/core.h`. A call's log lines name it by its field, `mcp_api->tool_register: ...`.

Through MCP an agent, a person's AI assistant or a script, attaches to the running game over HTTP on the same machine. No builtin composition has it: a game registers it itself, after its composition and under a build flag of its own, since an agent has no place in what players get, and a static game that does not register it carries none of it. It works over any composition, a headless one too. Behaviour is in architecture.md, MCP.

```c
// A call an agent made of a tool, or one item of a list among its arguments, which is read the same way. The same
// in each frame the tool is called, and good until it has answered or the call was given up.
typedef struct cog_mcp_call { uint32_t id, arguments; } cog_mcp_call;

typedef enum cog_mcp_type {
    COG_MCP_NUMBER, COG_MCP_STRING, COG_MCP_BOOL, COG_MCP_CHOICE,
    COG_MCP_LIST,      // a list of objects, with a table of parameters of their own
    COG_MCP_OBJECT,    // a JSON object of any keys, what is in it the tool's to check
    COG_MCP_STRINGS    // a list of strings
} cog_mcp_type;

typedef struct cog_mcp_parameter {   // a table of them, and what it points at, outlives the tool
    const char                     *name;              // 1 to 63 bytes, each parameter's of a table its own
    cog_mcp_type                    type;
    const char                     *description;       // for the agent; may be NULL
    bool                            is_required;
    const char *const              *choices;           // COG_MCP_CHOICE's names
    uint32_t                        choice_count;
    const struct cog_mcp_parameter *parameters;        // COG_MCP_LIST's, those of each of its objects; 8 such lists deep at most
    uint32_t                        parameter_count;
} cog_mcp_parameter;

typedef struct cog_mcp_tool_desc {   // copied at the call, its name and description too, but not its parameters
    const char              *name;            // its plugin's first, such as "ui_elements": 1 to 128 of A-Z, a-z, 0-9, _, - and .
    const char              *description;     // what an agent reads to choose it
    const cog_mcp_parameter *parameters;
    uint32_t                 parameter_count;
    bool (*call)(void *payload, void *state, cog_mcp_call call);   // true: answered; false: again next frame
    void (*cancel)(void *payload, void *state);                    // once, where the call is given up; may be NULL
    void                    *payload;
    size_t                   state_size;      // bytes kept for each call, zeroed as it begins; 0 = none, state NULL
    bool                     is_read_only;    // changes nothing, so an agent may repeat it
} cog_mcp_tool_desc;

typedef struct cog_mcp_api {
    // Offers a tool to agents, or replaces the one of that name. Called before cog_run; later, or with a desc that is
    // wrong, it does nothing and sets the last error.
    void (*tool_register)(const cog_mcp_tool_desc *desc);

    // Arguments, by name; the default where the agent gave none. A name or a type the tool's table lacks sets the last
    // error, and reads as one not given.
    bool (*call_has_argument)(cog_mcp_call call, const char *name);
    double (*call_get_number)(cog_mcp_call call, const char *name, double default_value);
    const char *(*call_get_string)(cog_mcp_call call, const char *name, const char *default_value);   // valid until the call ends
    bool (*call_get_bool)(cog_mcp_call call, const char *name, bool default_value);
    uint32_t (*call_get_choice)(cog_mcp_call call, const char *name, uint32_t default_index);   // its place in choices
    uint32_t (*call_get_count)(cog_mcp_call call, const char *name);                            // a list's items, or its strings
    cog_mcp_call (*call_get_item)(cog_mcp_call call, const char *name, uint32_t index);

    // The answer, an object already open. name is NULL inside a list, and nowhere else; what does not fit where it is
    // written is left out and sets the last error.
    void (*call_write_number)(cog_mcp_call call, const char *name, double value);        // null for NaN and the infinities
    void (*call_write_string)(cog_mcp_call call, const char *name, const char *value);   // null for NULL
    void (*call_write_bool)(cog_mcp_call call, const char *name, bool value);
    void (*call_begin_object)(cog_mcp_call call, const char *name);
    void (*call_end_object)(cog_mcp_call call);
    void (*call_begin_list)(cog_mcp_call call, const char *name);
    void (*call_end_list)(cog_mcp_call call);
    void (*call_write_json)(cog_mcp_call call, const char *name, const char *json);   // name NULL in an object: an object whose fields join its own
    void (*call_write_picture)(cog_mcp_call call, cog_bytes png);                     // copied; beside the object, wherever it is called, and one at most
    bool (*call_fail)(cog_mcp_call call, const char *text);                           // the tool's error, in the answer's place; returns true, to return at once

    uint64_t (*call_get_update)(cog_mcp_call call);   // how many updates have run
    void (*call_keep_update)(cog_mcp_call call);      // the answer's "update" is the number now, not at its end; the last call counts

    // Arguments again. An object's JSON as the agent wrote it, for cog_json_open; {0} where the agent gave none. Valid
    // until the call ends.
    cog_bytes (*call_get_object)(cog_mcp_call call, const char *name);
    // One string of a COG_MCP_STRINGS, of the call_get_count there are; NULL past the last, setting the last error.
    // Valid until the call ends.
    const char *(*call_get_item_string)(cog_mcp_call call, const char *name, uint32_t index);
} cog_mcp_api;

#define COG_MCP_API         "cog.mcp"
#define COG_MCP_API_VERSION COG_VERSION_NUM(1, 1, 0)

const cog_mcp_api *cog_mcp_api_get(void);   // the registered MCP at this header's version, or NULL

// Registers MCP's plugin, under COG_MCP_API, which cog_plugin_register_builtins does not: a game calls it after its
// composition, in the builds it wants agents in, and its tools after it. From the first frame it listens on 127.0.0.1
// alone; on the web it logs one line and no tool is ever called.
// port: 0 = 7654. name: which game answers. instructions: what the game is, for an agent; may be NULL. Both are
// copied; a NULL or empty name does nothing and sets the last error. Requires core, registered before it.
void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions);
```

What a game's author must know:

- **A port that is taken stops nothing:** one error names it, it is tried again each second while the game runs on, and a line says once it is listened on. Two games run at once are given two ports, and two copies of one game are told apart by an argument of the game's own.
- **Called again,** the last call's arguments count.
- **An agent reads cog's few lines before the instructions,** on how the tools go together, so the game's say only what the game is and how it is played.
- **On Android** the game's manifest asks for `android.permission.INTERNET`, which `cogtool bundle android --permission android.permission.INTERNET` writes; without it no port is listened on, and a computer reaches the port through `adb forward tcp:7654 tcp:7654`.
- **While the app is suspended** nothing answers, and the first frame after listens again.

A tool's author must know:

- **All of it is for the main thread,** where a tool runs, between updates, so it may read and change what an update may (see When a tool runs in architecture.md). A string or an object got from a call may be read on another thread until the call ends.
- **A game gets `mcp_api` after it registers MCP** and under the same flag, since `cog_mcp_api_get` gives NULL where none is registered. cog's own tools, registered then, end the game with a fatal log naming `cog.mcp`. On the web tools are registered as elsewhere and never called.
- **What a tool reads is there and right:** a required argument that is missing, one of another type, a choice that is none, a number no double holds, a string with a U+0000 or half a surrogate pair in it and an argument the table does not name are refused before the tool runs, in words the agent reads. A `null` counts as not given, but in a list, where it is refused. Of a `COG_MCP_OBJECT` only that it is an object of JSON is checked: what is in it the tool reads with `cog_json_open` and checks itself. What only the tool can know, such as whether a unit has that id, or whether a number is whole or in range, it checks itself and answers with `call_fail`.
- **A tool that needs more frames returns false** and is called again the next frame, with the same `state`, which is freed once it has answered. What it wrote stays in the answer, and it may go on writing it. It waits for nothing itself, since it runs on the main thread: whatever takes long is a job it looks at each frame.
- **A call that has not answered is given up** 30 seconds after it came, by the machine's clock, so while the game is paused too; as the agent hangs up; and as the game quits. `cancel` then runs once, on the main thread with no update running, as `call` does, and frees or takes back what the tool holds: the `state` is freed after it, and what was got from the call stays valid until it returns. Where the game quits before the tool was called at all, the `state` it is given is still zeroed. It never runs once the tool has answered. As the game quits it runs in MCP's `shutdown`, so before that of a plugin registered before MCP and after that of one registered later.
- **`"update"` is MCP's,** written last in every answer, so a tool writes no field of that name. A list or an object still open as the tool answers is closed.
- **A picture is a PNG,** one an answer, and goes beside the object, whatever list or object is open. Bytes that are no PNG, and a second picture, set the last error. MCP refuses no size, though an agent may: Claude Code takes no answer over 16 MiB, about 12 MB of PNG. A call that fails has no picture.
- **An answer that describes a moment before its end,** as a picture does the frame it was drawn in, calls `call_keep_update` at that moment, and `"update"` is the number it was then. `call_get_update` goes on giving the number now.
- **A 64-bit id is written as a string,** since a JSON number may lose its last digits.
- **`call_write_json` checks what it is given,** and leaves out a text that is not one JSON value.

**Requires:** core. **Uses if present:** none. No builtin calls MCP. A tool of cog's requires it.

## Tests

Declared in `cog/test.h`, which includes `cog/core.h` and `cog/math.h`. A test drives the engine one frame at a time in place of `cog_run`'s loop (see Testing in architecture.md): `cog_test_run`, a plain export, calls the registered platform's `test_run` (platform, The loop's run), which starts the engine and calls the test's body, which steps it with `platform_api->test_step`, injects events with platform's other test fields, renders the mix with `audio_api->test_render` and clicks elements with `ui_api->test_click` (platform, audio and ui, Tests). Composed without gfx, a test runs offscreen whatever its desc says, with no target, so nothing renders. In every test, background jobs, and so loads, move only as the body steps, one round a step on the main thread, whatever the worker threads, so a body that waits for one steps as it waits, and a load takes the same steps every run; and an error's repeats are counted by the steps' time (see Jobs and Errors in architecture.md). Every build of the libraries has it, so games may test their own code with it. On Android, a plain executable run through `adb shell` runs offscreen tests only, and `cog_test_run` fails a windowed one, which needs an app, where it runs on cog's thread. Some Android GPU drivers, Mali's among them, crash in their static destructors when a process exits normally with its device alive, so a test program run there ends with `_Exit` once its output is flushed, as cog's harness does. On iOS, a plain executable, as `xcrun simctl spawn` runs one in the Simulator, runs offscreen tests only, and `cog_test_run` fails a windowed one, which needs an app, where it runs inside UIKit's launch, each step pumping the main run loop. On the web, `cog_test_run` calls the body through JSPI, which Chrome and Edge have since 137, so its steps and renders can wait for the browser.

```c
typedef struct cog_test_desc {
    cog_size size;        // the window's size, or the offscreen target's; {0, 0} = 1280×720
    bool     offscreen;   // no window and no system UI: render draws into a texture of `size`
    bool     no_audio;    // no audio device: the test pulls the mix with audio_api->test_render
    float    frame_time;  // seconds each step advances time by; 0 = 1/60
} cog_test_desc;

typedef int (*cog_test_fn)(void *payload);   // the test's body; returns the program's exit code

// Called once, from main(), in place of cog_run. Calls the registered platform's test_run, which starts the engine and
// calls body, where a loop of platform_api->test_step steps it; without core or platform registered, ends the process
// saying why. Windowed, the window is shown before body runs: on a locked screen or a sleeping display, it waits for
// them. Returns body's result; on iOS, where UIKit never gives control back, exits the process with it.
int  cog_test_run(const cog_test_desc *desc, cog_test_fn body, void *payload);
```

Later releases: see the roadmap in architecture.md.
