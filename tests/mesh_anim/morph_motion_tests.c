// Motions that move morph targets (architecture.md, Morph targets, Weights that a motion moves), on headless, each test
// in a child stepping a loop by quarters of a second, which floats hold exactly: keys, on every mesh of a character
// that has the target and under the game's weight; motions one over another, faded, mixed and given back; a face
// played over a body, by COG_BODY_PART_MORPHS; a motion of another skeleton; and a character with no joints. What is
// refused is in motion_tests.c. All of a mesh's weights at once are in builtin/shown_weight_tests.c.

#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>

static cog_world world;
static cog_scene scene;
static cog_skeleton body;

static const float start[] = {0}, second[] = {0, 1};

// A body of a hip and a head, and in its scene a character of it, with meshes below.
static cog_entity create_hero(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    const cog_transform unmoved = {{}, unturned, unscaled};
    const cog_joint joints[] = {{"hips", nullptr, unmoved}, {"head", "hips", unmoved}};
    body = create_skeleton(joints, 2);
    return create_character(world, (cog_entity){}, unmoved, body);
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

// The mesh is READY, and the scene's clock at the loop's.
static cog_entity put_mesh_below(cog_entity parent, const cog_morph_target *targets, uint32_t count) {
    const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(), targets, count);
    do step();
    while (!scene_api->mesh_get_extra(mesh));
    return entity_in(world, (const cog_component[]){scene_api->node_component(), scene_api->mesh_component()},
                     (const void *const[]){&(cog_node){.parent = parent}, &mesh}, 2);
}

static cog_motion create_motion(cog_skeleton skeleton, const cog_motion_track *tracks, uint32_t count) {
    return mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, count});
}

// Holds target at weight for a second.
static cog_motion create_look(const char *target, float weight) {
    const cog_motion_track track = {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = second,
                                    .values = (const float[]){weight, weight}, .target = target};
    return create_motion(body, &track, 1);
}

static bool play(cog_entity hero, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds) {
    return mesh_anim_api->motion_play(scene, hero, body_part, motion, end, fade_seconds);
}

// NAN where none is told.
static float get(cog_entity entity, const char *target) {
    float weight;
    return mesh_anim_api->morph_get_weight(scene, entity, target, &weight) ? weight : NAN;
}

static float get_hips_x(cog_entity hero) {
    cog_transform hips;
    return mesh_anim_api->joint_get_transform(scene, hero, "hips", COG_JOINT_SPACE_CHARACTER, &hips)
               ? hips.position.x
               : NAN;
}

#define CHECK_WEIGHT(expected, entity, target) CHECK_EQ_FLOAT(expected, get(entity, target), 1e-5f)

// ---- keys, and the game's weight over them

