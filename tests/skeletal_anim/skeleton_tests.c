// Skeletons made in code, by a loader and refused, and where a character's joints are (architecture.md, Skeletal
// animation), on headless. No plugin of the harness's own process has them, so each body is a child's, which registers
// skeletal animation, and but for the one that loads files, no loop runs.

#include "scene/entities.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static char logged[512];

static void keep_log(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_WARN) snprintf(logged, sizeof logged, "%s", message);
}

// Composes the child's engine, whose errors are kept in logged.
static void compose(void) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    core_api->on_log(keep_log, nullptr);
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

static const cog_quat unturned = {0, 0, 0, 1};
static const cog_vec3 unscaled = {1, 1, 1};

static cog_skeleton create_skeleton(const cog_joint *joints, uint32_t count) {
    return skeletal_anim_api->skeleton_create(core_api->new_resource_id(), &(cog_skeleton_desc){joints, count});
}

// A character of skeleton at a place in world, below parent.
static cog_entity create_character(cog_world world, cog_entity parent, cog_transform place, cog_skeleton skeleton) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->skeleton_component()};
    return entity_in(world, components, (const void *const[]){&place, &(cog_node){.parent = parent}, &skeleton}, 3);
}

static bool is_near(float expected, float actual) {
    return fabsf(expected - actual) < 1e-4f;
}

// Whether two transforms put everything at the same place, whatever they are made of.
static bool is_same_place(cog_transform a, cog_transform b) {
    const cog_mat4 left = cog_mat4_trs(a.position, a.rotation, a.scale);
    const cog_mat4 right = cog_mat4_trs(b.position, b.rotation, b.scale);
    for (int i = 0; i < 16; i++)
        if (!is_near(left.m[i], right.m[i])) return false;
    return true;
}

// ---- where joints are

// A quarter turn to the left about +Z, so that +X becomes +Y.
#define QUARTER_TURN {0, 0, 0.70710678f, 0.70710678f}

TEST_CHILD(asks_for_joints) {
    compose();
    // The hand comes before the arm it hangs from, and the names are the test's to change once the skeleton is made.
    char hand[] = "hand", arm[] = "arm";
    const cog_joint joints[] = {
        {hand, arm, {{2, 0, 0}, unturned, unscaled}},
        {"hips", nullptr, {{0, 1, 0}, unturned, unscaled}},
        {arm, "hips", {{1, 0, 0}, QUARTER_TURN, {2, 2, 2}}},
    };
    const cog_skeleton skeleton = create_skeleton(joints, 3);
    CHECK(skeleton.id);
    hand[0] = arm[0] = '?';
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_component node = scene_api->node_component(), transform = scene_api->transform_component();
    cog_transform moved = {{0, 0, 5}, unturned, unscaled};
    const cog_entity cart = entity_in(world, (const cog_component[]){transform, node},
                                      (const void *const[]){&moved, &(cog_node){}}, 2);
    const cog_transform lying = {{10, 0, 0}, QUARTER_TURN, unscaled};
    const cog_entity hero = create_character(world, cart, lying, skeleton);

    cog_transform place;
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_PARENT, &place));
    CHECK(is_same_place((cog_transform){{2, 0, 0}, unturned, unscaled}, place));
    // 2 out along the arm, which is twice as large and turned up from beside the hips.
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_CHARACTER, &place));
    CHECK(is_same_place((cog_transform){{1, 5, 0}, QUARTER_TURN, {2, 2, 2}}, place));
    CHECK(is_near(2, place.scale.x) && is_near(0.5f, place.rotation.z * place.rotation.z));
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hips", COG_JOINT_SPACE_PARENT, &place));
    CHECK(is_same_place(joints[1].rest, place));
    // The character lies on its side on the cart.
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_WORLD, &place));
    CHECK(is_same_place((cog_transform){{5, 1, 5}, {0, 0, 1, 0}, {2, 2, 2}}, place));
    // By where the cart is now, with no update since.
    transform_of(world, cart)->position.x = 100;
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_WORLD, &place));
    CHECK(is_same_place((cog_transform){{105, 1, 5}, {0, 0, 1, 0}, {2, 2, 2}}, place));
    CHECK_EQ_STR("", logged);
}

