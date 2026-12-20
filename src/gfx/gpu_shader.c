// Shaders on the device, through webgpu.h on every system (architecture.md, Graphics, Shaders and pipelines): the
// module compiled and its bind group layouts made explicitly from its reflection, inside an error scope whose message
// fails the shader once the device has answered, its first uniform buffers taking dynamic offsets. A group declared
// identically by several shaders gets one layout, which they share, and the bind groups cached for a layout go with
// it. The line the device's error points to comes from wgpu-native's message natively, and on the web from the
// module's compilation info, whose messages the browser's error lacks.

#include "core/core.h"
#include "gfx/gpu.h"
#include "core/api.h"

#include <stdio.h>
#include <stdlib.h>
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

// Before binding in group, binding order.
static bool before(const cog_wgsl_binding *a, const cog_wgsl_binding *b) {
    return a->group < b->group || (a->group == b->group && a->binding < b->binding);
}

void cog_gfx_order_bindings(const cog_wgsl_binding *bindings, uint32_t count, cog_gfx_ordered *ordered) {
    for (uint32_t i = 0; i < count; i++) {
        uint32_t at = i;
        for (; at > 0 && before(&bindings[i], ordered[at - 1].binding); at--) ordered[at] = ordered[at - 1];
        ordered[at].binding = &bindings[i];
    }
    for (uint32_t i = 0, uniforms = 0; i < count; i++) {
        ordered[i].dynamic = ordered[i].binding->kind == COG_WGSL_UNIFORM && uniforms < cog_gfx_max_dynamic_uniforms;
        uniforms += ordered[i].binding->kind == COG_WGSL_UNIFORM;
    }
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
           a->buffer.hasDynamicOffset == b->buffer.hasDynamicOffset && a->sampler.type == b->sampler.type &&
           at->sampleType == bt->sampleType && at->viewDimension == bt->viewDimension &&
           at->multisampled == bt->multisampled && as->access == bs->access && as->format == bs->format &&
           as->viewDimension == bs->viewDimension;
}

static bool same_entries(const shared_layout *layout, const WGPUBindGroupLayoutEntry *entries, uint32_t count) {
    if (layout->count != count) return false;
    for (uint32_t i = 0; i < count; i++)
        if (!same_entry(&layout->entries[i], &entries[i])) return false;
    return true;
}

// The layout of group's bindings, ordered by cog_gfx_order_bindings, shared with every shader that declares the group
// identically: one made, or one already made, with a hold on it for the shader.
static WGPUBindGroupLayout make_group(WGPUDevice device, const cog_gfx_ordered *ordered, uint32_t binding_count,
                                      uint32_t group) {
    WGPUBindGroupLayoutEntry entries[binding_count + 1];
    uint32_t count = 0;
    for (uint32_t i = 0; i < binding_count; i++) {
        if (ordered[i].binding->group != group) continue;
        entries[count] = cog_gfx_layout_entry(ordered[i].binding);
        entries[count++].buffer.hasDynamicOffset = ordered[i].dynamic;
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
        shared.items = core_api->realloc(shared.items, shared.capacity * sizeof *shared.items);
    }
    shared_layout *made = core_api->alloc(sizeof *made + count * sizeof made->entries[0]);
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
            cog_gfx_bind_groups_forget_layout(layout);
            shared.items[i] = shared.items[--shared.count];
            core_api->free(s);
        }
        break;
    }
    wgpuBindGroupLayoutRelease(layout);
}

// ---- the device's message

// The bytes of "┌─ " and "│", which frame a source snippet in the message.
static const char snippet_start[] = "\xe2\x94\x8c\xe2\x94\x80 ", gutter[] = "\xe2\x94\x82";

// Appends text's first length bytes to refusal's why, cut where it is full.
static void say(cog_gfx_refusal *refusal, const char *text, size_t length) {
    size_t at = strlen(refusal->why), room = sizeof refusal->why - 1 - at;
    if (length > room) length = room;
    memcpy(refusal->why + at, text, length);
    refusal->why[at + length] = '\0';
}

static const char *skip_spaces(const char *c, const char *end) {
    while (c < end && (*c == ' ' || *c == '\t')) c++;
    return c;
}

// The line at *at, from its first character that is no space to its '\n' or end, moving *at past it; false once
// *at is end.
static bool next_line(const char **at, const char *end, const char **line, const char **eol) {
    if (*at >= end) return false;
    const char *newline = memchr(*at, '\n', end - *at);
    *eol = newline ? newline : end;
    *line = skip_spaces(*at, *eol);
    *at = *eol + 1;
    return true;
}

// Where in text, up to end, word starts; NULL if nowhere.
static const char *find(const char *text, const char *end, const char *word) {
    size_t length = strlen(word);
    for (const char *c = text; c + length <= end; c++)
        if (memcmp(c, word, length) == 0) return c;
    return nullptr;
}

// Reads "<name>:<line>:<column>" from the end of the span's text into refusal.
static void read_span(cog_gfx_refusal *refusal, const char *text, const char *end) {
    const char *column = end;
    while (column > text && column[-1] != ':') column--;
    const char *line = column > text ? column - 1 : text;
    while (line > text && line[-1] != ':') line--;
    if (line == text) return;
    refusal->line = (uint32_t)strtoul(line, nullptr, 10);
    refusal->column = (uint32_t)strtoul(column, nullptr, 10);
}

