// Drawing on wgpu-native's device (api.md, Drawing; architecture.md, Graphics, Bindings, and Passes and drawing): the
// pipeline, vertex buffers and bindings set in the render callback, the viewport and scissor of the pass begun, and
// draws into it, each making the bind groups its pipeline's shader declares from the bindings set, never of a texture
// the pass renders into. All of it is the main thread's.
//
// What is set is kept until replaced or the pass ends: a ready pipeline's object, which stays until the frame ends,
// and a hold on each ready buffer, texture and sampler, whose GPU object a destroy inside the render callback may
// release at once. One set before it was ready, or released since, is skipped: a draw needing it draws nothing, and
// logs nothing (architecture.md, Resources).

#include "core/core.h"
#include "gfx/gfx.h"
#include "gfx/native/native.h"
#include "cog.h"

#include <math.h>

// A buffer, texture or sampler set: its object, held, or NULL while not ready.
typedef struct held {
    uint64_t handle; // 0 for none set
    cog_gfx_object *object;
} held;

// A binding set into a slot.
typedef struct bound {
    cog_gfx_slot slot;
    cog_gfx_kind kind;
    held resource;
    uint64_t offset, size; // a buffer's range
} bound;

static struct {
    bool pipeline_set;                       // whether a pipeline other than 0 was set, ready or not
    const cog_gfx_pipeline_object *pipeline; // the one set, NULL while it is not ready
    held vertex[4];
    bound *bindings;
    uint32_t count, capacity;
} draw;

static void let_go(held *h) {
    if (h->object) cog_gfx_object_drop(h->object);
    *h = (held){};
}

void cog_gfx_draw_reset(void) {
    for (uint32_t i = 0; i < 4; i++) let_go(&draw.vertex[i]);
    for (uint32_t i = 0; i < draw.count; i++) let_go(&draw.bindings[i].resource);
    draw.count = 0;
    draw.pipeline_set = false;
    draw.pipeline = nullptr;
}

static const cog_resource_type *const types[] = {
    [COG_GFX_KIND_BUFFER] = &cog_gfx_buffer_resource,
    [COG_GFX_KIND_TEXTURE] = &cog_gfx_texture_resource,
    [COG_GFX_KIND_SAMPLER] = &cog_gfx_sampler_resource,
};

// Holds the object of kind that handle holds, once ready, NULL before; failing call for a stale handle.
static held hold(uint64_t handle, cog_gfx_kind kind, const char *call) {
    cog_resource_state state;
    cog_gfx_object *object = cog_resource_object(handle, types[kind], call, &state, nullptr);
    if (!object || state != COG_RESOURCE_READY || !object->gpu) return (held){handle};
    cog_gfx_object_hold(object);
    return (held){handle, object};
}

// Whether h holds an object whose GPU object is still made.
static bool made(const held *h) {
    return h->object && h->object->gpu;
}

// The pass encoded, NULL while the pass begun draws nothing, and outside one, failing call.
static WGPURenderPassEncoder in_pass(const char *call) {
    if (!cog_gfx_in_pass()) cog_fail_at_call(call, "valid only inside a pass: begin one first");
    return cog_gfx_pass_begun();
}

// Whether p can draw into the pass begun, failing call if not.
static bool matches_pass(const cog_gfx_pipeline_object *p, const char *call) {
    cog_gfx_targets targets = cog_gfx_pass_targets();
    return cog_gfx_pipeline_fits(p, &targets, call);
}

// In a pass, a ready pipeline whose targets don't match the pass's is refused, and the one set before stays. Outside
// one, it is checked by each draw in the next.
void cog_gfx_set_pipeline(cog_gfx_pipeline pipeline) {
    static const char call[] = "cog_gfx_set_pipeline";
    if (!cog_gfx_may_draw(call) || !pipeline.id) return;
    const cog_gfx_pipeline_object *ready = cog_gfx_pipeline_ready(pipeline, call);
    if (ready && cog_gfx_pass_begun() && !matches_pass(ready, call)) return;
    draw.pipeline_set = true;
    draw.pipeline = ready;
}

