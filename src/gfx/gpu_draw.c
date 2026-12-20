// Drawing through webgpu.h on every system (api.md, Drawing; architecture.md, Graphics, Bindings, and Passes and
// drawing): the pipeline, vertex and index buffers and bindings set in the render callback; the viewport and scissor of
// the pass begun; draws into it, indexed, instanced and indirect; and compute dispatches outside passes, each in a
// compute pass of its own on the frame's commands, in order with the render passes. Each draw or dispatch checks what
// it reads before it encodes anything, since one WebGPU validation error loses the frame: the bindings its pipeline's
// shader declares against those set, never a texture the pass renders into, whose bind groups it sets, cached, and the
// ranges its buffers hold. All of it is the main thread's.
//
// What is set is kept until replaced or the pass ends, across pipeline changes: a ready pipeline's object, which stays
// until the frame ends; a hold on each ready buffer, texture and sampler, whose GPU object a destroy releases only at
// step 2 of the next frame; and each data binding's bytes, copied into the frame's uniform memory as it is set, so each
// draw reads the bytes set before it. One set before it was ready, or released since, is skipped: a draw needing it
// draws nothing, and logs nothing (architecture.md, Resources). A binding the shader takes as a uniform buffer among
// its first few takes a dynamic offset, so draws whose data bindings differ only in their bytes share a bind group.

#include "gfx/gfx.h"
#include "gfx/gpu.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

// A buffer, texture or sampler set: its object, held, or NULL while not ready.
typedef struct held {
    uint64_t handle; // 0 for none set
    cog_gfx_object *object;
} held;

// What a binding is set to: one of the gfx kinds, or data.
typedef enum bound_kind { BOUND_BUFFER, BOUND_TEXTURE, BOUND_SAMPLER, BOUND_DATA } bound_kind;

// A binding set into a slot.
typedef struct bound {
    cog_gfx_slot slot;
    bound_kind kind;
    held resource;         // a buffer's, texture's or sampler's
    uint64_t offset, size; // a buffer's range, size 0 to its end; data's place in its uniform block
    WGPUBuffer block;      // data's uniform block
} bound;

// A binding the pipeline's shader declares, as a draw finds it set: the binding, and the bytes a buffer's range covers.
typedef struct found {
    const bound *bound;
    uint64_t size;
} found;

static struct {
    bool pipeline_set;                       // whether a pipeline other than 0 was set, ready or not
    const cog_gfx_pipeline_object *pipeline; // the one set, NULL while it is not ready
    held vertex[4];
    held index;
    cog_gfx_index_format index_format;
    bound *bindings;
    uint32_t count, capacity;
    // The bindings the pipeline ordered_for declares, ordered as it was set, and each draw's finds.
    const cog_gfx_pipeline_object *ordered_for;
    cog_gfx_ordered *order;
    found *found;
    uint32_t order_capacity;
} draw;

static void let_go(held *h) {
    if (h->object) cog_gfx_object_drop(h->object);
    *h = (held){};
}

void cog_gfx_draw_reset(void) {
    for (uint32_t i = 0; i < 4; i++) let_go(&draw.vertex[i]);
    let_go(&draw.index);
    for (uint32_t i = 0; i < draw.count; i++) let_go(&draw.bindings[i].resource);
    draw.count = 0;
    draw.pipeline_set = false;
    draw.pipeline = draw.ordered_for = nullptr;
}

static const cog_resource_type *const types[] = {
    [COG_GFX_KIND_BUFFER] = &cog_gfx_buffer_resource,
    [COG_GFX_KIND_TEXTURE] = &cog_gfx_texture_resource,
    [COG_GFX_KIND_SAMPLER] = &cog_gfx_sampler_resource,
};

static const char *kind_name(bound_kind kind) {
    return kind == BOUND_DATA ? "data" : types[kind]->name;
}

// The object of kind that handle holds, once ready and made, NULL before; failing call for a stale handle.
static cog_gfx_object *ready_object(uint64_t handle, cog_gfx_kind kind, const char *call) {
    cog_resource_state state;
    cog_gfx_object *object = core_api->resource_object(handle, types[kind], call, &state, nullptr);
    return object && state == COG_RESOURCE_READY && object->gpu ? object : nullptr;
}

