// Debug shapes (api.md, scene; architecture.md, Scene, Debug drawing): lines, wireframe boxes and wireframe spheres,
// added from any thread, each made of lines as it is added and kept in one list under one lock, each line with its
// scene, the debug clock's time it was added at and the seconds it stays.
//
// The debug clock advances by one update's step as each update starts, which drops the lines whose seconds have
// passed by then, those of 0 seconds all, and those whose scene is gone: so the renders between two updates draw the
// same lines, and of several updates before a render, only the last one's lines remain. With no lines, nothing is
// locked and the clock stands still, since only the time between a line's add and the updates after it counts.
//
// A scene's lines become one vertex buffer, made again only once the lines have changed, drawn by each view whose
// layers share a bit with the scene's debug layers with "cog:shaders/debug", twice: faint where the depth test finds
// them hidden, then where it finds them in front. Neither writes depth, so the shapes never hide each other or what is
// drawn after.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// A line's end, as cog:shaders/debug reads it.
typedef struct vertex {
    cog_vec3 position;
    cog_color color;
} vertex;

static_assert(sizeof(vertex) == 16);

typedef struct line {
    cog_scene scene;
    double added; // on the debug clock
    float seconds;
    vertex ends[2];
} line;

// count and version are written under the lock and read without it, so that no lines cost no lock.
static struct {
    cog_mutex lock;
    double clock;
    line *lines;
    uint32_t count, capacity;
    uint64_t version; // grows with each change to the lines
} shapes;

// Publishes count lines as the list's, under the lock.
static void changed(uint32_t count) {
    __atomic_store_n(&shapes.count, count, __ATOMIC_RELEASE);
    __atomic_store_n(&shapes.version, shapes.version + 1, __ATOMIC_RELEASE);
}

static uint64_t draws;

uint64_t cog_scene_debug_draws(void) {
    return draws;
}

// Adding.

// Whether shapes can be added to scene for seconds: false for scene 0 silently, and for a stale scene or seconds not
// a finite number at least 0, failing call.
static bool addable(cog_scene scene, float seconds, const char *call) {
    if (!cog_scene_is_live(scene, call)) return false;
    if (isfinite(seconds) && seconds >= 0) return true;
    cog_fail_at_call(call, "seconds is %g, not a finite number at least 0", (double)seconds);
    return false;
}

// Adds count lines, from pairs of points, to scene in color, for seconds.
static void add(cog_scene scene, const cog_vec3 *points, uint32_t count, cog_color color, float seconds) {
    cog_mutex_lock(&shapes.lock);
    if (shapes.count + count > shapes.capacity) {
        while (shapes.count + count > shapes.capacity) shapes.capacity = shapes.capacity ? shapes.capacity * 2 : 256;
        shapes.lines = cog_realloc(shapes.lines, shapes.capacity * sizeof *shapes.lines);
    }
    for (uint32_t i = 0; i < count; i++)
        shapes.lines[shapes.count + i] = (line){
            scene, shapes.clock, seconds, {{points[i * 2], color}, {points[i * 2 + 1], color}}};
    changed(shapes.count + count);
    cog_mutex_unlock(&shapes.lock);
}

void cog_scene_debug_line(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds) {
    if (!addable(scene, seconds, __func__)) return;
    add(scene, (cog_vec3[]){from, to}, 1, color, seconds);
}

void cog_scene_debug_box(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds) {
    if (!addable(scene, seconds, __func__)) return;
    // Corner i takes max along each axis whose bit is set in i: x for 1, y for 2, z for 4.
    cog_vec3 corners[8];
    for (int i = 0; i < 8; i++) {
        cog_vec3 c = {i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z};
        corners[i] = cog_mat4_transform_point(transform, c);
    }
    // Each edge joins a corner to the one differing in one axis's bit, set in neither.
    cog_vec3 points[24];
    uint32_t n = 0;
    for (int i = 0; i < 8; i++)
        for (int axis = 1; axis < 8; axis <<= 1)
            if (!(i & axis)) {
                points[n++] = corners[i];
                points[n++] = corners[i | axis];
            }
    add(scene, points, 12, color, seconds);
}

