// Cameras: an attachment kind whose record is a copy of the game's cog_camera, and its projection over a target (api.md,
// scene; architecture.md, Scene).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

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

const cog_node *cog_scene_get_cameras(cog_scene scene, uint32_t *count) {
    const cog_scene_table *table = cog_scene_get_table(scene, COG_SCENE_CAMERA, __func__);
    uint32_t n = table ? table->count : 0;
    if (count) *count = n;
    return n ? table->nodes : nullptr;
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
