// Motions made in code, by a loader and refused, and played (architecture.md, Skeletal animation, Motions and What
// plays), on headless. No plugin of the harness's own process has them, so each body is a child's, and one that plays
// steps a loop by quarters of a second, which floats hold exactly.

#include "skeletal_anim/characters.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static cog_world world;
static cog_scene scene;

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

static cog_entity create_hero(cog_skeleton skeleton) {
    return create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
}

static cog_motion create_motion(cog_skeleton skeleton, const cog_motion_track *tracks, uint32_t count) {
    return skeletal_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, count});
}

static bool play(cog_entity hero, cog_motion motion, cog_motion_end end) {
    return skeletal_anim_api->motion_play(scene, hero, nullptr, motion, end, 0);
}

static float get_time(cog_entity hero) {
    return skeletal_anim_api->motion_get_time(scene, hero, nullptr);
}

static cog_vec3 get_position(cog_entity hero, const char *joint) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, hero, joint, COG_JOINT_SPACE_CHARACTER, &place))
        place.position.x = NAN;
    return place.position;
}

#define CHECK_POSITION(expected_x, expected_y, hero, joint)                                                            \
    do {                                                                                                               \
        const cog_vec3 at = get_position(hero, joint);                                                                 \
        CHECK_EQ_FLOAT(expected_x, at.x, 1e-4f);                                                                       \
        CHECK_EQ_FLOAT(expected_y, at.y, 1e-4f);                                                                       \
        CHECK_EQ_FLOAT(0, at.z, 1e-4f);                                                                                \
    } while (0)

// ---- a wave: an arm 1 beside the hips, and a hand 2 along it

