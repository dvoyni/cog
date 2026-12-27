// Prefabs: recorded as living entities are, closed, asked for their entities and values, refused where they are no
// tree of their own, loaded and unloaded, and freed whole. The parent is one field for the process, so each body that
// marks one is a child's.

#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

typedef struct link {
    float slack;
    cog_entity parent;
} link;

typedef struct grip {
    cog_entity hands[2];
    uint32_t strength;
} grip;

typedef struct aim {
    float range;
    grip grips[2];
} aim;

static const cog_field link_fields[] = {COG_FIELD_PARENT(link, parent)};
static const cog_field grip_fields[] = {COG_FIELD_ENTITY(grip, hands)};
static const cog_field aim_fields[] = {COG_FIELD_STRUCT(aim, grips, grip, grip_fields)};

static cog_component link_component, aim_component, score_component, flag_component;

static void compose_components(void) {
    test_get_apis();
    link_component = ecs_api->component_register("prefab_link", sizeof(link));
    aim_component = ecs_api->component_register("prefab_aim", sizeof(aim));
    score_component = ecs_api->component_register("prefab_score", sizeof(uint32_t));
    flag_component = ecs_api->component_register("prefab_flag", 0);
    CHECK(ecs_api->component_describe(link_component, &(cog_component_desc){.fields = link_fields, .field_count = 1}));
    CHECK(ecs_api->component_describe(aim_component, &(cog_component_desc){.fields = aim_fields, .field_count = 1}));
}

// Without scene, whose cog_node has the parent.
static void register_plugins(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
}

static void compose(void) {
    register_plugins();
    compose_components();
}

// Records an entity below parent, scored; a root for {0}.
static cog_entity record(cog_command_buffer buffer, cog_entity parent, uint32_t score, const char *name) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){score_component, link_component},
                                            (const void *const[]){&score, &(link){.parent = parent}}, 2, &entity);
    if (name) ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

static cog_prefab create(cog_command_buffer buffer, cog_entity root) {
    cog_resource res = core_api->new_resource_id();
    cog_prefab prefab = ecs_api->prefab_create(res, buffer, root);
    if (!prefab.id) ecs_api->prefab_destroy((cog_prefab){res.id}); // the handle, which holds nothing
    return prefab;
}

static uint32_t score_get(cog_prefab prefab, cog_entity entity) {
    const uint32_t *score = ecs_api->prefab_read(prefab, entity, score_component);
    return score ? *score : UINT32_MAX;
}

// ---- the same function for a world and a prefab

typedef struct turret {
    cog_entity base, barrel, sight, tip;
} turret;

// Uses every command there is: the base has two barrels, a tip on each, the first's recorded last, and a sight on the
// first, and it had a thing it destroys.
static turret record_turret(cog_command_buffer buffer) {
    turret made;
    made.base = record(buffer, (cog_entity){0}, 1, "base");
    made.barrel = record(buffer, made.base, 2, "barrel");
    cog_entity second = record(buffer, made.base, 3, "barrel");
    made.sight = record(buffer, (cog_entity){0}, 4, "taken away");
    record(buffer, second, 6, "tip");
    made.tip = record(buffer, made.barrel, 7, "tip");
    cog_entity gone = record(buffer, made.base, 5, "gone");
    ecs_api->command_buffer_set_entity_name(buffer, made.sight, "sight");
    ecs_api->command_buffer_set(buffer, &made.sight, 1, link_component, &(link){.slack = 7, .parent = made.barrel});
    ecs_api->command_buffer_set_or_add(buffer, &second, 1, score_component, &(uint32_t){30});
    ecs_api->command_buffer_add(buffer, &made.barrel, 1, flag_component, nullptr);
    ecs_api->command_buffer_remove(buffer, &made.sight, 1, score_component);
    aim aimed = {.range = 6, .grips[1].hands[1] = made.sight};
    ecs_api->command_buffer_add_components(buffer, &made.base, 1, (cog_component[]){flag_component, aim_component},
                                           (const void *const[]){nullptr, &aimed}, 2);
    ecs_api->command_buffer_destroy_entities(buffer, &gone, 1);
    return made;
}

