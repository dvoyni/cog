// gfx's private header: what gfx offers the other modules and its own tests.

#ifndef COG_GFX_H
#define COG_GFX_H

#include "core/core.h"
#include "cog.h"

// The WGSL preprocessor (api.md, Shaders): a root source, the sources it includes and a list of defines become one
// WGSL module and a line map. It knows nothing of the device or the file system, so it runs anywhere, the web too.
//
// Directives stand on their own line after `#` or `//#`, found once comments are blanked; an unknown word after
// the sigil is an error. #include splices a source once, #define declares a flag for the whole shader, #const
// NAME=VALUE becomes `const NAME = VALUE;` on its own line, and #if, #elif, #else and #endif keep lines by a
// condition over the flags, with !, &, | and parentheses. No #include, #define or #const stands inside a branch.
// WGSL's enable, requires and diagnostic directives move from each source's prologue to the top, merged. No line is
// removed: comments, directives and dropped lines are blanked, so each keeps its number in its source.

// A line in a source: its path, as the root was named or an include resolved, and its line, from 1.
typedef struct cog_wgsl_location {
    const char *source;
    uint32_t line;
} cog_wgsl_location;

// Finds the source at path: COG_FILE_READY with its text, which stays valid until cog_wgsl_preprocess returns;
// COG_FILE_NOT_FOUND if there is none, and COG_FILE_FAILED if it could not be read, each an error at its #include
// line. Paths come as written in #include, "cog:wgsl/scene" or "lib/util.wgsl", or resolved from "./" and "../"
// against the including source's directory, never above the root of the paths.
typedef cog_file_state (*cog_wgsl_lookup_fn)(void *payload, const char *path, cog_bytes *text);

// What preprocessing gave: the module and its line map, or the error. Everything it points to is its own.
typedef struct cog_wgsl {
    const char *text;                // the module, each line ending in '\n'; NULL after an error
    size_t size;                     // text's bytes
    const cog_wgsl_location *lines;  // where each of the module's line_count lines came from; a merged directive
    uint32_t line_count;             // at the top names the first line that gave it
    const char *shader;              // the root's name and the defines kept, sorted by name: "lit.wgsl [N=8 SKIN]"
    const char *error;               // NULL, or the message: where, what, and the other lines it names
    const cog_wgsl_location *at;     // the error's lines: the failing one, then a conflict's other line if it has
    uint32_t at_count;               // one; none for a define given with no legal spelling
    const cog_wgsl_location *chain;  // the #include lines that led to the failing line's source, from the root down
    uint32_t chain_count;
    cog_arena *arena;                // holds all of it
} cog_wgsl;

// Preprocesses root_text, named root, which is where the root's own "./" and "../" resolve: the part before '#' for a
// sub-id, and the root of the paths for "" or NULL. defines are "NAME", a
// flag, or "NAME=VALUE", overriding the #const of that name with VALUE as written; the last of one name wins, and a
// value for a name no source declares is ignored. Never NULL; free it with cog_wgsl_destroy.
COG_THREADSAFE cog_wgsl *cog_wgsl_preprocess(const char *root, cog_bytes root_text, const char *const *defines,
                                             uint32_t define_count, cog_wgsl_lookup_fn lookup, void *payload);
COG_THREADSAFE void cog_wgsl_destroy(cog_wgsl *wgsl);

// Gives found the path of each #include line in text, a source named name, resolved as cog_wgsl_preprocess resolves
// it, the root's against its name's part before '#'; a path it would refuse is left out, for it to report.
typedef void (*cog_wgsl_found_fn)(void *payload, const char *path);
COG_THREADSAFE void cog_wgsl_scan_includes(const char *name, bool root, cog_bytes text, cog_wgsl_found_fn found,
                                           void *payload);

// Shader includes read through the file space (architecture.md, Graphics, Shaders and pipelines). Preprocessing runs
// as a background job item that never waits on a read: it scans each source as it arrives for its #include lines,
// reads each path not yet asked for once, with cog_file_read, and preprocesses in memory once every source is in, so
// it finishes in single-thread mode too, as frames are stepped. cog: sources need no reads: embedded finds them.
typedef struct cog_wgsl_reading cog_wgsl_reading;

// Starts preprocessing root_text, the source of the shader created into id's handle, NULL for an unmanaged shader's:
// id names the root, and its "./" and "../" resolve as cog_wgsl_preprocess's root's do. A path the file space refuses,
// absolute or with "..", is not found. embedded is called from the job for each cog: path, NULL for none; a source it
// gives is copied. Everything given is copied. Never NULL; close it with cog_wgsl_reading_close.
COG_THREADSAFE cog_wgsl_reading *cog_wgsl_read(const char *id, cog_bytes root_text, const char *const *defines,
                                               uint32_t define_count, cog_wgsl_lookup_fn embedded, void *payload);

// The preprocessed shader, or its error, once every source is in; NULL until then. It stays the reading's.
COG_THREADSAFE const cog_wgsl *cog_wgsl_reading_poll(cog_wgsl_reading *reading);

// Frees the reading and its result, or abandons it while reads are pending, closing them. NULL does nothing.
COG_THREADSAFE void cog_wgsl_reading_close(cog_wgsl_reading *reading);