static const cog_joint waving_joints[] = {
    {"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{1, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hand", "arm", {{2, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

// The arm goes up by a quarter turn about +Z in half a second and down again, its first key 0.5 s in, as an exporter's
// may be, and the highest given as -q, the same rotation. The hips step up by 2 when it is up.
static const cog_motion_track waving_tracks[] = {
    {"arm", COG_MOTION_TRACK_TURN, false, 3, (const float[]){0.5f, 1, 1.5f},
     (const float[]){0, 0, 0, 1, 0, 0, -0.70710678f, -0.70710678f, 0, 0, 0, 1}},
    {"hips", COG_MOTION_TRACK_MOVE, true, 2, (const float[]){0.5f, 1}, (const float[]){0, 1, 0, 0, 3, 0}},
};

static void check_looping(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(waving_joints, 3);
    const cog_motion wave = create_motion(skeleton, waving_tracks, 2);
    const cog_entity hero = create_hero(skeleton);
    CHECK_POSITION(3, 1, hero, "hand");
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    step();
    // Played with the clock on its way, from the first key.
    CHECK(play(hero, wave, COG_MOTION_LOOP));
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    CHECK_POSITION(3, 1, hero, "hand");
    step();
    // Halfway along the arc, and the hips still where they were.
    CHECK_EQ_FLOAT(0.25f, get_time(hero), 1e-6f);
    CHECK_POSITION(1 + 1.4142136f, 1 + 1.4142136f, hero, "hand");
    step();
    CHECK_POSITION(1, 5, hero, "hand");
    scene_api->set_time_scale(scene, 0);
    step();
    CHECK_EQ_FLOAT(0.5f, get_time(hero), 1e-6f);
    CHECK_POSITION(1, 5, hero, "hand");
    // A minute and a quarter of a second that nobody asks about.
    scene_api->set_time_scale(scene, 241);
    step();
    CHECK_EQ_FLOAT(0.75f, get_time(hero), 1e-4f);
    CHECK_POSITION(1 + 1.4142136f, 3 + 1.4142136f, hero, "hand");
    CHECK(skeletal_anim_api->motion_stop(scene, hero, nullptr, 0));
    CHECK_POSITION(3, 1, hero, "hand");
    CHECK(skeletal_anim_api->motion_stop(scene, hero, nullptr, 0));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(loops_a_motion) {
    compose();
    run_stepping(0.25f, check_looping);
}

TEST(a_looping_motion_moves_joints_along_its_keys_by_the_scenes_clock_alone_and_leaves_the_rest_pose_once_stopped) {
    CHECK_CHILD_PASSED(loops_a_motion);
}

static void check_holding(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(waving_joints, 3);
    const cog_entity hero = create_hero(skeleton);
    const cog_motion lift = create_motion(
        skeleton, &(cog_motion_track){"hips", COG_MOTION_TRACK_MOVE, false, 2, (const float[]){0, 0.5f},
                                      (const float[]){0, 1, 0, 0, 2, 0}}, 1);
    const cog_motion_track pose[] = {
        {"hips", COG_MOTION_TRACK_MOVE, false, 1, (const float[]){7}, (const float[]){4, 0, 0}},
        {"arm", COG_MOTION_TRACK_SCALE, false, 1, (const float[]){7}, (const float[]){3, 3, 3}},
    };
    CHECK(play(hero, lift, COG_MOTION_HOLD));
    step();
    CHECK_POSITION(0, 1.5f, hero, "hips");
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_FLOAT(0.5f, get_time(hero), 0);
    CHECK_POSITION(0, 2, hero, "hips");
    // Back from its end, however long it was held there, then held on the way.
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, -0.5f));
    CHECK_POSITION(0, 2, hero, "hips");
    step();
    CHECK_EQ_FLOAT(0.375f, get_time(hero), 1e-6f);
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 0));
    step();
    CHECK_POSITION(0, 1.75f, hero, "hips");
    // The next starts at speed 1, and what the one before moved is at rest again.
    CHECK(play(hero, lift, COG_MOTION_HOLD));
    step();
    CHECK_POSITION(0, 1.5f, hero, "hips");
    CHECK(play(hero, create_motion(skeleton, pose, 2), COG_MOTION_LOOP));
    step();
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    CHECK_POSITION(4 + 1 + 3 * 2, 0, hero, "hand");
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(holds_a_motion) {
    compose();
    run_stepping(0.25f, check_holding);
}

TEST(a_motion_that_holds_keeps_its_last_pose_and_goes_back_from_there_and_one_of_one_key_is_a_pose) {
    CHECK_CHILD_PASSED(holds_a_motion);
}

// ---- how exact it is

// An arm of 1.6 m in 8 joints, turned any way at each key, against the product of cog's own matrices.
static void check_exactness(void) {
    create_scene();
    enum { JOINT_COUNT = 8, KEY_COUNT = 40 };
    static char names[JOINT_COUNT][8];
    static cog_joint joints[JOINT_COUNT];
    static cog_quat turns[JOINT_COUNT][KEY_COUNT];
    static float times[KEY_COUNT];
    cog_motion_track tracks[JOINT_COUNT];
    cog_rng rng = core_api->rng_seed(11);
    for (int i = 0; i < KEY_COUNT; i++) times[i] = 0.25f * (float)i;
    for (int i = 0; i < JOINT_COUNT; i++) {
        snprintf(names[i], sizeof names[i], "%d", i);
        joints[i] = (cog_joint){names[i], i ? names[i - 1] : nullptr, {{0, 0.2f, 0}, unturned, unscaled}};
        for (int key = 0; key < KEY_COUNT; key++) {
            const cog_vec3 axis = {core_api->rng_float(&rng) - 0.5f, core_api->rng_float(&rng) - 0.5f,
                                   core_api->rng_float(&rng) - 0.5f};
            turns[i][key] = cog_quat_from_axis_angle(axis, 6 * core_api->rng_float(&rng));
        }
        tracks[i] = (cog_motion_track){names[i], COG_MOTION_TRACK_TURN, false, KEY_COUNT, times, &turns[i][0].x};
    }
    const cog_skeleton skeleton = create_skeleton(joints, JOINT_COUNT);
    const cog_entity hero = create_hero(skeleton);
    CHECK(play(hero, create_motion(skeleton, tracks, JOINT_COUNT), COG_MOTION_HOLD));
    float largest = 0;
    for (int key = 0; key < KEY_COUNT; key++) {
        cog_mat4 expected = cog_mat4_identity();
        for (int i = 0; i < JOINT_COUNT; i++)
            expected = cog_mat4_mul(expected, cog_mat4_trs(joints[i].rest.position, turns[i][key], unscaled));
        const cog_vec3 at = get_position(hero, names[JOINT_COUNT - 1]);
        largest = fmaxf(largest, hypotf(hypotf(at.x - expected.m[12], at.y - expected.m[13]), at.z - expected.m[14]));
        step();
    }
    CHECK_EQ_FLOAT(0, largest, 1e-4f);
}

TEST_CHILD(plays_exactly) {
    compose();
    run_stepping(0.25f, check_exactness);
}

TEST(a_figures_hand_is_within_a_tenth_of_a_millimetre_of_the_keys_as_given) {
    CHECK_CHILD_PASSED(plays_exactly);
}

// ---- by their ids

// Any "*.dance" holds the skeleton of the wave, and the wave.
static void load_dance(void *, cog_resource, const char *id, cog_bytes, cog_bytes, bool) {
    char sub_id[64];
    snprintf(sub_id, sizeof sub_id, "%s#skeleton", id);
    const cog_skeleton skeleton =
        skeletal_anim_api->skeleton_create(core_api->resource_id(sub_id), &(cog_skeleton_desc){waving_joints, 3});
    snprintf(sub_id, sizeof sub_id, "%s#wave", id);
    skeletal_anim_api->motion_create(core_api->resource_id(sub_id), &(cog_motion_desc){skeleton, waving_tracks, 2});
}

static const char *get_text(const char *path) {
    if (strcmp(path, "hero.prefab.json") != 0) return nullptr;
    return "[{\"entity\": 1, \"cog_skeleton\": {\"id\": \"hero.dance#skeleton\"},\n"
           "  \"cog_motion_state\": {\"motions\": [{\"motion\": \"hero.dance#wave\", \"end\": \"loop\"}]}}]";
}

static cog_entity find_only_hero(cog_world in) {
    const cog_component skeleton = skeletal_anim_api->skeleton_component();
    const cog_query query = ecs_api->query_create(in, &(cog_term){skeleton, COG_TERM_READONLY}, 1);
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    const cog_entity hero = count == 1 && chunks->count == 1 ? *cog_chunk_ids(chunks) : (cog_entity){};
    ecs_api->query_destroy(query);
    return hero;
}

static void check_files(void) {
    create_scene();
    mount_text_files(get_text);
    core_api->loader_register("*.dance", 0, load_dance, nullptr);
    const cog_prefab prefab = ecs_api->prefab_get("hero.prefab.json");
    while (ecs_api->prefab_get_state(prefab, false) == COG_RESOURCE_PENDING) step();
    while (core_api->get_resource_state("hero.dance") == COG_RESOURCE_PENDING) step();

    // Copies made at times no float holds, each from the start, which a loop does not take for its end.
    cog_entity hero;
    for (int i = 0; i < 8; i++) {
        step();
        const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
        CHECK(ecs_api->command_buffer_instantiate_prefab(
            buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1, .roots = &hero}));
        drain(world, buffer);
        CHECK_EQ_FLOAT(0, get_time(hero), 1e-5f);
        if (i < 7) destroy_entity(world, hero);
    }
    step();
    step();
    CHECK_EQ_FLOAT(0.2f, get_time(hero), 1e-4f);

    // Saved midway at another speed, and read into a scene whose clock is new.
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 2));
    step();
    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, nullptr);
    const cog_world saved_world = world;
    const cog_scene saved_scene = scene;
    const cog_entity saved_hero = hero;
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_json in = cog_json_open((cog_bytes){out.ptr, strlen(out.ptr)});
    const cog_world_recording read = cog_world_read_json(world, &in);
    CHECK_EQ_INT(COG_RESOURCE_READY, read.state);
    drain(world, read.buffer);
    core_api->free(out.ptr);
    hero = find_only_hero(world);
    CHECK_EQ_FLOAT(0.4f, get_time(hero), 1e-4f);
    CHECK(platform_api->test_step());
    scene_api->update(saved_scene);
    scene_api->update(scene);
    CHECK_EQ_FLOAT(0.6f, get_time(hero), 1e-4f);
    CHECK_EQ_FLOAT(skeletal_anim_api->motion_get_time(saved_scene, saved_hero, nullptr), get_time(hero), 1e-4f);
    const cog_vec3 hand = get_position(hero, "hand");
    CHECK(hand.x > 1 && hand.y > 4); // past the top, with the hips up
    scene_api->destroy(saved_scene);
    ecs_api->world_destroy(saved_world);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_from_files) {
    compose();
    cog_prefab_loader_register();
    run_stepping(0.1f, check_files);
}

