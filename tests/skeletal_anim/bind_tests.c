// Things hung on joints by cog_joint_bind (architecture.md, Skeletal animation, Joints asked for, hung on and turned),
// on headless: where scene_api->update puts them, whatever hangs on what, that one standing still is not written
// again, a joint that is not there, and a prefab's file and a world's save that hold them. Each body is a child's, as
// skeleton_tests.c's are, and but for the one that loads files, no loop runs.

#include "characters.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

static const cog_joint body[] = {
    {"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{1, 0, 0}, QUARTER_TURN, {2, 2, 2}}},
    {"hand", "arm", {{2, 0, 0}, QUARTER_TURN, {1, 1, 1}}},
};

// An entity below parent that hangs on joint, its transform one that no joint gives.
static cog_entity hang(cog_world world, cog_entity parent, const char *joint) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->joint_bind_component()};
    const cog_transform elsewhere = {{9, 9, 9}, {0, 0, 0, 1}, {1, 1, 1}};
    return entity_in(world, components,
                     (const void *const[]){&elsewhere, &(cog_node){.parent = parent}, &(cog_joint_bind){joint}}, 3);
}

// An entity below parent at place, which hangs on nothing.
static cog_entity put_below(cog_world world, cog_entity parent, cog_transform place) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component()};
    return entity_in(world, components, (const void *const[]){&place, &(cog_node){.parent = parent}}, 2);
}

// Whether the last update put entity where place, moved on by offset, is in the world.
static bool is_drawn_at(cog_world world, cog_entity entity, cog_transform place, cog_transform offset) {
    const cog_world_transform *drawn = ecs_api->entity_read(world, entity, scene_api->world_transform_component());
    if (!drawn) return false;
    const cog_mat4 expected = cog_mat4_mul(cog_mat4_trs(place.position, place.rotation, place.scale),
                                           cog_mat4_trs(offset.position, offset.rotation, offset.scale));
    for (int i = 0; i < 16; i++)
        if (!is_near(expected.m[i], drawn->matrix.m[i])) return false;
    return true;
}

// Whether the last update put entity where joint of character is in the world.
static bool is_at_joint(cog_scene scene, cog_entity entity, cog_entity character, const char *joint) {
    cog_transform place;
    return skeletal_anim_api->joint_get_transform(scene, character, joint, COG_JOINT_SPACE_WORLD, &place) &&
           is_drawn_at(scene_api->get_world(scene, nullptr), entity, place, unmoved);
}

TEST_CHILD(hangs_things) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero =
        create_character(world, (cog_entity){}, (cog_transform){{10, 0, 0}, QUARTER_TURN, {1, 1, 1}},
                         create_skeleton(body, 3));
    const cog_entity hand = hang(world, hero, "hand");
    const cog_transform grip = {{0, 0.5f, 0}, QUARTER_TURN, {1, 1, 1}};
    const cog_entity sword = put_below(world, hand, grip);
    // Below the entity of the joint above its own, of one further above, and with a node of the game's between.
    const cog_entity hips = hang(world, hero, "hips");
    const cog_entity arm = hang(world, hips, "arm");
    const cog_entity below_arm = hang(world, arm, "hand"), below_hips = hang(world, hips, "hand");
    const cog_entity below_sleeve = hang(world, put_below(world, arm, grip), "hand");

    scene_api->update(scene);
    cog_transform place;
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "hand", COG_JOINT_SPACE_WORLD, &place));
    CHECK(is_drawn_at(world, hand, place, unmoved));
    CHECK(is_drawn_at(world, sword, place, grip));
    CHECK(is_at_joint(scene, arm, hero, "arm"));
    CHECK(is_drawn_at(world, below_arm, place, unmoved));
    CHECK(is_drawn_at(world, below_hips, place, unmoved));
    CHECK(is_drawn_at(world, below_sleeve, place, unmoved));
    CHECK(is_same_place(body[2].rest, *transform_of(world, below_arm)));
    CHECK_EQ_STR("", logged);
}

