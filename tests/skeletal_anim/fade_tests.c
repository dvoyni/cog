// Motions faded from one to the next, and one that gives the body back (architecture.md, Skeletal animation, What
// plays), on headless. A body of loose joints tells the weights: each pose moves its own joint 1 along +X, so the
// joint's x is what the pose weighs. Each body is a child's, stepping a loop by quarters of a second, which floats hold
// exactly.

#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

enum { JOINT_COUNT = 9 };

static const char *const names[JOINT_COUNT] = {"0", "1", "2", "3", "4", "5", "6", "7", "8"};

static const char *const push_ids[] = {"a.push#motion/0", "a.push#motion/1", "a.push#motion/2"};

static cog_world world;
static cog_scene scene;
static cog_skeleton loose;

static cog_skeleton create_body(cog_resource res) {
    cog_joint joints[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++) joints[i] = (cog_joint){names[i], nullptr, {{}, unturned, unscaled}};
    return skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){joints, JOINT_COUNT});
}

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    loose = create_body(core_api->new_resource_id());
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

static cog_entity create_hero(cog_skeleton skeleton) {
    return create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
}

// Moves the joint of that number for seconds, or is a pose where they are 0.
static cog_motion create_push(cog_resource res, int joint, float seconds) {
    const cog_motion_track track = {names[joint], COG_MOTION_TRACK_MOVE, false, seconds > 0 ? 2 : 1,
                                    (const float[]){0, seconds}, (const float[]){1, 0, 0, 1, 0, 0}};
    return skeletal_anim_api->motion_create(res, &(cog_motion_desc){loose, &track, 1});
}

static bool play(cog_entity hero, cog_motion motion, cog_motion_end end, float fade_seconds) {
    return skeletal_anim_api->motion_play(scene, hero, nullptr, motion, end, fade_seconds);
}

static bool stop(cog_entity hero, float fade_seconds) {
    return skeletal_anim_api->motion_stop(scene, hero, nullptr, fade_seconds);
}

static float get_time(cog_entity hero) {
    return skeletal_anim_api->motion_get_time(scene, hero, nullptr);
}

static cog_transform get_place(cog_entity hero, int joint) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, hero, names[joint], COG_JOINT_SPACE_PARENT, &place))
        place.position.x = NAN;
    return place;
}

#define CHECK_WEIGHT(expected, hero, joint) CHECK_EQ_FLOAT(expected, get_place(hero, joint).position.x, 1e-5f)

#define CHECK_WEIGHTS(first, second, third, hero)                                                                      \
    do {                                                                                                               \
        CHECK_WEIGHT(first, hero, 0);                                                                                  \
        CHECK_WEIGHT(second, hero, 1);                                                                                 \
        CHECK_WEIGHT(third, hero, 2);                                                                                  \
    } while (0)

static void check_fades(void) {
    create_scene();
    cog_motion pushes[3];
    for (int i = 0; i < 3; i++) pushes[i] = create_push(core_api->new_resource_id(), i, 0);
    const cog_entity hero = create_hero(loose);
    step();
    CHECK(play(hero, pushes[0], COG_MOTION_HOLD, 1));
    CHECK_WEIGHTS(1, 0, 0, hero);
    step();
    CHECK(play(hero, pushes[1], COG_MOTION_HOLD, 1));
    CHECK_WEIGHTS(1, 0, 0, hero);
    step();
    CHECK_WEIGHTS(0.75f, 0.25f, 0, hero);
    // Cut short: all fall from what they weighed, together as far as the third rises.
    CHECK(play(hero, pushes[2], COG_MOTION_HOLD, 0.5f));
    CHECK_WEIGHTS(0.75f, 0.25f, 0, hero);
    step();
    CHECK_WEIGHTS(0.375f, 0.125f, 0.5f, hero);
    step();
    CHECK_WEIGHTS(0, 0, 1, hero);

    // To the rest pose, told once or at each update, and a motion played on the way there rises from it.
    CHECK(stop(hero, 1));
    CHECK_WEIGHTS(0, 0, 1, hero);
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 2));
    step();
    CHECK(stop(hero, 1));
    step();
    CHECK(stop(hero, 1));
    CHECK_WEIGHTS(0, 0, 0.5f, hero);
    CHECK(play(hero, pushes[0], COG_MOTION_HOLD, 0.5f));
    CHECK_WEIGHTS(0, 0, 0.5f, hero);
    step();
    CHECK_WEIGHTS(0.5f, 0, 0.25f, hero);
    CHECK(stop(hero, 0.25f));
    step();
    CHECK_WEIGHTS(0, 0, 0, hero);
    // Once nothing is left it is from nothing again.
    CHECK(play(hero, pushes[1], COG_MOTION_HOLD, 1));
    CHECK_WEIGHTS(0, 1, 0, hero);
    // A motion that shows nothing, one of a skeleton with no joint of the hero's here, has the others fill in for it.
    const cog_joint other = {"lid", nullptr, {{}, unturned, unscaled}};
    const cog_motion foreign = skeletal_anim_api->motion_create(
        core_api->new_resource_id(), &(cog_motion_desc){.skeleton = create_skeleton(&other, 1)});
    CHECK(play(hero, foreign, COG_MOTION_HOLD, 1));
    step();
    CHECK_WEIGHTS(0, 1, 0, hero);
}

