// Shaders on wgpu-native's device (architecture.md, Graphics, Shaders and pipelines): the module compiled and its
// bind group layouts made explicitly from its reflection, inside an error scope whose message fails the shader. A
// group declared identically by several shaders gets one layout, which they share.

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"

#include <stdio.h>
#include <string.h>

static const WGPUTextureViewDimension dimensions[] = {
    [COG_WGSL_2D] = WGPUTextureViewDimension_2D,
    [COG_WGSL_2D_ARRAY] = WGPUTextureViewDimension_2DArray,
    [COG_WGSL_CUBE] = WGPUTextureViewDimension_Cube,
    [COG_WGSL_3D] = WGPUTextureViewDimension_3D,
};

static const WGPUTextureSampleType samples[] = {
    [COG_WGSL_F32] = WGPUTextureSampleType_Float,
    [COG_WGSL_I32] = WGPUTextureSampleType_Sint,
    [COG_WGSL_U32] = WGPUTextureSampleType_Uint,
    [COG_WGSL_DEPTH] = WGPUTextureSampleType_Depth,
};

static const WGPUTextureFormat texels[] = {
    [COG_WGSL_RGBA8UNORM] = WGPUTextureFormat_RGBA8Unorm,   [COG_WGSL_RGBA8SNORM] = WGPUTextureFormat_RGBA8Snorm,
    [COG_WGSL_RGBA8UINT] = WGPUTextureFormat_RGBA8Uint,     [COG_WGSL_RGBA8SINT] = WGPUTextureFormat_RGBA8Sint,
    [COG_WGSL_RGBA16UINT] = WGPUTextureFormat_RGBA16Uint,   [COG_WGSL_RGBA16SINT] = WGPUTextureFormat_RGBA16Sint,
    [COG_WGSL_RGBA16FLOAT] = WGPUTextureFormat_RGBA16Float, [COG_WGSL_R32UINT] = WGPUTextureFormat_R32Uint,
    [COG_WGSL_R32SINT] = WGPUTextureFormat_R32Sint,         [COG_WGSL_R32FLOAT] = WGPUTextureFormat_R32Float,
    [COG_WGSL_RG32UINT] = WGPUTextureFormat_RG32Uint,       [COG_WGSL_RG32SINT] = WGPUTextureFormat_RG32Sint,
    [COG_WGSL_RG32FLOAT] = WGPUTextureFormat_RG32Float,     [COG_WGSL_RGBA32UINT] = WGPUTextureFormat_RGBA32Uint,
    [COG_WGSL_RGBA32SINT] = WGPUTextureFormat_RGBA32Sint,   [COG_WGSL_RGBA32FLOAT] = WGPUTextureFormat_RGBA32Float,
    [COG_WGSL_BGRA8UNORM] = WGPUTextureFormat_BGRA8Unorm,
};

static const WGPUStorageTextureAccess accesses[] = {
    [COG_WGSL_READ] = WGPUStorageTextureAccess_ReadOnly,
    [COG_WGSL_WRITE] = WGPUStorageTextureAccess_WriteOnly,
    [COG_WGSL_READ_WRITE] = WGPUStorageTextureAccess_ReadWrite,
};

WGPUBindGroupLayoutEntry cog_gfx_layout_entry(const cog_wgsl_binding *binding) {
    WGPUBindGroupLayoutEntry entry = {
        .binding = binding->binding,
        .visibility = cog_wgsl_writable(binding)
                          ? WGPUShaderStage_Fragment | WGPUShaderStage_Compute
                          : WGPUShaderStage_Vertex | WGPUShaderStage_Fragment | WGPUShaderStage_Compute,
    };
    switch (binding->kind) {
    case COG_WGSL_UNIFORM: entry.buffer.type = WGPUBufferBindingType_Uniform; break;
    case COG_WGSL_STORAGE_READ: entry.buffer.type = WGPUBufferBindingType_ReadOnlyStorage; break;
    case COG_WGSL_STORAGE_READ_WRITE: entry.buffer.type = WGPUBufferBindingType_Storage; break;
    case COG_WGSL_SAMPLER: entry.sampler.type = WGPUSamplerBindingType_Filtering; break;
    case COG_WGSL_SAMPLER_COMPARISON: entry.sampler.type = WGPUSamplerBindingType_Comparison; break;
    case COG_WGSL_TEXTURE:
        entry.texture = (WGPUTextureBindingLayout){
            .sampleType = samples[binding->sample],
            .viewDimension = dimensions[binding->dimension],
            .multisampled = binding->multisampled,
        };
        // WebGPU never filters a multisampled texture.
        if (binding->multisampled && binding->sample == COG_WGSL_F32)
            entry.texture.sampleType = WGPUTextureSampleType_UnfilterableFloat;
        break;
    case COG_WGSL_STORAGE_TEXTURE:
        entry.storageTexture = (WGPUStorageTextureBindingLayout){
            .access = accesses[binding->access],
            .format = texels[binding->format],
            .viewDimension = dimensions[binding->dimension],
        };
        break;
    }
    return entry;
}

