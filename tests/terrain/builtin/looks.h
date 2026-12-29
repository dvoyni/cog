// What the tests of drawn terrain share: a child's composition, a camera that looks down at the land, and the step
// after which a terrain is seen.

#pragma once

#include "scene/builtin/offscreen.h"
#include "terrain/builtin/terrain.h"
#include "terrain/lands.h"

#include "cog.h"

constexpr float pi = 3.14159265f;

// What a shader returns for color, so that an sRGB target stores it as it is.
#define STORE_WGSL                                                                                                     \
    "fn store(color: vec3f) -> vec4f {\n"                                                                              \
    "    let curved = pow((color + 0.055) / 1.055, vec3f(2.4));\n"                                                     \
    "    return vec4f(select(color / 12.92, curved, color > vec3f(0.04045)), 1.0);\n"                                  \
    "}\n"

// The vertex stage of a shader that draws a terrain, which gives the fragment stage the place, at, and the instance, i.
#define LAND_WGSL                                                                                                      \
    "struct Out {\n"                                                                                                   \
    "    @builtin(position) position: vec4f, @location(0) at: vec3f, @location(1) @interpolate(flat) i: u32\n"         \
    "}\n"                                                                                                              \
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) corner: vec2f) -> Out {\n"                      \
    "    let at = cog_terrain_place(i, corner);\n"                                                                     \
    "    return Out(scene.projection * scene.view * vec4f(at, 1.0), at, i);\n"                                         \
    "}\n"

static inline void compose_drawn(void) {
    test_register_builtins();
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    scene_inspect(true);
}

// Has the scene's camera look down at place, x to its right and z down.
static inline void look_down_at(cog_vec3 place, float pixels_per_metre) {
    *transform_of(scene_world, scene_camera) =
        (cog_transform){place, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2), {1, 1, 1}};
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height =
        target_height / pixels_per_metre;
}

static inline bool step_until_drawn(cog_entity entity) {
    while (!was_drawn(entity))
        if (!platform_api->test_step()) return false;
    return true;
}
