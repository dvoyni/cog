// gfx's private header: what gfx offers the other modules and its own tests.

#ifndef COG_GFX_H
#define COG_GFX_H

#include "core/api.h"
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
// sub-id, and the root of the paths for "" or NULL, whose lines errors name "line N". defines are "NAME", a
// flag, or "NAME=VALUE", overriding the #const of that name with VALUE as written; the last of one name wins, and a
// value for a name no source declares is ignored. Never NULL; free it with cog_wgsl_destroy.
COG_THREADSAFE cog_wgsl *cog_wgsl_preprocess(const char *root, cog_bytes root_text, const char *const *defines,
                                             uint32_t define_count, cog_wgsl_lookup_fn lookup, void *payload);
COG_THREADSAFE void cog_wgsl_destroy(cog_wgsl *wgsl);

// Writes the place at names in errors into buffer, as snprintf writes: "file:line", or "line N" in a root named "",
// then for a column above 0, ":column", or ", column N" after "line N".
COG_THREADSAFE int cog_wgsl_place(cog_wgsl_location at, uint32_t column, char *buffer, size_t size);

// Gives found the path of each #include line in text, a source named name, resolved as cog_wgsl_preprocess resolves
// it, the root's against its name's part before '#'; a path it would refuse is left out, for it to report.
typedef void (*cog_wgsl_found_fn)(void *payload, const char *path);
COG_THREADSAFE void cog_wgsl_scan_includes(const char *name, bool root, cog_bytes text, cog_wgsl_found_fn found,
                                           void *payload);

// Shader includes read through the file space (architecture.md, Graphics, Shaders and pipelines). Preprocessing runs as
// a background job item that never waits on a read: it scans each source as it arrives for its #include lines, reads
// each path not yet asked for once, with platform_api->file_read, and preprocesses in memory once every source is in,
// so it finishes in single-thread mode too, as frames are stepped. cog: sources need no reads: embedded finds them.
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

// Reflection (architecture.md, Graphics, Shaders and pipelines): what a preprocessed WGSL module declares, read in C at
// the level of declarations, with no device. Comments, attributes split over lines and anything inside a function's
// body change nothing; validating stays the device's.
//
// Its bindings are the module-scope variables with @group and @binding: buffers, textures and samplers of the kinds
// below, of the dimensions cog's textures have. Any other, such as a texture_1d or a texture_cube_array, fails the
// reflection. Its entry points are the @vertex, @fragment and @compute functions. A vertex entry point's inputs are its
// @location parameters and the @location members of its struct parameters, in the order they are declared.

typedef enum cog_wgsl_kind {
    COG_WGSL_UNIFORM,            // var<uniform>
    COG_WGSL_STORAGE_READ,       // var<storage> or var<storage, read>
    COG_WGSL_STORAGE_READ_WRITE, // var<storage, read_write>
    COG_WGSL_TEXTURE,            // sampled: texture_2d<f32>, texture_depth_cube, texture_multisampled_2d<u32>...
    COG_WGSL_STORAGE_TEXTURE,    // texture_storage_2d<rgba8unorm, write>, its _2d_array and _3d
    COG_WGSL_SAMPLER,            // sampler, filtering: declarations don't show how a texture is sampled
    COG_WGSL_SAMPLER_COMPARISON, // sampler_comparison
} cog_wgsl_kind;

// A texture's or storage texture's view dimension.
typedef enum cog_wgsl_dimension {
    COG_WGSL_NO_DIMENSION,
    COG_WGSL_2D,
    COG_WGSL_2D_ARRAY,
    COG_WGSL_CUBE,
    COG_WGSL_3D,
} cog_wgsl_dimension;

// A sampled texture's sample type. An f32 one is filterable, since declarations don't show how it is sampled, but a
// multisampled one, which WebGPU never filters.
typedef enum cog_wgsl_sample {
    COG_WGSL_NO_SAMPLE,
    COG_WGSL_F32,
    COG_WGSL_I32,
    COG_WGSL_U32,
    COG_WGSL_DEPTH, // texture_depth_*
} cog_wgsl_sample;

// A storage texture's texel format: WGSL's own, which every device takes.
typedef enum cog_wgsl_texel {
    COG_WGSL_NO_TEXEL,
    COG_WGSL_RGBA8UNORM,
    COG_WGSL_RGBA8SNORM,
    COG_WGSL_RGBA8UINT,
    COG_WGSL_RGBA8SINT,
    COG_WGSL_RGBA16UINT,
    COG_WGSL_RGBA16SINT,
    COG_WGSL_RGBA16FLOAT,
    COG_WGSL_R32UINT,
    COG_WGSL_R32SINT,
    COG_WGSL_R32FLOAT,
    COG_WGSL_RG32UINT,
    COG_WGSL_RG32SINT,
    COG_WGSL_RG32FLOAT,
    COG_WGSL_RGBA32UINT,
    COG_WGSL_RGBA32SINT,
    COG_WGSL_RGBA32FLOAT,
    COG_WGSL_BGRA8UNORM,
} cog_wgsl_texel;

// A storage texture's access.
typedef enum cog_wgsl_access { COG_WGSL_NO_ACCESS, COG_WGSL_READ, COG_WGSL_WRITE, COG_WGSL_READ_WRITE } cog_wgsl_access;

typedef struct cog_wgsl_binding {
    uint32_t group, binding;
    const char *name;
    cog_wgsl_kind kind;
    const char *type;             // as declared, without spaces: "Camera", "array<vec4f>", "texture_2d<f32>", "sampler"
    cog_wgsl_dimension dimension; // a texture's or storage texture's, NO_DIMENSION for the other kinds
    cog_wgsl_sample sample;       // a texture's, NO_SAMPLE for the other kinds
    bool multisampled;            // a texture's
    cog_wgsl_texel format;        // a storage texture's, NO_TEXEL for the other kinds
    cog_wgsl_access access;       // a storage texture's, NO_ACCESS for the other kinds
} cog_wgsl_binding;

// Whether binding is written: a read-write storage buffer, or a storage texture with write or read_write access. A
// written binding is visible to the fragment and compute stages, every other binding to every stage.
COG_THREADSAFE bool cog_wgsl_writable(const cog_wgsl_binding *binding);

typedef enum cog_wgsl_stage { COG_WGSL_VERTEX, COG_WGSL_FRAGMENT, COG_WGSL_COMPUTE } cog_wgsl_stage;

typedef struct cog_wgsl_input {
    uint32_t location;
    const char *name; // the parameter's, or the struct member's
    const char *type; // as declared, without spaces
} cog_wgsl_input;

typedef struct cog_wgsl_entry {
    cog_wgsl_stage stage;
    const char *name;
    const cog_wgsl_input *inputs; // a vertex entry point's; none for the other stages
    uint32_t input_count;
} cog_wgsl_entry;

// What reflecting gave: everything it points to is its own.
typedef struct cog_wgsl_reflection {
    const cog_wgsl_binding *bindings; // in the order the module declares them
    uint32_t binding_count;
    const cog_wgsl_entry *entries; // in the order the module declares them
    uint32_t entry_count;
    uint32_t group_count; // groups 0 to the last a binding is in, a bind group layout each; 0 for none
    const char *error;    // NULL, or the declaration it cannot read, and why
    uint32_t error_line;  // the module's line of it, from 1
    cog_arena *arena;     // holds all of it
} cog_wgsl_reflection;

// Reflects the module text. Never NULL; free it with cog_wgsl_reflection_destroy, which ignores NULL.
COG_THREADSAFE cog_wgsl_reflection *cog_wgsl_reflect(cog_bytes text);
COG_THREADSAFE void cog_wgsl_reflection_destroy(cog_wgsl_reflection *reflection);

// The binding named name in reflection, NULL for none and for a NULL reflection.
COG_THREADSAFE const cog_wgsl_binding *cog_wgsl_find_binding(const cog_wgsl_reflection *reflection, const char *name);

// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines). A shader's source is preprocessed by
// cog_wgsl_read in the background, its includes read through the file space, then reflected and compiled on the main
// thread at step 2 of the first frame that finds it preprocessed and a device; until then, and on the web until the
// device has answered whether it compiled, it reads PENDING. Its errors name the file and line they point to, the root
// named by the handle's id, or "line N" in an unmanaged one's. Includes starting with cog: are the sources registered
// here, which need no file system.

// Registers text as the embedded WGSL source at path, a "cog:" name, for shaders to include; registering a path again
// replaces its text. Both stay valid for good. The first 16 paths allocate nothing and call no core, so a module's
// constructor can register its sources before main(), ahead of any shader including them, before the game composes.
COG_THREADSAFE void cog_gfx_embed_wgsl(const char *path, const char *text);

