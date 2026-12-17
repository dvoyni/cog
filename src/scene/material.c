// Materials (api.md, scene; architecture.md, Scene, Materials and Resources): a resource whose desc is checked and
// copied at its create, from any thread, which turns READY with its shader, at step 2 of a frame or at once inside
// the render callback, and FAILED with it. Drawing makes a pipeline for each pass, mesh layout and set of target
// formats it draws, from the variant of its shader for the layout, with the material's render state, in the render
// callback, and keeps it with the material until the material goes, or the device does: the first draw after a loss
// makes them again, on the new device, as at start, while the material keeps its bindings.
//
// A material has two holds, each let go on the main thread, as a gfx pipeline's: its settling's, and its resource's,
// which its type's destroy lets go by queueing the release. So the settling never runs on a freed material, a
// material drawn stays until the frame ends, and its pipelines go with it once both have let go. A binding set from
// another thread holds it too, until the main thread has applied it.
//
// Its group 1 bindings are kept by name, data copied, and set by name into each pass that draws it, each name resolved
// against its shader's reflection once the shader is ready, where a name its group 1 does not declare is logged; a
// built-in shader's names left unset then take their defaults. A
// binding set on a material whose id still loads is held until the id's create puts the material into its handle,
// then applied after it, in order, as a texture's updates are.

#include "core/core.h"
#include "ecs/ecs.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// A pipeline made for a pass, a mesh layout and the formats of a pass's targets.
typedef struct variant {
    char *pass;
    cog_mesh_layout layout;
    cog_gfx_targets targets;
    cog_gfx_pipeline pipeline; // 0 where the material is skipped
} variant;

static uint64_t pipelines_made;

uint64_t cog_scene_pipelines_made(void) {
    return pipelines_made;
}

// A group 1 binding, by the name its shader declares it by, and its @binding there once the shader is ready.
constexpr int64_t unresolved = -2, not_declared = -1;

typedef struct named {
    char *name;
    cog_gfx_bind bind; // its data, if any, the material's own copy
    int64_t slot;      // its @binding in group 1, unresolved, or not_declared there
} named;

typedef struct material {
    cog_material_desc desc; // its depth_compare DEFAULT read as LESS
    uint64_t handle;
    uint32_t holds; // atomically; let go on the main thread
    bool destroyed; // set by its type's destroy, from any thread
    // The main thread's.
    variant *variants;
    uint32_t count, capacity;
    uint64_t losses; // the device losses taken when variants was last emptied
    named *bindings;
    uint32_t binding_count, binding_capacity;
} material;

// A binding of name to bind, unresolved, its name and bind's data copied.
static named copy_named(const char *name, cog_gfx_bind bind) {
    size_t length = strlen(name) + 1;
    if (bind.data.size) bind.data.ptr = memcpy(cog_alloc(bind.data.size), bind.data.ptr, bind.data.size);
    return (named){.name = memcpy(cog_alloc(length), name, length), .bind = bind, .slot = unresolved};
}

// Frees a binding's name and its copy of data.
static void free_named(const named *n) {
    cog_free(n->name);
    cog_free((void *)n->bind.data.ptr);
}

