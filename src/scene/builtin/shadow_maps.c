// The textures that shadow maps are drawn into (architecture.md, Scene, Shadows): the suns', a layer for each cascade
// of each, and the spot lights', each an array of depth, there only while a camera sees a light of its kind that asks,
// and for the settings' unused_time after. Cameras share them, and each takes as many of the suns' layers as it has
// cascades for all its suns, so there are as many as the most of any.
//
// And what the pipelines that draw the maps are made by: where a setting changes it, every map is drawn by what it was
// until a frame in which none of the pipelines made by the new one is waited for.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

static struct map_array {
    cog_gfx_texture texture;
    uint32_t size, depth_bits;
    uint32_t layers;       // 0 where there is no texture
    uint32_t taken_layers; // the most that were used at once since the last frame ended
    double filled_at;      // platform_api->loop_time as all its layers were last taken
    uint64_t losses;       // the device losses taken when it was last asked for
} arrays[2]; // by scene_map_kind

static void release_maps(struct map_array *maps) {
    gfx_api->texture_destroy(maps->texture);
    maps->texture = (cog_gfx_texture){};
    maps->layers = 0;
}

static cog_gfx_format get_depth_format(uint32_t depth_bits) {
    return depth_bits == 16 ? COG_GFX_FORMAT_DEPTH16 : COG_GFX_FORMAT_DEPTH32F;
}

cog_gfx_texture scene_get_maps(scene_map_kind kind, const cog_shadow_settings *settings, uint32_t layers,
                               uint32_t taken) {
    struct map_array *maps = &arrays[kind];
    const uint32_t size = kind == SCENE_SUN_MAPS ? settings->sun_size : settings->spot_size;
    if (maps->taken_layers < taken) maps->taken_layers = taken;
    const bool is_lost = gfx_api->lost_since(&maps->losses);
    if (!is_lost && maps->size == size && maps->depth_bits == settings->depth_bits && maps->layers >= layers)
        return maps->texture;
    release_maps(maps);
    maps->size = size;
    maps->depth_bits = settings->depth_bits;
    maps->layers = layers;
    maps->texture = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                .format = get_depth_format(settings->depth_bits),
                                .size = {(int32_t)size, (int32_t)size},
                                .layers = layers,
                                .render_target = true});
    return maps->texture;
}

void scene_release_unused_maps(void *, uint64_t) {
    const double now = platform_api->loop_time(), unused_time = scene_load_shadow_settings().unused_time;
    for (int i = 0; i < 2; i++) {
        struct map_array *maps = &arrays[i];
        if (maps->taken_layers >= maps->layers) {
            maps->filled_at = now;
        } else if (now - maps->filled_at >= unused_time) {
            release_maps(maps);
            if (i == SCENE_SPOT_MAPS) scene_forget_spot_layers();
        }
        maps->taken_layers = 0;
    }
}

void scene_release_maps(void) {
    for (int i = 0; i < 2; i++) release_maps(&arrays[i]);
}

// What the pipelines that draw maps are made by.
typedef struct map_traits {
    uint32_t depth_bits;
    float slope_bias, constant_bias;
} map_traits;

static map_traits held_traits, wanted_traits; // what the frame draws by, and what was set
static bool is_any_awaited;                   // of the pipelines that the frame asked for by wanted_traits

void scene_hold_map_traits(cog_shadow_settings *settings) {
    // All that the frame before asked for by the traits wanted then is there.
    if (!is_any_awaited) held_traits = wanted_traits;
    wanted_traits = (map_traits){settings->depth_bits, settings->slope_bias, settings->constant_bias};
    if (!held_traits.depth_bits) held_traits = wanted_traits; // the first frame
    is_any_awaited = false;
    settings->depth_bits = held_traits.depth_bits;
    settings->slope_bias = held_traits.slope_bias;
    settings->constant_bias = held_traits.constant_bias;
}

static bool has_new_traits(void) {
    return memcmp(&held_traits, &wanted_traits, sizeof held_traits);
}

cog_scene_pass scene_make_map_pass(cog_gfx_texture maps, uint32_t layer, const cog_mat4 *view,
                                   const cog_mat4 *projection, uint32_t layers, const cog_scene_detail *detail,
                                   const cog_shadow_settings *settings) {
    return (cog_scene_pass){
        .name = "depth",
        .view = *view,
        .projection = *projection,
        .layers = layers,
        .targets.depth = {.texture = maps, .layer = layer, .clear = {1}},
        .detail = *detail,
        .level_choice = settings->level_choice,
        .shows_both_faces = true,
        .depth_bias = settings->constant_bias,
        .depth_bias_slope = settings->slope_bias,
    };
}

#ifdef COG_SCENE_BENCH_CHOICES
// For bench/shadows/ alone, whose library has it: things cast by the faces that their materials show, instead of both.
extern bool scene_casts_by_own_faces;
bool scene_casts_by_own_faces;
#endif

scene_map_content scene_lay_out_map(cog_scene scene, cog_scene_pass *pass, const scene_frustum *swept,
                                    const cog_shadow_settings *settings, uint32_t place, uint64_t *number) {
#ifdef COG_SCENE_BENCH_CHOICES
    pass->shows_both_faces = !scene_casts_by_own_faces;
#endif
    *number = 0;
    // While there are new traits each is drawn, since drawing asks for their pipelines.
    const bool may_keep =
        !settings->always_redraw && !has_new_traits() && scene_find_held_number(place, pass, number);
    return scene_lay_out_casters(scene, pass, swept, settings->smallest_size, get_depth_format(settings->depth_bits),
                                 may_keep ? number : nullptr);
}

void scene_draw_map(cog_scene scene, const cog_scene_pass *pass, uint32_t place, uint64_t number) {
    scene_draw(scene, pass);
    scene_hold_map(place, pass, number);
    if (!has_new_traits()) return;
    cog_scene_pass next = *pass;
    next.depth_bias = wanted_traits.constant_bias;
    next.depth_bias_slope = wanted_traits.slope_bias;
    is_any_awaited |= !scene_make_pipelines(scene, &next, get_depth_format(wanted_traits.depth_bits));
}
