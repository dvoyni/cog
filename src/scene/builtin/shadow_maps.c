// The textures that shadow maps are drawn into (architecture.md, Scene, Shadows): the sun's, an array of depth, a layer
// for each cascade, there only once a camera has seen a light that asks.

#include "gfx/api.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"

static struct {
    cog_gfx_texture texture; // 0 for none
    uint32_t count, size, depth_bits;
    uint64_t losses; // the device losses taken when it was last asked for
} sun_maps;

cog_gfx_texture scene_get_sun_maps(uint32_t count, uint32_t size, uint32_t depth_bits) {
    const bool is_lost = gfx_api->lost_since(&sun_maps.losses);
    if (is_lost || sun_maps.count != count || sun_maps.size != size || sun_maps.depth_bits != depth_bits)
        scene_release_sun_maps();
    if (sun_maps.texture.id) return sun_maps.texture;
    sun_maps.count = count;
    sun_maps.size = size;
    sun_maps.depth_bits = depth_bits;
    sun_maps.texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                .format = depth_bits == 16 ? COG_GFX_FORMAT_DEPTH16 : COG_GFX_FORMAT_DEPTH32F,
                                .size = {(int32_t)size, (int32_t)size},
                                .layers = count,
                                .render_target = true});
    return sun_maps.texture;
}

void scene_release_sun_maps(void) {
    gfx_api->texture_destroy(sun_maps.texture);
    sun_maps.texture = (cog_gfx_texture){};
}