// The shader resource type, which scene's materials check a shader handle against.
extern const cog_resource_type cog_gfx_shader_resource;

// A ready shader's reflection, for pipelines and for scene's materials, which find bindings by name in it: NULL until
// the shader is ready, and for 0 and a failed shader. It stays valid until the shader is destroyed.
COG_THREADSAFE const cog_wgsl_reflection *cog_gfx_shader_reflection(cog_gfx_shader shader);

// A shader's GPU objects, each system's: natively the module, its bind group layouts and its pipeline layout.
typedef struct cog_gfx_shader_gpu cog_gfx_shader_gpu;

// A ready shader's GPU objects, for pipelines, on the main thread: NULL until the shader is ready, and for 0 and a
// failed shader. They stay valid until the shader is destroyed.
const cog_gfx_shader_gpu *cog_gfx_shader_get_gpu(cog_gfx_shader shader);

// What the device's side of a shader or pipeline gave: compiled, failed, no device yet, or the device's answer still
// to come, as on the web, where it arrives at a later frame's acquire.
typedef enum cog_gfx_compiled {
    COG_GFX_COMPILED,
    COG_GFX_COMPILE_FAILED,
    COG_GFX_NO_DEVICE,
    COG_GFX_ANSWER_AWAITED,
} cog_gfx_compiled;

// Why the device refused a module: its message, made one line, and where in the module it points, from 1; line 0
// where it points nowhere.
typedef struct cog_gfx_refusal {
    uint32_t line, column;
    char why[1024];
} cog_gfx_refusal;

// The device's side of a shader, on the main thread: compiles text, the preprocessed module, and makes a bind group
// layout for each of reflection's groups, or shares the one another shader declaring the group identically holds.
// COMPILED with *gpu set; FAILED with *refusal set; NO_DEVICE while there is no device to compile on; ANSWER_AWAITED
// with *gpu set to what it made while the device has yet to answer whether it compiled, until a later call with it
// gives COMPILED, or FAILED with *gpu NULL. *gpu is NULL for a first call. cog_gfx_shader_release frees what it made,
// letting go of its shared layouts, answered or not; NULL does nothing.
cog_gfx_compiled cog_gfx_shader_compile(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                        cog_gfx_refusal *refusal);
void cog_gfx_shader_release(cog_gfx_shader_gpu *gpu);

// What a pipeline is made from, on the main thread: the shader's state, as gfx_api->shader_get_state reads it but
// failing call for a stale handle, and once it is READY, its reflection and GPU objects, which stay valid until the
// main thread lets the shader go; NULL before.
cog_resource_state cog_gfx_shader_use(cog_gfx_shader shader, const char *call, const cog_wgsl_reflection **reflection,
                                      const cog_gfx_shader_gpu **gpu);

// Pipelines (api.md, Pipelines; architecture.md, Graphics, Shaders and pipelines). A create, from any thread, checks
// its desc and copies it; the main thread makes the GPU pipeline at step 2 of the next frame, or at once inside the
// render callback, or at step 2 of the first frame after its shader is ready, and the pipeline turns READY; FAILED
// with its shader, for an entry point the shader lacks, or if the device refuses it. A pipeline keeps what drawing
// needs: its desc and the bindings its shader declares.

// A pipeline's GPU objects, each system's: natively the render or compute pipeline and its shader's bind group layouts.
typedef struct cog_gfx_pipeline_gpu cog_gfx_pipeline_gpu;

typedef struct cog_gfx_pipeline_object {
    cog_gfx_pipeline_desc desc; // its entry points copied; a compute one's only its shader and entry point, a depth-only
                                // one's no blending, and samples 1 for 0
    // Each vertex buffer slot's reach: the bytes from a vertex's start to where its last attribute ends, 0 for a slot
    // unused. A buffer of size bytes holds (size - reach) / stride + 1 vertices, as WebGPU counts them.
    uint32_t reach[4];
    // Once made, the main thread's.
    const cog_wgsl_binding *bindings; // its shader's, copied, in the order it declares them
    uint32_t binding_count;
    cog_gfx_pipeline_gpu *gpu;
} cog_gfx_pipeline_object;

// The device's side of a pipeline, on the main thread: makes desc's render or compute pipeline from shader's module and
// layout.
// COMPILED with *gpu set; FAILED with the device's message, made one line, in why; NO_DEVICE while there is none;
// ANSWER_AWAITED as cog_gfx_shader_compile gives it. cog_gfx_pipeline_release frees what it made, answered or not; NULL
// does nothing.
cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *desc, const cog_gfx_shader_gpu *shader,
                                          cog_gfx_pipeline_gpu **gpu, char *why, size_t why_size);
void cog_gfx_pipeline_release(cog_gfx_pipeline_gpu *gpu);

// A ready pipeline, for drawing on the main thread: NULL until it is ready, and for 0 and a failed one silently, and
// for a stale one, failing call. It stays valid until the end of the frame.
const cog_gfx_pipeline_object *cog_gfx_pipeline_ready(cog_gfx_pipeline pipeline, const char *call);

// What a pass draws into, which the pipelines set in it must match: each colour attachment's format, NONE for none,
// the depth attachment's, NONE for none, and their samples.
typedef struct cog_gfx_targets {
    cog_gfx_format color[4];
    cog_gfx_format depth;
    uint32_t samples;
} cog_gfx_targets;

// Whether targets have a colour target.
static inline bool cog_gfx_targets_have_color(const cog_gfx_targets *targets) {
    for (int i = 0; i < 4; i++)
        if (targets->color[i] != COG_GFX_FORMAT_NONE) return true;
    return false;
}

// Whether p can draw into targets: a render pipeline of their formats and samples. A WebGPU validation error would lose
// the whole frame's commands, so one that cannot is never encoded. Fails call naming the difference if not.
bool cog_gfx_pipeline_fits(const cog_gfx_pipeline_object *p, const cog_gfx_targets *targets, const char *call);

// What the pass begun draws into, for scene's pipelines: all NONE outside one, and while the one begun draws nothing,
// refused or waiting for a texture. The main thread's.
cog_gfx_targets cog_gfx_pass_targets(void);

// The device and the window's surface or a test's offscreen target (architecture.md, Graphics, Main loop, Window,
// Errors and Testing). On the web, cog.js's webgpu.h gives the device some frames after the window or a test's offscreen
// run asks for it, as each acquire delivers its answers, and an offscreen cog_test_run waits for it before its body;
// the window's surface is the canvas's, in the browser's preferred format drawn through its sRGB variant, each frame's
// target at the canvas's size then, and the offscreen target is a BGRA8_SRGB texture of the test's size, as on
// desktops. All of it is the main thread's.

// What the system's window gives gfx to draw into: its native surface, and its size now.
typedef struct cog_gfx_window {
    void *metal_layer;        // macOS and iOS: the CAMetalLayer the window's view hosts
    void *xlib_display;       // Linux on X11: the window's Display, opened after XInitThreads
    uint64_t xlib_window;     // and its Window
    void *wayland_display;    // Linux on Wayland: the window's wl_display
    void *wayland_surface;    // and its wl_surface
    void *hwnd, *hinstance;   // Windows: the window's HWND, and the HINSTANCE of the module that registered its class
    void *android_window;     // Android: the activity's ANativeWindow
    cog_size (*pixels)(void); // the window's drawable size in pixels now
} cog_gfx_window;

// Called by the system's window code once the window has opened: makes the GPU instance, adapter and device, and the
// window's surface, configured opaque where it offers that, else in the first alpha mode it offers, as a copy source,
// at the window's size, in its first sRGB format, BGRA8_SRGB before RGBA8_SRGB, or in a plain format drawn through an
// sRGB view where it offers none. If any of them cannot be made, the engine cannot go on: logs the reason at
// COG_LOG_ERROR and exits the process with code 1. The device's uncaptured errors are logged at COG_LOG_ERROR. Called
// again after cog_gfx_drop_surface, it makes only the new surface, on the same device, in the same format and alpha
// mode, configured at the next acquire.
void cog_gfx_open_window(const cog_gfx_window *window);

// Lets go of the window's surface, its swapchain ended, keeping the device, as Android takes the native window back:
// acquiring renders nothing until cog_gfx_open_window gives a new one. Nothing without a surface.
void cog_gfx_drop_surface(void);

// Waits for the GPU to finish the work submitted to it, as cog_run and cog_test_run end, so the process can exit with
// the driver's threads idle, as lavapipe's crashed at exit while it still compiled a frame's shaders. Nothing without a
// device or once it is lost, whose work may never finish; nothing on the web, whose browser finishes it.
void cog_gfx_wait_for_gpu(void);

