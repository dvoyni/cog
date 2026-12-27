// Debug shapes (api.md, scene; architecture.md, Scene, Debug drawing): lines, wireframe boxes and wireframe spheres,
// added from any thread, each made of lines as it is added and kept in one list under one lock, each line with its
// scene, the debug clock's time it was added at and the seconds it stays; and texts, in the world or as overlays, kept
// the same way in a list of their own, each with a copy of its characters.
//
// The debug clock advances by one update's step as each update starts, which drops the shapes whose seconds have
// passed by then, those of 0 seconds all, and those whose scene is gone: so the renders between two updates draw the
// same shapes, and of several updates before a render, only the last one's shapes remain. With no shapes, nothing is
// locked and the clock stands still, since only the time between a shape's add and the updates after it counts.
//
// A scene's lines become one vertex buffer, made again only once the lines have changed, drawn by each view whose
// layers share a bit with the scene's debug layers with "cog:shaders/debug", twice: faint where the depth test finds
// them hidden, then where it finds them in front. Neither writes depth, so the shapes never hide each other or what is
// drawn after.
//
// A scene's texts become another, of glyph quads laid out by "cog:fonts/default" at 16 pixels per em times the
// window's scale, each text's block from its top left, made again once the texts or the scale have changed, and at
// each draw while the font or a glyph is not ready, those glyphs left out until they are. Each corner holds its anchor,
// the text's world position or target pixel, and its place from it in target pixels, so text in the world keeps its
// size near and far. "cog:shaders/debug"'s variant made with TEXT draws them after the lines: the world's texts as
// lines are, depth-tested at their anchors, then the overlays over everything.
//
// A device loss takes the buffers and the pipelines: each is made again on the new device as it is first drawn after.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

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

// A text, its characters copied and the list's, and its anchor: a world position, or a target pixel in x and y.
typedef struct text {
    cog_scene scene;
    double added; // on the debug clock
    float seconds;
    bool overlay;
    cog_vec3 anchor;
    cog_color color;
    char *chars;
} text;

// The counts and versions are written under the lock and read without it, so that no shapes cost no lock.
static struct {
    cog_mutex lock;
    double clock;
    line *lines;
    uint32_t count, capacity;
    uint64_t version; // grows with each change to the lines
    text *texts;
    uint32_t text_count, text_capacity;
    uint64_t text_version; // grows with each change to the texts
} shapes;

// Publishes count lines as the list's, under the lock.
static void changed(uint32_t count) {
    __atomic_store_n(&shapes.count, count, __ATOMIC_RELEASE);
    __atomic_store_n(&shapes.version, shapes.version + 1, __ATOMIC_RELEASE);
}

// Publishes count texts as the list's, under the lock.
static void texts_changed(uint32_t count) {
    __atomic_store_n(&shapes.text_count, count, __ATOMIC_RELEASE);
    __atomic_store_n(&shapes.text_version, shapes.text_version + 1, __ATOMIC_RELEASE);
}

// Whether there are any shapes, without the lock.
static bool any_shapes(void) {
    return __atomic_load_n(&shapes.count, __ATOMIC_ACQUIRE) || __atomic_load_n(&shapes.text_count, __ATOMIC_ACQUIRE);
}

static uint64_t draws;

uint64_t scene_debug_draws(void) {
    return draws;
}

// Adding.

// Whether shapes can be added to scene for seconds: false for scene 0 silently, and for a stale scene or seconds not
// a finite number at least 0, failing call.
static bool addable(cog_scene scene, float seconds, const char *call) {
    if (!scene_is_live(scene, call)) return false;
    if (isfinite(seconds) && seconds >= 0) return true;
    core_api->fail_at_call(call, "seconds is %g, not a finite number at least 0", (double)seconds);
    return false;
}

