// Motions mixed by weights that keep step (architecture.md, Skeletal animation, What plays), on headless. A body of
// loose joints tells all of it: each motion lifts its own joint to 1 along +Y and slides it from 0 to 1 along +X, so
// the joint's y is what the motion weighs, and its x over that how far through its cycle it is. Each body is a child's,
// stepping a loop by quarters of a second, which floats hold exactly.

#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

enum { JOINT_COUNT = 9, WALK = 0, RUN = 1, STANCE = 2 };

static const char *const names[JOINT_COUNT] = {"0", "1", "2", "3", "4", "5", "6", "7", "8"};

static const char *const gait_ids[] = {"a.gait#motion/0", "a.gait#motion/1", "a.gait#motion/2"};
static const float gait_lengths[] = {2, 1, 0};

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

static cog_entity create_hero(void) {
    return create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, loose);
}

// A motion of the joint of that number, or a pose where seconds are 0.
static cog_motion create_slide(cog_resource res, int joint, float seconds) {
    const cog_motion_track track = {names[joint], COG_MOTION_TRACK_MOVE, false, seconds > 0 ? 2 : 1,
                                    (const float[]){0, seconds}, (const float[]){0, 1, 0, 1, 1, 0}};
    return skeletal_anim_api->motion_create(res, &(cog_motion_desc){loose, &track, 1});
}

static bool play_mix(cog_entity hero, const cog_motion *motions, const float *weights, uint32_t count,
                     float fade_seconds) {
    return skeletal_anim_api->motion_play_mix(scene, hero, nullptr, motions, weights, count, fade_seconds);
}

static bool set_weights(cog_entity hero, float walk, float run, float stance) {
    return skeletal_anim_api->motion_set_weights(scene, hero, nullptr, (const float[]){walk, run, stance}, 3);
}

static float get_time(cog_entity hero) {
    return skeletal_anim_api->motion_get_time(scene, hero, nullptr);
}

static cog_vec3 get_position(cog_entity hero, int joint) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, hero, names[joint], COG_JOINT_SPACE_PARENT, &place))
        place.position.x = place.position.y = NAN;
    return place.position;
}

// The joint's motion has that weight, and is that far through its cycle.
#define CHECK_MOTION(weight, way, hero, joint)                                                                         \
    do {                                                                                                               \
        const cog_vec3 at = get_position(hero, joint);                                                                 \
        CHECK_EQ_FLOAT(weight, at.y, 1e-4f);                                                                           \
        CHECK_EQ_FLOAT((weight) * (way), at.x, 1e-4f);                                                                 \
    } while (0)

