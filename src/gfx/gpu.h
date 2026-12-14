// gfx's GPU private header: what its sources share through webgpu.h on every system, the web's cog.js included, and
// what its tests reach. Each system gives the calls of the device's section; the rest is shared code. All of it is the
// main thread's.

#ifndef COG_GFX_GPU_H
#define COG_GFX_GPU_H

#include "gfx/gfx.h"
#include "webgpu.h"

// ---- The device, each system's

// The device, NULL until cog_gfx_open_window or cog_gfx_open_offscreen has made it, and on the web until the browser
// has given it.
WGPUDevice cog_gfx_device(void);

// The device's texture format of format, Undefined for none.
WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format);

// Drops the cached bind groups made with layout, as it goes: natively groups.c's; on the web there are none yet.
void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout layout);

// ---- Limits

// WebGPU's limits that bindings keep to: a buffer binding's offset is a multiple of the alignment; a uniform binding,
// and so a data binding, holds at most the max uniform size; a pipeline layout has at most the max dynamic uniforms.
constexpr uint32_t cog_gfx_uniform_alignment = 256;
constexpr uint32_t cog_gfx_max_uniform_size = 65536;
constexpr uint32_t cog_gfx_max_dynamic_uniforms = 8;

// WebGPU's limits that draws and dispatches keep to, the device's defaults: at most the max bind groups in a pipeline
// layout, and the max workgroups along each dimension of a dispatch.
constexpr uint32_t cog_gfx_max_bind_groups = 4;
constexpr uint32_t cog_gfx_max_workgroups = 65535;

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

// A shader's binding, ordered by group, then binding, which bind group entries and dynamic offsets follow, and
// whether it takes a dynamic offset: a uniform buffer among the first cog_gfx_max_dynamic_uniforms in that order. Its
// layout entry then has one, so draws whose data bindings differ only in their bytes share a bind group.
typedef struct cog_gfx_ordered {
    const cog_wgsl_binding *binding;
    bool dynamic;
} cog_gfx_ordered;

// Fills ordered, room for count, with bindings so ordered.
void cog_gfx_order_bindings(const cog_wgsl_binding *bindings, uint32_t count, cog_gfx_ordered *ordered);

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

#endif // COG_GFX_GPU_H
