// Pipelines (api.md, Pipelines; architecture.md, Graphics, Shaders and pipelines): a resource whose desc is checked and
// copied at its create, from any thread, and whose GPU pipeline the main thread makes at step 2 of a frame, or at once
// inside the render callback, once its shader is ready, waiting a frame at a time until then. What is built so far: a
// vertex and a fragment entry point, one per-vertex buffer of float attributes, triangles, no culling, one colour
// target blended NONE or ALPHA, and no depth.
//
// A pipeline has two holds, each let go on the main thread, as a shader's: its build's, and its resource's, which its
// type's destroy lets go by queueing the release, so the build never runs on a freed pipeline, a pipeline set for a
// draw stays until the frame ends, and GPU objects are only ever released on the main thread.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <string.h>

typedef struct pipeline {
    cog_gfx_pipeline_object object;
    uint64_t handle;
    uint32_t holds; // the main thread's
    bool destroyed; // set by its type's destroy, from any thread
    cog_arena *arena; // the entry points and the bindings
} pipeline;

static void let_go(pipeline *p) {
    if (--p->holds) return;
    cog_gfx_pipeline_release(p->object.gpu);
    cog_arena_destroy(p->arena);
    cog_free(p);
}

static void let_go_queued(void *data) {
    let_go(*(pipeline **)data);
}

static void destroy(void *object) {
    pipeline *p = object;
    __atomic_store_n(&p->destroyed, true, __ATOMIC_RELEASE);
    cog_loop_queue(let_go_queued, &p, sizeof p);
}

static const cog_resource_type pipeline_type = {.name = "pipeline", .destroy = destroy};

static const char *copy(cog_arena *arena, const char *text) {
    size_t size = strlen(text) + 1;
    return memcpy(cog_arena_alloc(arena, size, 1), text, size);
}

// Whether reflection declares an entry point of stage named name.
static bool declares(const cog_wgsl_reflection *reflection, cog_wgsl_stage stage, const char *name) {
    for (uint32_t i = 0; i < reflection->entry_count; i++)
        if (reflection->entries[i].stage == stage && strcmp(reflection->entries[i].name, name) == 0) return true;
    return false;
}

// Keeps a copy of the bindings reflection declares, which drawing checks the bindings set against.
static void keep_bindings(pipeline *p, const cog_wgsl_reflection *reflection) {
    cog_wgsl_binding *bindings = COG_ARENA_ALLOC_ARRAY(p->arena, cog_wgsl_binding, reflection->binding_count);
    for (uint32_t i = 0; i < reflection->binding_count; i++) {
        bindings[i] = reflection->bindings[i];
        bindings[i].name = copy(p->arena, bindings[i].name);
        bindings[i].type = copy(p->arena, bindings[i].type);
    }
    p->object.bindings = bindings;
    p->object.binding_count = reflection->binding_count;
}

// Makes p's GPU pipeline once its shader is ready: true once it is READY or FAILED, false while it waits.
static bool build(pipeline *p) {
    const cog_gfx_pipeline_desc *desc = &p->object.desc;
    const cog_wgsl_reflection *reflection;
    const cog_gfx_shader_gpu *shader;
    switch (cog_gfx_shader_use(desc->shader, "cog_gfx_pipeline_create", &reflection, &shader)) {
    case COG_RESOURCE_PENDING: return false;
    case COG_RESOURCE_FAILED: cog_resource_failed(p->handle, p, "its shader failed"); return true;
    case COG_RESOURCE_READY: break;
    }
    bool has_vertex = declares(reflection, COG_WGSL_VERTEX, desc->vertex);
    if (!has_vertex || !declares(reflection, COG_WGSL_FRAGMENT, desc->fragment)) {
        cog_resource_failed(p->handle, p, "its shader has no %s entry point \"%s\"",
                            has_vertex ? "@fragment" : "@vertex", has_vertex ? desc->fragment : desc->vertex);
        return true;
    }
    char why[cog_gfx_why_size];
    switch (cog_gfx_pipeline_compile(desc, shader, &p->object.gpu, why, sizeof why)) {
    case COG_GFX_NO_DEVICE: return false;
    case COG_GFX_COMPILE_FAILED: cog_resource_failed(p->handle, p, "%s", why); return true;
    case COG_GFX_COMPILED: break;
    }
    keep_bindings(p, reflection);
    cog_resource_ready(p->handle, p);
    return true;
}

// The queued build: tries again at the next frame while the shader is pending, then lets go of its hold.
static void build_queued(void *data) {
    pipeline *p = *(pipeline **)data;
    if (!__atomic_load_n(&p->destroyed, __ATOMIC_ACQUIRE) && !build(p)) {
        cog_loop_queue(build_queued, &p, sizeof p);
        return;
    }
    let_go(p);
}

