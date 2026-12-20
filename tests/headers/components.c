// A game that registers its components in main(), as a game does, linked statically and against the dynamic library:
// its first ones before its first scene take ids 1 and 2, scene's ids are 0 until that scene, then hold the next, with
// their names and sizes, and the game's next one comes after scene's components, its own private ones included, which
// it does not count. It prints what differs and exits with 1.

#include "cog.h"

#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_ecs_api *ecs_api;   // got right after the composition
static const cog_scene_api *scene_api; // got right after the composition

static int failures;

static void expect(cog_component component, const char *name, uint32_t size) {
    const char *given = NULL;
    uint32_t given_size = 0;
    if (!ecs_api->component_info(component, &given, &given_size) || strcmp(given, name) != 0 || given_size != size) {
        printf("component %u is %s of %u bytes, not %s of %u\n", component, given ? given : "none", given_size, name,
               size);
        failures++;
    }
}

static void expect_id(cog_component expected, cog_component actual, const char *what) {
    if (actual != expected) {
        printf("%s is component %u, not %u\n", what, actual, expected);
        failures++;
    }
}

static int body(void *payload) {
    (void)payload;
    return 0;
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    expect_id(0, scene_api->transform_component(), "cog_transform before the first scene");
    expect_id(1, ecs_api->component_register("velocity", 8), "velocity");
    expect_id(2, ecs_api->component_register("frozen", 0), "frozen");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    expect_id(3, scene_api->transform_component(), "cog_transform");
    expect(scene_api->transform_component(), "cog_transform", sizeof(cog_transform));
    expect(scene_api->node_component(), "cog_node", sizeof(cog_node));
    expect(scene_api->sprite_component(), "cog_sprite", sizeof(cog_sprite));
    expect(scene_api->text_data_component(), "cog_text_data", sizeof(cog_text_data));
    expect(scene_api->clip_component(), "cog_clip", sizeof(cog_clip));
    // Every id between scene's last public component and the game's next is one of scene's own.
    cog_component later = ecs_api->component_register("later", 4);
    if (later <= scene_api->clip_component()) expect_id(scene_api->clip_component() + 1, later, "later");
    for (cog_component id = scene_api->clip_component() + 1; id < later; id++) {
        const char *name = NULL;
        uint32_t size = 0;
        if (!ecs_api->component_info(id, &name, &size) || strncmp(name, "cog_", 4) != 0) {
            printf("component %u, before later, is %s, not scene's\n", id, name ? name : "none");
            failures++;
        }
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    if (failures) return 1;

    // Run as a game runs, offscreen and quiet, so the check opens no window and prints nothing.
    cog_test_desc desc = {0};
    desc.offscreen = true;
    core_api->set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, NULL);
}
