// The spot lights that cast (architecture.md, Scene, Shadows): each that asks and that lights a thing a camera sees has
// a layer of an array, drawn by the first camera of a frame that sees it, and read by every one that does. Where more ask
// than there is room for, the first that are seen cast.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

constexpr uint32_t most_spots = shadow_map_count - first_spot_map;

// The lights whose maps the frame has drawn, each at its layer, with the pass that drew it.
static struct {
    struct { cog_scene scene; cog_entity entity; cog_scene_pass pass; } lights[most_spots];
    uint32_t count;
    uint64_t frame;
    cog_gfx_texture maps; // that they are in
    cog_scene last_scene; // that one was drawn for, in this frame or before
} drawn;

// The layer that entity's map is drawn in, drawn.count for none.
static uint32_t find_layer(cog_entity entity) {
    uint32_t layer = 0;
    while (layer < drawn.count && !cog_entity_equal(drawn.lights[layer].entity, entity)) layer++;
    return layer;
}

// Lays out what casts in the light entity, things at detail, and adds it to drawn, at its next layer, which draw_maps
// draws: false where nothing casts.
static bool add_light(cog_scene scene, cog_entity entity, const scene_light *light, cog_scene_detail detail,
                      const cog_shadow_settings *settings, gpu_shadows *values) {
    const float border = scene_find_map_border(settings->spot_edge, settings->normal_bias);
    const scene_spot_view fitted =
        scene_fit_spot_view(light, settings->spot_near, settings->spot_widest_angle, settings->spot_size, border);
    cog_scene_pass pass = {
        .name = "depth",
        .view = fitted.view,
        .projection = fitted.projection,
        .layers = light->layers,
        .targets.depth = {.layer = drawn.count, .clear = {1}},
        .detail = detail,
        .level_choice = settings->level_choice,
        .shows_both_faces = true,
        .depth_bias = settings->constant_bias,
        .depth_bias_slope = settings->slope_bias,
    };
    if (!scene_lay_out_casters(scene, &pass, nullptr, settings->smallest_size)) return false;
    values->maps[first_spot_map + drawn.count] =
        scene_make_gpu_shadow_map(&pass.view, &pass.projection, fitted.texel);
    drawn.lights[drawn.count].scene = drawn.last_scene = scene;
    drawn.lights[drawn.count].entity = entity;
    drawn.lights[drawn.count++].pass = pass;
    return true;
}

// Draws the maps of drawn's lights from first on, or of all of them where the array had to be made anew, for picture, the
// pass of the camera that is next: what an earlier one's bindings point at may be gone.
static void draw_maps(const cog_shadow_settings *settings, const cog_scene_pass *picture, uint32_t first) {
    const cog_gfx_texture maps = scene_get_spot_maps(settings->spot_size, settings->depth_bits, drawn.count);
    if (maps.id != drawn.maps.id) first = 0;
    drawn.maps = maps;
    for (uint32_t i = first; i < drawn.count; i++) {
        drawn.lights[i].pass.targets.depth.texture = maps;
        scene_give_own_bindings(&drawn.lights[i].pass, picture);
        scene_draw(drawn.lights[i].scene, &drawn.lights[i].pass);
    }
}

// Keeps of indices, the count lights that a view sees, by their places in it, those that may cast for a camera of
// layers: how many they are. Each one's place goes into places.
static uint32_t keep_casting(const scene_lights *lights, uint32_t layers, uint32_t *indices, uint32_t count,
                             uint32_t *places) {
    uint32_t kept = 0;
    for (uint32_t place = 0; place < count && place < told_light_count; place++) {
        const scene_light *light = &lights->lights[indices[place]];
        // One with no width lights nothing.
        if (light->kind != COG_LIGHT_SPOT || !light->cast_shadows || !(light->layers & layers) || light->outer_cos >= 1)
            continue;
        indices[kept] = indices[place];
        places[kept++] = place;
    }
    return kept;
}

cog_gfx_texture scene_draw_spot_maps(cog_scene scene, cog_entity camera_entity, cog_size size,
                                     const cog_scene_pass *pass, const cog_shadow_settings *settings,
                                     gpu_shadows *values) {
    static const char call[] = "scene_draw_shadows";
    cog_world world;
    const scene_lights *lights = scene_get_lights(scene, call);
    const cog_camera *camera = scene_camera_of(scene, camera_entity, "camera", &world, call);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!camera || !scene_camera_get_view(world, camera_entity, camera, scene_camera_viewport(camera, size), &view,
                                          &projection, &position))
        return (cog_gfx_texture){};
    const uint64_t frame = platform_api->loop_frames();
    if (drawn.frame != frame) drawn.count = 0;
    drawn.frame = frame;

    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, lights->count),
             *places = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, lights->count);
    const uint32_t seen_count = scene_lights_cull(lights, cog_mat4_mul(projection, view), indices);
    const uint32_t count = keep_casting(lights, camera->layers ? camera->layers : 1, indices, seen_count, places);
    const uint32_t drawn_count = drawn.count;
    bool is_read = false;
    for (uint32_t i = 0; i < count; i++) {
        const scene_light *light = &lights->lights[indices[i]];
        const cog_entity entity = lights->entities[indices[i]];
        const uint32_t layer = find_layer(entity);
        if (layer == drawn.count &&
            (layer == most_spots || !scene_shows_receiver(scene, pass, light) ||
             !add_light(scene, entity, light, scene_get_picture_detail(scene, pass, size), settings, values)))
            continue;
        // Its map's place and 1 more, and as strong as can be.
        values->lights[places[i]] = (first_spot_map + layer + 1) | 0xffffu << 16;
        is_read = true;
    }
    if (is_read) draw_maps(settings, pass, drawn_count);
    core_api->arena_reset_to(arena, start);
    values->spot_edge[0] = (float)settings->spot_edge.samples;
    values->spot_edge[1] = settings->spot_edge.spacing;
    return is_read ? drawn.maps : (cog_gfx_texture){};
}

void scene_forget_spot_maps(cog_scene scene) {
    // Within a frame too, since none of its lights can be drawn again.
    drawn.count = 0;
    if (drawn.last_scene.id == scene.id) scene_release_spot_maps();
}
