// Copies of a part of a prefab, the ids of parts, and one prefab recorded into another. The parent is one field for the
// process, so each body that marks one is a child's.

#include "run.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

typedef struct joint {
    cog_entity parent, target;
} joint;

static const cog_field joint_fields[] = {COG_FIELD_PARENT(joint, parent), COG_FIELD_ENTITY(joint, target)};
static const cog_entity none = {0};

static cog_component joint_component, score_component, flag_component;

// Without scene, whose cog_node has the parent.
static void compose(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    test_get_apis();
    joint_component = ecs_api->component_register("part_joint", sizeof(joint));
    score_component = ecs_api->component_register("part_score", sizeof(uint32_t));
    flag_component = ecs_api->component_register("part_flag", 0);
    cog_component_desc desc = {.fields = joint_fields, .field_count = 2};
    CHECK(ecs_api->component_describe(joint_component, &desc));
}

static cog_entity record(cog_command_buffer buffer, cog_entity parent, uint32_t score, const char *name) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){score_component, joint_component},
                                            (const void *const[]){&score, &(joint){.parent = parent}}, 2, &entity);
    ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

typedef struct turret {
    cog_prefab prefab;
    cog_entity base, barrel, sight, tip, second;
} turret;

// A base with a barrel, that has a sight and a tip, and a second barrel. The sight aims at the tip, the tip at the
// base and the barrel at the second.
static turret create_turret(void) {
    turret made;
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    made.base = record(buffer, none, 1, "base");
    made.barrel = record(buffer, made.base, 2, "barrel");
    made.second = record(buffer, made.base, 5, "barrel");
    made.sight = record(buffer, made.barrel, 3, "sight");
    made.tip = record(buffer, made.barrel, 4, "tip");
    joint aims[] = {{made.base, made.second}, {made.barrel, made.tip}, {made.barrel, made.base}};
    ecs_api->command_buffer_set(buffer, (cog_entity[]){made.barrel, made.sight, made.tip}, 3, joint_component, aims);
    ecs_api->command_buffer_add(buffer, &made.sight, 1, flag_component, nullptr);
    made.prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, made.base);
    return made;
}

static uint32_t count_scored(cog_world world) {
    cog_query query = ecs_api->query_create(world, &(cog_term){score_component, COG_TERM_READONLY}, 1);
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) count += chunks[i].count;
    ecs_api->query_destroy(query);
    return count;
}

// Whether a living entity has this score, 0 for none, parent and target.
static bool is_living(cog_world world, cog_entity entity, uint32_t score, cog_entity parent, cog_entity target) {
    const uint32_t *scored = ecs_api->entity_read(world, entity, score_component);
    const joint *joined = ecs_api->entity_read(world, entity, joint_component);
    return (scored ? *scored : 0) == score && joined && cog_entity_equal(joined->parent, parent) &&
           cog_entity_equal(joined->target, target);
}

TEST_CHILD(copies_a_part) {
    compose();
    turret made = create_turret();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);

    enum { COPY_COUNT = 3, TIP = 0, SECOND, ROOT, SIGHT, MISSING, PART_COUNT };
    const cog_entity parts[PART_COUNT] = {made.tip, made.second, made.barrel, made.sight, none};
    cog_entity roots[COPY_COUNT], ids[COPY_COUNT][PART_COUNT];
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = made.prefab, .count = COPY_COUNT, .from = made.barrel, .roots = roots,
        .components = &score_component, .values = (const void *const[]){(uint32_t[]){10, 11, 12}},
        .component_count = 1, .parts = parts, .part_count = PART_COUNT, .part_ids = ids[0]}));
    // The second copy's are changed in the same buffer, and one of the third's destroyed.
    ecs_api->command_buffer_set(buffer, &ids[1][TIP], 1, score_component, &(uint32_t){40});
    ecs_api->command_buffer_add(buffer, &ids[1][TIP], 1, flag_component, nullptr);
    ecs_api->command_buffer_remove(buffer, &ids[1][SIGHT], 1, score_component);
    ecs_api->command_buffer_destroy_entities(buffer, &ids[2][TIP], 1);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));

    CHECK_EQ_UINT(3 * COPY_COUNT - 2, count_scored(world));
    for (uint32_t i = 0; i < COPY_COUNT; i++) {
        const cog_entity *copy = ids[i];
        CHECK(cog_entity_equal(roots[i], copy[ROOT]));
        CHECK(cog_entity_equal(none, copy[SECOND]) && cog_entity_equal(none, copy[MISSING]));
        // Its parent, before the part, and its target, after it, are left out, and so is the tip's.
        CHECK(is_living(world, copy[ROOT], 10 + i, none, none));
        CHECK(is_living(world, copy[SIGHT], i == 1 ? 0 : 3, roots[i], copy[TIP]));
        CHECK(ecs_api->entity_read(world, copy[SIGHT], flag_component));
        CHECK_EQ_INT(i != 2, ecs_api->entity_is_alive(world, copy[TIP]));
        if (i != 2) CHECK(is_living(world, copy[TIP], i == 1 ? 40 : 4, roots[i], none));
        CHECK_EQ_INT(i == 1, ecs_api->entity_read(world, copy[TIP], flag_component) != nullptr);
    }
    ecs_api->world_destroy(world);
    ecs_api->prefab_destroy(made.prefab);
}

TEST(a_copy_from_an_entity_holds_it_and_all_below_it_and_its_parts_ids_come_copy_by_copy) {
    struct test_child child;
    SPAWN(copies_a_part, &child);
    check_child(&child);
}

