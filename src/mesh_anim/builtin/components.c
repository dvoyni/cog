// mesh_anim's components (architecture.md, ECS, Components and Described components): registered with ecs and
// described in its register function, in this order.
//
// They have a file of their own since it keeps the ecs there is as mesh_anim is registered: the rest of it gets its
// own at its first call, so an ecs a game composes after the builtins is the one that goes through.

#include "ecs/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"
#include "core/api.h"

mesh_anim_component_ids mesh_anim_components;

// cog_skeleton is a bare handle, whole a field named as its own is.
typedef struct skeleton_handle {
    cog_skeleton id;
} skeleton_handle;

static const cog_field skeleton_fields[] = {COG_FIELD_RESOURCE(skeleton_handle, id)};

// cog_skin too.
typedef struct skin_handle {
    cog_skin id;
} skin_handle;

static const cog_field skin_fields[] = {COG_FIELD_RESOURCE(skin_handle, id)};

static const cog_field playing_fields[] = {
    COG_FIELD_RESOURCE(cog_motion_playing, motion),
    COG_FIELD_STRING_REF(cog_motion_playing, body_part),
    COG_FIELD_ENUM(cog_motion_playing, end, "hold", "loop", "give_back"),
    COG_FIELD_UINT32(cog_motion_playing, mix),
    COG_FIELD_FLOAT(cog_motion_playing, weight),
    COG_FIELD_FLOAT(cog_motion_playing, speed),
    COG_FIELD_FLOAT(cog_motion_playing, start),
    COG_FIELD_FLOAT(cog_motion_playing, fade_start),
    COG_FIELD_FLOAT(cog_motion_playing, fade_length),
    COG_FIELD_FLOAT(cog_motion_playing, leaving),
};
static const cog_field motion_state_fields[] = {
    COG_FIELD_STRUCT(cog_motion_state, motions, cog_motion_playing, playing_fields),
    COG_FIELD_SPAWN_TIME(cog_motion_state, spawned),
};

static const cog_field turn_fields[] = {
    COG_FIELD_STRING_REF(cog_joint_turn, joint),
    COG_FIELD_QUAT(cog_joint_turn, rotation),
    COG_FIELD_ENUM(cog_joint_turn, space, "parent", "character", "world"),
    COG_FIELD_ENUM(cog_joint_turn, way, "replace", "add"),
    COG_FIELD_FLOAT(cog_joint_turn, weight),
};
static const cog_field joint_turns_fields[] = {COG_FIELD_STRUCT(cog_joint_turns, turns, cog_joint_turn, turn_fields)};

static const cog_field joint_bind_fields[] = {COG_FIELD_STRING_REF(cog_joint_bind, joint)};

static const cog_field morph_weight_fields[] = {
    COG_FIELD_STRING_REF(cog_morph_weight, target),
    COG_FIELD_FLOAT(cog_morph_weight, weight),
};
static const cog_field morph_weights_fields[] = {
    COG_FIELD_STRUCT(cog_morph_weights, weights, cog_morph_weight, morph_weight_fields)};

#define ROWS(table) table, sizeof table / sizeof *table

static const struct {
    cog_component *id;
    const char *name;
    uint32_t size;
    cog_component_desc desc; // with no field, the component is not described
} components[] = {
    {&mesh_anim_components.skeleton, "cog_skeleton", sizeof(cog_skeleton), {ROWS(skeleton_fields)}},
    {&mesh_anim_components.skin, "cog_skin", sizeof(cog_skin), {ROWS(skin_fields)}},
    {&mesh_anim_components.motion_state, "cog_motion_state", sizeof(cog_motion_state),
     {ROWS(motion_state_fields), .default_value = &mesh_anim_default_motion_state}},
    {&mesh_anim_components.joint_turns, "cog_joint_turns", sizeof(cog_joint_turns), {ROWS(joint_turns_fields)}},
    {&mesh_anim_components.joint_bind, "cog_joint_bind", sizeof(cog_joint_bind), {ROWS(joint_bind_fields)}},
    {&mesh_anim_components.morph_weights, "cog_morph_weights", sizeof(cog_morph_weights),
     {ROWS(morph_weights_fields)}},
    {&mesh_anim_components.box_state, "cog_mesh_anim_box", sizeof(mesh_anim_box_state), {}},
    {&mesh_anim_components.checked_names, "cog_mesh_anim_checked_names", sizeof(mesh_anim_checked_names), {}},
};

void mesh_anim_register_components(void) {
    if (mesh_anim_components.skeleton) return;
    for (size_t i = 0; i < sizeof components / sizeof *components; i++) {
        const cog_component_desc *desc = &components[i].desc;
        cog_component id = *components[i].id = ecs_api->component_register(components[i].name, components[i].size);
        if (!id || (desc->fields && !ecs_api->component_describe(id, desc)))
            core_api->log(COG_LOG_FATAL, "cog_mesh_anim_builtin_register: %s is not registered: a game registers "
                                         "its own components after its plugins", components[i].name);
    }
}

cog_component mesh_anim_skeleton_component(void) {
    return mesh_anim_components.skeleton;
}

cog_component mesh_anim_skin_component(void) {
    return mesh_anim_components.skin;
}

cog_component mesh_anim_motion_state_component(void) {
    return mesh_anim_components.motion_state;
}

cog_component mesh_anim_joint_turns_component(void) {
    return mesh_anim_components.joint_turns;
}

cog_component mesh_anim_joint_bind_component(void) {
    return mesh_anim_components.joint_bind;
}

cog_component mesh_anim_morph_weights_component(void) {
    return mesh_anim_components.morph_weights;
}
