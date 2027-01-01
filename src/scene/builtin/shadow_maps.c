// The textures that shadow maps are drawn into (architecture.md, Scene, Shadows): the suns', a layer for each cascade
// of each, and the spot lights', each an array of depth, there only once a camera has seen a light of its kind that
// asks. Cameras share them, and each takes as many of the suns' layers as it has cascades for all its suns, so there
// are as many as the most of any.

#include "gfx/api.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"

typedef struct map_array {
    cog_gfx_texture texture; // 0 for none
    uint32_t size, depth_bits, layers;
    uint64_t losses; // the device losses taken when it was last asked for
} map_array;

static map_array sun_maps, spot_maps;

static void release_maps(map_array *maps) {
    gfx_api->texture_destroy(maps->texture);
    maps->texture = (cog_gfx_texture){};
}

// maps' texture, made again where it is of another size or depth_bits, or of fewer layers, and after a device loss.
static cog_gfx_texture get_maps(map_array *maps, uint32_t size, uint32_t depth_bits, uint32_t layers) {
    const bool is_lost = gfx_api->lost_since(&maps->losses);
    if (is_lost || maps->size != size || maps->depth_bits != depth_bits || maps->layers < layers) release_maps(maps);
    if (maps->texture.id) return maps->texture;
    maps->size = size;
    maps->depth_bits = depth_bits;
    maps->layers = layers;
    maps->texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                .format = depth_bits == 16 ? COG_GFX_FORMAT_DEPTH16 : COG_GFX_FORMAT_DEPTH32F,
                                .size = {(int32_t)size, (int32_t)size},
                                .layers = layers,
                                .render_target = true});
    return maps->texture;
}

cog_gfx_texture scene_get_sun_maps(uint32_t size, uint32_t depth_bits, uint32_t layers) {
    return get_maps(&sun_maps, size, depth_bits, layers);
}

cog_gfx_texture scene_get_spot_maps(uint32_t size, uint32_t depth_bits, uint32_t layers) {
    return get_maps(&spot_maps, size, depth_bits, layers);
}

void scene_release_sun_maps(void) {
    release_maps(&sun_maps);
}

void scene_release_spot_maps(void) {
    release_maps(&spot_maps);
}
