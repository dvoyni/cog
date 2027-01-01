// Shadows, linked only where cog_shadows_register is called (api.md, scene; architecture.md, Scene, Shadows): what a
// colour pass reads them by, group 2's bindings 4 to 7, filled for each camera before its pass. No light casts yet: the
// maps bound are empty, and all is lit.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

static const char shadows_wgsl[] = {
#embed <scene/builtin/wgsl/shadows.wgsl>
    , 0};

// cog:wgsl/shadows's CogShadowMap and CogShadows, as WGSL lays them out.
typedef struct gpu_shadow_map {
    cog_mat4 from_world;
    float texel, padding[3];
} gpu_shadow_map;

typedef struct gpu_shadows {
    gpu_shadow_map maps[80];
    uint32_t lights[256];
    float cascade_ends[4];
    uint32_t cascade_count;
    float cascade_blend, distance_fade, normal_bias;
    float sun_edge[2], spot_edge[2];
} gpu_shadows;

static_assert(sizeof(gpu_shadows) == 80 * 80 + 64 * 16 + 48, "cog:wgsl/shadows's CogShadows");

// What every game's cameras share. The main thread's.
static struct {
    gpu_shadows values; // all zeros: no light has a map
    cog_gfx_sampler sampler;
    cog_gfx_texture empty; // one layer of 1 by 1, as far as can be, so all is lit: bound for each array with no map
    uint64_t losses;       // the device losses taken when they were last made
} shadows;

// Makes the empty map and the sampler, once, and again after a device loss.
static void make_shared(void) {
    if (gfx_api->lost_since(&shadows.losses)) {
        gfx_api->texture_destroy(shadows.empty);
        gfx_api->sampler_destroy(shadows.sampler);
        shadows.empty = (cog_gfx_texture){};
    }
    if (shadows.empty.id) return;
    // A point as far as the map holds is lit.
    shadows.sampler = gfx_api->sampler_create(
        core_api->new_resource_id(),
        &(cog_gfx_sampler_desc){.address = COG_GFX_ADDRESS_CLAMP, .compare = COG_GFX_COMPARE_LESS_EQUAL});
    shadows.empty = gfx_api->texture_create(core_api->new_resource_id(),
                                            &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                                                    .format = COG_GFX_FORMAT_DEPTH32F,
                                                                    .size = {1, 1},
                                                                    .render_target = true});
    gfx_api->pass_begin(&(cog_gfx_pass){.depth = {.texture = shadows.empty, .clear = {1}}});
    gfx_api->pass_end();
}

// Has pass, a camera's colour pass, read shadows.
static void draw_shadows(cog_scene, cog_entity, cog_size, cog_scene_pass *pass) {
    make_shared();
    for (uint32_t i = pass->binding_count; i < 4; i++) pass->bindings[i] = (cog_gfx_bind){};
    pass->bindings[4] = (cog_gfx_bind){.data = COG_BYTES(shadows.values)};
    pass->bindings[5] = pass->bindings[6] = (cog_gfx_bind){.texture = shadows.empty};
    pass->bindings[7] = (cog_gfx_bind){.sampler = shadows.sampler};
    pass->binding_count = 8;
    pass->is_shadowed = true;
}

void cog_shadows_register(void) {
    scene_fill_shadow_hooks(&(scene_shadow_hooks){shadows_wgsl, draw_shadows});
}
