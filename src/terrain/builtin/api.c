// terrain's register function and the api it registers (architecture.md, Plugins; api.md, terrain).

#include "terrain/builtin/terrain.h"
#include "cog.h"

static const cog_terrain_api api = {
    .component = terrain_component,
    .create = terrain_create,
    .get = terrain_get,
    .destroy = terrain_destroy,
    .get_points = terrain_get_points,
    .raycast = terrain_raycast,
    .read_heights = terrain_read_heights,
    .write_heights = terrain_write_heights,
    .read_ground = terrain_read_ground,
    .write_ground = terrain_write_ground,
    .set_settings = terrain_set_settings,
    .get_settings = terrain_get_settings,
};

// cog's terrain, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_TERRAIN_API_VERSION;
    return (void *)&api;
}

void cog_terrain_builtin_register(void) {
    cog_api_register(COG_TERRAIN_API, construct_api, nullptr);
    // Nothing unsubscribes, so a second call subscribes no second time.
    if (!terrain_component()) {
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, terrain_give_components, nullptr);
        cog_hook_subscribe(COG_SCENE_DRAW_HOOK, terrain_draw_patches, nullptr);
    }
    terrain_register_component();
    terrain_register_loader();
}
