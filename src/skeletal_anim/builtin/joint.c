// Where a character's joint is (architecture.md, Skeletal animation, Joints asked for, hung on and turned), read from
// the pose of the whole character.

#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"
#include "core/matrix_split.h"

// Joint's place in its parent's space.
static cog_transform get_place(const skeletal_anim_pose *pose, uint32_t joint) {
    const skeletal_anim_places *group = &pose->places[joint / 4];
    const uint32_t lane = joint % 4;
    return (cog_transform){
        .position = {group->position[0][lane], group->position[1][lane], group->position[2][lane]},
        .rotation = {group->rotation[0][lane], group->rotation[1][lane], group->rotation[2][lane],
                     group->rotation[3][lane]},
        .scale = {group->scale[0][lane], group->scale[1][lane], group->scale[2][lane]},
    };
}

// Joint's matrix to the character's space, in cog's form, by columns.
static cog_mat4 get_matrix(const skeletal_anim_pose *pose, uint32_t joint) {
    cog_mat4 matrix = cog_mat4_identity();
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 4; column++)
            matrix.m[column * 4 + row] = pose->matrices[joint].rows[row][column];
    return matrix;
}

bool skeletal_anim_joint_get_transform(cog_scene scene, cog_entity entity, const char *name, cog_joint_space space,
                                       cog_transform *transform) {
    static const char call[] = "skeletal_anim_api->joint_get_transform";
    if (!transform) {
        core_api->fail_at_call(call, "transform is NULL");
        return false;
    }
    *transform = (cog_transform){.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};
    if (!name) {
        core_api->fail_at_call(call, "joint is NULL");
        return false;
    }
    if (space > COG_JOINT_SPACE_WORLD) {
        core_api->fail_at_call(call, "space is %u, no cog_joint_space", (unsigned)space);
        return false;
    }
    skeletal_anim_character character;
    if (!skeletal_anim_find_character(scene, entity, call, &character)) return false;
    const uint32_t joint = skeletal_anim_find_joint(character.skeleton, name);
    if (joint == skeletal_anim_no_joint) {
        core_api->fail_at_call(call, "the skeleton of entity %u has no joint \"%s\"", entity.index, name);
        return false;
    }

    const skeletal_anim_pose pose = skeletal_anim_get_pose(&character);
    if (space == COG_JOINT_SPACE_PARENT) {
        *transform = get_place(&pose, joint);
        return true;
    }
    cog_mat4 matrix = get_matrix(&pose, joint);
    if (space == COG_JOINT_SPACE_WORLD)
        matrix = cog_mat4_mul(scene_api->entity_world_transform(character.world, entity), matrix);
    const cog_matrix_parts parts = cog_matrix_split(matrix.m);
    *transform = (cog_transform){parts.position, parts.rotation, parts.scale};
    return true;
}
