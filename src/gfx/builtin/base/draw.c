// What draws are given and what they check (api.md, Drawing; architecture.md, Graphics, Bindings, and Passes and
// drawing; base.h): the pipeline, vertex and index buffers and bindings set in the render callback; the viewport and
// scissor of the pass begun; draws into it, indexed, instanced and indirect; and compute dispatches outside passes.
// Each draw or dispatch checks what it reads before the implementation's hook encodes it, since one WebGPU validation
// error loses the frame: the bindings its pipeline's shader declares against those set, never a texture the pass
// renders into, and the ranges its buffers hold. All of it is the main thread's.
//
// What is set is kept until replaced or the pass ends, across pipeline changes: a ready pipeline's object, which stays
// until the frame ends; a hold on each ready buffer, texture and sampler, whose GPU object a destroy releases only at
// step 2 of the next frame; and each data binding's bytes, copied into the frame's uniform memory as it is set, so each
// draw reads the bytes set before it. One set before it was ready, or released since, is skipped: a draw needing it
// draws nothing, and logs nothing (architecture.md, Resources).

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct {
    bool pipeline_set;                       // whether a pipeline other than 0 was set, ready or not
    const cog_gfx_pipeline_object *pipeline; // the one set, NULL while it is not ready
    cog_gfx_held_object vertex[4];
    cog_gfx_held_object index;
    cog_gfx_index_format index_format;
    cog_gfx_slot_binding *bindings;
    uint32_t count, capacity;
    // Each group's, another whenever what is set in it is, never one it had.
    uint64_t group_stamps[cog_gfx_max_bind_groups];
} draw;

