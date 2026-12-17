// Cameras: entities carrying the game's cog_camera, a scene's cameras sorted by order, the size of the target each
// last rendered into, a camera's viewport and projection over a target, and its rays and target pixels over the target
// of its last render (api.md, scene; architecture.md, Scene, Cameras).

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <string.h>

constexpr float default_fov_y_degrees = 60, default_near = 0.1f, default_far = 1000.0f;
constexpr float default_ortho_near = -1000.0f, default_ortho_far = 1000.0f;

void cog_legacy_node_set_camera(cog_legacy_node node, const cog_camera *camera) {
    cog_scene_node_write(node, COG_CAMERA, camera, __func__);
}

const cog_camera *cog_legacy_node_get_camera(cog_legacy_node node) {
    return cog_scene_node_get(node, COG_CAMERA, __func__);
}

void cog_scene_cameras_free(cog_scene_cameras *cameras) {
    if (cameras->arena) cog_arena_destroy(cameras->arena);
    cog_free(cameras->rendered);
}

// The index of camera among those rendered so far, rendered_count for none.
static uint32_t rendered_index(const cog_scene_cameras *cameras, cog_entity camera) {
    uint32_t i = 0;
    while (i < cameras->rendered_count && !cog_scene_same_entity(cameras->rendered[i].camera, camera)) i++;
    return i;
}

// Whether camera is among the count entities of list.
static bool listed(cog_entity camera, const cog_entity *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (cog_scene_same_entity(list[i], camera)) return true;
    return false;
}

void cog_scene_cameras_sort(cog_scene_cameras *cameras, cog_query query, bool reset) {
    if (reset) {
        if (cameras->arena) cog_arena_reset(cameras->arena);
        cameras->entities = nullptr;
        cameras->count = 0;
    }
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = cog_query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    // An insertion sort by order, then index, as cameras are few.
    cog_entity *sorted = COG_ARENA_ALLOC_ARRAY(arena, cog_entity, count);
    int32_t *orders = COG_ARENA_ALLOC_ARRAY(arena, int32_t, count);
    uint32_t placed = 0;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = ecs_chunk_ids(chunks[i].base);
        const cog_camera *column = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++, placed++) {
            uint32_t at = placed;
            for (; at > 0 && (orders[at - 1] > column[row].order ||
                              (orders[at - 1] == column[row].order && sorted[at - 1].index > ids[row].index));
                 at--) {
                sorted[at] = sorted[at - 1];
                orders[at] = orders[at - 1];
            }
            sorted[at] = ids[row];
            orders[at] = column[row].order;
        }
    }
    size_t size = count * sizeof *sorted;
    if (cameras->count != count || (size && memcmp(cameras->entities, sorted, size))) {
        if (!cameras->arena) cameras->arena = cog_arena_create(1024);
        void *entities = size ? cog_arena_alloc(cameras->arena, size, alignof(cog_entity)) : nullptr;
        cameras->entities = size ? memcpy(entities, sorted, size) : nullptr;
        cameras->count = count;
    }
    cog_arena_reset_to(arena, start);
    if (!reset) return;
    // A camera's entity gone, or its camera, its last target size goes with it.
    uint32_t kept = 0;
    for (uint32_t i = 0; i < cameras->rendered_count; i++) {
        if (listed(cameras->rendered[i].camera, cameras->entities, cameras->count))
            cameras->rendered[kept++] = cameras->rendered[i];
    }
    cameras->rendered_count = kept;
}

cog_size cog_scene_camera_rendered(const cog_scene_cameras *cameras, cog_entity camera) {
    uint32_t i = rendered_index(cameras, camera);
    return i < cameras->rendered_count ? cameras->rendered[i].size : (cog_size){};
}

void cog_scene_camera_set_rendered(cog_scene_cameras *cameras, cog_entity camera, cog_size size) {
    uint32_t i = rendered_index(cameras, camera);
    if (i == cameras->rendered_count) {
        if (cameras->rendered_count == cameras->rendered_capacity) {
            cameras->rendered_capacity = cameras->rendered_capacity ? cameras->rendered_capacity * 2 : 4;
            cameras->rendered = cog_realloc(cameras->rendered, cameras->rendered_capacity * sizeof *cameras->rendered);
        }
        cameras->rendered_count++;
    }
    cameras->rendered[i] = (struct cog_scene_rendered){camera, size};
}