TEST(a_prefabs_file_has_a_character_play_from_the_start_and_a_save_goes_on_from_where_it_was) {
    CHECK_CHILD_PASSED(plays_from_files);
}

static void check_late(void) {
    create_scene();
    core_api->loader_register("*.dance", 0, load_dance, nullptr);
    // A skeleton still to load: a motion made in code for it is there, and is played, before either is.
    const cog_skeleton skeleton = skeletal_anim_api->skeleton_get("late.dance#skeleton");
    const cog_entity hero = create_hero(skeleton);
    char joint[] = "hips";
    float times[] = {0, 100}, values[] = {0, 0, 0, 0, 100, 0};
    const cog_motion rise =
        create_motion(skeleton, &(cog_motion_track){joint, COG_MOTION_TRACK_MOVE, false, 2, times, values}, 1);
    const cog_motion tail =
        create_motion(skeleton, &(cog_motion_track){"tail", COG_MOTION_TRACK_MOVE, false, 2, times, values}, 1);
    CHECK(rise.id && tail.id);
    joint[0] = '?'; // its own copies
    times[1] = values[4] = 1;
    CHECK(play(hero, rise, COG_MOTION_LOOP));
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    step();
    while (get_time(hero) == 0) step();
    CHECK_EQ_FLOAT((float)scene_api->get_time(scene), get_time(hero), 1e-4f);
    CHECK_POSITION(0, get_time(hero), hero, "hips");
    char expected[96];
    snprintf(expected, sizeof expected, "motion 0x%016llx: its skeleton has no joint \"tail\"",
             (unsigned long long)tail.id);
    CHECK_EQ_STR(expected, logged);
    // Destroyed while it plays.
    logged[0] = '\0';
    skeletal_anim_api->motion_destroy(rise);
    CHECK_POSITION(0, 1, hero, "hips");
    step();
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_a_late_motion) {
    compose();
    run_stepping(0.25f, check_late);
}

