// Lights: entities carrying the game's cog_light, collected by each update into world space with their defaults
// applied, from the world transforms it derived, unless their entities are not shown, and culled per view by range
// (api.md, scene; architecture.md, Scene, Lights). Shading by them is the shaders'; a light's layers apply per entity
// there, since one array serves every entity of a view.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

constexpr float default_intensity = 1, default_range = 10;
constexpr float default_inner_degrees = 30, default_outer_degrees = 45;

const cog_entity *scene_get_visible_lights(cog_scene scene, cog_entity camera, uint32_t *count) {
    static const char call[] = "scene_api->get_visible_lights";
    if (count) *count = 0;
    cog_world world;
    scene_lights *lights = scene_get_lights(scene, call);
    if (!lights || !scene_camera_of(scene, camera, "camera", &world, call)) return nullptr;
    // A camera given after the last update has none listed yet.
    for (uint32_t i = 0; i < lights->camera_count; i++) {
        if (!cog_entity_equal(lights->cameras[i], camera)) continue;
        if (count) *count = lights->visible_counts[i];
        return lights->visible_counts[i] ? lights->visible + (size_t)i * lights->count : nullptr;
    }
    return nullptr;
}

void scene_lights_free(scene_lights *l) {
    core_api->free(l->lights);
    core_api->free(l->entities);
    core_api->free(l->cameras);
    core_api->free(l->visible_counts);
    core_api->free(l->visible);
}

// value, or fallback for 0.
static float or_default(float value, float fallback) {
    return value ? value : fallback;
}

// light on its entity of world transform world, in world space with its defaults applied.
static scene_light in_world(const cog_light *light, cog_mat4 world) {
    cog_vec3 color = light->color;
    if (!color.x && !color.y && !color.z) color = (cog_vec3){1, 1, 1};
    return (scene_light){
        .position = {world.m[12], world.m[13], world.m[14]},
        .kind = light->type,
        .direction = cog_vec3_normalize(cog_mat4_transform_direction(world, (cog_vec3){0, 0, -1})),
        .range = or_default(light->range, default_range),
        .color = color,
        .intensity = or_default(light->intensity, default_intensity),
        .inner_cos = cosf(or_default(light->inner_angle, cog_deg_to_rad(default_inner_degrees))),
        .outer_cos = cosf(or_default(light->outer_angle, cog_deg_to_rad(default_outer_degrees))),
        .layers = light->layers ? light->layers : 1,
        .cast_shadows = light->cast_shadows,
    };
}

void scene_lights_collect(scene_lights *l, cog_query query) {
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    if (count > l->capacity) {
        l->capacity = count;
        l->lights = core_api->realloc(l->lights, l->capacity * sizeof *l->lights);
        l->entities = core_api->realloc(l->entities, l->capacity * sizeof *l->entities);
    }
    l->count = 0;
    l->camera_count = 0;
    bool is_asking = false;
    uint32_t asking_count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = cog_chunk_ids(&chunks[i]);
        const cog_light *light = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *world = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            // Shown or not, so that shaders compile before a lamp is lit. A point light's asking is ignored.
            const bool asks = light[row].cast_shadows && light[row].type != COG_LIGHT_POINT;
            is_asking |= asks;
            // An entity not shown, its own or an ancestor's visibility hiding it, switches its light off.
            if (!world[row].shown) continue;
            uint32_t place = l->count++;
            if (asks) {
                l->entities[place] = l->entities[asking_count];
                l->lights[place] = l->lights[asking_count];
                place = asking_count++;
            }
            l->entities[place] = ids[row];
            l->lights[place] = in_world(&light[row], world[row].matrix);
        }
    }
    if (!is_asking || l->has_asked_for_shadows) return;
    l->has_asked_for_shadows = true;
    scene_check_shadows_registered();
}

uint32_t scene_lights_cull(const scene_lights *l, cog_mat4 view_projection, uint32_t *indices) {
    scene_frustum f = scene_frustum_of(view_projection);
    uint32_t count = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        const scene_light *light = &l->lights[i];
        if (light->kind == COG_LIGHT_DIRECTIONAL || scene_frustum_reaches_sphere(&f, light->position, light->range))
            indices[count++] = i;
    }
    return count;
}

void scene_lights_keep_visible(scene_lights *l, cog_entity camera_entity, cog_mat4 view_projection) {
    if (l->camera_count == l->camera_capacity) {
        l->camera_capacity = l->camera_capacity ? l->camera_capacity * 2 : 4;
        l->cameras = core_api->realloc(l->cameras, l->camera_capacity * sizeof *l->cameras);
        l->visible_counts = core_api->realloc(l->visible_counts, l->camera_capacity * sizeof *l->visible_counts);
    }
    size_t visible_needed = (size_t)(l->camera_count + 1) * l->count;
    if (visible_needed > l->visible_capacity) {
        l->visible_capacity = (uint32_t)visible_needed * 2;
        l->visible = core_api->realloc(l->visible, l->visible_capacity * sizeof *l->visible);
    }
    uint32_t camera = l->camera_count++;
    cog_entity *visible = l->visible + (size_t)camera * l->count;
    cog_arena *arena = core_api->get_thread_arena();
    size_t start = core_api->arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, l->count);
    uint32_t count = scene_lights_cull(l, view_projection, indices);
    for (uint32_t i = 0; i < count; i++) visible[i] = l->entities[indices[i]];
    core_api->arena_reset_to(arena, start);
    l->cameras[camera] = camera_entity;
    l->visible_counts[camera] = count;
}
