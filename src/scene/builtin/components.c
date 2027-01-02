// Scene's components (architecture.md, ECS, Components and Described components): registered with ecs and described in
// scene's register function, in this order, its own two last, with the function that tells ecs which scene derived.
//
// They have a file of their own since it keeps the ecs there is as scene is registered: the rest of scene gets its own
// at its first call, so an ecs a game composes after the builtins is the one that goes through.

#include "ecs/api.h"
#include "scene/builtin/scene.h"
#include "scene/text_form.h"
#include "cog.h"
#include "core/api.h"

scene_component_ids scene_components;

// ---- what the game writes

static const cog_field transform_fields[] = {
    COG_FIELD_VEC3(cog_transform, position),
    COG_FIELD_QUAT(cog_transform, rotation),
    COG_FIELD_VEC3(cog_transform, scale),
};
static const cog_transform transform_default = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

// The parent alone is the game's: scene links the rest itself, as for any new node.
static const cog_field node_fields[] = {COG_FIELD_PARENT(cog_node, parent)};
static const cog_field node_inspected[] = {
    COG_FIELD_ENTITY(cog_node, first_child),
    COG_FIELD_ENTITY(cog_node, last_child),
    COG_FIELD_ENTITY(cog_node, prev_sibling),
    COG_FIELD_NEXT_SIBLING(cog_node, next_sibling),
};

static const cog_field visibility_fields[] = {
    COG_FIELD_BOOL(cog_visibility, visible),
    COG_FIELD_UINT32(cog_visibility, layers),
};
static const cog_visibility visibility_default = {.visible = true, .layers = 1};

static const cog_field draw_order_fields[] = {COG_FIELD_INT32(cog_draw_order, order)};

// cog_mesh, cog_material and the lists of them are bare handles, each whole a field named as its own is, which one
// table describes for all.
typedef struct bare_handle {
    cog_mesh id;
} bare_handle;

static const cog_field handle_fields[] = {COG_FIELD_RESOURCE(bare_handle, id)};

static const cog_field camera_fields[] = {
    COG_FIELD_ENUM(cog_camera, projection, "perspective", "orthographic"),
    COG_FIELD_FLOAT(cog_camera, fov_y),
    COG_FIELD_FLOAT(cog_camera, height),
    COG_FIELD_FLOAT(cog_camera, near_plane),
    COG_FIELD_FLOAT(cog_camera, far_plane),
    COG_FIELD_RESOURCE(cog_camera, target),
    COG_FIELD_RECT(cog_camera, viewport),
    COG_FIELD_UINT32(cog_camera, layers),
    COG_FIELD_INT32(cog_camera, order),
    COG_FIELD_COLOR(cog_camera, clear_color),
    COG_FIELD_BOOL(cog_camera, keep_color),
    COG_FIELD_BOOL(cog_camera, keep_depth),
};

static const cog_field light_fields[] = {
    COG_FIELD_ENUM(cog_light, type, "directional", "point", "spot"),
    COG_FIELD_VEC3(cog_light, color),
    COG_FIELD_FLOAT(cog_light, intensity),
    COG_FIELD_FLOAT(cog_light, range),
    COG_FIELD_FLOAT(cog_light, inner_angle),
    COG_FIELD_FLOAT(cog_light, outer_angle),
    COG_FIELD_BOOL(cog_light, cast_shadows),
    COG_FIELD_UINT32(cog_light, layers),
};

static const cog_field sprite_fields[] = {
    COG_FIELD_RESOURCE(cog_sprite, sprite),
    COG_FIELD_VEC2(cog_sprite, size),
    COG_FIELD_COLOR(cog_sprite, color),
};
static const cog_sprite sprite_default = {.color = {255, 255, 255, 255}};

static const cog_field text_fields[] = {
    COG_FIELD_RESOURCE_FORM(cog_text, text, &scene_text_form),
    COG_FIELD_COLOR(cog_text, color),
    COG_FIELD_COLOR(cog_text, outline_color),
    COG_FIELD_FLOAT(cog_text, outline_width),
};
static const cog_text text_default = {.color = {255, 255, 255, 255}};

static const cog_field track_fields[] = {
    COG_FIELD_RESOURCE(cog_animation_track, animation),
    COG_FIELD_FLOAT(cog_animation_track, start),
    COG_FIELD_FLOAT(cog_animation_track, speed),
    COG_FIELD_UINT32(cog_animation_track, loop),
};
static const cog_field animation_state_fields[] = {
    COG_FIELD_STRUCT(cog_animation_state, current, cog_animation_track, track_fields),
    COG_FIELD_STRUCT(cog_animation_state, previous, cog_animation_track, track_fields),
    COG_FIELD_FLOAT(cog_animation_state, fade_start),
    COG_FIELD_FLOAT(cog_animation_state, fade_length),
    COG_FIELD_SPAWN_TIME(cog_animation_state, spawned),
};
static const cog_animation_state animation_state_default = {.current.speed = 1, .previous.speed = 1};

