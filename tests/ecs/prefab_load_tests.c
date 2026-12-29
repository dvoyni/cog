// Prefabs loaded ahead: those a component names, by one load, asked for together and let go of together, whenever the
// unload comes; and a copy of one not loaded, which starts its load. The prefabs are made by a loader of the tests' own
// from a list of what each names. A component is registered once per process and cog_test_run runs once, so each body
// is a child's.

#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <stdio.h>
#include <string.h>

typedef struct clip {
    uint32_t shots;
    cog_prefab bullets[2];
} clip;

typedef struct gun {
    float range;
    clip clips[2];
    cog_prefab shell;
} gun;

static const cog_field clip_fields[] = {COG_FIELD_PREFAB(clip, bullets)};
static const cog_field gun_fields[] = {COG_FIELD_STRUCT(gun, clips, clip, clip_fields), COG_FIELD_PREFAB(gun, shell)};

static cog_component gun_component;

// What the loader makes of each id: the prefabs it names, whether it is held back by a gate, and whether its load
// fails.
typedef struct thing {
    const char *id, *names[2];
    bool is_gated, fails;
} thing;

// level names itself twice over, by turret and by bullet; nothing names spare.
static thing things[] = {
    {"level.thing", {"turret.thing", "wall.thing"}, false, false},
    {"turret.thing", {"bullet.thing", "turret.thing"}, false, false},
    {"bullet.thing", {"level.thing", "spark.thing"}, false, false},
    {"spark.thing", {nullptr, nullptr}, false, false},
    {"wall.thing", {nullptr, nullptr}, false, false},
    {"spare.thing", {nullptr, nullptr}, false, false},
    {"stray.thing", {"../outside", nullptr}, false, false}, // no path, so it fails as its load starts
};
constexpr uint32_t thing_count = sizeof things / sizeof *things;

static _Atomic uint32_t made_count;

static thing *find_thing(const char *id) {
    for (uint32_t i = 0; i < thing_count; i++)
        if (strcmp(things[i].id, id) == 0) return &things[i];
    return nullptr;
}

static cog_prefab get_handle(const char *id) {
    return (cog_prefab){id ? core_api->resource_id(id).id : 0};
}

// One entity with a gun that names two prefabs, one in an array of an array of structs.
static cog_prefab make_gun(cog_resource res, cog_prefab bullet, cog_prefab shell) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    gun made = {.clips[1].bullets[1] = bullet, .shell = shell};
    cog_entity root;
    ecs_api->command_buffer_create_entities(buffer, 1, &gun_component, (const void *const[]){&made}, 1, &root);
    return ecs_api->prefab_create(res, buffer, root);
}

// Reads a file that is not there, for the steps that takes, and again while its gate is closed.
static void make_thing(void *payload, cog_resource res, cog_file_state, cog_bytes) {
    thing *made = payload;
    if (made->is_gated) {
        fs_api->resource_read(res, "none", make_thing, made);
        return;
    }
    made_count++;
    if (made->fails) core_api->resource_fail(res, "it is broken");
    else make_gun(res, get_handle(made->names[0]), get_handle(made->names[1]));
}

static void load_thing(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    fs_api->resource_read(res, "none", make_thing, find_thing(id));
}

static char failure[256];
static cog_prefab unloaded_on_failure; // {0} for none

static void keep_log(void *, cog_log_level level, const char *text) {
    if (level != COG_LOG_ERROR) return;
    snprintf(failure, sizeof failure, "%s", text);
    cog_prefab unloaded = unloaded_on_failure;
    unloaded_on_failure = (cog_prefab){0};
    ecs_api->prefabs_unload(&unloaded, 1, true);
}

static void compose(bool counts_metrics) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    cog_ecs_builtin_register();
    if (counts_metrics) cog_core_metrics_register();
    test_get_apis();
    gun_component = ecs_api->component_register("load_gun", sizeof(gun));
    CHECK(ecs_api->component_describe(gun_component, &(cog_component_desc){.fields = gun_fields, .field_count = 2}));
    core_api->loader_register("*.thing", 0, load_thing, nullptr);
    core_api->set_log_level(COG_LOG_WARN);
    core_api->on_log(keep_log, nullptr);
}

// Runs a body once in cog_test_run, where a round of background items runs each step.
static int run_in_steps(int (*body)(void *)) {
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body, nullptr);
}

static cog_resource_state get_state(const char *id) {
    return ecs_api->prefab_get_state(get_handle(id), true);
}

static void step_until_settled(const char *id) {
    do CHECK(platform_api->test_step());
    while (get_state(id) == COG_RESOURCE_PENDING);
}

static void load(const char *id) {
    cog_prefab prefab = get_handle(id);
    ecs_api->prefabs_load(&prefab, 1, true);
}

static void unload(const char *id) {
    cog_prefab prefab = get_handle(id);
    ecs_api->prefabs_unload(&prefab, 1, true);
}

