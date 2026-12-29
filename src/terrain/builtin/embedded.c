// Terrain's embedded resources (api.md, Resources; architecture.md, Terrain): the WGSL source "cog:wgsl/terrain", the
// shader "cog:shaders/terrain", the material "cog:materials/terrain", and the grid every patch is drawn from, a mesh of
// terrain's own under an id, so that it comes back by itself after a device loss. The WGSL is the files in
// src/terrain/builtin/wgsl/, which build.zig takes the comments out of.

#include "gfx/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

static const char terrain_wgsl[] = {
#embed <terrain/builtin/wgsl/terrain.wgsl>
    , 0};

static const char terrain_shader_wgsl[] = {
#embed <terrain/builtin/wgsl/terrain_shader.wgsl>
    , 0};

static const char shader_id[] = "cog:shaders/terrain", material_id[] = "cog:materials/terrain",
                  patch_mesh_id[] = "cog:meshes/terrain_patch_16";
static_assert(TERRAIN_PATCH_SQUARES == 16);

static void load_shader(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, terrain_shader_wgsl, nullptr, 0);
}

static void load_material(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get(shader_id)});
}

// Each square is cut by the diagonal from its corner at (x + 1, z) to that at (x, z + 1), its triangles
// counter-clockwise from above.
static void load_patch_mesh(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    constexpr uint32_t side = TERRAIN_PATCH_SQUARES + 1;
    cog_vec2 corners[side * side];
    uint32_t indices[TERRAIN_PATCH_SQUARES * TERRAIN_PATCH_SQUARES * 6], count = 0;
    for (uint32_t z = 0; z < side; z++) {
        for (uint32_t x = 0; x < side; x++) {
            const uint32_t corner = z * side + x, right = corner + 1, far = corner + side;
            corners[corner] = (cog_vec2){(float)x, (float)z};
            if (x + 1 == side || z + 1 == side) continue;
            const uint32_t square[] = {corner, far, right, right, far, far + 1};
            for (uint32_t i = 0; i < 6; i++) indices[count++] = square[i];
        }
    }
    scene_api->mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X2}}, COG_BYTES(corners),
                           COG_BYTES(indices));
}

void terrain_embed(void) {
    static bool is_embedded; // atomically
    static cog_mutex embedding;
    if (__atomic_load_n(&is_embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!is_embedded) {
        gfx_api->embed_wgsl("cog:wgsl/terrain", terrain_wgsl);
        core_api->resource_embed(shader_id, load_shader, nullptr);
        core_api->resource_embed(material_id, load_material, nullptr);
        core_api->resource_embed(patch_mesh_id, load_patch_mesh, nullptr);
        __atomic_store_n(&is_embedded, true, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}

cog_mesh terrain_get_patch_mesh(void) {
    return scene_api->mesh_get(patch_mesh_id);
}

cog_material terrain_get_default_material(void) {
    return scene_api->material_get(material_id);
}