// The device and the window's surface or a test's offscreen target (architecture.md, Graphics, Main loop, Window,
// Errors and Testing), natively: the web's come with cog.js's webgpu.h. All of it is the main thread's.

// What the system's window gives gfx to draw into: its native surface, and its size now.
typedef struct cog_gfx_window {
    void *metal_layer;        // macOS and iOS: the CAMetalLayer the window's view hosts
    cog_size (*pixels)(void); // the window's drawable size in pixels now
} cog_gfx_window;

// Called by the system's window code once the window has opened: makes the GPU instance, adapter and device, and the
// window's surface, configured opaque, as a copy source, at the window's size, in its first sRGB format, BGRA8_SRGB
// before RGBA8_SRGB, or in a plain format drawn through an sRGB view where it offers none. If any of them cannot be
// made, the engine cannot go on: logs the reason at COG_LOG_ERROR and exits the process with code 1. The device's
// uncaptured errors are logged at COG_LOG_ERROR.
void cog_gfx_open_window(const cog_gfx_window *window);

// cog_hooks' acquire and present for the window. Acquiring gives the frame's target, the window's texture, or 0 to
// render nothing: before the window opens, while it has no area, and when its texture cannot be acquired. A surface
// outdated, or no longer the window's size, is configured again at the window's size. Presenting ends a pass the render
// left open, submits the frame's commands and presents the target.
cog_gfx_texture cog_gfx_acquire_window(void);
void cog_gfx_present_window(void);

// For cog_test_run offscreen, in place of the window's: makes the GPU instance, adapter and device with no surface,
// and a render target of size in the screen format, BGRA8_SRGB, which the screen format then gives, and which can be
// copied from and sampled. If any of them cannot be made, logs the reason and exits as cog_gfx_open_window does.
void cog_gfx_open_offscreen(cog_size size);

// cog_hooks' acquire and present offscreen. Acquiring gives the offscreen target, or 0 before it is made; presenting
// ends a pass the render left open and submits the frame's commands.
cog_gfx_texture cog_gfx_acquire_offscreen(void);
void cog_gfx_present_offscreen(void);

// For tests: while set, making the device, or the window's surface, fails, giving this reason.
extern const char *cog_gfx_device_failure;
extern const char *cog_gfx_surface_failure;

// For tests: whether the last acquire found the window occluded, as behind other windows or on a locked screen, where
// macOS gives no frame to draw. The main thread's.
extern bool cog_gfx_window_occluded;

// The texture handles: the window's target, and for tests, which make stale ones.
extern cog_handles cog_gfx_textures;

// Buffers, textures and samplers (architecture.md, Graphics, Resources and Threading). A create, from any thread,
// checks its desc, copies its data and puts its object into the handle it was given, PENDING, with cog_gfx_put; the
// main thread makes the object's GPU object with cog_gfx_make at step 2 of the next frame, or at once inside the render
// callback, and the object turns READY, or FAILED if the device refused it. Uploads that find no device yet wait
// for it, and are made once it opens. Destroying the object releases its GPU object on the main thread, after its
// upload.

typedef enum cog_gfx_kind { COG_GFX_KIND_BUFFER, COG_GFX_KIND_TEXTURE, COG_GFX_KIND_SAMPLER } cog_gfx_kind;

// A buffer, texture or sampler: what its create was given, and once made, its GPU object.
typedef struct cog_gfx_object {
    cog_gfx_kind kind;
    union {
        uint32_t usage; // a buffer's cog_gfx_buffer_usage flags, never ALL
        struct {
            cog_gfx_format format;
            cog_size size;
        } texture;
        cog_gfx_sampler_desc sampler;
    };
    const void *data; // the contents, copied, until made: NULL for none, a buffer's zero-filled
    size_t size;      // data's bytes; a buffer's size even without data
    // The main thread's, once made.
    void *gpu;  // WGPUBuffer, WGPUTexture or WGPUSampler
    void *view; // a texture's WGPUTextureView
    // cog_gfx_put's own.
    uint64_t handle;
    uint32_t refs;  // its handle's and its upload's, atomically
    bool released;  // the main thread's: its handle let it go
} cog_gfx_object;

// The resource types, which destroy with cog_gfx_release, and which tests read objects through.
extern const cog_resource_type cog_gfx_buffer_resource, cog_gfx_texture_resource, cog_gfx_sampler_resource;

// A new object of kind, from cog_alloc, with a copy of size bytes from data unless data is NULL.
cog_gfx_object *cog_gfx_object_new(cog_gfx_kind kind, const void *data, size_t size);

// Puts object into res as cog_resource_put does, PENDING, and queues its upload: res's handle, or 0, failing call.
uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call);

// The types' destroy: releases object on the main thread, after its upload, and frees it.
void cog_gfx_release(void *object);

// Makes the uploads waiting for the device: device.c's, once it has made it.
void cog_gfx_upload_waiting(void);

// The device's, all the main thread's. Whether it has been made; whether the render callback runs; and making and
// releasing an object's GPU object: false with the device's reason in why when it refused it.
constexpr size_t cog_gfx_why_size = 512;
bool cog_gfx_has_device(void);
bool cog_gfx_rendering(void);
bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]);
void cog_gfx_unmake(cog_gfx_object *object);

#endif // COG_GFX_H