typedef struct recording {
    turret made;
    cog_prefab prefab;
} recording;

static bool record_item(void *payload, uint32_t) {
    recording *recorded = payload;
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    recorded->made = record_turret(buffer);
    recorded->prefab = create(buffer, recorded->made.base);
    return true;
}

TEST_CHILD(records_a_turret) {
    compose();
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    turret living = record_turret(buffer);
    ecs_api->world_submit(world, buffer);
    CHECK_EQ_UINT(0, ecs_api->world_drain_buffers(world));
    CHECK(ecs_api->entity_is_alive(world, living.sight));

    recording recorded;
    core_api->job_wait(core_api->job_run(record_item, &recorded, 1, COG_JOB_HIGH));
    turret made = recorded.made;
    cog_prefab prefab = recorded.prefab;
    CHECK(prefab.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));

    // Names repeat, and the first in tree order is found, in the whole or below an entity.
    const cog_entity whole = {0};
    CHECK(cog_entity_equal(made.base, ecs_api->prefab_find(prefab, whole, "base")));
    CHECK(cog_entity_equal(made.barrel, ecs_api->prefab_find(prefab, whole, "barrel")));
    CHECK(cog_entity_equal(made.tip, ecs_api->prefab_find(prefab, whole, "tip")));
    CHECK(cog_entity_equal(made.sight, ecs_api->prefab_find(prefab, made.barrel, "sight")));
    CHECK(cog_entity_equal(whole, ecs_api->prefab_find(prefab, made.barrel, "barrel")));
    CHECK(cog_entity_equal(whole, ecs_api->prefab_find(prefab, made.sight, "base")));
    CHECK(cog_entity_equal(whole, ecs_api->prefab_find(prefab, whole, "taken away")));
    CHECK(cog_entity_equal(whole, ecs_api->prefab_find(prefab, whole, "gone")));

    CHECK_EQ_UINT(1, score_get(prefab, whole));
    CHECK_EQ_UINT(1, score_get(prefab, made.base));
    CHECK_EQ_UINT(2, score_get(prefab, made.barrel));
    CHECK(!ecs_api->prefab_read(prefab, made.sight, score_component));
    CHECK(ecs_api->prefab_read(prefab, made.barrel, flag_component));
    CHECK(!ecs_api->prefab_read(prefab, made.sight, flag_component));
    const link *linked = ecs_api->prefab_read(prefab, made.sight, link_component);
    CHECK(linked && linked->slack == 7 && cog_entity_equal(linked->parent, made.barrel));
    const aim *aimed = ecs_api->prefab_read(prefab, whole, aim_component);
    CHECK(aimed && aimed->range == 6 && cog_entity_equal(aimed->grips[1].hands[1], made.sight));

    // No entity of a world, nor of another prefab.
    CHECK(!ecs_api->prefab_read(prefab, living.base, score_component));
    CHECK(!ecs_api->entity_is_alive(world, made.base));
    // A call that changes a world at once refuses it.
    CHECK(!ecs_api->entity_write(world, made.base, score_component));
    buffer = ecs_api->prefab_get_command_buffer();
    cog_prefab other = create(buffer, record_turret(buffer).base);
    CHECK(!ecs_api->prefab_read(other, made.base, score_component));

    ecs_api->prefab_destroy(prefab);
    ecs_api->prefab_destroy(other);
    ecs_api->world_destroy(world);
}

TEST(one_function_records_into_a_world_and_into_a_prefab_from_a_job) {
    struct test_child child;
    SPAWN(records_a_turret, &child);
    check_child(&child);
}

// ---- refused

// Whether closing the buffer fails, the last error naming what it says.
static bool is_refused(cog_command_buffer buffer, cog_entity root, const char *error) {
    bool refused = !create(buffer, root).id && strstr(core_api->get_last_error(), error);
    if (!refused) printf("not \"%s\" but \"%s\"\n", error, core_api->get_last_error());
    return refused;
}