// cog_hooks' acquire and present for the window. Acquiring gives the frame's target, the window's texture, or 0 to
// render nothing: before the window opens, while it has no area, and when its texture cannot be acquired. A surface
// outdated, or no longer the window's size, is configured again at the window's size, and the textures following the
// screen are made again at it, as cog_gfx_follow_screen makes them. Presenting ends a pass the render left open,
// submits the frame's commands and presents the target.
cog_gfx_texture cog_gfx_acquire_window(void);
void cog_gfx_present_window(void);

// For cog_test_run offscreen, in place of the window's: makes the GPU instance, adapter and device with no surface,
// and a render target of pixels' size now in the screen format, BGRA8_SRGB, which the screen format then gives, and
// which can be copied from and sampled. If any of them cannot be made, logs the reason and exits as
// cog_gfx_open_window does.
void cog_gfx_open_offscreen(cog_size (*pixels)(void));

// cog_hooks' acquire and present offscreen. Acquiring gives the offscreen target, or 0 before it is made, made again
// under the same handle once pixels gives another size, as the textures following the screen are; presenting ends a
// pass the render left open and submits the frame's commands, and where the frame started readbacks, waits for the GPU
// to finish them, so they have landed once it returns.
cog_gfx_texture cog_gfx_acquire_offscreen(void);
void cog_gfx_present_offscreen(void);

// The size of the target the render callback draws into, the window's texture or the offscreen one, for scene's cameras
// and for tests; {0, 0} outside the render callback.
cog_size cog_gfx_target_size(void);

// The GPU adapter's vendor and name, for platform_api->get_platform_info: "" until the device exists, then fixed. From
// any thread.
const char *cog_gfx_adapter_vendor(void);
const char *cog_gfx_adapter_name(void);

// For tests: while set, making the device, or the window's surface, fails, giving this reason.
extern const char *cog_gfx_device_failure;
extern const char *cog_gfx_surface_failure;

// For tests: whether the last acquire found the window occluded, as behind other windows or on a locked screen, where
// macOS gives no frame to draw. The main thread's.
extern bool cog_gfx_window_occluded;

// For tests: while set, the device is made without the texture compression features the adapter has, so
// gfx_api->is_format_supported is false for every compressed format, and a compressed texture fails.
extern bool cog_gfx_without_compression;

// For tests: while set, the frames' readbacks' copies are not mapped, so their readbacks stay pending, as a window's do
// until the GPU has finished their frame. The main thread's.
extern bool cog_gfx_readbacks_held;

// Device loss (architecture.md, Resources, Device loss), loss.c's. Every resource holding GPU objects of the device is
// listed while it does, with how it releases them: a loss releases them and marks the resource lost with
// core_api->resource_lost, so its id's reload, or the game's create into an unmanaged one's handle, puts a new one in its
// place, made on the new device; a release may instead make them again on the new device itself, as an atlas's pages
// are made again empty, and the resource is kept. Each system's device notices a loss, asked for or real, at the next
// acquire, which then renders nothing: it makes the new device, then calls cog_gfx_lose_made. All of it is the main
// thread's.

typedef struct cog_gfx_made {
    struct cog_gfx_made *prev, *next; // NULL while not listed
    uint64_t handle;
    void *object;
    bool (*release)(void *object); // whether the resource is lost: false where it made its objects again
} cog_gfx_made;

// Lists made, the entry of object, the resource in handle, which holds GPU objects of the device now, released by
// release; taken off the list as it is lost, or with cog_gfx_made_remove as the resource releases them, and listed
// again by a release that makes them again. Removing an entry not listed does nothing.
void cog_gfx_made_add(cog_gfx_made *made, uint64_t handle, void *object, bool (*release)(void *object));
void cog_gfx_made_remove(cog_gfx_made *made);

// Whether cog_test_lose_device asked for a loss since the last call, from any thread: the device's, at each acquire.
bool cog_gfx_loss_asked(void);

// Once a lost device has been made again: releases what every listed resource holds, each taken off the list first,
// and marks it lost unless its release made it again; marks the atlases' sprites to refill with cog_gfx_atlases_lose;
// then requests again every id holding a lost resource with core_api->resource_reload_lost, and records the lost event,
// delivered at the start of the next update.
void cog_gfx_lose_made(void);

// Whether cog_gfx_lose_made has taken a loss since *seen, the count of losses it had taken when last asked, starting at
// 0, which this brings up to date. A module whose own objects no id's reload makes again, such as scene's pipelines,
// asks it with a count of its own, and makes them again on the new device when it says so.
bool cog_gfx_lost_since(uint64_t *seen);

// Buffers, textures and samplers (architecture.md, Graphics, Resources and Threading). A create, from any thread,
// checks its desc, copies its data and puts its object into the handle it was given, PENDING, with cog_gfx_put; the
// main thread makes the object's GPU object with cog_gfx_make at step 2 of the next frame, or at once inside the render
// callback, and the object turns READY, or FAILED if the device refused it. Uploads that find no device yet wait for
// it, and are made once it opens. Destroying the object releases its GPU object on the main thread at step 2 of the
// next frame, after its upload, which makes none once the object is destroyed.

typedef enum cog_gfx_kind { COG_GFX_KIND_BUFFER, COG_GFX_KIND_TEXTURE, COG_GFX_KIND_SAMPLER } cog_gfx_kind;

// A texture as its create resolved its desc (api.md, Textures): what the device makes.
typedef struct cog_gfx_texture_shape {
    cog_gfx_texture_type type;
    cog_gfx_format format;
    cog_size size;    // mip 0's; the render callback's target's and a screen-sized one's change with the screen,
                      // atomically, a screen-sized one's {0, 0} until made
    uint32_t layers;  // array layers, a cube's 6 faces or a 3D texture's depth, at least 1; an atlas raises its own as
                      // it adds pages, atomically
    uint32_t mips;    // at least 1, a full chain counted
    uint32_t samples; // 1, or 4 for MSAA
    float screen_scale; // a screen-sized texture's, above 0: its size is the screen's times it; 0 for a fixed size
    bool render_target, storage;
    bool images; // written from decoded images, as an image texture and an atlas images go into are: on the web, where
                 // the browser copies one in by rendering it, a render target's usage too
} cog_gfx_texture_shape;

// Resolves desc into *shape, its defaults filled in: false, failing call with the field at fault, for a desc WebGPU
// forbids, or that cog does not build: a screen-sized texture that is no render target, is a cube, has mips or data.
// Data, if given, must be mip 0 of every layer.
bool cog_gfx_texture_resolve(const char *call, const cog_gfx_texture_desc *desc, cog_gfx_texture_shape *shape);

// The mips of a full chain down to 1 pixel for a texture whose longest side, its depth's included for 3D, is longest.
uint32_t cog_gfx_full_chain(uint32_t longest);

// Whether a texture of shape has its mips generated, each rendered from the one above: a colour format, neither
// compressed, integer nor depth, of one sample, and not 3D. False, with why, for the others; why may be NULL with a
// why_size of 0.
bool cog_gfx_mips_generated(const cog_gfx_texture_shape *shape, char *why, size_t why_size);

// How a format's texels are laid out in the data written into it: in blocks of block by block pixels, 4 for the
// compressed formats and 1 for the others, of block_bytes each.
typedef struct cog_gfx_format_layout {
    uint32_t block;       // 0 for NONE and no cog_gfx_format
    uint32_t block_bytes; // 0 for DEPTH24_STENCIL8, whose texels only the device knows
    bool writable;        // whether data can be written into it: never into DEPTH32F nor DEPTH24_STENCIL8
    bool readable;        // whether a texture of it is read back: the uncompressed colour formats and DEPTH32F
    bool compressed, depth, srgb;
} cog_gfx_format_layout;

cog_gfx_format_layout cog_gfx_format_layout_of(cog_gfx_format format);

// The blocks of layout across and down a region of size pixels, rounded up to whole blocks.
cog_size cog_gfx_blocks(cog_gfx_format_layout layout, cog_size size);

// The format's name in messages, as cog_gfx_format names it without its prefix: "RGBA8_SRGB"; "?" for none.
const char *cog_gfx_format_name(cog_gfx_format format);

// The size of shape's mip, in pixels, each side at least 1, and the layers it has: a 3D texture's depth halves with
// each mip as its sides do, the others' layers stay.
cog_size cog_gfx_mip_size(const cog_gfx_texture_shape *shape, uint32_t mip);
uint32_t cog_gfx_mip_layers(const cog_gfx_texture_shape *shape, uint32_t mip);

