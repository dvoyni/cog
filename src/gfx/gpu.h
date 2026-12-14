// gfx's private header for its webgpu.h code, which every system compiles: wgpu-native's natively, cog.js's on the
// web (architecture.md, Repository and Graphics). It holds what that code shares and the per-system calls it makes,
// each system's device code giving them. All of it is the main thread's.

#ifndef COG_GFX_GPU_H
#define COG_GFX_GPU_H

#include "gfx/gfx.h"
#include "webgpu.h"

// ---- The device, per system

// The device and its queue, NULL until it is made.
WGPUDevice cog_gfx_device(void);
WGPUQueue cog_gfx_queue(void);

// Catches the device's errors from here to cog_gfx_object_caught, which ends the catch for what was made or written
// into object since, first filling object with fill, if given, where its GPU object was made. Natively the device
// answers at once: object is filled only once the device took it, since one it refused cannot be, and it is false,
// with the first error's message in why, if an error came. On the web the answer comes in a later frame, from
// wgpuInstanceProcessEvents: object is filled inside the catch, so filling one the device refused raises no error of
// its own, and it is true; if an error came, refused is called then with object and the error's message, unless object
// no longer holds the GPU object it held at the call, as once released, unmade or made again. Object is held until the
// answer.
void cog_gfx_catch_errors(void);
bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*refused)(cog_gfx_object *object, const char *why), char why[cog_gfx_why_size]);

// Drops the cached bind groups holding object, as its GPU object is released or replaced. The web makes none yet.
void cog_gfx_bind_groups_forget(const cog_gfx_object *object);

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

// Makes texture's GPU texture as its shape gives it, into texture->gpu, and its view, given.
void cog_gfx_make_texture(cog_gfx_object *texture);
WGPUTextureView cog_gfx_make_view(const cog_gfx_object *texture);

// For tests: how many GPU buffers the device has made, and how many of them it has released, atomically.
extern uint32_t cog_gfx_gpu_buffers_made, cog_gfx_gpu_buffers_released;

#endif // COG_GFX_GPU_H
