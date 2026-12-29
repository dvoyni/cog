// Shaders (api.md, Shaders; architecture.md, Graphics, Shaders and pipelines): a resource whose source and defines
// are checked and copied at its create, from any thread, and preprocessed in the background by cog_wgsl_read, which
// reads its includes through the file space; then, on the main thread at step 2 of the first frame finding it
// preprocessed and a device, reflected and compiled. Includes starting with cog: are the sources registered with
// cog_gfx_embed_wgsl. Once compiled, a shader keeps its reflection and its GPU objects, and, where its reflection has
// flags, its reading, whose sources its variants share. Its errors name the file and line they point to, mapped back
// from the module's lines by the preprocessor's line map.
//
// A shader has two holds, each let go on the main thread: its queued work's, and its resource's, which its type's
// destroy lets go by queueing the release after the work. So the work never runs on a freed shader, and GPU objects
// are only ever released on the main thread. The reading is the work's: it is closed once the shader has compiled,
// failed or been destroyed, closing the reads still pending, and one kept as the shader goes. A compiled shader is
// listed for a device loss, which releases its GPU objects and marks it lost: its id's reload, or the game's create,
// puts a new shader in its place.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <stdatomic.h>
#include <string.h>

typedef struct shader {
    uint64_t handle;
    uint32_t holds;            // the main thread's
    bool destroyed;            // set by its type's destroy, from any thread
    cog_wgsl_reading *reading; // the work's, until it ends, then kept only by a shader whose reflection has flags; NULL
                               // for one refused or dropped at its create
    cog_wgsl_reflection *reflection;
    cog_gfx_shader_gpu *gpu;
    cog_gfx_made made; // listed while gpu is made
} shader;

// ---- embedded sources

typedef struct embedded_source {
    const char *path, *text;
} embedded_source;

// The first sources stay in place, so registering them allocates nothing; their lock is gfx's own, so registering them
// calls no core.
constexpr uint32_t first_sources = 16;
static embedded_source first[first_sources];

static struct {
    atomic_flag lock;
    embedded_source *sources;
    uint32_t count, capacity;
} embedded = {.lock = ATOMIC_FLAG_INIT, .sources = first, .capacity = first_sources};

static void lock_embedded(void) {
    while (atomic_flag_test_and_set_explicit(&embedded.lock, memory_order_acquire)) {}
}

static void unlock_embedded(void) {
    atomic_flag_clear_explicit(&embedded.lock, memory_order_release);
}

void cog_gfx_embed_wgsl(const char *path, const char *text) {
    lock_embedded();
    uint32_t i = 0;
    while (i < embedded.count && strcmp(embedded.sources[i].path, path) != 0) i++;
    if (i == embedded.count) {
        if (embedded.count == embedded.capacity) {
            embedded.capacity *= 2;
            embedded_source *more = core_api->alloc(embedded.capacity * sizeof *more);
            memcpy(more, embedded.sources, embedded.count * sizeof *more);
            if (embedded.sources != first) core_api->free(embedded.sources);
            embedded.sources = more;
        }
        embedded.count++;
    }
    embedded.sources[i] = (embedded_source){path, text};
    unlock_embedded();
}

// cog_wgsl_read's lookup of cog: paths: the sources registered.
static cog_file_state find_embedded(void *, const char *path, cog_bytes *text) {
    cog_file_state state = COG_FILE_NOT_FOUND;
    lock_embedded();
    for (uint32_t i = 0; i < embedded.count; i++)
        if (strcmp(embedded.sources[i].path, path) == 0) {
            *text = (cog_bytes){embedded.sources[i].text, strlen(embedded.sources[i].text)};
            state = COG_FILE_READY;
            break;
        }
    unlock_embedded();
    return state;
}

// ---- the resource

static void let_go(shader *s) {
    if (--s->holds) return;
    cog_gfx_made_remove(&s->made);
    cog_gfx_hooks.shader_release(s->gpu);
    cog_wgsl_reflection_destroy(s->reflection);
    cog_wgsl_reading_close(s->reading);
    core_api->free(s);
}

static void let_go_queued(void *data) {
    let_go(*(shader **)data);
}

static void destroy(void *object) {
    shader *s = object;
    __atomic_store_n(&s->destroyed, true, __ATOMIC_RELEASE);
    platform_api->loop_queue(let_go_queued, &s, sizeof s);
}

