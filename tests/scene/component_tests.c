// Scene's components: registered at the first cog_scene_create in the process, after any the game registered before it,
// then scene's two private ones, their ids 0 before it; a second create registers nothing again. The tests of what
// first run in a child process, where nothing else has registered or created a scene.

#include "test.h"

#include "cog.h"

#include <string.h>

// Scene's public components, in the order scene registers them, each with its id function, name and size.
static const struct {
    cog_component (*id)(void);
    const char *name;
    uint32_t size;
} expected[] = {
    {cog_transform_component, "cog_transform", sizeof(cog_transform)},
    {cog_node_component, "cog_node", 40},
    {cog_visibility_component, "cog_visibility", sizeof(cog_visibility)},
    {cog_draw_order_component, "cog_draw_order", 4},
    {cog_mesh_component, "cog_mesh", sizeof(cog_mesh)},
    {cog_material_component, "cog_material", sizeof(cog_material)},
    {cog_camera_component, "cog_camera", sizeof(cog_camera)},
    {cog_light_component, "cog_light", sizeof(cog_light)},
    {cog_sprite_component, "cog_sprite", 24},
    {cog_text_component, "cog_text", sizeof(cog_text)},
    {cog_sound_emitter_component, "cog_sound_emitter", sizeof(cog_sound_emitter)},
    {cog_animation_state_component, "cog_animation_state", sizeof(cog_animation_state)},
    {cog_world_transform_component, "cog_world_transform", sizeof(cog_world_transform)},
    {cog_bounds_component, "cog_bounds", sizeof(cog_bounds)},
    {cog_sprite_data_component, "cog_sprite_data", 64},
    {cog_text_data_component, "cog_text_data", sizeof(cog_text_data)},
    {cog_clip_component, "cog_clip", sizeof(cog_clip)},
};
constexpr uint32_t count = sizeof expected / sizeof *expected;

TEST_CHILD(registers_before_the_first_scene) {
    cog_plugin_register_builtins();
    test_get_apis();
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_UINT(0, expected[i].id());
    CHECK_EQ_UINT(1, ecs_api->component_register("first", 12));
    CHECK_EQ_UINT(2, ecs_api->component_register("second", 0));
    cog_world world = ecs_api->world_create();
    CHECK_EQ_UINT(0, ecs_api->query_create(world, &(cog_term){cog_node_component(), 0}, 1).id);
    cog_scene scene = cog_scene_create(world);
    CHECK(scene.id);
    // Scene's after the game's two, then its two private ones.
    for (uint32_t i = 0; i < count; i++) {
        const char *name = nullptr;
        uint32_t size = UINT32_MAX;
        CHECK_EQ_UINT(i + 3, expected[i].id());
        CHECK(ecs_api->component_info(expected[i].id(), &name, &size));
        CHECK_EQ_STR(expected[i].name, name);
        CHECK_EQ_UINT(expected[i].size, size);
    }
    CHECK_EQ_UINT(count + 5, ecs_api->component_register("third", 4));
    cog_scene_destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(the_game_s_components_registered_before_the_first_scene_come_before_scene_s) {
    struct test_child child;
    SPAWN(registers_before_the_first_scene, &child);
    // The query made before it, refused.
    CHECK_EQ_STR("ERROR: ecs_api->query_create: component 0 is not registered\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(a_second_scene_registers_nothing_again) {
    cog_world first_world = ecs_api->world_create(), second_world = ecs_api->world_create();
    cog_scene first = cog_scene_create(first_world);
    cog_component ids[count];
    for (uint32_t i = 0; i < count; i++) ids[i] = expected[i].id();
    cog_component next = ecs_api->component_register("after_the_first_scene", 4);
    cog_scene_destroy(first);
    // In the same world again, and in another.
    cog_scene again = cog_scene_create(first_world);
    cog_scene second = cog_scene_create(second_world);
    CHECK(again.id && second.id);
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_UINT(ids[i], expected[i].id());
    CHECK_EQ_UINT(next + 1, ecs_api->component_register("after_the_second_scene", 4));
    cog_scene_destroy(again);
    cog_scene_destroy(second);
    ecs_api->world_destroy(first_world);
    ecs_api->world_destroy(second_world);
}

TEST_CHILD(scene_s_name_taken) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_UINT(1, ecs_api->component_register("cog_transform", 40));
    cog_world world = ecs_api->world_create();
    CHECK_EQ_UINT(0, cog_scene_create(world).id);
    CHECK_EQ_UINT(0, cog_transform_component());
    ecs_api->world_destroy(world);
}

TEST(a_scene_whose_component_s_name_is_taken_is_not_created) {
    struct test_child child;
    SPAWN(scene_s_name_taken, &child);
    CHECK(strstr(child.output, "ecs_api->component_register: \"cog_transform\" is registered already, as component 1"));
    CHECK(strstr(child.output, "cog_scene_create: a name of scene's components is a component's name already"));
    CHECK_EQ_INT(0, child.exit_code);
}