// Holds the object of kind that handle holds, once ready, NULL before; failing call for a stale handle.
static held hold(uint64_t handle, cog_gfx_kind kind, const char *call) {
    cog_gfx_object *object = ready_object(handle, kind, call);
    if (object) cog_gfx_object_hold(object);
    return (held){handle, object};
}

// Whether h holds an object whose GPU object is still made.
static bool made(const held *h) {
    return h->object && h->object->gpu;
}

// The pass encoded, NULL while the pass begun draws nothing, and outside one, failing call.
static WGPURenderPassEncoder in_pass(const char *call) {
    if (!cog_gfx_in_pass()) core_api->fail_at_call(call, "valid only inside a pass: begin one first");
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
    const cog_gfx_pipeline_object *p = draw.pipeline = ready;
    if (!p || p == draw.ordered_for) return;
    if (p->binding_count > draw.order_capacity) {
        draw.order_capacity = p->binding_count;
        draw.order = core_api->realloc(draw.order, draw.order_capacity * sizeof *draw.order);
        draw.found = core_api->realloc(draw.found, draw.order_capacity * sizeof *draw.found);
    }
    cog_gfx_order_bindings(p->bindings, p->binding_count, draw.order);
    draw.ordered_for = p;
}

void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count) {
    static const char call[] = "cog_gfx_set_vertex_buffers";
    if (!cog_gfx_may_draw(call)) return;
    if (count > 4) {
        core_api->fail_at_call(call, "count is %u, more than the 4 vertex buffer slots", count);
        return;
    }
    if (count && !buffers) {
        core_api->fail_at_call(call, "buffers is NULL with a count of %u", count);
        return;
    }
    for (uint32_t i = 0; i < 4; i++) {
        let_go(&draw.vertex[i]);
        if (i < count && buffers[i].id) draw.vertex[i] = hold(buffers[i].id, COG_GFX_KIND_BUFFER, call);
    }
}

void cog_gfx_set_index_buffer(cog_gfx_buffer buffer, cog_gfx_index_format format) {
    static const char call[] = "cog_gfx_set_index_buffer";
    if (!cog_gfx_may_draw(call)) return;
    if (format != COG_GFX_INDEX_U16 && format != COG_GFX_INDEX_U32) {
        core_api->fail_at_call(call, "format is %u, no cog_gfx_index_format", format);
        return;
    }
    let_go(&draw.index);
    draw.index_format = format;
    if (buffer.id) draw.index = hold(buffer.id, COG_GFX_KIND_BUFFER, call);
}

// ---- setting bindings

// The binding set into slot, NULL for none.
static bound *bound_at(cog_gfx_slot slot) {
    for (uint32_t i = 0; i < draw.count; i++)
        if (draw.bindings[i].slot.group == slot.group && draw.bindings[i].slot.binding == slot.binding)
            return &draw.bindings[i];
    return nullptr;
}

static bool has_data(const cog_gfx_bind *bind) {
    return bind->data.ptr || bind->data.size;
}

// Whether bind can be set, failing call naming it "bind", or "binds[index]" for an index of 0 and up, if not.
static bool bind_ok(const cog_gfx_bind *bind, int64_t index, const char *call) {
    bool data = has_data(bind);
    int set = (bind->buffer.id != 0) + (bind->texture.id != 0) + (bind->sampler.id != 0) + data;
    if (set <= 1 && (!data || (bind->data.ptr && bind->data.size && bind->data.size <= cog_gfx_max_uniform_size)))
        return true;
    char name[24] = "bind";
    if (index >= 0) snprintf(name, sizeof name, "binds[%" PRId64 "]", index);
    if (set > 1)
        core_api->fail_at_call(call, "%s sets more than one of buffer, texture, sampler and data", name);
    else if (!bind->data.ptr)
        core_api->fail_at_call(call, "%s.data.ptr is NULL with a size of %zu", name, bind->data.size);
    else if (!bind->data.size)
        core_api->fail_at_call(call, "%s.data.size is 0", name);
    else
        core_api->fail_at_call(call, "%s.data is %zu bytes, more than the %u a uniform binding holds", name,
                         bind->data.size, cog_gfx_max_uniform_size);
    return false;
}