TEST(a_thing_hung_on_a_joint_is_where_the_joint_is_in_the_same_update_and_what_it_holds_with_it) {
    CHECK_CHILD_PASSED(hangs_things);
}

// The version of the column that entity's transform is in, which a write raises.
static uint64_t get_transform_version(cog_world world, cog_entity entity) {
    const cog_record *record = cog_world_record(ecs_api->world_head(world, nullptr), entity);
    return cog_record_version(record, scene_api->transform_component());
}

TEST_CHILD(stands_still) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero = create_character(world, (cog_entity){}, unmoved, create_skeleton(body, 3));
    const cog_entity hand = hang(world, hero, "hand"), below_hips = hang(world, hang(world, hero, "hips"), "hand");
    scene_api->update(scene);
    const uint64_t version = get_transform_version(world, hand);
    // The character walks, and what hangs on it stands still in the character's own space.
    move_to(world, hero, (cog_vec3){5, 0, 0});
    scene_api->update(scene);
    CHECK(is_at_joint(scene, hand, hero, "hand"));
    CHECK(is_at_joint(scene, below_hips, hero, "hand"));
    CHECK(version == get_transform_version(world, hand));
    CHECK(version == get_transform_version(world, below_hips));

    const cog_joint longer[] = {body[0], body[1], {"hand", "arm", {{3, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}}};
    const cog_skeleton other = create_skeleton(longer, 3);
    put(world, hero, skeletal_anim_api->skeleton_component(), &other);
    scene_api->update(scene);
    CHECK(is_at_joint(scene, hand, hero, "hand"));
    CHECK(version < get_transform_version(world, hand));
}

TEST(a_thing_whose_joint_stands_still_is_not_written_again_and_one_whose_joint_moved_is) {
    CHECK_CHILD_PASSED(stands_still);
}

TEST_CHILD(rides) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_joint saddle[] = {{"back", nullptr, {{0, 2, 0}, QUARTER_TURN, {1, 1, 1}}}};
    const cog_skeleton horse_bones = create_skeleton(saddle, 1), rider_bones = create_skeleton(body, 3);
    const cog_transform field = {{0, 0, 7}, {0, 0, 0, 1}, {1, 1, 1}};
    const cog_joint_bind on_back = {"back"};
    // One rider and its sword made before the horse, the other after. Each is hung itself, with nothing between.
    cog_entity horses[2], riders[2], swords[2];
    for (int i = 0; i < 2; i++) {
        if (i) horses[i] = create_character(world, (cog_entity){}, field, horse_bones);
        riders[i] = create_character(world, i ? horses[i] : (cog_entity){}, unmoved, rider_bones);
        swords[i] = hang(world, riders[i], "hand");
        if (!i) {
            horses[i] = create_character(world, (cog_entity){}, field, horse_bones);
            scene_api->node_set_parent(world, riders[i], horses[i]);
        }
        put(world, riders[i], skeletal_anim_api->joint_bind_component(), &on_back);
    }
    scene_api->update(scene);
    for (int i = 0; i < 2; i++) {
        CHECK(is_at_joint(scene, riders[i], horses[i], "back"));
        CHECK(is_at_joint(scene, swords[i], riders[i], "hand"));
        // The hand is 1 right of the rider's place and 5 above it, and the rider lies on the horse's back, 2 up.
        CHECK(is_drawn_at(world, swords[i], (cog_transform){{-5, 3, 7}, {0, 0, -1, 0}, {2, 2, 2}},
                          (cog_transform){{}, QUARTER_TURN, unscaled}));
    }
}

TEST(a_rider_on_a_horses_joint_and_its_sword_are_right_in_one_update_whichever_was_made_first) {
    CHECK_CHILD_PASSED(rides);
}

static uint32_t warning_count;

static void count_warnings(void *, cog_log_level level, const char *message) {
    warning_count += level >= COG_LOG_WARN;
    keep_log(nullptr, level, message);
}

