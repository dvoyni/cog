// What the tests of drawn terrain share: a child's composition, a set of textures, a camera that looks down at the
// land, a depth pass before the color one, a floor to see through holes, and the step after which a terrain is seen.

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

// An array of layers of size, its texels rows of each layer in turn, as they are or, for is_color, of sRGB.
static inline cog_gfx_texture create_set(cog_bytes texels, cog_size size, uint32_t layers, bool is_color) {
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                .format = is_color ? COG_GFX_FORMAT_RGBA8_SRGB : COG_GFX_FORMAT_RGBA8, .size = size,
                                .layers = layers, .data = texels});
}

// Has the scene's camera look down at place, x to its right and z down.
static inline void look_down_at(cog_vec3 place, float pixels_per_metre) {
    *transform_of(scene_world, scene_camera) =
        (cog_transform){place, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2), {1, 1, 1}};
    ((cog_camera *)ecs_api->entity_write(scene_world, scene_camera, scene_api->camera_component()))->height =
        target_height / pixels_per_metre;
}

// The camera's view, whose one pass is named depth, into a depth target, and after it the color pass, which keeps it.
static cog_gfx_texture depth;

static inline void render_after_depth(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    cog_scene_pass pass = {.name = "depth", .camera = scene_camera,
                           .targets.depth = {.texture = depth, .clear = {1}}};
    scene_api->draw(scene, &pass);
    pass.name = "color";
    pass.targets = (cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}},
                                  .depth = {.texture = depth, .keep = true}};
    scene_api->draw(scene, &pass);
    probe_read(target);
}

// Has each render from now on draw so.
static inline void draw_depth_first(void) {
    depth = gfx_api->texture_create(core_api->new_resource_id(),
                                    &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_DEPTH32F,
                                                            .size = {target_width, target_height},
                                                            .render_target = true});
    platform_api->on_render(render_after_depth, nullptr);
}

// Lays a level white square, side metres a side, its middle at place, to be seen through holes, which the pass named
// depth leaves out; returns its shader.
static inline cog_gfx_shader lay_white_floor(cog_vec3 place, float side) {
    const cog_gfx_shader unlit = gfx_api->shader_get("cog:shaders/unlit");
    const cog_material white = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = unlit, .no_depth_write = true});
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()},
                (const void *const[]){&(cog_transform){place, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 2),
                                                       {side, side, 1}},
                                      &quad, &white}, 3);
    return unlit;
}

static inline bool step_until_drawn(cog_entity entity) {
    while (!was_drawn(entity))
        if (!platform_api->test_step()) return false;
    return true;
}
