// Cameras: an attachment kind whose component is the game's cog_camera and whose record is the size of its last
// render's target, a scene's cameras sorted by order, a camera's viewport and projection over a target, and its rays
// and target pixels over the target of its last render (api.md, scene; architecture.md, Scene, Cameras).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <string.h>

constexpr float default_fov_y_degrees = 60, default_near = 0.1f, default_far = 1000.0f;
constexpr float default_ortho_near = -1000.0f, default_ortho_far = 1000.0f;

void cog_legacy_node_set_camera(cog_legacy_node node, const cog_camera *camera) {
    if (!camera) {
        cog_scene_detach(node, COG_SCENE_CAMERA, __func__);
        return;
    }
    if (cog_scene_attach(node, COG_SCENE_CAMERA, __func__)) cog_scene_node_write(node, COG_CAMERA, camera, __func__);
}

const cog_camera *cog_legacy_node_get_camera(cog_legacy_node node) {
    return cog_scene_node_get(node, COG_CAMERA, __func__);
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
    uint32_t *order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, table->count);
    int32_t *orders = COG_ARENA_ALLOC_ARRAY(arena, int32_t, table->count);
    for (uint32_t i = 0; i < table->count; i++) {
        const cog_camera *camera = cog_scene_node_read(table->nodes[i], COG_CAMERA);
        orders[i] = camera ? camera->order : 0;
        uint32_t at = i;
        for (; at > 0 && orders[order[at - 1]] > orders[i]; at--) order[at] = order[at - 1];
        order[at] = i;
    }
    cog_legacy_node *sorted = COG_ARENA_ALLOC_ARRAY(arena, cog_legacy_node, table->count);
    for (uint32_t i = 0; i < table->count; i++) sorted[i] = table->nodes[order[i]];
    size_t size = table->count * sizeof *sorted;
    if (cameras->count != table->count || (size && memcmp(cameras->nodes, sorted, size))) {
        if (!cameras->arena) cameras->arena = cog_arena_create(1024);
        void *nodes = size ? cog_arena_alloc(cameras->arena, size, alignof(cog_legacy_node)) : nullptr;
        cameras->nodes = size ? memcpy(nodes, sorted, size) : nullptr;
        cameras->count = table->count;
    }
    cog_arena_reset_to(arena, start);
}

const cog_legacy_node *cog_scene_get_cameras(cog_scene scene, uint32_t *count) {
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

// camera_node's viewport in the target of its last render, its projection over that viewport, and its world
// transform: false for 0 silently, for a stale node or one without a camera failing call, and
// before its first render or while its viewport there has no size.
static bool rendered_view(cog_legacy_node camera_node, const char *call, cog_rect *viewport, cog_mat4 *projection,
                          cog_mat4 *world) {
    const cog_scene_camera *record = cog_scene_get_record(camera_node, COG_SCENE_CAMERA, call);
    if (!record) {
        if (cog_legacy_node_is_valid(camera_node)) cog_fail_at_call(call, "camera_node has no camera");
        return false;
    }
    const cog_camera *camera = cog_scene_node_read(camera_node, COG_CAMERA);
    *viewport = cog_scene_camera_viewport(camera, record->rendered);
    if (viewport->w <= 0 || viewport->h <= 0) return false;
    *projection = cog_scene_camera_projection(camera, viewport->w, viewport->h);
    *world = cog_legacy_node_get_world_transform(camera_node);
    return true;
}

// Whether pixel lies in viewport, its left and top edges in and its right and bottom ones out, so viewports sharing an
// edge never both hold a pixel.
static bool holds(cog_rect viewport, cog_vec2 pixel) {
    return pixel.x >= viewport.x && pixel.x < viewport.x + viewport.w && pixel.y >= viewport.y &&
           pixel.y < viewport.y + viewport.h;
}

// m times (p, 1), with its w.
static cog_vec4 transform(cog_mat4 m, cog_vec3 p) {
    cog_vec3 xyz = cog_mat4_transform_point(m, p);
    return (cog_vec4){xyz.x, xyz.y, xyz.z, m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15]};
}

// The view-space point under clip x, y at depth, through inverse, a projection's inverse.
static cog_vec3 unproject(cog_mat4 inverse, float x, float y, float depth) {
    cog_vec4 p = transform(inverse, (cog_vec3){x, y, depth});
    return (cog_vec3){p.x / p.w, p.y / p.w, p.z / p.w};
}

bool cog_legacy_node_get_camera_ray(cog_legacy_node camera_node, cog_vec2 target_pixel, cog_ray *ray) {
    if (ray) *ray = (cog_ray){};
    cog_rect viewport;
    cog_mat4 projection, world;
    if (!rendered_view(camera_node, __func__, &viewport, &projection, &world)) return false;
    // In clip space, through the projection's inverse to the near and far planes, then into the world: inverted apart,
    // the far plane loses less to rounding.
    float x = (target_pixel.x - viewport.x) / viewport.w * 2 - 1;
    float y = 1 - (target_pixel.y - viewport.y) / viewport.h * 2;
    cog_mat4 inverse = cog_mat4_invert(projection);
    cog_vec3 near_point = unproject(inverse, x, y, 0), far_point = unproject(inverse, x, y, 1);
    if (ray)
        *ray = (cog_ray){cog_mat4_transform_point(world, near_point),
                         cog_vec3_normalize(cog_mat4_transform_direction(world, cog_vec3_sub(far_point, near_point)))};
    return holds(viewport, target_pixel);
}

bool cog_legacy_node_get_camera_target_pixel(cog_legacy_node camera_node, cog_vec3 world_position, cog_vec2 *pixel) {
    if (pixel) *pixel = (cog_vec2){};
    cog_rect viewport;
    cog_mat4 projection, world;
    if (!rendered_view(camera_node, __func__, &viewport, &projection, &world)) return false;
    cog_vec4 clip = transform(projection, cog_mat4_transform_point(cog_mat4_invert(world), world_position));
    // A perspective w is the distance in front of the camera: behind it, dividing by its size keeps the position's side
    // of the centre, and in the camera's plane, near 0, puts it far outside. An orthographic w is always 1.
    float w = fmaxf(fabsf(clip.w), 1e-6f);
    cog_vec2 at = {viewport.x + (clip.x / w + 1) / 2 * viewport.w, viewport.y + (1 - clip.y / w) / 2 * viewport.h};
    if (pixel) *pixel = at;
    float depth = clip.z / clip.w;
    return clip.w > 0 && depth >= 0 && depth <= 1 && holds(viewport, at);
}