static void let_go(material *m) {
    if (__atomic_sub_fetch(&m->holds, 1, __ATOMIC_ACQ_REL)) return;
    for (uint32_t i = 0; i < m->count; i++) {
        cog_gfx_pipeline_destroy(m->variants[i].pipeline);
        cog_free(m->variants[i].pass);
    }
    cog_free(m->variants);
    for (uint32_t i = 0; i < m->binding_count; i++) free_named(&m->bindings[i]);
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

// Resolves n's @binding in group 1 of m's shader from its reflection, NULL until the shader is ready, only once,
// logging a name its group 1 does not declare.
static void resolve(const material *m, named *n, const cog_wgsl_reflection *reflection) {
    if (n->slot != unresolved || !reflection) return;
    const cog_wgsl_binding *declared = cog_wgsl_find_binding(reflection, n->name);
    n->slot = declared && declared->group == 1 ? (int64_t)declared->binding : not_declared;
    if (n->slot == not_declared) fail(m, "its shader declares no \"%s\" in group 1", n->name);
}

// Adds n to m's bindings.
static void add_binding(material *m, named n) {
    if (m->binding_count == m->binding_capacity) {
        m->binding_capacity = m->binding_capacity ? m->binding_capacity * 2 : 4;
        m->bindings = cog_realloc(m->bindings, m->binding_capacity * sizeof *m->bindings);
    }
    m->bindings[m->binding_count++] = n;
}

// The index of m's binding named name, binding_count for none.
static uint32_t binding_named(const material *m, const char *name) {
    uint32_t i = 0;
    while (i < m->binding_count && strcmp(m->bindings[i].name, name) != 0) i++;
    return i;
}

// Gives m its built-in shader's group 1 defaults for the names the shader declares there and m has no binding of yet,
// so a binding set later replaces one.
static void add_defaults(material *m, const cog_wgsl_reflection *reflection) {
    uint32_t count;
    const cog_scene_default_binding *defaults = cog_scene_shader_defaults(m->desc.shader, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_scene_default_binding *d = &defaults[i];
        const cog_wgsl_binding *declared = cog_wgsl_find_binding(reflection, d->name);
        if (!declared || declared->group != 1 || binding_named(m, d->name) < m->binding_count) continue;
        cog_gfx_bind bind = d->texture   ? (cog_gfx_bind){.texture = cog_gfx_texture_get(d->texture)}
                            : d->sampler ? (cog_gfx_bind){.sampler = cog_gfx_sampler_get(d->sampler)}
                                         : (cog_gfx_bind){.data = d->data};
        named n = copy_named(d->name, bind);
        resolve(m, &n, reflection);
        add_binding(m, n);
    }
}

// Turns m READY once its shader is, its bindings resolved and the built-in shaders' defaults added, or FAILED with
// it: true once it has, false while the shader is pending.
static bool settle(material *m) {
    switch (cog_gfx_shader_get_state(m->desc.shader)) {
    case COG_RESOURCE_PENDING: return false;
    case COG_RESOURCE_READY: {
        const cog_wgsl_reflection *reflection = cog_gfx_shader_reflection(m->desc.shader);
        for (uint32_t i = 0; i < m->binding_count; i++) resolve(m, &m->bindings[i], reflection);
        add_defaults(m, reflection);
        cog_resource_ready(m->handle, m);
        return true;
    }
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

// Whether desc describes a material, failing call with why if not: a stale shader handle, or one holding another
// type, fails call by itself. A shader that failed, or whose id is not loaded, is no reason: the material fails with it.
static bool valid(const char *call, const cog_material_desc *desc) {
    const char *wrong = !desc                                          ? "desc is NULL"
                        : !desc->shader.id                             ? "desc->shader is 0"
                        : desc->blend > COG_GFX_BLEND_MULTIPLY         ? "desc->blend is no cog_gfx_blend"
                        : desc->cull > COG_GFX_CULL_FRONT              ? "desc->cull is no cog_gfx_cull"
                        : desc->depth_compare > COG_GFX_COMPARE_ALWAYS ? "desc->depth_compare is no cog_gfx_compare"
                                                                       : nullptr;
    if (wrong) {
        cog_fail_at_call(call, "%s", wrong);
        return false;
    }
    if (desc->instance_component && !ecs_component_size(desc->instance_component)) {
        cog_fail_at_call(call, "desc->instance_component %" PRIu32 " is not a registered component of some size",
                         desc->instance_component);
        return false;
    }
    // why is empty for a handle reading FAILED only where the read failed call itself: a stale one or another type's.
    cog_resource_state state;
    char why[cog_resource_why_size];
    cog_resource_object_why(desc->shader.id, &cog_gfx_shader_resource, call, &state, why);
    return state != COG_RESOURCE_FAILED || why[0];
}

// A binding set, its name and data copied, held until applied on the main thread: on m, or, while m is NULL, on the
// material a create puts into handle.
typedef struct binding_set {
    material *m;
    uint64_t handle;
    named set; // its slot unresolved
} binding_set;

// Sets b->set on b->m, replacing the binding of its name, unless the material was destroyed first, and
// resolves a new name once its shader is ready; then lets go of b->m's hold.
static void set_binding(void *data) {
    binding_set *b = data;
    material *m = b->m;
    if (__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE)) {
        free_named(&b->set);
    } else {
        uint32_t i = binding_named(m, b->set.name);
        if (i < m->binding_count) {
            // Replaced: its name and resolved slot stay.
            cog_free(b->set.name);
            cog_free((void *)m->bindings[i].bind.data.ptr);
            m->bindings[i].bind = b->set.bind;
        } else {
            add_binding(m, b->set);
        }
        resolve(m, &m->bindings[i], cog_gfx_shader_reflection(m->desc.shader));
    }
    let_go(m);
}

// Sets b on m, holding it until applied: at once inside the render callback, else queued for the main thread.
static void apply(material *m, binding_set *b) {
    __atomic_add_fetch(&m->holds, 1, __ATOMIC_ACQ_REL);
    b->m = m;
    if (cog_gfx_rendering())
        set_binding(b);
    else
        cog_loop_queue(set_binding, b, sizeof *b);
}

// The bindings set on materials whose ids still load, in the order they were set. The lock also covers a create's put
// and its taking of them, so a binding either finds the material or is held and taken by its create.
static struct {
    cog_mutex lock;
    binding_set *items;
    uint32_t count, capacity;
} holding;

// Applies the bindings held for m's handle to m, in order. Under the holding lock.
static void take_held(material *m) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        if (holding.items[i].handle == m->handle)
            apply(m, &holding.items[i]);
        else
            holding.items[kept++] = holding.items[i];
    }
    holding.count = kept;
}

