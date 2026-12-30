// What the benchmark's parts share: bench.c, the scenes and their times, models.c and targets.c, what stands in them,
// the second with morph targets, and packing.c, a face's targets packed.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

// Got right after the composition.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_mesh_anim_api *mesh_anim_api;
extern const cog_fs_api *fs_api;

enum { HERO_MOTION_COUNT = 16, FACE_COUNT = 10, FACE_TARGET_COUNT = 52 };

// A character of 50 joints, 30 of them its fingers', and its motions of 1.4 seconds, 30 keys a second, each of which
// turns every joint and moves the hips.
extern cog_skeleton hero_skeleton;
extern cog_skin hero_skin;
extern cog_motion hero_motions[HERO_MOTION_COUNT];

// A thing with one joint, a windmill's sails or a chest's lid, and its motion, 1 second long.
extern cog_skeleton hinge_skeleton;
extern cog_motion hinge_motion;

// The mesh of everything, which joints bend where its entity has a skin, and its material.
extern cog_mesh mesh;
extern cog_material material;

// Makes all of those, once.
void create_models(void);

// One more motion of the hero's, seed telling it from the others.
cog_motion create_hero_motion(int seed);

// Two meshes with morph targets, by target_names, one of the hero's and one of a face's, which has them all, and what
// each face plays: 10 seconds of a track for each of them, 30 keys a second, some 30 of them above 0 at a time.
extern char target_names[FACE_TARGET_COUNT][32];
extern cog_mesh crowd_mesh, face_mesh;
extern cog_motion face_motions[FACE_COUNT];

// Makes all of those, once, after create_models.
void create_targets(void);

// One more motion of a face's, seed telling it from the others.
cog_motion create_face_motion(int seed);

// Times a face of 60 targets packed, by itself and as a model's file loads, and prints a row for each. False where it
// does not load.
bool time_face_packing(void);

// Prints a row of one column, the least and the median of count times in milliseconds, which it sorts.
void print_single(const char *name, double *times, uint32_t count);

#endif // BENCH_H
