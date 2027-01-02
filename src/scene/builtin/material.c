// Materials (api.md, scene; architecture.md, Scene, Materials and Resources): a resource whose desc is checked and
// copied at its create, from any thread, which turns READY with its shader, at step 2 of a frame or at once inside the
// render callback, and FAILED with it. Drawing makes a pipeline for each pass, its faces and its bias with it, mesh
// layout, mirrored or not, set of target formats, set of the textures it sets and set of the flags a subscriber gave
// with an entity's drawing, from the variant of its shader for the layout, those textures, those flags, and its alpha
// cutoff and features, both fixed with its desc, with the material's render state, in the render callback, and keeps it
// with the material until the material goes, or the device does: the first draw after a loss makes them again, on the
// new device, as at start, while the material keeps its bindings.
//
// A material has two holds, each let go on the main thread, as a gfx pipeline's: its settling's, and its resource's,
// which its type's destroy lets go by queueing the release. So the settling never runs on a freed material, a
// material drawn stays until the frame ends, and its pipelines go with it once both have let go. A binding set from
// another thread holds it too, until the main thread has applied it.
//
// Its group 1 bindings are kept by name, data copied, and set by name into each pass that draws it, each name resolved
// against its shader's reflection once the shader is ready, where a name its group 1 does not declare is logged; a
// built-in shader's names left unset then take their defaults, and any shader's sampler left unset the one that
// repeats and its texture left unset whose flag it tests white of its shape. A built-in shader's texture that failed
// is drawn as its name's default, looked at as each pass sets it, so one loaded again draws itself. A binding set on a
// material whose id still loads is held until the id's create puts the material into its handle, then applied after
// it, in order, as a texture's updates are.
//
// A var is a value within a uniform's data, found by its name in the reflection's fields and written into the
// material's copy of that data, a uniform of its own as much as a struct's field. Each uniform nobody set has its
// default for that, a struct's own values, else zeros, wherever cog knows how it lies. One set while the shader has
// no reflection to give, as it compiles or the device was lost, waits with the material, and what is set after it waits
// behind it.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "scene/material_names.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// A pipeline for a pass's name, its faces and its bias, a mesh layout and its flag, mirrored or not, fading or not,
// its effects, the formats of a pass's targets, the count of textures its material set and the flags given with an
// entity's drawing: kept from when it is first asked for, and made once its shader's variant is no longer pending.
typedef struct variant {
    char *pass;
    bool shows_both_faces;
    float depth_bias, depth_bias_slope;
    cog_mesh_layout layout;
    const char *mesh_flag; // NULL too where the shader does not test it, so that it makes no pipeline more
    bool mirrored;
    bool is_fading;
    uint8_t effects; // scene_effects
    bool is_made, is_skipped; // skipped: by its pass or its mesh, its shader's variant being ready
    cog_gfx_targets targets;
    uint32_t texture_count;
    scene_flag_names given; // its own copy
    scene_mesh_pipeline drawn_with; // its pipeline 0 until it is made, and where the material is skipped
} variant;

static uint64_t pipelines_made;

uint64_t scene_pipelines_made(void) {
    return pipelines_made;
}

// A group 1 binding, by the name its shader declares it by, and its @binding there once the shader is ready.
constexpr int64_t unresolved = -2, not_declared = -1;

typedef struct named {
    char *name;
    cog_gfx_bind bind;           // its data, if any, the material's own copy
    int64_t slot;                // its @binding in group 1, unresolved, or not_declared there
    const char *default_texture; // the embedded one drawn where bind's texture failed, NULL for none
    bool is_default;             // nobody set it
} named;

typedef struct material material;

// A binding or a var set, its name and data copied, held until applied on the main thread: on m, or, while m is NULL,
// on the material a create puts into handle.
typedef struct binding_set {
    material *m;
    uint64_t handle;
    named set; // its slot unresolved
    bool is_var; // set.name is a var's, and set.bind.data its floats
} binding_set;

struct material {
    cog_material_desc desc; // its depth_compare DEFAULT read as LESS, its features a copy in one allocation
    uint64_t handle;
    uint32_t holds; // atomically; let go on the main thread
    bool destroyed; // set by its type's destroy, from any thread
    // The main thread's.
    variant *variants;
    uint32_t count, capacity;
    scene_fade_state fade; // by its variants alone, whatever its shader tests
    uint64_t losses; // the device losses taken when drop_lost was last called
    named *bindings;
    uint32_t binding_count, binding_capacity;
    bool has_ready_bindings; // all were ready once, since one was last set and since the last device loss
    const char **textures; // the names of the bindings it set to a texture, the bindings' own; one stays once in, so
                           // their count tells a material's sets of them apart
    uint32_t texture_count;
    binding_set *waiting; // for the shader, in the order set: what the desc lists, or from the first var on; none has a
                          // hold
    uint32_t waiting_count, waiting_capacity;
    bool warned_of_group_3; // that its shader declares none
    uint8_t warned_effects; // the scene_effects that it was told to be drawn without
};

// A binding of name to bind, unresolved, its name and bind's data copied.
static named copy_named(const char *name, cog_gfx_bind bind) {
    size_t length = strlen(name) + 1;
    if (bind.data.size) bind.data.ptr = memcpy(core_api->alloc(bind.data.size), bind.data.ptr, bind.data.size);
    return (named){.name = memcpy(core_api->alloc(length), name, length), .bind = bind, .slot = unresolved};
}

// Frees a binding's name and its copy of data.
static void free_named(const named *n) {
    core_api->free(n->name);
    core_api->free((void *)n->bind.data.ptr);
}

// Drops m's pipelines and what it knew of them and of its bindings.
static void drop_pipelines(material *m) {
    for (uint32_t i = 0; i < m->count; i++) {
        gfx_api->pipeline_destroy(m->variants[i].drawn_with.pipeline);
        core_api->free(m->variants[i].pass);
        core_api->free((void *)m->variants[i].given.text);
    }
    m->count = 0;
    m->fade = SCENE_FADE_AWAITED;
    m->has_ready_bindings = false;
}

// Drops what m holds of a device lost since it was last asked.
static void drop_lost(material *m) {
    if (gfx_api->lost_since(&m->losses)) drop_pipelines(m);
}

static void let_go(material *m) {
    if (__atomic_sub_fetch(&m->holds, 1, __ATOMIC_ACQ_REL)) return;
    drop_pipelines(m);
    core_api->free(m->variants);
    for (uint32_t i = 0; i < m->binding_count; i++) free_named(&m->bindings[i]);
    core_api->free(m->bindings);
    for (uint32_t i = 0; i < m->waiting_count; i++) free_named(&m->waiting[i].set);
    core_api->free(m->waiting);
    core_api->free(m->textures);
    core_api->free((void *)m->desc.features);
    core_api->free(m);
}

