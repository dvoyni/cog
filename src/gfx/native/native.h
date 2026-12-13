// gfx's native private header: what its native sources share through wgpu-native, and what its tests reach. All of
// it is the main thread's.

#ifndef COG_GFX_NATIVE_H
#define COG_GFX_NATIVE_H

#include "gfx/gfx.h"
#include "wgpu.h"

// The device, NULL until cog_gfx_open_window or cog_gfx_open_offscreen has made it.
WGPUDevice cog_gfx_device(void);

// A compiled shader's GPU objects: its module, a bind group layout for each group from 0 to its last, a skipped one
// empty, its uniform buffers taking dynamic offsets as cog_gfx_order_bindings tells, and the pipeline layout of them
// all that every pipeline made from it shares. A group's layout is shared with every other shader declaring the group
// identically, so their bind groups are interchangeable.
struct cog_gfx_shader_gpu {
    WGPUShaderModule module;
    WGPUPipelineLayout layout;
    uint32_t group_count;
    WGPUBindGroupLayout groups[];
};

// The layout entry of a reflected binding: visible to the fragment and compute stages if it is written, as
// cog_wgsl_writable tells, and to every stage if not; a buffer of no minimum size; an f32 texture filterable unless it
// is multisampled; and a plain sampler filtering.
WGPUBindGroupLayoutEntry cog_gfx_layout_entry(const cog_wgsl_binding *binding);

// The index format of indices in format.
static inline WGPUIndexFormat cog_gfx_index_format_of(cog_gfx_index_format format) {
    return format == COG_GFX_INDEX_U16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
}

// For tests: how many distinct bind group layouts the shaders alive now hold.
uint32_t cog_gfx_shared_layout_count(void);

// A made pipeline's GPU objects: the render pipeline, or the compute one, and a hold on each of its shader's bind group
// layouts, which its draws' bind groups are made with. A strip's also holds its shader's module and pipeline layout,
// which its indexed draws make it again with, once for each index format (cog_gfx_indexed_pipeline).
struct cog_gfx_pipeline_gpu {
    WGPURenderPipeline pipeline;  // NULL for a compute pipeline
    WGPUComputePipeline compute;  // NULL for a render pipeline
    WGPUShaderModule module;      // a strip's, NULL for any other
    WGPUPipelineLayout layout;    // a strip's, NULL for any other
    WGPURenderPipeline strips[2]; // a strip's for indices in each cog_gfx_index_format, NULL until first drawn
    uint32_t group_count;
    WGPUBindGroupLayout groups[];
};

// The render pipeline p draws indexed with, its indices in format: its own, or a strip's, which WebGPU draws indexed
// only with its index format given, made with format when first needed and kept with p. NULL, with the device's reason
// in why, if the device refused it.
WGPURenderPipeline cog_gfx_indexed_pipeline(const cog_gfx_pipeline_object *p, cog_gfx_index_format format,
                                            char why[cog_gfx_why_size]);

// The device's texture format of format, Undefined for none.
WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format);

// What the device makes a texture of shape as, which needs no adapter: its dimension, 3D or else 2D, a cube's six
// faces as layers in WebGPU's order, +X, -X, +Y, -Y, +Z, -Z; its layers or depth, mips and samples; and its usages,
// every texture's sampled, copied from and written into but a multisampled one's, which is never copied, and a render
// target's and a storage texture's besides. Its view is the whole of it, of the type's dimension.
WGPUTextureDescriptor cog_gfx_texture_descriptor(const cog_gfx_texture_shape *shape);
WGPUTextureViewDescriptor cog_gfx_texture_view_descriptor(const cog_gfx_texture_shape *shape);

// For tests: how many GPU buffers the device has made, and how many of them it has released, atomically.
extern uint32_t cog_gfx_gpu_buffers_made, cog_gfx_gpu_buffers_released;

// Catches the device's errors from here to cog_gfx_caught, which is false, with the first one's message in why, if
// one came.
void cog_gfx_catch_errors(void);
bool cog_gfx_caught(char why[cog_gfx_why_size]);

// Whether a drawing call may run: inside the render callback. Otherwise it fails call.
bool cog_gfx_may_draw(const char *call);

// Whether a pass is begun in the render callback, encoded or not; and its encoder, NULL outside one, and while the one
// begun draws nothing, refused or waiting for a texture.
bool cog_gfx_in_pass(void);
WGPURenderPassEncoder cog_gfx_pass_begun(void);

// The frame's command encoder, which passes and compute dispatches are encoded into in turn: NULL outside the render
// callback.
WGPUCommandEncoder cog_gfx_frame_encoder(void);