// Whether those of the ids named in loaded, separated by spaces, are ready and none of the others is loaded.
static bool are_only_loaded(const char *loaded) {
    bool right = true;
    for (uint32_t i = 0; i < thing_count; i++) {
        const char *expected = strstr(loaded, things[i].id);
        cog_resource_state state = core_api->get_resource_state(things[i].id);
        if (state == (expected ? COG_RESOURCE_READY : COG_RESOURCE_FAILED)) continue;
        printf("%s's state is %d\n", things[i].id, state);
        right = false;
    }
    return right;
}

static bool is_any_loaded(void) {
    for (uint32_t i = 0; i < thing_count; i++)
        if (core_api->get_resource_state(things[i].id) != COG_RESOURCE_FAILED) return true;
    return false;
}

static const char whole_level[] = "level.thing turret.thing bullet.thing spark.thing wall.thing";

// ---- in steps

static void check_reached(void) {
    // Alone, it names what is not loaded.
    cog_prefab level = get_handle("level.thing");
    ecs_api->prefabs_load(&level, 1, false);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, get_state("level.thing"));
    step_until_settled("level.thing");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, get_state("level.thing"));
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(level, false));
    CHECK(are_only_loaded("level.thing"));

    // With all it names, each loaded once though they name each other and themselves.
    made_count = 0;
    load("level.thing");
    CHECK_EQ_INT(COG_RESOURCE_PENDING, get_state("level.thing"));
    ecs_api->prefabs_unload(&level, 1, false);
    step_until_settled("level.thing");
    CHECK_EQ_INT(COG_RESOURCE_READY, get_state("level.thing"));
    CHECK_EQ_INT(COG_RESOURCE_READY, get_state("spark.thing")); // one reached is asked the same
    CHECK_EQ_UINT(4, made_count);
    CHECK(are_only_loaded(whole_level));

    // Another load of what is there is ready at once, holds it for itself, and counts its calls.
    load("bullet.thing");
    load("bullet.thing");
    CHECK_EQ_INT(COG_RESOURCE_READY, get_state("bullet.thing"));
    unload("level.thing");
    CHECK(are_only_loaded(whole_level));
    unload("bullet.thing");
    CHECK(are_only_loaded(whole_level));
    ecs_api->prefab_get("wall.thing"); // loaded already, so it holds nothing
    core_api->resources_load((const char *const[]){"spark.thing"}, 1);
    unload("bullet.thing");
    CHECK(are_only_loaded("spark.thing"));
    core_api->resources_unload((const char *const[]){"spark.thing"}, 1);
    CHECK_EQ_STR("", failure);

    unload("bullet.thing");
    CHECK_EQ_STR("ecs_api->prefabs_unload: \"bullet.thing\" is not loaded with those it names", failure);
    *failure = '\0';
}

static void check_failed(void) {
    // Pending while the slowest is, though another failed before it, then failed.
    thing *turret = find_thing("turret.thing"), *wall = find_thing("wall.thing");
    turret->fails = wall->is_gated = true;
    load("level.thing");
    while (core_api->get_resource_state("turret.thing") != COG_RESOURCE_FAILED || !*failure)
        CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, get_state("level.thing"));
    wall->is_gated = false;
    step_until_settled("level.thing");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, get_state("level.thing"));
    CHECK_EQ_STR("\"turret.thing\": it is broken", failure);
    *failure = '\0';
    // The failed one is let go of too, so it can be loaded again.
    unload("level.thing");
    CHECK(are_only_loaded(""));
    turret->fails = false;

    // One that fails once what it names is reached: that is waited for and let go of all the same.
    thing *bullet = find_thing("bullet.thing");
    bullet->is_gated = true;
    load("level.thing");
    while (core_api->get_resource_state("bullet.thing") != COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    core_api->resource_fail(core_api->resource_id("turret.thing"), "it broke later");
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, get_state("level.thing"));
    bullet->is_gated = false;
    step_until_settled("level.thing");
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("bullet.thing"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, get_state("level.thing"));
    unload("level.thing");
    CHECK(are_only_loaded(""));
    *failure = '\0';
}

// Unloads level after each number of steps, some of it loaded and some not, and what comes later loads nothing.
static void unload_at_each_step(void) {
    for (uint32_t steps = 0; steps < 6; steps++) {
        load("level.thing");
        load("turret.thing");
        for (uint32_t i = 0; i < steps; i++) CHECK(platform_api->test_step());
        unload("level.thing");
        step_until_settled("turret.thing");
        CHECK(are_only_loaded(whole_level)); // turret names bullet, and that level
        load("level.thing");
        unload("turret.thing");
        unload("level.thing");
        for (uint32_t i = 0; i < 3; i++) CHECK(platform_api->test_step());
        CHECK(are_only_loaded(""));

        load("level.thing");
        for (uint32_t i = 0; i < steps; i++) CHECK(platform_api->test_step());
        unload("level.thing");
        CHECK(are_only_loaded(""));
        for (uint32_t i = 0; i < 3; i++) CHECK(platform_api->test_step());
        CHECK(are_only_loaded(""));
    }
}

