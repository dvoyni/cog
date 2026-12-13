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

#endif // COG_GFX_NATIVE_H
