// Text nodes (api.md, scene; architecture.md, Scene, Text): cog_legacy_node_set_text keeps the font asked for with the node's
// mesh record, and a cog_gfx_text of its own laid out by it, which gfx lays out once the font is ready and makes whole
// once every glyph is rasterized, fallbacks' included; the same font updates it, and another takes a text of its own.
// Each whole layout becomes the node's glyph mesh, centred on the node by its pivot, which the node owns, with the text
// material of the font, unless the node has a custom material, and CogText at offset 0 of its instance data. So a
// text appears whole, and a change shows what was drawn before until the new text is whole. The mesh is built once
// per whole layout, made the first time and updated after, and goes with the node, or once the node is given another
// mesh. A device loss takes the glyph mesh: the node draws nothing until the glyphs its font rasterizes again are all
// back, when its mesh is made again in the same handle.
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
    // What was asked for: the font, and the text of its own laid out by it, unmanaged.
    cog_gfx_font font;
    cog_gfx_text text;
    // The generation of the text's layout its mesh was built from, 0 for none or after a loss, and whether it is
    // settled: its mesh built from the text's last whole layout, with none other to come.
    uint64_t built;
    bool settled;
    // The glyph mesh, 0 for none, which the node's COG_MESH names once its first text is whole; the font of the mesh
    // drawn, 0 before the first; and the colour and outline asked for.
    cog_mesh mesh;
    cog_gfx_font drawn;
    cog_color color, outline_color;
    float outline_width;
};

static uint64_t meshes_built;

// The text nodes still to be laid out or drawn, across every scene: while there are none, prepares skip the mesh
// tables. The update's and the render callback's, never at once.
static uint32_t unsettled;

// Marks t settled or not, counting it.
static void settle(cog_scene_text *t, bool settled) {
    if (t->settled && !settled) unsettled++;
    else if (!t->settled && settled) unsettled--;
    t->settled = settled;
}

uint64_t cog_scene_text_meshes_built(void) {
    return meshes_built;
}

void cog_scene_text_release(cog_scene_node_mesh *record) {
    cog_scene_text *t = record->text;
    if (!t) return;
    settle(t, true);
    cog_mesh_destroy(t->mesh);
    cog_gfx_text_destroy(t->text);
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

// Builds node's glyph mesh from layout, whole: made or updated, or none for a text drawing nothing, with the font's
// text material unless node has a custom one.
static void build(cog_legacy_node node, cog_scene_node_mesh *record, const cog_gfx_text_layout *layout, const char *call) {
    cog_scene_text *t = record->text;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    glyph_vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, glyph_vertex, layout->count ? layout->count * 6 : 1);
    uint32_t vertex_count = 0;
    for (uint32_t i = 0; i < layout->count; i++) {
        const cog_gfx_text_glyph *glyph = &layout->glyphs[i];
        if (!glyph->sprite.id) continue;
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(glyph->sprite);
        cog_rect r = glyph->rect, uv = info.uv;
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
        for (int j = 0; j < 6; j++) vertices[vertex_count++] = corners[triangles[j]];
    }
    cog_bytes bytes = {vertices, (size_t)vertex_count * sizeof *vertices};
    if (!vertex_count) {
        cog_mesh_destroy(t->mesh);
        t->mesh = (cog_mesh){};
    } else if (t->mesh.id && !cog_scene_mesh_lost(t->mesh)) {
        cog_mesh_update(t->mesh, bytes, (cog_bytes){});
    } else {
        // One lost with the device is made again in its handle.
        cog_resource res = t->mesh.id ? (cog_resource){t->mesh.id} : cog_new_resource_id();
        t->mesh = cog_mesh_create(res, glyph_layout, bytes, (cog_bytes){});
    }
    cog_scene_node_write(node, COG_MESH, &t->mesh, call);
    cog_arena_reset_to(arena, start);
    meshes_built++;
    t->built = layout->generation;
    t->drawn = layout->font;
    // Embedded, so loaded for good.
    static cog_gfx_shader shader;
    if (!shader.id) shader = cog_gfx_shader_get("cog:shaders/text");
    cog_material material = cog_legacy_node_get_material(node);
    if (!material.id || cog_scene_material_kept(material))
        cog_legacy_node_set_material(
            node, cog_scene_atlas_material(cog_gfx_font_get_atlas(t->drawn), shader,
                                           cog_scene_legacy_instance_component(COG_TEXT_INSTANCE_SIZE), call));
    write_text(node, t);
}

void cog_scene_text_prepare(const cog_scene_table *meshes, const char *call) {
    for (uint32_t i = 0; unsettled && i < meshes->count; i++) {
        cog_scene_node_mesh *record = (cog_scene_node_mesh *)meshes->records + i;
        cog_scene_text *t = record->text;
        if (!t || t->settled) continue;
        // A text whose font failed or went draws what it drew before, and lays out nothing more.
        bool settled;
        const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(t->text, call, &settled);
        if (layout && layout->generation != t->built) {
            uint32_t from = 0;
            if (cog_gfx_text_layout_pending(layout, &from)) settled = false;
            else build(meshes->nodes[i], record, layout, call);
        }
        cog_gfx_text_layout_drop(layout);
        settle(t, settled);
    }
}

void cog_scene_text_lose(const cog_scene_table *meshes) {
    for (uint32_t i = 0; i < meshes->count; i++) {
        cog_scene_node_mesh *record = (cog_scene_node_mesh *)meshes->records + i;
        cog_scene_text *t = record->text;
        if (!t || !cog_scene_mesh_lost(t->mesh)) continue;
        t->built = 0;
        settle(t, false);
    }
}

// font's state: READY to lay out with, PENDING while its id still loads, and FAILED for one that failed, and for a
// stale font, failing call.
static cog_resource_state font_state(cog_gfx_font font, const char *call) {
    cog_resource_state state;
    cog_resource_object(font.id, &cog_gfx_font_resource, call, &state, nullptr);
    return state;
}

void cog_legacy_node_set_text(cog_legacy_node node, cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    static const char call[] = "cog_legacy_node_set_text";
    if (!font.id || !cog_scene_node_usable(node, call)) return;
    if (!text || !style) {
        cog_fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return;
    }
    // A stale or failed font changes nothing; one whose id still loads is laid out once it is ready.
    if (font_state(font, call) == COG_RESOURCE_FAILED) return;
    cog_scene_attach(node, COG_SCENE_MESH, call);
    cog_scene_node_mesh *record = cog_scene_get_record(node, COG_SCENE_MESH, call);
    cog_scene_text *t = record->text;
    if (!t) {
        // A mesh of the game's is not the node's to destroy.
        cog_scene_node_write(node, COG_MESH, &(cog_mesh){}, call);
        t = record->text = cog_alloc_zero(sizeof *t);
        t->settled = true;
        t->color = (cog_color){255, 255, 255, 255};
    }
    // The same font lays out the text again, which the same text and style leave as it is; another font takes a text
    // of its own, the mesh drawn kept until its layout is whole.
    if (t->text.id && t->font.id == font.id) {
        cog_gfx_text_update(t->text, text, style);
    } else {
        cog_gfx_text_destroy(t->text);
        t->text = cog_gfx_text_create(cog_new_resource_id(), font, text, style);
        t->font = font;
        t->built = 0;
    }
    settle(t, false);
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
