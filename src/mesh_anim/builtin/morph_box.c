// How far morph targets take a mesh out of its box (architecture.md, Morph targets, Boxes that grow): by each target's
// reach, worked out as it was packed, and its weight, all added up, so that a shape never leaves the box grown by it.
// It reads no vertex.
//
// A motion has one growth for each mesh, made at its first ask and kept, the largest at any of its keys, so that a box
// stands while the motion plays on. Those of all motions that show are added in full, whatever their shares, and so is
// each weight that the game gives and each default that may show: that is never less than what a target comes to by all
// of them together, and stays the same all through a fade.

#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

static void add_growth(mesh_anim_morph_growth *growth, const mesh_anim_morph_growth *added) {
    growth->sides.min = cog_vec3_add(growth->sides.min, added->sides.min);
    growth->sides.max = cog_vec3_add(growth->sides.max, added->sides.max);
    growth->distance += added->distance;
    growth->is_any_on |= added->is_any_on;
}

// Adds what target does at weight. One below 0 takes the vertices the other way, so the sides change places.
static void add_target(mesh_anim_morph_growth *growth, const mesh_anim_morph_target *target, float weight) {
    const cog_vec3 low = cog_vec3_scale(target->reach.min, weight), high = cog_vec3_scale(target->reach.max, weight);
    add_growth(growth, &(mesh_anim_morph_growth){
                           .sides = weight < 0 ? (cog_box){high, low} : (cog_box){low, high},
                           .distance = fabsf(weight) * target->distance,
                           .is_any_on = weight != 0,
                       });
}

// ---- a motion's

// A motion's growth as it is made, and which targets of the mesh it moves, by which of its tracks.
typedef struct growth_making {
    mesh_anim_morph_growth growth;
    uint32_t moved_count;
    uint32_t tracks[COG_MORPH_MAX_TARGETS];
    const mesh_anim_morph_target *targets[COG_MORPH_MAX_TARGETS];
} growth_making;

// mesh_anim_visit_morph_keys' visit.
static void join_moment(void *payload, const float *weights) {
    growth_making *making = payload;
    mesh_anim_morph_growth moment = {};
    for (uint32_t i = 0; i < making->moved_count; i++)
        add_target(&moment, making->targets[i], weights[i]);
    making->growth.sides = mesh_anim_join_boxes(&making->growth.sides, &moment.sides);
    making->growth.distance = fmaxf(making->growth.distance, moment.distance);
    making->growth.is_any_on |= moment.is_any_on;
}

static mesh_anim_morph_growth make_motion_growth(const mesh_anim_morph_mesh *morphs, const mesh_anim_motion *motion) {
    growth_making making;
    making.growth = (mesh_anim_morph_growth){};
    making.moved_count = 0;
    // No two tracks move one target.
    for (uint32_t track = 0; track < mesh_anim_count_morph_tracks(motion); track++) {
        const uint32_t target = mesh_anim_find_morph_target(morphs, mesh_anim_get_track_target(motion, track));
        if (target == mesh_anim_no_target) continue;
        making.tracks[making.moved_count] = track;
        making.targets[making.moved_count++] = &morphs->targets[target];
    }
    mesh_anim_visit_morph_keys(motion, making.tracks, making.moved_count, join_moment, &making);
    return making.growth;
}

static mesh_anim_morph_growth get_motion_growth(const mesh_anim_morph_mesh *morphs, const mesh_anim_motion *motion) {
    bool is_new;
    mesh_anim_kept_box *kept =
        mesh_anim_keep_box((const void *const[mesh_anim_made_of_count]){morphs, motion}, &is_new);
    if (is_new) kept->growth = make_motion_growth(morphs, motion);
    return kept->growth;
}

// ---- a mesh's

mesh_anim_morph_growth mesh_anim_work_out_morph_growth(const cog_world_head *world, cog_entity entity,
                                                       const mesh_anim_morph_mesh *morphs,
                                                       const mesh_anim_showing *showing, uint32_t count) {
    mesh_anim_morph_growth growth = {};
    float given[COG_MORPH_MAX_TARGETS];
    bool is_given[COG_MORPH_MAX_TARGETS] = {};
    mesh_anim_read_given_weights(world, entity, morphs, is_given, given);
    for (uint32_t i = 0; i < morphs->target_count; i++) {
        const mesh_anim_morph_target *target = &morphs->targets[i];
        if (is_given[i]) add_target(&growth, target, given[i]);
        else if (target->default_weight != 0 && mesh_anim_is_default_showing(showing, count, target->name))
            add_target(&growth, target, target->default_weight);
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!mesh_anim_count_morph_tracks(showing[i].motion)) continue;
        const mesh_anim_morph_growth of_motion = get_motion_growth(morphs, showing[i].motion);
        add_growth(&growth, &of_motion);
    }
    return growth;
}
