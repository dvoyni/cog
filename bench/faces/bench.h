// What the benchmark's two parts share: bench.c, the scenes and their times, and models.c, the faces and the bodies
// that stand in them.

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

enum { FACE_TARGET_COUNT = 52, FACE_TARGETS_ON = 30, BODY_TARGET_COUNT = 8, BODY_TARGETS_ON = 2 };

// One shape as three meshes: with no targets, with targets as real files have them, and, for a face, with ones no
// real file has, each moving vertices from all over the mesh.
typedef struct model {
    cog_mesh plain, targeted, scattered;
} model;

// A head of 7056 vertices and 52 targets, 2 m high, and a body of 3025 with 8, each moving all of it, bent by 50
// joints, four to a vertex, 1.8 m high.
extern model face, body;

// The body's joints, and a pose that turns each of them.
extern cog_skeleton skeleton;
extern cog_skin skin;
extern cog_motion pose;

// lit's, of one colour.
extern cog_material material;

// Makes all of those, once.
void create_models(void);

// The weights of the number-th of many of a model, no two alike: on_count of its target_count targets are on.
cog_morph_weights make_weights(uint32_t number, uint32_t target_count, uint32_t on_count);

#endif // BENCH_H
