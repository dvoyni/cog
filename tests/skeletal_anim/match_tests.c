// Motions on another skeleton than their own (architecture.md, Skeletal animation, Motions), on headless, each body in
// a child as motion_tests.c's are: on a body of other proportions, on one of the same, asked for by many threads at
// once and mixed, and on one it does not fit. What a skin does there is in builtin/draw_tests.c.

#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static cog_world world;
static cog_scene scene;

// The lines logged that say something is not in another skeleton, or is wrong.
static char lines[4][512];
static uint32_t line_count;

static void keep_lines(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_INFO && strncmp(message, "skeletal_anim", 13) == 0 && line_count < 4)
        snprintf(lines[line_count++], sizeof lines[0], "%s", message);
}

static void create_scene(void) {
    core_api->on_log(keep_lines, nullptr);
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

// A character of skeleton that plays motion, {0} where it cannot.
static cog_entity create_player(cog_skeleton skeleton, cog_motion motion) {
    const cog_entity made = create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
    return skeletal_anim_api->motion_play(scene, made, nullptr, motion, COG_MOTION_HOLD, 0) ? made : (cog_entity){};
}

static cog_transform get_place(cog_entity character, const char *joint, cog_joint_space space) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, character, joint, space, &place)) place.position.x = NAN;
    return place;
}

#define CHECK_POSITION(expected_x, expected_y, character, joint)                                                       \
    do {                                                                                                               \
        const cog_vec3 at = get_place(character, joint, COG_JOINT_SPACE_CHARACTER).position;                           \
        CHECK_EQ_FLOAT(expected_x, at.x, 1e-5f);                                                                       \
        CHECK_EQ_FLOAT(expected_y, at.y, 1e-5f);                                                                       \
    } while (0)