// Sets bind, which bind_ok found right, into slot; one setting nothing is ignored.
static void set(cog_gfx_slot slot, const cog_gfx_bind *bind, const char *call) {
    uint64_t handle = bind->buffer.id | bind->texture.id | bind->sampler.id;
    if (!handle && !has_data(bind)) return;
    bound b = {.slot = slot};
    if (has_data(bind)) {
        cog_gfx_uniform at = cog_gfx_uniform_write(bind->data);
        b.kind = BOUND_DATA;
        b.block = at.buffer;
        b.offset = at.offset;
        b.size = bind->data.size;
    } else {
        cog_gfx_kind kind = bind->buffer.id    ? COG_GFX_KIND_BUFFER
                            : bind->texture.id ? COG_GFX_KIND_TEXTURE
                                               : COG_GFX_KIND_SAMPLER;
        b.kind = (bound_kind)kind;
        b.resource = hold(handle, kind, call);
        b.offset = bind->offset;
        b.size = bind->size;
    }
    bound *into = bound_at(slot);
    if (into) {
        let_go(&into->resource);
    } else {
        if (draw.count == draw.capacity) {
            draw.capacity = draw.capacity ? draw.capacity * 2 : 16;
            draw.bindings = core_api->realloc(draw.bindings, draw.capacity * sizeof *draw.bindings);
        }
        into = &draw.bindings[draw.count++];
    }
    *into = b;
}

void cog_gfx_set_binding(cog_gfx_slot slot, cog_gfx_bind bind) {
    static const char call[] = "cog_gfx_set_binding";
    if (cog_gfx_may_draw(call) && bind_ok(&bind, -1, call)) set(slot, &bind, call);
}

void cog_gfx_set_group(uint32_t group, const cog_gfx_bind *binds, uint32_t count) {
    static const char call[] = "cog_gfx_set_group";
    if (!cog_gfx_may_draw(call)) return;
    if (count && !binds) {
        core_api->fail_at_call(call, "binds is NULL with a count of %u", count);
        return;
    }
    // All or none: each is checked before any is set.
    for (uint32_t i = 0; i < count; i++)
        if (!bind_ok(&binds[i], i, call)) return;
    for (uint32_t i = 0; i < count; i++) set((cog_gfx_slot){group, i}, &binds[i], call);
}

// ---- checking bindings

