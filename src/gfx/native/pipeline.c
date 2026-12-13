// Pipelines on wgpu-native's device (architecture.md, Graphics, Shaders and pipelines): a render pipeline made from a
// shader's module and pipeline layout inside an error scope whose message fails the pipeline, holding the shader's
// bind group layouts for its draws.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"

#include <stdio.h>

static const WGPUVertexFormat vertex_formats[] = {
    [COG_GFX_VERTEX_FLOAT32] = WGPUVertexFormat_Float32,
    [COG_GFX_VERTEX_FLOAT32X2] = WGPUVertexFormat_Float32x2,
    [COG_GFX_VERTEX_FLOAT32X3] = WGPUVertexFormat_Float32x3,
    [COG_GFX_VERTEX_FLOAT32X4] = WGPUVertexFormat_Float32x4,
};

// ALPHA: colour src·α + dst·(1−α), alpha α + dst·(1−α).
static const WGPUBlendState alpha_blend = {
    .color = {.operation = WGPUBlendOperation_Add,
              .srcFactor = WGPUBlendFactor_SrcAlpha,
              .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
    .alpha = {.operation = WGPUBlendOperation_Add,
              .srcFactor = WGPUBlendFactor_One,
              .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
};

cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *desc, const cog_gfx_shader_gpu *shader,
                                          cog_gfx_pipeline_gpu **gpu, char *why, size_t why_size) {
    WGPUDevice device = cog_gfx_device();
    if (!device) return COG_GFX_NO_DEVICE;
    WGPUVertexAttribute attributes[4][8];
    WGPUVertexBufferLayout buffers[4];
    uint32_t buffer_count = 0;
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &desc->buffers[slot];
        uint32_t count = 0;
        for (; count < 8 && layout->attributes[count].format != COG_GFX_VERTEX_NONE; count++) {
            const cog_gfx_vertex_attribute *a = &layout->attributes[count];
            attributes[slot][count] = (WGPUVertexAttribute){
                .format = vertex_formats[a->format], .offset = a->offset, .shaderLocation = a->location};
        }
        // A slot unused is a layout of no stride and no attributes.
        buffers[slot] = (WGPUVertexBufferLayout){
            .stepMode = layout->stride ? WGPUVertexStepMode_Vertex : WGPUVertexStepMode_Undefined,
            .arrayStride = layout->stride,
            .attributeCount = layout->stride ? count : 0,
            .attributes = attributes[slot],
        };
        if (layout->stride) buffer_count = slot + 1;
    }
    WGPUColorTargetState target = {
        .format = cog_gfx_texture_format(desc->color[0]),
        .blend = desc->blend[0] == COG_GFX_BLEND_ALPHA ? &alpha_blend : nullptr,
        .writeMask = WGPUColorWriteMask_All,
    };
    WGPUFragmentState fragment = {
        .module = shader->module,
        .entryPoint = {desc->fragment, WGPU_STRLEN},
        .targetCount = 1,
        .targets = &target,
    };
    char caught[cog_gfx_why_size];
    cog_gfx_catch_errors();
    WGPURenderPipeline made = wgpuDeviceCreateRenderPipeline(
        device, &(WGPURenderPipelineDescriptor){
                    .layout = shader->layout,
                    .vertex = {.module = shader->module,
                               .entryPoint = {desc->vertex, WGPU_STRLEN},
                               .bufferCount = buffer_count,
                               .buffers = buffers},
                    .primitive = {.topology = WGPUPrimitiveTopology_TriangleList,
                                  .frontFace = WGPUFrontFace_CCW,
                                  .cullMode = WGPUCullMode_None},
                    .multisample = {.count = 1, .mask = ~0u},
                    .fragment = &fragment,
                });
    bool accepted = cog_gfx_caught(caught);
    if (!accepted || !made) {
        snprintf(why, why_size, "%s", accepted ? "the device made none" : caught);
        if (made) wgpuRenderPipelineRelease(made);
        return COG_GFX_COMPILE_FAILED;
    }
    cog_gfx_pipeline_gpu *kept = cog_alloc(sizeof *kept + shader->group_count * sizeof kept->groups[0]);
    kept->pipeline = made;
    kept->group_count = shader->group_count;
    for (uint32_t g = 0; g < shader->group_count; g++) {
        kept->groups[g] = shader->groups[g];
        wgpuBindGroupLayoutAddRef(kept->groups[g]);
    }
    *gpu = kept;
    return COG_GFX_COMPILED;
}

void cog_gfx_pipeline_release(cog_gfx_pipeline_gpu *gpu) {
    if (!gpu) return;
    wgpuRenderPipelineRelease(gpu->pipeline);
    for (uint32_t g = 0; g < gpu->group_count; g++) wgpuBindGroupLayoutRelease(gpu->groups[g]);
    cog_free(gpu);
}