// A buffer, texture or sampler: what its create was given, and once made, its GPU object.
typedef struct cog_gfx_object {
    cog_gfx_kind kind;
    union {
        uint32_t usage; // a buffer's COG_GFX_BUFFER_* flags, never ALL; the main thread's once put
        cog_gfx_texture_shape texture;
        cog_gfx_sampler_desc sampler;
    };
    bool all_usages;  // a buffer created with COG_GFX_BUFFER_ALL, made without INDIRECT where the device lacks it
    const void *data; // the contents, copied, until made: NULL for none, a buffer's zero-filled
    size_t size;      // data's bytes; a buffer's size even without data
    // The main thread's, once made.
    void *gpu;  // WGPUBuffer, WGPUTexture or WGPUSampler
    void *view; // a texture's WGPUTextureView
    // cog_gfx_put's own.
    uint64_t handle;
    uint32_t refs;  // its handle's and its upload's, and each cog_gfx_object_hold's, atomically
    bool released;  // its handle let it go, atomically
    bool decoding;  // an image texture's until its file has decoded, under the held lock: its shape is not known yet,
                    // and its updates are held
    bool screen;    // the render callback's target, whose GPU objects the device swaps, and never unmade
    bool kept;      // an atlas's pages, set before its put: a device loss makes it again, empty, rather than losing it
    cog_gfx_made made; // listed while made, but the screen's
} cog_gfx_object;

// The resource types, which destroy with cog_gfx_release, and which tests read objects through.
extern const cog_resource_type cog_gfx_buffer_resource, cog_gfx_texture_resource, cog_gfx_sampler_resource;

// The texture handle holds once it is ready and made, the render callback's target's included: NULL while it is not,
// and for 0 and a failed one silently, and for a stale one, failing call. The main thread's.
cog_gfx_object *cog_gfx_texture_ready(cog_gfx_texture handle, const char *call);

// A pixel's bytes in an uncompressed colour format, or 0 for the depth and compressed formats, which an atlas or a
// colour target cannot have yet.
uint32_t cog_gfx_pixel_bytes(cog_gfx_format format);

// A new object of kind, from core_api->alloc, with a copy of size bytes from data unless data is NULL.
cog_gfx_object *cog_gfx_object_new(cog_gfx_kind kind, const void *data, size_t size);

// Puts object into res as core_api->resource_put does, PENDING, and queues its upload: res's handle, or 0, failing call.
uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call);

// cog_gfx_put for a part of another resource, put as core_api->resource_put_part puts it.
uint64_t cog_gfx_put_part(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call);

// Another reference to object, given up with cog_gfx_object_drop; the last one given up frees it.
void cog_gfx_object_hold(cog_gfx_object *object);
void cog_gfx_object_drop(cog_gfx_object *object);

// The layers WebGPU guarantees a texture, which bound an atlas's pages.
constexpr uint32_t cog_gfx_max_pages = 256;

// A write of pixels into a region of one mip of one layer, cube face or 3D slice of a texture, such as a sprite's into
// its atlas's page, or of bytes into a buffer at an offset. A texture whose layers were raised since it was made grows
// first, as cog_gfx_grow_texture grows it.
// On the web, a texture's write of a decoded image the browser holds, in place of data: the image, copied into the
// write's region at lead pixels from its top left, across and down, and the rest of the region filled from its edge
// pixels, or from its opposite edges where it wraps, as cog_gfx_fill_cell fills a cell; its channels kept in order,
// R or RG for a format of fewer.
typedef struct cog_gfx_bitmap_write {
    uint32_t bitmap; // a cog_gfx_image's browser image, decoded, which the write takes; 0 for none
    cog_size size;   // the image's
    int32_t lead;
    bool wrap;
} cog_gfx_bitmap_write;

typedef struct cog_gfx_write {
    cog_gfx_object *object; // the texture or the buffer written into
    uint64_t offset;        // a buffer's: where data goes, as data.size, a multiple of 4
    uint32_t mip, layer;
    int32_t x, y;
    cog_size size;    // in pixels, whole blocks in a compressed format, rounded up past the mip's edge
    const void *data; // tightly packed in the texture's format, rows of blocks in a compressed one; NULL writes nothing
    size_t bytes;     // data's
    cog_gfx_bitmap_write bitmap; // with data NULL, on the web: let go of once the write runs, made or not
    bool mips;        // in place of data: renders every mip below mip 0, of every layer, from the one above
    bool layer_mips;  // with data into mip 0 of a layer below cog_gfx_max_pages: once written, the layer's mips are
                      // generated with the frame, as cog_gfx_generate_written_mips generates them
    // Called on the main thread once written: ok, or not with why, as when the object was not made.
    void (*done)(void *payload, bool ok, const char *why);
    void *payload;
} cog_gfx_write;

// Resolves region, NULL for the whole of mip 0 of layer 0, for a write of bytes into a texture of shape: false, with
// why, for a region outside its mip or layer, off whole blocks, short of a depth texture's whole mip, of data of
// another size, or into a format or an MSAA texture no data is written into. Sets write's mip, layer, place and size.
bool cog_gfx_write_resolve(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region, size_t bytes,
                           cog_gfx_write *write, char *why, size_t why_size);

// A read of a texture: the region read, and the one copied, which holds it: the region itself, or for a depth texture,
// which WebGPU copies a whole mip at a time, its whole mip, the region cut from it once mapped; and a pixel's bytes.
typedef struct cog_gfx_read_plan {
    cog_gfx_texture_region region, copied;
    uint32_t pixel_bytes;
} cog_gfx_read_plan;

// Resolves region, NULL for the whole of mip 0 of layer 0, for a read of a texture of shape into *plan, its size {0, 0}
// made the whole mip: false, with why, for a format not readable, a multisampled texture, a mip or layer past the
// texture's, or a rectangle outside its mip.
bool cog_gfx_read_resolve(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region,
                          cog_gfx_read_plan *plan, char *why, size_t why_size);

// The update of texture handle, data copied: queued as cog_gfx_queue_write queues a write, after the uploads before
// it, its texture's included; or, while handle holds no texture yet and its id loads, or its id reloads and has not
// created into it yet, held until that create lands and queued after its upload, in order. A write cog_gfx_write_resolve
// refuses fails call, or, held, is logged once its texture lands. One into a texture that failed, or a handle holding
// none whose id does not load, does nothing.
void cog_gfx_queue_update(uint64_t handle, const cog_gfx_texture_region *region, cog_bytes data, const char *call);

// The generation of texture handle's mips, queued and held as cog_gfx_queue_update queues and holds an update, in
// order with them. A texture whose mips are not generated, as cog_gfx_mips_generated tells, fails call, or, held, is
// logged once it lands.
void cog_gfx_queue_mips(uint64_t handle, const char *call);

// cog_gfx_queue_update for buffer handle: data, copied, written at offset, both multiples of 4, which the caller
// checks. One ending past the buffer fails call, or, held, is logged once its buffer lands.
void cog_gfx_queue_buffer_update(uint64_t handle, uint64_t offset, cog_bytes data, const char *call);

// Queues write, copied with its data and holding its object, to run on the main thread after the uploads and writes
// queued before it, its object's upload among them: at step 2 of the next frame, or at once inside the render
// callback, waiting for the device as uploads do.
void cog_gfx_queue_write(const cog_gfx_write *write);

// cog_gfx_queue_write taking write's data, from core_api->alloc, rather than copying it.
void cog_gfx_queue_write_taking(const cog_gfx_write *write);

// Embeds "cog:textures/white", "cog:textures/black", "cog:textures/normal", the four "cog:samplers/*" and
// "cog:sprites/white" once, with core_api->resource_embed, each a 1×1 RGBA8 texture, a sampler or a white pixel's sprite in
// an atlas of its own as api.md's Resources table gives it, created by a loader of its own into its id's handle:
// embedded.c's, called by the texture, sampler and sprite gets, before they read an id.
COG_THREADSAFE void cog_gfx_embed_defaults(void);

// The types' destroy: releases object on the main thread at step 2 of the next frame, even from the render callback,
// so never while a frame's commands that may use it are encoded, and gives up its handle's reference.
void cog_gfx_release(void *object);

// Generates the mips of the layers written by layer_mips writes since the last call, each layer's once however many
// landed on it, so a frame's inserts into one atlas page cost one generation. The device calls it once a frame, after
// the render callback and before submitting its commands, so the frame draws with them. The main thread's.
void cog_gfx_generate_written_mips(void);

// For tests: how many times cog_gfx_generate_written_mips has generated each layer's mips, of any texture. The main
// thread's.
extern uint32_t cog_gfx_layer_mips_generated[cog_gfx_max_pages];

// Makes the uploads waiting for the device: device.c's, once it has made it.
void cog_gfx_upload_waiting(void);

// Passes (api.md, Passes and Drawing; architecture.md, Graphics, Passes and drawing), on the main thread. A pass is
// checked before anything is encoded, since one WebGPU validation error would lose the whole frame's commands.