static const cog_field clip_fields[] = {COG_FIELD_RECT(cog_clip, rect)};

static const cog_field tint_fields[] = {COG_FIELD_COLOR(cog_tint, color)};
static const cog_tint tint_default = {.color = {255, 255, 255, 255}};

static const cog_field box_fields[] = {COG_FIELD_VEC3(cog_box, min), COG_FIELD_VEC3(cog_box, max)};
static const cog_field local_bounds_fields[] = {COG_FIELD_STRUCT(cog_local_bounds, box, cog_box, box_fields)};

static const cog_field smallest_size_fields[] = {COG_FIELD_FLOAT(cog_smallest_size, pixels)};

static const cog_field camera_shadows_fields[] = {
    COG_FIELD_UINT32(cog_camera_shadows, cascades),
    COG_FIELD_FLOAT(cog_camera_shadows, distance),
    COG_FIELD_FLOAT(cog_camera_shadows, cascade_split),
    COG_FIELD_FLOAT(cog_camera_shadows, cascade_ends),
    COG_FIELD_FLOAT(cog_camera_shadows, cascade_blend),
    COG_FIELD_FLOAT(cog_camera_shadows, distance_fade),
    COG_FIELD_FLOAT(cog_camera_shadows, caster_distance),
    COG_FIELD_UINT32(cog_camera_shadows, suns),
    COG_FIELD_BOOL(cog_camera_shadows, spot_lights),
};

static const cog_field fog_fields[] = {
    COG_FIELD_ENUM(cog_fog, form, "squared", "exponential", "linear"),
    COG_FIELD_FLOAT(cog_fog, half_distance),
    COG_FIELD_FLOAT(cog_fog, start),
    COG_FIELD_FLOAT(cog_fog, most_cover),
    COG_FIELD_COLOR(cog_fog, color),
    COG_FIELD_FLOAT(cog_fog, level),
    COG_FIELD_FLOAT(cog_fog, thinning),
    COG_FIELD_BOOL(cog_fog, keep_clear_color),
};

// ---- what scene derives

static const cog_field world_transform_inspected[] = {
    COG_FIELD_MAT4(cog_world_transform, matrix),
    COG_FIELD_BOOL(cog_world_transform, shown),
};

static const cog_field bounds_inspected[] = {COG_FIELD_STRUCT(cog_bounds, box, cog_box, box_fields)};

static const cog_field sprite_data_inspected[] = {
    COG_FIELD_RECT(cog_sprite_data, uv),
    COG_FIELD_INSETS(cog_sprite_data, nine_slice),
    COG_FIELD_VEC2(cog_sprite_data, size),
    COG_FIELD_VEC2(cog_sprite_data, pivot),
    COG_FIELD_UINT32(cog_sprite_data, page),
    COG_FIELD_BITS(cog_sprite_data, flags, "wrap"),
    COG_FIELD_COLOR(cog_sprite_data, color),
    COG_FIELD_UINT16(cog_sprite_data, design_size),
};

static const cog_field text_data_inspected[] = {
    COG_FIELD_FLOAT(cog_text_data, color),
    COG_FIELD_FLOAT(cog_text_data, outline_color),
    COG_FIELD_FLOAT(cog_text_data, outline_width),
    COG_FIELD_FLOAT(cog_text_data, max_outline),
    COG_FIELD_ENUM(cog_text_data, rendering, "sdf", "bitmap", "pixel"),
};

// ---- the components

#define ROWS(table) table, sizeof table / sizeof *table

