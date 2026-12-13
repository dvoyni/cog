// Pipelines on wgpu-native's device (architecture.md, Graphics, Shaders and pipelines): a render or compute pipeline
// made from a shader's module and pipeline layout inside an error scope whose message fails the pipeline, holding the
// shader's bind group layouts for its draws.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"

#include <stdio.h>

static const WGPUVertexFormat vertex_formats[] = {
    [COG_GFX_VERTEX_FLOAT32] = WGPUVertexFormat_Float32,
    [COG_GFX_VERTEX_FLOAT32X2] = WGPUVertexFormat_Float32x2,
    [COG_GFX_VERTEX_FLOAT32X3] = WGPUVertexFormat_Float32x3,
    [COG_GFX_VERTEX_FLOAT32X4] = WGPUVertexFormat_Float32x4,
    [COG_GFX_VERTEX_FLOAT16X2] = WGPUVertexFormat_Float16x2,
    [COG_GFX_VERTEX_FLOAT16X4] = WGPUVertexFormat_Float16x4,
    [COG_GFX_VERTEX_UNORM8X2] = WGPUVertexFormat_Unorm8x2,
    [COG_GFX_VERTEX_UNORM8X4] = WGPUVertexFormat_Unorm8x4,
    [COG_GFX_VERTEX_SNORM8X2] = WGPUVertexFormat_Snorm8x2,
    [COG_GFX_VERTEX_SNORM8X4] = WGPUVertexFormat_Snorm8x4,
    [COG_GFX_VERTEX_UNORM16X2] = WGPUVertexFormat_Unorm16x2,
    [COG_GFX_VERTEX_UNORM16X4] = WGPUVertexFormat_Unorm16x4,
    [COG_GFX_VERTEX_SNORM16X2] = WGPUVertexFormat_Snorm16x2,
    [COG_GFX_VERTEX_SNORM16X4] = WGPUVertexFormat_Snorm16x4,
    [COG_GFX_VERTEX_UINT8X2] = WGPUVertexFormat_Uint8x2,
    [COG_GFX_VERTEX_UINT8X4] = WGPUVertexFormat_Uint8x4,
    [COG_GFX_VERTEX_SINT8X2] = WGPUVertexFormat_Sint8x2,
    [COG_GFX_VERTEX_SINT8X4] = WGPUVertexFormat_Sint8x4,
    [COG_GFX_VERTEX_UINT16X2] = WGPUVertexFormat_Uint16x2,
    [COG_GFX_VERTEX_UINT16X4] = WGPUVertexFormat_Uint16x4,
    [COG_GFX_VERTEX_SINT16X2] = WGPUVertexFormat_Sint16x2,
    [COG_GFX_VERTEX_SINT16X4] = WGPUVertexFormat_Sint16x4,
    [COG_GFX_VERTEX_UINT32] = WGPUVertexFormat_Uint32,
    [COG_GFX_VERTEX_UINT32X2] = WGPUVertexFormat_Uint32x2,
    [COG_GFX_VERTEX_UINT32X3] = WGPUVertexFormat_Uint32x3,
    [COG_GFX_VERTEX_UINT32X4] = WGPUVertexFormat_Uint32x4,
    [COG_GFX_VERTEX_SINT32] = WGPUVertexFormat_Sint32,
    [COG_GFX_VERTEX_SINT32X2] = WGPUVertexFormat_Sint32x2,
    [COG_GFX_VERTEX_SINT32X3] = WGPUVertexFormat_Sint32x3,
    [COG_GFX_VERTEX_SINT32X4] = WGPUVertexFormat_Sint32x4,
    [COG_GFX_VERTEX_UNORM10_10_10_2] = WGPUVertexFormat_Unorm10_10_10_2,
};

static const WGPUPrimitiveTopology topologies[] = {
    [COG_GFX_TRIANGLES] = WGPUPrimitiveTopology_TriangleList,
    [COG_GFX_TRIANGLE_STRIP] = WGPUPrimitiveTopology_TriangleStrip,
    [COG_GFX_LINES] = WGPUPrimitiveTopology_LineList,
    [COG_GFX_LINE_STRIP] = WGPUPrimitiveTopology_LineStrip,
    [COG_GFX_POINTS] = WGPUPrimitiveTopology_PointList,
};

static const WGPUCullMode cull_modes[] = {
    [COG_GFX_CULL_NONE] = WGPUCullMode_None,
    [COG_GFX_CULL_BACK] = WGPUCullMode_Back,
    [COG_GFX_CULL_FRONT] = WGPUCullMode_Front,
};

// DEFAULT is LESS.
static const WGPUCompareFunction compares[] = {
    [COG_GFX_COMPARE_DEFAULT] = WGPUCompareFunction_Less,
    [COG_GFX_COMPARE_NEVER] = WGPUCompareFunction_Never,
    [COG_GFX_COMPARE_LESS] = WGPUCompareFunction_Less,
    [COG_GFX_COMPARE_LESS_EQUAL] = WGPUCompareFunction_LessEqual,
    [COG_GFX_COMPARE_EQUAL] = WGPUCompareFunction_Equal,
    [COG_GFX_COMPARE_GREATER] = WGPUCompareFunction_Greater,
    [COG_GFX_COMPARE_GREATER_EQUAL] = WGPUCompareFunction_GreaterEqual,
    [COG_GFX_COMPARE_NOT_EQUAL] = WGPUCompareFunction_NotEqual,
    [COG_GFX_COMPARE_ALWAYS] = WGPUCompareFunction_Always,
};

