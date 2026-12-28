// skeletal_anim's register function and the api it registers (architecture.md, Plugins; api.md, skeletal_anim).

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"

static const cog_skeletal_anim_api api = {
    .skeleton_component = skeletal_anim_skeleton_component,
    .motion_state_component = skeletal_anim_motion_state_component,
    .skeleton_create = skeletal_anim_skeleton_create,
    .skeleton_get = skeletal_anim_skeleton_get,
    .skeleton_destroy = skeletal_anim_skeleton_destroy,
    .motion_create = skeletal_anim_motion_create,
    .motion_get = skeletal_anim_motion_get,
    .motion_destroy = skeletal_anim_motion_destroy,
    .motion_play = skeletal_anim_motion_play,
    .motion_set_speed = skeletal_anim_motion_set_speed,
    .motion_stop = skeletal_anim_motion_stop,
    .motion_get_time = skeletal_anim_motion_get_time,
    .joint_get_transform = skeletal_anim_joint_get_transform,
};

// cog's skeletal_anim, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_SKELETAL_ANIM_API_VERSION;
    return (void *)&api;
}

void cog_skeletal_anim_builtin_register(void) {
    cog_api_register(COG_SKELETAL_ANIM_API, construct_api, nullptr);
    skeletal_anim_register_components();
}