// Unloads stray from the log, while the load of what it names has begun and is in no record yet.
static void unload_within_a_load(void) {
    unloaded_on_failure = get_handle("stray.thing");
    load("stray.thing");
    while (!*failure) CHECK(platform_api->test_step());
    CHECK(strstr(failure, "\"../outside\": not a path to read"));
    CHECK(are_only_loaded(""));
    // Nothing holds it, so there is nothing to unload.
    core_api->resources_unload((const char *const[]){"../outside"}, 1);
    CHECK_EQ_STR("core_api->resources_unload: \"../outside\" is not loaded", failure);
    *failure = '\0';
}

static void check_let_go(void) {
    unload_at_each_step();
    unload_within_a_load();
    CHECK(platform_api->test_step()); // the last items end
    double before = count_bytes();
    unload_at_each_step();
    unload_within_a_load();
    // A thread may still be reading a file closed already, whose memory goes once it is done: what leaks never goes.
    do CHECK(platform_api->test_step());
    while (count_bytes() > before);
    CHECK_EQ_STR("", failure);
}

static void check_made_in_code(void) {
    cog_prefab made = make_gun(core_api->new_resource_id(), get_handle("spark.thing"), (cog_prefab){0});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, ecs_api->prefab_get_state(made, true)); // what it names is not loaded
    ecs_api->prefabs_load((cog_prefab[]){made, {0}}, 2, true);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, ecs_api->prefab_get_state(made, true));
    step_until_settled("spark.thing");
    CHECK_EQ_INT(COG_RESOURCE_READY, ecs_api->prefab_get_state(made, true));
    CHECK(are_only_loaded("spark.thing"));
    // Destroyed before it is unloaded, what it named is still let go of.
    ecs_api->prefab_destroy(made);
    ecs_api->prefabs_unload(&made, 1, true);
    CHECK(are_only_loaded(""));
    CHECK_EQ_STR("", failure);
}

static bool is_copied(cog_world world, const char *id) {
    cog_entity root = {7, 7};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    bool copied = ecs_api->command_buffer_instantiate_prefab(
        buffer, &(cog_prefab_copies){.prefab = get_handle(id), .count = 1, .roots = &root});
    ecs_api->command_buffer_discard(buffer);
    if (copied == cog_entity_equal(root, (cog_entity){0})) snprintf(failure, sizeof failure, "the root is wrong");
    return copied;
}

static void check_copied(void) {
    cog_world world = ecs_api->world_create();
    made_count = 0;
    CHECK(!is_copied(world, "spare.thing"));
    CHECK(!is_copied(world, "spare.thing"));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("spare.thing"));
    step_until_settled("spare.thing");
    CHECK(is_copied(world, "spare.thing"));
    CHECK_EQ_UINT(1, made_count);
    CHECK_EQ_STR("", failure);
    core_api->resources_unload((const char *const[]){"spare.thing"}, 1); // the one hold the copies took
    CHECK(are_only_loaded(""));

    find_thing("spare.thing")->fails = true;
    CHECK(!is_copied(world, "spare.thing"));
    step_until_settled("spare.thing");
    CHECK_EQ_STR("\"spare.thing\": it is broken", failure);
    *failure = '\0';
    CHECK(!is_copied(world, "spare.thing"));
    CHECK_EQ_STR("", failure);
    core_api->resources_unload((const char *const[]){"spare.thing"}, 1);
    ecs_api->world_destroy(world);
}

static int run_steps(void *) {
    check_reached();
    check_failed();
    check_made_in_code();
    check_copied();
    return 0;
}

TEST_CHILD(loads_ahead) {
    compose(false);
    CHECK_EQ_INT(0, run_in_steps(run_steps));
}

TEST(a_load_reaches_all_that_is_named_once_and_its_unload_lets_go_of_that_alone) {
    struct test_child child;
    SPAWN(loads_ahead, &child);
    check_child(&child);
}

static int run_unloads(void *) {
    check_let_go();
    return 0;
}

TEST_CHILD(unloads_midway) {
    compose(true);
    CHECK_EQ_INT(0, run_in_steps(run_unloads));
}

TEST(an_unload_while_the_load_is_arriving_leaves_nothing_loaded_or_allocated) {
    struct test_child child;
    SPAWN(unloads_midway, &child);
    check_child(&child);
}

// ---- on the workers

TEST_CHILD(unloads_beside_workers) {
    compose(false);
    for (uint32_t round = 0; round < 60; round++) {
        load("level.thing");
        load("turret.thing");
        // Asked a number of times that changes, so the unload meets the workers at different moments.
        for (uint32_t i = 0; i < round % 60; i++) get_state("level.thing");
        unload("level.thing");
        while (get_state("turret.thing") == COG_RESOURCE_PENDING) {}
        CHECK_EQ_INT(COG_RESOURCE_READY, get_state("turret.thing"));
        unload("turret.thing");
        // A worker loading one more for the level as it was unloaded lets go of it itself: what leaks never goes.
        while (is_any_loaded()) {}
    }
    CHECK_EQ_STR("", failure);
}

TEST(an_unload_races_what_arrives_on_the_workers) {
    if (!core_api->job_get_worker_count()) SKIP("with no workers, a load moves on only in a frame");
    struct test_child child;
    SPAWN(unloads_beside_workers, &child);
    check_child(&child);
}