static void let_go_queued(void *data) {
    let_go(*(material **)data);
}

static void destroy(void *object) {
    material *m = object;
    __atomic_store_n(&m->destroyed, true, __ATOMIC_RELEASE);
    platform_api->loop_queue(let_go_queued, &m, sizeof m);
}

static const cog_resource_type material_type = {.name = "material", .destroy = destroy};

// Writes what a message about m starts with: its id, or its handle for an unmanaged one.
static void write_name(const material *m, char *out, size_t size) {
    const char *id = core_api->resource_id_of(m->handle);
    if (id)
        snprintf(out, size, "\"%s\": material", id);
    else
        snprintf(out, size, "material 0x%016" PRIx64, m->handle);
}

// Fails later, for m, with why.
[[gnu::format(printf, 2, 3)]] static void fail(const material *m, const char *fmt, ...) {
    char name[256], why[256];
    write_name(m, name, sizeof name);
    va_list args;
    va_start(args, fmt);
    vsnprintf(why, sizeof why, fmt, args);
    va_end(args);
    core_api->fail_later("%s: %s", name, why);
}

// Resolves n's @binding in group 1 of m's shader from its reflection, NULL until the shader is ready, only once,
// logging a name its group 1 does not declare.
static void resolve(const material *m, named *n, const cog_wgsl_reflection *reflection) {
    if (n->slot != unresolved || !reflection) return;
    const cog_wgsl_binding *declared = gfx_api->wgsl_find_binding(reflection, n->name);
    n->slot = declared && declared->group == 1 ? (int64_t)declared->binding : not_declared;
    if (n->slot == not_declared) fail(m, "its shader declares no \"%s\" in group 1", n->name);
}

// Adds n to m's bindings.
static void add_binding(material *m, named n) {
    if (m->binding_count == m->binding_capacity) {
        m->binding_capacity = m->binding_capacity ? m->binding_capacity * 2 : 4;
        m->bindings = core_api->realloc(m->bindings, m->binding_capacity * sizeof *m->bindings);
    }
    m->bindings[m->binding_count++] = n;
}

// The index of m's binding named name, binding_count for none.
static uint32_t binding_named(const material *m, const char *name) {
    uint32_t i = 0;
    while (i < m->binding_count && strcmp(m->bindings[i].name, name) != 0) i++;
    return i;
}

// Binds what m's shader declares as declared to bind, its default, unless that is NULL or outside group 1, or m has a
// binding of its name.
static void add_default(material *m, const cog_wgsl_binding *declared, cog_gfx_bind bind) {
    if (!declared || declared->group != 1 || binding_named(m, declared->name) < m->binding_count) return;
    named n = copy_named(declared->name, bind);
    n.slot = declared->binding;
    n.is_default = true;
    add_binding(m, n);
}

// gfx's embedded white texture of each shape.
static const char *const white_textures[] = {
    [COG_WGSL_2D] = "cog:textures/white",
    [COG_WGSL_2D_ARRAY] = "cog:textures/white_array",
    [COG_WGSL_CUBE] = "cog:textures/white_cube",
    [COG_WGSL_3D] = "cog:textures/white_3d",
};

// Binds the uniform that m's shader declares as declared to its default, unless m has a binding of its name: the values
// of its struct where it has any, else zeros. None where cog cannot work out how it lies.
static void add_uniform_default(material *m, const cog_wgsl_reflection *reflection, const cog_wgsl_binding *declared) {
    if (binding_named(m, declared->name) < m->binding_count) return;
    uint32_t size = 0;
    for (uint32_t i = 0; i < reflection->field_count && !size; i++)
        if (reflection->fields[i].group == 1 && reflection->fields[i].binding == declared->binding)
            size = reflection->fields[i].uniform_size;
    if (!size) return;
    cog_bytes values = scene_struct_get_defaults(declared->type);
    void *data = core_api->alloc_zero(size);
    if (values.size) memcpy(data, values.ptr, values.size < size ? values.size : size);
    named n = copy_named(declared->name, (cog_gfx_bind){});
    n.bind.data = (cog_bytes){data, size};
    n.slot = declared->binding;
    n.is_default = true;
    add_binding(m, n);
}

// Gives m its built-in shader's group 1 defaults for the names m has no binding of yet, then each uniform's, the
// sampler that repeats for each plain sampler, and white for each texture it has none of whose flag the shader tests,
// so a binding set later replaces one.
static void add_defaults(material *m, const cog_wgsl_reflection *reflection) {
    uint32_t count;
    const scene_default_texture *defaults = scene_shader_defaults(m->desc.shader, &count);
    for (uint32_t i = 0; i < count; i++)
        add_default(m, gfx_api->wgsl_find_binding(reflection, defaults[i].name),
                    (cog_gfx_bind){.texture = gfx_api->texture_get(defaults[i].texture)});
    for (uint32_t i = 0; i < reflection->binding_count; i++) {
        const cog_wgsl_binding *b = &reflection->bindings[i];
        if (b->kind == COG_WGSL_TEXTURE && b->sample == COG_WGSL_F32 && !b->multisampled &&
            scene_shader_tests(reflection, b->name))
            add_default(m, b, (cog_gfx_bind){.texture = gfx_api->texture_get(white_textures[b->dimension])});
        else if (b->kind == COG_WGSL_SAMPLER)
            add_default(m, b, (cog_gfx_bind){.sampler = gfx_api->sampler_get("cog:samplers/linear_repeat")});
        else if (b->kind == COG_WGSL_UNIFORM && b->group == 1)
            add_uniform_default(m, reflection, b);
    }
}

// Warns that m's feature does nothing, unless the shader reflected tests it.
static void warn_of_untested(const material *m, const cog_wgsl_reflection *reflection, const char *feature) {
    if (scene_shader_tests_feature(reflection, feature)) return;
    char name[256];
    write_name(m, name, sizeof name);
    size_t length = strcspn(feature, "=");
    core_api->log(COG_LOG_WARN, "%s: its shader %s %.*s, so its feature \"%s\" does nothing", name,
                  feature[length] ? "has no #const" : "tests no", (int)length, feature, feature);
}

// Lists name among the textures m sets, once.
static void list_texture(material *m, const char *name) {
    for (uint32_t i = 0; i < m->texture_count; i++)
        if (m->textures[i] == name) return;
    m->textures = core_api->realloc(m->textures, (m->texture_count + 1) * sizeof *m->textures);
    m->textures[m->texture_count++] = name;
}

// The embedded texture that is shader's default for name, NULL for a shader not built in, or for no texture's name.
static const char *find_default_texture(cog_gfx_shader shader, const char *name) {
    uint32_t count;
    const scene_default_texture *defaults = scene_shader_defaults(shader, &count);
    for (uint32_t i = 0; i < count; i++)
        if (strcmp(defaults[i].name, name) == 0) return defaults[i].texture;
    return nullptr;
}