// Makes the device's message for a module one line in refusal. wgpu-native's is the error's chain, then its diagnostic
// as naga renders it: "Shader '' parsing error: <what>" or "Shader validation error: <what>", a span
// "┌─ wgsl:<line>:<column>", the source line with a label after its carets, notes as "= <note>", then a blank line.
// The line keeps <what>, the first label and each note, "<what>: <label>; <note>", and the span gives line and
// column; a message with no such diagnostic, as the browser's, keeps all its lines, joined.
static void refuse(cog_gfx_refusal *refusal, const char *message, size_t size) {
    *refusal = (cog_gfx_refusal){};
    const char *end = message + size, *at = message, *line, *eol, *headline = nullptr;
    while (!headline && next_line(&at, end, &line, &eol)) {
        const char *error = find(line, eol, "error: ");
        if (strncmp(line, "Shader ", 7) == 0 && error) headline = error + 7;
    }
    if (!headline) {
        for (at = message; next_line(&at, end, &line, &eol);) {
            if (line == eol) continue;
            if (refusal->why[0]) say(refusal, " ", 1);
            say(refusal, line, eol - line);
        }
        return;
    }
    say(refusal, headline, eol - headline);
    bool labelled = false;
    while (next_line(&at, end, &line, &eol) && line < eol) {
        const char *caret = memchr(line, '^', eol - line);
        if (strncmp(line, snippet_start, strlen(snippet_start)) == 0) {
            read_span(refusal, line, eol);
        } else if (eol - line > 2 && line[0] == '=' && line[1] == ' ') {
            say(refusal, "; ", 2);
            say(refusal, line + 2, eol - line - 2);
        } else if (!labelled && caret && find(line, eol, gutter)) {
            while (caret < eol && *caret == '^') caret++;
            const char *label = skip_spaces(caret, eol);
            if (label == eol) continue;
            say(refusal, ": ", 2);
            say(refusal, label, eol - label);
            labelled = true;
        }
    }
}

// Fills refusal from the device's answer: the first error of the module's compilation info, on the web, where it has
// one, and else the error scope's message, as refuse reads it.
static void refuse_answer(cog_gfx_refusal *refusal, const cog_gfx_answer *answer) {
    const char *message = answer->compilation_message ? answer->compilation_message : answer->message;
    refuse(refusal, message, strlen(message));
    if (!answer->compilation_message) return;
    refusal->line = answer->line;
    refusal->column = answer->column;
}

// The device's answer to compiling *gpu: COMPILED or FAILED once it has come, a failed one released and *gpu NULL then;
// ANSWER_AWAITED until it has.
static cog_gfx_compiled answered(cog_gfx_shader_gpu **gpu, cog_gfx_refusal *refusal) {
    cog_gfx_shader_gpu *made = *gpu;
    if (!cog_gfx_answered(made->answer)) return COG_GFX_ANSWER_AWAITED;
    bool refused = made->answer->error != WGPUErrorType_NoError;
    if (refused) refuse_answer(refusal, made->answer);
    cog_gfx_answer_release(made->answer);
    made->answer = nullptr;
    if (!refused) return COG_GFX_COMPILED;
    cog_gfx_shader_release(made);
    *gpu = nullptr;
    return COG_GFX_COMPILE_FAILED;
}

cog_gfx_compiled cog_gfx_shader_compile(cog_bytes text, const cog_wgsl_reflection *reflection, cog_gfx_shader_gpu **gpu,
                                        cog_gfx_refusal *refusal) {
    if (*gpu) return answered(gpu, refusal);
    WGPUDevice device = cog_gfx_device();
    if (!device) return COG_GFX_NO_DEVICE;
    uint32_t groups = reflection->group_count;
    cog_gfx_shader_gpu *made = core_api->alloc_zero(sizeof *made + groups * sizeof made->groups[0]);
    made->group_count = groups;

    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    WGPUShaderSourceWGSL source = {.chain.sType = WGPUSType_ShaderSourceWGSL, .code = {text.ptr, text.size}};
    made->module = wgpuDeviceCreateShaderModule(device, &(WGPUShaderModuleDescriptor){.nextInChain = &source.chain});
    cog_gfx_ordered ordered[reflection->binding_count + 1];
    cog_gfx_order_bindings(reflection->bindings, reflection->binding_count, ordered);
    for (uint32_t g = 0; g < groups; g++) made->groups[g] = make_group(device, ordered, reflection->binding_count, g);
    made->layout = wgpuDeviceCreatePipelineLayout(
        device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = groups, .bindGroupLayouts = made->groups});
    made->answer = cog_gfx_answer_create();
#if defined(__wasm__)
    cog_gfx_answer_request_compilation(made->answer, made->module);
#endif
    cog_gfx_answer_pop_scopes(made->answer, device, 1);
    *gpu = made;
    return answered(gpu, refusal);
}

void cog_gfx_shader_release(cog_gfx_shader_gpu *gpu) {
    if (!gpu) return;
    cog_gfx_answer_release(gpu->answer);
    if (gpu->layout) wgpuPipelineLayoutRelease(gpu->layout);
    for (uint32_t g = 0; g < gpu->group_count; g++)
        if (gpu->groups[g]) let_go_group(gpu->groups[g]);
    if (gpu->module) wgpuShaderModuleRelease(gpu->module);
    core_api->free(gpu);
}
