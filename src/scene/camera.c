// Cameras: an attachment kind whose record is a copy of the game's cog_camera, a scene's cameras sorted by order, and a
// camera's viewport and projection over a target (api.md, scene; architecture.md, Scene).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <string.h>

constexpr float default_fov_y_degrees = 60, default_near = 0.1f, default_far = 1000.0f;
constexpr float default_ortho_near = -1000.0f, default_ortho_far = 1000.0f;

void cog_node_set_camera(cog_node node, const cog_camera *camera) {
    if (!camera) {
        cog_scene_detach(node, COG_SCENE_CAMERA, __func__);
        return;
    }
    cog_camera *record = cog_scene_attach(node, COG_SCENE_CAMERA, __func__);
    if (record) *record = *camera;
}

const cog_camera *cog_node_get_camera(cog_node node) {
    return cog_scene_get_record(node, COG_SCENE_CAMERA, __func__);
}

void cog_scene_cameras_free(cog_scene_cameras *cameras) {
    if (cameras->arena) cog_arena_destroy(cameras->arena);
}

void cog_scene_cameras_sort(cog_scene_cameras *cameras, const cog_scene_table *table, bool reset) {
    if (reset) {
        if (cameras->arena) cog_arena_reset(cameras->arena);
        *cameras = (cog_scene_cameras){.arena = cameras->arena};
    }
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    // An insertion sort, stable, as cameras are few.
    const cog_camera *records = (const cog_camera *)table->records;
    uint32_t *order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, table->count);
    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t at = i;
        for (; at > 0 && records[order[at - 1]].order > records[i].order; at--) order[at] = order[at - 1];
        order[at] = i;
    }
    cog_node *sorted = COG_ARENA_ALLOC_ARRAY(arena, cog_node, table->count);
    for (uint32_t i = 0; i < table->count; i++) sorted[i] = table->nodes[order[i]];
    size_t size = table->count * sizeof *sorted;
    if (cameras->count != table->count || (size && memcmp(cameras->nodes, sorted, size))) {
        if (!cameras->arena) cameras->arena = cog_arena_create(1024);
        void *nodes = size ? cog_arena_alloc(cameras->arena, size, alignof(cog_node)) : nullptr;
        cameras->nodes = size ? memcpy(nodes, sorted, size) : nullptr;
        cameras->count = table->count;
    }
    cog_arena_reset_to(arena, start);
}

const cog_node *cog_scene_get_cameras(cog_scene scene, uint32_t *count) {
    const cog_scene_table *table = cog_scene_get_table(scene, COG_SCENE_CAMERA, __func__);
    cog_scene_cameras *cameras = table ? cog_scene_get_camera_list(scene, __func__) : nullptr;
    if (cameras) cog_scene_cameras_sort(cameras, table, false);
    if (count) *count = cameras ? cameras->count : 0;
    return cameras ? cameras->nodes : nullptr;
}

cog_rect cog_scene_camera_viewport(const cog_camera *camera, cog_size size) {
    cog_rect v = camera->viewport;
    if (!v.x && !v.y && !v.w && !v.h) return (cog_rect){0, 0, (float)size.w, (float)size.h};
    float left = roundf(fminf(fmaxf(v.x, 0), 1) * size.w), top = roundf(fminf(fmaxf(v.y, 0), 1) * size.h);
    float right = roundf(fminf(fmaxf(v.x + v.w, 0), 1) * size.w);
    float bottom = roundf(fminf(fmaxf(v.y + v.h, 0), 1) * size.h);
    return (cog_rect){left, top, fmaxf(right - left, 0), fmaxf(bottom - top, 0)};
}

cog_mat4 cog_scene_camera_projection(const cog_camera *camera, float width, float height) {
    if (camera->projection == COG_CAMERA_ORTHOGRAPHIC) {
        float visible_height = camera->height ? camera->height : height;
        float half_width = visible_height * width / height / 2, half_height = visible_height / 2;
        return cog_mat4_ortho(-half_width, half_width, -half_height, half_height,
                              camera->near_plane ? camera->near_plane : default_ortho_near,
                              camera->far_plane ? camera->far_plane : default_ortho_far);
    }
    return cog_mat4_perspective(camera->fov_y ? camera->fov_y : cog_deg_to_rad(default_fov_y_degrees), width / height,
                                camera->near_plane ? camera->near_plane : default_near,
                                camera->far_plane ? camera->far_plane : default_far);
}