// Sets n on m, replacing the binding of its name, and resolves a new name once m's shader is ready.
static void replace_binding(material *m, named n) {
    m->has_ready_bindings = false;
    uint32_t i = binding_named(m, n.name);
    if (i < m->binding_count) {
        // Replaced: its name and resolved slot stay.
        core_api->free(n.name);
        core_api->free((void *)m->bindings[i].bind.data.ptr);
        m->bindings[i].bind = n.bind;
        m->bindings[i].is_default = false;
    } else {
        add_binding(m, n);
    }
    if (m->bindings[i].bind.texture.id) list_texture(m, m->bindings[i].name);
    m->bindings[i].default_texture = find_default_texture(m->desc.shader, m->bindings[i].name);
    resolve(m, &m->bindings[i], gfx_api->shader_reflection(m->desc.shader));
}

// The field of a group 1 uniform that the var name of m's shader is, NULL, failing for m, where there is none, there
// are two, it holds no plain numbers, or it holds fewer than count.
static const cog_wgsl_field *find_var(const material *m, const cog_wgsl_reflection *reflection, const char *name,
                                      size_t count) {
    bool is_repeated;
    const cog_wgsl_field *found = scene_find_var(reflection, name, &is_repeated);
    uint32_t held = found ? scene_count_var_numbers(found) : 0;
    if (is_repeated)
        fail(m, "its shader has more than one var \"%s\"", name);
    else if (!found)
        fail(m, "its shader has no var \"%s\"", name);
    else if (found->scalar == COG_WGSL_NO_SCALAR)
        fail(m, "its var \"%s\" is a matrix, a struct, or of a size cog cannot work out, and is not set by its name",
             name);
    else if (count > held)
        fail(m, "its var \"%s\" holds %" PRIu32 " numbers, not %zu", name, held, count);
    else
        return found;
    return nullptr;
}

// The 4 bytes of value as a scalar, made whole as WGSL's i32() and u32() do: towards 0, one out of range the nearest,
// and 0 for one that is no number.
static uint32_t make_scalar_bits(cog_wgsl_scalar scalar, float value) {
    if (scalar == COG_WGSL_SCALAR_I32)
        return (uint32_t)(value >= 0x1p31f ? INT32_MAX : value > -0x1p31f ? (int32_t)value : value < 0 ? INT32_MIN : 0);
    if (scalar == COG_WGSL_SCALAR_U32) return value >= 0x1p32f ? UINT32_MAX : value > 0 ? (uint32_t)value : 0;
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

// What a shader declares at binding in group 1, NULL for nothing.
static const cog_wgsl_binding *find_declared(const cog_wgsl_reflection *reflection, uint32_t binding) {
    for (uint32_t i = 0; i < reflection->binding_count; i++)
        if (reflection->bindings[i].group == 1 && reflection->bindings[i].binding == binding)
            return &reflection->bindings[i];
    return nullptr;
}

// Writes var, a var set, into the data m has for its uniform, m's shader not pending. Nothing where the shader failed,
// or does not have it so, or the uniform is bound to a buffer.
static void write_var(material *m, const named *var) {
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(m->desc.shader);
    if (!reflection) return;
    const float *values = var->bind.data.ptr;
    size_t count = var->bind.data.size / sizeof *values;
    const cog_wgsl_field *f = find_var(m, reflection, var->name, count);
    if (!f) return;
    const cog_wgsl_binding *declared = find_declared(reflection, f->binding);
    add_uniform_default(m, reflection, declared);
    named *n = &m->bindings[binding_named(m, declared->name)];
    cog_bytes *data = &n->bind.data;
    if (!data->ptr) {
        fail(m, "its var \"%s\" is in \"%s\", which is bound to a buffer", var->name, declared->name);
        return;
    }
    n->is_default = false;
    // Set shorter than the shader has it, the rest is zeros.
    if (data->size < f->uniform_size) {
        uint8_t *grown = core_api->realloc((void *)data->ptr, f->uniform_size);
        memset(grown + data->size, 0, f->uniform_size - data->size);
        *data = (cog_bytes){grown, f->uniform_size};
    }
    uint8_t *at = (uint8_t *)data->ptr + f->offset;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t bits = make_scalar_bits(f->scalar, values[i]);
        memcpy(at + i / f->components * f->stride + i % f->components * sizeof bits, &bits, sizeof bits);
    }
}

// Sets on m what b holds, a var or a binding, taking its name and data.
static void apply_set(material *m, const binding_set *b) {
    if (b->is_var) {
        write_var(m, &b->set);
        free_named(&b->set);
    } else {
        replace_binding(m, b->set);
    }
}

// Has b wait for m's shader, behind what waits already.
static void add_waiting(material *m, const binding_set *b) {
    if (m->waiting_count == m->waiting_capacity) {
        m->waiting_capacity = m->waiting_capacity ? m->waiting_capacity * 2 : 4;
        m->waiting = core_api->realloc(m->waiting, m->waiting_capacity * sizeof *m->waiting);
    }
    m->waiting[m->waiting_count++] = *b;
}

// Sets on m what waits for its shader, in order, unless the shader is still pending.
static void take_waiting(material *m) {
    if (!m->waiting_count || gfx_api->shader_get_state(m->desc.shader) == COG_RESOURCE_PENDING) return;
    for (uint32_t i = 0; i < m->waiting_count; i++) apply_set(m, &m->waiting[i]);
    core_api->free(m->waiting);
    m->waiting = nullptr;
    m->waiting_count = m->waiting_capacity = 0;
}

// Turns m READY once its shader is, its bindings resolved, its defaults added and what waited set, or FAILED with it:
// true once it has, false while the shader is pending.
static bool settle(material *m) {
    switch (gfx_api->shader_get_state(m->desc.shader)) {
    case COG_RESOURCE_PENDING: return false;
    case COG_RESOURCE_READY: {
        const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(m->desc.shader);
        for (uint32_t i = 0; i < m->binding_count; i++) resolve(m, &m->bindings[i], reflection);
        add_defaults(m, reflection);
        take_waiting(m);
        if (m->desc.alpha_cutoff != 0 && !scene_shader_tests(reflection, "alpha_cutoff")) {
            char name[256];
            write_name(m, name, sizeof name);
            core_api->log(COG_LOG_WARN, "%s: its shader tests no HAS_ALPHA_CUTOFF, so its alpha_cutoff does nothing",
                          name);
        }
        for (uint32_t i = 0; i < m->desc.feature_count; i++) warn_of_untested(m, reflection, m->desc.features[i]);
        core_api->resource_ready(m->handle, m);
        return true;
    }
    case COG_RESOURCE_FAILED: core_api->resource_failed(m->handle, m, "its shader failed"); return true;
    }
    return true;
}