static void check_step(void) {
    create_scene();
    cog_motion gaits[3];
    for (int i = 0; i < 3; i++) gaits[i] = create_slide(core_api->new_resource_id(), i, gait_lengths[i]);
    const cog_entity hero = create_hero();
    step();
    // The stance has no part in the length: 1.5 s.
    CHECK(play_mix(hero, gaits, (const float[]){1, 1, 2}, 3, 0.5f));
    CHECK_MOTION(0.25f, 0, hero, WALK);
    step();
    float way = 0.25f / 1.5f;
    CHECK_MOTION(0.25f, way, hero, WALK);
    CHECK_MOTION(0.25f, way, hero, RUN);
    CHECK_MOTION(0.5f, 0, hero, STANCE);
    CHECK_EQ_FLOAT(way * 2, get_time(hero), 1e-5f);

    // From a walk to a run, told at each update, through more than one cycle.
    for (int i = 0; i <= 8; i++) {
        const float run = (float)i / 8;
        CHECK(set_weights(hero, 1 - run, run, 0));
        CHECK_MOTION(1 - run, way, hero, WALK);
        CHECK_MOTION(run, way, hero, RUN);
        step();
        way = fmodf(way + 0.25f / (2 - run), 1);
    }
    // Standing, it keeps going between the two, and walks on from there.
    CHECK(set_weights(hero, 0, 0, 1));
    CHECK_MOTION(1, 0, hero, STANCE);
    step();
    way = fmodf(way + 0.25f / 1.5f, 1);
    CHECK(set_weights(hero, 1, 0, 0));
    CHECK_MOTION(1, way, hero, WALK);

    // The speed is the whole mix's.
    CHECK(set_weights(hero, 1, 1, 0));
    CHECK(skeletal_anim_api->motion_set_speed(scene, hero, nullptr, -0.5f));
    step();
    way = fmodf(way + 1 - 0.125f / 1.5f, 1);
    CHECK_MOTION(0.5f, way, hero, WALK);
    CHECK_MOTION(0.5f, way, hero, RUN);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(keeps_step) {
    compose();
    run_stepping(0.25f, check_step);
}

TEST(a_mix_goes_through_its_cycles_together_and_keeps_its_place_as_its_weights_change) {
    CHECK_CHILD_PASSED(keeps_step);
}

// ---- among others

static void check_room(void) {
    create_scene();
    cog_motion slides[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++)
        slides[i] = create_slide(core_api->new_resource_id(), i, i == 0 || i == 5 ? 2 : 1);
    const cog_entity hero = create_hero();
    CHECK(play_mix(hero, slides, (const float[]){1, 1, 1, 1}, 4, 0));
    step();
    CHECK(skeletal_anim_api->motion_play(scene, hero, nullptr, slides[4], COG_MOTION_LOOP, 1));
    step();
    const float way = 0.5f / 1.25f;
    CHECK_MOTION(0.75f / 4, way, hero, 0);
    CHECK_MOTION(0.75f / 4, way, hero, 3);

    // 9 in all, so one of the first mix goes, the slowest: the others keep their place, and go on in their own length.
    CHECK(play_mix(hero, &slides[5], (const float[]){4, 3, 2, 1}, 4, 1));
    CHECK_MOTION(0, 0, hero, 0);
    cog_vec3 at = get_position(hero, 1);
    CHECK_EQ_FLOAT(way, at.x / at.y, 1e-4f);
    step();
    at = get_position(hero, 3);
    CHECK_EQ_FLOAT(way + 0.25f, at.x / at.y, 1e-4f);
    // The new one's motions have their own weights, and their own step.
    const float new_way = 0.25f / 1.4f;
    CHECK_MOTION(0.25f * 0.4f, new_way, hero, 5);
    CHECK_MOTION(0.25f * 0.1f, new_way, hero, 8);
    CHECK_EQ_FLOAT(2 * new_way, get_time(hero), 1e-4f);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(makes_room) {
    compose();
    run_stepping(0.25f, check_room);
}

TEST(a_mix_takes_the_places_of_the_oldest_on_their_way_out_and_what_is_left_of_another_mix_keeps_step) {
    CHECK_CHILD_PASSED(makes_room);
}

// ---- by their ids

// "*.gait" has the loose body, and a walk, a run and a stance.
static void load_gaits(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    loose = create_body(core_api->resource_id("a.gait#skeleton"));
    for (int i = 0; i < 3; i++) create_slide(core_api->resource_id(gait_ids[i]), i, gait_lengths[i]);
}

static void check_save(void) {
    create_scene();
    core_api->loader_register("*.gait", 0, load_gaits, nullptr);
    loose = skeletal_anim_api->skeleton_get("a.gait#skeleton");
    cog_entity hero = create_hero();
    cog_motion gaits[3];
    for (int i = 0; i < 3; i++) gaits[i] = skeletal_anim_api->motion_get(gait_ids[i]);
    // Played before any of it is there, it is where it would have been.
    CHECK(play_mix(hero, gaits, (const float[]){1, 1, 0}, 2, 0));
    CHECK_EQ_FLOAT(0, get_time(hero), 0);
    step();
    while (core_api->get_resource_state("a.gait") == COG_RESOURCE_PENDING) step();
    float way = fmodf((float)scene_api->get_time(scene) / 1.5f, 1);
    CHECK_MOTION(0.5f, way, hero, WALK);
    CHECK_MOTION(0.5f, way, hero, RUN);

    CHECK(skeletal_anim_api->motion_play(scene, hero, nullptr, gaits[STANCE], COG_MOTION_HOLD, 1));
    step();
    const cog_world saved = world;
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = copy_by_save(world, saved);
    for (int i = 1; i <= 2; i++) {
        way = fmodf(way + 0.25f / 1.5f, 1);
        CHECK_MOTION((1 - 0.25f * (float)i) / 2, way, hero, WALK);
        CHECK_MOTION((1 - 0.25f * (float)i) / 2, way, hero, RUN);
        CHECK_MOTION(0.25f * (float)i, 0, hero, STANCE);
        step();
    }
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(saves_a_mix) {
    compose();
    run_stepping(0.25f, check_save);
}

TEST(a_save_holds_a_mix_that_fades_out_in_step) {
    CHECK_CHILD_PASSED(saves_a_mix);
}

// ---- what is refused

TEST_CHILD(refuses_mixes) {
    compose();
    create_scene();
    cog_motion gaits[5];
    for (int i = 0; i < 5; i++) gaits[i] = create_slide(core_api->new_resource_id(), i, 1);
    const cog_entity hero = create_hero();
    const float weights[] = {1, 1, 1, 1, 1}, below[] = {2, -1};
    CHECK(skeletal_anim_api->motion_play(scene, hero, nullptr, gaits[4], COG_MOTION_LOOP, 0));
#define CHECK_REFUSED(message, called)                                                                                 \
    do {                                                                                                               \
        CHECK(!(called));                                                                                              \
        CHECK_EQ_STR(message, core_api->get_last_error());                                                             \
    } while (0)
    CHECK_REFUSED("skeletal_anim_api->motion_play_mix: count is 5, and a mix has 1 to 4 motions",
                  play_mix(hero, gaits, weights, 5, 0));
    CHECK_REFUSED("skeletal_anim_api->motion_play_mix: weights[1] is -1, not a finite number of 0 or more",
                  play_mix(hero, gaits, below, 2, 0));
    CHECK_REFUSED("skeletal_anim_api->motion_play_mix: every weight is 0",
                  play_mix(hero, gaits, (const float[]){0, 0}, 2, 0));
    char expected[96];
    snprintf(expected, sizeof expected,
             "skeletal_anim_api->motion_set_weights: no mix of 3 motions plays on entity %u", hero.index);
    CHECK_REFUSED(expected, set_weights(hero, 1, 1, 1));
    CHECK_MOTION(1, 0, hero, 4);
    CHECK(play_mix(hero, gaits, weights, 2, 0));
    CHECK_REFUSED(expected, set_weights(hero, 3, 1, 1));
    CHECK_MOTION(0.5f, 0, hero, 0);
#undef CHECK_REFUSED
}

TEST(a_mix_of_too_many_motions_or_of_weights_that_make_no_shares_is_refused_and_changes_nothing) {
    CHECK_CHILD_PASSED(refuses_mixes);
}
