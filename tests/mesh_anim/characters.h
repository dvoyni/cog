// What the tests of skeletal animation share: the child's engine they compose, skeletons and characters made in code
// and copied by a save, and transforms compared.

#pragma once

#include "scene/entities.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static char logged[512];

static inline void keep_log(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_WARN) snprintf(logged, sizeof logged, "%s", message);
}

[[maybe_unused]] static uint32_t warning_count;

// keep_log, which counts them too.
static inline void count_warnings(void *, cog_log_level level, const char *message) {
    warning_count += level >= COG_LOG_WARN;
    keep_log(nullptr, level, message);
}

// Composes the child's engine, whose errors are kept in logged.
static inline void compose(void) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->on_log(keep_log, nullptr);
}

static inline int run_body(void *body) {
    ((void (*)(void))body)();
    return 0;
}

// Runs body in a loop whose steps are seconds long.
static inline void run_stepping(float seconds, void (*body)(void)) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true, .frame_time = seconds}, run_body, (void *)body));
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

// A quarter turn to the left about +Z, so that +X becomes +Y.
#define QUARTER_TURN {0, 0, 0.70710678f, 0.70710678f}

[[maybe_unused]] static const cog_quat unturned = {0, 0, 0, 1};
[[maybe_unused]] static const cog_vec3 unscaled = {1, 1, 1};

static inline cog_skeleton create_skeleton(const cog_joint *joints, uint32_t count) {
    return mesh_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){joints, count});
}

// A motion of a lid, on a skeleton that has no other joint, which no body's has.
static inline cog_motion create_foreign_motion(void) {
    const cog_joint lid = {"lid", nullptr, {{}, unturned, unscaled}};
    const cog_motion_track track = {"lid", COG_MOTION_TRACK_MOVE, false, 1, (const float[]){0},
                                    (const float[]){0, 0, 0}};
    return mesh_anim_api->motion_create(core_api->new_resource_id(),
                                        &(cog_motion_desc){create_skeleton(&lid, 1), &track, 1});
}

// Each of its numbers from -size to size.
static inline cog_vec3 pick_vector(cog_rng *rng, float size) {
    return (cog_vec3){(core_api->rng_float(rng) * 2 - 1) * size, (core_api->rng_float(rng) * 2 - 1) * size,
                      (core_api->rng_float(rng) * 2 - 1) * size};
}

// A triangle about the origin, 100 wide and high, with those morph targets, into res.
static inline cog_mesh create_morph_mesh(cog_resource res, const cog_morph_target *targets, uint32_t count) {
    static const cog_vec3 corners[3] = {{-50, -50, 0}, {50, -50, 0}, {0, 50, 0}};
    return mesh_anim_api->morph_mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners),
                                            (cog_bytes){}, targets, count);
}

// A character of skeleton at a place in world, below parent.
static inline cog_entity create_character(cog_world world, cog_entity parent, cog_transform place,
                                          cog_skeleton skeleton) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        mesh_anim_api->skeleton_component()};
    return entity_in(world, components, (const void *const[]){&place, &(cog_node){.parent = parent}, &skeleton}, 3);
}

// The one entity of in with a skeleton.
static inline cog_entity find_only_hero(cog_world in) {
    const cog_component skeleton = mesh_anim_api->skeleton_component();
    const cog_query query = ecs_api->query_create(in, &(cog_term){skeleton, COG_TERM_READONLY}, 1);
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    const cog_entity hero = count == 1 && chunks->count == 1 ? *cog_chunk_ids(chunks) : (cog_entity){};
    ecs_api->query_destroy(query);
    return hero;
}

// Reads what a save of from holds, with one character, into world, which has its scene, and gives that character,
// or {0} where it cannot be read.
static inline cog_entity copy_by_save(cog_world world, cog_world from) {
    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, from, nullptr);
    cog_json in = cog_json_open((cog_bytes){out.ptr, strlen(out.ptr)});
    const cog_world_recording read = cog_world_read_json(world, &in);
    if (read.state == COG_RESOURCE_READY) drain(world, read.buffer);
    core_api->free(out.ptr);
    return find_only_hero(world);
}

static inline bool is_near(float expected, float actual) {
    return fabsf(expected - actual) < 1e-4f;
}

// Whether two transforms put everything at the same place, whatever they are made of.
static inline bool is_same_place(cog_transform a, cog_transform b) {
    const cog_mat4 left = cog_mat4_trs(a.position, a.rotation, a.scale);
    const cog_mat4 right = cog_mat4_trs(b.position, b.rotation, b.scale);
    for (int i = 0; i < 16; i++)
        if (!is_near(left.m[i], right.m[i])) return false;
    return true;
}