const cog_entity *cog_scene_get_cameras(cog_scene scene, uint32_t *count) {
    static const char call[] = "cog_scene_get_cameras";
    if (count) *count = 0;
    cog_scene_cameras *cameras = cog_scene_get_camera_list(scene, call);
    if (!cameras) return nullptr;
    cog_scene_cameras_sort(cameras, cog_scene_get_query(scene, COG_SCENE_QUERY_CAMERAS, call), false);
    if (count) *count = cameras->count;
    return cameras->entities;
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

const cog_camera *cog_scene_camera_of(cog_scene scene, cog_entity camera, const char *name, cog_world *world,
                                      const char *call) {
    if (!scene.id || !camera.index) return nullptr;
    *world = cog_scene_get_world(scene, call);
    if (!world->id) return nullptr;
    const cog_camera *found = cog_entity_read(*world, camera, COG_CAMERA);
    if (!found) cog_fail_at_call(call, "%s has no camera", name);
    return found;
}

// camera's viewport in the target of its last render, its projection over that viewport, and its world transform now:
// false as cog_scene_camera_of gives none, and before its first render or while its viewport there has no size.
static bool rendered_view(cog_scene scene, cog_entity camera_entity, const char *call, cog_rect *viewport,
                          cog_mat4 *projection, cog_mat4 *world) {
    cog_world scene_world;
    const cog_camera *camera = cog_scene_camera_of(scene, camera_entity, "camera", &scene_world, call);
    if (!camera) return false;
    const cog_scene_cameras *cameras = cog_scene_get_camera_list(scene, call);
    *viewport = cog_scene_camera_viewport(camera, cog_scene_camera_rendered(cameras, camera_entity));
    if (viewport->w <= 0 || viewport->h <= 0) return false;
    *projection = cog_scene_camera_projection(camera, viewport->w, viewport->h);
    *world = cog_entity_world_transform(scene_world, camera_entity);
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

// cog_camera_get_ray, as call.
static bool ray_of(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray, const char *call) {
    if (ray) *ray = (cog_ray){};
    cog_rect viewport;
    cog_mat4 projection, world;
    if (!rendered_view(scene, camera, call, &viewport, &projection, &world)) return false;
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

// cog_camera_get_target_pixel, as call.
static bool target_pixel_of(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel,
                            const char *call) {
    if (pixel) *pixel = (cog_vec2){};
    cog_rect viewport;
    cog_mat4 projection, world;
    if (!rendered_view(scene, camera, call, &viewport, &projection, &world)) return false;
    cog_vec4 clip = transform(projection, cog_mat4_transform_point(cog_mat4_invert(world), world_position));
    // A perspective w is the distance in front of the camera: behind it, dividing by its size keeps the position's side
    // of the centre, and in the camera's plane, near 0, puts it far outside. An orthographic w is always 1.
    float w = fmaxf(fabsf(clip.w), 1e-6f);
    cog_vec2 at = {viewport.x + (clip.x / w + 1) / 2 * viewport.w, viewport.y + (1 - clip.y / w) / 2 * viewport.h};
    if (pixel) *pixel = at;
    float depth = clip.z / clip.w;
    return clip.w > 0 && depth >= 0 && depth <= 1 && holds(viewport, at);
}

bool cog_camera_get_ray(cog_scene scene, cog_entity camera, cog_vec2 target_pixel, cog_ray *ray) {
    return ray_of(scene, camera, target_pixel, ray, __func__);
}

bool cog_camera_get_target_pixel(cog_scene scene, cog_entity camera, cog_vec3 world_position, cog_vec2 *pixel) {
    return target_pixel_of(scene, camera, world_position, pixel, __func__);
}

bool cog_legacy_node_get_camera_ray(cog_legacy_node camera_node, cog_vec2 target_pixel, cog_ray *ray) {
    if (ray) *ray = (cog_ray){};
    if (!cog_scene_node_usable(camera_node, __func__)) return false;
    return ray_of(cog_legacy_node_get_scene(camera_node), cog_scene_node_entity(camera_node), target_pixel, ray,
                  __func__);
}

bool cog_legacy_node_get_camera_target_pixel(cog_legacy_node camera_node, cog_vec3 world_position, cog_vec2 *pixel) {
    if (pixel) *pixel = (cog_vec2){};
    if (!cog_scene_node_usable(camera_node, __func__)) return false;
    return target_pixel_of(cog_legacy_node_get_scene(camera_node), cog_scene_node_entity(camera_node), world_position,
                           pixel, __func__);
}
