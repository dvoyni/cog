// skeletal_anim's components (architecture.md, ECS, Components and Described components): registered with ecs and
// described in its register function, in this order.
//
// They have a file of their own since it keeps the ecs there is as skeletal_anim is registered: the rest of it gets its
// own at its first call, so an ecs a game composes after the builtins is the one that goes through.

#include "ecs/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

skeletal_anim_component_ids skeletal_anim_components;

// cog_skeleton is a bare handle, whole a field named as its own is.
typedef struct skeleton_handle {
    cog_skeleton id;
} skeleton_handle;

static const cog_field skeleton_fields[] = {COG_FIELD_RESOURCE(skeleton_handle, id)};

static const cog_field joint_bind_fields[] = {COG_FIELD_STRING_REF(cog_joint_bind, joint)};

#define ROWS(table) table, sizeof table / sizeof *table

static const struct {
    cog_component *id;
    const char *name;
    uint32_t size;
    cog_component_desc desc;
} components[] = {
    {&skeletal_anim_components.skeleton, "cog_skeleton", sizeof(cog_skeleton), {ROWS(skeleton_fields)}},
    {&skeletal_anim_components.joint_bind, "cog_joint_bind", sizeof(cog_joint_bind), {ROWS(joint_bind_fields)}},
};

void skeletal_anim_register_components(void) {
    if (skeletal_anim_components.skeleton) return;
    for (size_t i = 0; i < sizeof components / sizeof *components; i++) {
        cog_component id = *components[i].id = ecs_api->component_register(components[i].name, components[i].size);
        if (!id || !ecs_api->component_describe(id, &components[i].desc))
            core_api->log(COG_LOG_FATAL, "cog_skeletal_anim_builtin_register: %s is not registered: a game registers "
                                         "its own components after its plugins", components[i].name);
    }
}

cog_component skeletal_anim_skeleton_component(void) {
    return skeletal_anim_components.skeleton;
}

cog_component skeletal_anim_joint_bind_component(void) {
    return skeletal_anim_components.joint_bind;
}
