// A scene wrapper counting the calls ui and cog_test_run's loop reach scene by, for a test that composes it after the
// builtins in a child, as a game's plugin wraps an api (architecture.md, Plugins): it wraps the registered scene and
// passes every call on, so it sees ui and the loop reach scene through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it: debug_update's counted atomically, since updates run on
// workers.
static struct test_scene_calls {
    int64_t get_world, get_tree, tree_settle, camera_viewport, material_desc, render_default, debug_update;
} test_scene_calls;

static const cog_scene_api *test_scene_calls_wrapped;
static cog_scene_api test_scene_calls_api;

static cog_world test_scene_calls_get_world(cog_scene scene, const char *call) {
    test_scene_calls.get_world++;
    return test_scene_calls_wrapped->get_world(scene, call);
}

static cog_scene_tree *test_scene_calls_get_tree(cog_scene scene, const char *call) {
    test_scene_calls.get_tree++;
    return test_scene_calls_wrapped->get_tree(scene, call);
}

static void test_scene_calls_tree_settle(cog_scene_tree *tree, const cog_world_head *world) {
    test_scene_calls.tree_settle++;
    test_scene_calls_wrapped->tree_settle(tree, world);
}

static cog_rect test_scene_calls_camera_viewport(const cog_camera *camera, cog_size size) {
    test_scene_calls.camera_viewport++;
    return test_scene_calls_wrapped->camera_viewport(camera, size);
}

static bool test_scene_calls_material_desc(cog_material material, cog_material_desc *desc, const char *call) {
    test_scene_calls.material_desc++;
    return test_scene_calls_wrapped->material_desc(material, desc, call);
}

static void test_scene_calls_render_default(cog_gfx_texture target) {
    test_scene_calls.render_default++;
    test_scene_calls_wrapped->render_default(target);
}

static void test_scene_calls_debug_update(double step) {
    __atomic_add_fetch(&test_scene_calls.debug_update, 1, __ATOMIC_RELAXED);
    test_scene_calls_wrapped->debug_update(step);
}

// The API constructor: current with those calls counted, at current's version.
static void *test_scene_calls_scene(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_scene_calls_wrapped = (const cog_scene_api *)current;
    test_scene_calls_api = *test_scene_calls_wrapped;
    test_scene_calls_api.get_world = test_scene_calls_get_world;
    test_scene_calls_api.get_tree = test_scene_calls_get_tree;
    test_scene_calls_api.tree_settle = test_scene_calls_tree_settle;
    test_scene_calls_api.camera_viewport = test_scene_calls_camera_viewport;
    test_scene_calls_api.material_desc = test_scene_calls_material_desc;
    test_scene_calls_api.render_default = test_scene_calls_render_default;
    test_scene_calls_api.debug_update = test_scene_calls_debug_update;
    return &test_scene_calls_api;
}

// A child's composition: the builtins, then the counting scene, and the apis filled.
static inline void test_compose_counting_scene(void) {
    cog_plugin_register_builtins();
    cog_api_register(COG_SCENE_API, test_scene_calls_scene, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_SCENE_CALLS(field) __atomic_load_n(&test_scene_calls.field, __ATOMIC_RELAXED)