// Fails call naming declared, then what fmt says of it.
[[gnu::format(printf, 3, 4)]] static void fail_binding(const char *call, const cog_wgsl_binding *declared,
                                                       const char *fmt, ...) {
    char what[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(what, sizeof what, fmt, args);
    va_end(args);
    core_api->fail_at_call(call, "the binding \"%s\" at group %u, binding %u %s", declared->name, declared->group,
                     declared->binding, what);
}

// What each kind of declaration takes: a mask of bound kinds, and its name for errors.
static const struct {
    uint8_t kinds;
    const char *name;
} takes[] = {
    [COG_WGSL_UNIFORM] = {1 << BOUND_BUFFER | 1 << BOUND_DATA, "buffer or data"},
    [COG_WGSL_STORAGE_READ] = {1 << BOUND_BUFFER, "buffer"},
    [COG_WGSL_STORAGE_READ_WRITE] = {1 << BOUND_BUFFER, "buffer"},
    [COG_WGSL_TEXTURE] = {1 << BOUND_TEXTURE, "texture"},
    [COG_WGSL_STORAGE_TEXTURE] = {1 << BOUND_TEXTURE, "texture"},
    [COG_WGSL_SAMPLER] = {1 << BOUND_SAMPLER, "sampler"},
    [COG_WGSL_SAMPLER_COMPARISON] = {1 << BOUND_SAMPLER, "sampler"},
};

// Whether the buffer f binds suits declared, a buffer binding, failing call if not; sets the bytes its range covers.
static bool buffer_suits(const cog_wgsl_binding *declared, found *f, const char *call) {
    const bound *b = f->bound;
    bool uniform = declared->kind == COG_WGSL_UNIFORM;
    uint32_t usage = uniform ? COG_GFX_BUFFER_UNIFORM : COG_GFX_BUFFER_STORAGE;
    if (!(b->resource.object->usage & usage)) {
        fail_binding(call, declared, "is a %s buffer, and the buffer bound lacks COG_GFX_BUFFER_%s usage",
                     uniform ? "uniform" : "storage", uniform ? "UNIFORM" : "STORAGE");
        return false;
    }
    if (b->offset % cog_gfx_uniform_alignment) {
        fail_binding(call, declared, "has a range at offset %" PRIu64 ", not a multiple of %u", b->offset,
                     cog_gfx_uniform_alignment);
        return false;
    }
    uint64_t buffer = wgpuBufferGetSize(b->resource.object->gpu);
    if (b->offset >= buffer || b->size > buffer - b->offset) {
        fail_binding(call, declared, "has a range of %" PRIu64 " bytes at %" PRIu64 ", past the buffer's %" PRIu64,
                     b->size, b->offset, buffer);
        return false;
    }
    f->size = b->size ? b->size : buffer - b->offset;
    if (uniform && f->size > cog_gfx_max_uniform_size) {
        fail_binding(call, declared, "has a range of %" PRIu64 " bytes, more than the %u a uniform binding holds",
                     f->size, cog_gfx_max_uniform_size);
        return false;
    }
    if (!uniform && f->size % 4) {
        fail_binding(call, declared, "has a range of %" PRIu64 " bytes, not a multiple of 4", f->size);
        return false;
    }
    return true;
}

// The WGSL dimension each texture type is bound as, and its name in errors. cog has no cube arrays.
static const struct {
    cog_wgsl_dimension dimension;
    const char *name;
} dimensions[] = {
    [COG_GFX_TEXTURE_2D] = {COG_WGSL_2D, "2D"},
    [COG_GFX_TEXTURE_2D_ARRAY] = {COG_WGSL_2D_ARRAY, "a 2D array"},
    [COG_GFX_TEXTURE_CUBE] = {COG_WGSL_CUBE, "a cube"},
    [COG_GFX_TEXTURE_3D] = {COG_WGSL_3D, "3D"},
};

// The WGSL texel format a storage texture of format is declared with, NO_TEXEL for one no storage texture has.
static cog_wgsl_texel texel_of(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_RGBA8: return COG_WGSL_RGBA8UNORM;
    case COG_GFX_FORMAT_BGRA8: return COG_WGSL_BGRA8UNORM;
    case COG_GFX_FORMAT_RGBA16F: return COG_WGSL_RGBA16FLOAT;
    case COG_GFX_FORMAT_R32F: return COG_WGSL_R32FLOAT;
    case COG_GFX_FORMAT_RG32F: return COG_WGSL_RG32FLOAT;
    case COG_GFX_FORMAT_RGBA32F: return COG_WGSL_RGBA32FLOAT;
    case COG_GFX_FORMAT_R32U: return COG_WGSL_R32UINT;
    default: return COG_WGSL_NO_TEXEL;
    }
}

// The sample type a texture of format is read as: depth for the depth formats, u32 for R32U, f32 for the others.
static cog_wgsl_sample sample_of(cog_gfx_format format) {
    if (cog_gfx_format_layout_of(format).depth) return COG_WGSL_DEPTH;
    return format == COG_GFX_FORMAT_R32U ? COG_WGSL_U32 : COG_WGSL_F32;
}

