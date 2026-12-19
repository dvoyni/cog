// cog.h: the Cog API, transcribed from docs/api.md in its order; a change here changes api.md in the same commit.

#ifndef COG_H
#define COG_H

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
// COG_BYTES and COG_GFX_SET_GROUP work in C and in C++, MSVC included: under __cplusplus, cog.h gives them forms C++ accepts.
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
// The arena macros work in C and in C++, MSVC included: under __cplusplus, cog.h gives them forms with alignof.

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

#include "cog_math.h"

typedef struct cog_gfx_texture cog_gfx_texture;   // declared under gfx

typedef void (*cog_update_fn)(void *payload);   // one fixed step of 1/rate seconds; see cog_set_update_rate
// Main thread, never during an update. target: the window's surface texture.
typedef void (*cog_render_fn)(void *payload, cog_gfx_texture target);

// If the engine cannot start or go on (no GPU device, no window), it logs the error and exits the process with code 1.
COG_API                void cog_run(void);                                      // called once from the game's main(); see architecture.md
COG_API COG_THREADSAFE void cog_quit(void);                                     // cog_run returns once the running update ends and the writes in flight complete
COG_API COG_THREADSAFE void cog_on_update(cog_update_fn fn, void *payload);    // NULL stops updates
COG_API COG_THREADSAFE void cog_on_render(cog_render_fn fn, void *payload);    // NULL = default: every scene with cog_scene_render_forward
// Updates per second, each one fixed step of 1/rate seconds. Behind schedule, the updates due run back to back;
// lag beyond max_lag seconds is dropped, so the game slows down rather than spiralling. rate 0 = 60; max_lag 0 = 0.25.
COG_API COG_THREADSAFE void cog_set_update_rate(float rate, float max_lag);

typedef enum cog_orientation { COG_ORIENTATION_ANY, COG_ORIENTATION_LANDSCAPE, COG_ORIENTATION_PORTRAIT } cog_orientation;

// Window setters; the first one called creates the window
COG_API COG_THREADSAFE void cog_set_window_title(const char *title);              // the string is copied; default: empty
COG_API COG_THREADSAFE void cog_set_window_size(cog_size size);                   // desktop and web only; until set, the window opens at 1280×720 pixels
COG_API COG_THREADSAFE void cog_set_window_min_size(cog_size size);               // desktop only; default: none; a smaller window grows to it
COG_API COG_THREADSAFE void cog_set_window_resizable(bool resizable);             // desktop only; default: true
COG_API COG_THREADSAFE void cog_set_window_fullscreen(bool fullscreen);          // reads true once the system has entered it
COG_API COG_THREADSAFE void cog_set_window_orientation(cog_orientation orientation);   // mobile only; default: any

COG_API COG_THREADSAFE bool     cog_is_window_created(void);
COG_API COG_THREADSAFE cog_size cog_get_window_size(void);
COG_API COG_THREADSAFE bool     cog_is_window_fullscreen(void);
COG_API COG_THREADSAFE cog_rect cog_get_window_safe_area(void);   // pixels not covered by notches, rounded corners or system bars
COG_API COG_THREADSAFE cog_rect cog_get_window_keyboard_area(void);   // pixels the on-screen keyboard covers; empty where none shows

// Cursor; does not create the window
typedef enum cog_cursor {
    COG_CURSOR_ARROW, COG_CURSOR_TEXT, COG_CURSOR_HAND, COG_CURSOR_CROSSHAIR,
    COG_CURSOR_RESIZE_H, COG_CURSOR_RESIZE_V, COG_CURSOR_NOT_ALLOWED, COG_CURSOR_WAIT,
    COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST, COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST, COG_CURSOR_MOVE
} cog_cursor;

COG_API COG_THREADSAFE void cog_set_cursor(cog_cursor cursor);          // default: arrow
COG_API COG_THREADSAFE cog_cursor cog_get_cursor(void);                 // the shape last set, at once
COG_API COG_THREADSAFE void cog_set_cursor_visible(bool visible);       // over the window; default: true
COG_API COG_THREADSAFE void cog_set_cursor_locked(bool locked);         // hidden, held in place; mouse delta keeps working
COG_API COG_THREADSAFE bool cog_is_cursor_locked(void);                 // the user or the OS can release a lock

// Display the window is on, or the main display when there is no window
COG_API COG_THREADSAFE cog_size cog_get_display_size(void);
COG_API COG_THREADSAFE float    cog_get_display_refresh_rate(void); // Hz; a game that wants an update per display frame sets its rate from it

typedef void (*cog_event_fn)(void *payload);
typedef void (*cog_window_resize_fn)(void *payload, cog_size size);
typedef void (*cog_window_focus_fn)(void *payload, bool focused);

// Events. Each setter replaces the previous callback; NULL removes it.
COG_API COG_THREADSAFE void cog_on_window_close(cog_event_fn fn, void *payload);           // while set, closing does not quit
COG_API COG_THREADSAFE void cog_on_window_resize(cog_window_resize_fn fn, void *payload);
COG_API COG_THREADSAFE void cog_on_window_focus(cog_window_focus_fn fn, void *payload);
COG_API COG_THREADSAFE void cog_on_app_suspend(cog_event_fn fn, void *payload);            // save now: the writes started are waited for; updates stop after it
COG_API COG_THREADSAFE void cog_on_app_resume(cog_event_fn fn, void *payload);
COG_API COG_THREADSAFE void cog_on_app_low_memory(cog_event_fn fn, void *payload);

// State
COG_API COG_THREADSAFE bool  cog_has_window_focus(void);
COG_API COG_THREADSAFE bool  cog_is_window_minimized(void);
COG_API COG_THREADSAFE float cog_get_window_scale(void);   // display scale factor; sizes stay in pixels

// Keyboard: physical keys, named after their position on the US layout
typedef enum cog_key {
    COG_KEY_UNKNOWN,
    COG_KEY_A, COG_KEY_B, COG_KEY_C, COG_KEY_D, COG_KEY_E, COG_KEY_F, COG_KEY_G, COG_KEY_H, COG_KEY_I, COG_KEY_J,
    COG_KEY_K, COG_KEY_L, COG_KEY_M, COG_KEY_N, COG_KEY_O, COG_KEY_P, COG_KEY_Q, COG_KEY_R, COG_KEY_S, COG_KEY_T,
    COG_KEY_U, COG_KEY_V, COG_KEY_W, COG_KEY_X, COG_KEY_Y, COG_KEY_Z,
    COG_KEY_0, COG_KEY_1, COG_KEY_2, COG_KEY_3, COG_KEY_4, COG_KEY_5, COG_KEY_6, COG_KEY_7, COG_KEY_8, COG_KEY_9,
    COG_KEY_F1, COG_KEY_F2, COG_KEY_F3, COG_KEY_F4, COG_KEY_F5, COG_KEY_F6, COG_KEY_F7, COG_KEY_F8, COG_KEY_F9,
    COG_KEY_F10, COG_KEY_F11, COG_KEY_F12,
    COG_KEY_ESCAPE, COG_KEY_ENTER, COG_KEY_TAB, COG_KEY_BACKSPACE, COG_KEY_SPACE,
    COG_KEY_INSERT, COG_KEY_DELETE, COG_KEY_HOME, COG_KEY_END, COG_KEY_PAGE_UP, COG_KEY_PAGE_DOWN,
    COG_KEY_LEFT, COG_KEY_RIGHT, COG_KEY_UP, COG_KEY_DOWN,
    COG_KEY_GRAVE, COG_KEY_MINUS, COG_KEY_EQUAL, COG_KEY_LEFT_BRACKET, COG_KEY_RIGHT_BRACKET, COG_KEY_BACKSLASH,
    COG_KEY_INTL_BACKSLASH,   // the key ISO keyboards add between left Shift and Z
    COG_KEY_SEMICOLON, COG_KEY_APOSTROPHE, COG_KEY_COMMA, COG_KEY_PERIOD, COG_KEY_SLASH,
    COG_KEY_LEFT_SHIFT, COG_KEY_RIGHT_SHIFT, COG_KEY_LEFT_CTRL, COG_KEY_RIGHT_CTRL,
    COG_KEY_LEFT_ALT, COG_KEY_RIGHT_ALT, COG_KEY_LEFT_SUPER, COG_KEY_RIGHT_SUPER, COG_KEY_MENU,
    COG_KEY_CAPS_LOCK, COG_KEY_NUM_LOCK, COG_KEY_SCROLL_LOCK, COG_KEY_PRINT_SCREEN, COG_KEY_PAUSE,
    COG_KEY_KP_0, COG_KEY_KP_1, COG_KEY_KP_2, COG_KEY_KP_3, COG_KEY_KP_4, COG_KEY_KP_5, COG_KEY_KP_6, COG_KEY_KP_7,
    COG_KEY_KP_8, COG_KEY_KP_9,
    COG_KEY_KP_DECIMAL, COG_KEY_KP_DIVIDE, COG_KEY_KP_MULTIPLY, COG_KEY_KP_SUBTRACT, COG_KEY_KP_ADD, COG_KEY_KP_ENTER,
    COG_KEY_COUNT
} cog_key;

COG_API COG_THREADSAFE bool        cog_is_key_down(cog_key key);
COG_API COG_THREADSAFE bool        cog_is_key_pressed(cog_key key);
COG_API COG_THREADSAFE bool        cog_is_key_released(cog_key key);
COG_API COG_THREADSAFE bool        cog_is_key_repeated(cog_key key);   // the system repeated the held key since the previous update; a repeat is never a press
COG_API COG_THREADSAFE const char *cog_key_get_label(cog_key key);   // UTF-8 label in the current layout, or the US name, such as "F1", of a key typing nothing; valid until the next update

// Text input's kinds: each chooses the on-screen keyboard and what the IME offers, where the system has kinds
typedef enum cog_text_input {
    COG_TEXT_INPUT_OFF,
    COG_TEXT_INPUT_TEXT, COG_TEXT_INPUT_NUMBER, COG_TEXT_INPUT_DECIMAL, COG_TEXT_INPUT_EMAIL, COG_TEXT_INPUT_URL,
    COG_TEXT_INPUT_PASSWORD
} cog_text_input;

// Text: UTF-8 typed since the previous update, without control keys; valid until the update returns
COG_API COG_THREADSAFE void        cog_set_text_input(cog_text_input kind);   // default off; on enables the IME, shows the on-screen keyboard
COG_API COG_THREADSAFE const char *cog_get_text_input(void);

// The composition: the text an IME is composing and has not committed, whole, as it stands when the update starts
typedef struct cog_text_composition {
    const char *text;           // UTF-8, terminated; "" for none; valid until the update returns
    uint32_t selection_start;   // the caret, or the selected range, in bytes into text; equal for a caret
    uint32_t selection_end;
} cog_text_composition;

COG_API COG_THREADSAFE cog_text_composition cog_get_text_composition(void);
COG_API COG_THREADSAFE void cog_set_text_input_area(cog_rect area, float caret_x);   // window pixels: the field's line, the caret in from its left; places the candidates

// Mouse: window pixels, origin at the top left
typedef enum cog_mouse_button {
    COG_MOUSE_LEFT, COG_MOUSE_RIGHT, COG_MOUSE_MIDDLE, COG_MOUSE_BACK, COG_MOUSE_FORWARD,
    COG_MOUSE_BUTTON_COUNT
} cog_mouse_button;

COG_API COG_THREADSAFE bool     cog_is_mouse_button_down(cog_mouse_button button);
COG_API COG_THREADSAFE bool     cog_is_mouse_button_pressed(cog_mouse_button button);
COG_API COG_THREADSAFE bool     cog_is_mouse_button_released(cog_mouse_button button);
COG_API COG_THREADSAFE cog_vec2 cog_get_mouse_position(void);
COG_API COG_THREADSAFE cog_vec2 cog_get_mouse_delta(void);   // movement since the previous update; works while the cursor is locked
COG_API COG_THREADSAFE cog_vec2 cog_get_mouse_wheel(void);   // notches since the previous update; +Y = away from the user, +X = right

