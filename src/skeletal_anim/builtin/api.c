// skeletal_anim's register function and the api it registers (architecture.md, Plugins; api.md, skeletal_anim).

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"

static const cog_skeletal_anim_api api = {
    .skeleton_component = skeletal_anim_skeleton_component,
    .skin_component = skeletal_anim_skin_component,
    .motion_state_component = skeletal_anim_motion_state_component,
    .joint_turns_component = skeletal_anim_joint_turns_component,
    .joint_bind_component = skeletal_anim_joint_bind_component,
    .skeleton_create = skeletal_anim_skeleton_create,
    .skeleton_get = skeletal_anim_skeleton_get,
    .skeleton_destroy = skeletal_anim_skeleton_destroy,
    .skin_create = skeletal_anim_skin_create,
    .skin_get = skeletal_anim_skin_get,
    .skin_destroy = skeletal_anim_skin_destroy,
    .motion_create = skeletal_anim_motion_create,
    .motion_get = skeletal_anim_motion_get,
    .motion_destroy = skeletal_anim_motion_destroy,
    .motion_play = skeletal_anim_motion_play,
    .motion_play_mix = skeletal_anim_motion_play_mix,
    .motion_set_weights = skeletal_anim_motion_set_weights,
    .motion_set_speed = skeletal_anim_motion_set_speed,
    .motion_stop = skeletal_anim_motion_stop,
    .motion_get_time = skeletal_anim_motion_get_time,
    .joint_get_transform = skeletal_anim_joint_get_transform,
    .joint_turn = skeletal_anim_joint_turn,
};

// cog's skeletal_anim, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_SKELETAL_ANIM_API_VERSION;
    return (void *)&api;
}

void cog_skeletal_anim_builtin_register(void) {
    cog_api_register(COG_SKELETAL_ANIM_API, construct_api, nullptr);
    // Nothing unsubscribes, so a second call subscribes no second time.
    if (!skeletal_anim_components.skeleton) {
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, skeletal_anim_place_bound, nullptr);
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, skeletal_anim_update_boxes, nullptr);
        cog_hook_subscribe(COG_SCENE_DRAW_HOOK, skeletal_anim_give_joints, nullptr);
    }
    skeletal_anim_register_components();
}