// Adds count lines, from pairs of points, to scene in color, for seconds.
static void add(cog_scene scene, const cog_vec3 *points, uint32_t count, cog_color color, float seconds) {
    core_api->mutex_lock(&shapes.lock);
    if (shapes.count + count > shapes.capacity) {
        while (shapes.count + count > shapes.capacity) shapes.capacity = shapes.capacity ? shapes.capacity * 2 : 256;
        shapes.lines = core_api->realloc(shapes.lines, shapes.capacity * sizeof *shapes.lines);
    }
    for (uint32_t i = 0; i < count; i++)
        shapes.lines[shapes.count + i] = (line){
            scene, shapes.clock, seconds, {{points[i * 2], color}, {points[i * 2 + 1], color}}};
    changed(shapes.count + count);
    core_api->mutex_unlock(&shapes.lock);
}

void scene_debug_line(cog_scene scene, cog_vec3 from, cog_vec3 to, cog_color color, float seconds) {
    if (!addable(scene, seconds, "scene_api->debug_line")) return;
    add(scene, (cog_vec3[]){from, to}, 1, color, seconds);
}

void scene_debug_box(cog_scene scene, cog_box box, cog_mat4 transform, cog_color color, float seconds) {
    if (!addable(scene, seconds, "scene_api->debug_box")) return;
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

void scene_debug_sphere(cog_scene scene, cog_vec3 center, float radius, cog_color color, float seconds) {
    if (!addable(scene, seconds, "scene_api->debug_sphere")) return;
    if (!isfinite(radius) || radius < 0) {
        core_api->fail_at_call("scene_api->debug_sphere", "radius is %g, not a finite number at least 0", (double)radius);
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

// Adds text, copied, anchored at anchor, to scene in color for seconds, an overlay or in the world, failing call where
// it is refused.
static void add_text(cog_scene scene, bool overlay, cog_vec3 anchor, const char *chars, cog_color color, float seconds,
                     const char *call) {
    if (!addable(scene, seconds, call)) return;
    if (!chars) {
        core_api->fail_at_call(call, "text is NULL");
        return;
    }
    if (!chars[0]) return;
    size_t size = strlen(chars) + 1;
    char *copy = memcpy(core_api->alloc(size), chars, size);
    core_api->mutex_lock(&shapes.lock);
    if (shapes.text_count == shapes.text_capacity) {
        shapes.text_capacity = shapes.text_capacity ? shapes.text_capacity * 2 : 16;
        shapes.texts = core_api->realloc(shapes.texts, shapes.text_capacity * sizeof *shapes.texts);
    }
    shapes.texts[shapes.text_count] = (text){scene, shapes.clock, seconds, overlay, anchor, color, copy};
    texts_changed(shapes.text_count + 1);
    core_api->mutex_unlock(&shapes.lock);
}

void scene_debug_text(cog_scene scene, cog_vec3 position, const char *text, cog_color color, float seconds) {
    add_text(scene, false, position, text, color, seconds, "scene_api->debug_text");
}

void scene_debug_text_2d(cog_scene scene, cog_vec2 target_pixel, const char *text, cog_color color,
                             float seconds) {
    add_text(scene, true, (cog_vec3){target_pixel.x, target_pixel.y, 0}, text, color, seconds, "scene_api->debug_text_2d");
}

void scene_set_debug_layers(cog_scene scene, uint32_t layers) {
    scene_debug *d = scene_get_debug(scene, "scene_api->set_debug_layers");
    if (d) d->layers = layers;
}

// Each update's start.

// The scene of the shape asked about before, and whether it was live, so a run of one scene's shapes asks once.
typedef struct liveness {
    cog_scene asked;
    bool live;
} liveness;

// Whether a shape of scene added at added for seconds stays at the debug clock's time now, under the lock.
static bool stays(cog_scene scene, double added, float seconds, liveness *l) {
    // In seconds' own precision, so steps summing to a float's seconds reach them whatever the sum's rounding.
    if ((float)(shapes.clock - added) >= seconds) return false;
    if (scene.id != l->asked.id) l->live = scene_is_live(l->asked = scene, nullptr);
    return l->live;
}

void scene_debug_update(double step) {
    if (!any_shapes()) return;
    core_api->mutex_lock(&shapes.lock);
    shapes.clock += step;
    uint32_t kept = 0;
    liveness l = {};
    for (uint32_t i = 0; i < shapes.count; i++)
        if (stays(shapes.lines[i].scene, shapes.lines[i].added, shapes.lines[i].seconds, &l))
            shapes.lines[kept++] = shapes.lines[i];
    if (kept != shapes.count) changed(kept);
    kept = 0;
    for (uint32_t i = 0; i < shapes.text_count; i++) {
        text *t = &shapes.texts[i];
        if (stays(t->scene, t->added, t->seconds, &l))
            shapes.texts[kept++] = *t;
        else
            core_api->free(t->chars);
    }
    if (kept != shapes.text_count) texts_changed(kept);
    core_api->mutex_unlock(&shapes.lock);
}

// Drawing.

void scene_debug_free(scene_debug *debug) {
    if (debug->buffer.id) gfx_api->buffer_destroy(debug->buffer);
    if (debug->text_buffer.id) gfx_api->buffer_destroy(debug->text_buffer);
}

// The vertex buffer of scene's lines in d, made again once they have changed since it was made.
static void make_buffer(scene_debug *d, cog_scene scene) {
    if (d->version == __atomic_load_n(&shapes.version, __ATOMIC_ACQUIRE)) return;
    // The GPU object of the one replaced goes once the GPU is done with it.
    if (d->buffer.id) gfx_api->buffer_destroy(d->buffer);
    d->buffer = (cog_gfx_buffer){};
    d->vertex_count = 0;
    cog_arena *arena = core_api->get_thread_arena();
    size_t start = core_api->arena_mark(arena);
    core_api->mutex_lock(&shapes.lock);
    d->version = shapes.version;
    vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, vertex, shapes.count * 2);
    for (uint32_t i = 0; i < shapes.count; i++) {
        if (shapes.lines[i].scene.id != scene.id) continue;
        memcpy(vertices + d->vertex_count, shapes.lines[i].ends, sizeof shapes.lines[i].ends);
        d->vertex_count += 2;
    }
    core_api->mutex_unlock(&shapes.lock);
    if (d->vertex_count)
        d->buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                           (cog_bytes){vertices, d->vertex_count * sizeof *vertices});
    core_api->arena_reset_to(arena, start);
}

// A glyph quad's corner, as cog:shaders/debug's variant made with TEXT reads it.
typedef struct glyph_vertex {
    cog_vec3 anchor;
    cog_color color;
    cog_vec2 offset; // from the anchor in target pixels, +Y down
    cog_vec2 uv;
    uint32_t page;
} glyph_vertex;

static_assert(sizeof(glyph_vertex) == 36);

// Debug text's em size in pixels at a window's scale of 1.
constexpr float text_size = 16;

// The default font, which the first ask embeds, and keeps loaded for good. The main thread's.
static cog_gfx_font default_font(void) {
    static cog_gfx_font font;
    if (!font.id) font = gfx_api->font_get("cog:fonts/default");
    return font;
}

// Appends the glyph quads of t's characters laid out by font in style to vertices at *count, those of its glyphs not
// ready left out, setting *waiting where one is still rasterizing.
static void lay_out(const text *t, cog_gfx_font font, const cog_gfx_text_style *style, glyph_vertex *vertices,
                    uint32_t *count, bool *waiting, cog_arena *arena) {
    uint32_t max = (uint32_t)strlen(t->chars);
    cog_gfx_text_glyph *glyphs = COG_ARENA_ALLOC_ARRAY(arena, cog_gfx_text_glyph, max);
    uint32_t laid = gfx_api->font_layout_text(font, t->chars, style, glyphs, max);
    for (uint32_t i = 0; i < laid; i++) {
        if (!glyphs[i].sprite.id) continue;
        cog_gfx_sprite_info info;
        cog_resource_state state = COG_RESOURCE_FAILED;
        bool placed = scene_sprite_get_placement(glyphs[i].sprite, nullptr, &info, &state);
        *waiting |= state == COG_RESOURCE_PENDING;
        if (!placed || state != COG_RESOURCE_READY) continue;
        // The rect's +Y is up, the offsets' and the UV's down.
        cog_rect r = glyphs[i].rect, uv = info.uv;
        float left = r.x, right = r.x + r.w, top = -(r.y + r.h), bottom = -r.y;
        float u0 = uv.x, u1 = uv.x + uv.w, v0 = uv.y, v1 = uv.y + uv.h;
        const float corners[4][4] = {
            {left, top, u0, v0}, {right, top, u1, v0}, {right, bottom, u1, v1}, {left, bottom, u0, v1}};
        static const uint8_t triangles[] = {0, 1, 2, 0, 2, 3};
        for (int j = 0; j < 6; j++) {
            const float *c = corners[triangles[j]];
            vertices[(*count)++] = (glyph_vertex){t->anchor, t->color, {c[0], c[1]}, {c[2], c[3]}, info.layer};
        }
    }
}

// The vertex buffer of scene's texts' glyph quads in d, the world's texts' first, made again once they or the window's
// scale have changed since it was made, or while it waited for the font or a glyph.
static void make_text_buffer(scene_debug *d, cog_scene scene) {
    float scale = platform_api->get_window_scale();
    if (!(scale > 0)) scale = 1;
    if (!d->waiting && d->scale == scale && d->text_version == __atomic_load_n(&shapes.text_version, __ATOMIC_ACQUIRE))
        return;
    // The GPU object of the one replaced goes once the GPU is done with it.
    if (d->text_buffer.id) gfx_api->buffer_destroy(d->text_buffer);
    d->text_buffer = (cog_gfx_buffer){};
    d->world_vertices = d->overlay_vertices = 0;
    d->scale = scale;
    d->waiting = false;
    cog_arena *arena = core_api->get_thread_arena();
    size_t start = core_api->arena_mark(arena);
    // Copied out, so layout runs without the lock, and the vertices they can make: 6 for each character. Their
    // characters stay, as only an update frees them, and render never runs during one.
    core_api->mutex_lock(&shapes.lock);
    d->text_version = shapes.text_version;
    text *texts = COG_ARENA_ALLOC_ARRAY(arena, text, shapes.text_count);
    uint32_t count = 0, most = 0;
    for (uint32_t i = 0; i < shapes.text_count; i++) {
        if (shapes.texts[i].scene.id != scene.id) continue;
        texts[count] = shapes.texts[i];
        most += 6 * (uint32_t)strlen(texts[count++].chars);
    }
    core_api->mutex_unlock(&shapes.lock);
    cog_gfx_font font = count ? default_font() : (cog_gfx_font){};
    cog_resource_state state = count ? gfx_api->font_get_state(font) : COG_RESOURCE_FAILED;
    d->waiting = state == COG_RESOURCE_PENDING;
    if (state != COG_RESOURCE_READY) {
        core_api->arena_reset_to(arena, start);
        return;
    }
    // The block's top left at the anchor.
    cog_gfx_text_style style = {.size = text_size * scale, .pivot = {-0.5f, 0.5f}};
    glyph_vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, glyph_vertex, most);
    uint32_t made = 0;
    for (uint32_t i = 0; i < count; i++)
        if (!texts[i].overlay) lay_out(&texts[i], font, &style, vertices, &made, &d->waiting, arena);
    d->world_vertices = made;
    for (uint32_t i = 0; i < count; i++)
        if (texts[i].overlay) lay_out(&texts[i], font, &style, vertices, &made, &d->waiting, arena);
    d->overlay_vertices = made - d->world_vertices;
    if (made)
        d->text_buffer = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_VERTEX,
                                                (cog_bytes){vertices, made * sizeof *vertices});
    core_api->arena_reset_to(arena, start);
}