// The segments of each of a sphere's three circles.
constexpr uint32_t sphere_segments = 32;

void cog_scene_debug_sphere(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds) {
    if (!addable(scene, seconds, __func__)) return;
    if (!isfinite(radius) || radius < 0) {
        cog_fail_at_call(__func__, "radius is %g, not a finite number at least 0", (double)radius);
        return;
    }
    // The circle's points, the last back at the first.
    float cos_sin[sphere_segments + 1][2];
    for (uint32_t i = 0; i <= sphere_segments; i++) {
        float angle = 2 * 3.14159265358979323846f * (float)(i % sphere_segments) / sphere_segments;
        cos_sin[i][0] = radius * cosf(angle);
        cos_sin[i][1] = radius * sinf(angle);
    }
    // A circle around each axis: in the YZ, XZ and XY planes.
    cog_vec3 points[3 * sphere_segments * 2];
    uint32_t n = 0;
    for (int axis = 0; axis < 3; axis++) {
        for (uint32_t i = 0; i < sphere_segments * 2; i++) {
            const float *cs = cos_sin[(i + 1) / 2];
            float p[3] = {center.x, center.y, center.z};
            p[(axis + 1) % 3] += cs[0];
            p[(axis + 2) % 3] += cs[1];
            points[n++] = (cog_vec3){p[0], p[1], p[2]};
        }
    }
    add(scene, points, 3 * sphere_segments, color, seconds);
}

void cog_scene_set_debug_layers(cog_scene scene, uint32_t layers) {
    cog_scene_debug *d = cog_scene_get_debug(scene, __func__);
    if (d) d->layers = layers;
}

// Each update's start.

void cog_scene_debug_update(double step) {
    if (!__atomic_load_n(&shapes.count, __ATOMIC_ACQUIRE)) return;
    cog_mutex_lock(&shapes.lock);
    shapes.clock += step;
    uint32_t kept = 0;
    // The scene of the line before, and whether it was live, so a run of one scene's lines asks once.
    cog_scene asked = {};
    bool live = false;
    for (uint32_t i = 0; i < shapes.count; i++) {
        const line *l = &shapes.lines[i];
        // In seconds' own precision, so steps summing to a float's seconds reach them whatever the sum's rounding.
        if ((float)(shapes.clock - l->added) >= l->seconds) continue;
        if (l->scene.id != asked.id) live = cog_scene_is_live(asked = l->scene, nullptr);
        if (live) shapes.lines[kept++] = *l;
    }
    if (kept != shapes.count) changed(kept);
    cog_mutex_unlock(&shapes.lock);
}

// Drawing.

void cog_scene_debug_free(cog_scene_debug *debug) {
    if (debug->buffer.id) cog_gfx_buffer_destroy(debug->buffer);
}

// The vertex buffer of scene's lines in d, made again once they have changed since it was made.
static void make_buffer(cog_scene_debug *d, cog_scene scene) {
    if (d->version == __atomic_load_n(&shapes.version, __ATOMIC_ACQUIRE)) return;
    // The GPU object of the one replaced goes once the GPU is done with it.
    if (d->buffer.id) cog_gfx_buffer_destroy(d->buffer);
    d->buffer = (cog_gfx_buffer){};
    d->vertex_count = 0;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    cog_mutex_lock(&shapes.lock);
    d->version = shapes.version;
    vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, vertex, shapes.count * 2);
    for (uint32_t i = 0; i < shapes.count; i++) {
        if (shapes.lines[i].scene.id != scene.id) continue;
        memcpy(vertices + d->vertex_count, shapes.lines[i].ends, sizeof shapes.lines[i].ends);
        d->vertex_count += 2;
    }
    cog_mutex_unlock(&shapes.lock);
    if (d->vertex_count)
        d->buffer = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                          (cog_bytes){vertices, d->vertex_count * sizeof *vertices});
    cog_arena_reset_to(arena, start);
}

