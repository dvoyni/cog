// Scene's embedded resources (api.md, Resources): the WGSL sources "cog:wgsl/scene", "cog:wgsl/sprite" and
// "cog:wgsl/text", registered before main(), so any shader can include them; and the shaders "cog:shaders/unlit",
// "cog:shaders/lit", "cog:shaders/sprite" and "cog:shaders/text", the material "cog:materials/default" and the mesh
// "cog:meshes/quad", made once, by the first scene call that may need them, as embedded ids that core keeps loaded for
// good. The WGSL is the files beside this one, in src/scene/wgsl/; until #1558 shades lit, it is unlit's source, so the
// default material draws.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

static const char scene_wgsl[] = {
#embed "wgsl/scene.wgsl"
    , 0};

static const char unlit_wgsl[] = {
#embed "wgsl/unlit.wgsl"
    , 0};

static const char sprite_wgsl[] = {
#embed "wgsl/sprite.wgsl"
    , 0};

static const char sprite_shader_wgsl[] = {
#embed "wgsl/sprite_shader.wgsl"
    , 0};

static const char text_wgsl[] = {
#embed "wgsl/text.wgsl"
    , 0};

static const char text_shader_wgsl[] = {
#embed "wgsl/text_shader.wgsl"
    , 0};

// A vertex of the built-in meshes: position, normal, UV and tangent, at locations 0 to 3.
typedef struct vertex {
    float position[3], normal[3], uv[2], tangent[4];
} vertex;

static const cog_mesh_layout built_in_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3,
                                                 COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X4}};

// The quad: 1 by 1 in the XY plane, centred, facing +Z, its UVs from (0, 0) at its top left; two triangles,
// counter-clockwise seen from +Z, unindexed while gfx draws no indexed meshes (#1533).
#define QUAD_VERTEX(x, y) {{(x), (y), 0}, {0, 0, 1}, {(x) + 0.5f, 0.5f - (y)}, {1, 0, 0, 1}}
static const vertex quad[] = {
    QUAD_VERTEX(-0.5f, -0.5f), QUAD_VERTEX(0.5f, -0.5f), QUAD_VERTEX(0.5f, 0.5f),
    QUAD_VERTEX(-0.5f, -0.5f), QUAD_VERTEX(0.5f, 0.5f),  QUAD_VERTEX(-0.5f, 0.5f),
};

// A built-in shader, its source the payload.
static void load_shader(void *source, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_shader_create(res, source, nullptr, 0);
}

// "cog:materials/default": "cog:shaders/lit", opaque.
static void load_default_material(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_scene_material_create(res, &(cog_material_desc){.shader = cog_gfx_shader_get("cog:shaders/lit")},
                              "cog:materials/default");
}

static void load_quad(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_mesh_create(res, built_in_layout, COG_BYTES(quad), (cog_bytes){});
}

[[gnu::constructor]] static void embed_wgsl(void) {
    cog_gfx_embed_wgsl("cog:wgsl/scene", scene_wgsl);
    cog_gfx_embed_wgsl("cog:wgsl/sprite", sprite_wgsl);
    cog_gfx_embed_wgsl("cog:wgsl/text", text_wgsl);
}

void cog_scene_embed(void) {
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    cog_mutex_lock(&embedding);
    if (!embedded) {
        cog_resource_embed("cog:shaders/unlit", load_shader, (void *)unlit_wgsl);
        cog_resource_embed("cog:shaders/lit", load_shader, (void *)unlit_wgsl);
        cog_resource_embed("cog:shaders/sprite", load_shader, (void *)sprite_shader_wgsl);
        cog_resource_embed("cog:shaders/text", load_shader, (void *)text_shader_wgsl);
        cog_resource_embed("cog:meshes/quad", load_quad, nullptr);
        cog_resource_embed("cog:materials/default", load_default_material, nullptr);
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    cog_mutex_unlock(&embedding);
}
