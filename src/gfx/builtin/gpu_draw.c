// The draws and dispatches base checked, encoded through webgpu.h on every system (api.md, Drawing; architecture.md,
// Graphics, Bindings, and Passes and drawing; base.h): each draw into the pass begun, its bind groups, cached, its
// pipeline, vertex and index buffers and its arguments; each dispatch in a compute pass of its own on the frame's
// commands, in order with the render passes; and the pass's viewport and scissor. A binding the shader takes as a
// uniform buffer among its first few takes a dynamic offset, so draws whose data bindings differ only in their bytes
// share a bind group. All of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdio.h>

// The bind groups a draw or dispatch sets: each group's, cached, and its dynamic offsets, all groups' in order.
typedef struct bind_groups {
    uint32_t count;
    WGPUBindGroup groups[cog_gfx_max_bind_groups];
    uint32_t dynamic[cog_gfx_max_bind_groups]; // each group's dynamic offsets
    uint32_t offsets[cog_gfx_max_dynamic_uniforms];
} bind_groups;

// Makes the bind groups of bound_pipeline from the bindings found for it, cached: false, failing call, if the device
// refused one.
static bool make_bind_groups(const cog_gfx_bound_pipeline *bound_pipeline, bind_groups *b, const char *call) {
    const cog_gfx_pipeline_object *p = bound_pipeline->pipeline;
    b->count = p->gpu->group_count;
    uint32_t at = 0, offset_count = 0;
    for (uint32_t g = 0; g < b->count; g++) {
        cog_gfx_group_entry entries[p->binding_count + 1];
        uint32_t count = 0;
        b->dynamic[g] = 0;
        for (; at < p->binding_count && bound_pipeline->order[at].binding->group == g; at++) {
            const cog_gfx_found_binding *f = &bound_pipeline->found[at];
            const cog_gfx_object *object = f->bound->resource.object;
            WGPUBindGroupEntry entry = {.binding = bound_pipeline->order[at].binding->binding};
            switch (f->bound->kind) {
            case COG_GFX_BOUND_BUFFER: entry.buffer = object->gpu; break;
            case COG_GFX_BOUND_DATA: entry.buffer = f->bound->uniform_buffer; break;
            case COG_GFX_BOUND_TEXTURE: entry.textureView = object->view; break;
            case COG_GFX_BOUND_SAMPLER: entry.sampler = object->gpu; break;
            }
            if (entry.buffer) {
                entry.offset = f->bound->offset;
                entry.size = f->size;
            }
            // A dynamic offset is given as the group is set, so draws differing only in it share the bind group.
            if (bound_pipeline->order[at].dynamic) {
                b->offsets[offset_count++] = (uint32_t)entry.offset;
                b->dynamic[g]++;
                entry.offset = 0;
            }
            entries[count++] = (cog_gfx_group_entry){entry, object};
        }
        char why[cog_gfx_why_size];
        b->groups[g] = cog_gfx_bind_group(p->gpu->groups[g], entries, count, why);
        if (!b->groups[g]) {
            core_api->fail_at_call(call, "the bind group of group %u was refused: %s", g, why);
            return false;
        }
    }
    return true;
}

// The render pipeline p draws indexed with, its indices in format: its own, or a strip's, which WebGPU draws indexed
// only with its index format given, made with format inside error scopes when first needed and kept with p. NULL, with
// the device's reason in why, if the device refused it.
static WGPURenderPipeline indexed_pipeline(const cog_gfx_pipeline_object *p, cog_gfx_index_format format,
                                           char why[cog_gfx_why_size]) {
    cog_gfx_pipeline_gpu *gpu = p->gpu;
    if (!gpu->module) return gpu->pipeline;
    if (gpu->strips[format]) return gpu->strips[format];
    cog_gfx_catch_errors();
    WGPURenderPipeline made = cog_gfx_make_render_pipeline(cog_gfx_device(), &p->desc, gpu->module, gpu->layout,
                                                           cog_gfx_index_format_of(format));
    bool accepted = cog_gfx_caught(why);
    if (accepted && made) return gpu->strips[format] = made;
    if (made) wgpuRenderPipelineRelease(made);
    if (accepted) snprintf(why, cog_gfx_why_size, "the device made none");
    return nullptr;
}

