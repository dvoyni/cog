// Scene's components: each registered with its name and size, and described, as scene is, before any world, and a
// game's own after them. What first registers them runs in a child process, where nothing has yet.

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
    {offsetof(cog_scene_api, tint_component), "cog_tint", 4},
    {offsetof(cog_scene_api, local_bounds_component), "cog_local_bounds", 24},
    {offsetof(cog_scene_api, mesh_lods_component), "cog_mesh_lods", sizeof(cog_mesh_lods)},
    {offsetof(cog_scene_api, material_lods_component), "cog_material_lods", sizeof(cog_material_lods)},
    {offsetof(cog_scene_api, smallest_size_component), "cog_smallest_size", 4},
    {offsetof(cog_scene_api, no_shadow_component), "cog_no_shadow", 0},
    {offsetof(cog_scene_api, camera_shadows_component), "cog_camera_shadows", sizeof(cog_camera_shadows)},
    {offsetof(cog_scene_api, fog_component), "cog_fog", sizeof(cog_fog)},
};
constexpr uint32_t count = sizeof expected / sizeof *expected;

// The id of expected[i], through its field of the scene api the harness filled.
static cog_component id_of(uint32_t i) {
    return (*(cog_component (*const *)(void))((const char *)scene_api + expected[i].field))();
}

TEST_CHILD(registers_after_the_plugins) {
    test_register_builtins();
    test_get_apis();
    for (uint32_t i = 0; i < count; i++) {
        const char *name = nullptr;
        uint32_t size = UINT32_MAX;
        CHECK_EQ_UINT(i + 1, id_of(i));
        CHECK(ecs_api->component_info(id_of(i), &name, &size));
        CHECK_EQ_STR(expected[i].name, name);
        CHECK_EQ_UINT(expected[i].size, size);
    }
    // ui's follow scene's, and the game's all of them; a scene and a ui register none.
    cog_component first = ecs_api->component_register("first", 12);
    CHECK(id_of(count - 1) < ui_api->element_component() && ui_api->selection_component() < first);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    ui_api->destroy(ui_api->create(scene));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    CHECK_EQ_UINT(first + 1, ecs_api->component_register("second", 0));
}

TEST(scene_s_components_have_their_ids_once_it_is_registered_and_a_game_s_come_after) {
    struct test_child child;
    SPAWN(registers_after_the_plugins, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(registers_scene_before_ecs) {
    cog_core_builtin_register();
    cog_scene_builtin_register();
}

TEST_CHILD(takes_a_name_of_scene_s) {
    cog_core_builtin_register();
    cog_ecs_builtin_register();
    CHECK_EQ_UINT(1, cog_ecs_api_get()->component_register("cog_transform", 40));
    cog_scene_builtin_register();
}

TEST(scene_registered_before_ecs_or_after_a_component_of_one_of_its_names_ends_the_process) {
    struct test_child child;
    SPAWN(registers_scene_before_ecs, &child);
    CHECK(child.aborted);
    CHECK(strstr(child.output, "FATAL: cog requires " COG_ECS_API ", which is not registered"));
    SPAWN(takes_a_name_of_scene_s, &child);
    CHECK(child.aborted);
    CHECK(strstr(child.output, "\"cog_transform\" is registered already, as component 1"));
    CHECK(strstr(child.output, "FATAL: cog_scene_builtin_register: cog_transform is not registered"));
}