// Touch
typedef struct cog_touch {
    uint64_t id;          // same while the finger is down; never reused
    cog_vec2 position;    // window pixels
    bool     pressed;     // went down since the previous update
    bool     released;    // lifted since the previous update; listed this one last time
} cog_touch;

COG_API COG_THREADSAFE const cog_touch *cog_get_touches(uint32_t *count);   // valid until the update returns
COG_API COG_THREADSAFE void             cog_set_touch_drives_mouse(bool enabled);   // default on: the first finger drives the mouse
// The first finger is one that goes down while no other is down: it moves the mouse and holds the left button until
// it lifts, and a finger down beside it never takes over. Turned off, a finger holding the left button lets it go.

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

COG_API COG_THREADSAFE const cog_input_event *cog_get_input_events(uint32_t *count);   // valid until the next update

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

COG_API COG_THREADSAFE bool        cog_is_gamepad_connected(uint32_t slot);
COG_API COG_THREADSAFE const char *cog_gamepad_get_name(uint32_t slot);   // device name; valid until the next update
COG_API COG_THREADSAFE bool        cog_is_gamepad_button_down(uint32_t slot, cog_gamepad_button button);
COG_API COG_THREADSAFE bool        cog_is_gamepad_button_pressed(uint32_t slot, cog_gamepad_button button);
COG_API COG_THREADSAFE bool        cog_is_gamepad_button_released(uint32_t slot, cog_gamepad_button button);
COG_API COG_THREADSAFE float       cog_gamepad_get_axis(uint32_t slot, cog_gamepad_axis axis);   // raw, no dead zone
COG_API COG_THREADSAFE void        cog_gamepad_rumble(uint32_t slot, float low, float high, float seconds);   // strengths clamped to 0..1, seconds below 0 read as 0; at the next frame; ignored by a pad without motors, as DirectInput's on Windows

// Event: a gamepad connected or disconnected
typedef void (*cog_gamepad_fn)(void *payload, uint32_t slot, bool connected);

COG_API COG_THREADSAFE void cog_on_gamepad_connect(cog_gamepad_fn fn, void *payload);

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
    const char  *gpu_vendor;      // "" until the window, and with it the GPU device, exists
    const char  *gpu_name;
    uint64_t     ram_total;       // bytes
    uint64_t     ram_available;   // bytes, when the info was taken
    const char  *locale;          // the user's preferred language, e.g. "en-US"
} cog_platform_info;

COG_API COG_THREADSAFE cog_platform_info cog_get_platform_info(void);

COG_API COG_THREADSAFE void cog_open_url(const char *url);           // system browser, url with its scheme ("https:"); on web a new tab, at the next click or key press, of the last url asked
COG_API COG_THREADSAFE void cog_set_keep_awake(bool awake);          // default true: the screen does not sleep while the game runs
COG_API COG_THREADSAFE void cog_vibrate(float strength, float seconds);   // phone haptics; strength 0..1; nothing where unsupported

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
// backend calling the matching cog_fs_complete_* function, at once or later, from any thread. The path it is given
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

COG_API COG_THREADSAFE void cog_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data);   // data valid until released
COG_API COG_THREADSAFE void cog_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
COG_API COG_THREADSAFE void cog_fs_complete_list(cog_fs_request request, cog_fs_result result,
                                                 const cog_fs_entry *entries, uint32_t count);                   // copied by the engine
COG_API COG_THREADSAFE void cog_fs_complete(cog_fs_request request, cog_fs_result result);                       // write and remove

// Read-only file systems. Destroying one unmounts it; it is freed once no request is pending.
COG_API COG_THREADSAFE cog_fs cog_fs_create_disk(const char *root);    // native: a folder; web: HTTP from a base URL, fetching each read; cannot list
COG_API COG_THREADSAFE cog_fs cog_fs_create_memory(cog_bytes pack);    // a pack file in memory; must stay valid until destroyed; 0 if malformed
COG_API COG_THREADSAFE cog_fs cog_fs_create_pack(const char *path);    // a pack read through the file space on its first operation, past every pack file system, then held in memory
COG_API COG_THREADSAFE cog_fs cog_fs_create(const cog_fs_reader *reader, void *payload);   // the struct is copied
COG_API COG_THREADSAFE void   cog_fs_destroy(cog_fs fs);

// Read-write file systems
// root is relative to the app's user data folder; NULL app_name means "cog-engine". Web: an IndexedDB database named after the app.
COG_API COG_THREADSAFE cog_fs_rw cog_fs_rw_create_disk(const char *app_name, const char *root);
// A disk root that is absolute or contains .., or an app name that is empty or contains / or .., makes its create return 0,
// with the reason in cog_get_last_error; on Windows, so does either holding \ or :, a separator and a drive there.
COG_API COG_THREADSAFE cog_fs_rw cog_fs_rw_create(const cog_fs_writer *writer, void *payload);   // the struct is copied
COG_API COG_THREADSAFE void      cog_fs_rw_destroy(cog_fs_rw fs);

// Mounting. A file system is mounted at most once; mounting it again moves it.
// Higher priority is asked first; with equal priority, the later mount is asked first.
COG_API COG_THREADSAFE void cog_fs_mount_read_only(cog_fs fs, const char *mount_path, int32_t priority);
COG_API COG_THREADSAFE cog_fs cog_fs_get_default(void);   // the read-only disk cog mounts at the root at start, priority 0; unmount it for another layout
COG_API COG_THREADSAFE void cog_fs_mount_read_write(cog_fs_rw fs, const char *mount_path, int32_t priority);   // also readable
COG_API COG_THREADSAFE void cog_fs_unmount(cog_fs fs);
COG_API COG_THREADSAFE void cog_fs_rw_unmount(cog_fs_rw fs);

typedef struct cog_file { uint64_t id; } cog_file;

typedef enum cog_file_state { COG_FILE_PENDING, COG_FILE_READY, COG_FILE_NOT_FOUND, COG_FILE_FAILED } cog_file_state;

// One file space made of all mounts. Paths include mount paths, e.g. "saves/slot1.bin".
COG_API COG_THREADSAFE cog_file cog_file_read(const char *path);                   // first mount that has the file
COG_API COG_THREADSAFE cog_file cog_file_stat(const char *path);                   // first mount that has the path
COG_API COG_THREADSAFE cog_file cog_file_list(const char *path);                   // merged from all matching mounts
COG_API COG_THREADSAFE cog_file cog_file_write(const char *path, cog_bytes data);  // data is copied; first matching read-write mount
COG_API COG_THREADSAFE cog_file cog_file_remove(const char *path);                 // first matching read-write mount
// A path that is absolute or contains .. makes any of them return 0, with the reason in cog_get_last_error.
// Paths are UTF-8. On Windows, a disk file system fails a path holding \ or :, logging why.

COG_API COG_THREADSAFE cog_file_state cog_file_poll(cog_file file);   // file 0 reads COG_FILE_FAILED

// Inside a loader: reads a file through the file space for res's id. fn runs as a background job item, as the loader
// does, and gets the bytes, valid during the call, or the NOT_FOUND or FAILED state, and does the rest; the reads it
// starts and the ids it gets count for the id too. Unloading the id while the read is pending closes it, and fn is
// not called. Outside res's id's loader and read callbacks, or with a path that is absolute or contains .., it does
// nothing and sets the last error.
typedef COG_THREADSAFE void (*cog_resource_read_fn)(void *payload, cog_resource res, cog_file_state state, cog_bytes data);
COG_API COG_THREADSAFE void cog_resource_read(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload);

// Results, valid once READY, until closed
COG_API COG_THREADSAFE cog_bytes           cog_file_get_data(cog_file file);                      // after a read
COG_API COG_THREADSAFE cog_fs_entry        cog_file_get_info(cog_file file);                      // after a stat
COG_API COG_THREADSAFE const cog_fs_entry *cog_file_get_entries(cog_file file, uint32_t *count);  // after a list

COG_API COG_THREADSAFE void cog_file_close(cog_file file);   // releases the results, or abandons a pending operation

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
    COG_GFX_FORMAT_BC1, COG_GFX_FORMAT_BC3, COG_GFX_FORMAT_BC5, COG_GFX_FORMAT_BC7,        // desktop
    COG_GFX_FORMAT_ETC2_RGB8, COG_GFX_FORMAT_ETC2_RGBA8, COG_GFX_FORMAT_ASTC_4X4,           // mobile
} cog_gfx_format;

COG_API COG_THREADSAFE bool           cog_gfx_is_format_supported(cog_gfx_format format); // false until the device exists; compressed formats vary by device
COG_API COG_THREADSAFE cog_gfx_format cog_gfx_get_screen_format(void);                 // BGRA8_SRGB or RGBA8_SRGB by platform; NONE until the window exists, or a test's offscreen target

// Event: the GPU device was lost and recreated, at the start of the first update after the new device exists, before
// the update callback; the frame of the loss renders nothing. Managed resources reload by themselves;
// unmanaged ones are lost, and the game creates them again into the same handles; until then, calls with them do nothing. Atlases keep their sprites: managed ones come back
// through their ids, and the game refills unmanaged ones with cog_gfx_sprite_update. Font atlases are refilled by their fonts.
// Changes made after loading (buffer, texture, sprite and mesh updates, what the GPU wrote) are lost with the device:
// make them again here. Updates to a resource still reloading are held and applied after its loader's data.
COG_API COG_THREADSAFE void cog_on_gfx_lost(cog_event_fn fn, void *payload);

#define COG_GFX_BUFFER_ALL      0u          // every usage below the device has
#define COG_GFX_BUFFER_VERTEX   (1u << 0)
#define COG_GFX_BUFFER_INDEX    (1u << 1)
#define COG_GFX_BUFFER_UNIFORM  (1u << 2)
#define COG_GFX_BUFFER_STORAGE  (1u << 3)   // read-only or, in compute, read-write; decided by the WGSL declaration
#define COG_GFX_BUFFER_INDIRECT (1u << 4)   // draw and dispatch arguments, usually written by compute

// usage: COG_GFX_BUFFER_* flags, or COG_GFX_BUFFER_ALL. A device without indirect execution, as the iOS Simulator's
// Metal is, fails an INDIRECT buffer, its reason logged, and makes an ALL one, as a "*.bin" file's, without INDIRECT,
// silently: indirect draws and dispatches refuse it there. The web's device has indirect execution.
// data: initial contents, copied; size is data.size. data.ptr NULL = zero-filled buffer of data.size bytes.
COG_API COG_THREADSAFE cog_gfx_buffer cog_gfx_buffer_create(cog_resource res, uint32_t usage, cog_bytes data);
// Writes data, copied, at offset: both offset and data.size multiples of 4, within the buffer. An update to a buffer
// still loading, or reloading, is held and applied after its loader's data, in order.
COG_API COG_THREADSAFE void           cog_gfx_buffer_update(cog_gfx_buffer buffer, uint64_t offset, cog_bytes data);
COG_API COG_THREADSAFE cog_gfx_buffer cog_gfx_buffer_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void           cog_gfx_buffer_destroy(cog_gfx_buffer buffer);   // freed once the GPU is done with it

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
    cog_size size;   // {0, 0} = the whole mip level; compressed: whole 4x4 blocks
} cog_gfx_texture_region;