const cog_scene_debug *cog_scene_debug_shown(cog_scene scene, uint32_t layers, const char *call) {
    if (!__atomic_load_n(&shapes.count, __ATOMIC_ACQUIRE)) return nullptr;
    cog_scene_debug *d = cog_scene_get_debug(scene, call);
    if (!d || !(d->layers & (layers ? layers : 1))) return nullptr;
    make_buffer(d, scene);
    return d->vertex_count ? d : nullptr;
}

// The pipelines drawing the lines into one set of targets, where they are hidden and where they are not, made the
// first time they are asked for and kept for good, as they are few. The main thread's.
typedef struct pipelines {
    cog_gfx_targets targets;
    cog_gfx_pipeline hidden, shown; // hidden 0 for targets without depth
} pipelines;

static struct {
    pipelines *items;
    uint32_t count, capacity;
} made;

// The pipeline of fragment entry point, testing depth by compare, blending into each of targets' colour targets but
// the integer ones, which take no blending.
static cog_gfx_pipeline make_pipeline(const cog_gfx_targets *targets, const char *fragment, cog_gfx_compare compare) {
    cog_gfx_pipeline_desc desc = {
        .shader = cog_gfx_shader_get("cog:shaders/debug"),
        .vertex = "vs_debug",
        .fragment = fragment,
        .buffers[0] = {.stride = sizeof(vertex),
                       .attributes = {{0, COG_GFX_VERTEX_FLOAT32X3, offsetof(vertex, position)},
                                      {1, COG_GFX_VERTEX_UNORM8X4, offsetof(vertex, color)}}},
        .primitive = COG_GFX_LINES,
        .depth = targets->depth,
        .depth_compare = compare,
        .samples = targets->samples,
    };
    for (int i = 0; i < 4; i++) {
        desc.color[i] = targets->color[i];
        bool blends = targets->color[i] != COG_GFX_FORMAT_NONE && targets->color[i] != COG_GFX_FORMAT_R32U;
        desc.blend[i] = blends ? COG_GFX_BLEND_ALPHA : COG_GFX_BLEND_NONE;
    }
    return cog_gfx_pipeline_create(cog_new_resource_id(), &desc);
}

static const pipelines *pipelines_for(const cog_gfx_targets *targets) {
    for (uint32_t i = 0; i < made.count; i++)
        if (!memcmp(&made.items[i].targets, targets, sizeof *targets)) return &made.items[i];
    if (made.count == made.capacity) {
        made.capacity = made.capacity ? made.capacity * 2 : 4;
        made.items = cog_realloc(made.items, made.capacity * sizeof *made.items);
    }
    bool depth = targets->depth != COG_GFX_FORMAT_NONE;
    made.items[made.count] = (pipelines){
        .targets = *targets,
        .hidden = depth ? make_pipeline(targets, "fs_hidden", COG_GFX_COMPARE_GREATER) : (cog_gfx_pipeline){},
        .shown = make_pipeline(targets, "fs_debug", depth ? COG_GFX_COMPARE_LESS_EQUAL : COG_GFX_COMPARE_DEFAULT),
    };
    return &made.items[made.count++];
}

void cog_scene_debug_draw(const cog_scene_debug *d, cog_mat4 view_projection) {
    cog_gfx_targets targets = cog_gfx_pass_targets();
    if (targets.depth == COG_GFX_FORMAT_NONE && !cog_gfx_targets_have_color(&targets)) return;
    const pipelines *p = pipelines_for(&targets);
    cog_gfx_set_vertex_buffers(&d->buffer, 1);
    cog_gfx_set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = COG_BYTES(view_projection)});
    if (p->hidden.id) {
        cog_gfx_set_pipeline(p->hidden);
        cog_gfx_draw(0, d->vertex_count, 1);
    }
    cog_gfx_set_pipeline(p->shown);
    cog_gfx_draw(0, d->vertex_count, 1);
    draws++;
}
