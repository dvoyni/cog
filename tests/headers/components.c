// A game that registers its components in main(), as a game does, linked statically and against the dynamic library:
// scene's have their ids once the builtins are registered, before any world, with their names and sizes, and the game's
// come after them all, one after another, a scene registering none between. It prints what differs and exits with 1.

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
    expect_id(1, scene_api->transform_component(), "cog_transform");
    expect(scene_api->transform_component(), "cog_transform", sizeof(cog_transform));
    expect(scene_api->node_component(), "cog_node", sizeof(cog_node));
    expect(scene_api->sprite_component(), "cog_sprite", sizeof(cog_sprite));
    expect(scene_api->text_data_component(), "cog_text_data", sizeof(cog_text_data));
    expect(scene_api->clip_component(), "cog_clip", sizeof(cog_clip));
    expect(scene_api->tint_component(), "cog_tint", sizeof(cog_tint));
    expect(scene_api->local_bounds_component(), "cog_local_bounds", sizeof(cog_local_bounds));
    expect(scene_api->mesh_lods_component(), "cog_mesh_lods", sizeof(cog_mesh_lods));
    expect(scene_api->material_lods_component(), "cog_material_lods", sizeof(cog_material_lods));
    expect(scene_api->smallest_size_component(), "cog_smallest_size", sizeof(cog_smallest_size));
    expect(scene_api->no_shadow_component(), "cog_no_shadow", 0);
    expect(scene_api->camera_shadows_component(), "cog_camera_shadows", sizeof(cog_camera_shadows));
    expect(scene_api->fog_component(), "cog_fog", sizeof(cog_fog));
    cog_component velocity = ecs_api->component_register("velocity", 8);
    if (velocity <= scene_api->fog_component())
        expect_id(scene_api->fog_component() + 1, velocity, "velocity");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    expect_id(velocity + 1, ecs_api->component_register("frozen", 0), "frozen");
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    if (failures) return 1;

    // Run as a game runs, offscreen and quiet, so the check opens no window and prints nothing.
    cog_test_desc desc = {0};
    desc.offscreen = true;
    core_api->set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, NULL);
}