// Returns 0 for a desc WebGPU forbids: a compressed render target, storage or MSAA texture; MSAA other than a 2D render
// target of one mip; storage in an sRGB, depth or other format no storage texture takes; 3D in a compressed or depth
// format; compressed sizes off whole 4x4 blocks. Size {0, 0} follows the screen, the window or a test's offscreen
// target, times screen_scale, made again at each resize under the same handle, cleared: only for a render target that
// is no cube, of one mip and no data, and 0 for a screen_scale below 0. Until there is a screen, its size reads {0, 0}.
COG_API COG_THREADSAFE cog_gfx_texture cog_gfx_texture_create(cog_resource res, const cog_gfx_texture_desc *desc);
// From an encoded PNG or JPEG file, copied: RGBA8_SRGB (linear: RGBA8), full mip chain. Decoded in the background:
// PENDING, of size {0, 0}, until then, and FAILED, logged with its id, if it does not decode. An empty file returns 0.
COG_API COG_THREADSAFE cog_gfx_texture cog_gfx_texture_create_image(cog_resource res, cog_bytes file, bool linear);
// Writes data, tightly packed and copied, into region (NULL: the whole of mip 0, layer 0). DEPTH16 takes a whole mip
// at a time; DEPTH32F, DEPTH24_STENCIL8 and MSAA textures take none. An update to a texture still loading, or
// reloading, is held and applied after its loader's data, in order.
COG_API COG_THREADSAFE void            cog_gfx_texture_update(cog_gfx_texture texture, const cog_gfx_texture_region *region, cog_bytes data);
// Fills every mip below mip 0, of each layer, from the one above, averaged in linear space. Queued in order with the
// texture's updates, and like them applied before the frame's draws. A compressed, integer, depth, MSAA or 3D texture
// takes none: it does nothing and sets the last error.
COG_API COG_THREADSAFE void            cog_gfx_texture_generate_mips(cog_gfx_texture texture);
COG_API COG_THREADSAFE cog_size        cog_gfx_texture_get_size(cog_gfx_texture texture);      // current size, also for screen-sized
COG_API COG_THREADSAFE cog_resource_state cog_gfx_texture_get_state(cog_gfx_texture texture);  // PENDING while an image decodes; FAILED if it did not
COG_API COG_THREADSAFE cog_gfx_texture cog_gfx_texture_get(const char *id);                   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void            cog_gfx_texture_destroy(cog_gfx_texture texture);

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

COG_API COG_THREADSAFE cog_gfx_sampler cog_gfx_sampler_create(cog_resource res, const cog_gfx_sampler_desc *desc);
COG_API COG_THREADSAFE cog_gfx_sampler cog_gfx_sampler_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void            cog_gfx_sampler_destroy(cog_gfx_sampler sampler);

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

COG_API COG_THREADSAFE cog_gfx_atlas   cog_gfx_atlas_create(cog_resource res, const cog_gfx_atlas_desc *desc);
COG_API COG_THREADSAFE cog_gfx_texture cog_gfx_atlas_get_texture(cog_gfx_atlas atlas);   // 2D array, a layer per page; same handle as it grows; destroyed with the atlas, never on its own
COG_API COG_THREADSAFE cog_gfx_atlas   cog_gfx_atlas_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void            cog_gfx_atlas_destroy(cog_gfx_atlas atlas);   // and its sprites

#define COG_GFX_SPRITE_NONE 0u
#define COG_GFX_SPRITE_WRAP (1u << 0)   // repeats seamlessly: its padding is filled from the opposite edges; a 9-slice
                                        // one repeats only its edges and centre, between its corners

// NULL or all zero = defaults: no flags, pivot at the center, no 9-slice
typedef struct cog_gfx_sprite_desc {
    uint32_t   flags;        // COG_GFX_SPRITE_*
    cog_vec2   pivot;        // from the center, in sprite sizes, +Y up: (0, -0.5) = bottom center
    cog_insets nine_slice;   // pixels from each edge that keep their size when stretched, shrunk alike to meet
                             // when drawn smaller than both together; all 0 = none
} cog_gfx_sprite_desc;

// pixels: tightly packed, in the atlas format. Returns at once; the upload follows.
// Placed on the first page with room for it, adding a page when none has; 0 for a sprite larger than a page, and once all 256 pages are full.
// res: a sprite is a resource, managed in an id's handle and unmanaged in one from cog_new_resource_id; its atlas may be another id's.
COG_API COG_THREADSAFE cog_gfx_sprite cog_gfx_atlas_insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                                                             const cog_gfx_sprite_desc *desc);
// file: PNG or JPEG, decoded in the background into an atlas of 8-bit channels (R8, RG8, RGBA8 or BGRA8, sRGB or not),
// its channels kept in order (R, RG or RGBA). Placed once decoded: until then its size is 0 and it reads PENDING.
COG_API COG_THREADSAFE cog_gfx_sprite cog_gfx_atlas_insert_image(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
                                                                   const cog_gfx_sprite_desc *desc);
COG_API COG_THREADSAFE cog_gfx_sprite cog_gfx_sprite_get(const char *id);   // loads on first use; 0 if the id holds another type
// pixels: in the atlas format, of the sprite's size. An update of a sprite not placed yet, its image decoding or its atlas
// loading, is held and applied in order once it is placed, its size checked then.
COG_API COG_THREADSAFE void           cog_gfx_sprite_update(cog_gfx_sprite sprite, cog_bytes pixels);   // same size; refills an unmanaged sprite after device loss
COG_API COG_THREADSAFE void           cog_gfx_sprite_destroy(cog_gfx_sprite sprite);                    // frees its space once its writes have landed

typedef struct cog_gfx_sprite_info {
    cog_gfx_atlas       atlas;
    uint32_t            layer;   // page
    cog_rect            uv;      // 0..1 within the page
    cog_size            size;    // pixels; 0 until an image is decoded
    cog_gfx_sprite_desc desc;
} cog_gfx_sprite_info;
COG_API COG_THREADSAFE cog_gfx_sprite_info cog_gfx_sprite_get_info(cog_gfx_sprite sprite);
COG_API COG_THREADSAFE cog_resource_state  cog_gfx_sprite_get_state(cog_gfx_sprite sprite);   // PENDING while an image decodes or, after device loss, until refilled; FAILED if that fails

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

COG_API COG_THREADSAFE cog_gfx_font  cog_gfx_font_create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc);   // copied
COG_API COG_THREADSAFE cog_gfx_font  cog_gfx_font_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void          cog_gfx_font_destroy(cog_gfx_font font);   // and its atlas
// For the glyphs font lacks, drawn from font's atlas; chains. 0 removes it; one closing a cycle is refused.
// An id's font may be one, loaded or not, giving glyphs while loaded; any other destroyed leaves every chain, its
// own fallback taking its place.
COG_API COG_THREADSAFE void          cog_gfx_font_set_fallback(cog_gfx_font font, cog_gfx_font fallback);
COG_API COG_THREADSAFE cog_gfx_atlas cog_gfx_font_get_atlas(cog_gfx_font font);
COG_API COG_THREADSAFE cog_resource_state cog_gfx_font_get_state(cog_gfx_font font);   // FAILED if the file is not a font it can read
COG_API COG_THREADSAFE void          cog_gfx_font_preload(cog_gfx_font font, const char *text);   // rasterizes its glyphs ahead, in the background, fallbacks' included

typedef enum cog_gfx_text_align {
    COG_GFX_TEXT_ALIGN_LEFT,
    COG_GFX_TEXT_ALIGN_CENTER,
    COG_GFX_TEXT_ALIGN_RIGHT,
} cog_gfx_text_align;

typedef struct cog_gfx_text_style {
    float              size;             // em size, in the caller's units: world units for text entities
    float              max_width;        // wraps at spaces and is the block's width; 0 = only at '\n'
    cog_gfx_text_align align;
    float              line_height;      // times the font's line height; 0 = 1
    float              letter_spacing;   // extra advance of each character, in ems
    cog_vec2           pivot;            // as for sprites: from the block's center, in block sizes, +Y up
    uint32_t           mask;             // a code point laid out for each character, a line break too, as for a
                                         // password, the real ones never looked up; carets and info keep the real
                                         // string; 0 = none
} cog_gfx_text_style;

typedef struct cog_gfx_font_metrics { float ascent, descent, line_height; } cog_gfx_font_metrics;   // in ems: ascent above the baseline and descent below it, both positive; line_height between baselines

typedef struct cog_gfx_text_glyph {
    cog_gfx_sprite sprite;        // 0 for spaces
    cog_rect       rect;          // in the block, in the units of size
    uint32_t       byte_offset;   // of its code point, into the text
} cog_gfx_text_glyph;

COG_API COG_THREADSAFE cog_gfx_font_metrics cog_gfx_font_get_metrics(cog_gfx_font font);
// Glyph by glyph, for code drawing glyphs its own way; carets come from a text's caret calls. Returns the count, at
// most max_glyphs.
COG_API COG_THREADSAFE uint32_t             cog_gfx_font_layout_text(cog_gfx_font font, const char *text,
                                                                     const cog_gfx_text_style *style,
                                                                     cog_gfx_text_glyph *glyphs, uint32_t max_glyphs);

// Laid-out text as a resource, usable without scene: string and style, copied, laid out by font as
// cog_gfx_font_layout_text lays them out, on the main thread before the next render. PENDING while its font's id loads
// and until every glyph it needs, fallbacks' included, is uploaded; READY then. An update keeps the layout before,
// READY, until the new one is whole. FAILED, and logged, once its font has failed or gone.
typedef struct cog_gfx_text { uint64_t id; } cog_gfx_text;   // a resource

COG_API COG_THREADSAFE cog_gfx_text       cog_gfx_text_create(cog_resource res, cog_gfx_font font, const char *string,
                                                              const cog_gfx_text_style *style);
// A NULL string keeps the text's own, as a NULL style keeps its style.
COG_API COG_THREADSAFE void               cog_gfx_text_update(cog_gfx_text text, const char *string,
                                                              const cog_gfx_text_style *style);
COG_API COG_THREADSAFE void               cog_gfx_text_destroy(cog_gfx_text text);
COG_API COG_THREADSAFE cog_resource_state cog_gfx_text_get_state(cog_gfx_text text);

// A text measured, as a sprite's size is the sprite's: at once, on any thread, from the string and style last asked
// for, not from the layout drawn, kept until either changes. Its measures are in the units of its style's size and
// max_width, so a height is lines times line height times size, and 0 while its font loads or once it has failed.
typedef struct cog_gfx_text_info {
    cog_gfx_font       font;
    cog_gfx_text_style style;            // as last asked for
    cog_vec2           size;             // at its style: max_width wide when it wraps
    cog_vec2           unwrapped_size;   // the exact string's, broken only at '\n', whatever max_width
    float              word_width;       // its widest word: the least it wraps to with no word broken
    float              baseline;         // its first baseline, down from its top
    uint64_t           revision;         // moves on each change of its string or style, and on nothing else
    const char        *string;           // UTF-8, as last asked for; valid until its string changes or it is destroyed
} cog_gfx_text_info;
COG_API COG_THREADSAFE cog_gfx_text_info cog_gfx_text_get_info(cog_gfx_text text);   // a string is measured by making a text of it

// Carets, on the layout a text draws, in its units, once READY, and all 0 before: they stand between its characters,
// each a code point with the combining marks (Mn) after it, and at its end. An offset inside a character stands for
// the character's start, and one past the end for the end. A caret is 0 wide, at the pen, as high as its line.
typedef struct cog_gfx_text_line {
    uint32_t first, last;   // its first and last caret places, the last before its line break, before its last space where it wraps, after its last character where it breaks inside a word, or at the text's end
    uint32_t index;         // from 0 at the top
} cog_gfx_text_line;
COG_API COG_THREADSAFE cog_rect          cog_gfx_text_get_caret(cog_gfx_text text, uint32_t byte_offset);
COG_API COG_THREADSAFE uint32_t          cog_gfx_text_get_offset_at(cog_gfx_text text, cog_vec2 point);   // the nearest caret place on the nearest line: its last past its end
COG_API COG_THREADSAFE cog_gfx_text_line cog_gfx_text_get_line(cog_gfx_text text, uint32_t byte_offset);   // the line holding that caret

