// Detail (api.md, scene; architecture.md, Scene, Detail): how many pixels a metre covers in a view, by its matrices and
// its picture's height, times the game's detail, and which way the view looks and its top points, a camera's for a
// pass with matrices of its own.

#include "scene/builtin/scene.h"
#include "cog.h"

#include <math.h>

cog_scene_detail scene_detail_measure(const cog_mat4 *view, const cog_mat4 *projection, cog_vec3 position,
                                      float height) {
    // How far clip y and w move for each metre in the world. Clip w stands still in an orthographic view, and else
    // grows with the distance, by the same scale the view may have.
    const cog_mat4 both = cog_mat4_mul(*projection, *view);
    cog_vec3 y = {both.m[1], both.m[5], both.m[9]};
    const cog_vec3 w = {both.m[3], both.m[7], both.m[11]};
    const float w_squared = cog_vec3_dot(w, w);
    const bool is_orthographic = !w_squared;
    // Without what an off-centre projection moves y by with the distance, which is no zoom.
    if (!is_orthographic) y = cog_vec3_sub(y, cog_vec3_scale(w, cog_vec3_dot(y, w) / w_squared));
    const float zoom = cog_vec3_length(y) / (is_orthographic ? fabsf(both.m[15]) : sqrtf(w_squared));
    // A view looks down its own -Z.
    const cog_vec3 direction = cog_vec3_normalize((cog_vec3){-view->m[2], -view->m[6], -view->m[10]});
    const cog_vec3 up = cog_vec3_normalize((cog_vec3){view->m[1], view->m[5], view->m[9]});
    // Clip y runs over 2 from the picture's bottom to its top.
    const float pixels = height / 2 * zoom * scene_get_frame_detail_settings().detail;
    return (cog_scene_detail){position, pixels, is_orthographic, direction, up, {}};
}

cog_scene_detail scene_camera_get_detail(cog_scene scene, cog_entity camera_entity, cog_size size) {
    static const char call[] = "scene_api->camera_get_detail";
    cog_world world;
    const cog_camera *camera = scene_camera_of(scene, camera_entity, "camera", &world, call);
    if (!camera) return (cog_scene_detail){};
    const cog_rect viewport = scene_camera_viewport(camera, size);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!scene_camera_get_view(world, camera_entity, camera, viewport, &view, &projection, &position))
        return (cog_scene_detail){};
    cog_scene_detail detail = scene_detail_measure(&view, &projection, position, viewport.h);
    detail.camera = camera_entity;
    return detail;
}