static void check_keys(void) {
    const cog_entity hero = create_hero();
    const cog_entity head =
        put_mesh_below(hero, (const cog_morph_target[]){{"Jaw", .weight = 0.25f}, {"Blink"}, {"Frown"}}, 3);
    const cog_entity teeth = put_mesh_below(hero, &(cog_morph_target){"Jaw", .weight = 0.75f}, 1);
    const cog_motion_track tracks[] = {
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = second, .values = (const float[]){-1, 3},
         .target = "Jaw"},
        {.kind = COG_MOTION_TRACK_MORPH, .is_stepped = true, .key_count = 2, .times = second,
         .values = (const float[]){0.5f, 1}, .target = "Blink"},
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = start, .values = (const float[]){0.125f},
         .target = "Frown"},
        // A joint beside them, of a target's name, and a target that no mesh has.
        {"hips", COG_MOTION_TRACK_MOVE, false, 2, second, (const float[]){0, 0, 0, 4, 0, 0}},
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = start, .values = (const float[]){1},
         .target = "hips"},
    };
    CHECK(play(hero, nullptr, create_motion(body, tracks, 5), COG_MOTION_HOLD, 0));
    CHECK_WEIGHT(-1, head, "Jaw");
    step();
    CHECK_WEIGHT(0, head, "Jaw");
    CHECK_WEIGHT(0, teeth, "Jaw");
    CHECK_WEIGHT(0.5f, hero, "Blink");
    CHECK_WEIGHT(0.125f, hero, "Frown");
    CHECK_EQ_FLOAT(1, get_hips_x(hero), 1e-5f);

    // The game's, on one mesh and on them all, until it is let go.
    CHECK(mesh_anim_api->morph_set_weight(scene, teeth, "Jaw", 0));
    step();
    CHECK_WEIGHT(1, head, "Jaw");
    CHECK_WEIGHT(0, teeth, "Jaw");
    CHECK(mesh_anim_api->morph_clear_weight(scene, teeth, nullptr));
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Jaw", 0.5f));
    CHECK_WEIGHT(0.5f, teeth, "Jaw");
    CHECK_WEIGHT(0.5f, hero, "Blink");
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, "Jaw"));
    CHECK_WEIGHT(1, teeth, "Jaw");
    for (int i = 0; i < 3; i++) step();
    CHECK_WEIGHT(3, head, "Jaw");
    CHECK_WEIGHT(1, hero, "Blink");
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(moves_targets) {
    compose();
    run_stepping(0.25f, check_keys);
}

TEST(a_motion_moves_a_target_on_every_mesh_of_a_character_until_the_game_gives_it_a_weight) {
    CHECK_CHILD_PASSED(moves_targets);
}

// ---- one over another

static void check_layers(void) {
    const cog_entity hero = create_hero();
    put_mesh_below(hero, (const cog_morph_target[]){{"Jaw", .weight = 0.5f}, {"Blink"}}, 2);
    const cog_motion talk = create_look("Jaw", 1), shout = create_look("Jaw", 2), blink = create_look("Blink", 1);
    CHECK(play(hero, nullptr, talk, COG_MOTION_LOOP, 0));
    // A blink over the talk gives the head back, and leaves the mouth as it is.
    CHECK(play(hero, "head", blink, COG_MOTION_GIVE_BACK, 0.5f));
    step();
    CHECK_WEIGHT(1, hero, "Jaw");
    CHECK_WEIGHT(0.5f, hero, "Blink");
    step();
    CHECK_WEIGHT(1, hero, "Blink");
    step();
    CHECK_WEIGHT(0.5f, hero, "Blink");
    // The deeper of two body parts, though it was played first.
    CHECK(play(hero, "head", shout, COG_MOTION_LOOP, 0));
    CHECK(play(hero, "hips", create_look("Jaw", 8), COG_MOTION_LOOP, 0));
    CHECK_WEIGHT(2, hero, "Jaw");
    CHECK(mesh_anim_api->motion_stop(scene, hero, "head", 0));
    CHECK(mesh_anim_api->motion_stop(scene, hero, "hips", 0));

    // To a motion with no track for it, the mesh's own comes back, and a fade cut short goes on from there.
    CHECK(play(hero, nullptr, blink, COG_MOTION_LOOP, 1));
    step();
    step();
    CHECK_WEIGHT(0.75f, hero, "Jaw");
    CHECK_WEIGHT(0.5f, hero, "Blink");
    CHECK(play(hero, nullptr, shout, COG_MOTION_LOOP, 0.5f));
    CHECK_WEIGHT(0.75f, hero, "Jaw");
    CHECK_WEIGHT(0.5f, hero, "Blink");
    step();
    CHECK_WEIGHT(0.25f + 0.25f * 0.5f + 0.5f * 2, hero, "Jaw");
    CHECK_WEIGHT(0.25f, hero, "Blink");
}

TEST_CHILD(plays_targets_over) {
    compose();
    run_stepping(0.25f, check_layers);
}