// An IME's composition shown in place: the text laid out, drawn and answering its caret calls with utf8 inserted at
// byte_offset, an offset inside a character standing for its start and one past the end for the end, while its info,
// string and measures, stays the committed text's. NULL, or "", clears it; an update keeps it.
COG_API COG_THREADSAFE void              cog_gfx_text_set_composition(cog_gfx_text text, uint32_t byte_offset, const char *utf8);

typedef struct cog_gfx_slot { uint32_t group, binding; } cog_gfx_slot;

// wgsl: copied until compiled; the shader keeps only its reflection. Relative includes resolve against the handle's id, the part before '#' for a sub-id, or the file system's root for an unmanaged shader.
// defines: "NAME" (a flag) or "NAME=VALUE" (overrides a #const); WGSL text, not interpreted: "16" and "16u" differ. An empty name or value, or a newline, fails the call.
// Preprocessing and compile errors are logged with file and line, and the shader fails.
COG_API COG_THREADSAFE cog_gfx_shader cog_gfx_shader_create(cog_resource res, const char *wgsl,
                                                              const char *const *defines, uint32_t define_count);
COG_API COG_THREADSAFE cog_gfx_shader cog_gfx_shader_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE cog_resource_state cog_gfx_shader_get_state(cog_gfx_shader shader);   // PENDING while includes load and it compiles, and until there is a device, as before the window opens
COG_API COG_THREADSAFE void           cog_gfx_shader_destroy(cog_gfx_shader shader);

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
    cog_gfx_format        color[4];        // target formats; NONE = unused; at least one, or a depth
    cog_gfx_blend         blend[4];        // an R32U target takes only NONE
    cog_gfx_format        depth;           // NONE = no depth
    cog_gfx_compare       depth_compare;   // DEFAULT = LESS
    bool                  depth_write;
    float                 depth_bias, depth_bias_slope;   // triangles only
    uint32_t              samples;         // 0 = 1; 1 or 4; must match the targets
} cog_gfx_pipeline_desc;

COG_API COG_THREADSAFE cog_gfx_pipeline cog_gfx_pipeline_create(cog_resource res, const cog_gfx_pipeline_desc *desc);
COG_API COG_THREADSAFE cog_gfx_pipeline cog_gfx_pipeline_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE cog_resource_state cog_gfx_pipeline_get_state(cog_gfx_pipeline pipeline);   // PENDING until its shader is ready; FAILED with it
COG_API COG_THREADSAFE void             cog_gfx_pipeline_destroy(cog_gfx_pipeline pipeline);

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

COG_API void cog_gfx_pass_begin(const cog_gfx_pass *pass);   // one at a time: fails while a pass is begun
COG_API void cog_gfx_pass_end(void);                         // fails with no pass begun; a pass the render callback leaves begun ends with it

// One binding: set exactly one of buffer, texture, sampler, data.
typedef struct cog_gfx_bind {
    cog_gfx_buffer  buffer;           // uniform or storage buffer
    uint64_t        offset, size;     // range of buffer; size 0 = to the end
    cog_gfx_texture texture;          // sampled or storage texture
    cog_gfx_sampler sampler;
    cog_bytes       data;             // small uniform data, copied into the frame's uniform memory
} cog_gfx_bind;

typedef enum cog_gfx_index_format { COG_GFX_INDEX_U16, COG_GFX_INDEX_U32 } cog_gfx_index_format;

COG_API void cog_gfx_set_pipeline(cog_gfx_pipeline pipeline);   // one not matching the pass's target formats and samples is refused: in a pass at once, else by each draw
COG_API void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count);
COG_API void cog_gfx_set_index_buffer(cog_gfx_buffer buffer, cog_gfx_index_format format);
COG_API void cog_gfx_set_binding(cog_gfx_slot slot, cog_gfx_bind bind);
COG_API void cog_gfx_set_group(uint32_t group, const cog_gfx_bind *binds, uint32_t count);   // array index = @binding
COG_API void cog_gfx_set_viewport(cog_rect rect);   // pixels from the target's top left, +Y down, inside it; each pass starts with the whole target
COG_API void cog_gfx_set_scissor(cog_rect rect);    // as the viewport; its edges rounded to whole pixels

#ifndef __cplusplus
#define COG_GFX_SET_GROUP(group, ...) \
    cog_gfx_set_group((group), (cog_gfx_bind[]){ __VA_ARGS__ }, \
                      sizeof((cog_gfx_bind[]){ __VA_ARGS__ }) / sizeof(cog_gfx_bind))
#else
#define COG_GFX_SET_GROUP(group, ...) \
    do { \
        const cog_gfx_bind cog_gfx_set_group_binds_[] = { __VA_ARGS__ }; \
        cog_gfx_set_group((group), cog_gfx_set_group_binds_, \
                          sizeof(cog_gfx_set_group_binds_) / sizeof(cog_gfx_bind)); \
    } while (0)
#endif

COG_API void cog_gfx_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t instance_count);
COG_API void cog_gfx_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t instance_count);
COG_API void cog_gfx_draw_indirect(cog_gfx_buffer buffer, uint64_t offset);
COG_API void cog_gfx_draw_indexed_indirect(cog_gfx_buffer buffer, uint64_t offset);

// Compute: outside passes, with the pipeline and bindings set outside passes.
COG_API void cog_gfx_dispatch(uint32_t x, uint32_t y, uint32_t z);
COG_API void cog_gfx_dispatch_indirect(cog_gfx_buffer buffer, uint64_t offset);

typedef struct cog_gfx_readback { uint64_t id; } cog_gfx_readback;

typedef enum cog_gfx_readback_state {
    COG_GFX_READBACK_PENDING, COG_GFX_READBACK_READY, COG_GFX_READBACK_FAILED
} cog_gfx_readback_state;

// Render callback only, outside passes: the region as drawn so far this frame. Elsewhere they return 0.
// Uncompressed color formats and DEPTH32F; not multisampled textures (read the resolve texture). The region lies inside
// its mip (NULL: the whole of mip 0, layer 0). A buffer's offset and size are multiples of 4, the range inside it.
COG_API cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *region);
COG_API cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer buffer, uint64_t offset, uint64_t size);

COG_API COG_THREADSAFE cog_gfx_readback_state cog_gfx_readback_poll(cog_gfx_readback readback);   // FAILED for one pending when the device was lost
COG_API COG_THREADSAFE cog_bytes              cog_gfx_readback_get_data(cog_gfx_readback readback);   // rows tightly packed; valid until closed
COG_API COG_THREADSAFE void                   cog_gfx_readback_close(cog_gfx_readback readback);  // frees the data, or abandons a pending read

typedef struct cog_sound { uint64_t id; } cog_sound;   // a resource: audio data
typedef struct cog_voice { uint64_t id; } cog_voice;   // one instance of a sound, playing or kept to play
typedef struct cog_bus   { uint64_t id; } cog_bus;     // a mixing group; 0 = master

// Sounds. data: an encoded file (Ogg Vorbis, MP3 or WAV), copied.
// stream: keep it compressed and decode while playing (music); otherwise decode once up front (effects).
COG_API COG_THREADSAFE cog_sound cog_sound_create(cog_resource res, cog_bytes data, bool stream);
COG_API COG_THREADSAFE float     cog_sound_get_duration(cog_sound sound); // seconds; 0 until it reads READY
COG_API COG_THREADSAFE cog_resource_state cog_sound_get_state(cog_sound sound);   // PENDING until decoded, or opened if streamed; FAILED if not
COG_API COG_THREADSAFE cog_sound cog_sound_get(const char *id);          // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void      cog_sound_destroy(cog_sound sound);      // stops its voices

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

COG_API COG_THREADSAFE cog_voice cog_sound_play(cog_sound sound, const cog_voice_desc *desc);   // desc may be NULL; a voice of a sound still loading starts once it is ready; 0 if the sound failed or the bus is destroyed
COG_API COG_THREADSAFE cog_voice cog_voice_create(cog_sound sound, const cog_voice_desc *desc);   // as cog_sound_play, but silent until played; it stays when its sound ends, until destroyed
COG_API COG_THREADSAFE void      cog_voice_play(cog_voice voice);      // from the start, at its volume, also while playing, cutting what it played; its pitch, pan, position and pause kept
COG_API COG_THREADSAFE void      cog_voice_destroy(cog_voice voice);   // stops it at once; its handle goes stale
COG_API COG_THREADSAFE void      cog_voice_stop(cog_voice voice, float fade_seconds);   // fades to silence, then ends it, a created one ready to play again; at once if paused or not yet started
COG_API COG_THREADSAFE void      cog_voice_set_volume(cog_voice voice, float volume, float fade_seconds);   // fades from the volume now; ignored while a stop fades
COG_API COG_THREADSAFE void      cog_voice_set_pitch(cog_voice voice, float pitch);   // more than 0: 2 is an octave up, in half the time
COG_API COG_THREADSAFE void      cog_voice_set_pan(cog_voice voice, float pan);
COG_API COG_THREADSAFE void      cog_voice_set_position(cog_voice voice, cog_vec3 position);   // a spatial voice's; never its pitch: no doppler
COG_API COG_THREADSAFE void      cog_voice_set_paused(cog_voice voice, bool paused);   // silent, holding its place and its fade
COG_API COG_THREADSAFE bool      cog_voice_is_playing(cog_voice voice);   // from its play until it ends, paused or not

// Buses: a tree under the master bus
COG_API COG_THREADSAFE cog_bus cog_bus_create(cog_bus parent);   // 0 = under master; 0 if parent is destroyed
COG_API COG_THREADSAFE void    cog_bus_destroy(cog_bus bus);     // stops its voices; child buses move to its parent; 0, the master, stays
COG_API COG_THREADSAFE void    cog_bus_set_volume(cog_bus bus, float volume, float fade_seconds);   // 0 = master; a voice plays at its volume times its buses'
COG_API COG_THREADSAFE void    cog_bus_set_paused(cog_bus bus, bool paused);   // holds every voice and bus under it; their own pauses stay

// Listener for spatial voices, facing -Z with +Y up as a camera does; usually the camera
COG_API COG_THREADSAFE void cog_set_listener(cog_vec3 position, cog_quat orientation);

typedef struct cog_world          { uint64_t id; } cog_world;
typedef struct cog_entity         { uint32_t index, generation; } cog_entity;   // {0} = none
typedef uint32_t                  cog_component;   // dense, in registration order; 0 = none
typedef struct cog_query          { uint64_t id; } cog_query;
typedef struct cog_command_buffer { uint64_t id; } cog_command_buffer;

// Worlds
COG_API cog_world cog_world_create(void);
COG_API void      cog_world_destroy(cog_world world);   // and everything it holds; its queries and command buffers go stale;
                                                        // a scene over it, which it leaves, is destroyed first
COG_API void      cog_world_shrink(cog_world world);    // frees the pooled chunks and the empty tables, moving nothing live

// Entities: an id of another world, or a stale one, is never alive, nor one a command buffer reserved until a drain
// applies its creation
COG_API bool cog_entity_is_alive(cog_world world, cog_entity entity);

// Components, registered once per process, so any world may hold any of them; registering is not thread-safe.
// name: unique, copied, for logs, tools and saves; size: bytes, 0 for a tag, at most what a chunk holds beside its
// ids. Columns start 64 bytes aligned, so no alignment is given. 0 if the name is NULL, empty or taken, or the size
// does not fit.
COG_API cog_component cog_component_register(const char *name, uint32_t size);
COG_API bool          cog_component_info(cog_component component, const char **name, uint32_t *size);   // false for 0 or an id not registered; either pointer may be NULL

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

COG_API cog_query cog_query_create(cog_world world, const cog_term *terms, uint32_t count);   // terms copied; 0 for a component not registered, or a REMOVED term's query whose terms but excluded ones do not fit a chunk's row
COG_API void      cog_query_destroy(cog_query query);

