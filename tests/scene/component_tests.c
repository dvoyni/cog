// Scene's components: registered at the first scene_api->create in the process, after any the game registered before it,
// then scene's two private ones, their ids 0 before it; a second create registers nothing again. The tests of what
// first run in a child process, where nothing else has registered or created a scene.

#include "test.h"

#include "cog.h"

#include <stddef.h>
#include <string.h>

// Scene's public components, in the order scene registers them, each with its id function's field in scene's api, name
// and size.
static const struct {
    size_t field;
    const char *name;
    uint32_t size;
} expected[] = {
    {offsetof(cog_scene_api, transform_component), "cog_transform", sizeof(cog_transform)},
    {offsetof(cog_scene_api, node_component), "cog_node", 40},
    {offsetof(cog_scene_api, visibility_component), "cog_visibility", sizeof(cog_visibility)},
    {offsetof(cog_scene_api, draw_order_component), "cog_draw_order", 4},
    {offsetof(cog_scene_api, mesh_component), "cog_mesh", sizeof(cog_mesh)},
    {offsetof(cog_scene_api, material_component), "cog_material", sizeof(cog_material)},
    {offsetof(cog_scene_api, camera_component), "cog_camera", sizeof(cog_camera)},
    {offsetof(cog_scene_api, light_component), "cog_light", sizeof(cog_light)},
    {offsetof(cog_scene_api, sprite_component), "cog_sprite", 24},
    {offsetof(cog_scene_api, text_component), "cog_text", sizeof(cog_text)},
    {offsetof(cog_scene_api, sound_emitter_component), "cog_sound_emitter", sizeof(cog_sound_emitter)},
    {offsetof(cog_scene_api, animation_state_component), "cog_animation_state", sizeof(cog_animation_state)},
    {offsetof(cog_scene_api, world_transform_component), "cog_world_transform", sizeof(cog_world_transform)},
    {offsetof(cog_scene_api, bounds_component), "cog_bounds", sizeof(cog_bounds)},
    {offsetof(cog_scene_api, sprite_data_component), "cog_sprite_data", 64},
    {offsetof(cog_scene_api, text_data_component), "cog_text_data", sizeof(cog_text_data)},
    {offsetof(cog_scene_api, clip_component), "cog_clip", sizeof(cog_clip)},
};
constexpr uint32_t count = sizeof expected / sizeof *expected;

// The id of expected[i], through its field of the scene api the harness filled.
static cog_component id_of(uint32_t i) {
    return (*(cog_component (*const *)(void))((const char *)scene_api + expected[i].field))();
}

TEST_CHILD(registers_before_the_first_scene) {
    cog_plugin_register_builtins();
    test_get_apis();
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_UINT(0, id_of(i));
    CHECK_EQ_UINT(1, ecs_api->component_register("first", 12));
    CHECK_EQ_UINT(2, ecs_api->component_register("second", 0));
    cog_world world = ecs_api->world_create();
    CHECK_EQ_UINT(0, ecs_api->query_create(world, &(cog_term){scene_api->node_component(), 0}, 1).id);
    cog_scene scene = scene_api->create(world);
    CHECK(scene.id);
    // Scene's after the game's two, then its two private ones.
    for (uint32_t i = 0; i < count; i++) {
        const char *name = nullptr;
        uint32_t size = UINT32_MAX;
        CHECK_EQ_UINT(i + 3, id_of(i));
        CHECK(ecs_api->component_info(id_of(i), &name, &size));
        CHECK_EQ_STR(expected[i].name, name);
        CHECK_EQ_UINT(expected[i].size, size);
    }
    CHECK_EQ_UINT(count + 5, ecs_api->component_register("third", 4));
    scene_api->destroy(scene);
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
    cog_scene first = scene_api->create(first_world);
    cog_component ids[count];
    for (uint32_t i = 0; i < count; i++) ids[i] = id_of(i);
    cog_component next = ecs_api->component_register("after_the_first_scene", 4);
    scene_api->destroy(first);
    // In the same world again, and in another.
    cog_scene again = scene_api->create(first_world);
    cog_scene second = scene_api->create(second_world);
    CHECK(again.id && second.id);
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_UINT(ids[i], id_of(i));
    CHECK_EQ_UINT(next + 1, ecs_api->component_register("after_the_second_scene", 4));
    scene_api->destroy(again);
    scene_api->destroy(second);
    ecs_api->world_destroy(first_world);
    ecs_api->world_destroy(second_world);
}

TEST_CHILD(scene_s_name_taken) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_UINT(1, ecs_api->component_register("cog_transform", 40));
    cog_world world = ecs_api->world_create();
    CHECK_EQ_UINT(0, scene_api->create(world).id);
    CHECK_EQ_UINT(0, scene_api->transform_component());
    ecs_api->world_destroy(world);
}

TEST(a_scene_whose_component_s_name_is_taken_is_not_created) {
    struct test_child child;
    SPAWN(scene_s_name_taken, &child);
    CHECK(strstr(child.output, "ecs_api->component_register: \"cog_transform\" is registered already, as component 1"));
    CHECK(strstr(child.output, "scene_api->create: a name of scene's components is a component's name already"));
    CHECK_EQ_INT(0, child.exit_code);
}
