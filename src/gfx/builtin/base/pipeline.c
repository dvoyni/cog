// Pipelines (api.md, Pipelines; architecture.md, Graphics, Shaders and pipelines): a resource whose desc is checked and
// copied at its create, from any thread, and whose GPU pipeline the main thread makes at step 2 of a frame, or at once
// inside the render callback, once its shader is ready, waiting a frame at a time until then: a render pipeline, or a
// compute one, which keeps only its shader and compute entry point, as a depth-only one keeps no blending.
//
// A pipeline has two holds, each let go on the main thread, as a shader's: its build's, and its resource's, which its
// type's destroy lets go by queueing the release, so the build never runs on a freed pipeline, a pipeline set for a
// draw stays until the frame ends, and GPU objects are only ever released on the main thread. A made pipeline is listed
// for a device loss, which releases its GPU pipeline and marks it lost, as a shader's.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct pipeline {
    cog_gfx_pipeline_object object;
    uint64_t handle;
    uint32_t holds; // the main thread's
    bool destroyed; // set by its type's destroy, from any thread
    cog_arena *arena; // the entry points and the bindings
    cog_gfx_made made; // listed while object.gpu is made
} pipeline;

static void let_go(pipeline *p) {
    if (--p->holds) return;
    cog_gfx_made_remove(&p->made);
    cog_gfx_hooks.pipeline_release(p->object.gpu);
    core_api->arena_destroy(p->arena);
    core_api->free(p);
}

static void let_go_queued(void *data) {
    let_go(*(pipeline **)data);
}

static void destroy(void *object) {
    pipeline *p = object;
    __atomic_store_n(&p->destroyed, true, __ATOMIC_RELEASE);
    platform_api->loop_queue(let_go_queued, &p, sizeof p);
}

const cog_resource_type cog_gfx_pipeline_resource = {.name = "pipeline", .destroy = destroy};

// A device loss's release: p's GPU pipeline, its desc and bindings kept, and it lost.
static bool release_gpu(void *object) {
    pipeline *p = object;
    cog_gfx_hooks.pipeline_release(p->object.gpu);
    p->object.gpu = nullptr;
    return true;
}

static const char *copy(cog_arena *arena, const char *text) {
    if (!text) return nullptr;
    size_t size = strlen(text) + 1;
    return memcpy(core_api->arena_alloc(arena, size, 1), text, size);
}

// Whether reflection declares an entry point of stage named name.
static bool declares(const cog_wgsl_reflection *reflection, cog_wgsl_stage stage, const char *name) {
    for (uint32_t i = 0; i < reflection->entry_count; i++)
        if (reflection->entries[i].stage == stage && strcmp(reflection->entries[i].name, name) == 0) return true;
    return false;
}

// Whether reflection lacks an entry point desc names, written into why as "@stage entry point \"name\"".
static bool missing_entry(const cog_wgsl_reflection *reflection, const cog_gfx_pipeline_desc *desc, char *why,
                          size_t size) {
    const struct {
        cog_wgsl_stage stage;
        const char *attribute, *name;
    } entries[] = {
        {COG_WGSL_COMPUTE, "@compute", desc->compute},
        {COG_WGSL_VERTEX, "@vertex", desc->vertex},
        {COG_WGSL_FRAGMENT, "@fragment", desc->fragment},
    };
    for (size_t i = 0; i < sizeof entries / sizeof entries[0]; i++)
        if (entries[i].name && !declares(reflection, entries[i].stage, entries[i].name)) {
            snprintf(why, size, "%s entry point \"%s\"", entries[i].attribute, entries[i].name);
            return true;
        }
    return false;
}