TEST(a_target_shows_the_topmost_motion_that_moves_it_and_the_mesh_its_own_below_them_all) {
    CHECK_CHILD_PASSED(plays_targets_over);
}

// Two motions, of 2 seconds and of 1, that mix at 1.5, each going from 0 to 1 on a target of its own and from 0 to its
// length on one they share.
static void check_mix(void) {
    const cog_entity hero = create_hero();
    put_mesh_below(hero, (const cog_morph_target[]){{"Slow"}, {"Fast"}, {"Both"}}, 3);
    cog_motion motions[2];
    for (int i = 0; i < 2; i++) {
        const float times[] = {0, i ? 1 : 2};
        const cog_motion_track tracks[] = {
            {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = times, .values = second,
             .target = i ? "Fast" : "Slow"},
            {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = times, .values = times, .target = "Both"}};
        motions[i] = create_motion(body, tracks, 2);
    }
    CHECK(mesh_anim_api->motion_play_mix(scene, hero, nullptr, motions, (const float[]){1, 1}, 2, 0));
    for (int i = 0; i < 3; i++) step(); // half of the cycle
    CHECK_WEIGHT(0.25f, hero, "Slow");
    CHECK_WEIGHT(0.25f, hero, "Fast");
    CHECK_WEIGHT(0.75f, hero, "Both");
}

TEST_CHILD(mixes_targets) {
    compose();
    run_stepping(0.25f, check_mix);
}

TEST(motions_of_a_mix_move_targets_in_step) {
    CHECK_CHILD_PASSED(mixes_targets);
}

// ---- a face over a body

// Moves joint by x within a second, and Jaw from one weight to another.
static cog_motion create_speech(cog_resource res, cog_skeleton skeleton, const char *joint, float x, float from,
                                float to) {
    const float places[] = {0, 0, 0, x, 0, 0}, weights[] = {from, to};
    const cog_motion_track tracks[] = {{joint, COG_MOTION_TRACK_MOVE, false, 2, second, places},
                                       {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = second,
                                        .values = weights, .target = "Jaw"}};
    return mesh_anim_api->motion_create(res, &(cog_motion_desc){skeleton, tracks, 2});
}