// Whether the texture b binds suits declared, a texture binding, as it was created, failing call if not: its type's
// dimension; for a storage declaration, storage, its format's texel format and one mip, as a storage view has; and for
// a sampled one, multisampled or not as declared, and its format's sample type.
static bool texture_suits(const cog_wgsl_binding *declared, const bound *b, const char *call) {
    const cog_gfx_texture_shape *shape = &b->resource.object->texture;
    const char *format = cog_gfx_format_name(shape->format);
    char is[96] = "";
    if (declared->dimension != dimensions[shape->type].dimension)
        snprintf(is, sizeof is, "%s", dimensions[shape->type].name);
    else if (declared->kind == COG_WGSL_STORAGE_TEXTURE && !shape->storage)
        snprintf(is, sizeof is, "not created with storage");
    else if (declared->kind == COG_WGSL_STORAGE_TEXTURE && texel_of(shape->format) != declared->format)
        snprintf(is, sizeof is, "%s", format);
    else if (declared->kind == COG_WGSL_STORAGE_TEXTURE && shape->mips > 1)
        snprintf(is, sizeof is, "of %u mips, where a storage binding takes one", shape->mips);
    else if (declared->kind == COG_WGSL_TEXTURE && declared->multisampled != (shape->samples > 1))
        snprintf(is, sizeof is, "%smultisampled", shape->samples > 1 ? "" : "not ");
    else if (declared->kind == COG_WGSL_TEXTURE && declared->sample != sample_of(shape->format))
        snprintf(is, sizeof is, "%s", format);
    if (!*is) return true;
    fail_binding(call, declared, "is a %s, and the texture bound is %s", declared->type, is);
    return false;
}

// Whether the sampler b binds suits declared, comparing or not as it is, failing call if not.
static bool sampler_suits(const cog_wgsl_binding *declared, const bound *b, const char *call) {
    bool comparing = b->resource.object->sampler.compare != COG_GFX_COMPARE_DEFAULT;
    if (comparing == (declared->kind == COG_WGSL_SAMPLER_COMPARISON)) return true;
    fail_binding(call, declared, "is a %s, and the sampler bound is %scomparing", declared->type,
                 comparing ? "" : "not ");
    return false;
}

// Whether f's binding, set for declared and made, suits it, failing call if not.
static bool suits(const cog_wgsl_binding *declared, found *f, const char *call) {
    switch (f->bound->kind) {
    case BOUND_BUFFER: return buffer_suits(declared, f, call);
    case BOUND_TEXTURE: return texture_suits(declared, f->bound, call);
    case BOUND_SAMPLER: return sampler_suits(declared, f->bound, call);
    case BOUND_DATA: f->size = f->bound->size; return true;
    }
    return true;
}

// Whether every binding the pipeline set declares is set, of the kind it takes, made and suiting it, finding each into
// draw.found: false, failing call naming one not set, of another kind or not suiting it, and silently while one is not
// ready.
static bool bindings_ready(const cog_gfx_pipeline_object *p, const char *call) {
    bool ready = true;
    for (uint32_t i = 0; i < p->binding_count; i++) {
        const cog_wgsl_binding *declared = draw.order[i].binding;
        found *f = &draw.found[i];
        f->bound = bound_at((cog_gfx_slot){declared->group, declared->binding});
        if (!f->bound) {
            fail_binding(call, declared, "is not set");
            return false;
        }
        if (!(takes[declared->kind].kinds & 1 << f->bound->kind)) {
            fail_binding(call, declared, "takes a %s, not a %s", takes[declared->kind].name,
                         kind_name(f->bound->kind));
            return false;
        }
        if (f->bound->kind == BOUND_TEXTURE && cog_gfx_pass_renders_into(f->bound->resource.object)) {
            fail_binding(call, declared, "is a texture the pass renders into");
            return false;
        }
        if (f->bound->kind != BOUND_DATA && !made(&f->bound->resource))
            ready = false;
        else if (!suits(declared, f, call))
            return false;
    }
    return ready;
}

// ---- drawing and dispatching

// The bind groups a draw or dispatch sets: each group's, cached, and its dynamic offsets, all groups' in order.
typedef struct bind_groups {
    uint32_t count;
    WGPUBindGroup groups[cog_gfx_max_bind_groups];
    uint32_t dynamic[cog_gfx_max_bind_groups]; // each group's dynamic offsets
    uint32_t offsets[cog_gfx_max_dynamic_uniforms];
} bind_groups;

