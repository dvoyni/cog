// How far morph targets take a mesh out of its box (architecture.md, Morph targets, Boxes that grow): by each target's
// reach, worked out as it was packed, and its weight, all added up, so that a shape never leaves the box grown by it.
// It reads no vertex.

#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"

#include <math.h>

// Adds what target does at weight. One below 0 takes the vertices the other way, so the sides change places.
static void add_target(mesh_anim_morph_growth *growth, const mesh_anim_morph_target *target, float weight) {
    const cog_vec3 low = cog_vec3_scale(target->reach.min, weight), high = cog_vec3_scale(target->reach.max, weight);
    growth->sides.min = cog_vec3_add(growth->sides.min, weight < 0 ? high : low);
    growth->sides.max = cog_vec3_add(growth->sides.max, weight < 0 ? low : high);
    growth->distance += fabsf(weight) * target->distance;
}

bool mesh_anim_work_out_morph_growth(cog_scene scene, const cog_world_head *world, cog_entity entity,
                                     const mesh_anim_morph_mesh *morphs, mesh_anim_morph_growth *growth) {
    *growth = (mesh_anim_morph_growth){};
    float weights[COG_MORPH_MAX_TARGETS];
    const uint32_t on_count = mesh_anim_work_out_morph_weights(scene, world, entity, morphs, weights);
    if (!on_count) return false;
    for (uint32_t i = 0; i < morphs->target_count; i++)
        if (weights[i] != 0) add_target(growth, &morphs->targets[i], weights[i]);
    return true;
}