static uint32_t score_get(cog_prefab prefab, cog_entity entity) {
    const uint32_t *score = ecs_api->prefab_read(prefab, entity, score_component);
    return score ? *score : 0;
}

TEST_CHILD(records_one_into_another) {
    compose();
    turret inner = create_turret();
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity tower = record(buffer, none, 100, "tower");

    // Two whole turrets, and a barrel alone below the first one's tip.
    const cog_entity parts[] = {inner.tip, inner.sight};
    cog_entity turrets[2], ids[2][2], barrel;
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = inner.prefab, .count = 2, .roots = turrets, .components = &joint_component,
        .values = (const void *const[]){(joint[]){{.parent = tower}, {.parent = tower}}}, .component_count = 1,
        .parts = parts, .part_count = 2, .part_ids = ids[0]}));
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = inner.prefab, .count = 1, .from = inner.barrel, .roots = &barrel, .components = &joint_component,
        .values = (const void *const[]){&(joint){.parent = ids[0][0]}}, .component_count = 1}));
    ecs_api->command_buffer_set(buffer, &ids[1][0], 1, score_component, &(uint32_t){40});
    ecs_api->command_buffer_add(buffer, &ids[1][0], 1, flag_component, nullptr);
    ecs_api->command_buffer_remove(buffer, &ids[1][1], 1, flag_component);
    ecs_api->command_buffer_destroy_entities(buffer, &ids[0][1], 1);
    ecs_api->command_buffer_set_entity_name(buffer, ids[1][1], "scope");
    // The commands hold the inner one until the outer is closed, which then needs it no more.
    ecs_api->prefab_destroy(inner.prefab);
    cog_prefab outer = ecs_api->prefab_create(core_api->new_resource_id(), buffer, tower);
    CHECK(outer.id);

    CHECK(cog_entity_equal(turrets[0], ecs_api->prefab_find(outer, none, "base")));
    CHECK(cog_entity_equal(ids[0][0], ecs_api->prefab_find(outer, turrets[0], "tip")));
    CHECK(cog_entity_equal(barrel, ecs_api->prefab_find(outer, ids[0][0], "barrel")));
    CHECK(cog_entity_equal(none, ecs_api->prefab_find(outer, ids[0][0], "base")));
    cog_entity tip = ecs_api->prefab_find(outer, turrets[1], "tip");
    cog_entity scope = ecs_api->prefab_find(outer, turrets[1], "scope");
    CHECK(cog_entity_equal(ids[1][0], tip) && cog_entity_equal(ids[1][1], scope));
    CHECK(cog_entity_equal(none, ecs_api->prefab_find(outer, turrets[1], "sight")));
    CHECK_EQ_UINT(4, score_get(outer, ids[0][0]));
    CHECK_EQ_UINT(40, score_get(outer, tip));
    CHECK(ecs_api->prefab_read(outer, tip, flag_component) && !ecs_api->prefab_read(outer, scope, flag_component));
    CHECK(!ecs_api->prefab_read(outer, ids[0][1], score_component));

    // A copy of the outer one: the tower, two turrets less a sight, and a barrel of three.
    cog_world world = ecs_api->world_create();
    buffer = ecs_api->world_get_command_buffer(world);
    cog_entity living[4];
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = outer, .count = 1, .parts = (cog_entity[]){tower, turrets[1], scope, tip}, .part_count = 4,
        .part_ids = living}));
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK_EQ_UINT(13, count_scored(world));
    CHECK(is_living(world, living[1], 1, living[0], none));
    const joint *aimed = ecs_api->entity_read(world, living[2], joint_component);
    CHECK(aimed && cog_entity_equal(aimed->target, living[3]));
    ecs_api->world_destroy(world);
    ecs_api->prefab_destroy(outer);
}

TEST(a_prefab_recorded_into_another_brings_its_names_and_is_changed_by_ordinary_commands) {
    struct test_child child;
    SPAWN(records_one_into_another, &child);
    check_child(&child);
}

static void drop_log(void *, cog_log_level, const char *) {}

TEST_CHILD(refuses_parts) {
    compose();
    core_api->on_log(drop_log, nullptr);
    turret made = create_turret(), other = create_turret();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity root = made.base, id = made.base;
    cog_prefab_copies copies = {.prefab = made.prefab, .count = 1, .from = other.barrel, .roots = &root,
                                .parts = &made.tip, .part_count = 1, .part_ids = &id};
    CHECK(!ecs_api->command_buffer_instantiate_prefab(buffer, &copies));
    CHECK(strstr(core_api->get_last_error(), "from, entity 2, is not one of the prefab's"));
    CHECK(cog_entity_equal(none, root) && cog_entity_equal(none, id));
    copies.from = none;
    copies.parts = nullptr;
    CHECK(!ecs_api->command_buffer_instantiate_prefab(buffer, &copies));
    CHECK(strstr(core_api->get_last_error(), "parts is NULL for 1 parts"));
    // Another prefab's entity is no part of a copy.
    copies.parts = &other.tip;
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &copies));
    CHECK(!cog_entity_equal(none, root) && cog_entity_equal(none, id));
    ecs_api->world_destroy(world);
    ecs_api->prefab_destroy(made.prefab);
    ecs_api->prefab_destroy(other.prefab);
}

TEST(a_copy_from_another_prefabs_entity_is_refused_and_its_parts_have_no_ids) {
    struct test_child child;
    SPAWN(refuses_parts, &child);
    check_child(&child);
}