// Makes the bind groups of p from the bindings found for it, cached: false, failing call, if the device refused one.
static bool make_bind_groups(const cog_gfx_pipeline_object *p, bind_groups *b, const char *call) {
    b->count = p->gpu->group_count;
    uint32_t at = 0, offset_count = 0;
    for (uint32_t g = 0; g < b->count; g++) {
        cog_gfx_group_entry entries[p->binding_count + 1];
        uint32_t count = 0;
        b->dynamic[g] = 0;
        for (; at < p->binding_count && draw.order[at].binding->group == g; at++) {
            const found *f = &draw.found[at];
            const cog_gfx_object *object = f->bound->resource.object;
            WGPUBindGroupEntry entry = {.binding = draw.order[at].binding->binding};
            switch (f->bound->kind) {
            case BOUND_BUFFER: entry.buffer = object->gpu; break;
            case BOUND_DATA: entry.buffer = f->bound->block; break;
            case BOUND_TEXTURE: entry.textureView = object->view; break;
            case BOUND_SAMPLER: entry.sampler = object->gpu; break;
            }
            if (entry.buffer) {
                entry.offset = f->bound->offset;
                entry.size = f->size;
            }
            // A dynamic offset is given as the group is set, so draws differing only in it share the bind group.
            if (draw.order[at].dynamic) {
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

// The pipeline set, checked for a draw into the pass begun, with its vertex buffers and bindings, before anything is
// encoded: NULL, failing call, outside a pass, with no pipeline set, one not matching the pass, such as a compute
// one, a vertex buffer or binding missing, or a binding WebGPU would refuse; NULL silently while one is not ready,
// and in a pass that draws nothing, refused or waiting for a texture.
static const cog_gfx_pipeline_object *draw_ready(const char *call) {
    if (!in_pass(call)) return nullptr;
    if (!draw.pipeline_set) {
        core_api->fail_at_call(call, "no pipeline is set");
        return nullptr;
    }
    const cog_gfx_pipeline_object *p = draw.pipeline;
    if (!p || !matches_pass(p, call)) return nullptr;
    for (uint32_t slot = 0; slot < 4; slot++) {
        if (!p->desc.buffers[slot].stride) continue;
        if (!draw.vertex[slot].handle) {
            core_api->fail_at_call(call, "the pipeline's vertex buffer slot %u is not set", slot);
            return nullptr;
        }
        if (!made(&draw.vertex[slot])) return nullptr;
    }
    return bindings_ready(p, call) ? p : nullptr;
}

// Whether p's vertex buffers hold the vertices a draw reads, to vertex_end, and its per-instance ones the instances,
// as WebGPU counts them, failing call if not. An indexed draw reads vertices its indices give, which only the GPU
// reads, so it gives a vertex_end of 0.
static bool vertices_fit(const cog_gfx_pipeline_object *p, uint64_t vertex_end, uint64_t instances, const char *call) {
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &p->desc.buffers[slot];
        if (!layout->stride) continue;
        uint64_t size = wgpuBufferGetSize(draw.vertex[slot].object->gpu), reach = p->reach[slot];
        uint64_t holds = size < reach ? 0 : (size - reach) / layout->stride + 1;
        uint64_t reads = layout->per_instance ? instances : vertex_end;
        if (reads <= holds) continue;
        const char *what = layout->per_instance ? "instances" : "vertices";
        core_api->fail_at_call(call, "the vertex buffer in slot %u holds %" PRIu64 " %s, and the draw reads %" PRIu64, slot,
                         holds, what, reads);
        return false;
    }
    return true;
}

// The bytes of an index in each cog_gfx_index_format.
static const uint32_t index_bytes[] = {[COG_GFX_INDEX_U16] = 2, [COG_GFX_INDEX_U32] = 4};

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

// Whether the index buffer set can serve an indexed draw of p reading count indices from first: false, failing call,
// for none set, one without INDEX usage or holding fewer, or a strip's pipeline for its format refused; false silently
// while it is not ready. Sets the render pipeline it draws with.
static bool indices_ready(const cog_gfx_pipeline_object *p, uint64_t first, uint64_t count, WGPURenderPipeline *render,
                          const char *call) {
    if (!draw.index.handle) {
        core_api->fail_at_call(call, "no index buffer is set");
        return false;
    }
    if (!made(&draw.index)) return false;
    if (!(draw.index.object->usage & COG_GFX_BUFFER_INDEX)) {
        core_api->fail_at_call(call, "the index buffer set lacks COG_GFX_BUFFER_INDEX usage");
        return false;
    }
    uint64_t holds = wgpuBufferGetSize(draw.index.object->gpu) / index_bytes[draw.index_format];
    if (first + count > holds) {
        core_api->fail_at_call(call, "the draw reads indices %" PRIu64 " to %" PRIu64 ", past the %" PRIu64
                         " the index buffer holds", first, first + count - 1, holds);
        return false;
    }
    char why[cog_gfx_why_size];
    *render = indexed_pipeline(p, draw.index_format, why);
    if (!*render) core_api->fail_at_call(call, "the strip's pipeline for its index format was refused: %s", why);
    return *render != nullptr;
}

// The GPU buffer holding an indirect draw's or dispatch's arguments, size bytes at offset in handle: NULL silently for
// 0 and while it is not ready, and NULL, failing call, for one without INDIRECT usage, an offset not a multiple of 4
// or arguments past its end.
static WGPUBuffer arguments(cog_gfx_buffer handle, uint64_t offset, uint64_t size, const char *call) {
    const cog_gfx_object *buffer = handle.id ? ready_object(handle.id, COG_GFX_KIND_BUFFER, call) : nullptr;
    if (!buffer) return nullptr;
    uint64_t holds = wgpuBufferGetSize(buffer->gpu);
    if (!(buffer->usage & COG_GFX_BUFFER_INDIRECT))
        core_api->fail_at_call(call, "the buffer lacks COG_GFX_BUFFER_INDIRECT usage");
    else if (offset % 4)
        core_api->fail_at_call(call, "offset %" PRIu64 " is not a multiple of 4", offset);
    else if (offset > holds || size > holds - offset)
        core_api->fail_at_call(call, "the %" PRIu64 " bytes of arguments at offset %" PRIu64
                         " run past the buffer's %" PRIu64, size, offset, holds);
    else
        return buffer->gpu;
    return nullptr;
}

// Encodes p's draw state into the pass begun, with render as its pipeline: its bind groups, made first, so one refused
// encodes nothing, failing call; then the pipeline, its vertex buffers and, if indexed, the index buffer set. The pass,
// or NULL if nothing was encoded.
static WGPURenderPassEncoder encode_draw(const cog_gfx_pipeline_object *p, WGPURenderPipeline render, bool indexed,
                                         const char *call) {
    bind_groups b;
    if (!make_bind_groups(p, &b, call)) return nullptr;
    WGPURenderPassEncoder pass = cog_gfx_pass_begun();
    for (uint32_t g = 0, *offsets = b.offsets; g < b.count; offsets += b.dynamic[g++])
        wgpuRenderPassEncoderSetBindGroup(pass, g, b.groups[g], b.dynamic[g], offsets);
    wgpuRenderPassEncoderSetPipeline(pass, render);
    for (uint32_t slot = 0; slot < 4; slot++)
        if (p->desc.buffers[slot].stride)
            wgpuRenderPassEncoderSetVertexBuffer(pass, slot, draw.vertex[slot].object->gpu, 0, WGPU_WHOLE_SIZE);
    if (indexed)
        wgpuRenderPassEncoderSetIndexBuffer(pass, draw.index.object->gpu, cog_gfx_index_format_of(draw.index_format),
                                            0, WGPU_WHOLE_SIZE);
    return pass;
}

void cog_gfx_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t instance_count) {
    static const char call[] = "cog_gfx_draw";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    if (!p || !vertices_fit(p, (uint64_t)first_vertex + vertex_count, instance_count, call)) return;
    WGPURenderPassEncoder pass = encode_draw(p, p->gpu->pipeline, false, call);
    if (pass) wgpuRenderPassEncoderDraw(pass, vertex_count, instance_count, first_vertex, 0);
}

void cog_gfx_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t instance_count) {
    static const char call[] = "cog_gfx_draw_indexed";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    WGPURenderPipeline render;
    if (!p || !indices_ready(p, first_index, index_count, &render, call) || !vertices_fit(p, 0, instance_count, call))
        return;
    WGPURenderPassEncoder pass = encode_draw(p, render, true, call);
    if (pass) wgpuRenderPassEncoderDrawIndexed(pass, index_count, instance_count, first_index, 0, 0);
}

// The bytes of an indirect draw's arguments, and an indexed one's: vertex or index count, instance count, first vertex
// or index, an indexed draw's base vertex, and first instance, 32 bits each, as WebGPU lays them out.
constexpr uint64_t draw_arguments = 16, indexed_arguments = 20;

void cog_gfx_draw_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "cog_gfx_draw_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    WGPUBuffer args = p ? arguments(buffer, offset, draw_arguments, call) : nullptr;
    WGPURenderPassEncoder pass = args ? encode_draw(p, p->gpu->pipeline, false, call) : nullptr;
    if (pass) wgpuRenderPassEncoderDrawIndirect(pass, args, offset);
}