#define COG_NO_COLUMN UINT32_MAX   // a term's offset where the chunk's table lacks it, or excludes it

// A chunk of rows: the entity ids' column, then each term's, at offsets from base fixed per table. A term's stride is
// its component's size; a tag's column has size 0, at offset 0.
typedef struct cog_chunk {
    void           *base;        // the chunk's block
    uint32_t        count;       // rows 0..count-1, all live
    const uint32_t *offsets;     // from base: the ids' column, then each term's in order; COG_NO_COLUMN where it has none
    uint8_t         unchanged;   // set by the game before its next world call: the chunk is not stamped
} cog_chunk;

// Every matching chunk that holds rows, in one call, in no promised order; stamps them in each term without
// COG_TERM_READONLY. A query of a COG_TERM_REMOVED term hands out instead the rows that lost its component since its
// previous call, or any of its components with several, from a buffer of its own, stamping nothing; one never called
// grows without bound. The array and what it points to stay valid until the world's next drain or scene update, this
// query's next call, or the query's or world's destruction.
COG_API cog_chunk *cog_query_chunks(cog_query query, uint32_t *count);
static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term);   // the term's column; NULL for COG_NO_COLUMN

// One entity's component: a pointer into its chunk, valid as a query's, or NULL for a stale entity or one without it
COG_API const void *cog_entity_read(cog_world world, cog_entity entity, cog_component component);
COG_API void       *cog_entity_write(cog_world world, cog_entity entity, cog_component component);   // stamps as a term would

// Command buffers: every structural change, recorded by one thread at a time and applied by a drain, in submission
// order, each in its recording order. Every command takes arrays; a command on an entity no longer alive is dropped.
COG_API COG_THREADSAFE cog_command_buffer cog_world_get_command_buffer(cog_world world);   // from the world's pool
COG_API COG_THREADSAFE void               cog_command_buffer_discard(cog_command_buffer buffer);   // unapplied; its reserved ids come free
// count entities, each with every component given. values[i]: count values of components[i], packed at its size;
// NULL, or values NULL, = zeroed. entities: given count real ids at once, alive once drained; may be NULL. Refused,
// entities {0}, for a component not registered or given twice, or a row of them more than a chunk holds beside its id.
COG_API void cog_command_buffer_create_entities(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                                const void *const *values, uint32_t component_count, cog_entity *entities);
COG_API void cog_command_buffer_destroy_entities(cog_command_buffer buffer, const cog_entity *entities, uint32_t count);   // rows only; a node's children become roots
// values: count values packed at the component's size; NULL = zeroed. Each touches only what it names: adding a
// component an entity has, or removing or setting one it lacks, does nothing; set_or_add sets it where the entity has
// it and adds it where it lacks it. An addition making a row more than a chunk holds beside its id is left undone,
// failing the drain.
COG_API void cog_command_buffer_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
COG_API void cog_command_buffer_remove(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component);
COG_API void cog_command_buffer_set(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
COG_API void cog_command_buffer_set_or_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
COG_API COG_THREADSAFE void cog_world_submit(cog_world world, cog_command_buffer buffer);   // queues it for the next drain
COG_API uint32_t            cog_world_drain_buffers(cog_world world);   // applies every queued buffer; the number of commands dropped, one per entity

typedef struct cog_scene { uint64_t id; } cog_scene;

typedef struct cog_mesh     { uint64_t id; } cog_mesh;       // a resource
typedef struct cog_material { uint64_t id; } cog_material;   // a resource
typedef struct cog_animation { uint64_t id; } cog_animation;  // a resource

// Scenes
// One scene per world; 0 for a world that has one. The world knows nothing of it: whoever creates it destroys it,
// before its world. Once its world is gone, every call on it but cog_scene_destroy does nothing and logs.
COG_API cog_scene cog_scene_create(cog_world world);
COG_API void      cog_scene_destroy(cog_scene scene);   // leaves its world's entities
// The frame's CPU work: advances the clock by the real time since the previous update, or since the scene was made
// for its first, times the time scale, moves sound emitters and the listener, and derives what drawing reads; a
// structural point of the world, through scene's own buffer, but never drains the game's queue. The frame's first draw
// does the GPU work, drawing what the last update left.
COG_API void      cog_scene_update(cog_scene scene);
// One entity's world transform now: its local transform and its ancestors', one lacking cog_transform counting as
// none, composed at a cost of its depth, writing nothing, so it is what the next update derives. The identity for a
// stale entity.
COG_API cog_mat4  cog_entity_world_transform(cog_world world, cog_entity entity);
COG_API void      cog_scene_set_time_scale(cog_scene scene, float scale);      // 0 = paused; default 1
COG_API double    cog_scene_get_time(cog_scene scene);                         // seconds; advanced by cog_scene_update
COG_API void      cog_scene_set_ambient_light(cog_scene scene, cog_vec3 color); // linear RGB; default black
// Audio's one listener follows entity, at each update of scene, to its world position and rotation, over what
// cog_set_listener gave: taken from whichever scene had it; {0} gives up scene's, if scene has it. Logs for an entity
// not alive in scene's world. A listener entity destroyed, or a scene not updated, leaves the listener where it was.
COG_API void      cog_scene_set_listener(cog_scene scene, cog_entity entity);

// Meshes. Vertex attribute i is read in the shader as @location(i); location 0 is the position.
typedef struct cog_mesh_layout {
    uint8_t formats[16];   // cog_gfx_vertex_format per location; NONE = location unused
} cog_mesh_layout;

// vertices: one interleaved buffer, attributes in location order, each aligned to its size up to 4 bytes,
// stride rounded up to 4. indices: uint32 triangle list, stored as 16-bit when they fit; empty = not indexed.
COG_API COG_THREADSAFE cog_mesh cog_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices);
COG_API COG_THREADSAFE void     cog_mesh_update(cog_mesh mesh, cog_bytes vertices, cog_bytes indices);   // same layout; sizes may change; drawn once uploaded
COG_API COG_THREADSAFE cog_box  cog_mesh_get_bounds(cog_mesh mesh);   // from the positions
COG_API COG_THREADSAFE cog_mesh cog_mesh_get(const char *id);        // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void     cog_mesh_destroy(cog_mesh mesh);

// e.g. position, normal, uv, color:
//   cog_mesh_create(res, (cog_mesh_layout){{ COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_SNORM16X4,
//                COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_UNORM8X4 }}, vertices, indices);

// Materials: a shader following the scene shader contract, its render state and its bindings.
// Built-in shaders are shader resources with reserved ids: "cog:shaders/unlit", "cog:shaders/lit" (metallic-roughness), "cog:shaders/sprite",
// "cog:shaders/text".
// They read vertex attributes at these locations, any float, unorm or snorm format, and adapt to the ones a mesh has:
//   0 position, 1 normal, 2 UV, 3 tangent, 4 color, 5 joints, 6 weights.
// Each set of them is a variant compiled in the background the first time a mesh with that set is drawn with the shader,
// so such a mesh draws a few frames after its material reads READY, once its variant is ready.
typedef struct cog_material_desc {
    cog_gfx_shader  shader;
    cog_gfx_blend   blend;           // NONE = opaque; opaque draws front to back, the rest back to front
    cog_gfx_cull    cull;
    cog_gfx_compare depth_compare;   // DEFAULT = LESS; ALWAYS = no depth test
    bool            no_depth_write;  // writing depth, a blended entity hides those drawn after it at its depth; sprites and text write none
    cog_component   instance_component;   // its bytes on each entity drawn are its instance data, zeros for one lacking
                                          // it; laid out as the shader's instance struct; 0 = none; one not
                                          // registered, or of size 0, refuses the desc
} cog_material_desc;

COG_API COG_THREADSAFE cog_material cog_material_create(cog_resource res, const cog_material_desc *desc);
// Any binding the shader declares in group 1, by name: uniform data, texture, sampler or storage buffer. Setting a
// name again replaces it; name and data are copied. Resolved once the shader is ready; a name the shader does not
// declare is logged then.
COG_API COG_THREADSAFE void         cog_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind);
COG_API COG_THREADSAFE cog_material cog_material_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void         cog_material_destroy(cog_material material);

// Scene shader contract (WGSL):
//   @group(0) @binding(0) var<uniform> scene: CogScene;           // view, projection, camera position, scene time,
//                                                                 // ambient light, light count
//   @group(0) @binding(1) var<storage> indices: array<u32>;       // the draw's: each instance's slot in the mirror
//   @group(0) @binding(2) var<storage> instances: array<T>;       // the mirror, by slot: the material's instance
//                                                                 // component; declared by the shader, with its
//                                                                 // own T, of the component's size
//   @group(0) @binding(3) var<storage> lights: array<CogLight>;   // lights visible to the pass's view, with their layers
//   @group(0) @binding(4) var<storage> animation_data: array<u32>; // every animation's data
//   @group(0) @binding(5) var<storage> world_transforms: array<mat4x4f>; // the mirror, by slot: world transforms;
//   @group(0) @binding(6) var<storage> entities: array<CogEntity>; // each entity's clip, its corners in its local
//                                                                 // space, what it plays, animation and previous
//                                                                 // animation: data offset, start, speed, duration
//                                                                 // (0 = none), loop; fade start and length, and its
//                                                                 // layers;
//   @group(0) @binding(7) var<storage> sprites: array<CogSprite>; // the mirror, by slot: cog_sprite_data, declared
//                                                                 // by #include cog:wgsl/sprite; or, sharing it,
//   @group(0) @binding(7) var<storage> texts: array<CogText>;     // cog_text_data, declared by #include cog:wgsl/text
//   @group(1) ...                                                 // the material's bindings
//   @group(2) ...                                                 // the render pipeline's bindings, e.g. shadow maps
//   @group(3) @binding(0) var cog_atlas: texture_2d_array<f32>;   // the batch's atlas, of its sprites or its texts'
//   @group(3) @binding(1) var cog_atlas_sampler: sampler;         // font, set by scene for each batch; declared by
//                                                                 // cog:wgsl/sprite and by cog:wgsl/text
//   Pass <name> uses entry points vs_<name> and fs_<name>; without fs_<name> it draws depth only. A material
//   without vs_<name> is skipped in that pass. Index instances with @builtin(instance_index), and find an
//   instance's data in the mirror through the helpers, which follow the draw's indices.
//   #include cog:wgsl/scene declares group 0 except instances, the helpers cog_slot(instance), the instance's
//   slot, read as instances[cog_slot(instance)], cog_world(instance), cog_layers(instance) and
//   cog_animations(instance), and three functions: cog_animation_time(animation), the seconds into an animation
//   as cog_animation_get_time gives them, cog_animation_fade(playing), from 0 to 1, to mix from the previous
//   animation to the current one by, and cog_clip(instance, position), which discards a fragment whose position
//   in the entity's local space lies outside its cog_clip, called in the fragment stage after anything taking
//   derivatives. The built-in sprite and text shaders clip, and cog:wgsl/sprite's cog_sprite_sample does.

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

// Picking and anchoring. Target pixels span the whole target: (0, 0) at its top left, +Y down, as mouse positions.
// Both use the size of the camera's target at its last render; before its first, they return false and give zeros.
// The camera's world transform is its entity's now, composed as cog_entity_world_transform composes it. Camera {0} gives
// false and zeros silently; an entity without a camera in the scene's world, a stale one included, also sets the last
// error.
// true if the pixel is inside the camera's viewport; ray is given either way, extended past the viewport's edge,
// from the near plane.
COG_API bool cog_camera_get_ray(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray);
// true if the camera shows the position: inside its viewport, between near and far. pixel is given either way;
// for a position behind a perspective camera, mirrored back onto its side, for off-screen markers.
COG_API bool cog_camera_get_target_pixel(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel);

