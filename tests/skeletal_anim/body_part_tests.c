// Motions on parts of the body (architecture.md, Skeletal animation, What plays), on headless. A stance puts every
// joint of the body at one x in its parent's space, so a joint's x tells which stance it stands in, or how far it is
// between two. Each body is a child's, stepping a loop by quarters of a second, which floats hold exactly.

#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

enum { JOINT_COUNT = 9 };

// Not in the order they hang in, the arms' joints apart in it and a leg between them.
static const char *const joints[JOINT_COUNT][2] = {
    {"hand.l", "arm.l"}, {"hips", nullptr}, {"leg.l", "hips"}, {"spine", "hips"}, {"arm.r", "spine"},
    {"leg.r", "hips"},   {"head", "spine"}, {"hand.r", "arm.r"}, {"arm.l", "spine"},
};

static cog_world world;
static cog_scene scene;
static cog_skeleton body;

static cog_skeleton create_body(cog_resource res) {
    cog_joint made[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++)
        made[i] = (cog_joint){joints[i][0], joints[i][1], {{}, unturned, unscaled}};
    return skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){made, JOINT_COUNT});
}

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

static cog_entity create_hero(cog_skeleton skeleton) {
    return create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

// Has every joint at x for seconds, or is a pose where they are 0.
static cog_motion create_stance(cog_resource res, float x, float seconds) {
    cog_motion_track tracks[JOINT_COUNT];
    const float times[] = {0, seconds}, values[] = {x, 0, 0, x, 0, 0};
    for (int i = 0; i < JOINT_COUNT; i++)
        tracks[i] = (cog_motion_track){joints[i][0], COG_MOTION_TRACK_MOVE, false, seconds > 0 ? 2 : 1, times, values};
    return skeletal_anim_api->motion_create(res, &(cog_motion_desc){body, tracks, JOINT_COUNT});
}

static cog_motion make_stance(float x, float seconds) {
    return create_stance(core_api->new_resource_id(), x, seconds);
}

static bool play(cog_entity hero, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds) {
    return skeletal_anim_api->motion_play(scene, hero, body_part, motion, end, fade_seconds);
}

static float get_time(cog_entity hero, const char *body_part) {
    return skeletal_anim_api->motion_get_time(scene, hero, body_part);
}

static float get_x(cog_entity hero, const char *joint) {
    cog_transform place;
    return skeletal_anim_api->joint_get_transform(scene, hero, joint, COG_JOINT_SPACE_PARENT, &place)
               ? place.position.x
               : NAN;
}

#define CHECK_X(expected, hero, joint) CHECK_EQ_FLOAT(expected, get_x(hero, joint), 1e-5f)

// Where the legs, the spine with the head, the right arm and the left one are.
#define CHECK_BODY(legs, spine, right, left, hero)                                                                     \
    do {                                                                                                               \
        CHECK_X(legs, hero, "hips");                                                                                   \
        CHECK_X(legs, hero, "leg.l");                                                                                  \
        CHECK_X(legs, hero, "leg.r");                                                                                  \
        CHECK_X(spine, hero, "spine");                                                                                 \
        CHECK_X(spine, hero, "head");                                                                                  \
        CHECK_X(right, hero, "arm.r");                                                                                 \
        CHECK_X(right, hero, "hand.r");                                                                                \
        CHECK_X(left, hero, "arm.l");                                                                                  \
        CHECK_X(left, hero, "hand.l");                                                                                 \
    } while (0)

static void check_shot(void) {
    create_scene();
    body = create_body(core_api->new_resource_id());
    const cog_motion run = make_stance(1, 100), shot = make_stance(3, 1);
    const cog_entity hero = create_hero(body);
    CHECK(play(hero, nullptr, run, COG_MOTION_LOOP, 0));
    CHECK(play(hero, "spine", shot, COG_MOTION_GIVE_BACK, 0.5f));
    CHECK_BODY(1, 1, 1, 1, hero);
    step();
    CHECK_BODY(1, 2, 2, 2, hero);
    step();
    CHECK_BODY(1, 3, 3, 3, hero);
    step();
    CHECK_BODY(1, 2, 2, 2, hero);
    CHECK_EQ_FLOAT(0.75f, get_time(hero, "spine"), 0);
    step();
    CHECK_BODY(1, 1, 1, 1, hero);
    CHECK_EQ_FLOAT(0, get_time(hero, "spine"), 0);
    CHECK_EQ_FLOAT(1, get_time(hero, nullptr), 0);

    // An attack of the whole body on its top joint, one more cut short by a hit, and the run is there after both.
    CHECK(play(hero, "hips", shot, COG_MOTION_GIVE_BACK, 0));
    CHECK_BODY(3, 3, 3, 3, hero);
    CHECK(play(hero, "hips", make_stance(5, 0.5f), COG_MOTION_GIVE_BACK, 0.25f));
    CHECK_BODY(3, 3, 3, 3, hero);
    step();
    CHECK_BODY(5, 5, 5, 5, hero);
    step();
    CHECK_BODY(1, 1, 1, 1, hero);
}

TEST_CHILD(shoots_as_it_runs) {
    compose();
    run_stepping(0.25f, check_shot);
}

TEST(a_shot_from_the_spine_up_leaves_the_legs_running_and_gives_the_upper_body_back) {
    CHECK_CHILD_PASSED(shoots_as_it_runs);
}

static void check_parts(void) {
    create_scene();
    body = create_body(core_api->new_resource_id());
    const cog_entity hero = create_hero(body);
    // The deeper first, before what it lies in.
    CHECK(play(hero, "arm.r", make_stance(8, 10), COG_MOTION_LOOP, 0));
    CHECK_BODY(0, 0, 8, 0, hero);
    CHECK(play(hero, "spine", make_stance(4, 10), COG_MOTION_LOOP, 0));
    CHECK(play(hero, nullptr, make_stance(1, 10), COG_MOTION_LOOP, 0));
    CHECK_BODY(1, 4, 8, 4, hero);

    // A speed, a fade and a stop are of one part.
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, "spine", 2));
    CHECK(play(hero, "arm.r", make_stance(16, 10), COG_MOTION_LOOP, 0.5f));
    step();
    CHECK_EQ_FLOAT(0.25f, get_time(hero, nullptr), 0);
    CHECK_EQ_FLOAT(0.5f, get_time(hero, "spine"), 0);
    CHECK_EQ_FLOAT(0.25f, get_time(hero, "arm.r"), 0);
    CHECK_BODY(1, 4, 12, 4, hero);
    step();
    CHECK(skeletal_anim_api->motion_stop(scene, hero, "spine", 0.5f));
    CHECK(skeletal_anim_api->motion_stop(scene, hero, "arm.r", 0.5f));
    CHECK(skeletal_anim_api->motion_stop(scene, hero, "head", 0));
    step();
    CHECK_BODY(1, 2.5f, 9.25f, 2.5f, hero);
    // A motion that shows nothing, of a skeleton with no joint of the hero's, has the others of its own part alone fill
    // in for it.
    const cog_motion foreign = skeletal_anim_api->motion_create(
        core_api->new_resource_id(),
        &(cog_motion_desc){.skeleton = create_skeleton(&(cog_joint){"lid", nullptr, {{}, unturned, unscaled}}, 1)});
    CHECK(play(hero, "leg.l", foreign, COG_MOTION_LOOP, 0));
    step();
    CHECK_BODY(1, 1, 1, 1, hero);
    CHECK_EQ_FLOAT(0, get_time(hero, "arm.r"), 0);
    // The whole body leaves from below a part, which stays.
    CHECK(play(hero, "head", make_stance(6, 0), COG_MOTION_HOLD, 0));
    CHECK(skeletal_anim_api->motion_stop(scene, hero, nullptr, 0));
    CHECK_X(0, hero, "spine");
    CHECK_X(6, hero, "head");
}