TEST_CHILD(hangs_on_no_joint) {
    compose();
    core_api->on_log(count_warnings, nullptr);
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_transform place = {{4, 0, 0}, QUARTER_TURN, {1, 1, 1}};
    const cog_entity hero = create_character(world, (cog_entity){}, place, create_skeleton(body, 3));
    const cog_entity tail = hang(world, hang(world, hero, "hips"), "tail");
    // With no character above it, it is left where it was.
    const cog_entity loose = hang(world, (cog_entity){}, "hand");
    for (int i = 0; i < 3; i++) scene_api->update(scene);
    CHECK(is_drawn_at(world, tail, place, unmoved));
    CHECK_EQ_FLOAT(9, transform_of(world, loose)->position.x, 0);
    CHECK_EQ_UINT(1, warning_count);
    char expected[160];
    snprintf(expected, sizeof expected, "skeletal_anim: the skeleton of entity %u has no joint \"tail\", so entity %u, "
                                        "bound to it, stands at the character's place", hero.index, tail.index);
    CHECK_EQ_STR(expected, logged);
}

TEST(a_thing_hung_on_a_joint_that_is_not_there_stands_at_the_characters_place_with_one_warning) {
    CHECK_CHILD_PASSED(hangs_on_no_joint);
}

// ---- in files

static void load_bones(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){body, 3});
}

static const char *get_text(const char *path) {
    if (strcmp(path, "hero.bones") == 0) return "bones";
    if (strcmp(path, "hero.prefab.json") == 0)
        return "[{\"entity\": 1, \"cog_node\": {}, \"cog_transform\": {}, \"cog_skeleton\": {\"id\": \"hero.bones\"}},"
               " {\"entity\": 2, \"cog_node\": {\"parent\": 1}, \"cog_transform\": {},"
               "  \"cog_joint_bind\": {\"joint\": \"hand\"}}]";
    return nullptr;
}

// Checks that an update of a scene over world puts the first entity below hero at hero's hand.
static void check_hung(cog_world world, cog_entity hero) {
    const cog_scene scene = scene_api->create(world);
    scene_api->update(scene);
    const cog_node *node = ecs_api->entity_read(world, hero, scene_api->node_component());
    CHECK(node && node->first_child.index);
    if (node) CHECK(is_at_joint(scene, node->first_child, hero, "hand"));
}

static void check_files(void) {
    mount_text_files(get_text);
    core_api->loader_register("*.bones", COG_LOADER_READ_FILE, load_bones, nullptr);
    const cog_prefab prefab = ecs_api->prefab_get("hero.prefab.json");
    while ((ecs_api->prefab_get_state(prefab, true) == COG_RESOURCE_PENDING ||
            core_api->get_resource_state("hero.bones") == COG_RESOURCE_PENDING) &&
           platform_api->test_step()) {}
    const cog_world world = ecs_api->world_create();
    cog_entity hero;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){prefab, .count = 1, .roots = &hero});
    drain(world, buffer);
    check_hung(world, hero);

    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, nullptr);
    cog_json in = cog_json_open((cog_bytes){out.ptr, strlen(out.ptr)});
    const cog_world loaded = ecs_api->world_create();
    const cog_world_recording recording = cog_world_read_json(loaded, &in);
    CHECK(cog_json_close(&in));
    CHECK_EQ_UINT(1, recording.root_count);
    const cog_entity again = recording.roots[0];
    drain(loaded, recording.buffer);
    check_hung(loaded, again);
    core_api->free(out.ptr);
    CHECK_EQ_STR("", logged);
}

static int run_body(void *) {
    check_files();
    return 0;
}

TEST_CHILD(loads_a_thing_hung) {
    compose();
    cog_prefab_loader_register();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, nullptr));
}

TEST(a_prefabs_file_and_a_worlds_save_hold_a_thing_hung_on_a_joint) {
    CHECK_CHILD_PASSED(loads_a_thing_hung);
}
