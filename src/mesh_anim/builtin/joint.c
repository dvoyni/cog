// Where a character's joint is (architecture.md, Skeletal animation, Joints asked for, hung on and turned), read from
// the pose of the whole character.

#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"
#include "core/matrix_split.h"

cog_mat4 mesh_anim_get_joint_matrix(const mesh_anim_pose *pose, uint32_t joint) {
    cog_mat4 matrix = cog_mat4_identity();
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 4; column++)
            matrix.m[column * 4 + row] = pose->matrices[joint].rows[row][column];
    return matrix;
}

bool mesh_anim_joint_get_transform(cog_scene scene, cog_entity entity, const char *name, cog_joint_space space,
                                   cog_transform *transform) {
    static const char call[] = "mesh_anim_api->joint_get_transform";
    if (!transform) {
        core_api->fail_at_call(call, "transform is NULL");
        return false;
    }
    *transform = (cog_transform){.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};
    if (space > COG_JOINT_SPACE_WORLD) {
        core_api->fail_at_call(call, "space is %u, no cog_joint_space", (unsigned)space);
        return false;
    }
    mesh_anim_character character;
    uint32_t joint;
    if (!mesh_anim_find_character_joint(scene, entity, name, call, &character, &joint)) return false;

    const mesh_anim_pose pose = mesh_anim_get_pose(&character);
    if (space == COG_JOINT_SPACE_PARENT) {
        *transform = mesh_anim_get_place(pose.places, joint);
        return true;
    }
    cog_mat4 matrix = mesh_anim_get_joint_matrix(&pose, joint);
    if (space == COG_JOINT_SPACE_WORLD)
        matrix = cog_mat4_mul(scene_api->entity_world_transform(character.world, entity), matrix);
    const cog_matrix_parts parts = cog_matrix_split(matrix.m);
    *transform = (cog_transform){parts.position, parts.rotation, parts.scale};
    return true;
}