// Holds b, dropping first, when the list is full, the bindings held for handles that will take none: their ids no
// longer load. A material's reload needs no holding: its create into a live material is dropped, keeping the material
// and its bindings. Under the holding lock.
static void hold(binding_set *b) {
    if (holding.count == holding.capacity) {
        uint32_t kept = 0;
        for (uint32_t i = 0; i < holding.count; i++) {
            cog_resource_state state;
            cog_resource_object(holding.items[i].handle, &material_type, nullptr, &state, nullptr);
            if (state == COG_RESOURCE_PENDING)
                holding.items[kept++] = holding.items[i];
            else
                free_named(&holding.items[i].set);
        }
        holding.count = kept;
        // Grown unless dropping freed more than half of it, so a list of bindings still held is not searched at every
        // hold.
        if (holding.count * 2 >= holding.capacity) {
            holding.capacity = holding.capacity ? holding.capacity * 2 : 8;
            holding.items = cog_realloc(holding.items, holding.capacity * sizeof *holding.items);
        }
    }
    holding.items[holding.count++] = *b;
}

void cog_scene_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind, const char *call) {
    if (!material.id) return;
    binding_set b = {.handle = material.id, .set = copy_named(name, bind)};
    cog_resource_state state;
    cog_mutex_lock(&holding.lock);
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (m)
        apply(m, &b);
    else if (state == COG_RESOURCE_PENDING)
        hold(&b);
    else
        free_named(&b.set);
    cog_mutex_unlock(&holding.lock);
}

// Whether bind sets exactly one of its four members, data with bytes, failing call if not.
static bool bind_valid(const char *call, cog_gfx_bind bind) {
    bool data = bind.data.ptr || bind.data.size;
    int set = (bind.buffer.id != 0) + (bind.texture.id != 0) + (bind.sampler.id != 0) + data;
    const char *wrong = !set                ? "bind sets none of buffer, texture, sampler and data"
                        : set > 1           ? "bind sets more than one of buffer, texture, sampler and data"
                        : !data             ? nullptr
                        : !bind.data.ptr    ? "bind.data.ptr is NULL with a size"
                        : !bind.data.size   ? "bind.data.size is 0"
                                            : nullptr;
    if (wrong) cog_fail_at_call(call, "%s", wrong);
    return !wrong;
}

void cog_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind) {
    static const char call[] = "cog_material_set_binding";
    if (!name) {
        cog_fail_at_call(call, "name is NULL");
        return;
    }
    if (bind_valid(call, bind)) cog_scene_material_set_binding(material, name, bind, call);
}

cog_gfx_bind cog_scene_material_binding(cog_material material, const char *name, const char *call) {
    const struct material *m = cog_resource_object(material.id, &material_type, call, nullptr, nullptr);
    for (uint32_t i = 0; m && i < m->binding_count; i++)
        if (strcmp(m->bindings[i].name, name) == 0) return m->bindings[i].bind;
    return (cog_gfx_bind){};
}

// The instance components the materials made so far name, each once, in the order they were first named: what the
// mirror keeps a column of. Materials are made from any thread, so it takes a lock.
static struct {
    cog_mutex lock;
    cog_component *components;
    uint32_t count, capacity;
} named_components;

static void name_component(cog_component component) {
    if (!component) return;
    cog_mutex_lock(&named_components.lock);
    bool found = false;
    for (uint32_t i = 0; i < named_components.count && !found; i++) found = named_components.components[i] == component;
    if (!found) {
        if (named_components.count == named_components.capacity) {
            named_components.capacity = named_components.capacity ? named_components.capacity * 2 : 8;
            named_components.components = cog_realloc(
                named_components.components, named_components.capacity * sizeof *named_components.components);
        }
        named_components.components[named_components.count++] = component;
    }
    cog_mutex_unlock(&named_components.lock);
}