TEST_CHILD(fades_motions) {
    compose();
    run_stepping(0.25f, check_fades);
}

TEST(a_motion_fades_into_the_next_and_to_rest_and_one_cut_short_goes_on_from_what_it_weighed) {
    CHECK_CHILD_PASSED(fades_motions);
}

// A turn by a sixth one way, and one by a sixth the other way whose numbers have the other sign, meet halfway, at rest,
// and what hangs below is mixed in the joint's own space, so an arm keeps its length.
static void check_turns(void) {
    create_scene();
    const cog_joint joints[] = {{"0", nullptr, {{}, unturned, unscaled}},
                                {"1", "0", {{2, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}}};
    const cog_skeleton arm = create_skeleton(joints, 2);
    cog_motion turns[2];
    for (int i = 0; i < 2; i++) {
        const float sign = i ? -1 : 1;
        const float turn[] = {0, 0, 0.5f, sign * 0.8660254f};
        turns[i] = skeletal_anim_api->motion_create(
            core_api->new_resource_id(),
            &(cog_motion_desc){arm, &(cog_motion_track){"0", COG_MOTION_TRACK_TURN, false, 1, &(float){0}, turn}, 1});
    }
    const cog_entity hero = create_hero(arm);
    CHECK(play(hero, turns[0], COG_MOTION_LOOP, 0));
    CHECK(play(hero, turns[1], COG_MOTION_LOOP, 0.5f));
    step();
    cog_transform hand;
    CHECK(skeletal_anim_api->joint_get_transform(scene, hero, "1", COG_JOINT_SPACE_CHARACTER, &hand));
    CHECK(is_same_place((cog_transform){{2, 0, 0}, unturned, unscaled}, hand));
}

TEST_CHILD(fades_turns) {
    compose();
    run_stepping(0.25f, check_turns);
}

TEST(joints_are_mixed_in_their_parents_space_the_shorter_way_round) {
    CHECK_CHILD_PASSED(fades_turns);
}

static void check_giving_back(void) {
    create_scene();
    const cog_motion walk = create_push(core_api->new_resource_id(), 0, 0);
    const cog_motion hit = create_push(core_api->new_resource_id(), 1, 2);
    const cog_entity hero = create_hero(loose);
    CHECK(play(hero, walk, COG_MOTION_LOOP, 0));
    CHECK(play(hero, hit, COG_MOTION_GIVE_BACK, 0.5f));
    step();
    CHECK_WEIGHTS(0.5f, 0.5f, 0, hero);
    for (int i = 0; i < 5; i++) step();
    CHECK_WEIGHTS(0, 1, 0, hero); // 0.5 s before its end
    step();
    CHECK_WEIGHTS(0, 0.5f, 0, hero);
    // Faster or slower on its way out, and held there, it does not jump, and still ends with the motion.
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 0));
    step();
    CHECK_WEIGHTS(0, 0.5f, 0, hero);
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 0.5f));
    CHECK_WEIGHTS(0, 0.5f, 0, hero);
    step();
    CHECK_WEIGHTS(0, 0.25f, 0, hero);
    CHECK(get_time(hero) > 1.8f);
    step();
    CHECK_WEIGHTS(0, 0, 0, hero);
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    CHECK(!skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 1));

    // From nothing it is there at once, and leaves over its fade all the same, on the scene's clock at any speed.
    CHECK(play(hero, hit, COG_MOTION_GIVE_BACK, 0.5f));
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, 2));
    CHECK_WEIGHTS(0, 1, 0, hero);
    step();
    step();
    CHECK_WEIGHTS(0, 1, 0, hero);
    step();
    CHECK_WEIGHTS(0, 0.5f, 0, hero);
    // Cut short meanwhile, it goes on from there.
    CHECK(play(hero, walk, COG_MOTION_LOOP, 0.5f));
    CHECK_WEIGHTS(0, 0.5f, 0, hero);
    step();
    CHECK_WEIGHTS(0.5f, 0.25f, 0, hero);
}

