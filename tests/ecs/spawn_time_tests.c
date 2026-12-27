// Spawn times: a component's fields that ecs fills with its world's time as it comes onto an entity, by each command
// that can bring it, and that a set, or another component coming or going, leaves as they are.

#include "test.h"

#include "cog.h"

typedef struct trail {
    uint32_t length;
    float seen[2];
} trail;

typedef struct spark {
    float brightness;
    float lit;
    trail trails[2];
} spark;

static const cog_field trail_fields[] = {COG_FIELD_UINT32(trail, length), COG_FIELD_SPAWN_TIME(trail, seen)};
static const cog_field spark_fields[] = {COG_FIELD_FLOAT(spark, brightness), COG_FIELD_SPAWN_TIME(spark, lit),
                                         COG_FIELD_STRUCT(spark, trails, trail, trail_fields)};

static cog_component spark_component, weight_component;

static void register_components(void) {
    if (spark_component) return;
    spark_component = ecs_api->component_register("spawn_spark", sizeof(spark));
    weight_component = ecs_api->component_register("spawn_weight", sizeof(float));
    CHECK(ecs_api->component_describe(spark_component, &(cog_component_desc){.fields = spark_fields, .field_count = 3}));
}

static const spark given = {3, -1, {{4, {-1, -1}}, {5, {-1, -1}}}};

static bool is_lit_at(cog_world world, cog_entity entity, float time) {
    const spark *lit = ecs_api->entity_read(world, entity, spark_component);
    if (!lit || lit->brightness != given.brightness || lit->lit != time) return false;
    for (uint32_t i = 0; i < 2; i++)
        if (lit->trails[i].length != given.trails[i].length || lit->trails[i].seen[0] != time ||
            lit->trails[i].seen[1] != time)
            return false;
    return true;
}

static void drain_at(cog_world world, cog_command_buffer buffer, double time) {
    ecs_api->world_submit(world, buffer);
    ecs_api->world_set_time(world, time);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
}

TEST(a_creation_and_every_addition_fill_a_spawn_time_as_they_are_drained_and_a_set_keeps_what_it_is_given) {
    register_components();
    cog_world world = ecs_api->world_create();
    CHECK_EQ_FLOAT(0, ecs_api->world_get_time(world), 0);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity created, added, set_or_added, moved[2], bare[2];
    ecs_api->command_buffer_create_entities(buffer, 1, &spark_component, (const void *const[]){&given}, 1, &created);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &added);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &set_or_added);
    ecs_api->command_buffer_create_entities(buffer, 2, &weight_component, nullptr, 1, moved);
    ecs_api->command_buffer_create_entities(buffer, 2, nullptr, nullptr, 0, bare);
    ecs_api->command_buffer_add(buffer, &added, 1, spark_component, &given);
    ecs_api->command_buffer_set_or_add(buffer, &set_or_added, 1, spark_component, &given);
    // A table's rows moved all together, and one alone.
    const void *const both[] = {(const spark[]){given, given}};
    ecs_api->command_buffer_add_components(buffer, moved, 2, &spark_component, both, 1);
    ecs_api->command_buffer_add_components(buffer, &bare[1], 1, &spark_component, both, 1);
    drain_at(world, buffer, 2.5);
    CHECK_EQ_FLOAT(2.5, ecs_api->world_get_time(world), 0);
    const cog_entity filled[] = {created, added, set_or_added, moved[0], moved[1], bare[1]};
    for (size_t i = 0; i < sizeof filled / sizeof *filled; i++) CHECK(is_lit_at(world, filled[i], 2.5f));

    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &created, 1, weight_component, nullptr); // it has a spark already
    ecs_api->command_buffer_remove(buffer, &moved[0], 1, weight_component);
    ecs_api->command_buffer_set(buffer, &added, 1, spark_component, &given);
    ecs_api->command_buffer_set_or_add(buffer, &set_or_added, 1, spark_component, &given);
    drain_at(world, buffer, 4);
    CHECK(is_lit_at(world, created, 2.5f));
    CHECK(is_lit_at(world, moved[0], 2.5f));
    CHECK(is_lit_at(world, added, -1));
    CHECK(is_lit_at(world, set_or_added, -1));
    ecs_api->world_destroy(world);
}

TEST(each_copy_of_a_prefab_has_the_time_it_was_drained_at_in_its_own_components_and_in_those_it_was_given) {
    register_components();
    enum { COPY_COUNT = 300 }; // more than a chunk holds
    static cog_entity roots[COPY_COUNT];
    static spark sparks[COPY_COUNT];
    for (uint32_t i = 0; i < COPY_COUNT; i++) sparks[i] = given;
    cog_command_buffer recorded = ecs_api->prefab_get_command_buffer();
    cog_entity lit, bare;
    ecs_api->command_buffer_create_entities(recorded, 1, &spark_component, (const void *const[]){&given}, 1, &lit);
    cog_prefab lit_prefab = ecs_api->prefab_create(core_api->new_resource_id(), recorded, lit);
    recorded = ecs_api->prefab_get_command_buffer();
    ecs_api->command_buffer_create_entities(recorded, 1, &weight_component, nullptr, 1, &bare);
    cog_prefab bare_prefab = ecs_api->prefab_create(core_api->new_resource_id(), recorded, bare);

    cog_world world = ecs_api->world_create();
    const cog_prefab_copies copies[] = {
        {.prefab = lit_prefab, .count = COPY_COUNT, .roots = roots},
        {.prefab = bare_prefab, .count = COPY_COUNT, .components = &spark_component,
         .values = (const void *const[]){sparks}, .component_count = 1, .roots = roots},
    };
    for (uint32_t i = 0; i < 2; i++) {
        cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &copies[i]));
        drain_at(world, buffer, i + 1.5);
        for (uint32_t copy = 0; copy < COPY_COUNT; copy++) CHECK(is_lit_at(world, roots[copy], (float)i + 1.5f));
    }
    ecs_api->prefab_destroy(lit_prefab);
    ecs_api->prefab_destroy(bare_prefab);
    ecs_api->world_destroy(world);
}