TEST_CHILD(plays_on_parts) {
    compose();
    run_stepping(0.25f, check_parts);
}

TEST(each_part_has_its_own_motions_fade_and_speed_and_the_deeper_joints_shows_whichever_was_played_first) {
    CHECK_CHILD_PASSED(plays_on_parts);
}

// A mix on a part beside the whole body's: each has weights and a step of its own.
static void check_mixes(void) {
    create_scene();
    body = create_body(core_api->new_resource_id());
    const cog_entity hero = create_hero(body);
    const cog_motion legs[] = {make_stance(1, 2), make_stance(3, 4)}, arms[] = {make_stance(4, 1), make_stance(8, 1)};
    CHECK(skeletal_anim_api->motion_play_mix(scene, hero, nullptr, legs, (const float[]){1, 1}, 2, 0));
    CHECK(skeletal_anim_api->motion_play_mix(scene, hero, "spine", arms, (const float[]){1, 3}, 2, 0.5f));
    step();
    CHECK_BODY(2, 4.5f, 4.5f, 4.5f, hero);
    CHECK(skeletal_anim_api->motion_set_weights(scene, hero, "spine", (const float[]){1, 1}, 2));
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, "spine", 2));
    CHECK(!skeletal_anim_api->motion_set_weights(scene, hero, "arm.r", (const float[]){1, 1}, 2));
    step();
    CHECK_BODY(2, 6, 6, 6, hero);
    CHECK_EQ_FLOAT(0.75f, get_time(hero, "spine"), 1e-5f);
    CHECK_EQ_FLOAT(0.5f / 3 * 2, get_time(hero, nullptr), 1e-5f);
    CHECK(skeletal_anim_api->motion_stop(scene, hero, "spine", 0.5f));
    step();
    CHECK_BODY(2, 4, 4, 4, hero);
    step();
    CHECK_BODY(2, 2, 2, 2, hero);
}