// Keeps a copy of the bindings reflection declares, which drawing checks the bindings set against, and their order,
// with room for what it finds.
static void keep_bindings(pipeline *p, const cog_wgsl_reflection *reflection) {
    cog_wgsl_binding *bindings = COG_ARENA_ALLOC_ARRAY(p->arena, cog_wgsl_binding, reflection->binding_count);
    for (uint32_t i = 0; i < reflection->binding_count; i++) {
        bindings[i] = reflection->bindings[i];
        bindings[i].name = copy(p->arena, bindings[i].name);
        bindings[i].type = copy(p->arena, bindings[i].type);
    }
    p->object.bindings = bindings;
    p->object.binding_count = reflection->binding_count;
    cog_gfx_ordered *ordered = COG_ARENA_ALLOC_ARRAY(p->arena, cog_gfx_ordered, reflection->binding_count);
    cog_gfx_order_bindings(bindings, reflection->binding_count, ordered);
    p->object.ordered_bindings = ordered;
    p->object.found_bindings = COG_ARENA_ALLOC_ARRAY(p->arena, cog_gfx_found_binding, reflection->binding_count);
    p->object.group_stamps =
        core_api->arena_alloc_zero(p->arena, cog_gfx_max_bind_groups * sizeof(uint64_t), alignof(uint64_t));
}

// Makes p's GPU pipeline once its shader is ready: true once it is READY or FAILED, false while it waits, for its
// shader, the device, or the device's answer.
static bool build(pipeline *p) {
    const cog_gfx_pipeline_desc *desc = &p->object.desc;
    const cog_wgsl_reflection *reflection;
    const cog_gfx_shader_gpu *shader;
    switch (cog_gfx_shader_use(desc->shader, "gfx_api->pipeline_create", &reflection, &shader)) {
    case COG_RESOURCE_PENDING: return false;
    case COG_RESOURCE_FAILED: core_api->resource_failed(p->handle, p, "its shader failed"); return true;
    case COG_RESOURCE_READY: break;
    }
    char missing[128];
    if (missing_entry(reflection, desc, missing, sizeof missing)) {
        core_api->resource_failed(p->handle, p, "its shader has no %s", missing);
        return true;
    }
    char why[cog_gfx_why_size];
    switch (cog_gfx_hooks.pipeline_compile(desc, shader, &p->object.gpu, why, sizeof why)) {
    case COG_GFX_NO_DEVICE:
    case COG_GFX_ANSWER_AWAITED: return false;
    case COG_GFX_COMPILE_FAILED: core_api->resource_failed(p->handle, p, "%s", why); return true;
    case COG_GFX_COMPILED: break;
    }
    keep_bindings(p, reflection);
    cog_gfx_made_add(&p->made, p->handle, p, release_gpu);
    core_api->resource_ready(p->handle, p);
    return true;
}

// The queued build: tries again at the next frame while the shader is pending, then lets go of its hold.
static void build_queued(void *data) {
    pipeline *p = *(pipeline **)data;
    if (!__atomic_load_n(&p->destroyed, __ATOMIC_ACQUIRE) && !build(p)) {
        platform_api->loop_queue(build_queued, &p, sizeof p);
        return;
    }
    let_go(p);
}

// Each vertex format's bytes.
static const uint8_t vertex_bytes[] = {
    [COG_GFX_VERTEX_FLOAT32] = 4,    [COG_GFX_VERTEX_FLOAT32X2] = 8,   [COG_GFX_VERTEX_FLOAT32X3] = 12,
    [COG_GFX_VERTEX_FLOAT32X4] = 16, [COG_GFX_VERTEX_FLOAT16X2] = 4,   [COG_GFX_VERTEX_FLOAT16X4] = 8,
    [COG_GFX_VERTEX_UNORM8X2] = 2,   [COG_GFX_VERTEX_UNORM8X4] = 4,    [COG_GFX_VERTEX_SNORM8X2] = 2,
    [COG_GFX_VERTEX_SNORM8X4] = 4,   [COG_GFX_VERTEX_UNORM16X2] = 4,   [COG_GFX_VERTEX_UNORM16X4] = 8,
    [COG_GFX_VERTEX_SNORM16X2] = 4,  [COG_GFX_VERTEX_SNORM16X4] = 8,   [COG_GFX_VERTEX_UINT8X2] = 2,
    [COG_GFX_VERTEX_UINT8X4] = 4,    [COG_GFX_VERTEX_SINT8X2] = 2,     [COG_GFX_VERTEX_SINT8X4] = 4,
    [COG_GFX_VERTEX_UINT16X2] = 4,   [COG_GFX_VERTEX_UINT16X4] = 8,    [COG_GFX_VERTEX_SINT16X2] = 4,
    [COG_GFX_VERTEX_SINT16X4] = 8,   [COG_GFX_VERTEX_UINT32] = 4,      [COG_GFX_VERTEX_UINT32X2] = 8,
    [COG_GFX_VERTEX_UINT32X3] = 12,  [COG_GFX_VERTEX_UINT32X4] = 16,   [COG_GFX_VERTEX_SINT32] = 4,
    [COG_GFX_VERTEX_SINT32X2] = 8,   [COG_GFX_VERTEX_SINT32X3] = 12,   [COG_GFX_VERTEX_SINT32X4] = 16,
    [COG_GFX_VERTEX_UNORM10_10_10_2] = 4,
};

