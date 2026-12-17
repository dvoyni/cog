// The component registry: the built-ins at their fixed ids, the game's after them in registration order, names unique
// and sizes within a chunk's room. Registering lasts for the process, so each test registers names of its own, and the
// test of the first ids runs in a child process, where nothing else has registered.

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

TEST_CHILD(registers_two_components) {
    cog_component first = cog_component_register("first", 12);
    cog_component second = cog_component_register("second", 0);
    CHECK_EQ_UINT(COG_TEXT_DATA + 1, first);
    CHECK_EQ_UINT(COG_TEXT_DATA + 2, second);
}

TEST(the_game_s_first_components_take_consecutive_ids_after_the_built_ins) {
    struct test_child child;
    SPAWN(registers_two_components, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(each_registration_takes_the_next_id) {
    cog_component health = cog_component_register("next_health", 4);
    cog_component armor = cog_component_register("next_armor", 4);
    CHECK(health > ECS_BUILTIN_COUNT);
    CHECK_EQ_UINT(health + 1, armor);
    CHECK_EQ_UINT(armor, ecs_component_count());
}

TEST(the_built_ins_hold_their_names_and_sizes) {
    static const struct {
        cog_component id;
        const char *name;
        uint32_t size;
    } expected[] = {
        {COG_TRANSFORM, "cog_transform", sizeof(cog_transform)},
        {COG_NODE, "cog_node", 40},
        {COG_VISIBILITY, "cog_visibility", sizeof(cog_visibility)},
        {COG_MESH, "cog_mesh", sizeof(cog_mesh)},
        {COG_MATERIAL, "cog_material", sizeof(cog_material)},
        {COG_CAMERA, "cog_camera", sizeof(cog_camera)},
        {COG_LIGHT, "cog_light", sizeof(cog_light)},
        {COG_SPRITE, "cog_sprite", 24},
        {COG_TEXT, "cog_text", sizeof(cog_text)},
        {COG_SOUND_EMITTER, "cog_sound_emitter", sizeof(cog_sound_emitter)},
        {COG_ANIMATION_STATE, "cog_animation_state", sizeof(cog_animation_state)},
        {COG_WORLD_TRANSFORM, "cog_world_transform", sizeof(cog_world_transform)},
        {COG_BOUNDS, "cog_bounds", sizeof(cog_bounds)},
        {COG_SPRITE_DATA, "cog_sprite_data", 64},
        {COG_TEXT_DATA, "cog_text_data", sizeof(cog_text_data)},
    };
    CHECK_EQ_UINT(1, COG_TRANSFORM);
    CHECK_EQ_UINT(ECS_BUILTIN_COUNT, sizeof expected / sizeof *expected);
    for (uint32_t i = 0; i < ECS_BUILTIN_COUNT; i++) {
        const char *name = nullptr;
        uint32_t size = UINT32_MAX;
        CHECK(cog_component_info(expected[i].id, &name, &size));
        CHECK_EQ_UINT(i + 1, expected[i].id);
        CHECK_EQ_STR(expected[i].name, name);
        CHECK_EQ_UINT(expected[i].size, size);
    }
}

TEST(a_registered_component_gives_its_name_and_size) {
    char name[] = "info_velocity";
    cog_component velocity = cog_component_register(name, 8);
    cog_component marked = cog_component_register("info_marked", 0);
    name[0] = 'X'; // the name was copied

    const char *given = nullptr;
    uint32_t size = 0;
    CHECK(cog_component_info(velocity, &given, &size));
    CHECK_EQ_STR("info_velocity", given);
    CHECK_EQ_UINT(8, size);
    CHECK(cog_component_info(marked, &given, &size));
    CHECK_EQ_STR("info_marked", given);
    CHECK_EQ_UINT(0, size);
    CHECK(cog_component_info(marked, nullptr, nullptr));
}

TEST(no_component_gives_no_info) {
    CHECK(!cog_component_info(0, nullptr, nullptr)); // silently: the harness fails on any error not expected

    cog_component unregistered = ecs_component_count() + 1;
    const char *name = "kept";
    EXPECT_ERROR("cog_component_info: component");
    CHECK(!cog_component_info(unregistered, &name, nullptr));
    CHECK_EQ_STR("kept", name);
    CHECK(strstr(cog_get_last_error(), "is not registered") != nullptr);
}

TEST(registering_a_name_twice_fails) {
    cog_component first = cog_component_register("twice", 4);
    CHECK(first != 0);
    uint32_t count = ecs_component_count();

    EXPECT_ERROR("cog_component_register: \"twice\" is registered already");
    CHECK_EQ_UINT(0, cog_component_register("twice", 4));
    CHECK(strstr(cog_get_last_error(), "\"twice\" is registered already") != nullptr);
    CHECK_EQ_UINT(count, ecs_component_count());
}

TEST(a_built_in_s_name_is_taken) {
    EXPECT_ERROR("cog_component_register: \"cog_transform\" is registered already, as component 1");
    CHECK_EQ_UINT(0, cog_component_register("cog_transform", 40));
}

TEST(a_name_is_required) {
    EXPECT_ERROR("cog_component_register: name is NULL");
    EXPECT_ERROR("cog_component_register: name is empty");
    CHECK_EQ_UINT(0, cog_component_register(nullptr, 4));
    CHECK_EQ_UINT(0, cog_component_register("", 4));
}

TEST(a_size_over_a_chunk_s_room_fails) {
    CHECK_EQ_UINT(16 * 1024 - 64 - 64, ECS_COMPONENT_MAX_SIZE);
    uint32_t count = ecs_component_count();
    EXPECT_ERROR("cog_component_register: \"too_big\"'s size 16257 is more than a chunk holds, 16256");
    CHECK_EQ_UINT(0, cog_component_register("too_big", ECS_COMPONENT_MAX_SIZE + 1));
    CHECK_EQ_UINT(count, ecs_component_count());

    cog_component biggest = cog_component_register("biggest", ECS_COMPONENT_MAX_SIZE);
    CHECK(biggest != 0);
    CHECK_EQ_UINT(ECS_COMPONENT_MAX_SIZE, ecs_component_size(biggest));
}