// Where one attachment draws: a ready texture at a mip and a layer, an array layer, a cube face or a 3D slice; or, for
// a multisampled texture resolved, its only mip and layer, and the resolve texture at mip and layer.
typedef struct cog_gfx_attached {
    cog_gfx_object *texture; // NULL for an attachment unused
    uint32_t mip, layer;
    cog_gfx_object *resolve; // NULL for none
    bool keep;
    cog_vec4 clear;
} cog_gfx_attached;

// A pass as cog_gfx_pass_check resolved it: its attachments, the four colour ones then the depth one, what the
// pipelines drawing in it must match, and the size every attachment has.
constexpr int cog_gfx_depth_attached = 4;
typedef struct cog_gfx_pass_plan {
    cog_gfx_attached attached[5];
    cog_gfx_targets targets;
    cog_size size;
} cog_gfx_pass_plan;

// Resolves pass into *plan: false, drawing nothing, silently for one with no attachment and while a texture it names
// is not ready, as one whose id still loads; and failing call, naming the attachment at fault, for a stale texture,
// one without render_target, a depth format as a colour attachment or the reverse, a mip or layer out of range, a
// resolve of another format or size, into a 3D texture or from an unresolvable format or texture, attachments of
// different sizes or samples, more colour bytes a sample than WebGPU's 32, a depth clear outside 0 to 1, or two
// attachments writing one mip and layer.
bool cog_gfx_pass_check(const cog_gfx_pass *pass, cog_gfx_pass_plan *plan, const char *call);

// Whether rect, in pixels from the target's top left, has no negative size and lies inside a target of size: failing
// call if not.
bool cog_gfx_rect_inside(cog_rect rect, cog_size size, const char *call);

// Images (api.md, Textures; architecture.md, Graphics and External libraries): a PNG or JPEG file decoded into
// pixels. Natively stb_image decodes it, in stb_image.c, whose internal linkage keeps every call to it there, at once.
// On the web the browser decodes it, in web/image.c, off the main thread, and keeps what it decoded, which a write
// copies into its place on the GPU (cog_gfx_write's bitmap), so its pixels never reach the game's memory.
typedef struct cog_gfx_image {
    cog_size size;
    uint8_t *pixels; // natively: RGBA8, rows from the top, tightly packed, from core_api->alloc; NULL on the web
    // On the web, in pixels' place: cog.js's image, the browser's decode under way until it is DECODED, then what it
    // decoded; 0 before the decode starts, and natively.
    uint32_t browser_image;
} cog_gfx_image;

typedef enum cog_gfx_image_state {
    COG_GFX_IMAGE_DECODING,
    COG_GFX_IMAGE_DECODED,
    COG_GFX_IMAGE_FAILED,
} cog_gfx_image_state;

// The kind of image file is by its first bytes: "PNG", "JPEG", or NULL for neither.
const char *cog_gfx_image_kind(cog_bytes file);

// Decodes file into *image, all zero before the first call: grey in R, G and B, alpha opaque where the file has none,
// 16-bit channels in 8, and the pixels as stored, with no premultiplied alpha and no colour space applied. DECODING
// while the browser still decodes it, on the web alone, when it is called again with the same file and image until it
// is not; FAILED, with why, a phrase, for a file that is no PNG or JPEG, "not a PNG or JPEG", or that does not
// decode, such as a truncated one. What image holds is the caller's to let go of with cog_gfx_image_release, or to
// hand on. Any thread's.
cog_gfx_image_state cog_gfx_image_decode(cog_bytes file, cog_gfx_image *image, char *why, size_t why_size);

// Lets go of what image holds, its pixels or its browser image, and zeroes it. Any thread's.
void cog_gfx_image_release(cog_gfx_image *image);

// Whether file may be given to a create from an image, failing call if not: one empty, or NULL with a size.
bool cog_gfx_image_file_ok(cog_bytes file, const char *call);

// A texture from gfx_api->texture_create_image, image.c's, is put into its handle PENDING and decoding, with no upload
// queued, and its file decoded by a background job item, which then calls one of these, under the background budget.
// Decoded, it takes its image's size, RGBA8 or RGBA8_SRGB as it was made, and a full chain of mips, and its upload with
// the pixels, or with a write of its browser image after it, which it takes, and the generation of its mips, where it
// has more than one, are queued, then the updates held for it. Failed, it fails with why, logged with its id, and the
// updates held for it are dropped. Each gives up the upload's reference.
void cog_gfx_image_decoded(cog_gfx_object *texture, cog_gfx_image image);
void cog_gfx_image_failed(cog_gfx_object *texture, const char *why);

// For tests: while set, the background items of image textures and of sprites from images wait, decoding nothing,
// atomically.
extern bool cog_gfx_image_decodes_held;

// Packing (architecture.md, Graphics, Atlases): where sprites go on an atlas's page, above the GPU. A sprite takes a
// cell, its size with the padding around it on every side, so neighbours sit at least twice the padding apart. Cells
// are whole multiples of an alignment, and start on them, as does the sprite inside: the padding before it is rounded
// up to one, and the one after it at least the padding. An atlas of N mips aligns to 2^(N-1) pixels, so every sprite
// starts on a whole texel of its smallest level. The page is cut into shelves, rows from its top down, each cut into
// items from its left, as the Go engine's canvas atlas's shelf allocator cuts it: a cell goes onto the shelf it wastes
// the fewest rows of, an existing one before a new one cut from the empty rows below. A cell given back merges with
// the free items beside it, and its shelf, once empty, with the empty shelves beside it, so a page emptied takes a
// page-sized cell again.

typedef struct cog_gfx_shelf_item {
    int32_t x, width;
    bool taken;
} cog_gfx_shelf_item;

typedef struct cog_gfx_shelf {
    int32_t y, height;
    cog_gfx_shelf_item *items; // covering the shelf from its left, in order
    uint32_t count, capacity;
} cog_gfx_shelf;

// How a page is cut into cells: its side, the padding around each sprite, and the alignment, at least 1.
typedef struct cog_gfx_cells {
    int32_t page_size, padding, align;
} cog_gfx_cells;

// A sprite's cell: its size, and the pixels from its top left to the sprite's, across and down.
typedef struct cog_gfx_cell {
    cog_size size;
    int32_t lead;
} cog_gfx_cell;

// The cell of a sprite of size, both sides above 0, in *cell: false when it does not fit an empty page.
bool cog_gfx_cell_of(cog_gfx_cells cells, cog_size size, cog_gfx_cell *cell);

typedef struct cog_gfx_packer {
    cog_gfx_cells cells;
    cog_gfx_shelf *shelves; // covering the page from its top, in order
    uint32_t count, capacity;
} cog_gfx_packer;

// A packer of an empty square page cut into cells.
void cog_gfx_packer_init(cog_gfx_packer *packer, cog_gfx_cells cells);
void cog_gfx_packer_release(cog_gfx_packer *packer);

// Fills cell_pixels, cell's tightly packed, with a sprite of size from pixels, tightly packed, of pixel_bytes each, at
// the cell's lead, its padding copying the nearest of the sprite's edge pixels, corners included, so filtering at its
// edge reads only its own; or, wrap, the pixels the sprite repeated puts there, from its opposite edges, so filtering
// across the seam is right. Padding wider than the sprite repeats it, or its edge, again.
void cog_gfx_fill_cell(void *cell_pixels, cog_gfx_cell cell, const void *pixels, cog_size size, uint32_t pixel_bytes,
                       bool wrap);

// The sprite's pixel, across or down, of a sprite size pixels long, that its cell's pixel at, counted from the
// sprite's first, takes as cog_gfx_fill_cell fills it.
int32_t cog_gfx_cell_source(int32_t at, int32_t size, bool wrap);

// Takes a cell for a sprite of size, both sides above 0: true with the sprite's top left in *x and *y, its cell's lead
// in from the cell's; false when no free part of the page holds the cell.
bool cog_gfx_packer_place(cog_gfx_packer *packer, cog_size size, int32_t *x, int32_t *y);

// Gives back the cell of the sprite cog_gfx_packer_place placed at x, y, for later sprites.
void cog_gfx_packer_free(cog_gfx_packer *packer, int32_t x, int32_t y);

// An atlas's pages, a packer each, from the first: a cell goes onto the first page with room for it, and a page is
// added only when none has, up to max.
typedef struct cog_gfx_pages {
    cog_gfx_cells cells;
    cog_gfx_packer *packers; // a page's each, in order
    uint32_t count, max;
} cog_gfx_pages;

// Pages of one empty square page cut into cells, up to max pages. Their cells are read without the lock place takes.
void cog_gfx_pages_init(cog_gfx_pages *pages, cog_gfx_cells cells, uint32_t max);
void cog_gfx_pages_release(cog_gfx_pages *pages);