// The pipeline and the bind groups are made first, so one refused encodes nothing.
bool cog_gfx_encode_draw(const cog_gfx_draw_plan *plan, const char *call) {
    const cog_gfx_pipeline_object *p = plan->bound_pipeline.pipeline;
    WGPURenderPipeline render = p->gpu->pipeline;
    if (plan->index) {
        char why[cog_gfx_why_size];
        render = indexed_pipeline(p, plan->index_format, why);
        if (!render) {
            core_api->fail_at_call(call, "the strip's pipeline for its index format was refused: %s", why);
            return false;
        }
    }
    bind_groups b;
    if (!make_bind_groups(&plan->bound_pipeline, &b, call)) return false;
    WGPURenderPassEncoder pass = cog_gfx_pass_begun();
    for (uint32_t g = 0, *offsets = b.offsets; g < b.count; offsets += b.dynamic[g++])
        wgpuRenderPassEncoderSetBindGroup(pass, g, b.groups[g], b.dynamic[g], offsets);
    wgpuRenderPassEncoderSetPipeline(pass, render);
    for (uint32_t slot = 0; slot < 4; slot++)
        if (p->desc.buffers[slot].stride)
            wgpuRenderPassEncoderSetVertexBuffer(pass, slot, plan->vertex[slot].object->gpu, 0, WGPU_WHOLE_SIZE);
    if (plan->index)
        wgpuRenderPassEncoderSetIndexBuffer(pass, plan->index->gpu, cog_gfx_index_format_of(plan->index_format), 0,
                                            WGPU_WHOLE_SIZE);
    if (plan->index && plan->arguments)
        wgpuRenderPassEncoderDrawIndexedIndirect(pass, plan->arguments->gpu, plan->arguments_offset);
    else if (plan->index)
        wgpuRenderPassEncoderDrawIndexed(pass, plan->count, plan->instance_count, plan->first, 0, plan->first_instance);
    else if (plan->arguments)
        wgpuRenderPassEncoderDrawIndirect(pass, plan->arguments->gpu, plan->arguments_offset);
    else
        wgpuRenderPassEncoderDraw(pass, plan->count, plan->instance_count, plan->first, plan->first_instance);
    return true;
}

// Its bind groups are made first, so one refused encodes nothing.
bool cog_gfx_encode_dispatch(const cog_gfx_dispatch_plan *plan, const char *call) {
    bind_groups b;
    if (!make_bind_groups(&plan->bound_pipeline, &b, call)) return false;
    WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(
        cog_gfx_frame_encoder(), &(WGPUComputePassDescriptor){.timestampWrites = cog_gfx_measure_pass()});
    for (uint32_t g = 0, *offsets = b.offsets; g < b.count; offsets += b.dynamic[g++])
        wgpuComputePassEncoderSetBindGroup(pass, g, b.groups[g], b.dynamic[g], offsets);
    wgpuComputePassEncoderSetPipeline(pass, plan->bound_pipeline.pipeline->gpu->compute);
    if (plan->arguments)
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(pass, plan->arguments->gpu, plan->arguments_offset);
    else
        wgpuComputePassEncoderDispatchWorkgroups(pass, plan->x, plan->y, plan->z);
    wgpuComputePassEncoderEnd(pass);
    wgpuComputePassEncoderRelease(pass);
    return true;
}

void cog_gfx_encode_viewport(cog_rect rect) {
    wgpuRenderPassEncoderSetViewport(cog_gfx_pass_begun(), rect.x, rect.y, rect.w, rect.h, 0, 1);
}

void cog_gfx_encode_scissor(cog_rect rect) {
    float left = roundf(rect.x), top = roundf(rect.y);
    wgpuRenderPassEncoderSetScissorRect(cog_gfx_pass_begun(), (uint32_t)left, (uint32_t)top,
                                        (uint32_t)(roundf(rect.x + rect.w) - left),
                                        (uint32_t)(roundf(rect.y + rect.h) - top));
}
