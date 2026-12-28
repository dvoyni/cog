// What the benchmark's two parts share: bench.c, the scenes and their times, and models.c, what stands in them.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

// Got right after the composition.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_gfx_api *gfx_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_skeletal_anim_api *skeletal_anim_api;

enum { HERO_MOTION_COUNT = 16 };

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

#endif // BENCH_H