TEST_CHILD(mixes_on_a_part) {
    compose();
    run_stepping(0.25f, check_mixes);
}

TEST(a_mix_on_a_part_has_weights_and_a_step_of_its_own_beside_the_whole_bodys) {
    CHECK_CHILD_PASSED(mixes_on_a_part);
}

// Eight doors held open, as in a level's file.
static void check_full(void) {
    create_scene();
    body = create_body(core_api->new_resource_id());
    const cog_entity hero = create_hero(body);
    const cog_motion open = make_stance(1, 0);
    for (int i = 0; i < COG_MOTION_MAX_PLAYING; i++) CHECK(play(hero, joints[i][0], open, COG_MOTION_HOLD, 0));
    const cog_component component = skeletal_anim_api->motion_state_component();
    const cog_motion_state before = *(const cog_motion_state *)ecs_api->entity_read(world, hero, component);
    CHECK_EQ_STR("", logged);
    CHECK(!play(hero, joints[8][0], open, COG_MOTION_HOLD, 1));
    char expected[128];
    snprintf(expected, sizeof expected,
             "skeletal_anim_api->motion_play: all 8 motions of entity %u are playing to stay, so no other plays",
             hero.index);
    CHECK_EQ_STR(expected, logged);
    CHECK(!skeletal_anim_api->motion_play_mix(scene, hero, nullptr, &open, &(float){1}, 1, 0));
    CHECK(memcmp(&before, ecs_api->entity_read(world, hero, component), sizeof before) == 0);
    // One of them told to leave makes the room.
    CHECK(skeletal_anim_api->motion_stop(scene, hero, joints[0][0], 1));
    CHECK(play(hero, joints[8][0], open, COG_MOTION_HOLD, 0));
    CHECK_X(1, hero, joints[8][0]);
}

TEST_CHILD(plays_a_ninth) {
    compose();
    run_stepping(0.25f, check_full);
}

TEST(a_ninth_motion_beside_eight_that_stay_on_eight_parts_is_refused_with_a_warning_and_changes_nothing) {
    CHECK_CHILD_PASSED(plays_a_ninth);
}

// "a.stance" has the body, and a stance at 1 and one at 3.
static void load_stances(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    body = create_body(core_api->resource_id("a.stance#skeleton"));
    create_stance(core_api->resource_id("a.stance#1"), 1, 0);
    create_stance(core_api->resource_id("a.stance#3"), 3, 0);
}

static void check_names(void) {
    create_scene();
    core_api->loader_register("*.stance", 0, load_stances, nullptr);
    cog_entity hero = create_hero(skeletal_anim_api->skeleton_get("a.stance#skeleton"));
    const cog_motion one = skeletal_anim_api->motion_get("a.stance#1");
    const cog_motion three = skeletal_anim_api->motion_get("a.stance#3");
    // Before the joints are known the calls go by the names, which are kept.
    char name[] = "spine";
    CHECK(play(hero, name, three, COG_MOTION_HOLD, 0));
    memset(name, 'x', sizeof name - 1);
    CHECK(play(hero, "tail", three, COG_MOTION_HOLD, 0));
    while (core_api->get_resource_state("a.stance") == COG_RESOURCE_PENDING) step();
    CHECK(play(hero, nullptr, one, COG_MOTION_HOLD, 0));
    CHECK(play(hero, "arm.l", one, COG_MOTION_HOLD, 1));
    step();
    CHECK_BODY(1, 3, 3, 2.5f, hero);

    // A save has the parts by their names, in the middle of a fade.
    const cog_world saved = world;
    create_scene();
    hero = copy_by_save(world, saved);
    CHECK_BODY(1, 3, 3, 2.5f, hero);
    step();
    CHECK_BODY(1, 3, 3, 2, hero);
    CHECK_EQ_STR("", logged);

    char expected[96];
    snprintf(expected, sizeof expected, "motion_play: the skeleton of entity %u has no joint \"tail\"", hero.index);
    CHECK(!play(hero, "tail", one, COG_MOTION_HOLD, 0));
    CHECK_EQ_STR(expected, core_api->get_last_error() + strlen("skeletal_anim_api->"));
    CHECK(!skeletal_anim_api->motion_stop(scene, hero, "tail", 0));
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, "tail", 2));
    CHECK_EQ_FLOAT(0, get_time(hero, "tail"), 0);
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, "head", 2));
    snprintf(expected, sizeof expected, "motion_set_speed: nothing plays on \"head\" of entity %u", hero.index);
    CHECK_EQ_STR(expected, core_api->get_last_error() + strlen("skeletal_anim_api->"));
    CHECK_BODY(1, 3, 3, 2, hero);
}

TEST_CHILD(names_parts) {
    compose();
    run_stepping(0.25f, check_names);
}

TEST(a_part_goes_by_its_joints_name_in_a_save_and_before_the_skeleton_is_loaded_and_one_it_has_not_is_refused) {
    CHECK_CHILD_PASSED(names_parts);
}