// The vertex attribute locations a pipeline has: WebGPU's guaranteed maximum.
constexpr uint32_t max_locations = 16;

// Writes why into a buffer of size: true, for a check's refusal.
[[gnu::format(printf, 3, 4)]] static bool refuse(char *why, size_t size, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(why, size, fmt, args);
    va_end(args);
    return true;
}

// Whether desc's vertex buffers cannot make a pipeline, with why.
static bool wrong_buffers(const cog_gfx_pipeline_desc *desc, char *why, size_t size) {
    uint32_t used = 0; // the locations taken, a bit each
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &desc->buffers[slot];
        if (!layout->stride) continue;
        if (layout->stride % 4)
            return refuse(why, size, "desc->buffers[%u].stride is %u, not a multiple of 4", slot, layout->stride);
        if (layout->per_instance && layout->per_draw)
            return refuse(why, size, "desc->buffers[%u] is both per_instance and per_draw", slot);
        for (uint32_t i = 0; i < 8 && layout->attributes[i].format != COG_GFX_VERTEX_NONE; i++) {
            const cog_gfx_vertex_attribute *a = &layout->attributes[i];
            if (a->format > COG_GFX_VERTEX_UNORM10_10_10_2)
                return refuse(why, size, "desc->buffers[%u].attributes[%u].format is no cog_gfx_vertex_format", slot,
                              i);
            uint64_t end = (uint64_t)a->offset + vertex_bytes[a->format];
            if (end > layout->stride)
                return refuse(why, size, "desc->buffers[%u].attributes[%u] ends at byte %llu, past the stride of %u",
                              slot, i, (unsigned long long)end, layout->stride);
            if (a->location >= max_locations)
                return refuse(why, size, "desc->buffers[%u].attributes[%u].location is %u, past the last, %u", slot,
                              i, a->location, max_locations - 1);
            if (used & 1u << a->location)
                return refuse(why, size, "desc->buffers[%u].attributes[%u].location %u is used twice", slot, i,
                              a->location);
            used |= 1u << a->location;
        }
    }
    return false;
}

// Whether format is one a colour target takes: uncompressed and not depth.
static bool colour_format(cog_gfx_format format) {
    return format >= COG_GFX_FORMAT_R8 && format <= COG_GFX_FORMAT_R32U;
}

static bool depth_format(cog_gfx_format format) {
    return format >= COG_GFX_FORMAT_DEPTH16 && format <= COG_GFX_FORMAT_DEPTH24_STENCIL8;
}