uint32_t cog_scene_instance_components(cog_component *components, uint32_t capacity) {
    cog_mutex_lock(&named_components.lock);
    uint32_t count = named_components.count;
    if (capacity)
        memcpy(components, named_components.components, (count < capacity ? count : capacity) * sizeof *components);
    cog_mutex_unlock(&named_components.lock);
    return count;
}

cog_material cog_scene_material_create(cog_resource res, const cog_material_desc *desc, const char *call) {
    if (!res.id || !valid(call, desc)) return (cog_material){};
    name_component(desc->instance_component);
    material *m = cog_alloc_zero(sizeof *m);
    m->desc = *desc;
    if (m->desc.depth_compare == COG_GFX_COMPARE_DEFAULT) m->desc.depth_compare = COG_GFX_COMPARE_LESS;
    m->holds = 2;
    m->handle = res.id;
    // Refused or dropped, m was destroyed, and the settling only lets go of it. Once queued, m may be gone.
    cog_mutex_lock(&holding.lock);
    uint64_t handle = cog_resource_put(res, &material_type, m, COG_RESOURCE_PENDING, call);
    if (handle) take_held(m);
    cog_mutex_unlock(&holding.lock);
    if (cog_gfx_rendering())
        settle_queued(&m);
    else
        cog_loop_queue(settle_queued, &m, sizeof m);
    return (cog_material){handle};
}

