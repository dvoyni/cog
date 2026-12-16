// Text nodes (api.md, scene; architecture.md, Scene, Text): cog_legacy_node_set_text keeps the text, font and style asked for
// with the node's mesh record, and lays them out by cog_gfx_font_layout_text, centred on the node by its pivot, once
// the font is ready: at once, or, for a font whose id still loads, by the first prepare that finds it ready. Laying
// out asks for each glyph, which starts rasterizing those not asked for before; the layout's vertices wait until every
// glyph is rasterized, fallbacks' included, and then become the node's glyph mesh, which the node owns, with the text
// material of the font, unless the node has a custom material, and CogText at offset 0 of its instance data. So a
// text appears whole, and a change shows what was drawn before until the new text is whole. The mesh is built once
// per change of text, font or style, made the first time and updated after, and goes with the node, or once the node
// is given another mesh. A device loss takes the glyph mesh: the node is laid out again, and draws nothing until the
// glyphs its font rasterizes again are all back, when its mesh is made again in the same handle.
//
// Scene keeps one text material per font, cog_scene_atlas_material's for the font's atlas: "cog:shaders/text", alpha
// blending, the atlas's texture and a sampler of its filter, which is nearest for a pixel font.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// CogText in cog:wgsl/text, as WGSL lays it out.
typedef struct gpu_text {
    float color[4], outline_color[4]; // linear
    float outline_width, max_outline; // in ems
    uint32_t rendering;               // the font's cog_gfx_font_rendering
    uint32_t reserved;
} gpu_text;

static_assert(sizeof(gpu_text) == COG_TEXT_INSTANCE_SIZE);

// A corner of a glyph's quad: its position in the node, its UV on its atlas's page, and the page, at the locations
// cog:shaders/text reads.
typedef struct glyph_vertex {
    float position[3];
    float uv[2];
    uint32_t page;
} glyph_vertex;