// Has no pipeline's bindings found count any more.
static void forget_found_bindings(void) {
    for (uint32_t g = 0; g < cog_gfx_max_bind_groups; g++) draw.group_stamps[g]++;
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

static void let_go(cog_gfx_held_object *h) {
    if (h->object) cog_gfx_object_drop(h->object);
    *h = (cog_gfx_held_object){};
}

void cog_gfx_draw_reset(void) {
    for (uint32_t i = 0; i < 4; i++) let_go(&draw.vertex[i]);
    let_go(&draw.index);
    for (uint32_t i = 0; i < draw.count; i++) let_go(&draw.bindings[i].resource);
    draw.count = 0;
    draw.pipeline_set = false;
    draw.pipeline = nullptr;
    forget_found_bindings();
}

static const cog_resource_type *const types[] = {
    [COG_GFX_KIND_BUFFER] = &cog_gfx_buffer_resource,
    [COG_GFX_KIND_TEXTURE] = &cog_gfx_texture_resource,
    [COG_GFX_KIND_SAMPLER] = &cog_gfx_sampler_resource,
};

static const char *kind_name(cog_gfx_bound_kind kind) {
    return kind == COG_GFX_BOUND_DATA ? "data" : types[kind]->name;
}

// The object of kind that handle holds, once ready and made, NULL before; failing call for a stale handle.
static cog_gfx_object *ready_object(uint64_t handle, cog_gfx_kind kind, const char *call) {
    cog_resource_state state;
    cog_gfx_object *object = core_api->resource_object(handle, types[kind], call, &state, nullptr);
    return object && state == COG_RESOURCE_READY && object->gpu ? object : nullptr;
}

// Holds the object of kind that handle holds, once ready, NULL before; failing call for a stale handle.
static cog_gfx_held_object hold(uint64_t handle, cog_gfx_kind kind, const char *call) {
    cog_gfx_object *object = ready_object(handle, kind, call);
    if (object) cog_gfx_object_hold(object);
    return (cog_gfx_held_object){handle, object};
}

// Whether h holds an object whose GPU object is still made.
static bool made(const cog_gfx_held_object *h) {
    return h->object && h->object->gpu;
}

// Whether the pass begun is encoded: false while it draws nothing, and outside one, failing call.
static bool is_in_drawn_pass(const char *call) {
    if (!cog_gfx_in_pass()) core_api->fail_at_call(call, "valid only inside a pass: begin one first");
    return cog_gfx_is_pass_encoded();
}

// Whether p can draw into the pass begun, failing call if not.
static bool matches_pass(const cog_gfx_pipeline_object *p, const char *call) {
    cog_gfx_targets targets = cog_gfx_pass_targets();
    return cog_gfx_pipeline_fits(p, &targets, call);
}

// In a pass, a ready pipeline whose targets don't match the pass's is refused, and the one set before stays. Outside
// one, it is checked by each draw in the next.
void gfx_set_pipeline(cog_gfx_pipeline pipeline) {
    static const char call[] = "gfx_api->set_pipeline";
    if (!cog_gfx_may_draw(call) || !pipeline.id) return;
    const cog_gfx_pipeline_object *ready = cog_gfx_pipeline_ready(pipeline, call);
    if (ready && cog_gfx_is_pass_encoded() && !matches_pass(ready, call)) return;
    draw.pipeline_set = true;
    draw.pipeline = ready;
}

void gfx_set_vertex_buffers(const cog_gfx_buffer *buffers, uint32_t count) {
    static const char call[] = "gfx_api->set_vertex_buffers";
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

void gfx_set_index_buffer(cog_gfx_buffer buffer, cog_gfx_index_format format) {
    static const char call[] = "gfx_api->set_index_buffer";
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
static cog_gfx_slot_binding *bound_at(cog_gfx_slot slot) {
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

// Whether a and b, of one slot, bind the same. Data never does, its bytes having a place of their own each time.
static bool is_same_binding(const cog_gfx_slot_binding *a, const cog_gfx_slot_binding *b) {
    return a->kind == b->kind && a->kind != COG_GFX_BOUND_DATA && a->resource.handle == b->resource.handle &&
           a->resource.object == b->resource.object && a->offset == b->offset && a->size == b->size;
}

// Sets bind, which bind_ok found right, into slot; one setting nothing is ignored.
static void set(cog_gfx_slot slot, const cog_gfx_bind *bind, const char *call) {
    uint64_t handle = bind->buffer.id | bind->texture.id | bind->sampler.id;
    if (!handle && !has_data(bind)) return;
    cog_gfx_slot_binding b = {.slot = slot};
    if (has_data(bind)) {
        cog_gfx_uniform at = cog_gfx_hooks.uniform_write(bind->data);
        b.kind = COG_GFX_BOUND_DATA;
        b.uniform_buffer = at.buffer;
        b.offset = at.offset;
        b.size = bind->data.size;
    } else {
        cog_gfx_kind kind = bind->buffer.id    ? COG_GFX_KIND_BUFFER
                            : bind->texture.id ? COG_GFX_KIND_TEXTURE
                                               : COG_GFX_KIND_SAMPLER;
        b.kind = (cog_gfx_bound_kind)kind;
        b.resource = (cog_gfx_held_object){handle, ready_object(handle, kind, call)};
        b.offset = bind->offset;
        b.size = bind->size;
    }
    cog_gfx_slot_binding *into = bound_at(slot);
    if (into && is_same_binding(into, &b)) return;
    if (b.resource.object) cog_gfx_object_hold(b.resource.object);
    if (slot.group < cog_gfx_max_bind_groups) draw.group_stamps[slot.group]++;
    if (into) {
        let_go(&into->resource);
    } else {
        if (draw.count == draw.capacity) {
            draw.capacity = draw.capacity ? draw.capacity * 2 : 16;
            draw.bindings = core_api->realloc(draw.bindings, draw.capacity * sizeof *draw.bindings);
            // What was found set has moved.
            forget_found_bindings();
        }
        into = &draw.bindings[draw.count++];
    }
    *into = b;
}

void gfx_set_binding(cog_gfx_slot slot, cog_gfx_bind bind) {
    static const char call[] = "gfx_api->set_binding";
    if (cog_gfx_may_draw(call) && bind_ok(&bind, -1, call)) set(slot, &bind, call);
}

void gfx_set_group(uint32_t group, const cog_gfx_bind *binds, uint32_t count) {
    static const char call[] = "gfx_api->set_group";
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
    [COG_WGSL_UNIFORM] = {1 << COG_GFX_BOUND_BUFFER | 1 << COG_GFX_BOUND_DATA, "buffer or data"},
    [COG_WGSL_STORAGE_READ] = {1 << COG_GFX_BOUND_BUFFER, "buffer"},
    [COG_WGSL_STORAGE_READ_WRITE] = {1 << COG_GFX_BOUND_BUFFER, "buffer"},
    [COG_WGSL_TEXTURE] = {1 << COG_GFX_BOUND_TEXTURE, "texture"},
    [COG_WGSL_STORAGE_TEXTURE] = {1 << COG_GFX_BOUND_TEXTURE, "texture"},
    [COG_WGSL_SAMPLER] = {1 << COG_GFX_BOUND_SAMPLER, "sampler"},
    [COG_WGSL_SAMPLER_COMPARISON] = {1 << COG_GFX_BOUND_SAMPLER, "sampler"},
};

// Whether the buffer f binds suits declared, a buffer binding, failing call if not; sets the bytes its range covers.
static bool buffer_suits(const cog_wgsl_binding *declared, cog_gfx_found_binding *f, const char *call) {
    const cog_gfx_slot_binding *b = f->bound;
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
    uint64_t buffer = cog_gfx_buffer_size_get(b->resource.object);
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
static bool texture_suits(const cog_wgsl_binding *declared, const cog_gfx_slot_binding *b, const char *call) {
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
static bool sampler_suits(const cog_wgsl_binding *declared, const cog_gfx_slot_binding *b, const char *call) {
    bool comparing = b->resource.object->sampler.compare != COG_GFX_COMPARE_DEFAULT;
    if (comparing == (declared->kind == COG_WGSL_SAMPLER_COMPARISON)) return true;
    fail_binding(call, declared, "is a %s, and the sampler bound is %scomparing", declared->type,
                 comparing ? "" : "not ");
    return false;
}

// Whether f's binding, set for declared and made, suits it, failing call if not.
static bool suits(const cog_wgsl_binding *declared, cog_gfx_found_binding *f, const char *call) {
    switch (f->bound->kind) {
    case COG_GFX_BOUND_BUFFER: return buffer_suits(declared, f, call);
    case COG_GFX_BOUND_TEXTURE: return texture_suits(declared, f->bound, call);
    case COG_GFX_BOUND_SAMPLER: return sampler_suits(declared, f->bound, call);
    case COG_GFX_BOUND_DATA: f->size = f->bound->size; return true;
    }
    return true;
}

// Whether every binding p declares is set, of the kind it takes, made and suiting it, finding each into p's
// found_bindings: false, failing call naming one not set, of another kind or not suiting it, and silently while one is
// not ready. A group found right already and not changed since is passed over.
static bool bindings_ready(const cog_gfx_pipeline_object *p, const char *call) {
    bool ready = true;
    for (uint32_t i = 0; i < p->binding_count; i++) {
        const cog_wgsl_binding *declared = p->ordered_bindings[i].binding;
        // A group past the last is no device's, but headless gfx draws with it.
        const uint64_t stamp = declared->group < cog_gfx_max_bind_groups ? p->group_stamps[declared->group] : 0;
        if (stamp && stamp == draw.group_stamps[declared->group]) continue;
        cog_gfx_found_binding *f = &p->found_bindings[i];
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
        if (f->bound->kind == COG_GFX_BOUND_TEXTURE && cog_gfx_pass_renders_into(f->bound->resource.object)) {
            fail_binding(call, declared, "is a texture the pass renders into");
            return false;
        }
        if (f->bound->kind != COG_GFX_BOUND_DATA && !made(&f->bound->resource))
            ready = false;
        else if (!suits(declared, f, call))
            return false;
    }
    if (ready) memcpy(p->group_stamps, draw.group_stamps, sizeof draw.group_stamps);
    return ready;
}

// ---- drawing and dispatching

// The pipeline set, checked for a draw into the pass begun, with its vertex buffers and bindings, before anything is
// encoded: NULL, failing call, outside a pass, with no pipeline set, one not matching the pass, such as a compute
// one, a vertex buffer or binding missing, or a binding WebGPU would refuse; NULL silently while one is not ready,
// and in a pass that draws nothing, refused or waiting for a texture.
static const cog_gfx_pipeline_object *draw_ready(const char *call) {
    if (!is_in_drawn_pass(call)) return nullptr;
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

// Whether p's vertex buffers hold the vertices a draw reads, to vertex_end, and its per-instance ones the instances, to
// instance_end, as WebGPU counts them, and its per-draw ones their one element, failing call if not. An indexed draw
// reads vertices its indices give, which only the GPU reads, so it gives a vertex_end of 0.
static bool vertices_fit(const cog_gfx_pipeline_object *p, uint64_t vertex_end, uint64_t instance_end,
                         const char *call) {
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &p->desc.buffers[slot];
        if (!layout->stride) continue;
        uint64_t size = cog_gfx_buffer_size_get(draw.vertex[slot].object), reach = p->reach[slot];
        uint64_t holds = size < reach ? 0 : (size - reach) / layout->stride + 1;
        uint64_t reads = layout->per_draw ? 1 : layout->per_instance ? instance_end : vertex_end;
        if (reads <= holds) continue;
        const char *what = layout->per_draw ? "elements" : layout->per_instance ? "instances" : "vertices";
        core_api->fail_at_call(call, "the vertex buffer in slot %u holds %" PRIu64 " %s, and the draw reads %" PRIu64, slot,
                         holds, what, reads);
        return false;
    }
    return true;
}

// The bytes of an index in each cog_gfx_index_format.
static const uint32_t index_bytes[] = {[COG_GFX_INDEX_U16] = 2, [COG_GFX_INDEX_U32] = 4};

// Whether the index buffer set can serve an indexed draw reading count indices from first: false, failing call, for
// none set, or one without INDEX usage or holding fewer; false silently while it is not ready.
static bool indices_ready(uint64_t first, uint64_t count, const char *call) {
    if (!draw.index.handle) {
        core_api->fail_at_call(call, "no index buffer is set");
        return false;
    }
    if (!made(&draw.index)) return false;
    if (!(draw.index.object->usage & COG_GFX_BUFFER_INDEX)) {
        core_api->fail_at_call(call, "the index buffer set lacks COG_GFX_BUFFER_INDEX usage");
        return false;
    }
    uint64_t holds = cog_gfx_buffer_size_get(draw.index.object) / index_bytes[draw.index_format];
    if (first + count > holds) {
        core_api->fail_at_call(call, "the draw reads indices %" PRIu64 " to %" PRIu64 ", past the %" PRIu64
                         " the index buffer holds", first, first + count - 1, holds);
        return false;
    }
    return true;
}

// The buffer holding an indirect draw's or dispatch's arguments, size bytes at offset in handle: NULL silently for
// 0 and while it is not ready, and NULL, failing call, for one without INDIRECT usage, an offset not a multiple of 4
// or arguments past its end.
static const cog_gfx_object *arguments(cog_gfx_buffer handle, uint64_t offset, uint64_t size, const char *call) {
    const cog_gfx_object *buffer = handle.id ? ready_object(handle.id, COG_GFX_KIND_BUFFER, call) : nullptr;
    if (!buffer) return nullptr;
    uint64_t holds = cog_gfx_buffer_size_get(buffer);
    if (!(buffer->usage & COG_GFX_BUFFER_INDIRECT))
        core_api->fail_at_call(call, "the buffer lacks COG_GFX_BUFFER_INDIRECT usage");
    else if (offset % 4)
        core_api->fail_at_call(call, "offset %" PRIu64 " is not a multiple of 4", offset);
    else if (offset > holds || size > holds - offset)
        core_api->fail_at_call(call, "the %" PRIu64 " bytes of arguments at offset %" PRIu64
                         " run past the buffer's %" PRIu64, size, offset, holds);
    else
        return buffer;
    return nullptr;
}

// A draw of p with the vertex buffers set, and the index buffer set if indexed: what it reads of them is the caller's.
static cog_gfx_draw_plan plan_draw(const cog_gfx_pipeline_object *p, bool indexed) {
    return (cog_gfx_draw_plan){
        .pipeline = p,
        .vertex = draw.vertex,
        .index = indexed ? draw.index.object : nullptr,
        .index_format = draw.index_format,
    };
}

// The triangles plan draws, each times its instances: none for lines and points, nor for an indirect draw, whose counts
// only the GPU reads. A strip counts as one piece, since only the GPU reads the indices that may cut it.
static uint64_t count_triangles(const cog_gfx_draw_plan *plan) {
    uint64_t triangles = 0;
    if (plan->pipeline->desc.primitive == COG_GFX_TRIANGLES)
        triangles = plan->count / 3;
    else if (plan->pipeline->desc.primitive == COG_GFX_TRIANGLE_STRIP && plan->count > 2)
        triangles = plan->count - 2;
    return triangles * plan->instance_count;
}

// Has the implementation encode plan, counting it as a draw, and its triangles, where profiling is on, unless the
// device refused it.
static void encode_draw(const cog_gfx_draw_plan *plan, const char *call) {
    static cog_kept_metric draws = {"cog.gfx.draws", COG_METRIC_COUNT, false};
    static cog_kept_metric triangles = {"cog.gfx.triangles", COG_METRIC_COUNT, false};
    if (!cog_gfx_hooks.encode_draw(plan, call) || !is_metric_on(&draws)) return;
    metric_count(&draws, 1);
    metric_count(&triangles, (double)count_triangles(plan));
}

void gfx_draw(uint32_t first_vertex, uint32_t vertex_count, uint32_t first_instance, uint32_t instance_count) {
    static const char call[] = "gfx_api->draw";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    uint64_t vertex_end = (uint64_t)first_vertex + vertex_count, instance_end = (uint64_t)first_instance + instance_count;
    if (!p || !vertices_fit(p, vertex_end, instance_end, call)) return;
    cog_gfx_draw_plan plan = plan_draw(p, false);
    plan.first = first_vertex;
    plan.count = vertex_count;
    plan.first_instance = first_instance;
    plan.instance_count = instance_count;
    encode_draw(&plan, call);
}

void gfx_draw_indexed(uint32_t first_index, uint32_t index_count, uint32_t first_instance, uint32_t instance_count) {
    static const char call[] = "gfx_api->draw_indexed";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    if (!p || !indices_ready(first_index, index_count, call)) return;
    if (!vertices_fit(p, 0, (uint64_t)first_instance + instance_count, call)) return;
    cog_gfx_draw_plan plan = plan_draw(p, true);
    plan.first = first_index;
    plan.count = index_count;
    plan.first_instance = first_instance;
    plan.instance_count = instance_count;
    encode_draw(&plan, call);
}

// The bytes of an indirect draw's arguments, and an indexed one's: vertex or index count, instance count, first vertex
// or index, an indexed draw's base vertex, and first instance, 32 bits each, as WebGPU lays them out.
constexpr uint64_t draw_arguments = 16, indexed_arguments = 20;

void gfx_draw_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "gfx_api->draw_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    const cog_gfx_object *args = p ? arguments(buffer, offset, draw_arguments, call) : nullptr;
    if (!args) return;
    cog_gfx_draw_plan plan = plan_draw(p, false);
    plan.arguments = args;
    plan.arguments_offset = offset;
    encode_draw(&plan, call);
}

void gfx_draw_indexed_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "gfx_api->draw_indexed_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = draw_ready(call);
    if (!p || !indices_ready(0, 0, call)) return;
    const cog_gfx_object *args = arguments(buffer, offset, indexed_arguments, call);
    if (!args) return;
    cog_gfx_draw_plan plan = plan_draw(p, true);
    plan.arguments = args;
    plan.arguments_offset = offset;
    encode_draw(&plan, call);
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

// Has the implementation encode plan, counting its compute pass where profiling is on, unless the device refused it.
static void encode_dispatch(const cog_gfx_dispatch_plan *plan, const char *call) {
    static cog_kept_metric passes = {"cog.gfx.passes", COG_METRIC_COUNT, false};
    if (cog_gfx_hooks.encode_dispatch(plan, call)) metric_count(&passes, 1);
}

void gfx_dispatch(uint32_t x, uint32_t y, uint32_t z) {
    static const char call[] = "gfx_api->dispatch";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = dispatch_ready(call);
    if (!p) return;
    if (x > cog_gfx_max_workgroups || y > cog_gfx_max_workgroups || z > cog_gfx_max_workgroups) {
        core_api->fail_at_call(call, "%u by %u by %u workgroups is more than the %u a dispatch takes along each dimension", x,
                     y, z, cog_gfx_max_workgroups);
        return;
    }
    cog_gfx_dispatch_plan plan = {.pipeline = p, .x = x, .y = y, .z = z};
    encode_dispatch(&plan, call);
}

// The bytes of an indirect dispatch's arguments: its workgroups along x, y and z, 32 bits each.
constexpr uint64_t dispatch_arguments = 12;

void gfx_dispatch_indirect(cog_gfx_buffer buffer, uint64_t offset) {
    static const char call[] = "gfx_api->dispatch_indirect";
    if (!cog_gfx_may_draw(call)) return;
    const cog_gfx_pipeline_object *p = dispatch_ready(call);
    const cog_gfx_object *args = p ? arguments(buffer, offset, dispatch_arguments, call) : nullptr;
    if (!args) return;
    cog_gfx_dispatch_plan plan = {.pipeline = p, .arguments = args, .arguments_offset = offset};
    encode_dispatch(&plan, call);
}

// The viewport and the scissor are WebGPU's own state of the pass, which each pass starts as the whole target.
void gfx_set_viewport(cog_rect rect) {
    static const char call[] = "gfx_api->set_viewport";
    if (!cog_gfx_may_draw(call)) return;
    if (is_in_drawn_pass(call) && cog_gfx_rect_inside(rect, cog_gfx_pass_size(), call))
        cog_gfx_hooks.encode_viewport(rect);
}

void gfx_set_scissor(cog_rect rect) {
    static const char call[] = "gfx_api->set_scissor";
    if (!cog_gfx_may_draw(call)) return;
    if (is_in_drawn_pass(call) && cog_gfx_rect_inside(rect, cog_gfx_pass_size(), call))
        cog_gfx_hooks.encode_scissor(rect);
}