// Animations: data on the GPU plus a duration; the material's shader interprets the data, from the time
// since the animation started. Nothing changes on the CPU while one plays.
COG_API COG_THREADSAFE cog_animation cog_animation_create(cog_resource res, cog_bytes data, float duration);   // any format the shader reads; kept in CPU memory
// Built-in formats, read by the built-in shaders. Skeletal: designed with the glTF loader.
// Flipbook: frames are sprites of one atlas, played on an entity whose cog_sprite shows a sprite of that atlas:
//   cog_sprite {frames[0], {0, 0}, white} on the entity, then cog_animation_play(scene, entity, run, true, 0);
// While it plays, the sprite shader takes page, UV, size and pivot from the current frame; color and 9-slice still
// come from its cog_sprite, and a custom material's fields from its instance component. Size {0, 0} = each frame's
// pixel size. Flipbooks cut: fade_seconds is ignored. Culling uses the largest frame. The frame at a point in game
// logic: cog_animation_get_flipbook_frame(run, cog_animation_get_time(scene, entity)).
// durations: seconds per frame; NULL = 1 / fps for every frame. Returns at once and waits for frames not placed yet,
// decoding or their id loading; one that fails, or frames then found in several atlases, fail the animation, logged
// with no last error. Until it is ready, cog_animation_get_flipbook_frame gives 0.
COG_API COG_THREADSAFE cog_animation cog_animation_create_flipbook(cog_resource res, const cog_gfx_sprite *frames, uint32_t count,
                                                                     const float *durations, float fps);
COG_API COG_THREADSAFE uint32_t      cog_animation_get_flipbook_frame(cog_animation animation, float time);   // frame index at time seconds in; past the end = the last
COG_API COG_THREADSAFE cog_animation cog_animation_get(const char *id);   // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void          cog_animation_destroy(cog_animation animation);

// Lights: entities carrying cog_light. The world transform cog_scene_update derives places it, so its entity needs
// cog_transform; directional and spot lights shine down its -Z axis.
// A light only describes itself; how it is shaded and whether it casts shadows is up to the render pipeline.
// Its entity not shown, hidden or under a hidden node, switches it off at the next update: it gives no light and is
// listed by no camera.
typedef enum cog_light_type { COG_LIGHT_DIRECTIONAL, COG_LIGHT_POINT, COG_LIGHT_SPOT } cog_light_type;

typedef struct cog_light {
    cog_light_type type;
    cog_vec3 color;           // linear RGB; all zero = default white
    float    intensity;       // multiplier; 0 = default 1
    float    range;           // point, spot: no light beyond this distance; 0 = default 10
    float    inner_angle;     // spot: full light inside this half-angle, radians; 0 = default 30 degrees
    float    outer_angle;     // spot: no light outside this half-angle; 0 = default 45 degrees
    bool     cast_shadows;    // a request; pipelines without shadows ignore it
    uint32_t layers;          // lights entities whose layers share a bit; 0 = default 1
} cog_light;

// Scene's components' ids, which scene registers at the first cog_scene_create in the process, after any the game
// registered before it, then its own private ones; 0 before it:
COG_API cog_component cog_transform_component(void);         // holds a cog_transform
COG_API cog_component cog_node_component(void);              // holds a cog_node
COG_API cog_component cog_visibility_component(void);        // holds a cog_visibility
COG_API cog_component cog_draw_order_component(void);        // holds a cog_draw_order
COG_API cog_component cog_mesh_component(void);              // holds a bare cog_mesh
COG_API cog_component cog_material_component(void);          // holds a bare cog_material
COG_API cog_component cog_camera_component(void);            // holds a cog_camera
COG_API cog_component cog_light_component(void);             // holds a cog_light
COG_API cog_component cog_sprite_component(void);            // holds a cog_sprite
COG_API cog_component cog_text_component(void);              // holds a cog_text
COG_API cog_component cog_sound_emitter_component(void);     // holds a cog_sound_emitter
COG_API cog_component cog_animation_state_component(void);   // holds a cog_animation_state
COG_API cog_component cog_world_transform_component(void);   // holds a cog_world_transform
COG_API cog_component cog_bounds_component(void);            // holds a cog_bounds
COG_API cog_component cog_sprite_data_component(void);       // holds a cog_sprite_data
COG_API cog_component cog_text_data_component(void);         // holds a cog_text_data
COG_API cog_component cog_clip_component(void);              // holds a cog_clip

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

// Each update moves its voice to its entity's world position, visible or not, playing or not; on an entity without
// cog_transform the voice stays where it is. Nothing removes it, and removing it or destroying its entity leaves its
// voice playing, for the game to stop or destroy.
typedef struct cog_sound_emitter {
    cog_voice voice;   // follows the entity
} cog_sound_emitter;

// What an entity plays, written through the animation calls, laid out as WGSL reads it: a track as
// struct { animation: vec2u, start: f32, speed: f32, loop: u32 }, the handle's low half first.
typedef struct cog_animation_track {
    cog_animation animation;   // 0 = none
    float         start;       // the scene time times speed at which its time was 0
    float         speed;       // 1 by default, kept for the animations played next
    uint32_t      loop;        // nonzero wraps it at its duration
} cog_animation_track;

typedef struct cog_animation_state {
    cog_animation_track current, previous;    // previous: what current fades from
    float               fade_start, fade_length;   // scene seconds; fade_length 0 = a cut
} cog_animation_state;

// A sprite drawn at the entity. On a change, cog_scene_update gives the entity the quad mesh, scene's sprite material
// unless it has a material of its own, which stays, and cog_sprite_data; on its removal, it takes them away, a material
// of its own staying. Whatever its material, scene binds the sprite's atlas in group 3. A sprite not placed yet,
// decoding or its id loading, leaves the entity no mesh until the first update after it is placed. A 9-slice sprite
// stretches to its size, its borders at their pixel size, shrunk alike to meet where the size is less than both
// together; a COG_GFX_SPRITE_WRAP one repeats at its pixel size, only its edges and centre between its corners when it
// is 9-slice too; others scale. The pivot, from the sprite's desc, is where the entity is. A mesh the game sets holds
// until a change of cog_sprite changes what it shows.
typedef struct cog_sprite {
    cog_gfx_sprite sprite;
    cog_vec2       size;    // world units; {0, 0} = the sprite's pixel size
    cog_color      color;   // multiplies the sprite: white shows it as it is, and {0} shows nothing
} cog_sprite;

// A text drawn at the entity: gfx's laid-out text, which any number of entities may show, in a colour and an outline of
// the entity's own. On a change, cog_scene_update gives the entity the text's glyph mesh, which the scene keeps one of
// per text and shares between every entity showing it, scene's text material unless it has a material of its own, which
// stays, and cog_text_data; on its removal, it takes them away, a material of its own staying. Whatever its material,
// scene binds the font's atlas in group 3. A text not yet whole, its glyphs rasterizing or its font's id loading,
// leaves the entity no mesh until the first update after it is, and an update of the text keeps the glyphs drawn before
// until the new layout is whole. The text's pivot places its block around the entity. A mesh the game sets holds until
// a change of cog_text changes what it shows. An entity shows a sprite or a text, not both: their data share group 0's
// binding 7.
typedef struct cog_text {
    cog_gfx_text text;
    cog_color    color;           // multiplies the text: white shows it as it is
    cog_color    outline_color;
    float        outline_width;   // SDF fonts only: ems, clamped to the font's max_outline; 0 = none
} cog_text;

// The tree, which the scene over a world keeps: a node is an entity carrying cog_node, plain links the game writes only
// through the cog_node_* calls, which run on the game thread, act at once, and are not thread-safe; on a world with no
// scene over it they do nothing and log. A buffer creates or gives a node with its parent alone filled; once drained,
// it is linked last under that parent, in the order of the ids' generations, which is the order of recording, but for
// an entity given cog_node by an add: it keeps its older generation, going ahead of the nodes created in the same
// drain, and cog_node_set_parent_after reorders it. A node a buffer destroys, or strips of cog_node, leaves its
// siblings, and its children become roots in order. Overwriting an existing node's cog_node, by set, set_or_add or a
// pointer, is the game's error. A parent that is no node, or the node or below it, leaves a node a buffer gave a root,
// and logs.
typedef struct cog_node {
    cog_entity parent;                       // {0} for a root
    cog_entity first_child, last_child;
    cog_entity prev_sibling, next_sibling;   // among the roots, for a root
} cog_node;

// Both apply at once, rewriting links, not rows, stamp cog_node where links change, and keep the node's local
// transform. Each does nothing, and logs, for a node or parent that is no node, a parent that is the node or below it,
// or an after that is not parent's child.
COG_API void cog_node_set_parent(cog_world world, cog_entity node, cog_entity parent);   // last under parent; {0} = a root
COG_API void cog_node_set_parent_after(cog_world world, cog_entity node, cog_entity parent, cog_entity after);   // just after parent's child after; first for {0}
// Records into buffer the destruction of node's whole subtree, children first, as the tree stands at the call; logs
// for an entity that is no node
COG_API void cog_node_destroy_subtree(cog_world world, cog_command_buffer buffer, cog_entity node);
// The node's links; {0} for none, and for an entity that is no node
COG_API cog_entity cog_node_get_parent(cog_world world, cog_entity node);
COG_API cog_entity cog_node_get_first_child(cog_world world, cog_entity node);
COG_API cog_entity cog_node_get_last_child(cog_world world, cog_entity node);
COG_API cog_entity cog_node_get_next_sibling(cog_world world, cog_entity node);
COG_API cog_entity cog_node_get_prev_sibling(cog_world world, cog_entity node);
// The tree's roots, in order; {0} if none
COG_API cog_entity cog_world_first_root(cog_world world);
COG_API cog_entity cog_world_last_root(cog_world world);

// Derived by cog_scene_update below what changed, which the game reads but never writes: cog_world_transform on each
// entity carrying cog_transform, and cog_bounds on each of those whose mesh is ready. Each is stamped only where its
// value changed.
typedef struct cog_world_transform {
    cog_mat4 matrix;
    bool     shown;   // visible, and every node above it visible
} cog_world_transform;

typedef struct cog_bounds {
    cog_box box;   // its mesh's bounds under its world transform
} cog_bounds;

