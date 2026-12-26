// The glyph quads of a scene's texts (scene.h; architecture.md, Scene, Text), all in one vertex buffer, each text's a
// run of its own, drawn over one index buffer whose indices never change, so a text laid out again makes no buffer.
//
// An update writes them into a copy in memory, marking what it wrote, and the frame's first draw writes what is marked
// into the GPU's: runs near one another in one write, what lies between them written again as it is, since on the web
// a write costs the browser's answers to its error scopes, far more than its bytes. Outgrown, or lost with the device,
// the GPU's buffers are made again and written whole.
//
// No update runs while a frame renders, so the two take no lock.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "core/api.h"

#include <stdlib.h>
#include <string.h>

// The runs marked at once, more joined into one.
constexpr uint32_t most_marked = 256;

// The most quads between two marked runs that one write takes with them, 64 KB: about what the web copies in the time a
// write of its own costs.
constexpr uint32_t most_between = 64 * 1024 / sizeof(scene_glyph_quad);

struct scene_glyphs {
    scene_runs runs;
    scene_glyph_quad *quads; // the copy in memory
    uint32_t capacity;       // the quads it has room for
    cog_gfx_buffer vertices, indices; // 0 until the first sync, and after a device loss
    uint32_t buffered; // the quads they have room for
    scene_run marked[most_marked]; // written since the last sync
    uint32_t marked_count;
};

static uint64_t uploads;

uint64_t scene_glyph_uploads(void) {
    return uploads;
}

scene_glyphs *scene_glyphs_make(void) {
    return core_api->alloc_zero(sizeof(scene_glyphs));
}

void scene_glyphs_lose(scene_glyphs *glyphs) {
    gfx_api->buffer_destroy(glyphs->vertices);
    gfx_api->buffer_destroy(glyphs->indices);
    glyphs->vertices = glyphs->indices = (cog_gfx_buffer){};
}

void scene_glyphs_free(scene_glyphs *glyphs) {
    scene_glyphs_lose(glyphs);
    scene_runs_free(&glyphs->runs);
    core_api->free(glyphs->quads);
    core_api->free(glyphs);
}

scene_glyph_quad *scene_glyphs_reserve(scene_glyphs *glyphs, scene_run *run, uint32_t count) {
    bool wasteful = run->count > 64 && count < run->count / 4;
    if (run->count < count || wasteful) {
        // A text that has grown once has room to grow again.
        uint32_t room = run->count && !wasteful ? count + count / 4 : count;
        scene_glyphs_give_back(glyphs, run);
        run->count = (room + 7) / 8 * 8;
        run->start = scene_runs_take(&glyphs->runs, run->count);
        if (glyphs->runs.end > glyphs->capacity) {
            uint32_t capacity = glyphs->capacity ? glyphs->capacity : 256;
            while (capacity < glyphs->runs.end) capacity *= 2;
            glyphs->quads = core_api->realloc(glyphs->quads, capacity * sizeof *glyphs->quads);
            memset(glyphs->quads + glyphs->capacity, 0, (capacity - glyphs->capacity) * sizeof *glyphs->quads);
            glyphs->capacity = capacity;
        }
    }
    return glyphs->quads + run->start;
}

void scene_glyphs_give_back(scene_glyphs *glyphs, scene_run *run) {
    if (run->count) scene_runs_give_back(&glyphs->runs, run->start, run->count);
    *run = (scene_run){};
}

void scene_glyphs_mark(scene_glyphs *glyphs, uint32_t start, uint32_t count) {
    if (glyphs->marked_count == most_marked) {
        // Marked by updates no frame drew, or by very many texts: all of it from the first to the last.
        uint32_t first = UINT32_MAX, end = 0;
        for (uint32_t i = 0; i < most_marked; i++) {
            const scene_run *r = &glyphs->marked[i];
            if (r->start < first) first = r->start;
            if (r->start + r->count > end) end = r->start + r->count;
        }
        glyphs->marked[0] = (scene_run){first, end - first};
        glyphs->marked_count = 1;
    }
    glyphs->marked[glyphs->marked_count++] = (scene_run){start, count};
}

static int by_start(const void *a_, const void *b_) {
    const scene_run *a = a_, *b = b_;
    return a->start < b->start ? -1 : a->start > b->start;
}

static void write(const scene_glyphs *glyphs, uint32_t start, uint32_t end) {
    gfx_api->buffer_update(glyphs->vertices, (uint64_t)start * sizeof *glyphs->quads,
                           (cog_bytes){glyphs->quads + start, (size_t)(end - start) * sizeof *glyphs->quads});
    uploads++;
}

// Makes the GPU's buffers, of room for the copy in memory, and writes them whole.
static void make_buffers(scene_glyphs *glyphs) {
    scene_glyphs_lose(glyphs);
    glyphs->buffered = glyphs->capacity;
    glyphs->vertices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                              (cog_bytes){nullptr, glyphs->capacity * sizeof *glyphs->quads});
    size_t size = (size_t)glyphs->capacity * 6 * sizeof(uint32_t);
    uint32_t *indices = core_api->alloc(size);
    static const uint8_t corners[] = {0, 1, 2, 0, 2, 3};
    for (uint32_t i = 0; i < glyphs->capacity * 6; i++) indices[i] = i / 6 * 4 + corners[i % 6];
    glyphs->indices = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_INDEX,
                                             (cog_bytes){indices, size});
    core_api->free(indices);
    write(glyphs, 0, glyphs->runs.end);
}

bool scene_glyphs_sync(scene_glyphs *glyphs) {
    if (!glyphs->marked_count) return false;
    uint32_t count = glyphs->marked_count;
    glyphs->marked_count = 0;
    if (!glyphs->vertices.id || glyphs->buffered < glyphs->capacity) {
        make_buffers(glyphs);
        return true;
    }
    scene_run *marked = glyphs->marked;
    qsort(marked, count, sizeof *marked, by_start);
    uint32_t start = marked[0].start, end = start + marked[0].count;
    for (uint32_t i = 1; i < count; i++) {
        if (marked[i].start > end + most_between) {
            write(glyphs, start, end);
            start = marked[i].start;
            end = start;
        }
        if (marked[i].start + marked[i].count > end) end = marked[i].start + marked[i].count;
    }
    write(glyphs, start, end);
    return false;
}

scene_mesh_part scene_glyphs_part(const scene_glyphs *glyphs, uint32_t start, uint32_t count) {
    return (scene_mesh_part){
        .vertices = glyphs->vertices,
        .indices = glyphs->indices,
        .first_index = start * 6,
        .index_count = count * 6,
    };
}