const cog_resource_type cog_gfx_shader_resource = {.name = "shader", .destroy = destroy};

// Fails s at the module's line of w, from 1, and its column, 0 for none: at the file and line the line map gives, as
// "<place>: why", or with no place for line 0.
static void fail_at(shader *s, const cog_wgsl *w, uint32_t line, uint32_t column, const char *why) {
    if (line == 0 || line > w->line_count) {
        core_api->resource_failed(s->handle, s, "%s", why);
        return;
    }
    char place[512];
    cog_wgsl_place(w->lines[line - 1], column, place, sizeof place);
    core_api->resource_failed(s->handle, s, "%s: %s", place, why);
}

// A device loss's release: s's GPU objects, its reflection kept, and it lost.
static bool release_gpu(void *object) {
    shader *s = object;
    cog_gfx_hooks.shader_release(s->gpu);
    s->gpu = nullptr;
    return true;
}

// Gives reflection the flags of w, which the preprocessed text no longer shows.
static void copy_flags(cog_wgsl_reflection *reflection, const cog_wgsl *w) {
    if (!w->flag_count) return;
    cog_wgsl_flag *flags =
        core_api->arena_alloc(reflection->arena, w->flag_count * sizeof *flags, alignof(cog_wgsl_flag));
    for (uint32_t i = 0; i < w->flag_count; i++) {
        size_t size = strlen(w->flags[i].name) + 1;
        flags[i] = (cog_wgsl_flag){memcpy(core_api->arena_alloc(reflection->arena, size, 1), w->flags[i].name, size),
                                   w->flags[i].has_value};
    }
    reflection->flags = flags;
    reflection->flag_count = w->flag_count;
}

// Reflects s's preprocessed module w, false once s has failed in preprocessing or reflecting.
static bool prepare(shader *s, const cog_wgsl *w) {
    if (w->error) {
        core_api->resource_failed(s->handle, s, "%s", w->error);
        return false;
    }
    if (!s->reflection) {
        s->reflection = cog_wgsl_reflect((cog_bytes){w->text, w->size});
        copy_flags(s->reflection, w);
    }
    if (!s->reflection->error) return true;
    fail_at(s, w, s->reflection->error_line, 0, s->reflection->error);
    return false;
}

// The queued work: once s is preprocessed, reflects and compiles it, keeping its sources if they test a flag; until
// then, while there is no device, and while the device has yet to answer whether it compiled, it queues itself again
// for the next frame.
static void compile(void *data) {
    shader *s = *(shader **)data;
    bool kept = false;
    if (!__atomic_load_n(&s->destroyed, __ATOMIC_ACQUIRE) && s->reading) {
        const cog_wgsl *w = cog_wgsl_reading_poll(s->reading);
        if (!w) {
            platform_api->loop_queue(compile, &s, sizeof s);
            return;
        }
        if (prepare(s, w)) {
            cog_gfx_refusal refusal;
            switch (cog_gfx_hooks.shader_compile((cog_bytes){w->text, w->size}, s->reflection, &s->gpu, &refusal)) {
            case COG_GFX_NO_DEVICE:
            case COG_GFX_ANSWER_AWAITED: platform_api->loop_queue(compile, &s, sizeof s); return;
            case COG_GFX_COMPILED:
                cog_gfx_made_add(&s->made, s->handle, s, release_gpu);
                kept = s->reflection->flag_count > 0;
                core_api->resource_ready(s->handle, s);
                break;
            case COG_GFX_COMPILE_FAILED: fail_at(s, w, refusal.line, refusal.column, refusal.why); break;
            }
        }
    }
    if (kept) {
        cog_wgsl_reading_drop_result(s->reading);
    } else {
        cog_wgsl_reading_close(s->reading);
        s->reading = nullptr;
    }
    let_go(s);
}

// Fails call for a define that is malformed: an empty name or value, or a newline, which would split its line.
static bool check_define(const char *call, uint32_t i, const char *define) {
    const char *equals = strchr(define, '=');
    if (define[0] == '=' || !define[0]) {
        core_api->fail_at_call(call, "defines[%u] \"%s\" has an empty name", i, define);
        return false;
    }
    if (strpbrk(define, "\r\n")) {
        core_api->fail_at_call(call, "defines[%u] contains a newline", i);
        return false;
    }
    if (equals && !equals[1]) {
        core_api->fail_at_call(call, "defines[%u] \"%s\" has an empty value", i, define);
        return false;
    }
    return true;
}

