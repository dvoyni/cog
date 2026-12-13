// Materials (api.md, scene; architecture.md, Scene, Materials and Resources): a resource whose desc is checked and
// copied at its create, from any thread, which turns READY with its shader, at step 2 of a frame or at once inside
// the render callback, and FAILED with it. Drawing makes a pipeline for each pass, mesh layout and colour format it
// draws, in the render callback, and keeps it with the material until the material goes.
//
// A material has two holds, each let go on the main thread, as a gfx pipeline's: its settling's, and its resource's,
// which its type's destroy lets go by queueing the release. So the settling never runs on a freed material, a
// material drawn stays until the frame ends, and its pipelines go with it once both have let go. A binding set from
// another thread holds it too, until the main thread has applied it.
//
// Its group 1 bindings are kept by name and set by name into each pass that draws it, resolved against its shader's
// reflection, each name once: so far those scene sets on the materials it keeps (#1549 brings the game's own).

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// A pipeline made for a pass, a mesh layout and a colour format.
typedef struct variant {
    char *pass;
    cog_mesh_layout layout;
    cog_gfx_format color;
    cog_gfx_pipeline pipeline; // 0 where the material is skipped
} variant;

// A group 1 binding, by the name its shader declares it by, and its @binding there once the shader is ready.
constexpr int64_t unresolved = -2, not_declared = -1;

typedef struct named {
    char *name;
    cog_gfx_bind bind;
    int64_t slot; // its @binding in group 1, unresolved, or not_declared there
} named;

typedef struct material {
    cog_material_desc desc;
    uint64_t handle;
    uint32_t holds; // atomically; let go on the main thread
    bool destroyed; // set by its type's destroy, from any thread
    // The main thread's.
    variant *variants;
    uint32_t count, capacity;
    named *bindings;
    uint32_t binding_count, binding_capacity;
} material;

static void let_go(material *m) {
    if (__atomic_sub_fetch(&m->holds, 1, __ATOMIC_ACQ_REL)) return;
    for (uint32_t i = 0; i < m->count; i++) {
        cog_gfx_pipeline_destroy(m->variants[i].pipeline);
        cog_free(m->variants[i].pass);
    }
    cog_free(m->variants);
    for (uint32_t i = 0; i < m->binding_count; i++) cog_free(m->bindings[i].name);
    cog_free(m->bindings);
    cog_free(m);
}

static void let_go_queued(void *data) {
    let_go(*(material **)data);
}

static void destroy(void *object) {
    material *m = object;
    __atomic_store_n(&m->destroyed, true, __ATOMIC_RELEASE);
    cog_loop_queue(let_go_queued, &m, sizeof m);
}

static const cog_resource_type material_type = {.name = "material", .destroy = destroy};

// Turns m READY once its shader is, or FAILED with it: true once it has, false while the shader is pending.
static bool settle(material *m) {
    switch (cog_gfx_shader_get_state(m->desc.shader)) {
    case COG_RESOURCE_PENDING: return false;
    case COG_RESOURCE_READY: cog_resource_ready(m->handle, m); return true;
    case COG_RESOURCE_FAILED: cog_resource_failed(m->handle, m, "its shader failed"); return true;
    }
    return true;
}

// The queued settling: tries again at the next frame while the shader is pending, then lets go of its hold.
static void settle_queued(void *data) {
    material *m = *(material **)data;
    if (!__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE) && !settle(m)) {
        cog_loop_queue(settle_queued, &m, sizeof m);
        return;
    }
    let_go(m);
}

// Whether desc describes a material that can be created yet, failing call with why if not.
static bool valid(const char *call, const cog_material_desc *desc) {
    const char *wrong = !desc                                          ? "desc is NULL"
                        : !desc->shader.id                             ? "desc->shader is 0"
                        : desc->blend > COG_GFX_BLEND_MULTIPLY         ? "desc->blend is no cog_gfx_blend"
                        : desc->cull > COG_GFX_CULL_FRONT              ? "desc->cull is no cog_gfx_cull"
                        : desc->depth_compare > COG_GFX_COMPARE_ALWAYS ? "desc->depth_compare is no cog_gfx_compare"
                        // Built so far: what the pipelines take (#1549 and #1552 bring the rest).
                        : desc->blend > COG_GFX_BLEND_ALPHA ? "a blend other than NONE and ALPHA is not supported yet"
                        : desc->cull != COG_GFX_CULL_NONE   ? "culling is not supported yet"
                                                            : nullptr;
    if (wrong) cog_fail_at_call(call, "%s", wrong);
    return !wrong;
}

cog_material cog_material_create(cog_resource res, const cog_material_desc *desc) {
    static const char call[] = "cog_material_create";
    cog_scene_embed();
    if (!res.id || !valid(call, desc)) return (cog_material){};
    material *m = cog_alloc_zero(sizeof *m);
    m->desc = *desc;
    m->holds = 2;
    m->handle = res.id;
    // Refused or dropped, m was destroyed, and the settling only lets go of it. Once queued, m may be gone.
    uint64_t handle = cog_resource_put(res, &material_type, m, COG_RESOURCE_PENDING, call);
    if (cog_gfx_rendering())
        settle_queued(&m);
    else
        cog_loop_queue(settle_queued, &m, sizeof m);
    return (cog_material){handle};
}