// Takes a cell for a sprite of size, both sides above 0, on the first page with room for it, adding a page when none
// has: true with its page in *page and the sprite's top left on it in *x and *y; false when it fits no page, even an
// empty one, or every one of max pages is full.
bool cog_gfx_pages_place(cog_gfx_pages *pages, cog_size size, uint32_t *page, int32_t *x, int32_t *y);

// Gives back the cell of the sprite cog_gfx_pages_place placed on page at x, y, for later sprites. Pages stay.
void cog_gfx_pages_free(cog_gfx_pages *pages, uint32_t page, int32_t x, int32_t y);

// Atlases (api.md, Atlases; architecture.md, Graphics, Atlases): pages, the layers of a 2D array texture whose handle,
// from core_api->new_resource_id, is put as the atlas's part, and never changes. A sprite inserted is placed at once, or,
// into an atlas whose id still loads, by a background job item once the atlas exists; its pixels are written after.
// A sprite from an image is placed by a background job item once the atlas exists and its file has decoded, through
// cog_gfx_image_decode, with cog_gfx_image_decodes_held holding it as it holds image textures. A sprite's updates are
// held until its first write is queued, then queued after it, in order. Its cell is given back once its handle has let
// it go and its writes have run, so no write of it lands on a later sprite's.
// A page added raises the texture's layers, and the write into it makes the GPU texture again with them, as
// cog_gfx_grow_texture does. A sprite's write fills its cell, as cog_gfx_fill_cell fills it. An atlas of N mips aligns
// its cells to 2^(N-1) pixels and pads its sprites by at least as many.

extern const cog_resource_type cog_gfx_atlas_resource, cog_gfx_sprite_resource;

// A device loss's part for atlases, cog_gfx_lose_made's, once their pages are made again, empty: every sprite whose
// pixels were written is to be refilled into its place, its updates held until then. A managed one is marked lost, so
// its id is requested again, and the reload's insert into its handle keeps it and writes its pixels again, failing it
// for pixels of another size; one whose pixels are made reads PENDING until a background job item has made them
// again. An unmanaged one stays as it is, empty, for the game to update. The main thread's.
void cog_gfx_atlases_lose(void);

// gfx_api->atlas_create for an atlas that is part of another resource, such as a font's, put as
// core_api->resource_put_part puts it into res, a handle from core_api->new_resource_id, which its owner destroys with
// itself. Refusals fail call.
cog_gfx_atlas cog_gfx_atlas_create_part(cog_resource res, const cog_gfx_atlas_desc *desc, const char *call);

// How atlas's sprites are sampled, as its desc gave it: LINEAR for 0, and for a stale atlas, failing the call.
cog_gfx_filter cog_gfx_atlas_get_filter(cog_gfx_atlas atlas);

// Makes a sprite's pixels, size's in its atlas's format, into pixels; NULL pixels once it never will again, so it can
// let go of payload.
typedef void (*cog_gfx_sprite_make_fn)(void *payload, void *pixels);

// gfx_api->atlas_insert for a sprite that is part of its atlas's owner, such as a font's glyph, put as
// core_api->resource_put_part puts it into res, a handle from core_api->new_resource_id, whose pixels a background job
// item makes with make: placed at once, reading PENDING until they are written, and made again into its place after
// each device loss, reading PENDING again until then. make is called with NULL exactly once, as the sprite goes or when
// the insert is refused. Refusals fail call.
cog_gfx_sprite cog_gfx_atlas_insert_part(cog_resource res, cog_gfx_atlas atlas, cog_size size,
                                         const cog_gfx_sprite_desc *desc, cog_gfx_sprite_make_fn make, void *payload,
                                         const char *call);

// What scene draws a sprite node with: the sprite's info, and its state in *state, as core_api->resource_object gives it. False
// for 0 silently, for a stale sprite failing call, and, silently, for a sprite not placed yet, its id, or its atlas's,
// still loading, and for one that failed.
bool cog_gfx_sprite_placed(cog_gfx_sprite sprite, const char *call, cog_gfx_sprite_info *info,
                           cog_resource_state *state);

// Fonts (api.md, Fonts; architecture.md, Graphics, Fonts). A face is a font file as stb_truetype reads it, in
// stb_truetype.c, whose internal linkage keeps every call to it there; one face serves any number of threads at once.
// A font, font.c's, is a resource holding a face, its metrics, its rendering and an R8 atlas of its own, part of it,
// without mips, filtered NEAREST for a pixel font and LINEAR otherwise, and the fallback its chain goes on to. A
// glyph, by its font and glyph index, its own or a fallback's, is rasterized in the font's rendering at its raster
// size the first time it is asked for, by a background job item, into a sprite inserted into the font's atlas.
// "cog:fonts/default", JetBrains Mono's Latin-1 subset embedded from vendor/, is embedded with core_api->resource_embed by
// the first font call.

typedef struct cog_gfx_face cog_gfx_face;

// Reads file as a font, which must outlive the face: NULL with why, a phrase, when stb_truetype cannot read it. The
// table directory is checked to lie inside the file; the tables themselves are trusted (architecture.md, Errors, Data).
cog_gfx_face *cog_gfx_face_open(cog_bytes file, char *why, size_t why_size);
void cog_gfx_face_close(cog_gfx_face *face);

// The face's metrics from its hhea table, in ems: ascent above the baseline and descent below it, both positive, and
// the line height, the two and the line gap.
cog_gfx_font_metrics cog_gfx_face_metrics(const cog_gfx_face *face);

// How many glyphs the face has, its glyph indices running from 0 below it; and the glyph index of a Unicode code point
// in its character map, 0, the missing glyph, for one it lacks.
uint32_t cog_gfx_face_glyph_count(const cog_gfx_face *face);
uint32_t cog_gfx_face_glyph_index(const cog_gfx_face *face, uint32_t codepoint);

// How far glyph moves the pen, in ems, from the face's hmtx table: 0 for a glyph index it lacks.
float cog_gfx_face_advance(const cog_gfx_face *face, uint32_t glyph);

// How far the face's kerning moves glyph right's pen when it follows glyph left, in ems, negative to close them up:
// from its GPOS table's pair adjustments, or its kern table where it has no GPOS table; 0 for a pair it does not kern
// and a glyph index it lacks.
float cog_gfx_face_kern(const cog_gfx_face *face, uint32_t left, uint32_t right);

// A glyph rasterized at raster_size pixels to the em, in its box: the pixels its outline touches, grown by a padding
// on every side.
typedef struct cog_gfx_glyph_raster {
    cog_size size;   // {0, 0} for a glyph that draws nothing, such as a space, and for a glyph index the face lacks
    int32_t x, y;    // its top left pixel from the pen on the baseline, +Y down
    uint8_t *pixels; // size.w × size.h bytes, row by row, from core_api->alloc, the caller's to free; NULL for none
} cog_gfx_glyph_raster;

// glyph's box alone, padded by padding, its pixels NULL: what layout needs, at once.
cog_gfx_glyph_raster cog_gfx_face_box(const cog_gfx_face *face, uint32_t glyph, float raster_size, int32_t padding);

// An SDF's byte on the outline's edge: above it inside, below it outside.
constexpr uint8_t cog_gfx_sdf_edge = 128;

// The padding of an SDF of spread pixels: the field reaches spread pixels beyond the outline, so ends inside its box.
static inline int32_t cog_gfx_sdf_padding(float spread) {
    return (int32_t)__builtin_ceilf(spread);
}

// glyph's SDF: stb_truetype's coverage raster at twice raster_size, thresholded at half, gives each pixel its signed
// distance to the edge through an exact distance transform, averaged over the 2 × 2 pixels of each SDF pixel, never
// stbtt_GetGlyphSDF, which breaks CFF outlines and leaves seams where contours overlap. It reads cog_gfx_sdf_edge on
// the edge, falling to 0 spread pixels outside it and rising to 255 spread pixels inside it, in a box padded by
// cog_gfx_sdf_padding(spread).
cog_gfx_glyph_raster cog_gfx_face_sdf(const cog_gfx_face *face, uint32_t glyph, float raster_size, float spread);

// glyph's antialiased coverage, 255 inside, in a box padded by padding.
cog_gfx_glyph_raster cog_gfx_face_coverage(const cog_gfx_face *face, uint32_t glyph, float raster_size,
                                           int32_t padding);

// The distance transform of cog_gfx_face_sdf, sdf.c's: from coverage, 2 × size.w by 2 × size.h bytes, writes size.w
// × size.h SDF bytes of spread SDF pixels into sdf.
void cog_gfx_sdf_from_coverage(const uint8_t *coverage, cog_size size, float spread, uint8_t *sdf);

extern const cog_resource_type cog_gfx_font_resource;

