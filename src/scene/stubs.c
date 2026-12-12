// scene's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// scene
cog_scene cog_scene_create(void) { return (cog_scene){}; }
void cog_scene_destroy(cog_scene) {}
void cog_scene_set_time_scale(cog_scene, float) {}
double cog_scene_get_time(cog_scene) { return 0; }
void cog_scene_set_ambient_light(cog_scene, cog_vec3) {}
cog_mesh cog_mesh_create(cog_resource, cog_mesh_layout, cog_bytes, cog_bytes) { return (cog_mesh){}; }
void cog_mesh_update(cog_mesh, cog_bytes, cog_bytes) {}
cog_box cog_mesh_get_bounds(cog_mesh) { return (cog_box){}; }
cog_mesh cog_mesh_get(const char *) { return (cog_mesh){}; }
void cog_mesh_destroy(cog_mesh) {}
cog_material cog_material_create(cog_resource, const cog_material_desc *) { return (cog_material){}; }
void cog_material_set_binding(cog_material, const char *, cog_gfx_bind) {}
cog_material cog_material_get(const char *) { return (cog_material){}; }
void cog_material_destroy(cog_material) {}
bool cog_node_get_camera_ray(cog_node, cog_vec2, cog_ray *) { return false; }
bool cog_node_get_camera_target_pixel(cog_node, cog_vec3, cog_vec2 *) { return false; }
cog_animation cog_animation_create(cog_resource, cog_bytes, float) { return (cog_animation){}; }
cog_animation cog_animation_create_flipbook(cog_resource, const cog_gfx_sprite *, uint32_t, const float *, float) { return (cog_animation){}; }
uint32_t cog_animation_get_flipbook_frame(cog_animation, float) { return 0; }
cog_animation cog_animation_get(const char *) { return (cog_animation){}; }
void cog_animation_destroy(cog_animation) {}
void cog_scene_render_forward(cog_scene, cog_gfx_texture) {}
void cog_scene_prepare(cog_scene) {}
void cog_scene_draw(cog_scene, const cog_scene_pass *) {}
const cog_node *cog_scene_get_cameras(cog_scene, uint32_t *) { return NULL; }
const cog_node *cog_scene_get_visible_lights(cog_scene, cog_node, uint32_t *) { return NULL; }
const cog_camera *cog_node_get_camera(cog_node) { return NULL; }
const cog_light *cog_node_get_light(cog_node) { return NULL; }
void cog_scene_draw_debug(cog_scene, const cog_scene_pass *) {}
cog_node cog_scene_get_root(cog_scene) { return (cog_node){}; }
cog_node cog_node_create(cog_scene, cog_node) { return (cog_node){}; }
void cog_node_destroy(cog_node) {}
bool cog_node_is_valid(cog_node) { return false; }
cog_scene cog_node_get_scene(cog_node) { return (cog_scene){}; }
void cog_node_set_parent(cog_node, cog_node) {}
cog_node cog_node_get_parent(cog_node) { return (cog_node){}; }
cog_node cog_node_get_first_child(cog_node) { return (cog_node){}; }
cog_node cog_node_get_next_sibling(cog_node) { return (cog_node){}; }
void cog_node_set_transform(cog_node, cog_vec3, cog_quat, cog_vec3) {}
void cog_node_set_position(cog_node, cog_vec3) {}
void cog_node_set_rotation(cog_node, cog_quat) {}
void cog_node_set_scale(cog_node, cog_vec3) {}
cog_vec3 cog_node_get_position(cog_node) { return (cog_vec3){}; }
cog_quat cog_node_get_rotation(cog_node) { return (cog_quat){}; }
cog_vec3 cog_node_get_scale(cog_node) { return (cog_vec3){}; }
cog_mat4 cog_node_get_world_transform(cog_node) { return (cog_mat4){}; }
void cog_node_set_visible(cog_node, bool) {}
bool cog_node_is_visible(cog_node) { return false; }
void cog_node_set_layers(cog_node, uint32_t) {}
uint32_t cog_node_get_layers(cog_node) { return 0; }
void cog_node_set_user_data(cog_node, uint64_t) {}
uint64_t cog_node_get_user_data(cog_node) { return 0; }
bool cog_scene_raycast(cog_scene, cog_ray, uint32_t, cog_scene_hit *) { return false; }
uint32_t cog_scene_raycast_all(cog_scene, cog_ray, uint32_t, cog_scene_hit *, uint32_t) { return 0; }
void cog_scene_debug_line(cog_scene, cog_vec3, cog_vec3, cog_color, float) {}
void cog_scene_debug_box(cog_scene, cog_box, cog_mat4, cog_color, float) {}
void cog_scene_debug_sphere(cog_scene, cog_vec3, float, cog_color, float) {}
void cog_scene_debug_text(cog_scene, cog_vec3, const char *, cog_color, float) {}
void cog_scene_debug_text_2d(cog_scene, cog_vec2, const char *, cog_color, float) {}
void cog_scene_set_debug_layers(cog_scene, uint32_t) {}
void cog_node_set_mesh(cog_node, cog_mesh) {}
void cog_node_set_material(cog_node, cog_material) {}
cog_mesh cog_node_get_mesh(cog_node) { return (cog_mesh){}; }
cog_material cog_node_get_material(cog_node) { return (cog_material){}; }
void cog_node_set_material_instance_data(cog_node, uint32_t, cog_bytes) {}
void cog_node_set_light(cog_node, const cog_light *) {}
void cog_node_set_camera(cog_node, const cog_camera *) {}
void cog_node_set_sound_emitter(cog_node, cog_voice) {}
void cog_node_set_sound_listener(cog_node, bool) {}
void cog_node_play_animation(cog_node, cog_animation, bool, float) {}
void cog_node_set_animation_speed(cog_node, float) {}
void cog_node_stop_animation(cog_node) {}
float cog_node_get_animation_time(cog_node) { return 0; }
void cog_node_set_sprite(cog_node, cog_gfx_sprite, cog_vec2) {}
void cog_node_set_sprite_color(cog_node, cog_color) {}
void cog_node_set_text(cog_node, cog_gfx_font, const char *, const cog_gfx_text_style *) {}
void cog_node_set_text_color(cog_node, cog_color) {}
void cog_node_set_text_outline(cog_node, cog_color, float) {}