// The queued settling: tries again at the next frame while the shader is pending, then lets go of its hold.
static void settle_queued(void *data) {
    material *m = *(material **)data;
    if (!__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE) && !settle(m)) {
        platform_api->loop_queue(settle_queued, &m, sizeof m);
        return;
    }
    let_go(m);
}

// Why var sets nothing, NULL where it does.
static const char *find_var_problem(const cog_material_var *var) {
    return !var->name ? "name is NULL" : !var->values ? "values is NULL" : !var->count ? "count is 0" : nullptr;
}

// Why a texture or a sampler of a desc's lists sets nothing, NULL where it does.
static const char *find_handle_problem(const char *name, uint64_t handle) {
    return !name ? "name is NULL" : !handle ? "its handle is 0" : nullptr;
}

// Whether item index of desc's list has no problem, failing call with it otherwise.
static bool check_item(const char *call, const char *list, uint32_t index, const char *problem) {
    if (problem) core_api->fail_at_call(call, "desc->%s[%" PRIu32 "]: %s", list, index, problem);
    return !problem;
}

// Whether desc's lists are there and each of their items sets something, failing call otherwise.
static bool check_lists(const char *call, const cog_material_desc *desc) {
    const struct {
        const char *name;
        const void *items;
        uint32_t count;
    } lists[] = {
        {"features", desc->features, desc->feature_count},
        {"vars", desc->vars, desc->var_count},
        {"textures", desc->textures, desc->texture_count},
        {"samplers", desc->samplers, desc->sampler_count},
    };
    for (uint32_t i = 0; i < sizeof lists / sizeof *lists; i++) {
        if (lists[i].items || !lists[i].count) continue;
        core_api->fail_at_call(call, "desc->%s is NULL with a count of %" PRIu32, lists[i].name, lists[i].count);
        return false;
    }
    for (uint32_t i = 0; i < desc->var_count; i++)
        if (!check_item(call, "vars", i, find_var_problem(&desc->vars[i]))) return false;
    for (uint32_t i = 0; i < desc->texture_count; i++) {
        const cog_material_texture *t = &desc->textures[i];
        if (!check_item(call, "textures", i, find_handle_problem(t->name, t->texture.id))) return false;
    }
    for (uint32_t i = 0; i < desc->sampler_count; i++) {
        const cog_material_sampler *s = &desc->samplers[i];
        if (!check_item(call, "samplers", i, find_handle_problem(s->name, s->sampler.id))) return false;
    }
    return true;
}

// A var's setting, its name and values copied.
static binding_set copy_var(const cog_material_var *var) {
    return (binding_set){
        .set = copy_named(var->name, (cog_gfx_bind){.data = {var->values, var->count * sizeof *var->values}}),
        .is_var = true,
    };
}

// Whether desc describes a material, failing call with why if not: a stale shader handle, or one holding another
// type, fails call by itself. A shader that failed, or whose id is not loaded, is no reason: the material fails with it.
static bool valid(const char *call, const cog_material_desc *desc) {
    const char *wrong = !desc                                          ? "desc is NULL"
                        : !desc->shader.id                             ? "desc->shader is 0"
                        : desc->blend > COG_GFX_BLEND_MULTIPLY         ? "desc->blend is no cog_gfx_blend"
                        : !isfinite(desc->alpha_cutoff) || desc->alpha_cutoff < 0
                            ? "desc->alpha_cutoff is below 0 or not finite"
                        : desc->cull > COG_GFX_CULL_FRONT              ? "desc->cull is no cog_gfx_cull"
                        : desc->depth_compare > COG_GFX_COMPARE_ALWAYS ? "desc->depth_compare is no cog_gfx_compare"
                                                                       : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return false;
    }
    if (!check_lists(call, desc)) return false;
    for (uint32_t i = 0; i < desc->feature_count; i++) {
        if (desc->features[i] && scene_is_feature(desc->features[i])) continue;
        core_api->fail_at_call(call, "desc->features[%" PRIu32 "] is no \"NAME\" or \"NAME=VALUE\"", i);
        return false;
    }
    uint32_t instance_size = 0;
    if (desc->instance_component) ecs_api->component_info(desc->instance_component, nullptr, &instance_size);
    if (desc->instance_component && !instance_size) {
        core_api->fail_at_call(call, "desc->instance_component %" PRIu32 " is not a registered component of some size",
                         desc->instance_component);
        return false;
    }
    // why is empty for a handle reading FAILED only where the read failed call itself: a stale one or another type's.
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(desc->shader.id, gfx_resource_type_get(COG_GFX_RESOURCE_SHADER), call, &state, why);
    return state != COG_RESOURCE_FAILED || why[0];
}

// Sets b->set on b->m, a var or a binding, unless the material was destroyed first; then lets go of b->m's hold.
static void set_binding(void *data) {
    binding_set *b = data;
    material *m = b->m;
    take_waiting(m);
    if (__atomic_load_n(&m->destroyed, __ATOMIC_ACQUIRE))
        free_named(&b->set);
    else if (m->waiting_count || (b->is_var && gfx_api->shader_get_state(m->desc.shader) == COG_RESOURCE_PENDING))
        add_waiting(m, b);
    else
        apply_set(m, b);
    let_go(m);
}

// Has b set on m, holding m until it is: at once inside the render callback, else queued for the main thread.
static void queue_set(material *m, binding_set *b) {
    __atomic_add_fetch(&m->holds, 1, __ATOMIC_ACQ_REL);
    b->m = m;
    if (gfx_api->rendering())
        set_binding(b);
    else
        platform_api->loop_queue(set_binding, b, sizeof *b);
}

// The bindings and vars set on materials whose ids still load, in the order they were set. The lock also covers a
// create's put and its taking of them, so one either finds the material or is held and taken by its create.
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
            queue_set(m, &holding.items[i]);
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
            core_api->resource_object(holding.items[i].handle, &material_type, nullptr, &state, nullptr);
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
            holding.items = core_api->realloc(holding.items, holding.capacity * sizeof *holding.items);
        }
    }
    holding.items[holding.count++] = *b;
}

// Sets b, a binding or a var, on material, taking its name and data, failing call for a stale one.
static void set_by_name(cog_material material, binding_set b, const char *call) {
    b.handle = material.id;
    cog_resource_state state;
    core_api->mutex_lock(&holding.lock);
    struct material *m = core_api->resource_object(material.id, &material_type, call, &state, nullptr);
    if (m)
        queue_set(m, &b);
    else if (state == COG_RESOURCE_PENDING)
        hold(&b);
    else
        free_named(&b.set);
    core_api->mutex_unlock(&holding.lock);
}

void scene_material_bind(cog_material material, const char *name, cog_gfx_bind bind, const char *call) {
    if (material.id) set_by_name(material, (binding_set){.set = copy_named(name, bind)}, call);
}