// What rasterizes a font's glyphs: its face, NULL for 0 and a font that failed, which stays valid until the font is
// destroyed; its rendering; the pixels to its em, 48 by default for SDF and 16 otherwise; and the spread of its SDF,
// in pixels.
typedef struct cog_gfx_font_face {
    const cog_gfx_face *face;
    cog_gfx_font_rendering rendering;
    float raster_size;
    float spread;
} cog_gfx_font_face;
cog_gfx_font_face cog_gfx_font_get_face(cog_gfx_font font);

// glyph of how.face as a font rasterizes it, at how.raster_size in how.rendering: its SDF of how.spread; its coverage
// for BITMAP; and for PIXEL its coverage thresholded at half, 255 or 0, with the pen and the baseline on whole
// pixels. A fallback's glyph is rasterized with its own face and the font's rendering and sizes.
cog_gfx_glyph_raster cog_gfx_font_face_raster(cog_gfx_font_face how, uint32_t glyph);

// glyph's box alone, padded as cog_gfx_font_face_raster pads it: by cog_gfx_sdf_padding for SDF, by nothing otherwise.
cog_gfx_glyph_raster cog_gfx_font_face_box(cog_gfx_font_face how, uint32_t glyph);

// The sprite of font's own glyph, by its glyph index, at once and the same each time. The first ask inserts it into
// the font's atlas, placed and reading PENDING, its pivot on the pen at the baseline, and starts a background job item
// rasterizing it, which is then uploaded. 0 for a glyph that draws nothing, such as a space, for a glyph index the font
// lacks or one with no room left in the atlas, and for 0 and a font that failed.
cog_gfx_sprite cog_gfx_font_glyph(cog_gfx_font font, uint32_t glyph);

// The per-character step of layout (architecture.md, Graphics, Fonts): a character of a line of font's text, placed at
// a pen. Its glyph comes from the first font of font's chain of fallbacks that has it, skipping destroyed and failed
// ones, or is font's own missing glyph when none has it; its sprite is in font's own atlas, rasterized as font
// rasterizes its own, and kept by the font it comes from and its glyph index. Its advance and its box are that font's,
// at font's raster size. A pixel font's pen and baseline, and so its glyph, land on whole design pixels, ems times its
// raster size, and its advance is a whole number of them.
typedef struct cog_gfx_font_char {
    cog_gfx_sprite sprite; // as cog_gfx_font_glyph gives one: 0 for a glyph that draws nothing
    cog_gfx_font font;     // the font of the chain its glyph comes from
    uint32_t glyph;        // its glyph index there, 0 for the missing glyph
    cog_vec2 pen;          // where it is placed: the pen given, on the nearest whole design pixel for a pixel font
    float advance;         // in ems, from pen to the next character's
    cog_rect rect;         // the sprite's, in ems from the line's start, +Y up; {pen, advance wide, 0 high} for none
} cog_gfx_font_char;

// codepoint of font's text placed at pen, in ems from the line's start on its baseline, +Y up; all 0 for 0 and a font
// that failed, and a stale font fails call. From any thread.
cog_gfx_font_char cog_gfx_font_place_char(cog_gfx_font font, uint32_t codepoint, cog_vec2 pen, const char *call);

// How far the kerning moves right's pen when font places it after left, in ems: the kerning of the font of the chain
// both come from, 0 when they come from two or either is all 0, and on whole design pixels for a pixel font. From any
// thread; a stale font fails call.
float cog_gfx_font_kern(cog_gfx_font font, cog_gfx_font_char left, cog_gfx_font_char right, const char *call);

// The code point UTF-8 text starts with, moving text past it: U+FFFD for a byte that starts none, which it moves past.
uint32_t cog_gfx_next_codepoint(const char **text);

// The character UTF-8 text starts with, moving text past it, and its first code point (architecture.md, Graphics,
// Fonts): a code point with the combining marks, Mn, after it, which a control character, a line break included,
// keeps none of. A mark with no code point before it to keep it, at the text's start or after a control character,
// is a character of its own.
uint32_t cog_gfx_next_character(const char **text);

// For tests: how many glyphs have been rasterized for fonts' atlases, atomically.
extern uint32_t cog_gfx_glyphs_rasterized;

// Texts (api.md, Fonts; architecture.md, Graphics, Fonts), text.c's: a font, a string and a style, laid out by
// gfx_api->font_layout_text on the main thread, at step 2 of the next frame after its create or update, or at once
// inside the render callback, or at step 2 of the first frame after its font's id has loaded. Its layout waits there
// until none of its glyphs is pending, and then becomes whole: the layout the text draws, which its first turns READY.
// One whole layout replaces the one before, so an update keeps the layout before until the new one is whole. A font
// that failed, or went, fails the text, logged.
extern const cog_resource_type cog_gfx_text_resource;

// A place a caret stands in a text's layout: before a character, at the text's end, or at the end of a line broken
// inside a word, after its last character.
typedef struct cog_gfx_caret_place {
    uint32_t offset; // the character's byte offset, the string's length at its end, or the next line's first
    uint32_t line;   // the line it is on, from 0 at the top
    float x;         // its pen, the place's own character's kerning taken, in the block placed, in the text's units
} cog_gfx_caret_place;

// A text's whole layout, which never changes once whole: its glyphs, and its caret places, every character's start
// and the text's end, by offset and so line by line, every line holding one at least, the last line's last. A line
// broken inside a word ends with a place at the offset the next line starts at, which stands for that next line's
// start: the last place at or before an offset is the one it stands for.
typedef struct cog_gfx_text_layout {
    cog_gfx_font font;            // the text's font, which laid it out
    uint64_t generation;          // 1 for the text's first whole layout, and one more for each after
    uint32_t refs;                // its text's and each cog_gfx_text_hold_layout's, atomically
    float top, line_height;       // its block's top, +Y up, and each line's height, in the text's units
    uint32_t place_count;         // 0 only where its font failed or went before it was laid out
    cog_gfx_caret_place *places;  // after its glyphs, in the same allocation
    uint32_t count;
    cog_gfx_text_glyph glyphs[];  // as gfx_api->font_layout_text gives them
} cog_gfx_text_layout;

// The whole layout text draws, held until cog_gfx_text_layout_drop: NULL before its first, and for 0, a failed text
// silently and a stale one, failing call. *settled says whether no other is to come for what it was last asked for:
// its whole layout is of the string, style and composition last given, or it failed. From any thread; NULL is dropped
// silently.
const cog_gfx_text_layout *cog_gfx_text_hold_layout(cog_gfx_text text, const char *call, bool *settled);
void cog_gfx_text_layout_drop(const cog_gfx_text_layout *layout);

// How many whole layouts texts have taken so far, across every text, atomically: a reader that sees it unmoved knows
// no text has a new one.
uint64_t cog_gfx_text_layouts_made(void);

// Whether a glyph of layout from *from on is pending, as until it is uploaded, or again after a device loss until its
// font has rasterized it again; *from moves past the glyphs before it that are not, a failed one drawn as none.
bool cog_gfx_text_layout_pending(const cog_gfx_text_layout *layout, uint32_t *from);

// The device's, all the main thread's. Whether it has been made; whether the render callback runs; and making and
// releasing an object's GPU object: false with the device's reason in why when it refused it.
constexpr size_t cog_gfx_why_size = 512;
bool cog_gfx_has_device(void);
bool cog_gfx_rendering(void);
bool cog_gfx_make(cog_gfx_object *object, char why[cog_gfx_why_size]);
void cog_gfx_unmake(cog_gfx_object *object);

// Writes write's data into its texture, or its buffer, made: false with the device's reason in why when it refused it.
// The device's.
bool cog_gfx_write_texture(const cog_gfx_write *write, char why[cog_gfx_why_size]);
bool cog_gfx_write_buffer(const cog_gfx_write *write, char why[cog_gfx_why_size]);

// Renders every mip of texture, made, below mip 0, of count layers from layer, from the one above, in commands of its
// own submitted at once, so in order with the writes before and after it: false with the device's reason in why when
// it refused it. Its mips must be generated, as cog_gfx_mips_generated tells. The device's.
bool cog_gfx_generate_mips(cog_gfx_object *texture, uint32_t layer, uint32_t count, char why[cog_gfx_why_size]);

// Makes texture's GPU texture, made, again with the layers it now has, if it was made with fewer: an array of more
// layers, every level of the layers it had copied in, swapped in under the same object, and so the same handle, while
// the old one goes once the GPU is done with it, and so its view: a bind group made with the old view still draws from
// the old texture, so the cached bind groups holding the object are dropped, to be made again with the new. False with
// the device's reason in why when it refused it, the old one kept. The device's.
bool cog_gfx_grow_texture(cog_gfx_object *texture, char why[cog_gfx_why_size]);