TEST_CHILD(gives_back) {
    compose();
    run_stepping(0.25f, check_giving_back);
}

TEST(a_motion_that_gives_the_body_back_fades_out_so_that_it_ends_with_the_motion) {
    CHECK_CHILD_PASSED(gives_back);
}

static void check_many(void) {
    create_scene();
    const cog_entity hero = create_hero(loose);
    for (int i = 0; i < JOINT_COUNT; i++) {
        // Of 8 the first is still there, and the ninth takes its place.
        if (i == JOINT_COUNT - 1) CHECK(get_place(hero, 0).position.x > 0.1f);
        CHECK(play(hero, create_push(core_api->new_resource_id(), i, 0), COG_MOTION_HOLD, 1));
        if (i < JOINT_COUNT - 1) step();
    }
    CHECK_WEIGHT(0, hero, 0);
    CHECK(get_place(hero, 1).position.x > 0.01f);
    CHECK(stop(hero, 0));

    // The same motion anew beside its old self: two times into it at once.
    const cog_motion_track rise = {names[0], COG_MOTION_TRACK_MOVE, false, 2, (const float[]){0, 10},
                                   (const float[]){0, 0, 0, 10, 0, 0}};
    const cog_motion motion =
        skeletal_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){loose, &rise, 1});
    CHECK(play(hero, motion, COG_MOTION_LOOP, 0));
    for (int i = 0; i < 4; i++) step();
    CHECK(play(hero, motion, COG_MOTION_LOOP, 1));
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    CHECK_WEIGHT(1, hero, 0);
    step();
    CHECK_EQ_FLOAT(0.25f, get_time(hero), 0);
    CHECK_WEIGHT(0.75f * 1.25f + 0.25f * 0.25f, hero, 0);
}

TEST_CHILD(plays_many) {
    compose();
    run_stepping(0.25f, check_many);
}

TEST(a_ninth_motion_takes_the_place_of_the_oldest_on_its_way_out_and_one_played_again_starts_beside_itself) {
    CHECK_CHILD_PASSED(plays_many);
}

// A save holds what has an id: "*.push" has the loose body, and a pose for each of the first joints.
static void load_pushes(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    loose = create_body(core_api->resource_id("a.push#skeleton"));
    for (int i = 0; i < 3; i++) create_push(core_api->resource_id(push_ids[i]), i, 0);
}

static void check_save(void) {
    create_scene();
    core_api->loader_register("*.push", 0, load_pushes, nullptr);
    cog_entity hero = create_hero(skeletal_anim_api->skeleton_get("a.push#skeleton"));
    while (core_api->get_resource_state("a.push") == COG_RESOURCE_PENDING) step();
    for (int i = 0; i < 3; i++) {
        CHECK(play(hero, skeletal_anim_api->motion_get(push_ids[i]), COG_MOTION_HOLD, 1));
        step();
    }
    CHECK_WEIGHTS(0.5625f, 0.1875f, 0.25f, hero);
    const cog_world saved = world;
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = copy_by_save(world, saved);
    CHECK_WEIGHTS(0.5625f, 0.1875f, 0.25f, hero);
    step();
    CHECK_WEIGHTS(0.375f, 0.125f, 0.5f, hero);
}

TEST_CHILD(saves_a_fade) {
    compose();
    run_stepping(0.25f, check_save);
}

TEST(a_save_in_mid_fade_goes_on_fading) {
    CHECK_CHILD_PASSED(saves_a_fade);
}