// Whether desc's targets and fixed state cannot make a render pipeline, with why.
static bool wrong_targets(const cog_gfx_pipeline_desc *desc, char *why, size_t size) {
    bool any = desc->depth != COG_GFX_FORMAT_NONE;
    // A depth-only pipeline writes none of its colour targets and ignores its blending, so it needs a depth.
    for (uint32_t i = 0; i < 4; i++) {
        cog_gfx_format format = desc->color[i];
        if (format != COG_GFX_FORMAT_NONE && !colour_format(format))
            return refuse(why, size, "desc->color[%u] is no colour target format", i);
        if (!desc->fragment) continue;
        if (desc->blend[i] > COG_GFX_BLEND_MULTIPLY) return refuse(why, size, "desc->blend[%u] is no cog_gfx_blend", i);
        if (desc->blend[i] != COG_GFX_BLEND_NONE && format == COG_GFX_FORMAT_R32U)
            return refuse(why, size, "desc->blend[%u] blends into desc->color[%u], an integer format", i, i);
        any |= format != COG_GFX_FORMAT_NONE;
    }
    if (!any) return refuse(why, size, "desc has no colour target and no depth");
    if (desc->depth && !depth_format(desc->depth)) return refuse(why, size, "desc->depth is no depth format");
    if (desc->depth_compare > COG_GFX_COMPARE_ALWAYS)
        return refuse(why, size, "desc->depth_compare is no cog_gfx_compare");
    if (desc->primitive > COG_GFX_POINTS) return refuse(why, size, "desc->primitive is no cog_gfx_primitive");
    if (desc->cull > COG_GFX_CULL_FRONT) return refuse(why, size, "desc->cull is no cog_gfx_cull");
    if ((desc->depth_bias != 0 || desc->depth_bias_slope != 0) && desc->primitive >= COG_GFX_LINES)
        return refuse(why, size, "a depth bias is set on lines or points");
    if (desc->samples > 1 && desc->samples != 4)
        return refuse(why, size, "desc->samples is %u, not 0, 1 or 4", desc->samples);
    return false;
}

// Whether desc describes a pipeline, failing call with why if not. Shader 0 is refused silently.
static bool valid(const char *call, const cog_gfx_pipeline_desc *desc) {
    if (!desc) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!desc->shader.id) return false;
    // A compute pipeline ignores the rest.
    if (desc->compute) return true;
    char why[256];
    if (desc->vertex && !wrong_targets(desc, why, sizeof why) && !wrong_buffers(desc, why, sizeof why)) return true;
    core_api->fail_at_call(call, "%s", desc->vertex ? why : "desc->vertex and desc->compute are NULL");
    return false;
}

// The reach of each of desc's vertex buffer slots: where its last attribute ends.
static void reach(const cog_gfx_pipeline_desc *desc, uint32_t reach[4]) {
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &desc->buffers[slot];
        reach[slot] = 0;
        for (uint32_t i = 0; layout->stride && i < 8 && layout->attributes[i].format != COG_GFX_VERTEX_NONE; i++) {
            uint32_t end = layout->attributes[i].offset + vertex_bytes[layout->attributes[i].format];
            if (end > reach[slot]) reach[slot] = end;
        }
    }
}

// desc as a pipeline keeps it, its entry points copied into arena: a compute pipeline's only its shader and compute
// entry point, and a depth-only one's colour targets without blending.
static cog_gfx_pipeline_desc kept(const cog_gfx_pipeline_desc *desc, cog_arena *arena) {
    if (desc->compute) return (cog_gfx_pipeline_desc){.shader = desc->shader, .compute = copy(arena, desc->compute)};
    cog_gfx_pipeline_desc keep = *desc;
    keep.vertex = copy(arena, desc->vertex);
    keep.fragment = copy(arena, desc->fragment);
    keep.samples = desc->samples ? desc->samples : 1;
    if (!keep.fragment) memset(keep.blend, 0, sizeof keep.blend);
    return keep;
}

cog_gfx_pipeline gfx_pipeline_create(cog_resource res, const cog_gfx_pipeline_desc *desc) {
    static const char call[] = "gfx_api->pipeline_create";
    if (!res.id || !valid(call, desc)) return (cog_gfx_pipeline){};
    pipeline *p = core_api->alloc_zero(sizeof *p);
    p->holds = 2;
    p->arena = core_api->arena_create(1024);
    p->object.desc = kept(desc, p->arena);
    reach(&p->object.desc, p->object.reach);
    p->handle = res.id;
    // Refused or dropped, p was destroyed, and the build only lets go of it. Once queued, p may be gone.
    uint64_t handle = core_api->resource_put(res, &cog_gfx_pipeline_resource, p, COG_RESOURCE_PENDING, call);
    // Built at once inside the render callback, as uploads are, else at the next frame.
    if (cog_gfx_rendering())
        build_queued(&p);
    else
        platform_api->loop_queue(build_queued, &p, sizeof p);
    return (cog_gfx_pipeline){handle};
}

