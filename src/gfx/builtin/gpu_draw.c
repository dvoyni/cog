// The draws and dispatches base checked, encoded through webgpu.h on every system (api.md, Drawing; architecture.md,
// Graphics, Bindings, and Passes and drawing; base.h): each draw into the pass begun, its bind groups, cached, its
// pipeline, vertex and index buffers, each given only where the pass has another, and its arguments; each dispatch in a
// compute pass of its own on the frame's commands, in order with the render passes; and the pass's viewport and
// scissor. A binding the shader takes as a uniform buffer among its first few takes a dynamic offset, so draws whose
// data bindings differ only in their bytes share a bind group. All of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// A bind group a draw or dispatch sets, cached, with its dynamic offsets, and what it was made from: its layout and the
// stamp of what was set in it, the same two giving the same group until one is dropped.
typedef struct bind_group {
    WGPUBindGroup group;
    WGPUBindGroupLayout layout;
    uint64_t stamp;
    uint32_t dynamic;
    uint32_t offsets[cog_gfx_max_dynamic_uniforms];
} bind_group;

// What the pass begun was given and still has, so that a draw gives it only what differs: most draws of a frame share
// all but a material's group or an atlas's with the one before, and each set costs the device, and on the web a call
// out of wasm. A pointer tells what it was given, since an object goes only once the frame is submitted; a bind group
// may go earlier, and all of it is forgotten then.
static struct {
    WGPURenderPipeline pipeline;
    WGPUBuffer vertex[4], index;
    WGPUIndexFormat index_format;
    bind_group groups[cog_gfx_max_bind_groups];
} pass_state;

void cog_gfx_forget_pass_state(void) {
    memset(&pass_state, 0, sizeof pass_state);
}

// Makes group g of p, whose bindings are those from first to end in its order, from what was found for them, cached:
// false, failing call, if the device refused it.
static bool make_bind_group(const cog_gfx_pipeline_object *p, uint32_t g, uint32_t first, uint32_t end, bind_group *b,
                            const char *call) {
    cog_gfx_group_entry entries[end - first + 1];
    uint32_t count = 0;
    *b = (bind_group){.layout = p->gpu->groups[g], .stamp = p->group_stamps[g]};
    for (uint32_t at = first; at < end; at++) {
        const cog_gfx_found_binding *f = &p->found_bindings[at];
        const cog_gfx_object *object = f->bound->resource.object;
        WGPUBindGroupEntry entry = {.binding = p->ordered_bindings[at].binding->binding};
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
        if (p->ordered_bindings[at].dynamic) {
            b->offsets[b->dynamic++] = (uint32_t)entry.offset;
            entry.offset = 0;
        }
        entries[count++] = (cog_gfx_group_entry){entry, object};
    }
    char why[cog_gfx_why_size];
    b->group = cog_gfx_bind_group(b->layout, entries, count, why);
    if (!b->group) core_api->fail_at_call(call, "the bind group of group %u was refused: %s", g, why);
    return b->group;
}

// Makes the bind groups of p into groups, those pass_groups, NULL for none, has as they are left zeros: false, failing
// call, if the device refused one.
static bool make_bind_groups(const cog_gfx_pipeline_object *p, const bind_group *pass_groups,
                             bind_group groups[cog_gfx_max_bind_groups], const char *call) {
    for (uint32_t g = 0, first = 0, end = 0; g < p->gpu->group_count; g++, first = end) {
        while (end < p->binding_count && p->ordered_bindings[end].binding->group == g) end++;
        const bind_group *current = pass_groups ? &pass_groups[g] : nullptr;
        if (current && current->group && current->layout == p->gpu->groups[g] && current->stamp == p->group_stamps[g])
            groups[g] = (bind_group){};
        else if (!make_bind_group(p, g, first, end, &groups[g], call))
            return false;
    }
    return true;
}

// Gives pass group g, unless it has the same one with the same offsets.
static void give_bind_group(WGPURenderPassEncoder pass, uint32_t g, const bind_group *b) {
    bind_group *current = &pass_state.groups[g];
    if (b->group != current->group || memcmp(b->offsets, current->offsets, sizeof b->offsets))
        wgpuRenderPassEncoderSetBindGroup(pass, g, b->group, b->dynamic, b->offsets);
    *current = *b;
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
    const cog_gfx_pipeline_object *p = plan->pipeline;
    WGPURenderPipeline render = p->gpu->pipeline;
    if (plan->index) {
        char why[cog_gfx_why_size];
        render = indexed_pipeline(p, plan->index_format, why);
        if (!render) {
            core_api->fail_at_call(call, "the strip's pipeline for its index format was refused: %s", why);
            return false;
        }
    }
    bind_group groups[cog_gfx_max_bind_groups];
    if (!make_bind_groups(p, pass_state.groups, groups, call)) return false;
    WGPURenderPassEncoder pass = cog_gfx_pass_begun();
    for (uint32_t g = 0; g < p->gpu->group_count; g++)
        if (groups[g].group) give_bind_group(pass, g, &groups[g]);
    if (render != pass_state.pipeline) wgpuRenderPassEncoderSetPipeline(pass, pass_state.pipeline = render);
    for (uint32_t slot = 0; slot < 4; slot++) {
        if (!p->desc.buffers[slot].stride) continue;
        WGPUBuffer buffer = plan->vertex[slot].object->gpu;
        if (buffer != pass_state.vertex[slot])
            wgpuRenderPassEncoderSetVertexBuffer(pass, slot, pass_state.vertex[slot] = buffer, 0, WGPU_WHOLE_SIZE);
    }
    if (plan->index) {
        WGPUIndexFormat format = cog_gfx_index_format_of(plan->index_format);
        if (plan->index->gpu != pass_state.index || format != pass_state.index_format) {
            pass_state.index = plan->index->gpu;
            pass_state.index_format = format;
            wgpuRenderPassEncoderSetIndexBuffer(pass, pass_state.index, format, 0, WGPU_WHOLE_SIZE);
        }
    }
    if (plan->index && plan->arguments)
        wgpuRenderPassEncoderDrawIndexedIndirect(pass, plan->arguments->gpu, plan->arguments_offset);
    else if (plan->index)
        wgpuRenderPassEncoderDrawIndexed(pass, plan->count, plan->instance_count, plan->first, 0, plan->first_instance);
    else if (plan->arguments)
        wgpuRenderPassEncoderDrawIndirect(pass, plan->arguments->gpu, plan->arguments_offset);
    else
        wgpuRenderPassEncoderDraw(pass, plan->count, plan->instance_count, plan->first, plan->first_instance);
    // wgpu leaves out a draw of nothing, but for an indirect one.
    if (plan->arguments || (plan->count && plan->instance_count)) cog_gfx_tell_drawn();
    return true;
}

// Its bind groups are made first, so one refused encodes nothing.
bool cog_gfx_encode_dispatch(const cog_gfx_dispatch_plan *plan, const char *call) {
    bind_group groups[cog_gfx_max_bind_groups];
    if (!make_bind_groups(plan->pipeline, nullptr, groups, call)) return false;
    WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(
        cog_gfx_frame_encoder(), &(WGPUComputePassDescriptor){.timestampWrites = cog_gfx_measure_pass()});
    for (uint32_t g = 0; g < plan->pipeline->gpu->group_count; g++)
        wgpuComputePassEncoderSetBindGroup(pass, g, groups[g].group, groups[g].dynamic, groups[g].offsets);
    wgpuComputePassEncoderSetPipeline(pass, plan->pipeline->gpu->compute);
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