// The presets, with α the source's alpha (api.md, Pipelines): the colour's, then the alpha's. NONE blends nothing.
static const WGPUBlendState blends[] = {
    // src·α + dst·(1−α); α + dst·(1−α)
    [COG_GFX_BLEND_ALPHA] = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha},
                             .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha}},
    // src + dst·(1−α); α + dst·(1−α)
    [COG_GFX_BLEND_PREMULTIPLIED] = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One,
                                               WGPUBlendFactor_OneMinusSrcAlpha},
                                     .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One,
                                               WGPUBlendFactor_OneMinusSrcAlpha}},
    // src·α + dst; the target's alpha
    [COG_GFX_BLEND_ADD] = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_One},
                           .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_Zero, WGPUBlendFactor_One}},
    // src·dst; the target's alpha
    [COG_GFX_BLEND_MULTIPLY] = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_Dst, WGPUBlendFactor_Zero},
                                .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_Zero, WGPUBlendFactor_One}},
};

static WGPUComputePipeline make_compute(WGPUDevice device, const cog_gfx_pipeline_desc *desc,
                                        const cog_gfx_shader_gpu *shader) {
    return wgpuDeviceCreateComputePipeline(
        device, &(WGPUComputePipelineDescriptor){
                    .layout = shader->layout,
                    .compute = {.module = shader->module, .entryPoint = {desc->compute, WGPU_STRLEN}},
                });
}

static WGPURenderPipeline make_render(WGPUDevice device, const cog_gfx_pipeline_desc *desc,
                                      const cog_gfx_shader_gpu *shader) {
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
            .stepMode = !layout->stride        ? WGPUVertexStepMode_Undefined
                        : layout->per_instance ? WGPUVertexStepMode_Instance
                                               : WGPUVertexStepMode_Vertex,
            .arrayStride = layout->stride,
            .attributeCount = layout->stride ? count : 0,
            .attributes = attributes[slot],
        };
        if (layout->stride) buffer_count = slot + 1;
    }
    // A target unused is one of format Undefined.
    WGPUColorTargetState targets[4] = {};
    uint32_t target_count = 0;
    for (uint32_t i = 0; i < 4; i++) {
        if (!desc->color[i]) continue;
        targets[i] = (WGPUColorTargetState){
            .format = cog_gfx_texture_format(desc->color[i]),
            .blend = desc->blend[i] != COG_GFX_BLEND_NONE ? &blends[desc->blend[i]] : nullptr,
            .writeMask = WGPUColorWriteMask_All,
        };
        target_count = i + 1;
    }
    WGPUFragmentState fragment = {
        .module = shader->module,
        .entryPoint = {desc->fragment, WGPU_STRLEN},
        .targetCount = target_count,
        .targets = targets,
    };
    WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
    depth.format = cog_gfx_texture_format(desc->depth);
    depth.depthWriteEnabled = desc->depth_write ? WGPUOptionalBool_True : WGPUOptionalBool_False;
    depth.depthCompare = compares[desc->depth_compare];
    depth.depthBias = (int32_t)desc->depth_bias;
    depth.depthBiasSlopeScale = desc->depth_bias_slope;
    return wgpuDeviceCreateRenderPipeline(
        device, &(WGPURenderPipelineDescriptor){
                    .layout = shader->layout,
                    .vertex = {.module = shader->module,
                               .entryPoint = {desc->vertex, WGPU_STRLEN},
                               .bufferCount = buffer_count,
                               .buffers = buffers},
                    .primitive = {.topology = topologies[desc->primitive],
                                  .frontFace = WGPUFrontFace_CCW,
                                  .cullMode = cull_modes[desc->cull]},
                    .depthStencil = desc->depth ? &depth : nullptr,
                    .multisample = {.count = desc->samples, .mask = ~0u},
                    .fragment = desc->fragment ? &fragment : nullptr,
                });
}

cog_gfx_compiled cog_gfx_pipeline_compile(const cog_gfx_pipeline_desc *desc, const cog_gfx_shader_gpu *shader,
                                          cog_gfx_pipeline_gpu **gpu, char *why, size_t why_size) {
    WGPUDevice device = cog_gfx_device();
    if (!device) return COG_GFX_NO_DEVICE;
    char caught[cog_gfx_why_size];
    cog_gfx_catch_errors();
    WGPURenderPipeline render = nullptr;
    WGPUComputePipeline compute = nullptr;
    if (desc->compute)
        compute = make_compute(device, desc, shader);
    else
        render = make_render(device, desc, shader);
    bool accepted = cog_gfx_caught(caught);
    if (!accepted || (!render && !compute)) {
        snprintf(why, why_size, "%s", accepted ? "the device made none" : caught);
        if (render) wgpuRenderPipelineRelease(render);
        if (compute) wgpuComputePipelineRelease(compute);
        return COG_GFX_COMPILE_FAILED;
    }
    cog_gfx_pipeline_gpu *kept = cog_alloc(sizeof *kept + shader->group_count * sizeof kept->groups[0]);
    kept->pipeline = render;
    kept->compute = compute;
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
    if (gpu->pipeline) wgpuRenderPipelineRelease(gpu->pipeline);
    if (gpu->compute) wgpuComputePipelineRelease(gpu->compute);
    for (uint32_t g = 0; g < gpu->group_count; g++) wgpuBindGroupLayoutRelease(gpu->groups[g]);
    cog_free(gpu);
}