cog_material cog_material_get(const char *id) {
    cog_scene_embed();
    return (cog_material){cog_resource_get(id, &material_type, __func__, nullptr).id};
}

void cog_material_destroy(cog_material material) {
    cog_resource_destroy(material.id, &material_type, __func__);
}

// The entry point of stage named name in reflection, NULL for none.
static const cog_wgsl_entry *entry_named(const cog_wgsl_reflection *reflection, cog_wgsl_stage stage,
                                         const char *name) {
    for (uint32_t i = 0; i < reflection->entry_count; i++)
        if (reflection->entries[i].stage == stage && strcmp(reflection->entries[i].name, name) == 0)
            return &reflection->entries[i];
    return nullptr;
}

// Fails later, for m, with why: its id's, or its handle's for an unmanaged one.
[[gnu::format(printf, 2, 3)]] static void fail(const material *m, const char *fmt, ...) {
    char why[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(why, sizeof why, fmt, args);
    va_end(args);
    const char *id = cog_resource_id_of(m->handle);
    if (id)
        cog_fail_later("\"%s\": material: %s", id, why);
    else
        cog_fail_later("material 0x%016" PRIx64 ": %s", m->handle, why);
}

// The pipeline drawing mesh with m in pass into color, or 0 where m is skipped in the pass.
static cog_gfx_pipeline make_pipeline(const material *m, const char *pass, const cog_scene_mesh *mesh,
                                      cog_gfx_format color) {
    const cog_wgsl_reflection *reflection = cog_gfx_shader_reflection(m->desc.shader);
    char vertex[128], fragment[128];
    snprintf(vertex, sizeof vertex, "vs_%s", pass);
    snprintf(fragment, sizeof fragment, "fs_%s", pass);
    const cog_wgsl_entry *entry = reflection ? entry_named(reflection, COG_WGSL_VERTEX, vertex) : nullptr;
    // Without the pass's vertex entry point, the material is skipped in it. Without its fragment one, the pass draws
    // depth only, which pipelines cannot do yet (#1552), so it is skipped too.
    if (!entry || !entry_named(reflection, COG_WGSL_FRAGMENT, fragment)) return (cog_gfx_pipeline){};
    cog_gfx_pipeline_desc desc = {
        .shader = m->desc.shader,
        .vertex = vertex,
        .fragment = fragment,
        .buffers[0].stride = mesh->stride,
        .color[0] = color,
        .blend[0] = m->desc.blend,
        .cull = m->desc.cull,
    };
    if (entry->input_count > 8) {
        fail(m, "%s reads %u locations, more than the 8 a pipeline takes yet", vertex, entry->input_count);
        return (cog_gfx_pipeline){};
    }
    // The mesh's attributes at the locations the entry point reads (#1557 adapts unlit to the ones a mesh lacks).
    for (uint32_t i = 0; i < entry->input_count; i++) {
        uint32_t location = entry->inputs[i].location;
        if (location >= 16 || mesh->layout.formats[location] == COG_GFX_VERTEX_NONE) {
            fail(m, "%s reads location %u, which the mesh's layout does not have", vertex, location);
            return (cog_gfx_pipeline){};
        }
        desc.buffers[0].attributes[i] = (cog_gfx_vertex_attribute){
            location, (cog_gfx_vertex_format)mesh->layout.formats[location], mesh->offsets[location]};
    }
    return cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
}

cog_gfx_pipeline cog_scene_material_pipeline(cog_material material, const char *pass, const cog_scene_mesh *mesh,
                                             cog_gfx_format color, const char *call) {
    cog_resource_state state;
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (!m || state != COG_RESOURCE_READY) return (cog_gfx_pipeline){};
    for (uint32_t i = 0; i < m->count; i++) {
        const variant *v = &m->variants[i];
        if (v->color == color && strcmp(v->pass, pass) == 0 && memcmp(&v->layout, &mesh->layout, sizeof v->layout) == 0)
            return v->pipeline;
    }
    if (m->count == m->capacity) {
        m->capacity = m->capacity ? m->capacity * 2 : 4;
        m->variants = cog_realloc(m->variants, m->capacity * sizeof *m->variants);
    }
    size_t length = strlen(pass) + 1;
    variant *v = &m->variants[m->count++];
    *v = (variant){
        .pass = memcpy(cog_alloc(length), pass, length),
        .layout = mesh->layout,
        .color = color,
        .pipeline = make_pipeline(m, pass, mesh, color),
    };
    return v->pipeline;
}

// The materials scene keeps, each drawing one atlas with one shader. Node calls are the update's, never at once with
// render, so the table takes no lock. Letting a destroyed atlas's material go is #1559's.
static struct {
    struct atlas_material {
        cog_gfx_atlas atlas;
        cog_gfx_shader shader;
        cog_material material;
    } *entries;
    uint32_t count, capacity;
} kept;

cog_material cog_scene_atlas_material(cog_gfx_atlas atlas, cog_gfx_shader shader, uint32_t instance_size,
                                      const char *call) {
    for (uint32_t i = 0; i < kept.count; i++)
        if (kept.entries[i].atlas.id == atlas.id && kept.entries[i].shader.id == shader.id)
            return kept.entries[i].material;
    cog_gfx_filter filter = cog_gfx_atlas_get_filter(atlas);
    cog_gfx_sampler sampler = cog_gfx_sampler_create(
        cog_new_resource_id(),
        &(cog_gfx_sampler_desc){.filter = filter, .mip_filter = filter, .address = COG_GFX_ADDRESS_CLAMP});
    cog_material material = cog_material_create(
        cog_new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA, .instance_size = instance_size});
    cog_scene_material_set_binding(material, "atlas_texture",
                                   (cog_gfx_bind){.texture = cog_gfx_atlas_get_texture(atlas)}, call);
    cog_scene_material_set_binding(material, "atlas_sampler", (cog_gfx_bind){.sampler = sampler}, call);
    if (kept.count == kept.capacity) {
        kept.capacity = kept.capacity ? kept.capacity * 2 : 8;
        kept.entries = cog_realloc(kept.entries, kept.capacity * sizeof *kept.entries);
    }
    kept.entries[kept.count++] = (struct atlas_material){atlas, shader, material};
    return material;
}