void scene_material_set_var(cog_material material, const char *name, const float *values, uint32_t count) {
    static const char call[] = "scene_api->material_set_var";
    const cog_material_var var = {name, values, count};
    const char *wrong = find_var_problem(&var);
    if (wrong)
        core_api->fail_at_call(call, "%s", wrong);
    else if (material.id)
        set_by_name(material, copy_var(&var), call);
}

const char *scene_find_bind_problem(const cog_gfx_bind *bind) {
    bool data = bind->data.ptr || bind->data.size;
    int set = (bind->buffer.id != 0) + (bind->texture.id != 0) + (bind->sampler.id != 0) + data;
    return !set               ? " sets none of buffer, texture, sampler and data"
           : set > 1          ? " sets more than one of buffer, texture, sampler and data"
           : !data            ? nullptr
           : !bind->data.ptr  ? ".data.ptr is NULL with a size"
           : !bind->data.size ? ".data.size is 0"
                              : nullptr;
}

void scene_material_set_binding(cog_material material, const char *name, cog_gfx_bind bind) {
    static const char call[] = "scene_api->material_set_binding";
    if (!name) {
        core_api->fail_at_call(call, "name is NULL");
        return;
    }
    const char *problem = scene_find_bind_problem(&bind);
    if (problem)
        core_api->fail_at_call(call, "bind%s", problem);
    else
        scene_material_bind(material, name, bind, call);
}

bool scene_material_get_binding(cog_material material, const char *name, cog_gfx_bind *bind) {
    *bind = (cog_gfx_bind){};
    const struct material *m = core_api->resource_object(material.id, &material_type,
                                                         "scene_api->material_get_binding", nullptr, nullptr);
    const uint32_t i = m ? binding_named(m, name) : 0;
    if (!m || i == m->binding_count || m->bindings[i].is_default) return false;
    *bind = m->bindings[i].bind;
    return true;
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
    core_api->mutex_lock(&named_components.lock);
    bool found = false;
    for (uint32_t i = 0; i < named_components.count && !found; i++) found = named_components.components[i] == component;
    if (!found) {
        if (named_components.count == named_components.capacity) {
            named_components.capacity = named_components.capacity ? named_components.capacity * 2 : 8;
            named_components.components = core_api->realloc(
                named_components.components, named_components.capacity * sizeof *named_components.components);
        }
        named_components.components[named_components.count++] = component;
    }
    core_api->mutex_unlock(&named_components.lock);
}

uint32_t scene_instance_components(cog_component *components, uint32_t capacity) {
    core_api->mutex_lock(&named_components.lock);
    uint32_t count = named_components.count;
    if (capacity)
        memcpy(components, named_components.components, (count < capacity ? count : capacity) * sizeof *components);
    core_api->mutex_unlock(&named_components.lock);
    return count;
}

// A copy of features, its texts after its pointers in one allocation, NULL for none.
static const char *const *copy_features(const char *const *features, uint32_t count) {
    if (!count) return nullptr;
    size_t size = count * sizeof *features;
    for (uint32_t i = 0; i < count; i++) size += strlen(features[i]) + 1;
    const char **copy = core_api->alloc(size);
    char *text = (char *)(copy + count);
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(features[i]) + 1;
        copy[i] = memcpy(text, features[i], length);
        text += length;
    }
    return copy;
}

cog_material scene_material_make(cog_resource res, const cog_material_desc *desc, const char *call) {
    if (!res.id || !valid(call, desc)) return (cog_material){};
    name_component(desc->instance_component);
    material *m = core_api->alloc_zero(sizeof *m);
    m->desc = *desc;
    m->desc.features = copy_features(desc->features, desc->feature_count);
    if (m->desc.depth_compare == COG_GFX_COMPARE_DEFAULT) m->desc.depth_compare = COG_GFX_COMPARE_LESS;
    // They wait first of all, so what is set by a call goes over them.
    for (uint32_t i = 0; i < desc->texture_count; i++)
        add_waiting(m, &(binding_set){.set = copy_named(desc->textures[i].name,
                                                        (cog_gfx_bind){.texture = desc->textures[i].texture})});
    for (uint32_t i = 0; i < desc->sampler_count; i++)
        add_waiting(m, &(binding_set){.set = copy_named(desc->samplers[i].name,
                                                        (cog_gfx_bind){.sampler = desc->samplers[i].sampler})});
    for (uint32_t i = 0; i < desc->var_count; i++) {
        binding_set set = copy_var(&desc->vars[i]);
        add_waiting(m, &set);
    }
    m->desc.vars = nullptr;
    m->desc.textures = nullptr;
    m->desc.samplers = nullptr;
    m->desc.var_count = m->desc.texture_count = m->desc.sampler_count = 0;
    m->holds = 2;
    m->handle = res.id;
    // Refused or dropped, m was destroyed, and the settling only lets go of it. Once queued, m may be gone.
    core_api->mutex_lock(&holding.lock);
    uint64_t handle = core_api->resource_put(res, &material_type, m, COG_RESOURCE_PENDING, call);
    if (handle) take_held(m);
    core_api->mutex_unlock(&holding.lock);
    scene_run_on_main(settle_queued, m);
    return (cog_material){handle};
}

cog_material scene_material_create(cog_resource res, const cog_material_desc *desc) {
    scene_embed();
    return scene_material_make(res, desc, "scene_api->material_create");
}

cog_material scene_material_get(const char *id) {
    scene_embed();
    return (cog_material){core_api->resource_get(id, &material_type, "scene_api->material_get", nullptr).id};
}

void scene_material_destroy(cog_material material) {
    core_api->resource_destroy(material.id, &material_type, "scene_api->material_destroy");
}

// The entry point of stage, vertex or fragment, for the pass named pass in reflection, NULL for none.
static const cog_wgsl_entry *find_entry(const cog_wgsl_reflection *reflection, cog_wgsl_stage stage,
                                        const char *pass) {
    const char *prefix = stage == COG_WGSL_VERTEX ? "vs_" : "fs_";
    for (uint32_t i = 0; i < reflection->entry_count; i++) {
        const cog_wgsl_entry *entry = &reflection->entries[i];
        if (entry->stage == stage && !strncmp(entry->name, prefix, 3) && !strcmp(entry->name + 3, pass)) return entry;
    }
    return nullptr;
}

bool scene_is_depth_pass(const cog_scene_pass *pass) {
    return !strcmp(pass->name, "depth");
}