const scene_debug *scene_debug_shown(cog_scene scene, uint32_t layers, const char *call) {
    if (!any_shapes()) return nullptr;
    scene_debug *d = scene_get_debug(scene, call);
    if (!d || !(d->layers & (layers ? layers : 1))) return nullptr;
    // Buffers made before a device loss went with it: made again as if their shapes had changed.
    if (gfx_api->lost_since(&d->losses)) {
        d->version = UINT64_MAX;
        d->waiting = true;
    }
    make_buffer(d, scene);
    make_text_buffer(d, scene);
    return d->vertex_count || d->world_vertices || d->overlay_vertices ? d : nullptr;
}

// The pipelines drawing the shapes into one set of targets, where they are hidden and where they are not, made the
// first time they are asked for and kept, as they are few, until the device is lost: the lines' first, the texts' once
// there are any. The main thread's.
typedef struct pipelines {
    cog_gfx_targets targets;
    cog_gfx_pipeline hidden, shown;           // hidden 0 for targets without depth
    cog_gfx_pipeline text_hidden, text_shown; // likewise
    cog_gfx_pipeline overlay;
    bool texts_made;
} pipelines;

static struct {
    pipelines *items;
    uint32_t count, capacity;
    uint64_t losses; // the device losses taken when they were last let go
} made;