void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count) {
    static const char call[] = "cog_gfx_set_vertex_buffers";
    if (!cog_gfx_may_draw(call)) return;
    if (count > 4) {
        cog_fail_at_call(call, "count is %u, more than the 4 vertex buffer slots", count);
        return;
    }
    if (count && !buffers) {
        cog_fail_at_call(call, "buffers is NULL with a count of %u", count);
        return;
    }
    for (uint32_t i = 0; i < 4; i++) {
        let_go(&draw.vertex[i]);
        if (i < count && buffers[i].id) draw.vertex[i] = hold(buffers[i].id, COG_GFX_KIND_BUFFER, call);
    }
}

// The binding set into slot, NULL for none.
static bound *bound_at(cog_gfx_slot slot) {
    for (uint32_t i = 0; i < draw.count; i++)
        if (draw.bindings[i].slot.group == slot.group && draw.bindings[i].slot.binding == slot.binding)
            return &draw.bindings[i];
    return nullptr;
}

void cog_gfx_set_binding(cog_gfx_slot slot, cog_gfx_bind bind) {
    static const char call[] = "cog_gfx_set_binding";
    if (!cog_gfx_may_draw(call)) return;
    bool data = bind.data.ptr || bind.data.size;
    if ((bind.buffer.id != 0) + (bind.texture.id != 0) + (bind.sampler.id != 0) + data > 1) {
        cog_fail_at_call(call, "bind sets more than one of buffer, texture, sampler and data");
        return;
    }
    if (data) {
        cog_fail_at_call(call, "a data binding is not supported yet");
        return;
    }
    cog_gfx_kind kind = bind.buffer.id    ? COG_GFX_KIND_BUFFER
                        : bind.texture.id ? COG_GFX_KIND_TEXTURE
                                          : COG_GFX_KIND_SAMPLER;
    uint64_t handle = bind.buffer.id | bind.texture.id | bind.sampler.id;
    // Handle 0 is ignored silently.
    if (!handle) return;
    bound *b = bound_at(slot);
    if (b) {
        let_go(&b->resource);
    } else {
        if (draw.count == draw.capacity) {
            draw.capacity = draw.capacity ? draw.capacity * 2 : 16;
            draw.bindings = cog_realloc(draw.bindings, draw.capacity * sizeof *draw.bindings);
        }
        b = &draw.bindings[draw.count++];
    }
    *b = (bound){
        .slot = slot, .kind = kind, .resource = hold(handle, kind, call), .offset = bind.offset, .size = bind.size};
}

// The kind of resource binding takes.
static cog_gfx_kind kind_taken(const cog_wgsl_binding *binding) {
    switch (binding->kind) {
    case COG_WGSL_TEXTURE:
    case COG_WGSL_STORAGE_TEXTURE: return COG_GFX_KIND_TEXTURE;
    case COG_WGSL_SAMPLER:
    case COG_WGSL_SAMPLER_COMPARISON: return COG_GFX_KIND_SAMPLER;
    default: return COG_GFX_KIND_BUFFER;
    }
}

// Whether every binding p's shader declares is set, of the kind it takes, and made: false, failing call naming one
// not set or of another kind, and silently while one is not ready.
static bool bindings_ready(const cog_gfx_pipeline_object *p, const char *call) {
    bool ready = true;
    for (uint32_t i = 0; i < p->binding_count; i++) {
        const cog_wgsl_binding *declared = &p->bindings[i];
        const bound *b = bound_at((cog_gfx_slot){declared->group, declared->binding});
        cog_gfx_kind kind = kind_taken(declared);
        if (!b) {
            cog_fail_at_call(call, "the binding \"%s\" at group %u, binding %u is not set", declared->name,
                             declared->group, declared->binding);
            return false;
        }
        if (b->kind != kind) {
            cog_fail_at_call(call, "the binding \"%s\" at group %u, binding %u takes a %s, not a %s", declared->name,
                             declared->group, declared->binding, types[kind]->name, types[b->kind]->name);
            return false;
        }
        if (kind == COG_GFX_KIND_TEXTURE && cog_gfx_pass_renders_into(b->resource.object)) {
            cog_fail_at_call(call, "the binding \"%s\" at group %u, binding %u is a texture the pass renders into",
                             declared->name, declared->group, declared->binding);
            return false;
        }
        ready &= made(&b->resource);
    }
    return ready;
}