TEST(a_character_that_plays_nothing_stands_in_its_rest_pose_and_tells_a_joints_place_in_each_space) {
    CHECK_CHILD_PASSED(asks_for_joints);
}

// 50 joints, no whole number of vectors, each below some joint before it, against the product of cog's own matrices.
TEST_CHILD(asks_for_a_body) {
    compose();
    enum { JOINT_COUNT = 50 };
    static char names[JOINT_COUNT][8];
    static cog_joint joints[JOINT_COUNT];
    static cog_mat4 expected[JOINT_COUNT];
    cog_rng rng = core_api->rng_seed(7);
    for (int i = 0; i < JOINT_COUNT; i++) {
        snprintf(names[i], sizeof names[i], "%d", i);
        const int parent = i ? core_api->rng_range(&rng, i > 4 ? i - 5 : 0, i - 1) : -1;
        const cog_vec3 axis = {core_api->rng_float(&rng) - 0.5f, core_api->rng_float(&rng) - 0.5f,
                               core_api->rng_float(&rng) - 0.5f};
        // One size for the three axes, so no place is skewed, and a rotation of any length.
        const float size = 0.9f + 0.2f * core_api->rng_float(&rng);
        cog_quat turn = cog_quat_from_axis_angle(axis, 6 * core_api->rng_float(&rng));
        turn = (cog_quat){3 * turn.x, 3 * turn.y, 3 * turn.z, 3 * turn.w};
        const cog_transform rest = {{core_api->rng_float(&rng), core_api->rng_float(&rng), 0.1f}, turn,
                                    {size, size, size}};
        joints[i] = (cog_joint){names[i], parent < 0 ? nullptr : names[parent], rest};
        expected[i] = cog_mat4_trs(rest.position, rest.rotation, rest.scale);
        if (parent >= 0) expected[i] = cog_mat4_mul(expected[parent], expected[i]);
    }
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero = create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled},
                                             create_skeleton(joints, JOINT_COUNT));
    for (int i = 0; i < JOINT_COUNT; i++) {
        cog_transform place;
        CHECK(skeletal_anim_api->joint_get_transform(scene, hero, names[i], COG_JOINT_SPACE_CHARACTER, &place));
        const cog_mat4 matrix = cog_mat4_trs(place.position, place.rotation, place.scale);
        for (int j = 0; j < 16; j++) CHECK_EQ_FLOAT(expected[i].m[j], matrix.m[j], 1e-4f);
    }
}

TEST(a_whole_bodys_joints_are_where_their_parents_places_put_them) {
    CHECK_CHILD_PASSED(asks_for_a_body);
}

// ---- what is refused

