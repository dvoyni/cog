// Shadows, linked only where cog_shadows_register is called (api.md, scene; architecture.md, Scene, Shadows): which
// light casts for a camera, its map drawn, and what the camera's colour pass reads it by, group 2's bindings 4 to 7, for
// each camera before its pass. The brightest sun that a perspective camera sees casts, by one map as far as shadows
// reach. Where none does the map bound is empty, and all is lit.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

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

// What of a camera its shadows are found by.
typedef struct seen_camera {
    cog_scene scene;
    cog_entity entity;
    cog_size size; // of its target
    uint32_t layers;
    scene_view_slice slice; // as far as shadows reach
    float scale; // of the camera's view: what a metre of the world is in it
    cog_mat4 view_projection;
} seen_camera;

// Reads entity's camera, which draws into a target of size: false for one that no sun casts for, an orthographic one,
// and while its viewport has no size.
static bool read_camera(cog_scene scene, cog_entity entity, cog_size size, seen_camera *seen) {
    static const char call[] = "scene_draw_shadows";
    cog_world world;
    const cog_camera *camera = scene_camera_of(scene, entity, "camera", &world, call);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!camera || camera->projection != COG_CAMERA_PERSPECTIVE ||
        !scene_camera_get_view(world, entity, camera, scene_camera_viewport(camera, size), &view, &projection,
                               &position))
        return false;
    const cog_vec2 planes = scene_camera_get_planes(camera);
    const float wide = 1 / projection.m[0], high = 1 / projection.m[5];
    // The planes are in the view's units, which a scaled camera's are no metres.
    const float scale = cog_vec3_length((cog_vec3){view.m[2], view.m[6], view.m[10]});
    const float to = fminf(scene_get_shadow_settings()->camera.distance, planes.y / scale);
    *seen = (seen_camera){
        .scene = scene,
        .entity = entity,
        .size = size,
        .layers = camera->layers ? camera->layers : 1,
        .slice = {.position = position,
                  .direction = cog_vec3_normalize((cog_vec3){-view.m[2], -view.m[6], -view.m[10]}),
                  .from = fminf(planes.x / scale, to),
                  .to = to,
                  .spread = wide * wide + high * high},
        .scale = scale,
        .view_projection = cog_mat4_mul(projection, view),
    };
    return true;
}

// Puts the lights that ask, but for points', before all others, where they are more than the buffer tells of.
static void put_asking_first(scene_lights *lights) {
    if (lights->count <= sizeof shadows.values.lights / sizeof *shadows.values.lights) return;
    uint32_t asking_count = 0;
    for (uint32_t i = 0; i < lights->count; i++) {
        const scene_light light = lights->lights[i];
        if (!light.cast_shadows || light.kind == COG_LIGHT_POINT) continue;
        const cog_entity entity = lights->entities[i];
        lights->lights[i] = lights->lights[asking_count];
        lights->entities[i] = lights->entities[asking_count];
        lights->lights[asking_count] = light;
        lights->entities[asking_count++] = entity;
    }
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

// Draws the map of sun for camera, and puts it into the buffer's maps at 0: false where nothing casts into it.
static bool draw_sun_map(const seen_camera *camera, const scene_light *sun) {
    // From clip space, v downwards.
    static const cog_mat4 to_uv = {{.5f, 0, 0, 0, 0, -.5f, 0, 0, 0, 0, 1, 0, .5f, .5f, 0, 1}};
    const scene_shadow_settings *settings = scene_get_shadow_settings();
    const scene_shadow_edge edge = settings->sun_edge;
    const float reach = (float)(edge.samples - 1) / 2 * edge.spacing + 1;
    // A point of the picture is moved by so much along its normal, and read so far round. And one for the whole texels.
    const float border = reach * (1 + settings->normal_bias) + 1;
    const scene_sun_view fitted = scene_fit_sun_view(&camera->slice, sun->direction, settings->sun_size, border);
    cog_scene_pass pass = {
        .name = "depth",
        .view = fitted.view,
        .projection = fitted.projection,
        .layers = sun->layers,
        .targets.depth = {.texture = scene_get_sun_maps(settings->sun_size), .clear = {1}},
        .detail = scene_camera_get_detail(camera->scene, camera->entity, camera->size),
        .shows_both_faces = true,
        .depth_bias = settings->constant_bias,
        .depth_bias_slope = settings->slope_bias,
    };
    shadows.sun_scene = camera->scene;
    if (!scene_draw_casters(camera->scene, &pass)) return false;
    shadows.values.maps[0] = (gpu_shadow_map){
        .from_world = cog_mat4_mul(to_uv, cog_mat4_mul(pass.projection, pass.view)),
        .texel = fitted.texel,
    };
    return true;
}

// Draws the map of the sun that casts for the camera entity, and says in the buffer which light it is: false where none
// casts a shadow.
static bool draw_sun(cog_scene scene, cog_entity entity, cog_size size) {
    scene_lights *lights = scene_get_lights(scene, "scene_draw_shadows");
    put_asking_first(lights);
    seen_camera camera;
    uint32_t sun;
    if (!read_camera(scene, entity, size, &camera) || !find_brightest_sun(lights, camera.layers, &sun)) return false;
    const uint32_t place = find_place(lights, &camera, sun);
    gpu_shadows *values = &shadows.values;
    if (place >= sizeof values->lights / sizeof *values->lights || !draw_sun_map(&camera, &lights->lights[sun]))
        return false;
    // Its first map's place and 1 more, 1, and as strong as can be.
    values->lights[place] = 1 | 0xffffu << 16;
    const scene_shadow_settings *settings = scene_get_shadow_settings();
    for (int i = 0; i < 4; i++) values->cascade_ends[i] = camera.slice.to * camera.scale;
    values->cascade_count = 1;
    values->distance_fade = settings->camera.distance_fade;
    values->normal_bias = settings->normal_bias;
    values->sun_edge[0] = (float)settings->sun_edge.samples;
    values->sun_edge[1] = settings->sun_edge.spacing;
    return true;
}

// Draws the maps that camera's picture reads, and has pass, its colour pass, read them.
static void draw_shadows(cog_scene scene, cog_entity camera, cog_size size, cog_scene_pass *pass) {
    make_shared();
    memset(shadows.values.lights, 0, sizeof shadows.values.lights);
    const bool has_sun = draw_sun(scene, camera, size);
    for (uint32_t i = pass->binding_count; i < 4; i++) pass->bindings[i] = (cog_gfx_bind){};
    pass->bindings[4] = (cog_gfx_bind){.data = COG_BYTES(shadows.values)};
    pass->bindings[5] = (cog_gfx_bind){
        .texture = has_sun ? scene_get_sun_maps(scene_get_shadow_settings()->sun_size) : shadows.empty};
    pass->bindings[6] = (cog_gfx_bind){.texture = shadows.empty};
    pass->bindings[7] = (cog_gfx_bind){.sampler = shadows.sampler};
    pass->binding_count = 8;
    pass->is_shadowed = true;
}

static void forget_scene(cog_scene scene) {
    if (shadows.sun_scene.id == scene.id) scene_release_sun_maps();
}

static void release(void) {
    scene_release_sun_maps();
    gfx_api->texture_destroy(shadows.empty);
    gfx_api->sampler_destroy(shadows.sampler);
    shadows.empty = (cog_gfx_texture){};
}

void cog_shadows_register(void) {
    scene_fill_shadow_hooks(&(scene_shadow_hooks){shadows_wgsl, draw_shadows, forget_scene, release});
}
