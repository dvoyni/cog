// Shadows, linked only where cog_shadows_register is called (api.md, scene; architecture.md, Scene, Shadows): which
// light casts for a camera, its maps drawn, and what the camera's colour pass reads them by, group 2's bindings 4 to 7,
// for each camera before its pass. The brightest sun that a camera sees casts, by a map for each cascade, and by one for
// an orthographic camera, and so do the spot lights that it sees (shadow_spots.c), each where the camera shows anything
// that it lights and that reads shadows. Where none does the map bound is empty, and all is lit.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

#include <math.h>
#include <string.h>

static const char shadows_wgsl[] = {
#embed <scene/builtin/wgsl/shadows.wgsl>
    , 0};

// Where the one map of an orthographic camera ends along its view: past any place, and a number that the fade before it
// can be worked out from.
constexpr float no_end = 1e30f;

// What every game's cameras share. The main thread's.
static struct {
    cog_shadow_settings settings; // the frame's, whatever is set while it is drawn
    uint64_t settings_frame;      // that it was read in, 0 for none
    gpu_shadows values;
    cog_scene sun_scene; // that the sun's maps were last drawn of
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

// The shadows that entity's camera shows, its own or the game's: false for all zeros, which are none of any light's.
static bool read_camera_shadows(cog_scene scene, cog_entity entity, cog_camera_shadows *shown) {
    const cog_world world = scene_get_world(scene, "scene_draw_shadows");
    const cog_camera_shadows *own = ecs_api->entity_read(world, entity, scene_components.camera_shadows);
    *shown = own ? *own : shadows.settings.camera;
    if (!memcmp(shown, &(cog_camera_shadows){}, sizeof *shown)) return false;
    if (own) *shown = scene_clamp_camera_shadows(*own);
    return true;
}

// What of a camera its shadows are found by.
typedef struct seen_camera {
    cog_scene scene;
    cog_entity entity;
    cog_size size; // of its target
    uint32_t layers;
    scene_view_slice slice; // as far as a sun's shadows reach, or all of an orthographic view
    float scale; // of the camera's view: what a metre of the world is in it
    cog_mat4 view_projection;
} seen_camera;

// Reads entity's camera, which draws into a target of size, its suns' shadows reaching distance: false while its
// viewport has no size.
static bool read_camera(cog_scene scene, cog_entity entity, cog_size size, float distance, seen_camera *seen) {
    static const char call[] = "scene_draw_shadows";
    cog_world world;
    const cog_camera *camera = scene_camera_of(scene, entity, "camera", &world, call);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!camera ||
        !scene_camera_get_view(world, entity, camera, scene_camera_viewport(camera, size), &view, &projection,
                               &position))
        return false;
    const cog_vec2 planes = scene_camera_get_planes(camera);
    // The planes are in the view's units, which a scaled camera's are no metres. Its width is taken into the world.
    const float scale = cog_vec3_length((cog_vec3){view.m[2], view.m[6], view.m[10]});
    const bool is_orthographic = camera->projection == COG_CAMERA_ORTHOGRAPHIC;
    const float far = planes.y / scale, widened = is_orthographic ? 1 : scale;
    const cog_mat4 placed = cog_mat4_invert(view);
    const cog_vec3 side = cog_vec3_scale((cog_vec3){placed.m[0], placed.m[1], placed.m[2]}, widened / projection.m[0]);
    const cog_vec3 up = cog_vec3_scale((cog_vec3){placed.m[4], placed.m[5], placed.m[6]}, widened / projection.m[5]);
    *seen = (seen_camera){
        .scene = scene,
        .entity = entity,
        .size = size,
        .layers = camera->layers ? camera->layers : 1,
        .slice = {.is_orthographic = is_orthographic,
                  .position = position,
                  .direction = cog_vec3_normalize((cog_vec3){-view.m[2], -view.m[6], -view.m[10]}),
                  .side = side,
                  .up = up,
                  .from = planes.x / scale,
                  .to = is_orthographic ? far : fminf(distance, far),
                  .spread = cog_vec3_dot(side, side) + cog_vec3_dot(up, up)},
        .scale = scale,
        .view_projection = cog_mat4_mul(projection, view),
    };
    return true;
}