bool cog_scene_material_kept(cog_material material) {
    for (uint32_t i = 0; i < kept.count; i++)
        if (kept.entries[i].material.id == material.id) return true;
    return false;
}

bool cog_scene_material_ready(cog_material material, uint32_t *instance_size, const char *call) {
    cog_resource_state state;
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (!m || state != COG_RESOURCE_READY) return false;
    *instance_size = m->desc.instance_size;
    return true;
}

// The attachment.

void cog_node_set_material(cog_node node, cog_material material) {
    if (!material.id) {
        cog_scene_detach(node, COG_SCENE_MATERIAL, __func__);
        return;
    }
    cog_material *record = cog_scene_attach(node, COG_SCENE_MATERIAL, __func__);
    if (record) *record = material;
}

cog_material cog_node_get_material(cog_node node) {
    const cog_material *record = cog_scene_get_record(node, COG_SCENE_MATERIAL, __func__);
    return record ? *record : (cog_material){};
}

// Group 1.

// A binding set, its name copied, held until applied on the main thread.
typedef struct binding_set {
    material *m;
    char *name;
    cog_gfx_bind bind;
} binding_set;

// The index of m's binding named name, m->binding_count for none.
static uint32_t binding_named(const material *m, const char *name) {
    uint32_t i = 0;
    while (i < m->binding_count && strcmp(m->bindings[i].name, name) != 0) i++;
    return i;
}

// Sets the binding named b->name on b->m, replacing one of that name, unless the material was destroyed first.
static void set_binding(void *data) {
    binding_set *b = data;
    material *m = b->m;
    if (__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE)) {
        cog_free(b->name);
    } else {
        uint32_t i = binding_named(m, b->name);
        if (i < m->binding_count) {
            cog_free(b->name);
        } else {
            if (m->binding_count == m->binding_capacity) {
                m->binding_capacity = m->binding_capacity ? m->binding_capacity * 2 : 4;
                m->bindings = cog_realloc(m->bindings, m->binding_capacity * sizeof *m->bindings);
            }
            m->bindings[m->binding_count++] = (named){.name = b->name, .slot = unresolved};
        }
        m->bindings[i].bind = b->bind;
    }
    let_go(m);
}

void cog_scene_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind, const char *call) {
    struct material *m = cog_resource_object(material.id, &material_type, call, nullptr, nullptr);
    if (!m) return;
    __atomic_add_fetch(&m->holds, 1, __ATOMIC_ACQ_REL);
    size_t length = strlen(name) + 1;
    binding_set b = {m, memcpy(cog_alloc(length), name, length), bind};
    if (cog_gfx_rendering())
        set_binding(&b);
    else
        cog_loop_queue(set_binding, &b, sizeof b);
}

cog_gfx_bind cog_scene_material_binding(cog_material material, const char *name, const char *call) {
    const struct material *m = cog_resource_object(material.id, &material_type, call, nullptr, nullptr);
    uint32_t i = m ? binding_named(m, name) : 0;
    return m && i < m->binding_count ? m->bindings[i].bind : (cog_gfx_bind){};
}

void cog_scene_material_set_group_1(cog_material material, const char *call) {
    struct material *m = cog_resource_object(material.id, &material_type, call, nullptr, nullptr);
    const cog_wgsl_reflection *reflection = m ? cog_gfx_shader_reflection(m->desc.shader) : nullptr;
    if (!reflection) return;
    for (uint32_t i = 0; i < m->binding_count; i++) {
        named *n = &m->bindings[i];
        if (n->slot == unresolved) {
            const cog_wgsl_binding *declared = cog_wgsl_find_binding(reflection, n->name);
            n->slot = declared && declared->group == 1 ? (int64_t)declared->binding : not_declared;
        }
        if (n->slot >= 0) cog_gfx_set_binding((cog_gfx_slot){1, (uint32_t)n->slot}, n->bind);
    }
}