// A dancer, whose forearm is bent at rest and who has a ribbon. The root is where the character stands.
static const cog_joint dancer[] = {
    {"root", nullptr, {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hips", "root", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{1, 1, 0}, {0, 0, 0, 1}, {2, 2, 2}}},
    {"forearm", "arm", {{0.5f, 0, 0}, QUARTER_TURN, {1, 1, 1}}},
    {"hand", "forearm", {{1, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"ribbon", "hand", {{1, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

// Half a second in: the root and the hips up, the arm turned up and longer by half, the forearm as at rest, the hand
// further out. The ribbon turns too.
static const float start[] = {0}, at_half[] = {0, 0.5f};
static const cog_motion_track dance[] = {
    {"root", COG_MOTION_TRACK_MOVE, false, 2, at_half, (const float[]){0, 0, 0, 0, 0.5f, 0}},
    {"hips", COG_MOTION_TRACK_MOVE, false, 2, at_half, (const float[]){0, 1, 0, 0, 1.25f, 0}},
    {"arm", COG_MOTION_TRACK_TURN, false, 2, at_half,
     (const float[]){0, 0, 0, 1, 0, 0, 0.70710678f, 0.70710678f}},
    {"arm", COG_MOTION_TRACK_SCALE, false, 1, start, (const float[]){3, 2, 2}},
    {"forearm", COG_MOTION_TRACK_TURN, false, 1, start, (const float[])QUARTER_TURN},
    {"hand", COG_MOTION_TRACK_MOVE, false, 2, at_half, (const float[]){1, 0, 0, 1.5f, 0, 0}},
    {"ribbon", COG_MOTION_TRACK_TURN, false, 1, start, (const float[])QUARTER_TURN},
};

static cog_motion create_dance(cog_skeleton skeleton) {
    return skeletal_anim_api->motion_create(core_api->new_resource_id(),
                                            &(cog_motion_desc){skeleton, dance, sizeof dance / sizeof *dance});
}

// ---- other proportions

// Twice as high, its forearm straight at rest and its joints in another order, with a hat and no ribbon.
static const cog_joint giant[] = {
    {"hand", "forearm", {{4, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hat", "hips", {{0, 3, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"root", nullptr, {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hips", "root", {{0, 2, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{2, 6, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"forearm", "arm", {{3, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

static void check_proportions(void) {
    create_scene();
    const cog_skeleton library = create_skeleton(dancer, 6), body = create_skeleton(giant, 6);
    const cog_entity hero = create_player(body, create_dance(library));
    // From the start the forearm is bent as the motion has it, and all else but the arm's scale is at rest.
    CHECK_POSITION(0, 2, hero, "hips");
    CHECK_POSITION(2 + 4.5f, 8 + 4, hero, "hand");
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    scene_api->update(scene);
    // The joints the two share, the hat left out, are 8 high at rest against 4 of the dancer's, so the root, which has
    // no place of its own to tell by, rises by twice as much. The hips do by the 2 of the one against the 1 of the
    // other.
    CHECK_POSITION(0, 1, hero, "root");
    CHECK_POSITION(0, 1 + 2 + 0.5f, hero, "hips");
    // The arm points up, and the forearm, half as long again by the arm's scale, to the left of it.
    CHECK_POSITION(2, 3.5f + 6, hero, "arm");
    CHECK_POSITION(2, 9.5f + 3 * 1.5f, hero, "forearm");
    CHECK_POSITION(2 - 4 * 1.5f, 14, hero, "hand");
    CHECK_POSITION(0, 3.5f + 3, hero, "hat");
    // On a part of the body, all above it at rest.
    CHECK(skeletal_anim_api->motion_stop(scene, hero, nullptr, 0));
    CHECK(skeletal_anim_api->motion_play(scene, hero, "forearm", create_dance(library), COG_MOTION_HOLD, 0));
    CHECK_POSITION(0, 2, hero, "hips");
    CHECK_POSITION(2 + 3, 8 + 4, hero, "hand");
    CHECK_EQ_UINT(1, line_count);
    char expected[256];
    snprintf(expected, sizeof expected,
             "skeletal_anim: 1 of the 6 joints of skeleton 0x%016llx are not in 0x%016llx, and stand at rest in the "
             "motions made for that one", (unsigned long long)body.id, (unsigned long long)library.id);
    CHECK_EQ_STR(expected, lines[0]);
}

TEST_CHILD(keeps_proportions) {
    compose();
    run_stepping(0.25f, check_proportions);
}

TEST(a_motion_on_a_body_of_other_proportions_turns_its_joints_as_made_and_leaves_its_limbs_their_lengths) {
    CHECK_CHILD_PASSED(keeps_proportions);
}

// ---- the same proportions, asked for on many threads

enum { CROWD_COUNT = 64 };

static cog_entity crowd[CROWD_COUNT];
static cog_transform crowd_hands[CROWD_COUNT];

static bool ask_for_hand(void *, uint32_t index) {
    crowd_hands[index] = get_place(crowd[index], "hand", COG_JOINT_SPACE_CHARACTER);
    return true;
}

static void check_same(void) {
    create_scene();
    const cog_skeleton library = create_skeleton(dancer, 6);
    cog_joint reversed[6];
    for (int i = 0; i < 6; i++) reversed[i] = dancer[5 - i];
    const cog_skeleton bodies[] = {create_skeleton(reversed, 6), create_skeleton(reversed, 6)};
    const cog_motion motion = create_dance(library);
    const cog_entity own = create_player(library, motion);
    for (int i = 0; i < CROWD_COUNT; i++) crowd[i] = create_player(bodies[i % 2], motion);
    CHECK(platform_api->test_step());
    scene_api->update(scene);
    core_api->job_wait(core_api->job_run(ask_for_hand, nullptr, CROWD_COUNT, COG_JOB_HIGH));
    const cog_transform hand = get_place(own, "hand", COG_JOINT_SPACE_CHARACTER);
    for (int i = 0; i < CROWD_COUNT; i++) CHECK(memcmp(&hand, &crowd_hands[i], sizeof hand) == 0);
    for (int i = 0; i < 6; i++) {
        const cog_transform expected = get_place(own, dancer[i].name, COG_JOINT_SPACE_PARENT);
        const cog_transform given = get_place(crowd[0], dancer[i].name, COG_JOINT_SPACE_PARENT);
        CHECK(memcmp(&expected, &given, sizeof given) == 0);
    }
    // Mixed, the two of the mix made for two skeletons.
    const cog_motion still = skeletal_anim_api->motion_create(
        core_api->new_resource_id(), &(cog_motion_desc){.skeleton = library, .tracks = &dance[4], .track_count = 1});
    const cog_motion own_mix[] = {motion, still}, other_mix[] = {create_dance(bodies[1]), still};
    const float weights[] = {3, 1};
    CHECK(skeletal_anim_api->motion_play_mix(scene, own, nullptr, own_mix, weights, 2, 0));
    CHECK(skeletal_anim_api->motion_play_mix(scene, crowd[0], nullptr, other_mix, weights, 2, 0));
    CHECK(platform_api->test_step());
    scene_api->update(scene);
    const cog_transform mixed = get_place(own, "hand", COG_JOINT_SPACE_CHARACTER);
    const cog_transform given = get_place(crowd[0], "hand", COG_JOINT_SPACE_CHARACTER);
    CHECK(memcmp(&mixed, &given, sizeof given) == 0 && memcmp(&mixed, &hand, sizeof hand) != 0);
    CHECK_EQ_UINT(0, line_count);
}

TEST_CHILD(plays_the_same) {
    compose();
    run_stepping(0.25f, check_same);
}

TEST(on_the_same_proportions_the_pose_is_the_motions_to_the_last_bit_whatever_the_joints_order_and_the_thread) {
    CHECK_CHILD_PASSED(plays_the_same);
}

// ---- no fit

static void check_unfit(void) {
    create_scene();
    const cog_skeleton library = create_skeleton(dancer, 6);
    const cog_skeleton lid = create_skeleton(&(cog_joint){"lid", nullptr, {{0, 5, 0}, {0, 0, 0, 1}, {1, 1, 1}}}, 1);
    const cog_skeleton body = create_skeleton(giant, 6);
    const cog_motion motion = create_dance(library);
    const cog_entity chest = create_player(lid, motion);
    CHECK_POSITION(0, 5, chest, "lid");
    CHECK_POSITION(0, 5, create_player(lid, motion), "lid");
    CHECK_EQ_UINT(1, line_count);
    char expected[256];
    snprintf(expected, sizeof expected,
             "skeletal_anim: skeletons 0x%016llx and 0x%016llx have no joint of one name, so no motion or skin made "
             "for the second fits the first", (unsigned long long)lid.id, (unsigned long long)library.id);
    CHECK_EQ_STR(expected, lines[0]);
    // With the skeleton it was made for gone, a motion fits no other.
    const cog_entity hero = create_player(body, motion);
    CHECK_POSITION(2 + 4.5f, 12, hero, "hand");
    skeletal_anim_api->skeleton_destroy(library);
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    scene_api->update(scene);
    CHECK_POSITION(2 + 3 + 4, 8, hero, "hand");
}

TEST_CHILD(fits_no_joint) {
    compose();
    run_stepping(0.25f, check_unfit);
}

TEST(a_motion_that_fits_a_body_in_no_joint_or_whose_skeleton_is_gone_leaves_it_at_rest) {
    CHECK_CHILD_PASSED(fits_no_joint);
}

// The folders of a downloaded pack, long as they come.
#define PACK "packs/Fantasy Characters [Standard]/Exports/glTF (Godot-Unreal)/Rigs/Animations/Medium/General and melee/"

static void load_rig(void *joints, cog_resource, const char *id, cog_bytes, cog_bytes, bool) {
    char skeleton_id[256];
    snprintf(skeleton_id, sizeof skeleton_id, "%s#skeleton/12", id);
    skeletal_anim_api->skeleton_create(core_api->resource_id(skeleton_id), &(cog_skeleton_desc){joints, 6});
}

static void check_long_ids(void) {
    create_scene();
    core_api->loader_register("*.dancer", 0, load_rig, (void *)dancer);
    core_api->loader_register("*.giant", 0, load_rig, (void *)giant);
    const cog_skeleton library = skeletal_anim_api->skeleton_get(PACK "moves.dancer#skeleton/12");
    const cog_skeleton body = skeletal_anim_api->skeleton_get(PACK "body.giant#skeleton/12");
    while (core_api->get_resource_state(PACK "moves.dancer") == COG_RESOURCE_PENDING ||
           core_api->get_resource_state(PACK "body.giant") == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK_POSITION(0, 2, create_player(body, create_dance(library)), "hips");
    CHECK_EQ_UINT(1, line_count);
    CHECK_EQ_STR("skeletal_anim: 1 of the 6 joints of skeleton \"" PACK "body.giant#skeleton/12\" are not in \"" PACK
                 "moves.dancer#skeleton/12\", and stand at rest in the motions made for that one", lines[0]);
}

TEST_CHILD(names_long_ids) {
    compose();
    run_stepping(0.25f, check_long_ids);
}

TEST(what_a_skeleton_lacks_is_told_by_the_whole_of_its_id) {
    CHECK_CHILD_PASSED(names_long_ids);
}