void cog_gfx_draw_indexed_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "cog_gfx_draw_indexed_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    WGPURenderPipeline render;
    if (!p || !indices_ready(p, 0, 0, &render, call)) return;
    WGPUBuffer args = arguments(buffer, offset, indexed_arguments, call);
    WGPURenderPassEncoder pass = args ? encode_draw(p, render, true, call) : nullptr;
    if (pass) wgpuRenderPassEncoderDrawIndexedIndirect(pass, args, offset);
}

// The compute pipeline set, checked for a dispatch with its bindings before anything is encoded: NULL, failing call,
// inside a pass, encoded or not, with no pipeline set, a render one set, or a binding missing or one WebGPU would
// refuse; NULL silently while one is not ready.
static const cog_gfx_pipeline_object *dispatch_ready(const char *call) {
    if (cog_gfx_in_pass()) {
        core_api->fail_at_call(call, "valid only outside passes: end the pass first");
        return nullptr;
    }
    if (!draw.pipeline_set) {
        core_api->fail_at_call(call, "no pipeline is set");
        return nullptr;
    }
    const cog_gfx_pipeline_object *p = draw.pipeline;
    if (p && !p->desc.compute) {
        core_api->fail_at_call(call, "the pipeline is a render one, which draws inside passes");
        return nullptr;
    }
    return p && bindings_ready(p, call) ? p : nullptr;
}

