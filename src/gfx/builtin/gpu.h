// gfx's GPU private header: what its sources share through webgpu.h on every system, the web's cog.js included, and
// what its tests reach. Each system gives the calls of the device's section; the rest is shared code. All of it is the
// main thread's.

#ifndef COG_GFX_GPU_H
#define COG_GFX_GPU_H

#include "gfx/builtin/gfx.h"
#include "webgpu.h"

// ---- The device, each system's

// The device and its queue, NULL until cog_gfx_open_window or cog_gfx_open_offscreen has made it, and on the web until
// the browser has given it.
WGPUDevice cog_gfx_device(void);
WGPUQueue cog_gfx_queue(void);

// Whether the device makes buffers of INDIRECT usage, which wgpu makes only where the adapter has its
// INDIRECT_EXECUTION downlevel flag, as the iOS Simulator's Metal has not: natively asked as each device is made, the
// one made after a loss included; on the web always, as every browser's WebGPU has indirect buffers.
bool cog_gfx_makes_indirect_buffers(void);

// Catches the device's errors from here to cog_gfx_caught or cog_gfx_object_caught, which ends the catch. Natively the
// device answers at once: cog_gfx_caught is false, with the first error's message in why, if an error came. On the
// web the answer comes in a later frame, from wgpuInstanceProcessEvents: cog_gfx_caught is true, and an error that
// came is logged then.
void cog_gfx_catch_errors(void);
bool cog_gfx_caught(char why[cog_gfx_why_size]);

// Ends the catch as cog_gfx_caught does, for what was made or written into object since, first filling object with
// fill, if given, where its GPU object was made. Natively object is filled only once the device took it, since one it
// refused cannot be, and it is false, with the first error's message in why, if an error came. On the web object is
// filled inside the catch, so filling one the device refused raises no error of its own, and it is true; if an error
// came, refused is called then with object and the error's message, unless object no longer holds the GPU object it
// held at the call, as once released, unmade or made again. Object is held until the answer.
bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*refused)(cog_gfx_object *object, const char *why), char why[cog_gfx_why_size]);

#if defined(__wasm__)
// On the web alone: copies write's bitmap into its texture's region, as cog_gfx_bitmap_write says, inside the catch
// cog_gfx_write_texture makes; false, with why, where the browser refused it at once.
bool cog_gfx_copy_bitmap(const cog_gfx_write *write, char why[cog_gfx_why_size]);
#endif

// Whether the device is lost, or being destroyed to be made again: a frame then submits nothing, and a readback's copy
// that fails is not logged. On the web, never yet.
bool cog_gfx_device_lost(void);

// ---- The device's answers (error_scopes.c)

// What the device answered about objects made inside error scopes: natively it answers as each scope is popped, and
// on the web cog.js delivers its answers from wgpuInstanceProcessEvents, at a later frame's acquire. A shader on the
// web also awaits its compilation info, whose first error gives the line in its module that the error scope's message
// lacks. The owner reads an answer once cog_gfx_answered tells it has come in full, and releases it, before then too:
// an answer released early frees itself as its last part comes.
typedef struct cog_gfx_answer {
    uint32_t awaited;    // the parts still to come
    bool released;       // let go of by its owner before it came in full
    WGPUErrorType error; // the first error the scopes caught, NoError for none
    char *message;       // its message, NULL for none
    // The first error in a shader's compilation info, on the web: its message, NULL for none, and where in the module
    // it points, from 1.
    char *compilation_message;
    uint32_t line, column;
} cog_gfx_answer;

// An answer awaiting nothing yet, to pop scopes into.
cog_gfx_answer *cog_gfx_answer_create(void);

// Pops the device's last count error scopes into answer, which then awaits them.
void cog_gfx_answer_pop_scopes(cog_gfx_answer *answer, WGPUDevice device, uint32_t count);

#if defined(__wasm__)
// On the web alone, since wgpu-native panics there: asks for module's compilation info into answer, which then awaits
// it.
void cog_gfx_answer_request_compilation(cog_gfx_answer *answer, WGPUShaderModule module);
#endif

static inline bool cog_gfx_answered(const cog_gfx_answer *answer) {
    return answer->awaited == 0;
}

// Frees answer, or has it freed as its last part comes. NULL does nothing.
void cog_gfx_answer_release(cog_gfx_answer *answer);

// For tests: the answers not freed yet, each from its creation until its owner has read and released it, or until its
// last part has come once released early: on the web, a shader's or a pipeline's until it is ready or failed.
uint32_t cog_gfx_unread_answer_count(void);

// The name of an error type, as messages give it: "validation", "out of memory", "internal" or "unknown".
const char *cog_gfx_error_name(WGPUErrorType type);

// ---- Shaders (gpu_shader.c)

// A compiled shader's GPU objects: its module, a bind group layout for each group from 0 to its last, a skipped one
// empty, its uniform buffers taking dynamic offsets as cog_gfx_order_bindings tells, and the pipeline layout of them
// all that every pipeline made from it shares. A group's layout is shared with every other shader declaring the group
// identically, so their bind groups are interchangeable. Until the device has answered, answer awaits it.
struct cog_gfx_shader_gpu {
    WGPUShaderModule module;
    WGPUPipelineLayout layout;
    cog_gfx_answer *answer; // NULL once answered
    uint32_t group_count;
    WGPUBindGroupLayout groups[];
};

