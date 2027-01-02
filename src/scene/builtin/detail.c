// Detail (api.md, scene; architecture.md, Scene, Detail): how many pixels a metre covers in a view, by its matrices and
// its picture's height, and which way the view looks and its top points, a camera's for a pass with matrices of its
// own, and the one number that scales it everywhere.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

// What scene_set_detail gave, 1 before: read and written atomically, from any thread.
static float asked_scale = 1;

void scene_set_detail(float detail) {
    if (!isfinite(detail) || detail <= 0) {
        core_api->fail_at_call("scene_api->set_detail", "detail is %g, not a number above 0", (double)detail);
        return;
    }
    __atomic_store(&asked_scale, &detail, __ATOMIC_RELAXED);
}

// What scales the measure now: inside the render the same for all of the frame, whatever is set meanwhile, so that its
// views agree.
static float scale_get(void) {
    static float drawn_scale; // the main thread's, of drawn_frame
    static uint64_t drawn_frame;
    float scale;
    __atomic_load(&asked_scale, &scale, __ATOMIC_RELAXED);
    if (!gfx_api->rendering()) return scale;
    uint64_t frame = platform_api->loop_frames();
    if (drawn_frame != frame) {
        drawn_frame = frame;
        drawn_scale = scale;
    }
    return drawn_scale;
}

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
    // Clip y runs over 2 from the picture's bottom to its top.
    // A view looks down its own -Z.
    const cog_vec3 direction = cog_vec3_normalize((cog_vec3){-view->m[2], -view->m[6], -view->m[10]});
    const cog_vec3 up = cog_vec3_normalize((cog_vec3){view->m[1], view->m[5], view->m[9]});
    return (cog_scene_detail){position, height / 2 * zoom * scale_get(), is_orthographic, direction, up, {}};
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