// The pipeline drawing mesh, mirrored or not, fading or not, with m in pass into targets, from shader, the variant of
// m's for mesh, with m's render state, or 0 where m is skipped in the pass.
static scene_mesh_pipeline make_pipeline(const material *m, cog_gfx_shader shader, const cog_scene_pass *pass,
                                         const scene_mesh *mesh, bool mirrored, bool is_fading,
                                         const cog_gfx_targets *targets) {
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(shader);
    if (!reflection) return (scene_mesh_pipeline){};
    const cog_wgsl_entry *entry = find_entry(reflection, COG_WGSL_VERTEX, pass->name),
                         *fragment = find_entry(reflection, COG_WGSL_FRAGMENT, pass->name);
    if (scene_is_depth_pass(pass)) {
        if (!scene_is_drawn_in_depth(&m->desc)) return (scene_mesh_pipeline){};
        // The color pass's stand in for those the shader lacks: its fragment one for what it discards, and then its
        // vertex one too, whose outputs that takes.
        const cog_wgsl_entry *discarding = !fragment && (m->desc.alpha_cutoff != 0 || is_fading)
                                               ? find_entry(reflection, COG_WGSL_FRAGMENT, "color")
                                               : nullptr;
        if (discarding) fragment = discarding;
        if (discarding || !entry) entry = find_entry(reflection, COG_WGSL_VERTEX, "color");
    }
    // Without the pass's vertex entry point, the material is skipped in it. Without its fragment one, it draws depth
    // only, its colour targets kept but left as they are.
    if (!entry) return (scene_mesh_pipeline){};
    bool depth = targets->depth != COG_GFX_FORMAT_NONE;
    cog_gfx_pipeline_desc desc = {
        .shader = shader,
        .vertex = entry->name,
        .fragment = fragment ? fragment->name : nullptr,
        .buffers[0].stride = mesh->stride,
        .cull = pass->shows_both_faces ? COG_GFX_CULL_NONE : m->desc.cull,
        .front_clockwise = mirrored,
        .depth = targets->depth,
        .depth_compare = depth ? m->desc.depth_compare : COG_GFX_COMPARE_DEFAULT,
        .depth_write = depth && !m->desc.no_depth_write,
        .depth_bias = pass->depth_bias,
        .depth_bias_slope = pass->depth_bias_slope,
        .samples = targets->samples,
    };
    // Integer targets take no blending.
    for (int i = 0; i < 4; i++) {
        desc.color[i] = targets->color[i];
        desc.blend[i] = targets->color[i] == COG_GFX_FORMAT_R32U ? COG_GFX_BLEND_NONE : m->desc.blend;
    }
    // The mesh's attributes at the locations the entry point reads: the first 8 in slot 0, the rest in slot 1, over the
    // same buffer, as a vertex layout holds 8. The joints and the weights it lacks are zeros.
    cog_gfx_vertex_layout zeros = {.stride = scene_zeros_size, .per_draw = true};
    uint32_t attribute_count = 0, zero_count = 0;
    for (uint32_t i = 0; i < entry->input_count; i++) {
        uint32_t location = entry->inputs[i].location;
        bool has_location = location < 16 && mesh->layout.formats[location] != COG_GFX_VERTEX_NONE;
        if (!has_location && (location == 5 || location == 6)) {
            zeros.attributes[zero_count++] = (cog_gfx_vertex_attribute){
                location, location == 5 ? COG_GFX_VERTEX_UINT32X4 : COG_GFX_VERTEX_FLOAT32X4};
            continue;
        }
        if (!has_location) {
            fail(m, "%s reads location %u, which the mesh's layout does not have", entry->name, location);
            return (scene_mesh_pipeline){};
        }
        cog_gfx_vertex_layout *layout = &desc.buffers[attribute_count / 8];
        layout->stride = mesh->stride;
        layout->attributes[attribute_count++ % 8] = (cog_gfx_vertex_attribute){
            location, (cog_gfx_vertex_format)mesh->layout.formats[location], mesh->offsets[location]};
    }
    // Right after the slots with attributes of the mesh's, as wgpu-native takes no unused slot before a used one.
    uint32_t zeros_slot = zero_count ? (attribute_count + 7) / 8 : scene_no_zeros;
    if (zero_count) desc.buffers[zeros_slot] = zeros;
    pipelines_made++;
    return (scene_mesh_pipeline){gfx_api->pipeline_create(core_api->new_resource_id(), &desc), zeros_slot, !fragment};
}

static bool has_same_flags(scene_flag_names a, scene_flag_names b) {
    return a.size == b.size && (!a.size || !memcmp(a.text, b.text, a.size));
}

// What a material is drawn for in a pass, as scene_material_pipeline takes it.
typedef struct drawn_for {
    const cog_scene_pass *pass;
    const scene_mesh *mesh;
    const char *mesh_flag; // mesh's, NULL where the shader does not test it
    bool mirrored;
    scene_flag_names given;
    const cog_gfx_targets *targets;
} drawn_for;

static bool is_variant_for(const variant *v, const material *m, const drawn_for *wanted, bool is_fading,
                           uint8_t effects) {
    return v->mirrored == wanted->mirrored && v->is_fading == is_fading && v->effects == effects &&
           v->mesh_flag == wanted->mesh_flag && v->texture_count == m->texture_count &&
           !memcmp(&v->targets, wanted->targets, sizeof v->targets) && strcmp(v->pass, wanted->pass->name) == 0 &&
           v->shows_both_faces == wanted->pass->shows_both_faces && v->depth_bias == wanted->pass->depth_bias &&
           v->depth_bias_slope == wanted->pass->depth_bias_slope &&
           !memcmp(&v->layout, &wanted->mesh->layout, sizeof v->layout) && has_same_flags(v->given, wanted->given);
}

// Adds m's variant for wanted, yet to be made.
static variant *add_variant(material *m, const drawn_for *wanted, bool is_fading, uint8_t effects) {
    const cog_core_api *core = core_api;
    if (m->count == m->capacity) {
        m->capacity = m->capacity ? m->capacity * 2 : 4;
        m->variants = core->realloc(m->variants, m->capacity * sizeof *m->variants);
    }
    size_t length = strlen(wanted->pass->name) + 1;
    scene_flag_names given = wanted->given;
    if (given.size) given.text = memcpy(core->alloc(given.size), given.text, given.size);
    variant *v = &m->variants[m->count++];
    *v = (variant){
        .pass = memcpy(core->alloc(length), wanted->pass->name, length),
        .shows_both_faces = wanted->pass->shows_both_faces,
        .depth_bias = wanted->pass->depth_bias,
        .depth_bias_slope = wanted->pass->depth_bias_slope,
        .layout = wanted->mesh->layout,
        .mesh_flag = wanted->mesh_flag,
        .mirrored = wanted->mirrored,
        .is_fading = is_fading,
        .effects = effects,
        .targets = *wanted->targets,
        .texture_count = m->texture_count,
        .given = given,
    };
    return v;
}