cog_gfx_pipeline gfx_pipeline_get(const char *id) {
    return (cog_gfx_pipeline){core_api->resource_get(id, &cog_gfx_pipeline_resource, "gfx_api->pipeline_get", nullptr).id};
}

cog_resource_state gfx_pipeline_get_state(cog_gfx_pipeline pipeline) {
    cog_resource_state state;
    core_api->resource_object(pipeline.id, &cog_gfx_pipeline_resource, "gfx_api->pipeline_get_state", &state, nullptr);
    return state;
}

void gfx_pipeline_destroy(cog_gfx_pipeline pipeline) {
    core_api->resource_destroy(pipeline.id, &cog_gfx_pipeline_resource, "gfx_api->pipeline_destroy");
}

static const char *const format_names[] = {
    [COG_GFX_FORMAT_NONE] = "NONE",
    [COG_GFX_FORMAT_R8] = "R8",
    [COG_GFX_FORMAT_RG8] = "RG8",
    [COG_GFX_FORMAT_RGBA8] = "RGBA8",
    [COG_GFX_FORMAT_RGBA8_SRGB] = "RGBA8_SRGB",
    [COG_GFX_FORMAT_BGRA8] = "BGRA8",
    [COG_GFX_FORMAT_BGRA8_SRGB] = "BGRA8_SRGB",
    [COG_GFX_FORMAT_RGB10A2] = "RGB10A2",
    [COG_GFX_FORMAT_R16F] = "R16F",
    [COG_GFX_FORMAT_RG16F] = "RG16F",
    [COG_GFX_FORMAT_RGBA16F] = "RGBA16F",
    [COG_GFX_FORMAT_R32F] = "R32F",
    [COG_GFX_FORMAT_RG32F] = "RG32F",
    [COG_GFX_FORMAT_RGBA32F] = "RGBA32F",
    [COG_GFX_FORMAT_R32U] = "R32U",
    [COG_GFX_FORMAT_DEPTH16] = "DEPTH16",
    [COG_GFX_FORMAT_DEPTH32F] = "DEPTH32F",
    [COG_GFX_FORMAT_DEPTH24_STENCIL8] = "DEPTH24_STENCIL8",
};

bool cog_gfx_pipeline_fits(const cog_gfx_pipeline_object *p, const cog_gfx_targets *targets, const char *call) {
    const cog_gfx_pipeline_desc *desc = &p->desc;
    if (desc->compute) {
        core_api->fail_at_call(call, "the pipeline is a compute one, which is set and dispatched outside passes");
        return false;
    }
    for (uint32_t i = 0; i < 4; i++)
        if (desc->color[i] != targets->color[i]) {
            core_api->fail_at_call(call, "the pipeline's colour target %u is %s, the pass's %s", i,
                             format_names[desc->color[i]], format_names[targets->color[i]]);
            return false;
        }
    if (desc->depth != targets->depth) {
        core_api->fail_at_call(call, "the pipeline's depth is %s, the pass's %s", format_names[desc->depth],
                         format_names[targets->depth]);
        return false;
    }
    if (desc->samples != targets->samples) {
        core_api->fail_at_call(call, "the pipeline takes %u samples, the pass's targets have %u", desc->samples,
                         targets->samples);
        return false;
    }
    return true;
}

const cog_gfx_pipeline_object *cog_gfx_pipeline_ready(cog_gfx_pipeline pipeline, const char *call) {
    cog_resource_state state;
    struct pipeline *p = core_api->resource_object(pipeline.id, &cog_gfx_pipeline_resource, call, &state, nullptr);
    return p && state == COG_RESOURCE_READY ? &p->object : nullptr;
}