// Encodes a dispatch of p into a compute pass of its own on the frame's commands, in order with the passes around it:
// of x by y by z workgroups, or of those args holds at offset if args is set. Its bind groups are made first, so one
// refused encodes nothing, failing call.
static void encode_dispatch(const cog_gfx_pipeline_object *p, uint32_t x, uint32_t y, uint32_t z, WGPUBuffer args,
                            uint64_t offset, const char *call) {
    bind_groups b;
    if (!make_bind_groups(p, &b, call)) return;
    WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(cog_gfx_frame_encoder(), nullptr);
    for (uint32_t g = 0, *offsets = b.offsets; g < b.count; offsets += b.dynamic[g++])
        wgpuComputePassEncoderSetBindGroup(pass, g, b.groups[g], b.dynamic[g], offsets);
    wgpuComputePassEncoderSetPipeline(pass, p->gpu->compute);
    if (args)
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(pass, args, offset);
    else
        wgpuComputePassEncoderDispatchWorkgroups(pass, x, y, z);
    wgpuComputePassEncoderEnd(pass);
    wgpuComputePassEncoderRelease(pass);
}

void cog_gfx_dispatch(uint32_t x, uint32_t y, uint32_t z) {
    static const char call[] = "cog_gfx_dispatch";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = dispatch_ready(call);
    if (!p) return;
    if (x > cog_gfx_max_workgroups || y > cog_gfx_max_workgroups || z > cog_gfx_max_workgroups) {
        core_api->fail_at_call(call, "%u by %u by %u workgroups is more than the %u a dispatch takes along each dimension", x,
                         y, z, cog_gfx_max_workgroups);
        return;
    }
    encode_dispatch(p, x, y, z, nullptr, 0, call);
}

// The bytes of an indirect dispatch's arguments: its workgroups along x, y and z, 32 bits each.
constexpr uint64_t dispatch_arguments = 12;

void cog_gfx_dispatch_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "cog_gfx_dispatch_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = dispatch_ready(call);
    WGPUBuffer args = p ? arguments(buffer, offset, dispatch_arguments, call) : nullptr;
    if (args) encode_dispatch(p, 0, 0, 0, args, offset, call);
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