// What the pass encoded draws into, and the size of its attachments; all NONE and {0, 0} outside one.
cog_gfx_targets cog_gfx_pass_targets(void);
cog_size cog_gfx_pass_size(void);

// Whether the pass encoded renders into texture, as an attachment or a resolve.
bool cog_gfx_pass_renders_into(const cog_gfx_object *texture);

// Forgets what draws were given, draw.c's: called as each pass ends, and the frame with it.
void cog_gfx_draw_reset(void);

// WebGPU's limits that bindings keep to: a buffer binding's offset is a multiple of the alignment; a uniform binding,
// and so a data binding, holds at most the max uniform size; a pipeline layout has at most the max dynamic uniforms.
constexpr uint32_t cog_gfx_uniform_alignment = 256;
constexpr uint32_t cog_gfx_max_uniform_size = 65536;
constexpr uint32_t cog_gfx_max_dynamic_uniforms = 8;

// WebGPU's limits that draws and dispatches keep to, the device's defaults: at most the max bind groups in a pipeline
// layout, and the max workgroups along each dimension of a dispatch.
constexpr uint32_t cog_gfx_max_bind_groups = 4;
constexpr uint32_t cog_gfx_max_workgroups = 65535;

// A shader's binding, ordered by group, then binding, which bind group entries and dynamic offsets follow, and
// whether it takes a dynamic offset: a uniform buffer among the first cog_gfx_max_dynamic_uniforms in that order. Its
// layout entry then has one, so draws whose data bindings differ only in their bytes share a bind group.
typedef struct cog_gfx_ordered {
    const cog_wgsl_binding *binding;
    bool dynamic;
} cog_gfx_ordered;

// Fills ordered, room for count, with bindings so ordered.
void cog_gfx_order_bindings(const cog_wgsl_binding *bindings, uint32_t count, cog_gfx_ordered *ordered);

// The frame's uniform memory (uniforms.c): data bindings are written into blocks of this size, each at a multiple of
// the alignment; cog_gfx_uniforms_submit writes the blocks a frame wrote to the GPU, submits the frame's commands, and
// keeps them unwritten until the GPU has finished it.
constexpr uint32_t cog_gfx_uniform_block_size = cog_gfx_max_uniform_size;

typedef struct cog_gfx_uniform {
    WGPUBuffer buffer; // the block's
    uint32_t offset;
} cog_gfx_uniform;

// Copies data, at most the max uniform size, into the frame's uniform memory: where it lies until the GPU reads it.
cog_gfx_uniform cog_gfx_uniform_write(cog_bytes data);
void cog_gfx_uniforms_submit(WGPUQueue queue, WGPUCommandBuffer commands);

// A device loss's: releases every block, made on the lost device, counting every frame submitted as finished, so the
// memory grows again on the new one.
void cog_gfx_uniforms_lose(void);

// For tests: the blocks the uniform memory has grown to.
uint32_t cog_gfx_uniform_block_count(void);

// Bind groups, cached (groups.c). An entry of one: the WebGPU entry, its offset 0 where it takes a dynamic offset, and
// the buffer, texture or sampler it holds, NULL for a uniform block.
typedef struct cog_gfx_group_entry {
    WGPUBindGroupEntry entry;
    const cog_gfx_object *object;
} cog_gfx_group_entry;

// The bind group of layout with count entries, sorted by binding: the one cached for the same layout and entries, or
// one made and cached; NULL with the device's reason in why if it refused it. It stays valid while cached.
WGPUBindGroup cog_gfx_bind_group(WGPUBindGroupLayout layout, const cog_gfx_group_entry *entries, uint32_t count,
                                 char why[cog_gfx_why_size]);

// Drops the cached bind groups holding object, as its GPU object is released or replaced, and those of layout, as it
// goes.
void cog_gfx_bind_groups_forget(const cog_gfx_object *object);
void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout layout);

// A device loss's: releases mips.c's shader, layout and pipelines, made on the lost device, so the next generation makes
// them on the new one.
void cog_gfx_mips_lose(void);

// A device loss's: drops every cached bind group, made on the lost device.
void cog_gfx_bind_groups_forget_all(void);

// For tests: the bind groups cached.
uint32_t cog_gfx_bind_group_count(void);

// For tests: the staging buffers readbacks' copies hold now, each from its read until its copy is mapped and lands, or
// fails, whether its readback was closed or not.
uint32_t cog_gfx_staging_buffer_count(void);

#endif // COG_GFX_NATIVE_H
