// Mips generated through webgpu.h on every system (api.md, Textures; architecture.md, Graphics): each mip below mip 0,
// of each layer, rendered from the one above by a render pass of its own, a triangle over the whole mip averaging the 2
// × 2 texels of the mip above under each pixel. The texels are loaded, not sampled, so every float format, 32-bit ones
// included, takes it with no filterable binding; loaded from an sRGB texture they come linear, and are encoded again as
// they are written, so the average is in linear space. One shader and layout serve every format, with a pipeline for
// each format as it is first asked for, all kept with the device. The shader is src/gfx/builtin/wgsl/mips.wgsl,
// embedded without its comments (build.zig).

#include "core/api.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"


static const char mips_wgsl[] = {
#embed <gfx/builtin/wgsl/mips.wgsl>
    , 0};

// Made with the first generation, the device's until it is lost.
static struct {
    WGPUShaderModule module;
    WGPUBindGroupLayout group;
    WGPUPipelineLayout layout;
    WGPURenderPipeline pipelines[cog_gfx_last_format + 1]; // by cog_gfx_format, as each is first asked for
} made;

static void make_layout(WGPUDevice device) {
    WGPUShaderSourceWGSL source = {.chain = {.sType = WGPUSType_ShaderSourceWGSL},
                                   .code = {mips_wgsl, sizeof mips_wgsl - 1}};
    made.module = wgpuDeviceCreateShaderModule(device, &(WGPUShaderModuleDescriptor){.nextInChain = &source.chain});
    made.group = wgpuDeviceCreateBindGroupLayout(
        device, &(WGPUBindGroupLayoutDescriptor){
                    .entryCount = 1,
                    .entries = &(WGPUBindGroupLayoutEntry){
                        .binding = 0,
                        .visibility = WGPUShaderStage_Fragment,
                        .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat,
                                    .viewDimension = WGPUTextureViewDimension_2D},
                    },
                });
    made.layout = wgpuDeviceCreatePipelineLayout(
        device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &made.group});
}

static WGPURenderPipeline pipeline_for(WGPUDevice device, cog_gfx_format format) {
    if (made.pipelines[format]) return made.pipelines[format];
    if (!made.module) make_layout(device);
    cog_gfx_count_pipeline_made();
    made.pipelines[format] = wgpuDeviceCreateRenderPipeline(
        device, &(WGPURenderPipelineDescriptor){
                    .layout = made.layout,
                    .vertex = {.module = made.module, .entryPoint = {"vs", WGPU_STRLEN}},
                    .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
                    .multisample = {.count = 1, .mask = ~0u},
                    .fragment = &(WGPUFragmentState){
                        .module = made.module,
                        .entryPoint = {"fs", WGPU_STRLEN},
                        .targetCount = 1,
                        .targets = &(WGPUColorTargetState){.format = cog_gfx_texture_format(format),
                                                           .writeMask = WGPUColorWriteMask_All},
                    },
                });
    return made.pipelines[format];
}

// A view of one mip of one layer of texture, as a 2D texture.
static WGPUTextureView mip_view(WGPUTexture texture, uint32_t mip, uint32_t layer) {
    return wgpuTextureCreateView(texture, &(WGPUTextureViewDescriptor){
                                              .dimension = WGPUTextureViewDimension_2D,
                                              .baseMipLevel = mip,
                                              .mipLevelCount = 1,
                                              .baseArrayLayer = layer,
                                              .arrayLayerCount = 1,
                                              .aspect = WGPUTextureAspect_All,
                                          });
}

// Renders mip from the mip above it, in layer.
static void render_mip(WGPUDevice device, WGPUCommandEncoder encoder, WGPURenderPipeline pipeline, WGPUTexture texture,
                       uint32_t mip, uint32_t layer) {
    WGPUTextureView above = mip_view(texture, mip - 1, layer), target = mip_view(texture, mip, layer);
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(
        device, &(WGPUBindGroupDescriptor){
                    .layout = made.group,
                    .entryCount = 1,
                    .entries = &(WGPUBindGroupEntry){.binding = 0, .textureView = above},
                });
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(
        encoder, &(WGPURenderPassDescriptor){
                     .colorAttachmentCount = 1,
                     .colorAttachments = &(WGPURenderPassColorAttachment){
                         .view = target,
                         .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                         .loadOp = WGPULoadOp_Clear,
                         .storeOp = WGPUStoreOp_Store,
                     },
                 });
    wgpuRenderPassEncoderSetPipeline(pass, pipeline);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    // Released, each goes once the commands using it have finished.
    wgpuRenderPassEncoderRelease(pass);
    wgpuBindGroupRelease(group);
    wgpuTextureViewRelease(above);
    wgpuTextureViewRelease(target);
}

bool cog_gfx_generate_mips(cog_gfx_object *texture, uint32_t layer, uint32_t count, char why[cog_gfx_why_size]) {
    const cog_gfx_texture_shape *shape = &texture->texture;
    if (shape->mips < 2) return true;
    WGPUDevice device = cog_gfx_device();
    cog_gfx_catch_errors();
    WGPURenderPipeline pipeline = pipeline_for(device, shape->format);
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
    for (uint32_t end = layer + count; layer < end; layer++)
        for (uint32_t mip = 1; mip < shape->mips; mip++)
            render_mip(device, encoder, pipeline, texture->gpu, mip, layer);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    WGPUQueue queue = wgpuDeviceGetQueue(device);
    wgpuQueueSubmit(queue, 1, &commands);
    wgpuQueueRelease(queue);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    return cog_gfx_caught(why);
}

void cog_gfx_mips_lose(void) {
    for (uint32_t i = 0; i <= cog_gfx_last_format; i++)
        if (made.pipelines[i]) wgpuRenderPipelineRelease(made.pipelines[i]);
    if (made.layout) wgpuPipelineLayoutRelease(made.layout);
    if (made.group) wgpuBindGroupLayoutRelease(made.group);
    if (made.module) wgpuShaderModuleRelease(made.module);
    made = (typeof(made)){};
}
