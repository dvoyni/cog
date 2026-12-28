// skeletal_anim's private header: what each part of it offers the rest (architecture.md, Skeletal animation).

#ifndef COG_SKELETAL_ANIM_H
#define COG_SKELETAL_ANIM_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// skeletal_anim's api's functions, which api.c puts in its struct (api.md, skeletal_anim), named skeletal_anim_<field>.
// Its own files call them directly; every other module reaches them through the registry.
cog_component skeletal_anim_skeleton_component(void);
cog_component skeletal_anim_joint_bind_component(void);
COG_THREADSAFE cog_skeleton skeletal_anim_skeleton_create(cog_resource res, const cog_skeleton_desc *desc);
COG_THREADSAFE cog_skeleton skeletal_anim_skeleton_get(const char *id);
COG_THREADSAFE void skeletal_anim_skeleton_destroy(cog_skeleton skeleton);
bool skeletal_anim_joint_get_transform(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space,
                                       cog_transform *transform);

// ---- components (components.c)

// The components' ids, in the order they are registered in.
typedef struct skeletal_anim_component_ids {
    cog_component skeleton, joint_bind;
} skeletal_anim_component_ids;

extern skeletal_anim_component_ids skeletal_anim_components;

// Registers the components with ecs, once, and describes them (architecture.md, ECS, Described components), as
// skeletal_anim is registered, so after ecs is: the process ends with a fatal log without it, or where a component has
// a name of theirs already.
void skeletal_anim_register_components(void);

// ---- poses (pose.c)

// The compiler's vector of 4 floats, which it makes each processor's own.
typedef float skeletal_anim_vector __attribute__((vector_size(16)));

// The places of 4 joints one after another, each in its parent's space, a joint a lane, so that one instruction works
// on the 4. A skeleton's joints fill its groups in their order, and the lanes left over in the last stand nowhere
// else than their parent.
typedef struct skeletal_anim_places {
    skeletal_anim_vector rotation[4]; // x, y, z and w, together 1 long
    skeletal_anim_vector position[3];
    skeletal_anim_vector scale[3];
} skeletal_anim_places;

// A joint's matrix, from its own space to the character's: its 3 rows, the fourth being 0, 0, 0, 1.
typedef struct skeletal_anim_matrix {
    skeletal_anim_vector rows[3];
} skeletal_anim_matrix;

// How a character's joints stand at one moment.
typedef struct skeletal_anim_pose {
    const skeletal_anim_places *places;   // a group for every 4 joints
    const skeletal_anim_matrix *matrices; // one for each joint
} skeletal_anim_pose;

constexpr uint32_t skeletal_anim_no_joint = UINT32_MAX;

// Works out the matrices of joint_count joints, which stand in places, each below the joint that parents gives it,
// one before it, or skeletal_anim_no_joint. It keeps nothing and writes matrices alone, so any number of threads may
// call it, each with matrices of its own.
void skeletal_anim_work_out_matrices(const uint32_t *parents, uint32_t joint_count, const skeletal_anim_places *places,
                                     skeletal_anim_matrix *matrices);

// ---- skeletons (skeleton.c)

typedef struct skeletal_anim_named_joint {
    const char *name;
    uint32_t joint;
} skeletal_anim_named_joint;

// A skeleton's joints, each after its parent, which its desc need not have. It never changes.
typedef struct skeletal_anim_skeleton {
    uint32_t joint_count;
    const uint32_t *parents;                // skeletal_anim_no_joint for none
    const skeletal_anim_named_joint *names; // by their names
    skeletal_anim_pose rest;                // while nothing plays
} skeletal_anim_skeleton;

// The joint of that name, or skeletal_anim_no_joint.
uint32_t skeletal_anim_find_joint(const skeletal_anim_skeleton *skeleton, const char *name);

// skeleton's object while it is READY, valid until the frame ends though it is destroyed meanwhile. NULL otherwise:
// silently while it loads, failing call for one that is gone, has failed or is another type's resource.
COG_THREADSAFE const skeletal_anim_skeleton *skeletal_anim_read_skeleton(cog_skeleton skeleton, const char *call);

// ---- characters (character.c)

// What a call on a character works with.
typedef struct skeletal_anim_character {
    cog_world world;
    const skeletal_anim_skeleton *skeleton;
} skeletal_anim_character;

// Finds the character that entity is in scene's world. False, failing call, for one with no skeleton, and as
// skeletal_anim_read_skeleton gives NULL; silently for scene 0 and an entity not alive in that world.
bool skeletal_anim_find_character(cog_scene scene, cog_entity entity, const char *call,
                                  skeletal_anim_character *character);

// How the character stands as its scene's clock does.
skeletal_anim_pose skeletal_anim_get_pose(const skeletal_anim_character *character);

// ---- joints (joint.c)

// Joint's place in its parent's space.
cog_transform skeletal_anim_get_joint_place(const skeletal_anim_pose *pose, uint32_t joint);

// Joint's matrix to the character's space, in cog's form, by columns.
cog_mat4 skeletal_anim_get_joint_matrix(const skeletal_anim_pose *pose, uint32_t joint);

// ---- things hung on joints (bind.c)

// COG_SCENE_UPDATE_HOOK's subscriber: writes the cog_transform of each entity of the scene with a cog_joint_bind whose
// joint's place is not what it holds.
void skeletal_anim_place_bound(void *payload, void *data);

#endif // COG_SKELETAL_ANIM_H