static void check_face(void) {
    const cog_entity hero = create_hero();
    put_mesh_below(hero, &(cog_morph_target){"Jaw"}, 1);
    const cog_skeleton lid = create_skeleton(&(cog_joint){"lid", nullptr, {{}, unturned, unscaled}}, 1);
    const cog_motion walk = create_speech(core_api->new_resource_id(), body, "hips", 4, 0, 1);
    const cog_motion talk = create_speech(core_api->new_resource_id(), body, "hips", 100, 4, 8);
    const cog_motion shout = create_speech(core_api->new_resource_id(), lid, "lid", 100, 4, 8);
    // Over the deepest joint's though it was played first, faded in and given back at its end.
    CHECK(play(hero, COG_BODY_PART_MORPHS, talk, COG_MOTION_GIVE_BACK, 0.5f));
    CHECK(play(hero, nullptr, walk, COG_MOTION_HOLD, 0));
    CHECK(play(hero, "head", create_look("Jaw", 2), COG_MOTION_LOOP, 0));
    CHECK_WEIGHT(2, hero, "Jaw");
    step();
    CHECK_WEIGHT(0.5f * 5 + 0.5f * 2, hero, "Jaw");
    CHECK_EQ_FLOAT(1, get_hips_x(hero), 1e-5f);
    step();
    CHECK_WEIGHT(6, hero, "Jaw");
    CHECK_EQ_FLOAT(2, get_hips_x(hero), 1e-5f);
    step();
    CHECK_WEIGHT(0.5f * 7 + 0.5f * 2, hero, "Jaw");
    step();
    CHECK_WEIGHT(2, hero, "Jaw");
    CHECK_EQ_FLOAT(4, get_hips_x(hero), 1e-5f);

    // One of a skeleton with none of its joints, at a speed of its own, and stopped over what the whole body's gives.
    CHECK(play(hero, COG_BODY_PART_MORPHS, shout, COG_MOTION_LOOP, 0));
    CHECK(mesh_anim_api->motion_set_speed(scene, hero, COG_BODY_PART_MORPHS, 0.5f));
    CHECK(mesh_anim_api->motion_stop(scene, hero, "head", 0));
    step();
    CHECK_WEIGHT(4.5f, hero, "Jaw");
    CHECK_EQ_FLOAT(0.125f, mesh_anim_api->motion_get_time(scene, hero, COG_BODY_PART_MORPHS), 0);
    CHECK_EQ_FLOAT(1, mesh_anim_api->motion_get_time(scene, hero, nullptr), 0);
    CHECK_EQ_FLOAT(4, get_hips_x(hero), 1e-5f);
    CHECK(mesh_anim_api->motion_stop(scene, hero, COG_BODY_PART_MORPHS, 0.5f));
    step();
    CHECK_WEIGHT(0.5f * 5 + 0.5f * 1, hero, "Jaw");
    CHECK_EQ_STR("", logged);

    // 4 there and 4 on the whole body leave no place for a ninth.
    const float shares[] = {1, 1, 1, 1};
    CHECK(mesh_anim_api->motion_play_mix(scene, hero, nullptr, (const cog_motion[]){walk, walk, walk, walk}, shares, 4,
                                         0));
    CHECK(mesh_anim_api->motion_play_mix(scene, hero, COG_BODY_PART_MORPHS,
                                         (const cog_motion[]){talk, talk, talk, talk}, shares, 4, 0));
    CHECK(!play(hero, "head", walk, COG_MOTION_LOOP, 0));
    CHECK(strstr(logged, "all 8 motions"));
    CHECK_WEIGHT(4, hero, "Jaw");
}

TEST_CHILD(plays_a_face) {
    compose();
    run_stepping(0.25f, check_face);
}

TEST(a_face_plays_over_all_of_a_body_and_moves_none_of_its_joints) {
    CHECK_CHILD_PASSED(plays_a_face);
}

// A save holds what has an id.
static void load_speech(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    const cog_joint hips = {"hips", nullptr, {{}, unturned, unscaled}};
    const cog_skeleton skeleton =
        mesh_anim_api->skeleton_create(core_api->resource_id("a.speech#skeleton"), &(cog_skeleton_desc){&hips, 1});
    create_speech(core_api->resource_id("a.speech#motion"), skeleton, "hips", 100, 4, 8);
}

static void check_saved_face(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    core_api->loader_register("*.speech", 0, load_speech, nullptr);
    cog_entity hero = create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled},
                                       mesh_anim_api->skeleton_get("a.speech#skeleton"));
    const cog_motion talk = mesh_anim_api->motion_get("a.speech#motion");
    while (core_api->get_resource_state("a.speech") == COG_RESOURCE_PENDING) step();
    CHECK(play(hero, COG_BODY_PART_MORPHS, talk, COG_MOTION_LOOP, 0.5f));
    step();
    CHECK_WEIGHT(0.5f * 5, hero, "Jaw");
    const cog_world saved = world;
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hero = copy_by_save(world, saved);
    CHECK_WEIGHT(0.5f * 5, hero, "Jaw");
    step();
    CHECK_WEIGHT(6, hero, "Jaw");
    CHECK_EQ_FLOAT(0, get_hips_x(hero), 0);
}

TEST_CHILD(saves_a_face) {
    compose();
    run_stepping(0.25f, check_saved_face);
}

TEST(a_save_in_mid_speech_goes_on_talking) {
    CHECK_CHILD_PASSED(saves_a_face);
}

// ---- of another file