static const struct {
    cog_component *id;
    const char *name;
    uint32_t size;
    cog_component_desc desc; // with no field, the component is not described, but for a tag, of size 0
} components[] = {
    {&scene_components.transform, "cog_transform", sizeof(cog_transform),
     {ROWS(transform_fields), .default_value = &transform_default}},
    {&scene_components.node, "cog_node", sizeof(cog_node), {ROWS(node_fields), ROWS(node_inspected)}},
    {&scene_components.visibility, "cog_visibility", sizeof(cog_visibility),
     {ROWS(visibility_fields), .default_value = &visibility_default}},
    {&scene_components.draw_order, "cog_draw_order", sizeof(cog_draw_order), {ROWS(draw_order_fields)}},
    {&scene_components.mesh, "cog_mesh", sizeof(cog_mesh), {ROWS(handle_fields)}},
    {&scene_components.material, "cog_material", sizeof(cog_material), {ROWS(handle_fields)}},
    {&scene_components.camera, "cog_camera", sizeof(cog_camera), {ROWS(camera_fields)}},
    {&scene_components.light, "cog_light", sizeof(cog_light), {ROWS(light_fields)}},
    {&scene_components.sprite, "cog_sprite", sizeof(cog_sprite),
     {ROWS(sprite_fields), .default_value = &sprite_default}},
    {&scene_components.text, "cog_text", sizeof(cog_text), {ROWS(text_fields), .default_value = &text_default}},
    // Not described: its voice is no resource, and one voice follows one entity, so no file or copy has it.
    {&scene_components.sound_emitter, "cog_sound_emitter", sizeof(cog_sound_emitter), {}},
    {&scene_components.animation_state, "cog_animation_state", sizeof(cog_animation_state),
     {ROWS(animation_state_fields), .default_value = &animation_state_default}},
    {&scene_components.world_transform, "cog_world_transform", sizeof(cog_world_transform),
     {nullptr, 0, ROWS(world_transform_inspected)}},
    {&scene_components.bounds, "cog_bounds", sizeof(cog_bounds), {nullptr, 0, ROWS(bounds_inspected)}},
    {&scene_components.sprite_data, "cog_sprite_data", sizeof(cog_sprite_data),
     {nullptr, 0, ROWS(sprite_data_inspected)}},
    {&scene_components.text_data, "cog_text_data", sizeof(cog_text_data), {nullptr, 0, ROWS(text_data_inspected)}},
    {&scene_components.clip, "cog_clip", sizeof(cog_clip), {ROWS(clip_fields)}},
    {&scene_components.tint, "cog_tint", sizeof(cog_tint), {ROWS(tint_fields), .default_value = &tint_default}},
    {&scene_components.local_bounds, "cog_local_bounds", sizeof(cog_local_bounds), {ROWS(local_bounds_fields)}},
    {&scene_components.mesh_lods, "cog_mesh_lods", sizeof(cog_mesh_lods), {ROWS(handle_fields)}},
    {&scene_components.material_lods, "cog_material_lods", sizeof(cog_material_lods), {ROWS(handle_fields)}},
    {&scene_components.smallest_size, "cog_smallest_size", sizeof(cog_smallest_size), {ROWS(smallest_size_fields)}},
    {&scene_components.no_shadow, "cog_no_shadow", 0, {}},
    {&scene_components.camera_shadows, "cog_camera_shadows", sizeof(cog_camera_shadows),
     {ROWS(camera_shadows_fields), .default_value = &scene_default_camera_shadows}},
    {&scene_components.fog, "cog_fog", sizeof(cog_fog), {ROWS(fog_fields), .default_value = &scene_default_fog}},
    {&scene_components.entity, "cog_scene_entity", sizeof(scene_gpu_entity), {}},
    {&scene_components.atlas, "cog_scene_atlas", sizeof(scene_atlas), {}},
};

void scene_register_components(void) {
    if (scene_components.transform) return;
    for (size_t i = 0; i < sizeof components / sizeof *components; i++) {
        const cog_component_desc *desc = &components[i].desc;
        cog_component id = *components[i].id = ecs_api->component_register(components[i].name, components[i].size);
        if (!id || ((!components[i].size || desc->fields || desc->inspected) && !ecs_api->component_describe(id, desc)))
            core_api->log(COG_LOG_FATAL, "cog_scene_builtin_register: %s is not registered: a game registers its own "
                                         "components after its plugins", components[i].name);
    }
    ecs_api->derived_check_register(scene_is_component_derived, nullptr);
}

cog_component scene_transform_component(void) {
    return scene_components.transform;
}

cog_component scene_node_component(void) {
    return scene_components.node;
}

cog_component scene_visibility_component(void) {
    return scene_components.visibility;
}

cog_component scene_draw_order_component(void) {
    return scene_components.draw_order;
}

cog_component scene_mesh_component(void) {
    return scene_components.mesh;
}

cog_component scene_material_component(void) {
    return scene_components.material;
}

cog_component scene_camera_component(void) {
    return scene_components.camera;
}

cog_component scene_light_component(void) {
    return scene_components.light;
}

cog_component scene_sprite_component(void) {
    return scene_components.sprite;
}

cog_component scene_text_component(void) {
    return scene_components.text;
}

cog_component scene_sound_emitter_component(void) {
    return scene_components.sound_emitter;
}

cog_component scene_animation_state_component(void) {
    return scene_components.animation_state;
}

cog_component scene_world_transform_component(void) {
    return scene_components.world_transform;
}

cog_component scene_bounds_component(void) {
    return scene_components.bounds;
}

cog_component scene_sprite_data_component(void) {
    return scene_components.sprite_data;
}

cog_component scene_text_data_component(void) {
    return scene_components.text_data;
}

cog_component scene_clip_component(void) {
    return scene_components.clip;
}

cog_component scene_tint_component(void) {
    return scene_components.tint;
}

cog_component scene_local_bounds_component(void) {
    return scene_components.local_bounds;
}

cog_component scene_mesh_lods_component(void) {
    return scene_components.mesh_lods;
}

cog_component scene_material_lods_component(void) {
    return scene_components.material_lods;
}

cog_component scene_smallest_size_component(void) {
    return scene_components.smallest_size;
}

cog_component scene_no_shadow_component(void) {
    return scene_components.no_shadow;
}

cog_component scene_camera_shadows_component(void) {
    return scene_components.camera_shadows;
}

cog_component scene_fog_component(void) {
    return scene_components.fog;
}
