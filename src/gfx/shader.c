// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines): a resource whose source is copied at
// its create, from any thread, then preprocessed, reflected and compiled on the main thread at step 2 of the next
// frame, once there is a device. Includes are the cog: sources registered with cog_gfx_embed_wgsl. Once compiled, a
// shader keeps only its reflection and its GPU objects.
//
// A shader has two holds, each let go on the main thread: its queued work's, and its resource's, which its type's
// destroy lets go by queueing the release after the work. So the work never runs on a freed shader, and GPU objects
// are only ever released on the main thread.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <stdio.h>
#include <string.h>

typedef struct shader {
    uint64_t handle;
    uint32_t holds; // the main thread's
    bool destroyed; // set by its type's destroy, from any thread
    // Until preprocessed: the source and defines, copied into the arena.
    cog_arena *arena;
    cog_bytes source;
    const char **defines;
    uint32_t define_count;
    cog_wgsl *wgsl; // until compiled
    cog_wgsl_reflection *reflection;
    cog_gfx_shader_gpu *gpu;
} shader;

// ---- embedded sources

static struct {
    cog_mutex lock;
    struct embedded {
        const char *path, *text;
    } *sources;
    uint32_t count, capacity;
} embedded;

void cog_gfx_embed_wgsl(const char *path, const char *text) {
    cog_mutex_lock(&embedded.lock);
    uint32_t i = 0;
    while (i < embedded.count && strcmp(embedded.sources[i].path, path) != 0) i++;
    if (i == embedded.count) {
        if (embedded.count == embedded.capacity) {
            embedded.capacity = embedded.capacity ? embedded.capacity * 2 : 8;
            embedded.sources = cog_realloc(embedded.sources, embedded.capacity * sizeof *embedded.sources);
        }
        embedded.count++;
    }
    embedded.sources[i] = (struct embedded){path, text};
    cog_mutex_unlock(&embedded.lock);
}

// The preprocessor's lookup: the cog: sources registered; every other path is not found.
static cog_file_state find_embedded(void *, const char *path, cog_bytes *text) {
    cog_file_state state = COG_FILE_NOT_FOUND;
    cog_mutex_lock(&embedded.lock);
    for (uint32_t i = 0; i < embedded.count; i++)
        if (strcmp(embedded.sources[i].path, path) == 0) {
            *text = (cog_bytes){embedded.sources[i].text, strlen(embedded.sources[i].text)};
            state = COG_FILE_READY;
            break;
        }
    cog_mutex_unlock(&embedded.lock);
    return state;
}

// ---- the resource

static void let_go(shader *s) {
    if (--s->holds) return;
    cog_gfx_shader_release(s->gpu);
    cog_wgsl_reflection_destroy(s->reflection);
    cog_wgsl_destroy(s->wgsl);
    cog_arena_destroy(s->arena);
    cog_free(s);
}

static void let_go_queued(void *data) {
    let_go(*(shader **)data);
}

static void destroy(void *object) {
    shader *s = object;
    __atomic_store_n(&s->destroyed, true, __ATOMIC_RELEASE);
    cog_loop_queue(let_go_queued, &s, sizeof s);
}

static const cog_resource_type shader_type = {.name = "shader", .destroy = destroy};

// Frees what only compiling needed: the source and the preprocessed module.
static void drop_source(shader *s) {
    cog_wgsl_destroy(s->wgsl);
    s->wgsl = nullptr;
    cog_arena_destroy(s->arena);
    s->arena = nullptr;
}

// Preprocesses and reflects s, false once it has failed.
static bool prepare(shader *s) {
    if (s->wgsl) return true;
    s->wgsl = cog_wgsl_preprocess(nullptr, s->source, s->defines, s->define_count, find_embedded, nullptr);
    if (s->wgsl->error) {
        cog_resource_failed(s->handle, s, "%s", s->wgsl->error);
        return false;
    }
    s->reflection = cog_wgsl_reflect((cog_bytes){s->wgsl->text, s->wgsl->size});
    const char *error = s->reflection->error;
    if (!error) return true;
    const cog_wgsl_location *at = &s->wgsl->lines[s->reflection->error_line - 1];
    cog_resource_failed(s->handle, s, "%s:%u: %s", at->source, at->line, error);
    return false;
}