static void load_other(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {
    mesh_anim_api->skeleton_create(core_api->resource_id("a.other#skeleton"),
                                   &(cog_skeleton_desc){&(cog_joint){"lid", nullptr, {{}, unturned, unscaled}}, 1});
}

// Made while its skeleton, which has no joint of the hero's, still loads.
static void check_foreign(void) {
    const cog_entity hero = create_hero();
    const cog_entity face = put_mesh_below(hero, (const cog_morph_target[]){{"Jaw"}, {"Blink"}}, 2);
    core_api->loader_register("*.other", 0, load_other, nullptr);
    const cog_skeleton other = mesh_anim_api->skeleton_get("a.other#skeleton");
    char name[] = "Jaw";
    const cog_motion_track tracks[] = {
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = start, .values = (const float[]){1.5f},
         .target = name},
        {"lid", COG_MOTION_TRACK_MOVE, false, 1, start, (const float[]){1, 0, 0}},
    };
    const cog_motion talk = create_motion(other, tracks, 1), lifted = create_motion(other, tracks, 2);
    name[0] = '?'; // its own copy
    CHECK(play(hero, nullptr, talk, COG_MOTION_LOOP, 0));
    CHECK_WEIGHT(0, face, "Jaw");
    while (core_api->get_resource_state("a.other") == COG_RESOURCE_PENDING) step();
    step();
    CHECK_WEIGHT(1.5f, face, "Jaw");
    CHECK_WEIGHT(0, face, "Blink");
    CHECK_EQ_STR("", logged);
    // One that moves a joint too has to fit in one.
    CHECK(play(hero, nullptr, lifted, COG_MOTION_LOOP, 0));
    CHECK_WEIGHT(0, face, "Jaw");
    CHECK(strstr(logged, "have no joint of one name"));
}

// A character with no joints, a flag, below one with some.
static void check_flag(void) {
    const cog_entity hero = create_hero();
    const cog_skeleton cloth = create_skeleton(nullptr, 0);
    CHECK(cloth.id);
    const cog_entity flag = create_character(world, hero, (cog_transform){{}, unturned, unscaled}, cloth);
    const cog_entity mesh = put_mesh_below(flag, &(cog_morph_target){"Wave", .weight = 0.25f}, 1);
    const cog_motion_track wave = {.kind = COG_MOTION_TRACK_MORPH, .key_count = 2, .times = second, .values = second,
                                   .target = "Wave"};
    CHECK(play(flag, nullptr, create_motion(cloth, &wave, 1), COG_MOTION_HOLD, 0.5f));
    step();
    CHECK_WEIGHT(0.5f * 0.25f + 0.5f * 0.25f, mesh, "Wave");
    step();
    CHECK_WEIGHT(0.5f, mesh, "Wave");
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Wave", 8));
    CHECK_WEIGHT(0.5f, mesh, "Wave");
    // One with no track fits a body, and one that moves joints alone does not fit the flag.
    CHECK(play(hero, nullptr, create_motion(cloth, nullptr, 0), COG_MOTION_LOOP, 0));
    CHECK_EQ_FLOAT(0, get_hips_x(hero), 0);
    CHECK_EQ_STR("", logged);
    CHECK(play(flag, nullptr, create_foreign_motion(), COG_MOTION_LOOP, 0));
    CHECK_WEIGHT(0.25f, mesh, "Wave");
    CHECK(strstr(logged, "have no joint of one name"));
}

TEST_CHILD(plays_a_flag) {
    compose();
    run_stepping(0.25f, check_flag);
}

TEST(a_character_with_no_joints_plays_what_moves_targets_and_ends_the_search_for_the_games_weights) {
    CHECK_CHILD_PASSED(plays_a_flag);
}

TEST_CHILD(moves_targets_of_another) {
    compose();
    run_stepping(0.25f, check_foreign);
}

TEST(a_motion_of_targets_alone_fits_a_character_that_shares_no_joint_with_its_own) {
    CHECK_CHILD_PASSED(moves_targets_of_another);
}
