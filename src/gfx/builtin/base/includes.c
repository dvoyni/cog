// Shader includes read through the file space (architecture.md, Graphics, Shaders and pipelines; api.md, Shaders and
// Files). One background job item gathers a shader's sources: it scans each as it arrives for its #include lines,
// starts a read for each path not yet asked for, and returns false while any is pending, so it never waits on one.
// Once every source is in, it preprocesses them from memory.
//
// The reading has two owners, the job and whoever started it, and goes when both are done with it. Its lock guards
// its sources and files against a close from another thread, which closes the reads still pending; the item checks
// for a close each time it runs. Preprocessing runs without the lock, since every source is in and copied by then,
// and a close meanwhile only marks the reading, so the result it was making goes with it.

#include "gfx/builtin/base/base.h"
#include "core/api.h"
#include "platform/api.h"

#include <string.h>

constexpr size_t block_size = 4 * 1024;

typedef struct source {
    const char *path;
    cog_file file;        // while its read is pending
    cog_file_state state; // PENDING until read
    cog_bytes text;       // a copy, once READY
    bool scanned;         // its #include lines are asked for
} source;

struct cog_wgsl_reading {
    cog_mutex lock;
    uint32_t owners; // the job and the caller, until each lets go
    bool closed;
    cog_wgsl *result;
    // The job's, copied from the start; the arena holds them and the sources' paths and texts.
    cog_arena *arena;
    const char *id;
    cog_bytes root;
    const char **defines;
    uint32_t define_count;
    cog_wgsl_lookup_fn embedded;
    void *payload;
    bool root_scanned;
    source *sources;
    uint32_t count, capacity;
};

static const char *copy(cog_arena *arena, const char *text, size_t size) {
    char *c = core_api->arena_alloc(arena, size + 1, 1);
    if (size) memcpy(c, text, size);
    c[size] = '\0';
    return c;
}

// Lets go of one owner's hold, freeing the reading with the last.
static void let_go(cog_wgsl_reading *r) {
    core_api->mutex_lock(&r->lock);
    bool last = --r->owners == 0;
    core_api->mutex_unlock(&r->lock);
    if (!last) return;
    cog_wgsl_destroy(r->result);
    core_api->free(r->sources);
    core_api->arena_destroy(r->arena);
    core_api->free(r);
}

// Settles a source whose read is pending, if it has completed: its text copied and its file closed. Under the lock.
static void settle(source *s, cog_arena *arena) {
    cog_file_state state = platform_api->file_poll(s->file);
    if (state == COG_FILE_PENDING) return;
    if (state == COG_FILE_READY) {
        cog_bytes data = platform_api->file_get_data(s->file);
        s->text = (cog_bytes){copy(arena, data.ptr, data.size), data.size};
    }
    platform_api->file_close(s->file);
    s->file = (cog_file){};
    s->state = state;
}

// Asks for a source at path unless one was asked for already: cog: paths from embedded, the rest from the file space.
// Under the lock.
static void ask(void *payload, const char *path) {
    cog_wgsl_reading *r = payload;
    for (uint32_t i = 0; i < r->count; i++)
        if (strcmp(r->sources[i].path, path) == 0) return;
    if (r->count == r->capacity) {
        r->capacity = r->capacity ? r->capacity * 2 : 8;
        r->sources = core_api->realloc(r->sources, r->capacity * sizeof *r->sources);
    }
    source *s = &r->sources[r->count++];
    *s = (source){.path = copy(r->arena, path, strlen(path)), .state = COG_FILE_NOT_FOUND};
    if (strncmp(path, "cog:", 4) == 0) {
        cog_bytes text = {};
        if (r->embedded) s->state = r->embedded(r->payload, path, &text);
        if (s->state == COG_FILE_READY) s->text = (cog_bytes){copy(r->arena, text.ptr, text.size), text.size};
        return;
    }
    // The file space would refuse it at the call, and no file can have it.
    if (path[0] == '/' || strstr(path, "..")) return;
    s->state = COG_FILE_PENDING;
    s->file = platform_api->file_read(s->path);
}

// Serves the sources gathered to the preprocessor.
static cog_file_state serve(void *payload, const char *path, cog_bytes *text) {
    cog_wgsl_reading *r = payload;
    for (uint32_t i = 0; i < r->count; i++)
        if (strcmp(r->sources[i].path, path) == 0) {
            *text = r->sources[i].text;
            return r->sources[i].state;
        }
    return COG_FILE_NOT_FOUND;
}

// The job's one item: gathers what has arrived, false while any read is pending, then preprocesses.
static bool gather(void *payload, uint32_t) {
    cog_wgsl_reading *r = payload;
    core_api->mutex_lock(&r->lock);
    if (r->closed) {
        core_api->mutex_unlock(&r->lock);
        let_go(r);
        return true;
    }
    if (!r->root_scanned) {
        r->root_scanned = true;
        cog_wgsl_scan_includes(r->id, true, r->root, ask, r);
    }
    // Scanning adds sources, so this reaches the includes of each source it scans.
    bool pending = false;
    for (uint32_t i = 0; i < r->count; i++) {
        if (r->sources[i].state == COG_FILE_PENDING) settle(&r->sources[i], r->arena);
        source s = r->sources[i];
        pending = pending || s.state == COG_FILE_PENDING;
        if (s.state != COG_FILE_READY || s.scanned) continue;
        r->sources[i].scanned = true;
        cog_wgsl_scan_includes(s.path, false, s.text, ask, r);
    }
    core_api->mutex_unlock(&r->lock);
    if (pending) return false;

    cog_wgsl *w = cog_wgsl_preprocess(r->id, r->root, r->defines, r->define_count, serve, r);
    core_api->mutex_lock(&r->lock);
    r->result = w;
    core_api->mutex_unlock(&r->lock);
    let_go(r);
    return true;
}

cog_wgsl_reading *cog_wgsl_read(const char *id, cog_bytes root_text, const char *const *defines,
                                uint32_t define_count, cog_wgsl_lookup_fn embedded, void *payload) {
    cog_wgsl_reading *r = core_api->alloc_zero(sizeof *r);
    cog_arena *arena = core_api->arena_create(block_size);
    *r = (cog_wgsl_reading){
        .owners = 2,
        .arena = arena,
        .id = id ? copy(arena, id, strlen(id)) : "",
        .root = {copy(arena, root_text.size ? root_text.ptr : "", root_text.size), root_text.size},
        .defines = core_api->arena_alloc_zero(arena, (define_count ? define_count : 1) * sizeof(const char *),
                                        alignof(const char *)),
        .define_count = define_count,
        .embedded = embedded,
        .payload = payload,
    };
    for (uint32_t i = 0; i < define_count; i++)
        r->defines[i] = defines[i] ? copy(arena, defines[i], strlen(defines[i])) : nullptr;
    core_api->job_release(core_api->job_run(gather, r, 1, COG_JOB_BACKGROUND));
    return r;
}

const cog_wgsl *cog_wgsl_reading_poll(cog_wgsl_reading *reading) {
    core_api->mutex_lock(&reading->lock);
    const cog_wgsl *result = reading->result;
    core_api->mutex_unlock(&reading->lock);
    return result;
}

void cog_wgsl_reading_close(cog_wgsl_reading *reading) {
    if (!reading) return;
    core_api->mutex_lock(&reading->lock);
    reading->closed = true;
    for (uint32_t i = 0; i < reading->count; i++)
        if (reading->sources[i].state == COG_FILE_PENDING) platform_api->file_close(reading->sources[i].file);
    core_api->mutex_unlock(&reading->lock);
    let_go(reading);
}
