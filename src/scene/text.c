// Text nodes (api.md, scene; architecture.md, Scene, Text): cog_node_set_text gives a node a mesh of glyph quads, laid
// out by cog_gfx_font_layout_text centred on the node, CogText at offset 0 of its instance data, white with no
// outline, and the text material of its font, which scene keeps for the font's atlas as it keeps sprite materials,
// cog_scene_atlas_material's: "cog:shaders/text", alpha blending, the atlas's texture and a sampler of its filter,
// linear for SDF fonts. Rebuilding on change, freeing the mesh with the node, keeping a custom material, colour and
// outline, and the bitmap and pixel renderings are still to come (#1563).

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <string.h>

// CogText in cog:wgsl/text, as WGSL lays it out.
typedef struct gpu_text {
    float color[4], outline_color[4];
    float outline_width;
    float padding[3];
} gpu_text;

static_assert(sizeof(gpu_text) == COG_TEXT_INSTANCE_SIZE);

// A corner of a glyph's quad: its position in the node, its UV in its atlas's page, and the page, a float until
// pipelines take integer formats (#1530), at the locations cog:shaders/text reads.
typedef struct glyph_vertex {
    float position[3];
    float uv[2];
    float page;
} glyph_vertex;

static const cog_mesh_layout glyph_layout = {
    .formats = {[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2, [7] = COG_GFX_VERTEX_FLOAT32}};

// A mesh of glyphs' quads, count of them laid out, each drawn from its sprite's place in the atlas; 0 for none drawn.
static cog_mesh glyph_mesh(const cog_gfx_text_glyph *glyphs, uint32_t count, cog_arena *arena) {
    glyph_vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, glyph_vertex, (size_t)count * 6);
    uint32_t used = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!glyphs[i].sprite.id) continue;
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(glyphs[i].sprite);
        cog_rect r = glyphs[i].rect, uv = info.uv;
        // Counter-clockwise seen from +Z; the rect's +Y is up and the UV's down.
        float left = r.x, right = r.x + r.w, bottom = r.y, top = r.y + r.h;
        float u0 = uv.x, u1 = uv.x + uv.w, v_top = uv.y, v_bottom = uv.y + uv.h;
        glyph_vertex corners[4] = {
            {{left, bottom, 0}, {u0, v_bottom}, (float)info.layer},
            {{right, bottom, 0}, {u1, v_bottom}, (float)info.layer},
            {{right, top, 0}, {u1, v_top}, (float)info.layer},
            {{left, top, 0}, {u0, v_top}, (float)info.layer},
        };
        static const uint8_t triangles[] = {0, 1, 2, 0, 2, 3};
        for (int j = 0; j < 6; j++) vertices[used++] = corners[triangles[j]];
    }
    if (!used) return (cog_mesh){};
    return cog_mesh_create(cog_new_resource_id(), glyph_layout,
                           (cog_bytes){vertices, (size_t)used * sizeof *vertices}, (cog_bytes){});
}

void cog_node_set_text(cog_node node, cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    static const char call[] = "cog_node_set_text";
    if (!font.id || !cog_scene_node_usable(node, call)) return;
    if (!text || !style) {
        cog_fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return;
    }
    // A stale font changes nothing, and one whose id still loads lays out nothing yet.
    if (!cog_resource_object(font.id, &cog_gfx_font_resource, call, nullptr, nullptr)) return;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t max = (uint32_t)strlen(text);
    cog_gfx_text_glyph *glyphs = COG_ARENA_ALLOC_ARRAY(arena, cog_gfx_text_glyph, max ? max : 1);
    uint32_t count = cog_gfx_font_layout_text(font, text, style, glyphs, max);
    cog_node_set_mesh(node, glyph_mesh(glyphs, count, arena));
    cog_arena_reset_to(arena, start);
    // Embedded, so loaded for good.
    static cog_gfx_shader shader;
    if (!shader.id) shader = cog_gfx_shader_get("cog:shaders/text");
    cog_node_set_material(node,
                          cog_scene_atlas_material(cog_gfx_font_get_atlas(font), shader, COG_TEXT_INSTANCE_SIZE, call));
    gpu_text data = {.color = {1, 1, 1, 1}};
    cog_node_set_material_instance_data(node, 0, COG_BYTES(data));
}