// What a pipeline draws: lines through "cog:shaders/debug", or glyph quads through its text variant.
typedef struct drawing {
    cog_gfx_shader shader;
    const cog_gfx_vertex_layout *layout;
    cog_gfx_primitive primitive;
} drawing;

// Where a pipeline draws: where the depth test finds its shapes hidden, where it finds them in front, or over
// everything. Without depth, the hidden pipeline is none, and the others draw everywhere.
typedef enum depth_test { HIDDEN, SHOWN, OVER } depth_test;

// The pipeline of what from vertex through fragment entry point, where test lets it draw, blending into each of
// targets' colour targets but the integer ones, which take no blending.
static cog_gfx_pipeline make_pipeline(const cog_gfx_targets *targets, const drawing *what, const char *vertex,
                                      const char *fragment, depth_test test) {
    bool depth = targets->depth != COG_GFX_FORMAT_NONE;
    if (!depth && test == HIDDEN) return (cog_gfx_pipeline){};
    cog_gfx_pipeline_desc desc = {
        .shader = what->shader,
        .vertex = vertex,
        .fragment = fragment,
        .buffers[0] = *what->layout,
        .primitive = what->primitive,
        .depth = targets->depth,
        .depth_compare = !depth          ? COG_GFX_COMPARE_DEFAULT
                         : test == HIDDEN ? COG_GFX_COMPARE_GREATER
                         : test == SHOWN  ? COG_GFX_COMPARE_LESS_EQUAL
                                          : COG_GFX_COMPARE_ALWAYS,
        .samples = targets->samples,
    };
    for (int i = 0; i < 4; i++) {
        desc.color[i] = targets->color[i];
        bool blends = targets->color[i] != COG_GFX_FORMAT_NONE && targets->color[i] != COG_GFX_FORMAT_R32U;
        desc.blend[i] = blends ? COG_GFX_BLEND_ALPHA : COG_GFX_BLEND_NONE;
    }
    return gfx_api->pipeline_create(core_api->new_resource_id(), &desc);
}