// Screen-sized textures (api.md, Textures; architecture.md, Graphics, Resources), screen.c's, all the main thread's.
// A texture created with size {0, 0} is made at the screen's size, as the window last reported it, or a test's
// offscreen target, times its screen_scale, and from then on follows the screen: as each frame's target is acquired,
// before the render callback, one whose size the screen's no longer gives is made again at the new size under the
// same object, and so the same handle, its contents cleared, while the old GPU texture goes once the GPU is done with
// it. Unmaking the old one drops the cached bind groups holding the object, as cog_gfx_grow_texture does, so a draw
// binding it by its handle samples the new.

// The size of a texture following a screen of screen pixels at scale: each side scaled and rounded, at least 1.
cog_size cog_gfx_screen_scaled(cog_size screen, float scale);

// Whether object is a texture following the screen.
static inline bool cog_gfx_screen_sized(const cog_gfx_object *object) {
    return object->kind == COG_GFX_KIND_TEXTURE && object->texture.screen_scale > 0;
}

// Makes object, a texture following the screen, as cog_gfx_make does, at the screen's size as the window last
// reported it, and follows the screen with it until cog_gfx_unfollow_screen.
bool cog_gfx_make_screen_sized(cog_gfx_object *object, char why[cog_gfx_why_size]);
void cog_gfx_unfollow_screen(cog_gfx_object *object); // object released

// Makes again the textures following the screen whose size screen, the size of the frame's target, no longer gives,
// while it has an area: the device's, as it acquires a frame's target. One the device refuses is logged with its
// handle and left unmade, so its draws draw nothing.
void cog_gfx_follow_screen(cog_size screen);

// For tests: how many times a texture following the screen has been made again, atomically.
extern uint32_t cog_gfx_screen_remakes;

// Readbacks (api.md, Readback; architecture.md, Graphics, Readback). The device starts one in the render callback,
// copying a texture's region or a buffer's range into a staging buffer the frame's commands fill, and lands it on the
// main thread once that buffer is mapped, its rows tightly packed; polls, gets and closes come from any thread. A
// readback has two references: its handle's, which closing gives up, and its copy's, which landing gives up. The last
// to give up its reference frees it, so closing a pending readback abandons it.
typedef struct cog_gfx_readback_object cog_gfx_readback_object;

// A new pending readback, in a new handle given in handle.
cog_gfx_readback_object *cog_gfx_readback_start(cog_gfx_readback *handle);

// Lands readback with data, from core_api->alloc, which it takes; with no data, FAILED. Gives up the copy's reference.
void cog_gfx_readback_land(cog_gfx_readback_object *readback, cog_bytes data);

// ---- The api (architecture.md, Plugins): the functions cog_gfx_plugin puts in gfx's api, api.c's, each named gfx_ and
// its field, in the struct's order. gfx's own code calls them directly; every other module through gfx_api,
// src/gfx/api.h's.
bool gfx_is_format_supported(cog_gfx_format format);
cog_gfx_format gfx_get_screen_format(void);
void gfx_on_lost(cog_event_fn fn, void *payload);
cog_gfx_buffer gfx_buffer_create(cog_resource res, uint32_t usage, cog_bytes data);
void gfx_buffer_update(cog_gfx_buffer buffer, uint64_t offset, cog_bytes data);
cog_gfx_buffer gfx_buffer_get(const char *id);
void gfx_buffer_destroy(cog_gfx_buffer buffer);
cog_gfx_texture gfx_texture_create(cog_resource res, const cog_gfx_texture_desc *desc);
cog_gfx_texture gfx_texture_create_image(cog_resource res, cog_bytes file, bool linear);
void gfx_texture_update(cog_gfx_texture texture, const cog_gfx_texture_region *region, cog_bytes data);
void gfx_texture_generate_mips(cog_gfx_texture texture);
cog_size gfx_texture_get_size(cog_gfx_texture texture);
cog_resource_state gfx_texture_get_state(cog_gfx_texture texture);
cog_gfx_texture gfx_texture_get(const char *id);
void gfx_texture_destroy(cog_gfx_texture texture);
cog_gfx_sampler gfx_sampler_create(cog_resource res, const cog_gfx_sampler_desc *desc);
cog_gfx_sampler gfx_sampler_get(const char *id);
void gfx_sampler_destroy(cog_gfx_sampler sampler);
cog_gfx_atlas gfx_atlas_create(cog_resource res, const cog_gfx_atlas_desc *desc);
cog_gfx_texture gfx_atlas_get_texture(cog_gfx_atlas atlas);
cog_gfx_atlas gfx_atlas_get(const char *id);
void gfx_atlas_destroy(cog_gfx_atlas atlas);
cog_gfx_sprite gfx_atlas_insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                                const cog_gfx_sprite_desc *desc);
cog_gfx_sprite gfx_atlas_insert_image(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
                                      const cog_gfx_sprite_desc *desc);
cog_gfx_sprite gfx_sprite_get(const char *id);
void gfx_sprite_update(cog_gfx_sprite sprite, cog_bytes pixels);
void gfx_sprite_destroy(cog_gfx_sprite sprite);
cog_gfx_sprite_info gfx_sprite_get_info(cog_gfx_sprite sprite);
cog_resource_state gfx_sprite_get_state(cog_gfx_sprite sprite);
cog_gfx_font gfx_font_create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc);
cog_gfx_font gfx_font_get(const char *id);
void gfx_font_destroy(cog_gfx_font font);
void gfx_font_set_fallback(cog_gfx_font font, cog_gfx_font fallback);
cog_gfx_atlas gfx_font_get_atlas(cog_gfx_font font);
cog_resource_state gfx_font_get_state(cog_gfx_font font);
void gfx_font_preload(cog_gfx_font font, const char *text);
cog_gfx_font_metrics gfx_font_get_metrics(cog_gfx_font font);
uint32_t gfx_font_layout_text(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                              cog_gfx_text_glyph *glyphs, uint32_t max_glyphs);
cog_gfx_text gfx_text_create(cog_resource res, cog_gfx_font font, const char *string, const cog_gfx_text_style *style);
void gfx_text_update(cog_gfx_text text, const char *string, const cog_gfx_text_style *style);
void gfx_text_destroy(cog_gfx_text text);
cog_resource_state gfx_text_get_state(cog_gfx_text text);
cog_gfx_text_info gfx_text_get_info(cog_gfx_text text);
cog_rect gfx_text_get_caret(cog_gfx_text text, uint32_t byte_offset);
uint32_t gfx_text_get_offset_at(cog_gfx_text text, cog_vec2 point);
cog_gfx_text_line gfx_text_get_line(cog_gfx_text text, uint32_t byte_offset);
void gfx_text_set_composition(cog_gfx_text text, uint32_t byte_offset, const char *utf8);
cog_gfx_shader gfx_shader_create(cog_resource res, const char *wgsl, const char *const *defines, uint32_t define_count);
cog_gfx_shader gfx_shader_get(const char *id);
cog_resource_state gfx_shader_get_state(cog_gfx_shader shader);
void gfx_shader_destroy(cog_gfx_shader shader);
cog_gfx_pipeline gfx_pipeline_create(cog_resource res, const cog_gfx_pipeline_desc *desc);
cog_gfx_pipeline gfx_pipeline_get(const char *id);
cog_resource_state gfx_pipeline_get_state(cog_gfx_pipeline pipeline);
void gfx_pipeline_destroy(cog_gfx_pipeline pipeline);
void gfx_pass_begin(const cog_gfx_pass *pass);
void gfx_pass_end(void);
void gfx_set_pipeline(cog_gfx_pipeline pipeline);
void gfx_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count);
void gfx_set_index_buffer(cog_gfx_buffer buffer, cog_gfx_index_format format);
void gfx_set_binding(cog_gfx_slot slot, cog_gfx_bind bind);
void gfx_set_group(uint32_t group, const cog_gfx_bind *binds, uint32_t count);
void gfx_set_viewport(cog_rect rect);
void gfx_set_scissor(cog_rect rect);
void gfx_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t instance_count);
void gfx_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t instance_count);
void gfx_draw_indirect(cog_gfx_buffer buffer, uint64_t offset);
void gfx_draw_indexed_indirect(cog_gfx_buffer buffer, uint64_t offset);
void gfx_dispatch(uint32_t x, uint32_t y, uint32_t z);
void gfx_dispatch_indirect(cog_gfx_buffer buffer, uint64_t offset);
cog_gfx_readback gfx_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *region);
cog_gfx_readback gfx_read_buffer(cog_gfx_buffer buffer, uint64_t offset, uint64_t size);
cog_gfx_readback_state gfx_readback_poll(cog_gfx_readback readback);
cog_bytes gfx_readback_get_data(cog_gfx_readback readback);
void gfx_readback_close(cog_gfx_readback readback);

#endif // COG_GFX_H