static const cog_mesh_layout glyph_layout = {
    .formats = {[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2, [7] = COG_GFX_VERTEX_UINT32}};

struct cog_scene_text {
    // What was asked for, and whether it is laid out: not while its font's id still loads.
    cog_gfx_font font;
    char *text;
    cog_gfx_text_style style;
    bool laid_out;
    // The layout waiting for its glyphs, NULL vertices for none: its vertices, and the glyphs not rasterized yet.
    glyph_vertex *vertices;
    uint32_t vertex_count;
    cog_gfx_sprite *glyphs;
    uint32_t glyph_count;
    // The font of the mesh drawn, 0 before the first; and the colour and outline asked for.
    cog_gfx_font drawn;
    cog_color color, outline_color;
    float outline_width;
};

static uint64_t meshes_built;

// The text nodes still to be laid out or drawn, across every scene: while there are none, prepares skip the mesh
// tables. The update's and the render callback's, never at once.
static uint32_t unsettled;

static bool settled(const cog_scene_text *t) {
    return t->laid_out && !t->vertices;
}

// Counts t as it is now, settled or not, where it was settled before or not.
static void recount(bool before, const cog_scene_text *t) {
    if (before && !settled(t)) unsettled++;
    else if (!before && settled(t)) unsettled--;
}

uint64_t cog_scene_text_meshes_built(void) {
    return meshes_built;
}

// Drops the layout waiting for its glyphs, if any.
static void drop_waiting(cog_scene_text *t) {
    cog_free(t->vertices);
    cog_free(t->glyphs);
    t->vertices = nullptr;
    t->glyphs = nullptr;
    t->vertex_count = t->glyph_count = 0;
}

void cog_scene_text_release(cog_scene_node_mesh *record) {
    cog_scene_text *t = record->text;
    if (!t) return;
    if (!settled(t)) unsettled--;
    cog_mesh_destroy(record->mesh);
    record->mesh = (cog_mesh){};
    drop_waiting(t);
    cog_free(t->text);
    cog_free(t);
    record->text = nullptr;
}

// Writes node's CogText for the font drawn: its colour, and its outline clamped to the font's max_outline, which only
// an SDF font has.
static void write_text(cog_legacy_node node, const cog_scene_text *t) {
    cog_gfx_font_face how = cog_gfx_font_get_face(t->drawn);
    float max_outline = how.rendering == COG_GFX_FONT_SDF && how.raster_size ? how.spread / how.raster_size : 0;
    cog_color c = t->color, o = t->outline_color;
    gpu_text data = {
        .color = {cog_scene_linear(c.r), cog_scene_linear(c.g), cog_scene_linear(c.b), c.a / 255.0f},
        .outline_color = {cog_scene_linear(o.r), cog_scene_linear(o.g), cog_scene_linear(o.b), o.a / 255.0f},
        .outline_width = fminf(t->outline_width, max_outline),
        .max_outline = max_outline,
        .rendering = how.rendering,
    };
    cog_legacy_node_set_material_instance_data(node, 0, COG_BYTES(data));
}

// Draws node's waiting layout once none of its glyphs is still rasterizing: its vertices become its glyph mesh, made
// or updated, or none for a text drawing nothing, with the font's text material unless node has a custom one.
static void draw_if_whole(cog_legacy_node node, cog_scene_node_mesh *record, const char *call) {
    cog_scene_text *t = record->text;
    // The glyphs rasterized, and those that failed, dropped up to the first still pending.
    uint32_t done = 0;
    for (cog_resource_state state; done < t->glyph_count; done++)
        if (cog_resource_object(t->glyphs[done].id, &cog_gfx_sprite_resource, nullptr, &state, nullptr) &&
            state == COG_RESOURCE_PENDING)
            break;
    t->glyph_count -= done;
    memmove(t->glyphs, t->glyphs + done, t->glyph_count * sizeof *t->glyphs);
    if (t->glyph_count) return;
    cog_bytes vertices = {t->vertices, (size_t)t->vertex_count * sizeof *t->vertices};
    if (!t->vertex_count) {
        cog_mesh_destroy(record->mesh);
        record->mesh = (cog_mesh){};
    } else if (record->mesh.id && !cog_scene_mesh_lost(record->mesh)) {
        cog_mesh_update(record->mesh, vertices, (cog_bytes){});
    } else {
        // One lost with the device is made again in its handle.
        cog_resource res = record->mesh.id ? (cog_resource){record->mesh.id} : cog_new_resource_id();
        record->mesh = cog_mesh_create(res, glyph_layout, vertices, (cog_bytes){});
    }
    meshes_built++;
    drop_waiting(t);
    t->drawn = t->font;
    // Embedded, so loaded for good.
    static cog_gfx_shader shader;
    if (!shader.id) shader = cog_gfx_shader_get("cog:shaders/text");
    cog_material material = cog_legacy_node_get_material(node);
    if (!material.id || cog_scene_material_kept(material))
        cog_legacy_node_set_material(node, cog_scene_atlas_material(cog_gfx_font_get_atlas(t->drawn), shader,
                                                             COG_TEXT_INSTANCE_SIZE, call));
    write_text(node, t);
}

// Lays out the text node's text, its font ready, keeping its vertices until its glyphs are rasterized, and draws it
// if they are.
static void lay_out(cog_legacy_node node, cog_scene_node_mesh *record, const char *call) {
    cog_scene_text *t = record->text;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t max = (uint32_t)strlen(t->text);
    cog_gfx_text_glyph *glyphs = COG_ARENA_ALLOC_ARRAY(arena, cog_gfx_text_glyph, max ? max : 1);
    uint32_t count = cog_gfx_font_layout_text(t->font, t->text, &t->style, glyphs, max);
    t->vertices = cog_alloc((count ? count : 1) * 6 * sizeof *t->vertices);
    t->glyphs = cog_alloc((count ? count : 1) * sizeof *t->glyphs);
    for (uint32_t i = 0; i < count; i++) {
        if (!glyphs[i].sprite.id) continue;
        t->glyphs[t->glyph_count++] = glyphs[i].sprite;
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(glyphs[i].sprite);
        cog_rect r = glyphs[i].rect, uv = info.uv;
        // Counter-clockwise seen from +Z; the rect's +Y is up and the UV's down.
        float left = r.x, right = r.x + r.w, bottom = r.y, top = r.y + r.h;
        float u0 = uv.x, u1 = uv.x + uv.w, v_top = uv.y, v_bottom = uv.y + uv.h;
        glyph_vertex corners[4] = {
            {{left, bottom, 0}, {u0, v_bottom}, info.layer},
            {{right, bottom, 0}, {u1, v_bottom}, info.layer},
            {{right, top, 0}, {u1, v_top}, info.layer},
            {{left, top, 0}, {u0, v_top}, info.layer},
        };
        static const uint8_t triangles[] = {0, 1, 2, 0, 2, 3};
        for (int j = 0; j < 6; j++) t->vertices[t->vertex_count++] = corners[triangles[j]];
    }
    cog_arena_reset_to(arena, start);
    t->laid_out = true;
    draw_if_whole(node, record, call);
}

// font's state: READY to lay out with, PENDING while its id still loads, and FAILED for one that failed, and for a
// stale font, failing call.
static cog_resource_state font_state(cog_gfx_font font, const char *call) {
    cog_resource_state state;
    cog_resource_object(font.id, &cog_gfx_font_resource, call, &state, nullptr);
    return state;
}

void cog_scene_text_prepare(const cog_scene_table *meshes, const char *call) {
    for (uint32_t i = 0; unsettled && i < meshes->count; i++) {
        cog_scene_node_mesh *record = (cog_scene_node_mesh *)meshes->records + i;
        cog_scene_text *t = record->text;
        if (!t || settled(t)) continue;
        // A font gone, which fails call once, failed, or whose id holds another type lays out nothing more, and the
        // glyphs waited for, its atlas's, are gone with it.
        cog_resource_state state = font_state(t->font, call);
        if (state == COG_RESOURCE_FAILED) {
            drop_waiting(t);
            t->laid_out = true;
        } else if (state == COG_RESOURCE_READY) {
            if (t->vertices) draw_if_whole(meshes->nodes[i], record, call);
            else lay_out(meshes->nodes[i], record, call);
        }
        if (settled(t)) unsettled--;
    }
}

void cog_scene_text_lose(const cog_scene_table *meshes) {
    for (uint32_t i = 0; i < meshes->count; i++) {
        cog_scene_node_mesh *record = (cog_scene_node_mesh *)meshes->records + i;
        cog_scene_text *t = record->text;
        if (!t || !cog_scene_mesh_lost(record->mesh)) continue;
        bool before = settled(t);
        drop_waiting(t);
        t->laid_out = false;
        recount(before, t);
    }
}

void cog_legacy_node_set_text(cog_legacy_node node, cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    static const char call[] = "cog_legacy_node_set_text";
    if (!font.id || !cog_scene_node_usable(node, call)) return;
    if (!text || !style) {
        cog_fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return;
    }
    // A stale or failed font changes nothing; one whose id still loads is laid out once it is ready.
    cog_resource_state state = font_state(font, call);
    if (state == COG_RESOURCE_FAILED) return;
    cog_scene_node_mesh *record = cog_scene_attach(node, COG_SCENE_MESH, call);
    cog_scene_text *t = record->text;
    bool before = !t || settled(t);
    if (!t) {
        // A mesh of the game's is not the node's to destroy.
        record->mesh = (cog_mesh){};
        t = record->text = cog_alloc_zero(sizeof *t);
        t->color = (cog_color){255, 255, 255, 255};
    } else if (t->font.id == font.id && !strcmp(t->text, text) && !memcmp(&t->style, style, sizeof *style)) {
        return;
    }
    size_t length = strlen(text) + 1;
    cog_free(t->text);
    t->text = memcpy(cog_alloc(length), text, length);
    t->font = font;
    t->style = *style;
    t->laid_out = false;
    drop_waiting(t);
    if (state == COG_RESOURCE_READY) lay_out(node, record, call);
    recount(before, t);
}

// node's text, NULL for 0 silently, and, failing call, for a node that cannot be used or has no text.
static cog_scene_text *text_of(cog_legacy_node node, const char *call) {
    if (!cog_scene_node_usable(node, call)) return nullptr;
    const cog_scene_node_mesh *record = cog_scene_get_record(node, COG_SCENE_MESH, call);
    if (record && record->text) return record->text;
    cog_fail_at_call(call, "node 0x%016" PRIx64 " has no text", node.id);
    return nullptr;
}

void cog_legacy_node_set_text_color(cog_legacy_node node, cog_color color) {
    cog_scene_text *t = text_of(node, __func__);
    if (!t) return;
    t->color = color;
    write_text(node, t);
}

void cog_legacy_node_set_text_outline(cog_legacy_node node, cog_color color, float width) {
    cog_scene_text *t = text_of(node, __func__);
    if (!t) return;
    t->outline_color = color;
    // A negative width, or not a number, is none.
    t->outline_width = fmaxf(width, 0);
    write_text(node, t);
}