static bool check_defines(const char *call, const char *const *defines, uint32_t define_count) {
    if (define_count && !defines) {
        core_api->fail_at_call(call, "defines is NULL with a count of %u", define_count);
        return false;
    }
    for (uint32_t i = 0; i < define_count; i++) {
        if (!defines[i]) {
            core_api->fail_at_call(call, "defines[%u] is NULL", i);
            return false;
        }
        if (!check_define(call, i, defines[i])) return false;
    }
    return true;
}

// Puts a shader into res and queues its work: of wgsl, or, where that is NULL, of base's sources.
static cog_gfx_shader put_shader(const char *call, cog_resource res, const char *wgsl, cog_wgsl_reading *base,
                                 const char *const *defines, uint32_t define_count) {
    shader *s = core_api->alloc_zero(sizeof *s);
    s->holds = 2;
    // Refused or dropped, s was destroyed, and the work only lets go of it. Destroyed after, the work closes the
    // reading.
    uint64_t handle = core_api->resource_put(res, &cog_gfx_shader_resource, s, COG_RESOURCE_PENDING, call);
    s->handle = handle;
    if (handle && !__atomic_load_n(&s->destroyed, __ATOMIC_ACQUIRE))
        s->reading = wgsl ? cog_wgsl_read(core_api->resource_id_of(handle), (cog_bytes){wgsl, strlen(wgsl)}, defines,
                                          define_count, find_embedded, nullptr)
                          : cog_wgsl_read_variant(base, defines, define_count);
    platform_api->loop_queue(compile, &s, sizeof s);
    return (cog_gfx_shader){handle};
}

cog_gfx_shader gfx_shader_create(cog_resource res, const char *wgsl, const char *const *defines,
                                 uint32_t define_count) {
    static const char call[] = "gfx_api->shader_create";
    if (!wgsl) {
        core_api->fail_at_call(call, "wgsl is NULL");
        return (cog_gfx_shader){};
    }
    if (!check_defines(call, defines, define_count)) return (cog_gfx_shader){};
    return put_shader(call, res, wgsl, nullptr, defines, define_count);
}

cog_gfx_shader gfx_shader_create_variant(cog_resource res, cog_gfx_shader shader, const char *const *defines,
                                         uint32_t define_count) {
    static const char call[] = "gfx_api->shader_create_variant";
    if (!shader.id) {
        core_api->fail_at_call(call, "shader is 0");
        return (cog_gfx_shader){};
    }
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    struct shader *s = core_api->resource_object_why(shader.id, &cog_gfx_shader_resource, call, &state, why);
    if (state != COG_RESOURCE_READY) {
        // One stale, or that is no shader, has failed call already.
        if (state == COG_RESOURCE_PENDING) core_api->fail_at_call(call, "shader is not ready");
        else if (*why) core_api->fail_at_call(call, "%s", why);
        return (cog_gfx_shader){};
    }
    if (!s->reflection->flag_count) {
        core_api->fail_at_call(call, "shader's source tests no flag, so it is not kept");
        return (cog_gfx_shader){};
    }
    if (!check_defines(call, defines, define_count)) return (cog_gfx_shader){};
    return put_shader(call, res, nullptr, s->reading, defines, define_count);
}

cog_gfx_shader gfx_shader_get(const char *id) {
    return (cog_gfx_shader){core_api->resource_get(id, &cog_gfx_shader_resource, "gfx_api->shader_get", nullptr).id};
}

cog_resource_state gfx_shader_get_state(cog_gfx_shader shader) {
    cog_resource_state state;
    core_api->resource_object(shader.id, &cog_gfx_shader_resource, "gfx_api->shader_get_state", &state, nullptr);
    return state;
}

void gfx_shader_destroy(cog_gfx_shader shader) {
    core_api->resource_destroy(shader.id, &cog_gfx_shader_resource, "gfx_api->shader_destroy");
}

// The shader handle holds once it is ready, NULL before, with its state in *state.
static struct shader *ready(cog_gfx_shader shader, const char *call, cog_resource_state *state) {
    struct shader *s = core_api->resource_object(shader.id, &cog_gfx_shader_resource, call, state, nullptr);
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