// The layout entry of a reflected binding: visible to the fragment and compute stages if it is written, as
// cog_wgsl_writable tells, and to every stage if not; a buffer of no minimum size; an f32 texture filterable unless it
// is multisampled; and a plain sampler filtering.
WGPUBindGroupLayoutEntry cog_gfx_layout_entry(const cog_wgsl_binding *binding);

// For tests: how many distinct bind group layouts the shaders alive now hold.
uint32_t cog_gfx_shared_layout_count(void);

// ---- Pipelines (gpu_pipeline.c)

// A made pipeline's GPU objects: the render pipeline, or the compute one, and a hold on each of its shader's bind group
// layouts, which its draws' bind groups are made with. A strip's also holds its shader's module and pipeline layout,
// which its indexed draws make it again with, once for each index format. Until the device has answered, answer awaits
// it.
struct cog_gfx_pipeline_gpu {
    WGPURenderPipeline pipeline;  // NULL for a compute pipeline
    WGPUComputePipeline compute;  // NULL for a render pipeline
    WGPUShaderModule module;      // a strip's, NULL for any other
    WGPUPipelineLayout layout;    // a strip's, NULL for any other
    WGPURenderPipeline strips[2]; // a strip's for indices in each cog_gfx_index_format, NULL until first drawn
    cog_gfx_answer *answer;       // NULL once answered
    uint32_t group_count;
    WGPUBindGroupLayout groups[];
};

// Counts, where profiling is on, a pipeline as the device is asked to make it.
void cog_gfx_count_pipeline_made(void);

// The index format of indices in format.
static inline WGPUIndexFormat cog_gfx_index_format_of(cog_gfx_index_format format) {
    return format == COG_GFX_INDEX_U16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
}

// desc's render pipeline from module and layout, made on device: a strip's drawn indexed with indices in strip_format,
// or not indexed for Undefined. A depth-only one, with no fragment entry point, has no fragment stage, or, with colour
// targets, an empty one writing none of them.
WGPURenderPipeline cog_gfx_make_render_pipeline(WGPUDevice device, const cog_gfx_pipeline_desc *desc,
                                                WGPUShaderModule module, WGPUPipelineLayout layout,
                                                WGPUIndexFormat strip_format);

// ---- Buffers, textures and samplers (gpu_objects.c)

// The feature a compressed format needs, 0 for an uncompressed one, and its WebGPU name.
WGPUFeatureName cog_gfx_format_feature(cog_gfx_format format);
const char *cog_gfx_feature_name(WGPUFeatureName feature);

// The device's texture format of format, Undefined for none.
WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format);

// What the device makes a texture of shape as, which needs no adapter: its dimension, 3D or else 2D, a cube's six
// faces as layers in WebGPU's order, +X, -X, +Y, -Y, +Z, -Z; its layers or depth, mips and samples; and its usages,
// every texture's sampled, copied from and written into but a multisampled one's, which is never copied, and a render
// target's and a storage texture's besides. Its view is the whole of it, of the type's dimension.
WGPUTextureDescriptor cog_gfx_texture_descriptor(const cog_gfx_texture_shape *shape);
WGPUTextureViewDescriptor cog_gfx_texture_view_descriptor(const cog_gfx_texture_shape *shape);

// Makes a GPU buffer of descriptor on device, NULL where the device made none, and releases it, given the size it was
// made with: every one of gfx's own but those that measure the GPU's time, its bytes counted where profiling is on.
WGPUBuffer cog_gfx_make_gpu_buffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor);
void cog_gfx_release_gpu_buffer(WGPUBuffer buffer, uint64_t size);

// Counts, where profiling is on, a write of bytes into a buffer or a texture.
void cog_gfx_count_write(uint64_t bytes);

// Makes texture's GPU texture as its shape gives it, into texture->gpu, and its view, given.
void cog_gfx_make_texture(cog_gfx_object *texture);
WGPUTextureView cog_gfx_make_view(const cog_gfx_object *texture);

// For tests: how many of buffers' GPU buffers the device has made, and how many of them it has released, atomically.
extern uint32_t cog_gfx_gpu_buffers_made, cog_gfx_gpu_buffers_released;

// ---- Frames and passes (gpu_frame.c)

// Starts a frame drawing into target, whose texture, screen's, is acquired, the textures following the screen made at
// its size first: the render callback runs until cog_gfx_frame_end, which ends a pass it left begun, and, if submit,
// copies the target for each frame asked for, submits the frame's commands, after the uniform memory its data bindings
// wrote and the mips of the layers written, and maps its readbacks' copies unless a test holds them: true if it mapped
// any.
cog_gfx_texture cog_gfx_frame_begin(const cog_gfx_object *screen, cog_gfx_texture target);
bool cog_gfx_frame_end(bool submit);

