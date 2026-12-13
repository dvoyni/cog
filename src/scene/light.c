// Lights: an attachment kind whose record is a copy of the game's cog_light, collected by each prepare into world space
// with its defaults applied, unless a hidden node switches it off, and culled per view by range (api.md, scene; architecture.md, Scene, Lights). Shading by
// them is the shaders'; a light's layers apply per node there, since one array serves every node of a view.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>

constexpr float default_intensity = 1, default_range = 10;
constexpr float default_inner_degrees = 30, default_outer_degrees = 45;

void cog_node_set_light(cog_node node, const cog_light *light) {
    if (!light) {
        cog_scene_detach(node, COG_SCENE_LIGHT, __func__);
        return;
    }
    cog_light *record = cog_scene_attach(node, COG_SCENE_LIGHT, __func__);
    if (record) *record = *light;
}

const cog_light *cog_node_get_light(cog_node node) {
    return cog_scene_get_record(node, COG_SCENE_LIGHT, __func__);
}

const cog_node *cog_scene_get_visible_lights(cog_scene scene, cog_node camera_node, uint32_t *count) {
    static const char call[] = "cog_scene_get_visible_lights";
    if (count) *count = 0;
    cog_scene_lights *lights = cog_scene_get_lights(scene, call);
    if (!lights || !camera_node.id) return nullptr;
    if (!cog_scene_get_record(camera_node, COG_SCENE_CAMERA, call)) {
        if (cog_node_is_valid(camera_node)) cog_fail_at_call(call, "camera_node has no camera");
        return nullptr;
    }
    if (cog_node_get_scene(camera_node).id != scene.id) {
        cog_fail_at_call(call, "camera_node is in another scene");
        return nullptr;
    }
    // A camera given after the last prepare has none listed yet.
    for (uint32_t i = 0; i < lights->camera_count; i++) {
        if (lights->cameras[i].id != camera_node.id) continue;
        if (count) *count = lights->visible_counts[i];
        return lights->visible_counts[i] ? lights->visible + (size_t)i * lights->count : nullptr;
    }
    return nullptr;
}

void cog_scene_lights_free(cog_scene_lights *l) {
    cog_free(l->lights);
    cog_free(l->nodes);
    cog_free(l->cameras);
    cog_free(l->visible_counts);
    cog_free(l->visible);
}

// value, or fallback for 0.
static float or_default(float value, float fallback) {
    return value ? value : fallback;
}

// light on its node of world transform world, in world space with its defaults applied.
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

void cog_scene_lights_collect(cog_scene_lights *l, const cog_scene_table *table, uint32_t camera_count) {
    if (table->count > l->capacity) {
        l->capacity = table->count;
        l->lights = cog_realloc(l->lights, l->capacity * sizeof *l->lights);
        l->nodes = cog_realloc(l->nodes, l->capacity * sizeof *l->nodes);
    }
    if (camera_count > l->camera_capacity) {
        l->camera_capacity = camera_count;
        l->cameras = cog_realloc(l->cameras, l->camera_capacity * sizeof *l->cameras);
        l->visible_counts = cog_realloc(l->visible_counts, l->camera_capacity * sizeof *l->visible_counts);
    }
    uint32_t visible = camera_count * table->count;
    if (visible > l->visible_capacity) {
        l->visible_capacity = visible;
        l->visible = cog_realloc(l->visible, l->visible_capacity * sizeof *l->visible);
    }
    l->count = 0;
    l->camera_count = 0;
    const cog_light *records = (const cog_light *)table->records;
    for (uint32_t i = 0; i < table->count; i++) {
        // A hidden node, or one under a hidden node, switches its light off.
        if (!cog_scene_node_shown(table->nodes[i])) continue;
        l->nodes[l->count] = table->nodes[i];
        l->lights[l->count++] = in_world(&records[i], cog_node_get_world_transform(table->nodes[i]));
    }
}

// A view's frustum: its six planes, each a normal pointing inwards, of unit length, and its offset.
typedef struct frustum {
    float planes[6][4];
} frustum;

// The frustum of view_projection, whose clip space has depth 0 to 1.
static frustum frustum_of(cog_mat4 view_projection) {
    const float *m = view_projection.m;
    frustum f;
    // From the matrix's rows, row r being m[r], m[4 + r], m[8 + r], m[12 + r] in its column-major elements.
    for (int c = 0; c < 4; c++) {
        float x = m[c * 4], y = m[c * 4 + 1], z = m[c * 4 + 2], w = m[c * 4 + 3];
        f.planes[0][c] = w + x; // left
        f.planes[1][c] = w - x; // right
        f.planes[2][c] = w + y; // bottom
        f.planes[3][c] = w - y; // top
        f.planes[4][c] = z;     // near
        f.planes[5][c] = w - z; // far
    }
    for (int i = 0; i < 6; i++) {
        float *p = f.planes[i], length = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        if (length)
            for (int c = 0; c < 4; c++) p[c] /= length;
    }
    return f;
}

// Whether a sphere at center of radius reaches f: it lies on no plane's outer side.
static bool reaches(const frustum *f, cog_vec3 center, float radius) {
    for (int i = 0; i < 6; i++) {
        const float *p = f->planes[i];
        if (p[0] * center.x + p[1] * center.y + p[2] * center.z + p[3] < -radius) return false;
    }
    return true;
}

uint32_t cog_scene_lights_cull(const cog_scene_lights *l, cog_mat4 view_projection, uint32_t *indices) {
    frustum f = frustum_of(view_projection);
    uint32_t count = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        const cog_scene_light *light = &l->lights[i];
        if (light->kind == COG_LIGHT_DIRECTIONAL || reaches(&f, light->position, light->range)) indices[count++] = i;
    }
    return count;
}

void cog_scene_lights_keep_visible(cog_scene_lights *l, cog_node camera_node, cog_mat4 view_projection) {
    uint32_t camera = l->camera_count++;
    cog_node *visible = l->visible + (size_t)camera * l->count;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, l->count);
    uint32_t count = cog_scene_lights_cull(l, view_projection, indices);
    for (uint32_t i = 0; i < count; i++) visible[i] = l->nodes[indices[i]];
    cog_arena_reset_to(arena, start);
    l->cameras[camera] = camera_node;
    l->visible_counts[camera] = count;
}