// Whether a pipeline takes format yet: the float ones.
static bool float_format(cog_gfx_vertex_format format) {
    return format >= COG_GFX_VERTEX_FLOAT32 && format <= COG_GFX_VERTEX_FLOAT32X4;
}

// What desc's vertex buffers ask for that a pipeline cannot be created with yet, or NULL.
static const char *unsupported_buffers(const cog_gfx_pipeline_desc *desc) {
    for (uint32_t slot = 0; slot < 4; slot++) {
        const cog_gfx_vertex_layout *layout = &desc->buffers[slot];
        if (!layout->stride) continue;
        if (slot > 0) return "a vertex buffer slot other than 0";
        if (layout->per_instance) return "a per-instance vertex buffer";
        for (uint32_t i = 0; i < 8 && layout->attributes[i].format != COG_GFX_VERTEX_NONE; i++)
            if (!float_format(layout->attributes[i].format)) return "a vertex format other than FLOAT32 to FLOAT32X4";
    }
    return nullptr;
}

// Whether desc describes a pipeline that can be created yet, failing call with why if not.
static bool valid(const char *call, const cog_gfx_pipeline_desc *desc) {
    const char *wrong = !desc                                          ? "desc is NULL"
                        : !desc->shader.id                             ? "desc->shader is 0"
                        // A compute pipeline ignores the rest.
                        : desc->compute                                ? nullptr
                        : !desc->vertex                                ? "desc->vertex is NULL"
                        : desc->color[0] == COG_GFX_FORMAT_NONE        ? "desc->color[0] is NONE"
                        : desc->color[0] > COG_GFX_FORMAT_ASTC_4X4     ? "desc->color[0] is no cog_gfx_format"
                        : desc->primitive > COG_GFX_POINTS             ? "desc->primitive is no cog_gfx_primitive"
                        : desc->cull > COG_GFX_CULL_FRONT              ? "desc->cull is no cog_gfx_cull"
                        : desc->blend[0] > COG_GFX_BLEND_MULTIPLY      ? "desc->blend[0] is no cog_gfx_blend"
                                                                       : nullptr;
    if (wrong) {
        cog_fail_at_call(call, "%s", wrong);
        return false;
    }
    const char *what = desc->compute                                   ? "a compute pipeline"
                       : !desc->fragment                               ? "a depth-only pipeline"
                       : desc->primitive != COG_GFX_TRIANGLES          ? "a primitive other than TRIANGLES"
                       : desc->cull != COG_GFX_CULL_NONE               ? "culling"
                       : desc->blend[0] > COG_GFX_BLEND_ALPHA          ? "a blend other than NONE and ALPHA"
                       : desc->color[1] || desc->color[2] || desc->color[3] ? "more than one colour target"
                       : desc->depth || desc->depth_write              ? "depth"
                       : desc->samples > 1                             ? "multisampling"
                       : !cog_gfx_pixel_bytes(desc->color[0])          ? "a depth or compressed colour target"
                                                                       : unsupported_buffers(desc);
    if (what) cog_fail_at_call(call, "%s is not supported yet", what);
    return !what;
}

cog_gfx_pipeline cog_gfx_pipeline_create(cog_resource res, const cog_gfx_pipeline_desc *desc) {
    static const char call[] = "cog_gfx_pipeline_create";
    if (!res.id || !valid(call, desc)) return (cog_gfx_pipeline){};
    pipeline *p = cog_alloc_zero(sizeof *p);
    p->holds = 2;
    p->arena = cog_arena_create(1024);
    p->object.desc = *desc;
    p->object.desc.vertex = copy(p->arena, desc->vertex);
    p->object.desc.fragment = copy(p->arena, desc->fragment);
    p->handle = res.id;
    // Refused or dropped, p was destroyed, and the build only lets go of it. Once queued, p may be gone.
    uint64_t handle = cog_resource_put(res, &pipeline_type, p, COG_RESOURCE_PENDING, call);
    // Built at once inside the render callback, as uploads are, else at the next frame.
    if (cog_gfx_rendering())
        build_queued(&p);
    else
        cog_loop_queue(build_queued, &p, sizeof p);
    return (cog_gfx_pipeline){handle};
}

cog_resource_state cog_gfx_pipeline_get_state(cog_gfx_pipeline pipeline) {
    cog_resource_state state;
    cog_resource_object(pipeline.id, &pipeline_type, "cog_gfx_pipeline_get_state", &state, nullptr);
    return state;
}

void cog_gfx_pipeline_destroy(cog_gfx_pipeline pipeline) {
    cog_resource_destroy(pipeline.id, &pipeline_type, "cog_gfx_pipeline_destroy");
}

const cog_gfx_pipeline_object *cog_gfx_pipeline_ready(cog_gfx_pipeline pipeline, const char *call) {
    cog_resource_state state;
    struct pipeline *p = cog_resource_object(pipeline.id, &pipeline_type, call, &state, nullptr);
    return p && state == COG_RESOURCE_READY ? &p->object : nullptr;
}
