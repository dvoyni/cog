// Morph targets that motions move (architecture.md, Morph targets, Weights that a motion moves): what of all that a
// character plays shows on each target of a mesh below it. The body parts are gone through from the lowest, as a pose
// is made, COG_BODY_PART_MORPHS after all the joints', but that a target a motion has no track for shows what is below,
// where a joint would stand at rest.
//
// It follows from what the character plays and from the scene's clock alone, and keeps nothing.

#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"

#include <string.h>

uint32_t mesh_anim_list_showing_on(cog_scene scene, const cog_world_head *world, cog_entity entity,
                                   cog_skeleton skeleton, mesh_anim_showing showing[COG_MOTION_MAX_PLAYING]) {
    mesh_anim_character character = {.entity = entity, .skeleton_id = skeleton};
    if (!cog_record_value(cog_world_record(world, character.entity), mesh_anim_components.motion_state)) return 0;
    cog_resource_state state;
    character.skeleton = mesh_anim_read_skeleton_state(character.skeleton_id, nullptr, &state, nullptr);
    if (!character.skeleton) return 0;
    character.world = scene_api->get_world(scene, nullptr);
    character.time = scene_api->get_time(scene);
    return mesh_anim_list_showing(&character, showing);
}

uint32_t mesh_anim_list_showing_above(cog_scene scene, const cog_world_head *world, cog_entity entity,
                                      mesh_anim_showing showing[COG_MOTION_MAX_PLAYING]) {
    cog_skeleton skeleton;
    const cog_entity character = mesh_anim_find_character_above(world, entity, &skeleton);
    return mesh_anim_list_showing_on(scene, world, character, skeleton, showing);
}

// Moves weights by count of showing, all on one body part. False where they move none.
static bool play_layer(const mesh_anim_showing *showing, uint32_t count, const mesh_anim_morph_mesh *morphs,
                       const bool *is_given, float *weights) {
    // What the motions give each target together, and by how much of them all.
    float sums[COG_MORPH_MAX_TARGETS], shares[COG_MORPH_MAX_TARGETS];
    memset(sums, 0, morphs->target_count * sizeof *sums);
    memset(shares, 0, morphs->target_count * sizeof *shares);
    bool is_any_moved = false;
    for (uint32_t i = 0; i < count; i++) {
        const mesh_anim_motion *motion = showing[i].motion;
        for (uint32_t track = 0; track < mesh_anim_count_morph_tracks(motion); track++) {
            const uint32_t target = mesh_anim_find_morph_target(morphs, mesh_anim_get_track_target(motion, track));
            if (target == mesh_anim_no_target || is_given[target]) continue;
            sums[target] += showing[i].weight * mesh_anim_read_track_weight(motion, track, showing[i].time);
            shares[target] += showing[i].weight;
            is_any_moved = true;
        }
    }
    if (!is_any_moved) return false;
    for (uint32_t i = 0; i < morphs->target_count; i++)
        weights[i] = sums[i] + (1 - shares[i]) * weights[i];
    return true;
}

bool mesh_anim_play_morphs(const mesh_anim_showing *showing, uint32_t count, const mesh_anim_morph_mesh *morphs,
                           const bool *is_given, float *weights) {
    bool is_any_moved = false;
    for (uint32_t first = 0, layer_count; first < count; first += layer_count) {
        layer_count = mesh_anim_count_layer(&showing[first], count - first);
        is_any_moved |= play_layer(&showing[first], layer_count, morphs, is_given, weights);
    }
    return is_any_moved;
}

// Whether motion has a track for target, core_api->string_keep's as its own are.
static bool is_target_moved(const mesh_anim_motion *motion, const char *target) {
    for (uint32_t track = 0; track < mesh_anim_count_morph_tracks(motion); track++)
        if (mesh_anim_get_track_target(motion, track) == target) return true;
    return false;
}

bool mesh_anim_is_default_showing(const mesh_anim_showing *showing, uint32_t count, const char *target) {
    for (uint32_t first = 0, end; first < count; first = end) {
        end = first + mesh_anim_count_layer(&showing[first], count - first);
        // As play_layer has it, rounding aside.
        float share = 0;
        for (uint32_t i = first; i < end; i++)
            if (is_target_moved(showing[i].motion, target)) share += showing[i].weight;
        if (share >= 1 - 1e-4f) return false;
    }
    return true;
}
