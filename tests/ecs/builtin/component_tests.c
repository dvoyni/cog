// The component registry: ids in registration order, names unique and sizes within a chunk's room. Registering lasts
// for the process, so each test registers names of its own.

#include "test.h"

#include "cog.h"
#include "ecs/builtin/ecs.h"

#include <string.h>

TEST(each_registration_takes_the_next_id) {
    cog_component health = ecs_api->component_register("next_health", 4);
    cog_component armor = ecs_api->component_register("next_armor", 4);
    CHECK_EQ_UINT(health + 1, armor);
    CHECK_EQ_UINT(armor, ecs_component_count());
}

TEST(a_registered_component_gives_its_name_and_size) {
    char name[] = "info_velocity";
    cog_component velocity = ecs_api->component_register(name, 8);
    cog_component marked = ecs_api->component_register("info_marked", 0);
    name[0] = 'X'; // the name was copied

    const char *given = nullptr;
    uint32_t size = 0;
    CHECK(ecs_api->component_info(velocity, &given, &size));
    CHECK_EQ_STR("info_velocity", given);
    CHECK_EQ_UINT(8, size);
    CHECK(ecs_api->component_info(marked, &given, &size));
    CHECK_EQ_STR("info_marked", given);
    CHECK_EQ_UINT(0, size);
    CHECK(ecs_api->component_info(marked, nullptr, nullptr));
}

TEST(no_component_gives_no_info) {
    CHECK(!ecs_api->component_info(0, nullptr, nullptr)); // silently: the harness fails on any error not expected

    cog_component unregistered = ecs_component_count() + 1;
    const char *name = "kept";
    EXPECT_ERROR("ecs_api->component_info: component");
    CHECK(!ecs_api->component_info(unregistered, &name, nullptr));
    CHECK_EQ_STR("kept", name);
    CHECK(strstr(core_api->get_last_error(), "is not registered") != nullptr);
}

TEST(registering_a_name_twice_fails) {
    cog_component first = ecs_api->component_register("twice", 4);
    CHECK(first != 0);
    uint32_t count = ecs_component_count();

    EXPECT_ERROR("ecs_api->component_register: \"twice\" is registered already");
    CHECK_EQ_UINT(0, ecs_api->component_register("twice", 4));
    CHECK(strstr(core_api->get_last_error(), "\"twice\" is registered already") != nullptr);
    CHECK_EQ_UINT(count, ecs_component_count());
}

TEST(a_name_is_required) {
    EXPECT_ERROR("ecs_api->component_register: name is NULL");
    EXPECT_ERROR("ecs_api->component_register: name is empty");
    CHECK_EQ_UINT(0, ecs_api->component_register(nullptr, 4));
    CHECK_EQ_UINT(0, ecs_api->component_register("", 4));
}

TEST(a_name_prefabs_files_use_is_refused) {
    static const char *const names[] = {"entity", "name", "prefab", "part", "of"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        EXPECT_ERROR("is a name prefabs' files use");
        CHECK_EQ_UINT(0, ecs_api->component_register(names[i], 4));
    }
}

TEST(a_size_over_a_chunk_s_room_fails) {
    CHECK_EQ_UINT(16 * 1024 - 64 - 64, ECS_COMPONENT_MAX_SIZE);
    uint32_t count = ecs_component_count();
    EXPECT_ERROR("ecs_api->component_register: \"too_big\"'s size 16257 is more than a chunk holds, 16256");
    CHECK_EQ_UINT(0, ecs_api->component_register("too_big", ECS_COMPONENT_MAX_SIZE + 1));
    CHECK_EQ_UINT(count, ecs_component_count());

    cog_component biggest = ecs_api->component_register("biggest", ECS_COMPONENT_MAX_SIZE);
    CHECK(biggest != 0);
    CHECK_EQ_UINT(ECS_COMPONENT_MAX_SIZE, ecs_component_size(biggest));
}

TEST(a_name_longer_than_the_first_names_room_is_copied_too) {
    char name[1100];
    memset(name, 'n', sizeof name - 1);
    name[sizeof name - 1] = 0;
    cog_component lengthy = ecs_api->component_register(name, 4);
    name[0] = 'X';
    const char *given = nullptr;
    CHECK(ecs_api->component_info(lengthy, &given, nullptr));
    CHECK_EQ_UINT(sizeof name - 1, strlen(given));
    CHECK(given[0] == 'n');
}
