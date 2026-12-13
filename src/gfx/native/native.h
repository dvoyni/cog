// gfx's native private header: what its native sources share through wgpu-native, and what its tests reach. All of
// it is the main thread's.

#ifndef COG_GFX_NATIVE_H
#define COG_GFX_NATIVE_H

#include "gfx/gfx.h"
#include "wgpu.h"

// The device, NULL until cog_gfx_open_window or cog_gfx_open_offscreen has made it.
WGPUDevice cog_gfx_device(void);

// A compiled shader's GPU objects: its module, a bind group layout for each group from 0 to its last, a skipped one
// empty, and the pipeline layout of them all that every pipeline made from it shares. A group's layout is shared with
// every other shader declaring the group identically, so their bind groups are interchangeable.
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

// For tests: how many distinct bind group layouts the shaders alive now hold.
uint32_t cog_gfx_shared_layout_count(void);

// A made pipeline's GPU objects: the render pipeline, or the compute one, and a hold on each of its shader's bind group
// layouts, which its draws' bind groups are made with.
struct cog_gfx_pipeline_gpu {
    WGPURenderPipeline pipeline; // NULL for a compute pipeline
    WGPUComputePipeline compute; // NULL for a render pipeline
    uint32_t group_count;
    WGPUBindGroupLayout groups[];
};

// The device's texture format of format, Undefined for none.
WGPUTextureFormat cog_gfx_texture_format(cog_gfx_format format);

// What the device makes a texture of shape as, which needs no adapter: its dimension, 3D or else 2D, a cube's six
// faces as layers in WebGPU's order, +X, -X, +Y, -Y, +Z, -Z; its layers or depth, mips and samples; and its usages,
// every texture's sampled, copied from and written into but a multisampled one's, which is never copied, and a render
// target's and a storage texture's besides. Its view is the whole of it, of the type's dimension.
WGPUTextureDescriptor cog_gfx_texture_descriptor(const cog_gfx_texture_shape *shape);
WGPUTextureViewDescriptor cog_gfx_texture_view_descriptor(const cog_gfx_texture_shape *shape);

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

// What the pass encoded draws into, and the size of its attachments; all NONE and {0, 0} outside one.
cog_gfx_targets cog_gfx_pass_targets(void);
cog_size cog_gfx_pass_size(void);

// Whether the pass encoded renders into texture, as an attachment or a resolve.
bool cog_gfx_pass_renders_into(const cog_gfx_object *texture);

// Forgets what draws were given, draw.c's: called as each pass ends, and the frame with it.
void cog_gfx_draw_reset(void);

#endif // COG_GFX_NATIVE_H
