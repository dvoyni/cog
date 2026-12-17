// Lights: entities carrying the game's cog_light, collected by each update into world space with their defaults
// applied, from the world transforms it derived, unless their entities are not shown, and culled per view by range
// (api.md, scene; architecture.md, Scene, Lights). Shading by them is the shaders'; a light's layers apply per entity
// there, since one array serves every entity of a view.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>

constexpr float default_intensity = 1, default_range = 10;
constexpr float default_inner_degrees = 30, default_outer_degrees = 45;

void cog_legacy_node_set_light(cog_legacy_node node, const cog_light *light) {
    cog_scene_node_write(node, COG_LIGHT, light, __func__);
}

const cog_light *cog_legacy_node_get_light(cog_legacy_node node) {
    return cog_scene_node_get(node, COG_LIGHT, __func__);
}

const cog_entity *cog_scene_get_visible_lights(cog_scene scene, cog_entity camera, uint32_t *count) {
    static const char call[] = "cog_scene_get_visible_lights";
    if (count) *count = 0;
    cog_world world;
    cog_scene_lights *lights = cog_scene_get_lights(scene, call);
    if (!lights || !cog_scene_camera_of(scene, camera, "camera", &world, call)) return nullptr;
    // A camera given after the last update has none listed yet.
    for (uint32_t i = 0; i < lights->camera_count; i++) {
        if (!cog_scene_same_entity(lights->cameras[i], camera)) continue;
        if (count) *count = lights->visible_counts[i];
        return lights->visible_counts[i] ? lights->visible + (size_t)i * lights->count : nullptr;
    }
    return nullptr;
}

void cog_scene_lights_free(cog_scene_lights *l) {
    cog_free(l->lights);
    cog_free(l->entities);
    cog_free(l->cameras);
    cog_free(l->visible_counts);
    cog_free(l->visible);
}

// value, or fallback for 0.
static float or_default(float value, float fallback) {
    return value ? value : fallback;
}

// light on its entity of world transform world, in world space with its defaults applied.
static cog_scene_light in_world(const cog_light *light, cog_mat4 world) {
    cog_vec3 color = light->color;
    if (!color.x && !color.y && !color.z) color = (cog_vec3){1, 1, 1};
    return (cog_scene_light){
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

void cog_scene_lights_collect(cog_scene_lights *l, cog_query query) {
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = cog_query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    if (count > l->capacity) {
        l->capacity = count;
        l->lights = cog_realloc(l->lights, l->capacity * sizeof *l->lights);
        l->entities = cog_realloc(l->entities, l->capacity * sizeof *l->entities);
    }
    l->count = 0;
    l->camera_count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = ecs_chunk_ids(chunks[i].base);
        const cog_light *light = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *world = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            // An entity not shown, its own or an ancestor's visibility hiding it, switches its light off.
            if (!world[row].shown) continue;
            l->entities[l->count] = ids[row];
            l->lights[l->count++] = in_world(&light[row], world[row].matrix);
        }
    }
}

uint32_t cog_scene_lights_cull(const cog_scene_lights *l, cog_mat4 view_projection, uint32_t *indices) {
    cog_scene_frustum f = cog_scene_frustum_of(view_projection);
    uint32_t count = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        const cog_scene_light *light = &l->lights[i];
        if (light->kind == COG_LIGHT_DIRECTIONAL || cog_scene_frustum_reaches_sphere(&f, light->position, light->range))
            indices[count++] = i;
    }
    return count;
}

void cog_scene_lights_keep_visible(cog_scene_lights *l, cog_entity camera_entity, cog_mat4 view_projection) {
    if (l->camera_count == l->camera_capacity) {
        l->camera_capacity = l->camera_capacity ? l->camera_capacity * 2 : 4;
        l->cameras = cog_realloc(l->cameras, l->camera_capacity * sizeof *l->cameras);
        l->visible_counts = cog_realloc(l->visible_counts, l->camera_capacity * sizeof *l->visible_counts);
    }
    size_t visible_needed = (size_t)(l->camera_count + 1) * l->count;
    if (visible_needed > l->visible_capacity) {
        l->visible_capacity = (uint32_t)visible_needed * 2;
        l->visible = cog_realloc(l->visible, l->visible_capacity * sizeof *l->visible);
    }
    uint32_t camera = l->camera_count++;
    cog_entity *visible = l->visible + (size_t)camera * l->count;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, l->count);
    uint32_t count = cog_scene_lights_cull(l, view_projection, indices);
    for (uint32_t i = 0; i < count; i++) visible[i] = l->entities[indices[i]];
    cog_arena_reset_to(arena, start);
    l->cameras[camera] = camera_entity;
    l->visible_counts[camera] = count;
}
