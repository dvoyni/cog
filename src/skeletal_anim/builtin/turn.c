// Joints turned by the game (architecture.md, Skeletal animation, Joints asked for, hung on and turned): a character's
// cog_joint_turns, written by the call here, and put on its places after all that plays, from the root down.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"
#include "core/matrix_split.h"

#include <math.h>
#include <string.h>

// ---- the turns that show

bool skeletal_anim_has_world_turn(const cog_joint_turns *turns) {
    for (uint32_t i = 0; turns && i < COG_JOINT_MAX_TURNS; i++)
        if (turns->turns[i].joint && turns->turns[i].space == COG_JOINT_SPACE_WORLD) return true;
    return false;
}

void skeletal_anim_list_turns(const skeletal_anim_character *character, skeletal_anim_turn_list *list) {
    list->count = 0;
    const cog_joint_turns *held =
        ecs_api->entity_read(character->world, character->entity, skeletal_anim_components.joint_turns);
    if (!held) return;
    for (uint32_t i = 0; i < COG_JOINT_MAX_TURNS; i++) {
        const cog_joint_turn *turn = &held->turns[i];
        if (!turn->joint || !(turn->weight > 0)) continue;
        const uint32_t joint = skeletal_anim_find_joint(character->skeleton, turn->joint);
        if (joint == skeletal_anim_no_joint) continue;
        uint32_t at = list->count++;
        for (; at > 0 && list->turns[at - 1].joint > joint; at--) list->turns[at] = list->turns[at - 1];
        list->turns[at] = (skeletal_anim_shown_turn){joint, skeletal_anim_make_unit(turn->rotation), turn->space,
                                                     turn->way, fminf(turn->weight, 1)};
    }
    list->is_in_world = list->count && skeletal_anim_has_world_turn(held);
    if (list->is_in_world)
        list->character_to_world = scene_api->entity_world_transform(character->world, character->entity);
}

bool skeletal_anim_is_same_turn_list(const skeletal_anim_turn_list *a, const skeletal_anim_turn_list *b) {
    if (a->count != b->count) return false;
    if (!a->count) return true;
    return memcmp(a->turns, b->turns, a->count * sizeof *a->turns) == 0 && a->is_in_world == b->is_in_world &&
           (!a->is_in_world || memcmp(&a->character_to_world, &b->character_to_world, sizeof(cog_mat4)) == 0);
}

// ---- put on a pose

// The matrix from the space of joint's parent to the character's.
static cog_mat4 make_parent_matrix(const uint32_t *parents, const skeletal_anim_places *places, uint32_t joint) {
    cog_mat4 matrix = cog_mat4_identity();
    for (uint32_t above = parents[joint]; above != skeletal_anim_no_joint; above = parents[above]) {
        const cog_transform place = skeletal_anim_get_place(places, above);
        matrix = cog_mat4_mul(cog_mat4_trs(place.position, place.rotation, place.scale), matrix);
    }
    return matrix;
}

// What turn makes of current, a rotation in the space of its joint's parent, at full weight. In another space it goes
// through matrices and not through rotations alone, so that it is right below a scale that mirrors too.
static cog_quat turn_fully(const skeletal_anim_turn_list *list, const skeletal_anim_shown_turn *turn, cog_quat current,
                           const uint32_t *parents, const skeletal_anim_places *places) {
    if (turn->space == COG_JOINT_SPACE_PARENT)
        return turn->way == COG_JOINT_TURN_ADD ? cog_quat_mul(turn->rotation, current) : turn->rotation;
    cog_mat4 from_parent = make_parent_matrix(parents, places, turn->joint);
    if (turn->space == COG_JOINT_SPACE_WORLD) from_parent = cog_mat4_mul(list->character_to_world, from_parent);
    cog_mat4 turned = cog_mat4_from_quat(turn->rotation);
    if (turn->way == COG_JOINT_TURN_ADD)
        turned = cog_mat4_mul(turned, cog_mat4_mul(from_parent, cog_mat4_from_quat(current)));
    return cog_matrix_split(cog_mat4_mul(cog_mat4_invert(from_parent), turned).m).rotation;
}

void skeletal_anim_turn_joints(const skeletal_anim_turn_list *list, const uint32_t *parents,
                               skeletal_anim_places *places) {
    for (uint32_t i = 0; i < list->count; i++) {
        const skeletal_anim_shown_turn *turn = &list->turns[i];
        const cog_quat current = skeletal_anim_get_place(places, turn->joint).rotation;
        const cog_quat turned =
            cog_quat_slerp(current, turn_fully(list, turn, current, parents, places), turn->weight);
        skeletal_anim_vector *rotation = places[turn->joint / 4].rotation;
        const uint32_t lane = turn->joint % 4;
        rotation[0][lane] = turned.x;
        rotation[1][lane] = turned.y;
        rotation[2][lane] = turned.z;
        rotation[3][lane] = turned.w;
    }
}

// ---- the call

static bool check_turn(cog_quat rotation, cog_joint_space space, cog_joint_turn_way way, float weight,
                       const char *call) {
    if (space > COG_JOINT_SPACE_WORLD) {
        core_api->fail_at_call(call, "space is %u, no cog_joint_space", (unsigned)space);
    } else if (way > COG_JOINT_TURN_ADD) {
        core_api->fail_at_call(call, "way is %u, no cog_joint_turn_way", (unsigned)way);
    } else if (!isfinite(rotation.x) || !isfinite(rotation.y) || !isfinite(rotation.z) || !isfinite(rotation.w)) {
        core_api->fail_at_call(call, "rotation has a number that is not finite");
    } else if (isnan(weight)) {
        core_api->fail_at_call(call, "weight is not a number");
    } else {
        return true;
    }
    return false;
}

bool skeletal_anim_joint_turn(cog_scene scene, cog_entity entity, const char *joint, cog_quat rotation,
                              cog_joint_space space, cog_joint_turn_way way, float weight) {
    static const char call[] = "skeletal_anim_api->joint_turn";
    skeletal_anim_character character;
    uint32_t found;
    if (!check_turn(rotation, space, way, weight, call) ||
        !skeletal_anim_find_character_joint(scene, entity, joint, call, &character, &found))
        return false;

    const cog_component component = skeletal_anim_components.joint_turns;
    const cog_joint_turns *held = ecs_api->entity_read(character.world, entity, component);
    if (!held && !(weight > 0)) return true;
    cog_joint_turns turns = held ? *held : (cog_joint_turns){};
    cog_joint_turn *place = nullptr;
    for (uint32_t i = 0; i < COG_JOINT_MAX_TURNS; i++) {
        cog_joint_turn *turn = &turns.turns[i];
        if (turn->joint && strcmp(turn->joint, joint) == 0) *turn = (cog_joint_turn){};
        if (!turn->joint && !place) place = turn;
    }
    if (weight > 0) {
        if (!place) {
            core_api->fail_at_call(call, "%d joints of entity %u are turned already, the most there may be",
                                   COG_JOINT_MAX_TURNS, entity.index);
            return false;
        }
        *place = (cog_joint_turn){core_api->string_keep(joint), rotation, space, way, fminf(weight, 1)};
    }
    skeletal_anim_write_component(character.world, entity, component, &turns, sizeof turns, call);
    return true;
}