cog_material cog_material_create(cog_resource res, const cog_material_desc *desc) {
    cog_scene_embed();
    return cog_scene_material_create(res, desc, "cog_material_create");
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

// The pipeline drawing mesh with m in pass into targets, from shader, the variant of m's for mesh, with m's render
// state, or 0 where m is skipped in the pass.
static cog_gfx_pipeline make_pipeline(const material *m, cog_gfx_shader shader, const char *pass,
                                      const cog_scene_mesh *mesh, const cog_gfx_targets *targets) {
    const cog_wgsl_reflection *reflection = cog_gfx_shader_reflection(shader);
    char vertex[128], fragment[128];
    snprintf(vertex, sizeof vertex, "vs_%s", pass);
    snprintf(fragment, sizeof fragment, "fs_%s", pass);
    // Without the pass's vertex entry point, the material is skipped in it. Without its fragment one, it draws depth
    // only, its colour targets kept but left as they are.
    const cog_wgsl_entry *entry = reflection ? entry_named(reflection, COG_WGSL_VERTEX, vertex) : nullptr;
    if (!entry) return (cog_gfx_pipeline){};
    bool depth_only = !entry_named(reflection, COG_WGSL_FRAGMENT, fragment);
    bool depth = targets->depth != COG_GFX_FORMAT_NONE;
    cog_gfx_pipeline_desc desc = {
        .shader = shader,
        .vertex = vertex,
        .fragment = depth_only ? nullptr : fragment,
        .buffers[0].stride = mesh->stride,
        .cull = m->desc.cull,
        .depth = targets->depth,
        .depth_compare = depth ? m->desc.depth_compare : COG_GFX_COMPARE_DEFAULT,
        .depth_write = depth && !m->desc.no_depth_write,
        .samples = targets->samples,
    };
    // Integer targets take no blending.
    for (int i = 0; i < 4; i++) {
        desc.color[i] = targets->color[i];
        desc.blend[i] = targets->color[i] == COG_GFX_FORMAT_R32U ? COG_GFX_BLEND_NONE : m->desc.blend;
    }
    // The mesh's attributes at the locations the entry point reads: the first 8 in slot 0, the rest in slot 1, over the
    // same buffer, as a vertex layout holds 8.
    for (uint32_t i = 0; i < entry->input_count; i++) {
        uint32_t location = entry->inputs[i].location;
        if (location >= 16 || mesh->layout.formats[location] == COG_GFX_VERTEX_NONE) {
            fail(m, "%s reads location %u, which the mesh's layout does not have", vertex, location);
            return (cog_gfx_pipeline){};
        }
        cog_gfx_vertex_layout *layout = &desc.buffers[i / 8];
        layout->stride = mesh->stride;
        layout->attributes[i % 8] = (cog_gfx_vertex_attribute){
            location, (cog_gfx_vertex_format)mesh->layout.formats[location], mesh->offsets[location]};
    }
    pipelines_made++;
    return cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
}

cog_gfx_pipeline cog_scene_material_pipeline(cog_material material, const char *pass, const cog_scene_mesh *mesh,
                                             const cog_gfx_targets *targets, const char *call) {
    cog_resource_state state;
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (!m || state != COG_RESOURCE_READY) return (cog_gfx_pipeline){};
    // Those made before a device loss went with it.
    if (cog_gfx_lost_since(&m->losses)) {
        for (uint32_t i = 0; i < m->count; i++) {
            cog_gfx_pipeline_destroy(m->variants[i].pipeline);
            cog_free(m->variants[i].pass);
        }
        m->count = 0;
    }
    for (uint32_t i = 0; i < m->count; i++) {
        const variant *v = &m->variants[i];
        if (!memcmp(&v->targets, targets, sizeof v->targets) && strcmp(v->pass, pass) == 0 &&
            !memcmp(&v->layout, &mesh->layout, sizeof v->layout))
            return v->pipeline;
    }
    // Asked for again at the next frame while the variant is pending.
    cog_gfx_shader shader = cog_scene_shader_variant(m->desc.shader, &mesh->layout);
    if (cog_gfx_shader_get_state(shader) == COG_RESOURCE_PENDING) return (cog_gfx_pipeline){};
    if (m->count == m->capacity) {
        m->capacity = m->capacity ? m->capacity * 2 : 4;
        m->variants = cog_realloc(m->variants, m->capacity * sizeof *m->variants);
    }
    size_t length = strlen(pass) + 1;
    variant *v = &m->variants[m->count++];
    *v = (variant){
        .pass = memcpy(cog_alloc(length), pass, length),
        .layout = mesh->layout,
        .targets = *targets,
        .pipeline = make_pipeline(m, shader, pass, mesh, targets),
    };
    return v->pipeline;
}

// The materials scene keeps, each drawing one atlas with one shader. The update asks for them, sprites' and text's,
// and render's prepare runs the update only when none ran, never at once with it, so the table takes no lock. A destroyed atlas's material is
// not let go yet.
static struct {
    struct atlas_material {
        cog_gfx_atlas atlas;
        cog_gfx_shader shader;
        cog_material material;
    } *entries;
    uint32_t count, capacity;
} kept;

cog_material cog_scene_atlas_material(cog_gfx_atlas atlas, cog_gfx_shader shader, cog_component instance_component,
                                      const char *call) {
    for (uint32_t i = 0; i < kept.count; i++)
        if (kept.entries[i].atlas.id == atlas.id && kept.entries[i].shader.id == shader.id)
            return kept.entries[i].material;
    // An embedded sampler, which a device loss reloads by itself.
    cog_gfx_sampler sampler = cog_gfx_sampler_get(cog_gfx_atlas_get_filter(atlas) == COG_GFX_FILTER_NEAREST
                                                      ? "cog:samplers/nearest_clamp"
                                                      : "cog:samplers/linear_clamp");
    // Writing no depth, so sprites at one z draw over each other in tree order.
    cog_material material = cog_material_create(cog_new_resource_id(), &(cog_material_desc){
                                                                            .shader = shader,
                                                                            .blend = COG_GFX_BLEND_ALPHA,
                                                                            .no_depth_write = true,
                                                                            .instance_component = instance_component,
                                                                        });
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

bool cog_scene_material_desc(cog_material material, cog_material_desc *desc, const char *call) {
    struct material *m = cog_resource_object(material.id, &material_type, call, nullptr, nullptr);
    if (m) *desc = m->desc;
    return m;
}

bool cog_scene_material_ready(cog_material material, cog_component *instance_component, const char *call) {
    cog_resource_state state;
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (!m || state != COG_RESOURCE_READY) return false;
    *instance_component = m->desc.instance_component;
    return true;
}

// The attachment.

void cog_legacy_node_set_material(cog_legacy_node node, cog_material material) {
    cog_scene_node_write(node, COG_MATERIAL, material.id ? &material : nullptr, __func__);
}

cog_material cog_legacy_node_get_material(cog_legacy_node node) {
    const cog_material *material = cog_scene_node_get(node, COG_MATERIAL, __func__);
    return material ? *material : (cog_material){};
}

// Group 1.

void cog_scene_material_set_group_1(cog_material material, const char *call) {
    cog_resource_state state;
    struct material *m = cog_resource_object(material.id, &material_type, call, &state, nullptr);
    if (!m || state != COG_RESOURCE_READY) return;
    for (uint32_t i = 0; i < m->binding_count; i++) {
        const named *n = &m->bindings[i];
        if (n->slot >= 0) cog_gfx_set_binding((cog_gfx_slot){1, (uint32_t)n->slot}, n->bind);
    }
}