static const cog_gfx_vertex_layout line_layout = {
    .stride = sizeof(vertex),
    .attributes = {{0, COG_GFX_VERTEX_FLOAT32X3, offsetof(vertex, position)},
                   {1, COG_GFX_VERTEX_UNORM8X4, offsetof(vertex, color)}},
};

static const cog_gfx_vertex_layout glyph_layout = {
    .stride = sizeof(glyph_vertex),
    .attributes = {{0, COG_GFX_VERTEX_FLOAT32X3, offsetof(glyph_vertex, anchor)},
                   {1, COG_GFX_VERTEX_UNORM8X4, offsetof(glyph_vertex, color)},
                   {2, COG_GFX_VERTEX_FLOAT32X2, offsetof(glyph_vertex, offset)},
                   {3, COG_GFX_VERTEX_FLOAT32X2, offsetof(glyph_vertex, uv)},
                   {4, COG_GFX_VERTEX_UINT32, offsetof(glyph_vertex, page)}},
};

static pipelines *pipelines_for(const cog_gfx_targets *targets) {
    if (gfx_api->lost_since(&made.losses)) {
        for (uint32_t i = 0; i < made.count; i++) {
            const pipelines *p = &made.items[i];
            const cog_gfx_pipeline all[] = {p->hidden, p->shown, p->text_hidden, p->text_shown, p->overlay};
            for (size_t j = 0; j < sizeof all / sizeof *all; j++) gfx_api->pipeline_destroy(all[j]);
        }
        made.count = 0;
    }
    for (uint32_t i = 0; i < made.count; i++)
        if (!memcmp(&made.items[i].targets, targets, sizeof *targets)) return &made.items[i];
    if (made.count == made.capacity) {
        made.capacity = made.capacity ? made.capacity * 2 : 4;
        made.items = core_api->realloc(made.items, made.capacity * sizeof *made.items);
    }
    drawing lines = {gfx_api->shader_get("cog:shaders/debug"), &line_layout, COG_GFX_LINES};
    made.items[made.count] = (pipelines){
        .targets = *targets,
        .hidden = make_pipeline(targets, &lines, "vs_debug", "fs_hidden", HIDDEN),
        .shown = make_pipeline(targets, &lines, "vs_debug", "fs_debug", SHOWN),
    };
    return &made.items[made.count++];
}