// The bind group of group g of p, made from the bindings set, each ready.
static WGPUBindGroup make_group(const cog_gfx_pipeline_object *p, uint32_t g) {
    WGPUBindGroupEntry entries[p->binding_count + 1];
    uint32_t count = 0;
    for (uint32_t i = 0; i < p->binding_count; i++) {
        const cog_wgsl_binding *declared = &p->bindings[i];
        if (declared->group != g) continue;
        const bound *b = bound_at((cog_gfx_slot){declared->group, declared->binding});
        const cog_gfx_object *object = b->resource.object;
        WGPUBindGroupEntry entry = {.binding = declared->binding};
        switch (b->kind) {
        case COG_GFX_KIND_BUFFER:
            entry.buffer = object->gpu;
            entry.offset = b->offset;
            entry.size = b->size ? b->size : WGPU_WHOLE_SIZE;
            break;
        case COG_GFX_KIND_TEXTURE: entry.textureView = object->view; break;
        case COG_GFX_KIND_SAMPLER: entry.sampler = object->gpu; break;
        }
        entries[count++] = entry;
    }
    return wgpuDeviceCreateBindGroup(
        cog_gfx_device(),
        &(WGPUBindGroupDescriptor){.layout = p->gpu->groups[g], .entryCount = count, .entries = entries});
}

void cog_gfx_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t instance_count) {
    static const char call[] = "cog_gfx_draw";
    if (!cog_gfx_may_draw(call)) return;
    WGPURenderPassEncoder pass = in_pass(call);
    if (!pass) return;
    if (!draw.pipeline_set) {
        cog_fail_at_call(call, "no pipeline is set");
        return;
    }
    const cog_gfx_pipeline_object *p = draw.pipeline;
    if (!p) return;
    if (!matches_pass(p, call)) return;
    for (uint32_t slot = 0; slot < 4; slot++) {
        if (!p->desc.buffers[slot].stride) continue;
        if (!draw.vertex[slot].handle) {
            cog_fail_at_call(call, "the pipeline's vertex buffer slot %u is not set", slot);
            return;
        }
        if (!made(&draw.vertex[slot])) return;
    }
    if (!bindings_ready(p, call)) return;
    wgpuRenderPassEncoderSetPipeline(pass, p->gpu->pipeline);
    for (uint32_t slot = 0; slot < 4; slot++)
        if (p->desc.buffers[slot].stride)
            wgpuRenderPassEncoderSetVertexBuffer(pass, slot, draw.vertex[slot].object->gpu, 0, WGPU_WHOLE_SIZE);
    for (uint32_t g = 0; g < p->gpu->group_count; g++) {
        WGPUBindGroup group = make_group(p, g);
        wgpuRenderPassEncoderSetBindGroup(pass, g, group, 0, nullptr);
        // The pass holds it from here.
        wgpuBindGroupRelease(group);
    }
    wgpuRenderPassEncoderDraw(pass, vertex_count, instance_count, first_vertex, 0);
}

// The viewport and the scissor are WebGPU's own state of the pass, which each pass starts as the whole target.
void cog_gfx_set_viewport(cog_rect rect) {
    static const char call[] = "cog_gfx_set_viewport";
    if (!cog_gfx_may_draw(call)) return;
    WGPURenderPassEncoder pass = in_pass(call);
    if (!pass || !cog_gfx_rect_inside(rect, cog_gfx_pass_size(), call)) return;
    wgpuRenderPassEncoderSetViewport(pass, rect.x, rect.y, rect.w, rect.h, 0, 1);
}

// The scissor's edges are rounded to whole pixels.
void cog_gfx_set_scissor(cog_rect rect) {
    static const char call[] = "cog_gfx_set_scissor";
    if (!cog_gfx_may_draw(call)) return;
    WGPURenderPassEncoder pass = in_pass(call);
    if (!pass || !cog_gfx_rect_inside(rect, cog_gfx_pass_size(), call)) return;
    float left = roundf(rect.x), top = roundf(rect.y);
    wgpuRenderPassEncoderSetScissorRect(pass, (uint32_t)left, (uint32_t)top, (uint32_t)(roundf(rect.x + rect.w) - left),
                                        (uint32_t)(roundf(rect.y + rect.h) - top));
}
