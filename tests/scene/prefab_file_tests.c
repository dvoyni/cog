// A prefab read from its file whose components are scene's: their values and defaults, by names ecs has none of, and a
// copy of it in a scene, its nodes linked and placed; and another file that moves it, keeping its scale.

#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static const char turret_text[] =
    "[{\"entity\": 1, \"cog_node\": {}, \"cog_transform\": {\"position\": [1, 0, 0], \"scale\": [2, 2, 2]}},\n"
    " {\"entity\": 2, \"name\": \"barrel\", \"cog_node\": {\"parent\": 1},\n"
    "  \"cog_transform\": {\"position\": [0, 3, 0]}, \"cog_sprite\": {\"color\": \"#ffcc00\", \"size\": [4, 5]}},\n"
    " {\"entity\": 3, \"cog_node\": {\"parent\": 1}, \"cog_visibility\": {\"visible\": false},\n"
    "  \"cog_light\": {\"type\": \"spot\", \"color\": [1, 0.5, 0]}}]";

// Another file, whose root is a copy of it, moved.
static const char moved_text[] = "[{\"entity\": 1, \"prefab\": \"turret.prefab.json\", \"cog_visibility\": {},\n"
                                 "  \"cog_transform\": {\"position\": [7, 0, 0]}}]";

static const char *get_text(const char *path) {
    return strcmp(path, "moved.prefab.json") == 0 ? moved_text : turret_text;
}

static void check_turret(void) {
    mount_text_files(get_text);
    cog_prefab turret = ecs_api->prefab_get("turret.prefab.json");
    while (ecs_api->prefab_get_state(turret, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}

    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity root, barrel, part = ecs_api->prefab_find(turret, (cog_entity){}, "barrel");
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = turret, .count = 1, .roots = &root, .parts = &part, .part_count = 1, .part_ids = &barrel}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);

    CHECK(cog_entity_equal(root, scene_api->node_get_parent(world, barrel)));
    CHECK(cog_entity_equal(barrel, scene_api->node_get_first_child(world, root)));
    const cog_world_transform *placed = ecs_api->entity_read(world, barrel, scene_api->world_transform_component());
    CHECK(placed && placed->shown && placed->matrix.m[0] == 2 && placed->matrix.m[12] == 1 &&
                    placed->matrix.m[13] == 6);
    const cog_sprite *sprite = ecs_api->entity_read(world, barrel, scene_api->sprite_component());
    CHECK(sprite && sprite->size.y == 5 && sprite->color.g == 204 && sprite->color.a == 255);
    cog_entity lamp = scene_api->node_get_next_sibling(world, barrel);
    const cog_visibility *visibility = ecs_api->entity_read(world, lamp, scene_api->visibility_component());
    CHECK(visibility && !visibility->visible && visibility->layers == 1);
    const cog_light *light = ecs_api->entity_read(world, lamp, scene_api->light_component());
    CHECK(light && light->type == COG_LIGHT_SPOT && light->color.y == 0.5f);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static void check_moved_turret(void) {
    cog_prefab moved = ecs_api->prefab_get("moved.prefab.json");
    while (ecs_api->prefab_get_state(moved, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_transform *transform = ecs_api->prefab_read(moved, (cog_entity){}, scene_api->transform_component());
    CHECK(transform && transform->position.x == 7 && transform->scale.x == 2);
    const cog_visibility *added = ecs_api->prefab_read(moved, (cog_entity){}, scene_api->visibility_component());
    CHECK(added && added->visible && added->layers == 1);
    CHECK(ecs_api->prefab_find(moved, (cog_entity){}, "barrel").index);
}

static int run_body(void *) {
    check_turret();
    check_moved_turret();
    return 0;
}

TEST_CHILD(copies_a_turret_of_a_file) {
    test_register_headless();
    cog_prefab_loader_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_prefabs_file_of_scenes_components_is_copied_into_a_scene) {
    struct test_child child;
    SPAWN(copies_a_turret_of_a_file, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