// Makes p's text pipelines, if not made yet.
static void make_text_pipelines(pipelines *p) {
    if (p->texts_made) return;
    p->texts_made = true;
    drawing glyphs = {scene_debug_text_shader(), &glyph_layout, COG_GFX_TRIANGLES};
    p->text_hidden = make_pipeline(&p->targets, &glyphs, "vs_text", "fs_text_hidden", HIDDEN);
    p->text_shown = make_pipeline(&p->targets, &glyphs, "vs_text", "fs_text", SHOWN);
    p->overlay = make_pipeline(&p->targets, &glyphs, "vs_overlay", "fs_text", OVER);
}

// cog:shaders/debug's uniform, as WGSL lays it out.
typedef struct gpu_debug {
    cog_mat4 view_projection;
    cog_rect area;
} gpu_debug;

static_assert(sizeof(gpu_debug) == 80);

// Draws count vertices from first with each of the pipelines given, those 0 left out.
static void draw_with(cog_gfx_pipeline hidden, cog_gfx_pipeline shown, uint32_t first, uint32_t count) {
    if (hidden.id) {
        gfx_api->set_pipeline(hidden);
        gfx_api->draw(first, count, 0, 1);
    }
    gfx_api->set_pipeline(shown);
    gfx_api->draw(first, count, 0, 1);
}

void scene_debug_draw(const scene_debug *d, cog_mat4 view_projection, cog_rect area) {
    cog_gfx_targets targets = gfx_api->pass_targets();
    if (targets.depth == COG_GFX_FORMAT_NONE && !scene_targets_have_color(&targets)) return;
    pipelines *p = pipelines_for(&targets);
    gpu_debug uniform = {view_projection, area};
    gfx_api->set_binding((cog_gfx_slot){0, 0}, (cog_gfx_bind){.data = COG_BYTES(uniform)});
    if (d->vertex_count) {
        gfx_api->set_vertex_buffers(&d->buffer, 1);
        draw_with(p->hidden, p->shown, 0, d->vertex_count);
    }
    if (d->world_vertices || d->overlay_vertices) {
        make_text_pipelines(p);
        // Kept for good, as the default font and its atlas are.
        static cog_gfx_texture atlas;
        static cog_gfx_sampler sampler;
        if (!atlas.id) atlas = gfx_api->atlas_get_texture(gfx_api->font_get_atlas(default_font()));
        if (!sampler.id) sampler = gfx_api->sampler_get("cog:samplers/linear_clamp");
        gfx_api->set_vertex_buffers(&d->text_buffer, 1);
        gfx_api->set_binding((cog_gfx_slot){0, 1}, (cog_gfx_bind){.texture = atlas});
        gfx_api->set_binding((cog_gfx_slot){0, 2}, (cog_gfx_bind){.sampler = sampler});
        if (d->world_vertices) draw_with(p->text_hidden, p->text_shown, 0, d->world_vertices);
        if (d->overlay_vertices) draw_with((cog_gfx_pipeline){}, p->overlay, d->world_vertices, d->overlay_vertices);
    }
    draws++;
}
