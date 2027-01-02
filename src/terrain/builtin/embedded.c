// Terrain's embedded resources (api.md, Resources; architecture.md, Terrain): the WGSL sources "cog:wgsl/terrain" and
// "cog:wgsl/ground", the shader "cog:shaders/terrain", the material "cog:materials/terrain", and the grids patches are
// drawn from, one for each size of patch, meshes of terrain's own under ids, so that they come back by themselves after
// a device loss. The WGSL is the files in src/terrain/builtin/wgsl/, which build.zig takes the comments out of.

#include "gfx/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

static const char terrain_wgsl[] = {
#embed <terrain/builtin/wgsl/terrain.wgsl>
    , 0};

static const char ground_wgsl[] = {
#embed <terrain/builtin/wgsl/ground.wgsl>
    , 0};

static const char terrain_shader_wgsl[] = {
#embed <terrain/builtin/wgsl/terrain_shader.wgsl>
    , 0};

static const char shader_id[] = "cog:shaders/terrain", material_id[] = "cog:materials/terrain";

// CogGroundMaterial, as WGSL lays it out, but for the padding at its end.
typedef struct ground_material {
    float repeat_every[256];
    float height_blend, triplanar_sharpness, out_of_fog;
} ground_material;

static const ground_material ground_defaults = {.height_blend = 12, .triplanar_sharpness = 4};

typedef struct patch_grid {
    const char *id;
    uint32_t squares; // a side
} patch_grid;

static const patch_grid patch_grids[] = {
    {"cog:meshes/terrain_patch_16", 16}, {"cog:meshes/terrain_patch_32", 32}, {"cog:meshes/terrain_patch_64", 64}};
constexpr uint32_t patch_grid_count = sizeof patch_grids / sizeof *patch_grids;

static void load_shader(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, terrain_shader_wgsl, nullptr, 0);
}

static void load_material(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get(shader_id)});
}

// Each square is cut by the diagonal from its corner at (x + 1, z) to that at (x, z + 1), its triangles
// counter-clockwise from above.
static void load_patch_mesh(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    const patch_grid *grid = payload;
    const uint32_t side = grid->squares + 1;
    const size_t corners_size = (size_t)side * side * sizeof(cog_vec2);
    const size_t indices_size = (size_t)grid->squares * grid->squares * 6 * sizeof(uint32_t);
    cog_vec2 *corners = core_api->alloc(corners_size);
    uint32_t *indices = core_api->alloc(indices_size), count = 0;
    for (uint32_t z = 0; z < side; z++) {
        for (uint32_t x = 0; x < side; x++) {
            const uint32_t corner = z * side + x, right = corner + 1, far = corner + side;
            corners[corner] = (cog_vec2){(float)x, (float)z};
            if (x + 1 == side || z + 1 == side) continue;
            const uint32_t square[] = {corner, far, right, right, far, far + 1};
            for (uint32_t i = 0; i < 6; i++) indices[count++] = square[i];
        }
    }
    scene_api->mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X2}}, (cog_bytes){corners, corners_size},
                           (cog_bytes){indices, indices_size});
    core_api->free(corners);
    core_api->free(indices);
}

void terrain_embed(void) {
    static bool is_embedded; // atomically
    static cog_mutex embedding;
    if (__atomic_load_n(&is_embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!is_embedded) {
        gfx_api->embed_wgsl("cog:wgsl/terrain", terrain_wgsl);
        gfx_api->embed_wgsl("cog:wgsl/ground", ground_wgsl);
        scene_api->material_set_struct_defaults("CogGroundMaterial", COG_BYTES(ground_defaults));
        core_api->resource_embed(shader_id, load_shader, nullptr);
        core_api->resource_embed(material_id, load_material, nullptr);
        for (uint32_t i = 0; i < patch_grid_count; i++)
            core_api->resource_embed(patch_grids[i].id, load_patch_mesh, (void *)&patch_grids[i]);
        __atomic_store_n(&is_embedded, true, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}

cog_mesh terrain_get_patch_mesh(uint32_t patch_squares) {
    return scene_api->mesh_get(patch_grids[patch_squares / 32].id); // of 16, 32 or 64
}

cog_material terrain_get_default_material(void) {
    return scene_api->material_get(material_id);
}
