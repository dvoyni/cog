// What the tests of skeletal animation share: the child's engine they compose, skeletons and characters made in code,
// and transforms compared.

#pragma once

#include "scene/entities.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>

static char logged[512];

static inline void keep_log(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_WARN) snprintf(logged, sizeof logged, "%s", message);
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
    return skeletal_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){joints, count});
}

// A character of skeleton at a place in world, below parent.
static inline cog_entity create_character(cog_world world, cog_entity parent, cog_transform place,
                                          cog_skeleton skeleton) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->skeleton_component()};
    return entity_in(world, components, (const void *const[]){&place, &(cog_node){.parent = parent}, &skeleton}, 3);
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