// The queued work: prepares s and compiles it, or waits for a device, queueing itself again for the next frame.
static void compile(void *data) {
    shader *s = *(shader **)data;
    if (!__atomic_load_n(&s->destroyed, __ATOMIC_ACQUIRE) && prepare(s)) {
        char why[1024];
        cog_bytes text = {s->wgsl->text, s->wgsl->size};
        switch (cog_gfx_shader_compile(text, s->reflection, &s->gpu, why, sizeof why)) {
        case COG_GFX_NO_DEVICE: cog_loop_queue(compile, &s, sizeof s); return;
        case COG_GFX_COMPILED: cog_resource_ready(s->handle, s); break;
        case COG_GFX_COMPILE_FAILED: cog_resource_failed(s->handle, s, "%s", why); break;
        }
    }
    drop_source(s);
    let_go(s);
}

static const char *copy(cog_arena *arena, const char *text, size_t size) {
    char *c = cog_arena_alloc(arena, size + 1, 1);
    if (size) memcpy(c, text, size);
    c[size] = '\0';
    return c;
}

cog_gfx_shader cog_gfx_shader_create(cog_resource res, const char *wgsl, const char *const *defines,
                                     uint32_t define_count) {
    static const char call[] = "cog_gfx_shader_create";
    if (!wgsl) {
        cog_fail_at_call(call, "wgsl is NULL");
        return (cog_gfx_shader){};
    }
    if (define_count && !defines) {
        cog_fail_at_call(call, "defines is NULL with a count of %u", define_count);
        return (cog_gfx_shader){};
    }
    for (uint32_t i = 0; i < define_count; i++)
        if (!defines[i]) {
            cog_fail_at_call(call, "defines[%u] is NULL", i);
            return (cog_gfx_shader){};
        }
    size_t size = strlen(wgsl);
    shader *s = cog_alloc_zero(sizeof *s);
    s->holds = 2;
    s->arena = cog_arena_create(size + 1024);
    s->source = (cog_bytes){copy(s->arena, wgsl, size), size};
    s->defines = cog_arena_alloc_zero(s->arena, (define_count + 1) * sizeof *s->defines, alignof(const char *));
    s->define_count = define_count;
    for (uint32_t i = 0; i < define_count; i++) s->defines[i] = copy(s->arena, defines[i], strlen(defines[i]));
    // Refused or dropped, s was destroyed, and the work only lets go of it. Once queued, s may be gone.
    uint64_t handle = cog_resource_put(res, &shader_type, s, COG_RESOURCE_PENDING, call);
    s->handle = handle;
    cog_loop_queue(compile, &s, sizeof s);
    return (cog_gfx_shader){handle};
}

cog_resource_state cog_gfx_shader_get_state(cog_gfx_shader shader) {
    cog_resource_state state;
    cog_resource_object(shader.id, &shader_type, "cog_gfx_shader_get_state", &state, nullptr);
    return state;
}

void cog_gfx_shader_destroy(cog_gfx_shader shader) {
    cog_resource_destroy(shader.id, &shader_type, "cog_gfx_shader_destroy");
}

// The shader handle holds once it is ready, NULL before, with its state in *state.
static struct shader *ready(cog_gfx_shader shader, const char *call, cog_resource_state *state) {
    struct shader *s = cog_resource_object(shader.id, &shader_type, call, state, nullptr);
    return *state == COG_RESOURCE_READY ? s : nullptr;
}

const cog_wgsl_reflection *cog_gfx_shader_reflection(cog_gfx_shader shader) {
    cog_resource_state state;
    struct shader *s = ready(shader, "cog_gfx_shader_reflection", &state);
    return s ? s->reflection : nullptr;
}

const cog_gfx_shader_gpu *cog_gfx_shader_get_gpu(cog_gfx_shader shader) {
    cog_resource_state state;
    struct shader *s = ready(shader, "cog_gfx_shader_get_gpu", &state);
    return s ? s->gpu : nullptr;
}

cog_resource_state cog_gfx_shader_use(cog_gfx_shader shader, const char *call, const cog_wgsl_reflection **reflection,
                                      const cog_gfx_shader_gpu **gpu) {
    cog_resource_state state;
    struct shader *s = ready(shader, call, &state);
    *reflection = s ? s->reflection : nullptr;
    *gpu = s ? s->gpu : nullptr;
    return state;
}