static void drop_log(void *, cog_log_level, const char *) {}

TEST_CHILD(refuses_what_is_no_tree) {
    compose();
    core_api->on_log(drop_log, nullptr);
    const cog_entity none = {0};

    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root = record(buffer, none, 0, nullptr);
    CHECK(is_refused(buffer, none, "ecs_api->prefab_create: the root, entity 0, is not one of its entities"));

    buffer = ecs_api->prefab_get_command_buffer();
    record(buffer, none, 0, nullptr);
    CHECK(is_refused(buffer, root, "the root, entity 1, is not one of its entities")); // the last one's

    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, nullptr);
    record(buffer, record(buffer, none, 0, "stray"), 0, nullptr);
    CHECK(is_refused(buffer, root, "entity 2 \"stray\" is neither the root nor below it"));

    // The root is below another.
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, record(buffer, none, 0, "top"), 0, nullptr);
    CHECK(is_refused(buffer, root, "entity 1 \"top\" is neither the root nor below it"));

    // A round beside the root, one with something below it, and one through the root.
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, nullptr);
    cog_entity first = record(buffer, none, 0, "first"), second = record(buffer, first, 0, "second");
    ecs_api->command_buffer_set(buffer, &first, 1, link_component, &(link){.parent = second});
    CHECK(is_refused(buffer, root, " is below itself: its parents go round"));
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, nullptr);
    first = record(buffer, root, 0, nullptr);
    ecs_api->command_buffer_set(buffer, &root, 1, link_component, &(link){.parent = first});
    CHECK(is_refused(buffer, root, " is below itself: its parents go round"));

    // An entity of another prefab in an array inside an array of structs, and one destroyed as a parent.
    cog_entity foreign = root;
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, "holder");
    ecs_api->command_buffer_add(buffer, &root, 1, aim_component, &(aim){.grips[1].hands[1] = foreign});
    CHECK(is_refused(buffer, root, "entity 1 \"holder\" names an entity that is not the prefab's in its prefab_aim, "
                                   "field \"hands\""));
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, nullptr);
    first = record(buffer, root, 0, nullptr);
    record(buffer, first, 0, "orphan");
    ecs_api->command_buffer_destroy_entities(buffer, &first, 1);
    CHECK(is_refused(buffer, root, "entity 3 \"orphan\" names an entity that is not the prefab's in its prefab_link, "
                                   "field \"parent\""));

    // Each kind of buffer is refused where the other belongs, and stays taken.
    cog_world world = ecs_api->world_create();
    buffer = ecs_api->world_get_command_buffer(world);
    CHECK(is_refused(buffer, none, "is a world's"));
    ecs_api->world_submit(world, buffer);
    buffer = ecs_api->prefab_get_command_buffer();
    root = record(buffer, none, 0, nullptr);
    ecs_api->world_submit(world, buffer);
    CHECK(strstr(core_api->get_last_error(), "ecs_api->world_submit: ") &&
          strstr(core_api->get_last_error(), "is a prefab's"));
    CHECK_EQ_UINT(0, ecs_api->command_buffer_apply(buffer, "test"));
    CHECK(strstr(core_api->get_last_error(), "is a prefab's"));
    cog_prefab prefab = create(buffer, root);
    CHECK(prefab.id);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, true));
    CHECK(strstr(core_api->get_last_error(), "recursive"));
}

TEST(a_prefab_that_is_no_tree_of_its_own_fails_naming_the_entity) {
    struct test_child child;
    SPAWN(refuses_what_is_no_tree, &child);
    check_child(&child);
}

TEST(a_prefab_of_one_entity_needs_no_parent_field) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &entity);
    cog_prefab prefab = create(buffer, entity);
    CHECK(prefab.id);
    ecs_api->prefab_destroy(prefab);

    buffer = ecs_api->prefab_get_command_buffer();
    ecs_api->command_buffer_create_entities(buffer, 2, nullptr, nullptr, 0, nullptr);
    EXPECT_ERROR("is not one of its entities");
    CHECK(!create(buffer, (cog_entity){0}).id);
}