// m's pipeline for wanted, with its state: FAILED where its shader's variant failed, and READY, the pipeline 0, where m
// is skipped in the pass, as it is then by any other variant. One not asked for before is asked for where may_ask is
// set, and else PENDING, as is one whose shader's variant is.
static scene_mesh_pipeline find_pipeline(material *m, const drawn_for *wanted, bool is_fading, uint8_t effects,
                                         bool may_ask, cog_resource_state *state) {
    *state = COG_RESOURCE_PENDING;
    variant *v = nullptr;
    for (uint32_t i = 0; i < m->count && !v; i++)
        if (is_variant_for(&m->variants[i], m, wanted, is_fading, effects)) v = &m->variants[i];
    if (!v && !may_ask) return (scene_mesh_pipeline){};
    if (!v) v = add_variant(m, wanted, is_fading, effects);
    if (!v->is_made) {
        // Asked for again at the next frame while the variant is pending.
        cog_gfx_shader shader = scene_variant_get(m->desc.shader, &(scene_variant_traits){
                                                                      .layout = &v->layout,
                                                                      .textures = m->textures,
                                                                      .texture_count = m->texture_count,
                                                                      .alpha_cutoff = m->desc.alpha_cutoff,
                                                                      .features = m->desc.features,
                                                                      .feature_count = m->desc.feature_count,
                                                                      .given = v->given,
                                                                      .mesh_flag = v->mesh_flag,
                                                                      .is_fading = is_fading,
                                                                      .effects = effects,
                                                                      .blend = m->desc.blend,
                                                                  });
        if (gfx_api->shader_get_state(shader) == COG_RESOURCE_PENDING) return (scene_mesh_pipeline){};
        v->drawn_with = make_pipeline(m, shader, wanted->pass, wanted->mesh, wanted->mirrored, is_fading,
                                      wanted->targets);
        v->is_made = true;
        v->is_skipped = !v->drawn_with.pipeline.id && gfx_api->shader_get_state(shader) == COG_RESOURCE_READY;
    }
    const cog_gfx_pipeline made = v->drawn_with.pipeline;
    *state = v->is_skipped ? COG_RESOURCE_READY
             : made.id     ? gfx_api->pipeline_get_state(made)
                           : COG_RESOURCE_FAILED;
    return v->drawn_with;
}

// The same for what fades or not: where the one that fades is not ready, the one that does not in its place, whose state
// is then given.
static scene_mesh_pipeline choose_pipeline(material *m, const drawn_for *wanted, bool is_fading, uint8_t effects,
                                           bool may_ask, cog_resource_state *state) {
    cog_resource_state fading_state = COG_RESOURCE_PENDING;
    if (is_fading && m->fade != SCENE_FADE_NONE) {
        const scene_mesh_pipeline fading = find_pipeline(m, wanted, true, effects, may_ask, &fading_state);
        if (fading_state == COG_RESOURCE_READY) {
            // Skipped in this pass, m may fade in another.
            if (fading.pipeline.id) m->fade = SCENE_FADE_READY;
            *state = fading_state;
            return fading;
        }
    }
    const scene_mesh_pipeline whole = find_pipeline(m, wanted, false, effects, may_ask, state);
    // Where both failed, m may fail by its effects alone, and fade without.
    if (fading_state == COG_RESOURCE_FAILED && *state == COG_RESOURCE_READY) m->fade = SCENE_FADE_NONE;
    return whole;
}

// Adds word to list, of size bytes, after an "and" where it is not the first.
static void add_word(char *list, size_t size, const char *word) {
    const size_t length = strlen(list);
    snprintf(list + length, size - length, "%s%s", length ? " and " : "", word);
}

// Logs that m, whose shader failed with the effects wanted, is drawn without those of lacking: once for each of them.
static void warn_of_lacking(material *m, uint8_t wanted, uint8_t lacking) {
    if (!(lacking & ~m->warned_effects)) return;
    m->warned_effects |= lacking;
    char flags[64] = "", names[64] = "";
    for (uint32_t i = 0; i < scene_effect_count; i++) {
        const scene_effect_kind *kind = &scene_effect_kinds[i];
        if (wanted & kind->effect) add_word(flags, sizeof flags, kind->flag);
        if (lacking & kind->effect) add_word(names, sizeof names, kind->name);
    }
    fail(m, "its shader failed with %s, so it is drawn without %s", flags, names);
}

// Whether m takes no fog, by its feature NO_FOG, which does nothing where its shader does not test it.
static bool is_out_of_fog(const material *m, const cog_wgsl_reflection *reflection) {
    static const char feature[] = "NO_FOG";
    for (uint32_t i = 0; i < m->desc.feature_count; i++)
        if (strcmp(m->desc.features[i], feature) == 0) return scene_flag_is_tested(reflection, feature);
    return false;
}

scene_mesh_pipeline scene_material_pipeline(cog_material material, const cog_scene_pass *pass,
                                            const scene_mesh *mesh, bool mirrored, bool is_fading,
                                            uint8_t view_effects, scene_flag_names given,
                                            const cog_gfx_targets *targets, const char *call) {
    struct material *m = scene_find_ready(material.id, &material_type, call);
    if (!m) return (scene_mesh_pipeline){};
    take_waiting(m);
    drop_lost(m);
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(m->desc.shader);
    const drawn_for wanted = {
        .pass = pass,
        .mesh = mesh,
        .mesh_flag = mesh->flag && scene_flag_is_tested(reflection, mesh->flag) ? mesh->flag : nullptr,
        .mirrored = mirrored,
        .given = given,
        .targets = targets,
    };
    // All that a view asks for is fog, of whatever kind.
    uint8_t effects = scene_is_depth_pass(pass) || is_out_of_fog(m, reflection) ? 0 : view_effects;
    if (pass->is_shadowed) effects |= SCENE_SHADOWED;
    for (uint32_t i = 0; i < scene_effect_count; i++) {
        const scene_effect_kind *kind = &scene_effect_kinds[i];
        if (effects & kind->effect && !scene_flag_is_tested(reflection, kind->flag)) effects &= ~kind->effect;
    }
    if (!(effects & SCENE_FOGGED)) effects &= ~SCENE_FOGGED_BY_HEIGHT;
    // In the order they stand in for one another, those that are there twice passed over the second time. In a view
    // with no fog those in fog of either kind draw as those without, its numbers being zeros, by which they hide
    // nothing, and where the fog is the same at every height the one by height draws as the other, its fall being 0.
    constexpr uint8_t by_height = SCENE_FOGGED | SCENE_FOGGED_BY_HEIGHT;
    const uint8_t shadows = effects & SCENE_SHADOWED, unshadowed = effects & by_height;
    const uint8_t choices[] = {
        effects, shadows | SCENE_FOGGED, shadows | by_height, unshadowed, SCENE_FOGGED, by_height, shadows, 0,
    };
    scene_mesh_pipeline plain = {};
    bool has_all_failed = true; // of those before, and so the next is asked for
    for (uint32_t i = 0; i < sizeof choices; i++) {
        const uint8_t choice = choices[i];
        if (memchr(choices, choice, i)) continue;
        // In fog where there is none: it stands in, and is never asked for.
        const bool is_beyond = choice & SCENE_FOGGED && !(effects & SCENE_FOGGED);
        cog_resource_state state;
        const scene_mesh_pipeline found =
            choose_pipeline(m, &wanted, is_fading, choice, has_all_failed && !is_beyond, &state);
        if (state == COG_RESOURCE_READY) {
            if (has_all_failed) warn_of_lacking(m, effects, effects & ~choice);
            return found;
        }
        if (!choice) plain = found;
        if (!is_beyond) has_all_failed &= state == COG_RESOURCE_FAILED;
    }
    return plain;
}