static void check_refused(const char *expected, const cog_joint *joints, uint32_t count) {
    CHECK(!create_skeleton(joints, count).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_skeletons) {
    compose();
#define CREATE "skeletal_anim_api->skeleton_create: "
    check_refused(CREATE "desc has no joint", nullptr, 0);
    check_refused(CREATE "joints[1] has no name", (const cog_joint[]){{"hips"}, {""}}, 2);
    check_refused(CREATE "two joints are named \"arm\"", (const cog_joint[]){{"arm"}, {"hips"}, {"arm", "hips"}}, 3);
    check_refused(CREATE "the parent of joint \"arm\", \"chest\", is no joint of the skeleton",
                  (const cog_joint[]){{"hips"}, {"arm", "chest"}}, 2);
    check_refused(CREATE "joints hang in a ring: \"a\" from \"a\"", (const cog_joint[]){{"a", "a"}}, 1);
    // The finger hangs from the ring and is not in it.
    check_refused(CREATE "joints hang in a ring: \"arm\" from \"chest\" from \"hand\" from \"arm\"",
                  (const cog_joint[]){
                      {"hips"}, {"finger", "hand"}, {"hand", "arm"}, {"arm", "chest"}, {"chest", "hand"}}, 5);
#undef CREATE
}

TEST(a_skeleton_whose_joints_make_no_tree_is_refused_by_a_message_that_names_them) {
    CHECK_CHILD_PASSED(refuses_skeletons);
}

// Asks for joint of entity, which gives false and the transform that moves nothing, and expected as the error, "" for
// none.
static void check_no_place(const char *expected, cog_scene scene, cog_entity entity, const char *joint) {
    cog_transform place = {.position = {1, 2, 3}};
    logged[0] = '\0';
    CHECK(!skeletal_anim_api->joint_get_transform(scene, entity, joint, COG_JOINT_SPACE_WORLD, &place));
    CHECK(is_same_place((cog_transform){{}, unturned, unscaled}, place));
    CHECK_EQ_STR(expected, logged);
    if (*expected) CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(asks_for_no_joint) {
    compose();
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, {{}, unturned, unscaled}}, 1);
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_transform still = {{}, unturned, unscaled};
    const cog_entity hero = create_character(world, (cog_entity){}, still, skeleton);
    const cog_component transform = scene_api->transform_component();
    const cog_entity rock = entity_in(world, &transform, (const void *const[]){&still}, 1);
    char expected[128];
#define ASK "skeletal_anim_api->joint_get_transform: "
    snprintf(expected, sizeof expected, ASK "the skeleton of entity %u has no joint \"tail\"", hero.index);
    check_no_place(expected, scene, hero, "tail");
    snprintf(expected, sizeof expected, ASK "entity %u has no skeleton", rock.index);
    check_no_place(expected, scene, rock, "hips");
    check_no_place(ASK "joint is NULL", scene, hero, nullptr);
    check_no_place("", (cog_scene){}, hero, "hips");
    skeletal_anim_api->skeleton_destroy(skeleton);
    snprintf(expected, sizeof expected, ASK "resource 0x%016llx is stale", (unsigned long long)skeleton.id);
    check_no_place(expected, scene, hero, "hips");
#undef ASK
    destroy_entity(world, hero);
    check_no_place("", scene, hero, "hips");
}

TEST(a_joint_that_is_not_there_gives_false_and_the_transform_that_moves_nothing) {
    CHECK_CHILD_PASSED(asks_for_no_joint);
}

// ---- by their ids

// A game's own files of skeletons: each has the joint that the file's text names.
static void load_bones(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    char name[16];
    snprintf(name, sizeof name, "%.*s", (int)file.size, (const char *)file.ptr);
    const cog_joint joint = {name, nullptr, {{0, 3, 0}, unturned, unscaled}};
    skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){&joint, 1});
}

static const char *get_text(const char *path) {
    if (strcmp(path, "hero.bones") == 0) return "head";
    if (strcmp(path, "hero.prefab.json") == 0) return "[{\"entity\": 1, \"cog_skeleton\": {\"id\": \"hero.bones\"}}]";
    return nullptr;
}

static void check_loaded(void) {
    mount_text_files(get_text);
    core_api->loader_register("*.bones", COG_LOADER_READ_FILE, load_bones, nullptr);
    const cog_prefab prefab = ecs_api->prefab_get("hero.prefab.json");
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_skeleton skeleton = skeletal_anim_api->skeleton_get("hero.bones");
    const cog_entity hero = create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
    const cog_skeleton *held = ecs_api->prefab_read(prefab, (cog_entity){}, skeletal_anim_api->skeleton_component());
    CHECK(held && held->id == skeleton.id);

    cog_transform place;
    // Until it is loaded there is nothing to tell, and no error.
    while (!skeletal_anim_api->joint_get_transform(scene, hero, "head", COG_JOINT_SPACE_WORLD, &place) &&
           core_api->get_resource_state("hero.bones") == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK_EQ_STR("", logged);
    CHECK_EQ_FLOAT(3, place.position.y, 1e-6f);
}

static int run_body(void *) {
    check_loaded();
    return 0;
}

TEST_CHILD(loads_a_skeleton) {
    compose();
    cog_prefab_loader_register();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_skeleton_is_had_by_its_id_from_a_loader_and_a_prefabs_file_names_it) {
    CHECK_CHILD_PASSED(loads_a_skeleton);
}
