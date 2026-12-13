// scene's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// scene
bool cog_node_get_camera_ray(cog_node, cog_vec2, cog_ray *) { return false; }
bool cog_node_get_camera_target_pixel(cog_node, cog_vec3, cog_vec2 *) { return false; }
cog_animation cog_animation_create_flipbook(cog_resource, const cog_gfx_sprite *, uint32_t, const float *, float) { return (cog_animation){}; }
uint32_t cog_animation_get_flipbook_frame(cog_animation, float) { return 0; }
bool cog_scene_raycast(cog_scene, cog_ray, uint32_t, cog_scene_hit *) { return false; }
uint32_t cog_scene_raycast_all(cog_scene, cog_ray, uint32_t, cog_scene_hit *, uint32_t) { return 0; }
void cog_scene_debug_text(cog_scene, cog_vec3, const char *, cog_color, float) {}
void cog_scene_debug_text_2d(cog_scene, cog_vec2, const char *, cog_color, float) {}
