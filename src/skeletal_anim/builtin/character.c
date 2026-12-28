// Characters (architecture.md, Skeletal animation, A character): the skeleton of an entity, and how it stands.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

bool skeletal_anim_find_character(cog_scene scene, cog_entity entity, const char *call,
                                  skeletal_anim_character *character) {
    const cog_world world = scene_api->get_world(scene, call);
    if (!world.id || !ecs_api->entity_is_alive(world, entity)) return false;
    const cog_skeleton *held = ecs_api->entity_read(world, entity, skeletal_anim_components.skeleton);
    if (!held || !held->id) {
        core_api->fail_at_call(call, "entity %u has no skeleton", entity.index);
        return false;
    }
    const skeletal_anim_skeleton *skeleton = skeletal_anim_read_skeleton(*held, call);
    *character = (skeletal_anim_character){world, skeleton};
    return skeleton;
}

skeletal_anim_pose skeletal_anim_get_pose(const skeletal_anim_character *character) {
    return character->skeleton->rest;
}