// A sprite's CogSprite in "cog:wgsl/sprite", which the sprite shader reads, on each entity carrying cog_sprite whose
// sprite is placed.
typedef struct cog_sprite_data {
    cog_rect   uv;           // its place on its page, 0..1
    cog_insets nine_slice;   // pixels
    cog_vec2   size;         // world units
    cog_vec2   pivot;        // from its centre, in sprite sizes, +Y up
    uint32_t   page;         // the layer of its atlas's texture
    uint32_t   flags;        // COG_GFX_SPRITE_*; bit 31: size is the sprite's pixel size, and a flipbook's frames' own
    cog_color  color;
    uint32_t   reserved;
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
COG_STATIC_ASSERT(sizeof(cog_mesh) == 8 && sizeof(cog_material) == 8, "cog_mesh's and cog_material's handles");
COG_STATIC_ASSERT(sizeof(cog_sound_emitter) == 8, "cog_sound_emitter's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_track) == 24 && offsetof(cog_animation_track, start) == 8 &&
                  offsetof(cog_animation_track, loop) == 16, "cog_animation_track's layout");
COG_STATIC_ASSERT(sizeof(cog_animation_state) == 56 && offsetof(cog_animation_state, previous) == 24 &&
                  offsetof(cog_animation_state, fade_start) == 48, "cog_animation_state's layout");
COG_STATIC_ASSERT(sizeof(cog_world_transform) == 68 && offsetof(cog_world_transform, shown) == 64,
                  "cog_world_transform's layout");
COG_STATIC_ASSERT(sizeof(cog_bounds) == 24, "cog_bounds' layout");
COG_STATIC_ASSERT(sizeof(cog_sprite) == 24 && offsetof(cog_sprite, size) == 8 && offsetof(cog_sprite, color) == 16,
                  "cog_sprite's layout");
COG_STATIC_ASSERT(sizeof(cog_sprite_data) == 64 && offsetof(cog_sprite_data, nine_slice) == 16 &&
                  offsetof(cog_sprite_data, size) == 32 && offsetof(cog_sprite_data, pivot) == 40 &&
                  offsetof(cog_sprite_data, page) == 48 && offsetof(cog_sprite_data, flags) == 52 &&
                  offsetof(cog_sprite_data, color) == 56, "cog_sprite_data's layout");
COG_STATIC_ASSERT(sizeof(cog_text) == 24 && offsetof(cog_text, color) == 8 && offsetof(cog_text, outline_color) == 12 &&
                  offsetof(cog_text, outline_width) == 16, "cog_text's layout");
COG_STATIC_ASSERT(sizeof(cog_text_data) == 64 && offsetof(cog_text_data, outline_color) == 16 &&
                  offsetof(cog_text_data, outline_width) == 32 && offsetof(cog_text_data, rendering) == 40,
                  "cog_text_data's layout");

// Animation on entities: each call takes the entity's scene, whose clock it plays by, and writes its
// cog_animation_state at once, adding it where the entity has none, which moves the entity's row as a drain does,
// so a walk's pointers into its chunks are not valid after. Nothing for scene 0 or an entity not alive in its world.
// Starts at the scene's time; fades from what the entity played over fade_seconds: 0, or from nothing, is a cut
COG_API void  cog_animation_play(cog_scene scene, cog_entity entity, cog_animation animation, bool loop, float fade_seconds);
// Default 1; continues from the current point; kept for the animations played next; 0 holds, < 0 reverses
COG_API void  cog_animation_set_speed(cog_scene scene, cog_entity entity, float speed);
COG_API void  cog_animation_stop(cog_scene scene, cog_entity entity);   // time 0; shaders see none
// Seconds into the animation, looped, or held at its duration; computed on the CPU; 0 while it is not ready
COG_API float cog_animation_get_time(cog_scene scene, cog_entity entity);

// Render pipelines: main thread, inside the render callback. A pipeline is a function that draws passes.
// Built-in pipelines; a game's own pipeline is its own function made of the calls below.
COG_API void cog_scene_render_forward(cog_scene scene, cog_gfx_texture target);
// Forward pipeline: one "color" pass per camera, in order; no group 2. Shadows come later (see the roadmap).

typedef struct cog_scene_pass {
    const char     *name;              // entry points vs_<name> and fs_<name>
    cog_entity      camera;            // view, projection, viewport and layers from this camera entity
    cog_mat4        view, projection;  // used when camera is {0}, e.g. a light's shadow view
    uint32_t        layers;            // used when camera is {0}; 0 = default 1
    cog_gfx_pass    targets;           // color and depth attachments; a clear covers the whole target, not the viewport
    cog_gfx_bind    bindings[8];       // group 2, array index = @binding
    uint32_t        binding_count;     // at most 8
} cog_scene_pass;

// Culls, sorts and batches the visible entities, then draws them in one gfx pass, each material through its pipeline for
// the pass's name, the mesh's layout and the targets' formats, made once. A NULL pass or name, more than 8 bindings or
// a camera entity without a camera in the scene's world, a stale one included, does nothing and sets the last error.
COG_API void                   cog_scene_draw(cog_scene scene, const cog_scene_pass *pass);
COG_API const cog_entity      *cog_scene_get_cameras(cog_scene scene, uint32_t *count);   // the camera entities, by order, then entity index; valid until the next update
// The lights the last update found camera's view reaching, in no particular order; valid until the next update. A camera
// entity without a camera, a stale one included, gives NULL and 0 and sets the last error.
COG_API const cog_entity      *cog_scene_get_visible_lights(cog_scene scene, cog_entity camera, uint32_t *count);
// Debug shapes for one camera, with "cog:shaders/debug"; cog_scene_render_forward draws them last in each color pass.
// Draws in a gfx pass of its own over what pass's targets hold, so call it after the pass's cog_scene_draw, outside a gfx pass.
COG_API void                   cog_scene_draw_debug(cog_scene scene, const cog_scene_pass *pass);

// Picking: nearest first; tests the ray against cog_bounds as the last cog_scene_update left them, on the entities it
// derived shown whose layers share a bit with layers, one without cog_visibility on layer 1: an entity moved since is
// hit where it was. Bounds only, not triangles. The ray never enters bounds holding its origin, so they are not hit,
// and a mesh not ready at the last update gave no bounds.
typedef struct cog_scene_hit {
    cog_entity entity;
    float      distance;   // along the ray
    cog_vec3   position;   // world position where the ray enters the bounds
} cog_scene_hit;

COG_API bool     cog_scene_raycast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit);   // false if nothing hit
COG_API uint32_t cog_scene_raycast_all(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max);

// Debug drawing: immediate shapes, collected during update and drawn by the following renders over the scene.
// Thread-safe, so jobs can draw too. Cleared when the next update starts; seconds > 0 keeps a shape that long.
// Depth-tested, with hidden parts drawn faint. Text uses "cog:fonts/default" at 16 pixels per em times the window's scale,
// whatever its distance, its top left at its target pixel and its lines broken at '\n'; it is copied at the call.
// Drawn by cameras whose layers share a bit with the scene's debug layers; default all.
COG_API COG_THREADSAFE void cog_scene_debug_line(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds);
COG_API COG_THREADSAFE void cog_scene_debug_box(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds);   // wireframe
COG_API COG_THREADSAFE void cog_scene_debug_sphere(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds);   // wireframe
COG_API COG_THREADSAFE void cog_scene_debug_text(cog_scene scene, cog_vec3 position, const char *text, cog_color color, float seconds);   // faces the camera, its top left where position appears
COG_API COG_THREADSAFE void cog_scene_debug_text_2d(cog_scene scene, cog_vec2 target_pixel, const char *text, cog_color color, float seconds);   // overlay; the pixel spans the whole target, whatever the viewport
COG_API void                cog_scene_set_debug_layers(cog_scene scene, uint32_t layers);

typedef struct cog_ui { uint64_t id; } cog_ui;

// One ui object over a scene, one per scene; {0} for a scene that cannot be used or has one already. The scene knows
// nothing of it: whoever creates it destroys it, before its scene. Destroying it leaves the entities as they are.
COG_API cog_ui cog_ui_create(cog_scene scene);
COG_API void   cog_ui_destroy(cog_ui ui);
// An update with UI: cog_ui_input, which takes the update's input against the last layout; the game, which reacts,
// writes its elements and drains its buffers; cog_ui_update, which lays the tree out and derives; cog_scene_update.
// Neither drains the game's buffers. cog_ui_update may run twice in an update.
COG_API void   cog_ui_input(cog_ui ui);
COG_API void   cog_ui_update(cog_ui ui);

// ui's components' ids, which ui registers at the first cog_ui_create in the process; 0 before it:
COG_API cog_component cog_ui_element_component(void);   // holds a cog_ui_element
COG_API cog_component cog_ui_box_component(void);       // holds a cog_ui_box
COG_API cog_component cog_ui_state_component(void);     // holds a cog_ui_state
COG_API cog_component cog_ui_looks_component(void);     // holds a cog_ui_looks
COG_API cog_component cog_ui_neighbours_component(void); // holds a cog_ui_neighbours
COG_API cog_component cog_ui_scroll_component(void);    // holds a cog_ui_scroll
COG_API cog_component cog_ui_field_component(void);      // holds a cog_ui_field
COG_API cog_component cog_ui_selection_component(void);  // holds a cog_ui_selection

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

// Derived by cog_ui_update, which the game reads but never writes: an element's box in its root's space, +Y down from
// the top left of its root's area, under an orthographic camera its viewport's, and its content box, inside its
// padding. Stamped only where it changed; removing cog_ui_element takes it away. ui also writes the position alone of
// each element's cog_transform, adding one where it has none, turned over to +Y up: its box's top left, or where its
// sprite's or text's pivot lies where it shows one; scale and rotation stay the game's, and removing cog_ui_element
// leaves the transform.
typedef struct cog_ui_box {
    cog_rect rect;
    cog_rect content;
} cog_ui_box;

// Derived by cog_ui_update, which the game reads but never writes: the element's own COG_UI_FOCUSED, _HOVERED,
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
// On a scroll area, an element with COG_UI_SCROLL_X or _SCROLL_Y, added by cog_ui_update as cog_ui_box is: how far its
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
    COG_UI_DISMISS,        // cancel, or cog_ui_dismiss, reaching it, the innermost focus keeper, not disabled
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

// This update's interactions, as cog_ui_input found them, in the order they happened; valid until the next
// cog_ui_input. Each press and release is tested where it happened against the last layout, and the pointer's arriving
// and leaving where it is once the update's input is taken.
COG_API const cog_ui_interaction *cog_ui_get_interactions(cog_ui ui, uint32_t *count);
// Whether the pointer is over something that blocks it, as the last cog_ui_input left it, or a press is held on a
// target: the game then keeps the click and the wheel from its world.
COG_API bool cog_ui_is_pointer_taken(cog_ui ui);
// entity's visible box in window pixels, as the last cog_ui_update laid it out: its box cut by its clip and its camera's
// viewport; {0} where it is out of sight, wholly clipped away, drawn into a texture, or no element laid out.
COG_API cog_rect   cog_ui_get_window_rect(cog_ui ui, cog_entity entity);
// The target the pointer would hit at window_point, as the last cog_ui_update laid it out, disabled or not; {0} where
// nothing takes the pointer there, or what does is in no target.
COG_API cog_entity cog_ui_get_target_at(cog_ui ui, cog_vec2 window_point);
// Glides every scroll area around entity, from the innermost outwards, just far enough for it to show, at the next
// cog_ui_update, by where that update places it; at once with instant. Nothing for one not laid out.
COG_API void       cog_ui_scroll_into_view(cog_ui ui, cog_entity entity);

// Moves focus to entity, an element with COG_UI_FOCUSABLE, or a text field, as the world holds it now, disabled or not,
// or clears it for {0}: fails for any other, changing nothing. Its COG_UI_FOCUS_OUT and COG_UI_FOCUS_IN are told first
// at the next cog_ui_input, as are those of focus passed on by a layout.
COG_API void       cog_ui_focus(cog_ui ui, cog_entity entity);
// What has focus, {0} for nothing. Each cog_ui_update passes focus on an element destroyed, without its flag, or out of
// sight to the nearest that navigation can move onto, by the straight distance between their rectangles.
COG_API cog_entity cog_ui_get_focus(cog_ui ui);
// Whether something had focus during this update's cog_ui_input, so ui read its bindings: true for the rest of the
// update though the game clears focus. While it is true the game reads none of its own buttons, keys and sticks.
COG_API bool       cog_ui_is_navigation_taken(cog_ui ui);
// Whether the focused look shows, cog_ui_state's COG_UI_FOCUSED on what has focus: while something has focus and ui's
// bindings were the last input used, or always with always_show_focus.
COG_API bool       cog_ui_is_focus_shown(cog_ui ui);
// Sends COG_UI_DISMISS to the innermost focus keeper, told at the next cog_ui_input, which a cog_on_window_close
// callback, as Android's Back calls, comes before: whether there is one, so the callback quits where there is none.
// A disabled keeper counts, and is told nothing.
COG_API bool       cog_ui_dismiss(cog_ui ui);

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