// ---- layouts shared between shaders

// A bind group layout and the entries it was made of, sorted by binding, with the shaders using it. The main thread's.
typedef struct shared_layout {
    WGPUBindGroupLayout layout;
    uint32_t users, count;
    WGPUBindGroupLayoutEntry entries[];
} shared_layout;

static struct {
    shared_layout **items;
    uint32_t count, capacity;
} shared;

uint32_t cog_gfx_shared_layout_count(void) {
    return shared.count;
}

// Whether a and b make the same layout entry, field by field, as cog_gfx_layout_entry sets them.
static bool same_entry(const WGPUBindGroupLayoutEntry *a, const WGPUBindGroupLayoutEntry *b) {
    const WGPUTextureBindingLayout *at = &a->texture, *bt = &b->texture;
    const WGPUStorageTextureBindingLayout *as = &a->storageTexture, *bs = &b->storageTexture;
    return a->binding == b->binding && a->visibility == b->visibility && a->buffer.type == b->buffer.type &&
           a->sampler.type == b->sampler.type && at->sampleType == bt->sampleType &&
           at->viewDimension == bt->viewDimension && at->multisampled == bt->multisampled && as->access == bs->access &&
           as->format == bs->format && as->viewDimension == bs->viewDimension;
}

static bool same_entries(const shared_layout *layout, const WGPUBindGroupLayoutEntry *entries, uint32_t count) {
    if (layout->count != count) return false;
    for (uint32_t i = 0; i < count; i++)
        if (!same_entry(&layout->entries[i], &entries[i])) return false;
    return true;
}

// The layout of group's bindings in reflection, shared with every shader that declares the group identically: one
// made, or one already made, with a hold on it for the shader.
static WGPUBindGroupLayout make_group(WGPUDevice device, const cog_wgsl_reflection *reflection, uint32_t group) {
    WGPUBindGroupLayoutEntry entries[reflection->binding_count + 1];
    uint32_t count = 0;
    for (uint32_t i = 0; i < reflection->binding_count; i++) {
        if (reflection->bindings[i].group != group) continue;
        WGPUBindGroupLayoutEntry entry = cog_gfx_layout_entry(&reflection->bindings[i]);
        uint32_t at = count++;
        for (; at > 0 && entries[at - 1].binding > entry.binding; at--) entries[at] = entries[at - 1];
        entries[at] = entry;
    }
    for (uint32_t i = 0; i < shared.count; i++)
        if (same_entries(shared.items[i], entries, count)) {
            shared.items[i]->users++;
            wgpuBindGroupLayoutAddRef(shared.items[i]->layout);
            return shared.items[i]->layout;
        }
    WGPUBindGroupLayout layout = wgpuDeviceCreateBindGroupLayout(
        device, &(WGPUBindGroupLayoutDescriptor){.entryCount = count, .entries = entries});
    if (shared.count == shared.capacity) {
        shared.capacity = shared.capacity ? shared.capacity * 2 : 8;
        shared.items = cog_realloc(shared.items, shared.capacity * sizeof *shared.items);
    }
    shared_layout *made = cog_alloc(sizeof *made + count * sizeof made->entries[0]);
    made->layout = layout;
    made->users = 1;
    made->count = count;
    if (count) memcpy(made->entries, entries, count * sizeof entries[0]);
    shared.items[shared.count++] = made;
    return layout;
}

// Lets go of a shader's hold on layout, forgetting it once no shader uses it.
static void let_go_group(WGPUBindGroupLayout layout) {
    for (uint32_t i = 0; i < shared.count; i++) {
        shared_layout *s = shared.items[i];
        if (s->layout != layout) continue;
        if (--s->users == 0) {
            shared.items[i] = shared.items[--shared.count];
            cog_free(s);
        }
        break;
    }
    wgpuBindGroupLayoutRelease(layout);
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
        if (gpu->groups[g]) let_go_group(gpu->groups[g]);
    if (gpu->module) wgpuShaderModuleRelease(gpu->module);
    cog_free(gpu);
}
