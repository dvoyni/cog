// scene's register function and the api it registers (architecture.md, Plugins; api.md, scene).

#include "scene/builtin/scene.h"
#include "cog.h"

static const cog_scene_api api = {
    .create = scene_create,
    .destroy = scene_destroy,
    .update = scene_update,
    .entity_world_transform = scene_entity_world_transform,
    .set_time_scale = scene_set_time_scale,
    .get_time = scene_get_time,
    .set_ambient_light = scene_set_ambient_light,
    .set_listener = scene_set_listener,
    .mesh_create = scene_mesh_create,
    .mesh_update = scene_mesh_update,
    .mesh_get_bounds = scene_mesh_get_bounds,
    .mesh_get = scene_mesh_get,
    .mesh_destroy = scene_mesh_destroy,
    .material_create = scene_material_create,
    .material_set_binding = scene_material_set_binding,
    .material_get = scene_material_get,
    .material_destroy = scene_material_destroy,
    .camera_get_ray = scene_camera_get_ray,
    .camera_get_target_pixel = scene_camera_get_target_pixel,
    .animation_create = scene_animation_create,
    .animation_create_flipbook = scene_animation_create_flipbook,
    .animation_get_flipbook_frame = scene_animation_get_flipbook_frame,
    .animation_get = scene_animation_get,
    .animation_destroy = scene_animation_destroy,
    .transform_component = scene_transform_component,
    .node_component = scene_node_component,
    .visibility_component = scene_visibility_component,
    .draw_order_component = scene_draw_order_component,
    .mesh_component = scene_mesh_component,
    .material_component = scene_material_component,
    .camera_component = scene_camera_component,
    .light_component = scene_light_component,
    .sprite_component = scene_sprite_component,
    .text_component = scene_text_component,
    .sound_emitter_component = scene_sound_emitter_component,
    .animation_state_component = scene_animation_state_component,
    .world_transform_component = scene_world_transform_component,
    .bounds_component = scene_bounds_component,
    .sprite_data_component = scene_sprite_data_component,
    .text_data_component = scene_text_data_component,
    .clip_component = scene_clip_component,
    .node_set_parent = scene_node_set_parent,
    .node_set_parent_after = scene_node_set_parent_after,
    .node_destroy_subtree = scene_node_destroy_subtree,
    .node_get_parent = scene_node_get_parent,
    .node_get_first_child = scene_node_get_first_child,
    .node_get_last_child = scene_node_get_last_child,
    .node_get_next_sibling = scene_node_get_next_sibling,
    .node_get_prev_sibling = scene_node_get_prev_sibling,
    .world_first_root = scene_world_first_root,
    .world_last_root = scene_world_last_root,
    .animation_play = scene_animation_play,
    .animation_set_speed = scene_animation_set_speed,
    .animation_stop = scene_animation_stop,
    .animation_get_time = scene_animation_get_time,
    .render_forward = scene_render_forward,
    .draw = scene_draw,
    .get_cameras = scene_get_cameras,
    .get_visible_lights = scene_get_visible_lights,
    .draw_debug = scene_draw_debug,
    .raycast = scene_raycast,
    .raycast_all = scene_raycast_all,
    .debug_line = scene_debug_line,
    .debug_box = scene_debug_box,
    .debug_sphere = scene_debug_sphere,
    .debug_text = scene_debug_text,
    .debug_text_2d = scene_debug_text_2d,
    .set_debug_layers = scene_set_debug_layers,
    .get_world = scene_get_world,
    .get_tree = scene_get_tree,
    .tree_settle = scene_tree_settle,
    .camera_viewport = scene_camera_viewport,
    .material_desc = scene_material_desc,
    .render_default = scene_render_default,
    .debug_update = scene_debug_update,
    .tint_component = scene_tint_component,
};

// cog's scene, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_SCENE_API_VERSION;
    return (void *)&api;
}

void cog_scene_builtin_register(void) {
    scene_register_components();
    cog_api_register(COG_SCENE_API, construct_api, nullptr);
}