COG_API cog_ui_bindings cog_ui_get_bindings(cog_ui ui);
// A key past cog_key's, a button past cog_gamepad_button's, an unknown stick or a slot past the last fails the call,
// which then changes nothing.
COG_API void            cog_ui_set_bindings(cog_ui ui, const cog_ui_bindings *bindings);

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
    float scroll_glide;            // seconds a notch or cog_ui_scroll_into_view glides for, slowing by the square of the time left; 0 = 0.1
    bool  instant;                 // nothing glides or coasts: a scroll is where it is headed at once
    float caret_blink_time;        // seconds a text field's caret shows, then hides, solid while typing; 0 = 0.53
    bool  steady_caret;            // the caret never blinks
    float stick_scroll_speed;      // units a second the scroll stick scrolls at, pushed to its end; 0 = 800
    float scroll_coast;            // seconds content dragged by COG_UI_DRAG_SCROLL coasts for once released, slowing evenly; 0 = 0.5
    float text_drag_scroll_time;   // seconds a drag past a text field's side takes to select on as far as the pointer is past it; 0 = 0.2
} cog_ui_settings;

COG_API cog_ui_settings cog_ui_get_settings(cog_ui ui);
// A setting below 0 or not finite fails the call, which then changes nothing.
COG_API void            cog_ui_set_settings(cog_ui ui, const cog_ui_settings *settings);

// A text field: an element that also carries the game's cog_ui_field, focusable, and so a target, as though it had
// COG_UI_FOCUSABLE, and showing the text cursor shape unless it has COG_UI_OWN_CURSOR. Its string is the game's cog_gfx_text the element shows: ui reads it through
// cog_gfx_text_get_info's string, applies an edit, writes the result back with cog_gfx_text_update(text, new, NULL)
// and tells COG_UI_EDIT, so typing costs the game no calls; the game reads the string when it cares and may set it
// at any time. Typing, Backspace and Delete go by gfx's characters, a code point with the combining marks after it;
// control characters and line and paragraph separators are never typed. The text never sets its width, but sets its
// height: a single line sits in the middle of its content box and, while it is edited, slides across just far enough
// to keep the caret in view; a multi-line field's text sits at the top and wraps, as COG_UI_WRAP has it, and the field
// is a scroll area along Y, as COG_UI_SCROLL_Y has it, growing up to its maximum height and then scrolling, at once,
// just far enough to keep the caret in view as it is typed at or moved.
#define COG_UI_FIELD_MULTILINE       (1u << 0)   // many lines, wrapping and scrolling along Y; Enter breaks a line, a line break counting as a character
#define COG_UI_FIELD_SUBMIT_ON_ENTER (1u << 1)   // a multi-line field submits on Enter, and Shift+Enter breaks a line

typedef struct cog_ui_field {
    uint32_t flags;        // its COG_UI_FIELD_* flags; 0 for one line
    uint32_t max_length;   // in characters; 0 = none. An insert takes the whole characters that fit once the selection is gone; where none fit nothing changes
    uint8_t  kind;         // the cog_text_input turned on while it is edited; COG_TEXT_INPUT_OFF = text, or password where its text's style has a mask
    bool   (*allow)(void *payload, uint32_t code_point);   // asked of each code point typed, before ui writes; NULL allows everything
    void    *allow_payload;
} cog_ui_field;

// Added by ui to a field as it starts being edited, and written by the game to set it: the selection, in bytes into
// the string, equal for a bare caret. It is kept once editing ends, so editing resumes where it was. An offset past
// the end stands for the end, and one inside a character for its start.
typedef struct cog_ui_selection {
    uint32_t anchor, caret;
} cog_ui_selection;

// Editing is apart from focus, one field at a time. A left press on a field starts it, placing the caret, and the
// press action on a focused one at its release, the caret at the end. A press anywhere else, focus moving, dismiss,
// and the field disabled, gone or out of sight end it; Enter, or the press action on the field edited, submits and
// ends it, but in a multi-line field, where Enter breaks the line and the press action ends it unsubmitted, unless it
// has COG_UI_FIELD_SUBMIT_ON_ENTER; a repeat never submits. A key held as it starts types nothing until it is
// released. Focus a click gave the field goes back as editing ends. ui turns platform's text input on, of the field's
// kind, as editing starts, and off as it ends.
// cog_ui_start_editing and cog_ui_stop_editing move no focus, and what they do is told at the next cog_ui_input.
COG_API void       cog_ui_start_editing(cog_ui ui, cog_entity entity);   // a field the last cog_ui_update laid out in sight; nothing for a disabled one; fails for what is no field
COG_API void       cog_ui_stop_editing(cog_ui ui);
COG_API cog_entity cog_ui_get_editing(cog_ui ui);   // the field edited, {0} for none

// The game driving a field, as an on-screen keyboard of its own does: what typing and Backspace do, limits included, at
// the caret of the field edited, the selection a field kept, or the end of one never edited, in the order called, at
// the next cog_ui_input, before the player's input, which tells each COG_UI_EDIT. A disabled field takes none. Each
// fails for what is no field.
COG_API void cog_ui_insert_text(cog_ui ui, cog_entity entity, const char *utf8);
COG_API void cog_ui_delete_backward(cog_ui ui, cog_entity entity);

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
COG_STATIC_ASSERT(offsetof(cog_ui_field, max_length) == 4 && offsetof(cog_ui_field, kind) == 8 &&
                  sizeof(cog_ui_selection) == 8, "cog_ui_field's and cog_ui_selection's layout");

typedef struct cog_timeline { uint64_t id; } cog_timeline;

// Timelines: whoever creates one destroys it. Each keeps its own time in seconds, from 0 when made, moved only by
// its steps: it reads no clock.
COG_API cog_timeline cog_timeline_create(void);
COG_API void         cog_timeline_destroy(cog_timeline timeline);   // and everything scheduled on it; its handle goes stale
COG_API void         cog_timeline_step(cog_timeline timeline, double seconds);   // advances now by seconds times its speed; nothing while paused
COG_API void         cog_timeline_pause(cog_timeline timeline);    // its steps advance nothing and bring no marker due
COG_API void         cog_timeline_resume(cog_timeline timeline);   // from where it was
COG_API void         cog_timeline_set_speed(cog_timeline timeline, double speed);   // 1 by default; 0 holds time; a negative speed does nothing and logs
COG_API void         cog_timeline_skip(cog_timeline timeline);   // now moves to its last end: every override ends and every marker comes due
COG_API double       cog_timeline_get_now(cog_timeline timeline);   // the moment every read evaluates at, and an update schedules from
COG_API double       cog_timeline_get_last_end(cog_timeline timeline);   // the latest end of an override or due time of a marker not drained, or now when that is earlier
COG_API bool         cog_timeline_is_idle(cog_timeline timeline);   // no override active or yet to start, and no marker waiting to come due or to be drained
// The markers come due, one per call, false when none is left: in time order, those due together in the order
// scheduled, each once, those a skip passed included. value and due, when not NULL, get its value and when it was due.
COG_API bool         cog_timeline_next_marker(cog_timeline timeline, uint64_t *value, double *due);

// Paths: a path's string names one value of the model, with a hole, "[]", for each index or key on the way, such as
// "units[].position". cog only hashes it: the same string gives the same number in every run, on every platform.
// Every call naming an address takes the path's number and its holes, which fill the path's holes in order: an index,
// an entity, an id of the game's. Nothing checks their count against the string.
COG_API COG_THREADSAFE uint64_t cog_tween_path(const char *path);   // 0 for NULL, logged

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
// A game's curve at a number from 256, for every timeline, before any tween uses it, and not while another thread
// reads or steps. A number below 256, one registered already, or a NULL curve does nothing and logs.
COG_API void cog_tween_register_easing(uint16_t number, cog_easing_fn easing);

// Overrides: a tween from one value to another over a span starting at start, absolute on the timeline's time, in
// the past or the future, with an easing; a hold is one whose two ends are alike, exact under any easing. A length of
// zero or less, an easing with no curve, or a value type other than the one the address's overrides have does nothing
// and logs. A colour lerps in linear space, a quaternion slerps the shorter way round. Overrides on one address that
// overlap blend; each leaves at the first step taken at or past its end, a read until then showing its end.
COG_API void cog_tween_float(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double start, double length, uint16_t easing);
COG_API void cog_tween_vec2(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double start, double length, uint16_t easing);
COG_API void cog_tween_vec3(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double start, double length, uint16_t easing);
COG_API void cog_tween_vec4(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double start, double length, uint16_t easing);
COG_API void cog_tween_color(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double start, double length, uint16_t easing);
COG_API void cog_tween_quat(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double start, double length, uint16_t easing);
COG_API void cog_tween_cancel(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // every override on the address, at once: the next read answers the model's value
COG_API double cog_tween_get_end(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // when the address is next free: its last override's end, or now

typedef enum cog_tween_state { COG_TWEEN_NONE, COG_TWEEN_PENDING, COG_TWEEN_ACTIVE } cog_tween_state;
COG_API cog_tween_state cog_tween_get_state(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count);   // ACTIVE while an override plays at now, or is past its end and not yet left, else PENDING while one is yet to start

// Reads: the address's shown value at the timeline's now, its active overrides blended, or model_value, the model's
// value handed in, when none is. A read of another type than the address's overrides answers model_value and logs.
COG_API float     cog_tween_get_float(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, float model_value);
COG_API cog_vec2  cog_tween_get_vec2(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 model_value);
COG_API cog_vec3  cog_tween_get_vec3(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 model_value);
COG_API cog_vec4  cog_tween_get_vec4(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 model_value);
COG_API cog_color cog_tween_get_color(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_color model_value);
COG_API cog_quat  cog_tween_get_quat(cog_timeline timeline, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat model_value);

// Markers: a number of the game's coming due at the first step reaching at, or at the next step for one at or before
// now, drained by cog_timeline_next_marker. It keeps its timeline from idle, and counts toward its last end, until
// drained.
COG_API uint64_t cog_tween_mark(cog_timeline timeline, double at, uint64_t value);   // its id, unique on its timeline; 0 when refused
COG_API void     cog_tween_unmark(cog_timeline timeline, uint64_t id);   // one not yet due; an id drained, cancelled or unknown does nothing

// Sequences: a plain struct the game holds, storing nothing in cog; what it places are ordinary overrides and markers,
// scheduled as it places them. A tween or a marker is placed after everything placed so far, the waits after it
// included; a with is placed alongside what was placed last, or at the sequence's start when nothing was. One refused,
// as its call on the timeline would refuse it, places nothing and leaves the sequence as it was.
typedef struct cog_tween_sequence {
    cog_timeline timeline;
    double       previous_start;   // the start of what was placed last, or the sequence's start before anything is
    double       end;              // when everything placed so far has ended, the waits after it included
} cog_tween_sequence;

COG_API cog_tween_sequence cog_tween_sequence_make(cog_timeline timeline, double start);
COG_API void cog_tween_sequence_float(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
COG_API void cog_tween_sequence_vec2(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_vec3(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_vec4(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_color(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
COG_API void cog_tween_sequence_quat(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_float(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, float from, float to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_vec2(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec2 from, cog_vec2 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_vec3(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec3 from, cog_vec3 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_vec4(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_vec4 from, cog_vec4 to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_color(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_color from, cog_color to, double length, uint16_t easing);
COG_API void cog_tween_sequence_with_quat(cog_tween_sequence *sequence, uint64_t path, const uint64_t *holes, uint32_t count, cog_quat from, cog_quat to, double length, uint16_t easing);
COG_API void     cog_tween_sequence_wait(cog_tween_sequence *sequence, double seconds);   // a gap before what is placed next; a negative one does nothing and logs
COG_API uint64_t cog_tween_sequence_mark(cog_tween_sequence *sequence, uint64_t value);   // the marker's id; it has no length, so a with after it starts with it

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term) {
    uint32_t offset = chunk->offsets[term + 1];
    return offset == COG_NO_COLUMN ? NULL : (void *)((char *)chunk->base + offset);
}

#ifdef __cplusplus
}
#endif

#endif // COG_H