// ---- loaded

static void load_turret(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    turret made = record_turret(buffer);
    ecs_api->prefab_create(res, buffer, *(bool *)payload ? made.base : made.barrel);
}

static char failure[256];

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level == COG_LOG_ERROR) snprintf(failure, sizeof failure, "%s", text);
}

static void step_until_settled(cog_prefab prefab) {
    do CHECK(platform_api->test_step());
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING);
}

static void check_loading(void) {
    bool is_good = true;
    core_api->loader_register("*.turret", 0, load_turret, &is_good);
    const char *id = "a.turret";
    cog_prefab prefab = ecs_api->prefab_get(id);
    step_until_settled(prefab);
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(prefab, false));
    cog_entity sight = ecs_api->prefab_find(prefab, (cog_entity){0}, "sight");
    CHECK(ecs_api->prefab_read(prefab, sight, link_component));

    // A reload keeps it, and an unload does not: loaded again it has other ids in the same handle.
    core_api->resource_reload(id);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(ecs_api->prefab_read(prefab, sight, link_component));
    core_api->resources_unload(&id, 1);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(prefab, false));
    CHECK(!ecs_api->prefab_read(prefab, (cog_entity){0}, score_component));
    CHECK_EQ_UINT(prefab.id, ecs_api->prefab_get(id).id);
    step_until_settled(prefab);
    CHECK(!ecs_api->prefab_read(prefab, sight, link_component));
    sight = ecs_api->prefab_find(prefab, (cog_entity){0}, "sight");
    CHECK(ecs_api->prefab_read(prefab, sight, link_component));

    // One that is no tree fails its id, whose log names it.
    core_api->on_log(keep_log, nullptr);
    is_good = false;
    prefab = ecs_api->prefab_get("bad.turret");
    step_until_settled(prefab);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("bad.turret"));
    CHECK_EQ_STR("\"bad.turret\": prefab: entity 1 \"base\" is neither the root nor below it", failure);
}

static int run_loading(void *) {
    check_loading();
    return 0;
}

TEST_CHILD(loads_prefabs) {
    compose();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, run_loading, nullptr));
}

TEST(a_loader_makes_a_prefab_whose_unload_takes_it) {
    struct test_child child;
    SPAWN(loads_prefabs, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- memory

static double count_bytes(void) {
    core_api->metrics_end_frame();
    return find_metric("cog.core.allocated_bytes").value;
}

// Ten entities of three sets of components, or, where they stray, none closed.
static cog_prefab create_ten(bool strays) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    turret made = record_turret(buffer);
    for (uint32_t i = 0; i < 4; i++) record(buffer, strays ? (cog_entity){0} : made.base, i, "row");
    return create(buffer, made.base);
}

TEST_CHILD(holds_little_and_frees_all) {
    register_plugins();
    cog_core_metrics_register();
    compose_components();
    core_api->on_log(drop_log, nullptr);
    // What is kept for good, such as the tables of handles and the thread's arena, is there after the first of each.
    ecs_api->prefab_destroy(create_ten(false));
    CHECK(!create_ten(true).id);
    double before = count_bytes();
    cog_prefab prefab = create_ten(false);
    CHECK(prefab.id);
    double held = count_bytes() - before;
    CHECK(held > 0 && held < 2048); // where a chunk for each table is 16 KiB
    ecs_api->prefab_destroy(prefab);
    CHECK(!create_ten(true).id);
    cog_command_buffer discarded = ecs_api->prefab_get_command_buffer();
    record_turret(discarded);
    ecs_api->command_buffer_discard(discarded);
    CHECK_EQ_FLOAT(before, count_bytes(), 0);
    CHECK_EQ_FLOAT(0, find_metric("cog.ecs.entities").value, 0); // none was ever alive
}

TEST(a_prefab_holds_its_values_packed_and_frees_all_it_held) {
    struct test_child child;
    SPAWN(holds_little_and_frees_all, &child);
    check_child(&child);
}