TEST(a_motion_still_loading_joins_at_the_time_it_would_have_reached) {
    CHECK_CHILD_PASSED(plays_a_late_motion);
}

// ---- what is refused

static void check_refused(const char *expected, cog_skeleton skeleton, const cog_motion_track *tracks, uint32_t count) {
    CHECK(!create_motion(skeleton, tracks, count).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_motions) {
    compose();
    create_scene();
    const cog_skeleton skeleton = create_skeleton(waving_joints, 3);
    const float rising[] = {0, 1}, still[] = {1, 1}, values[] = {0, 0, 0, 1, 0, 0, 0, 1}, wrong[] = {0, 0, INFINITY};
    const cog_motion_track turn = {"arm", COG_MOTION_TRACK_TURN, false, 2, rising, values};
#define CREATE "skeletal_anim_api->motion_create: "
    check_refused(CREATE "desc->skeleton is 0", (cog_skeleton){}, &turn, 1);
    check_refused(CREATE "tracks[1] has no key", skeleton,
                  (const cog_motion_track[]){turn, {"hand", COG_MOTION_TRACK_TURN, false, 0, rising, values}}, 2);
    check_refused(CREATE "tracks[0] has times that do not rise", skeleton,
                  &(cog_motion_track){"arm", COG_MOTION_TRACK_TURN, false, 2, still, values}, 1);
    check_refused(CREATE "tracks[0] has a value that is not a finite number", skeleton,
                  &(cog_motion_track){"arm", COG_MOTION_TRACK_MOVE, false, 1, rising, wrong}, 1);
    check_refused(CREATE "two tracks of one kind are for joint \"arm\"", skeleton,
                  (const cog_motion_track[]){turn, {"arm", COG_MOTION_TRACK_MOVE, false, 1, rising, values}, turn}, 3);
#undef CREATE

    // What a refused play leaves is what played.
    const cog_entity hero = create_hero(skeleton);
    const cog_motion raised = create_motion(
        skeleton, &(cog_motion_track){"hips", COG_MOTION_TRACK_MOVE, false, 1, rising, (const float[]){0, 9, 0}}, 1);
    const cog_component transform = scene_api->transform_component();
    const cog_entity rock = entity_in(world, &transform, nullptr, 1);
    CHECK(play(hero, raised, COG_MOTION_HOLD));
    CHECK(!skeletal_anim_api->motion_play(scene, hero, "arm", raised, COG_MOTION_HOLD, 0));
    CHECK(!skeletal_anim_api->motion_play(scene, hero, nullptr, raised, COG_MOTION_HOLD, 0.5f));
    CHECK(!skeletal_anim_api->motion_stop(scene, hero, nullptr, 0.5f));
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, nullptr, NAN));
    const cog_motion gone = create_motion(skeleton, nullptr, 0);
    skeletal_anim_api->motion_destroy(gone);
    CHECK(!play(hero, gone, COG_MOTION_HOLD));
    CHECK_POSITION(0, 9, hero, "hips");
    CHECK(!play(rock, raised, COG_MOTION_HOLD));
    char expected[96];
    snprintf(expected, sizeof expected, "skeletal_anim_api->motion_play: entity %u has no skeleton", rock.index);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK(skeletal_anim_api->motion_stop(scene, hero, nullptr, 0));
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 2));
    snprintf(expected, sizeof expected, "skeletal_anim_api->motion_set_speed: nothing plays on entity %u", hero.index);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST(a_motion_whose_keys_make_no_sense_is_refused_and_a_play_that_is_refused_changes_nothing) {
    CHECK_CHILD_PASSED(refuses_motions);
}