bool scene_material_check_group_3(cog_material material, cog_entity entity, const char *call) {
    struct material *m = core_api->resource_object(material.id, &material_type, call, nullptr, nullptr);
    const cog_wgsl_reflection *reflection = m ? gfx_api->shader_reflection(m->desc.shader) : nullptr;
    if (!reflection) return true;
    for (uint32_t i = 0; i < reflection->binding_count; i++)
        if (reflection->bindings[i].group == 3) return true;
    if (m->warned_of_group_3) return false;
    m->warned_of_group_3 = true;
    const char *id = core_api->resource_id_of(m->desc.shader.id);
    char handle[32];
    snprintf(handle, sizeof handle, "0x%016" PRIx64, m->desc.shader.id);
    core_api->log(COG_LOG_WARN,
                  "%s: entity %u is not drawn: it is given bindings, and its shader, %s, declares nothing in group 3",
                  call, entity.index, id ? id : handle);
    return false;
}

// The materials scene keeps, one per shader. The update asks for them, sprites' and text's, and render's prepare runs
// the update only when none ran, never at once with it, so the table takes no lock.
static struct {
    struct kept_material {
        cog_gfx_shader shader;
        cog_material material;
    } entries[2];
    uint32_t count;
} kept;

cog_material scene_kept_material(cog_gfx_shader shader) {
    for (uint32_t i = 0; i < kept.count; i++)
        if (kept.entries[i].shader.id == shader.id) return kept.entries[i].material;
    // Writing no depth, so sprites at one z draw over each other in tree order.
    cog_material material = scene_material_create(core_api->new_resource_id(), &(cog_material_desc){
                                                                            .shader = shader,
                                                                            .blend = COG_GFX_BLEND_ALPHA,
                                                                            .no_depth_write = true,
                                                                        });
    kept.entries[kept.count++] = (struct kept_material){shader, material};
    return material;
}

scene_atlas scene_atlas_of(cog_gfx_atlas atlas, const char *call) {
    // Embedded samplers, so loaded for good, which a device loss reloads by themselves.
    static cog_gfx_sampler nearest, linear;
    if (!nearest.id) nearest = gfx_api->sampler_get("cog:samplers/nearest_clamp");
    if (!linear.id) linear = gfx_api->sampler_get("cog:samplers/linear_clamp");
    const void *object =
        core_api->resource_object(atlas.id, gfx_resource_type_get(COG_GFX_RESOURCE_ATLAS), call, nullptr, nullptr);
    bool pixels = cog_gfx_atlas_filter(object) == COG_GFX_FILTER_NEAREST;
    return (scene_atlas){.texture = cog_gfx_atlas_texture(object), .sampler = pixels ? nearest : linear};
}

bool scene_material_kept(cog_material material) {
    for (uint32_t i = 0; i < kept.count; i++)
        if (kept.entries[i].material.id == material.id) return true;
    return false;
}

bool scene_material_desc(cog_material material, cog_material_desc *desc, const char *call) {
    struct material *m = core_api->resource_object(material.id, &material_type, call, nullptr, nullptr);
    if (m) *desc = m->desc;
    return m;
}

bool scene_material_ready(cog_material material, cog_component *instance_component, scene_fade_state *fade,
                          const char *call) {
    struct material *m = scene_find_ready(material.id, &material_type, call);
    if (!m) return false;
    *instance_component = m->desc.instance_component;
    *fade = scene_flag_is_tested(gfx_api->shader_reflection(m->desc.shader), scene_fading_flag) ? m->fade
                                                                                                : SCENE_FADE_NONE;
    return true;
}

// The attachment.

// Group 1.

// The bind of n as a pass takes it: its default texture where its own failed. A stale handle, or one of another type,
// which gives no why, stays, for the call setting it to fail.
static cog_gfx_bind find_drawn_bind(const named *n) {
    if (!n->bind.texture.id || !n->default_texture) return n->bind;
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->resource_object_why(n->bind.texture.id, gfx_resource_type_get(COG_GFX_RESOURCE_TEXTURE), nullptr, &state,
                                  why);
    if (state != COG_RESOURCE_FAILED || !why[0]) return n->bind;
    return (cog_gfx_bind){.texture = gfx_api->texture_get(n->default_texture)};
}

bool scene_material_has_ready_bindings(cog_material material, const char *call) {
    struct material *m = scene_find_ready(material.id, &material_type, call);
    if (!m) return false;
    drop_lost(m);
    for (uint32_t i = 0; i < m->binding_count && !m->has_ready_bindings; i++) {
        const named *n = &m->bindings[i];
        const bool is_texture = n->bind.texture.id;
        const uint64_t id = is_texture ? n->bind.texture.id : n->bind.buffer.id;
        if (!id || n->slot < 0) continue;
        cog_resource_state state;
        core_api->resource_object(
            id, gfx_resource_type_get(is_texture ? COG_GFX_RESOURCE_TEXTURE : COG_GFX_RESOURCE_BUFFER), call, &state,
            nullptr);
        if (state == COG_RESOURCE_PENDING || (state == COG_RESOURCE_FAILED && !n->default_texture)) return false;
    }
    return m->has_ready_bindings = true;
}

uint64_t scene_material_mix_bindings(cog_material material, uint64_t number, const char *call) {
    struct material *m = scene_find_ready(material.id, &material_type, call);
    for (uint32_t i = 0; m && i < m->binding_count; i++) {
        if (m->bindings[i].slot < 0) continue;
        const cog_gfx_bind bind = find_drawn_bind(&m->bindings[i]);
        number = scene_mix_bind(number, &bind);
    }
    return number;
}

void scene_material_set_group_1(cog_material material, const char *call) {
    struct material *m = scene_find_ready(material.id, &material_type, call);
    if (!m) return;
    for (uint32_t i = 0; i < m->binding_count; i++) {
        const named *n = &m->bindings[i];
        if (n->slot >= 0) gfx_api->set_binding((cog_gfx_slot){1, (uint32_t)n->slot}, find_drawn_bind(n));
    }
}
