// Shaders on wgpu-native's device (architecture.md, Graphics, Shaders and pipelines): the module compiled and its
// bind group layouts made explicitly from its reflection, inside an error scope whose message fails the shader.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"

#include <stdio.h>
#include <string.h>

WGPUBindGroupLayoutEntry cog_gfx_layout_entry(const cog_wgsl_binding *binding) {
    WGPUBindGroupLayoutEntry entry = {
        .binding = binding->binding,
        .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment | WGPUShaderStage_Compute,
    };
    switch (binding->kind) {
    case COG_WGSL_UNIFORM: entry.buffer.type = WGPUBufferBindingType_Uniform; break;
    case COG_WGSL_STORAGE_READ: entry.buffer.type = WGPUBufferBindingType_ReadOnlyStorage; break;
    case COG_WGSL_SAMPLER: entry.sampler.type = WGPUSamplerBindingType_Filtering; break;
    case COG_WGSL_TEXTURE:
        entry.texture = (WGPUTextureBindingLayout){
            .sampleType = WGPUTextureSampleType_Float,
            .viewDimension = binding->dimension == COG_WGSL_2D_ARRAY ? WGPUTextureViewDimension_2DArray
                                                                     : WGPUTextureViewDimension_2D,
        };
        break;
    }
    return entry;
}

// The error scope's answer, which wgpu-native gives before the pop returns.
typedef struct scope {
    bool answered;
    char *why;
    size_t why_size;
} scope;

static void scope_popped(WGPUPopErrorScopeStatus, WGPUErrorType type, WGPUStringView message, void *to, void *) {
    scope *s = to;
    s->answered = true;
    if (type == WGPUErrorType_NoError) return;
    int length = !message.data ? 0 : (int)(message.length == WGPU_STRLEN ? strlen(message.data) : message.length);
    snprintf(s->why, s->why_size, "%.*s", length, message.data);
}

// A bind group layout for group's bindings in reflection.
static WGPUBindGroupLayout make_group(WGPUDevice device, const cog_wgsl_reflection *reflection, uint32_t group) {
    WGPUBindGroupLayoutEntry entries[reflection->binding_count + 1];
    size_t count = 0;
    for (uint32_t i = 0; i < reflection->binding_count; i++)
        if (reflection->bindings[i].group == group) entries[count++] = cog_gfx_layout_entry(&reflection->bindings[i]);
    return wgpuDeviceCreateBindGroupLayout(device,
                                           &(WGPUBindGroupLayoutDescriptor){.entryCount = count, .entries = entries});
}

cog_gfx_compiled cog_gfx_shader_compile(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                        char *why, size_t why_size) {
    WGPUDevice device = cog_gfx_device();
    if (!device) return COG_GFX_NO_DEVICE;
    uint32_t groups = reflection->group_count;
    cog_gfx_shader_gpu *made = cog_alloc_zero(sizeof *made + groups * sizeof made->groups[0]);
    made->group_count = groups;

    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    WGPUShaderSourceWGSL source = {.chain.sType = WGPUSType_ShaderSourceWGSL, .code = {text.ptr, text.size}};
    made->module = wgpuDeviceCreateShaderModule(device, &(WGPUShaderModuleDescriptor){.nextInChain = &source.chain});
    for (uint32_t g = 0; g < groups; g++) made->groups[g] = make_group(device, reflection, g);
    made->layout = wgpuDeviceCreatePipelineLayout(
        device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = groups, .bindGroupLayouts = made->groups});
    scope answer = {.why = why, .why_size = why_size};
    why[0] = '\0';
    wgpuDevicePopErrorScope(device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                     .callback = scope_popped,
                                                                     .userdata1 = &answer});
    if (!answer.answered) snprintf(why, why_size, "the device did not answer whether it compiled");
    if (why[0]) {
        cog_gfx_shader_release(made);
        return COG_GFX_COMPILE_FAILED;
    }
    *gpu = made;
    return COG_GFX_COMPILED;
}

void cog_gfx_shader_release(cog_gfx_shader_gpu *gpu) {
    if (!gpu) return;
    if (gpu->layout) wgpuPipelineLayoutRelease(gpu->layout);
    for (uint32_t g = 0; g < gpu->group_count; g++)
        if (gpu->groups[g]) wgpuBindGroupLayoutRelease(gpu->groups[g]);
    if (gpu->module) wgpuShaderModuleRelease(gpu->module);
    cog_free(gpu);
}