// The encoder of the pass begun: NULL outside one, and while the one begun draws nothing, refused or waiting for a
// texture.
WGPURenderPassEncoder cog_gfx_pass_begun(void);

// Tells that something is drawn in the pass begun, so that Metal resolves all of it (gpu_frame.c).
void cog_gfx_tell_drawn(void);

// The frame's command encoder, which passes and compute dispatches are encoded into in turn: NULL outside the render
// callback.
WGPUCommandEncoder cog_gfx_frame_encoder(void);

// Forgets what the pass begun was given, so that its next draw gives it everything: as a pass begins, which starts with
// nothing set, and once a bind group is dropped, whose address another may take (gpu_draw.c).
void cog_gfx_forget_pass_state(void);

// ---- The GPU's time (native/gpu_time.c)

// Starts measuring a frame, unless the earlier ones' answers are still on their way; gives what its next pass is begun
// with, NULL where it is not measured, as without profiling; encodes, after its last pass, the copy of its timestamps,
// or on Metal of those of the earlier frames the GPU has finished; and, once it is submitted, asks for those copied,
// for cog.gpu to be told as they come. On the web none of it is there.
#if defined(__wasm__)
static inline void cog_gfx_begin_gpu_measure(void) {}
static inline const WGPUPassTimestampWrites *cog_gfx_measure_pass(void) {
    return nullptr;
}
static inline void cog_gfx_encode_gpu_measure(WGPUCommandEncoder) {}
static inline void cog_gfx_read_gpu_measure(void) {}
#else
void cog_gfx_begin_gpu_measure(void);
const WGPUPassTimestampWrites *cog_gfx_measure_pass(void);
void cog_gfx_encode_gpu_measure(WGPUCommandEncoder encoder);
void cog_gfx_read_gpu_measure(void);

// Makes, on the device just made, what frames are measured with, in place of what the one before had: nothing where the
// device has no timestamps, which it is asked for only with profiling on.
void cog_gfx_make_gpu_measures(void);
#endif

// ---- The frame's uniform memory (gpu_uniforms.c)

// cog_gfx_uniform_write, a hook of base's, writes data bindings into blocks of this size, each at a multiple of the
// alignment; cog_gfx_uniforms_submit writes the blocks a frame wrote to the GPU, submits the frame's commands, and
// keeps them unwritten until the GPU has finished it.
constexpr uint32_t cog_gfx_uniform_block_size = cog_gfx_max_uniform_size;

void cog_gfx_uniforms_submit(WGPUQueue queue, WGPUCommandBuffer commands);

// A device loss's: releases every block, made on the lost device, counting every frame submitted as finished, so the
// memory grows again on the new one.
void cog_gfx_uniforms_lose(void);

// For tests: the blocks the uniform memory has grown to.
uint32_t cog_gfx_uniform_block_count(void);

// ---- Bind groups, cached (gpu_groups.c)

// An entry of one: the WebGPU entry, its offset 0 where it takes a dynamic offset, and the buffer, texture or sampler
// it holds, NULL for a uniform block.
typedef struct cog_gfx_group_entry {
    WGPUBindGroupEntry entry;
    const cog_gfx_object *object;
} cog_gfx_group_entry;

// The bind group of layout with count entries, sorted by binding: the one cached for the same layout and entries, or
// one made and cached; NULL with the device's reason in why if it refused it, as natively it answers at once. It stays
// valid while cached.
WGPUBindGroup cog_gfx_bind_group(WGPUBindGroupLayout layout, const cog_gfx_group_entry *entries, uint32_t count,
                                 char why[cog_gfx_why_size]);

// Drops the cached bind groups holding object, as its GPU object is released or replaced, and those made with layout,
// as it goes.
void cog_gfx_bind_groups_forget(const cog_gfx_object *object);
void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout layout);

// A device loss's: drops every cached bind group, made on the lost device.
void cog_gfx_bind_groups_forget_all(void);

// For tests: the bind groups cached.
uint32_t cog_gfx_bind_group_count(void);

// ---- Mips (gpu_mips.c)

// A device loss's: releases the mips' shader, layout and pipelines, made on the lost device, so the next generation
// makes them on the new one.
void cog_gfx_mips_lose(void);

// ---- Readbacks' copies (gpu_readback.c)

// Maps the copies the frame's commands made, now submitted: true if there were any. Each lands its readback once its
// staging buffer is mapped.
bool cog_gfx_readbacks_map(void);

// Whether a frame gfx_api->read_frame asked for has yet to be drawn.
bool cog_gfx_is_frame_asked(void);

// Encodes, as the frame ends, a copy of the whole of screen, its target, for each frame gfx_api->read_frame has asked
// for: nothing where none is.
void cog_gfx_encode_frame_reads(const cog_gfx_object *screen);

// A device loss's: lands FAILED the frames asked for and not yet drawn, and the readbacks whose copies a test held
// back, unmapped.
void cog_gfx_readbacks_abandon(void);

// The staging buffers readbacks' copies hold now, each from its read until its copy is mapped and lands, or fails,
// whether its readback was closed or not.
uint32_t cog_gfx_staging_buffer_count(void);

#endif // COG_GFX_GPU_H