// The brightest directional light of lights that asks and shares one of layers, of two alike the one whose entity has
// the lower index, by its place in lights: false for none.
static bool find_brightest_sun(const scene_lights *lights, uint32_t layers, uint32_t *found) {
    float brightest = -INFINITY;
    for (uint32_t i = 0; i < lights->count; i++) {
        const scene_light *light = &lights->lights[i];
        if (light->kind != COG_LIGHT_DIRECTIONAL || !light->cast_shadows || !(light->layers & layers)) continue;
        const float brightness = light->intensity * fmaxf(light->color.x, fmaxf(light->color.y, light->color.z));
        if (brightness < brightest ||
            (brightness == brightest && lights->entities[i].index > lights->entities[*found].index))
            continue;
        brightest = brightness;
        *found = i;
    }
    return brightest > -INFINITY;
}

// The place among the lights that camera's view sees of the one at index in lights.
static uint32_t find_place(const scene_lights *lights, const seen_camera *camera, uint32_t index) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, lights->count);
    const uint32_t count = scene_lights_cull(lights, camera->view_projection, indices);
    uint32_t place = 0;
    while (place < count && indices[place] != index) place++;
    core_api->arena_reset_to(arena, start);
    return place;
}

// Draws the map of sun for cascade, a part of what camera sees, of what casts up to caster_distance before it, 0 for
// however far, into the layer of maps at place, and puts it into the buffer's maps there. Where nothing casts
// into it none is drawn, what is put there has all lit, and it is false.
static bool draw_cascade(const seen_camera *camera, const scene_light *sun, const scene_view_slice *cascade,
                         float caster_distance, cog_gfx_texture maps, uint32_t place) {
    const cog_shadow_settings *settings = &shadows.settings;
    // One more for the whole texels.
    const float border = scene_find_map_border(settings->sun_edge, settings->normal_bias) + 1;
    const scene_sun_view fitted = scene_fit_sun_view(cascade, sun->direction, settings->sun_size, border);
    cog_scene_pass pass = {
        .name = "depth",
        .view = fitted.view,
        .projection = fitted.projection,
        .layers = sun->layers,
        .targets.depth = {.texture = maps, .layer = place, .clear = {1}},
        .detail = scene_camera_get_detail(camera->scene, camera->entity, camera->size),
        .level_choice = settings->level_choice,
        .shows_both_faces = true,
        .depth_bias = settings->constant_bias,
        .depth_bias_slope = settings->slope_bias,
    };
    // By a matrix of zeros every point is lit, whatever the layer holds.
    shadows.values.maps[place] = (gpu_shadow_map){};
    if (!scene_draw_casters(camera->scene, &pass, caster_distance ? fitted.toward + caster_distance : INFINITY,
                            settings->smallest_size))
        return false;
    shadows.values.maps[place] = scene_make_gpu_shadow_map(&pass.view, &pass.projection, fitted.texel);
    return true;
}

// Finds the parts of what camera, whose picture pass draws, sees that sun has a map for by shown, and counts them: its
// cascades, or an orthographic camera's one part, where all that may show a shadow stands. 0 where nothing may.
static uint32_t find_cascades(const seen_camera *camera, const cog_scene_pass *pass, const scene_light *sun,
                              const cog_camera_shadows *shown, scene_view_slice cascades[4]) {
    if (!camera->slice.is_orthographic) {
        const uint32_t count = scene_cut_cascades(&camera->slice, shown, cascades);
        return count && scene_shows_receiver(camera->scene, pass, sun) ? count : 0;
    }
    scene_view_slice *seen = &cascades[0];
    *seen = camera->slice;
    return shown->cascades && shown->distance > 0 &&
           scene_find_receivers(camera->scene, pass, sun, (cog_ray){seen->position, seen->direction}, seen->side,
                                seen->up, &seen->from, &seen->to);
}

