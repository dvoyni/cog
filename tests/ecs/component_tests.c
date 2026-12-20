// The component registry: ids in registration order, names unique and sizes within a chunk's room. Registering lasts
// for the process, so each test registers names of its own.

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

TEST(each_registration_takes_the_next_id) {
    cog_component health = cog_component_register("next_health", 4);
    cog_component armor = cog_component_register("next_armor", 4);
    CHECK_EQ_UINT(health + 1, armor);
    CHECK_EQ_UINT(armor, ecs_component_count());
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
    CHECK(strstr(core_api->get_last_error(), "is not registered") != nullptr);
}

TEST(registering_a_name_twice_fails) {
    cog_component first = cog_component_register("twice", 4);
    CHECK(first != 0);
    uint32_t count = ecs_component_count();

    EXPECT_ERROR("cog_component_register: \"twice\" is registered already");
    CHECK_EQ_UINT(0, cog_component_register("twice", 4));
    CHECK(strstr(core_api->get_last_error(), "\"twice\" is registered already") != nullptr);
    CHECK_EQ_UINT(count, ecs_component_count());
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

TEST(a_name_longer_than_the_first_names_room_is_copied_too) {
    char name[1100];
    memset(name, 'n', sizeof name - 1);
    name[sizeof name - 1] = 0;
    cog_component lengthy = cog_component_register(name, 4);
    name[0] = 'X';
    const char *given = nullptr;
    CHECK(cog_component_info(lengthy, &given, nullptr));
    CHECK_EQ_UINT(sizeof name - 1, strlen(given));
    CHECK(given[0] == 'n');
}
