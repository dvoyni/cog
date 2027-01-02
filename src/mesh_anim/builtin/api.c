// mesh_anim's register function and the api it registers (architecture.md, Plugins; api.md, mesh_anim).

#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"

static const cog_mesh_anim_api api = {
    .skeleton_component = mesh_anim_skeleton_component,
    .skin_component = mesh_anim_skin_component,
    .motion_state_component = mesh_anim_motion_state_component,
    .joint_turns_component = mesh_anim_joint_turns_component,
    .joint_bind_component = mesh_anim_joint_bind_component,
    .morph_weights_component = mesh_anim_morph_weights_component,
    .skeleton_create = mesh_anim_skeleton_create,
    .skeleton_get = mesh_anim_skeleton_get,
    .skeleton_destroy = mesh_anim_skeleton_destroy,
    .skin_create = mesh_anim_skin_create,
    .skin_get = mesh_anim_skin_get,
    .skin_destroy = mesh_anim_skin_destroy,
    .motion_create = mesh_anim_motion_create,
    .motion_get = mesh_anim_motion_get,
    .motion_destroy = mesh_anim_motion_destroy,
    .motion_play = mesh_anim_motion_play,
    .motion_play_mix = mesh_anim_motion_play_mix,
    .motion_set_weights = mesh_anim_motion_set_weights,
    .motion_set_speed = mesh_anim_motion_set_speed,
    .motion_stop = mesh_anim_motion_stop,
    .motion_get_time = mesh_anim_motion_get_time,
    .joint_get_transform = mesh_anim_joint_get_transform,
    .joint_turn = mesh_anim_joint_turn,
    .morph_mesh_create = mesh_anim_morph_mesh_create,
    .morph_set_weight = mesh_anim_morph_set_weight,
    .morph_clear_weight = mesh_anim_morph_clear_weight,
    .morph_get_weight = mesh_anim_morph_get_weight,
    .morph_get_targets = mesh_anim_morph_get_targets,
    .set_settings = mesh_anim_set_settings,
    .get_settings = mesh_anim_get_settings,
};

// cog's mesh_anim, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_MESH_ANIM_API_VERSION;
    return (void *)&api;
}

void cog_mesh_anim_builtin_register(void) {
    cog_api_register(COG_MESH_ANIM_API, construct_api, nullptr);
    // Nothing unsubscribes, so a second call subscribes no second time.
    if (!mesh_anim_components.skeleton) {
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, mesh_anim_place_bound, nullptr);
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, mesh_anim_update_boxes, nullptr);
        cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, mesh_anim_watch_morph_names, nullptr);
        cog_hook_subscribe(COG_SCENE_DRAW_HOOK, mesh_anim_give_joints, nullptr);
        cog_hook_subscribe(COG_SCENE_DRAW_HOOK, mesh_anim_give_moved_vertices, nullptr);
        cog_hook_subscribe(COG_SCENE_DRAW_HOOK, mesh_anim_check_morph_names, nullptr);
        cog_hook_subscribe(COG_SCENE_MOVE_VERTICES_HOOK, mesh_anim_move_vertices, nullptr);
        mesh_anim_fill_morph_hooks((mesh_anim_morph_hooks){mesh_anim_embed_morph_dispatch, mesh_anim_drop_boxes});
    }
    mesh_anim_register_components();
}