// Draws the maps of the sun that casts for the camera entity, whose picture pass draws and which shows the shadows shown,
// and says in the buffer which light it is: the sun's maps, 0 where none casts a shadow.
static cog_gfx_texture draw_sun(cog_scene scene, cog_entity entity, cog_size size, const cog_scene_pass *pass,
                                const cog_camera_shadows *shown) {
    const scene_lights *lights = scene_get_lights(scene, "scene_draw_shadows");
    seen_camera camera;
    uint32_t sun;
    if (!read_camera(scene, entity, size, shown->distance, &camera) ||
        !find_brightest_sun(lights, camera.layers, &sun))
        return (cog_gfx_texture){};
    const cog_shadow_settings *settings = &shadows.settings;
    scene_view_slice cascades[4];
    const uint32_t place = find_place(lights, &camera, sun);
    gpu_shadows *values = &shadows.values;
    if (place >= sizeof values->lights / sizeof *values->lights) return (cog_gfx_texture){};
    const uint32_t count = find_cascades(&camera, pass, &lights->lights[sun], shown, cascades);
    if (!count) return (cog_gfx_texture){};
    const uint32_t layers = camera.slice.is_orthographic ? 1 : shown->cascades;
    const cog_gfx_texture maps = scene_get_sun_maps(settings->sun_size, settings->depth_bits, layers);
    shadows.sun_scene = scene;
    bool is_drawn = false;
    for (uint32_t i = 0; i < count; i++)
        is_drawn |= draw_cascade(&camera, &lights->lights[sun], &cascades[i], shown->caster_distance, maps, i);
    if (!is_drawn) return (cog_gfx_texture){};
    // Its first map's place and 1 more, 1, and as strong as can be.
    values->lights[place] = 1 | 0xffffu << 16;
    for (uint32_t i = 0; i < 4; i++)
        values->cascade_ends[i] =
            camera.slice.is_orthographic ? no_end : cascades[i < count ? i : count - 1].to * camera.scale;
    values->cascade_count = count;
    values->cascade_blend = shown->cascade_blend;
    values->distance_fade = shown->distance_fade;
    values->sun_edge[0] = (float)settings->sun_edge.samples;
    values->sun_edge[1] = settings->sun_edge.spacing;
    return maps;
}

// Draws the maps that camera's picture reads, and has pass, its colour pass, read them.
static void draw_shadows(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass) {
    const uint64_t frame = platform_api->loop_frames();
    if (shadows.settings_frame != frame) {
        const uint32_t cascades = shadows.settings.camera.cascades;
        shadows.settings = scene_load_shadow_settings();
        // They only grow, for the camera with the most cascades, so this is how they get fewer.
        if (shadows.settings.camera.cascades != cascades) scene_release_sun_maps();
        shadows.settings_frame = frame;
    }
    make_shared();
    memset(shadows.values.lights, 0, sizeof shadows.values.lights);
    shadows.values.normal_bias = shadows.settings.normal_bias;
    cog_camera_shadows shown;
    cog_gfx_texture sun_maps = {}, spot_maps = {};
    if (read_camera_shadows(scene, camera, &shown)) {
        sun_maps = draw_sun(scene, camera, size, pass, &shown);
        spot_maps = scene_draw_spot_maps(scene, camera, size, pass, &shadows.settings, &shadows.values);
    }
    for (uint32_t i = pass->binding_count; i < 4; i++) pass->bindings[i] = (cog_gfx_bind){};
    pass->bindings[4] = (cog_gfx_bind){.data = COG_BYTES(shadows.values)};
    pass->bindings[5] = (cog_gfx_bind){.texture = sun_maps.id ? sun_maps : shadows.empty};
    pass->bindings[6] = (cog_gfx_bind){.texture = spot_maps.id ? spot_maps : shadows.empty};
    pass->bindings[7] = (cog_gfx_bind){.sampler = shadows.sampler};
    pass->binding_count = 8;
    pass->is_shadowed = true;
}

static void forget_scene(cog_scene scene) {
    if (shadows.sun_scene.id == scene.id) scene_release_sun_maps();
    scene_forget_spot_maps(scene);
}

static void release(void) {
    scene_release_sun_maps();
    scene_release_spot_maps();
    gfx_api->texture_destroy(shadows.empty);
    gfx_api->sampler_destroy(shadows.sampler);
    shadows.empty = (cog_gfx_texture){};
}

void cog_shadows_register(void) {
    scene_fill_shadow_hooks(&(scene_shadow_hooks){
        .wgsl = shadows_wgsl,
        .set_settings = scene_store_shadow_settings,
        .get_settings = scene_load_shadow_settings,
        .draw = draw_shadows,
        .forget_scene = forget_scene,
        .release = release,
    });
}
