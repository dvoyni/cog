// What skeletal animation keeps in memory (architecture.md, Skeletal animation, Motions and When a pose is made), read
// through its private header: a pose worked out once for a moment and let go of once its character is gone, no key of a
// motion's that tells nothing, and skeletons matched, and motions' boxes and growths, only while what they are of is
// there.

#include "allocations.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

static const cog_joint tall_joints[] = {{"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
                                        {"spine", "hips", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
                                        {"neck", "spine", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
                                        {"head", "neck", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
                                        {"hat", "head", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}}};

static const cog_transform still = {{}, {0, 0, 0, 1}, {1, 1, 1}};

// The hips rise to height in a second.
static cog_motion create_rise_to(cog_skeleton skeleton, float height) {
    const cog_motion_track track = {"hips", COG_MOTION_TRACK_MOVE, false, 2, (const float[]){0, 1},
                                    (const float[]){0, 1, 0, 0, height, 0}};
    return mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &track, 1});
}

// The hips rise by 1 a second for a second.
static cog_motion create_rise(cog_skeleton skeleton) {
    return create_rise_to(skeleton, 2);
}

static float get_height(cog_scene scene, cog_entity hero, const char *joint) {
    cog_transform place;
    const bool is_there =
        mesh_anim_api->joint_get_transform(scene, hero, joint, COG_JOINT_SPACE_CHARACTER, &place);
    return is_there ? place.position.y : NAN;
}

// Spoils what is kept of hero's hips, which a pose worked out again does not show.
static void spoil_pose(cog_world world, cog_entity hero, uint32_t joint_count) {
    mesh_anim_get_kept_pose(world, hero, joint_count)->matrices[0].rows[1][3] = -7;
}

static void step(cog_scene scene) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

static void check_kept(void) {
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_skeleton skeleton = create_skeleton(tall_joints, 2);
    const cog_entity hero = create_character(world, (cog_entity){}, still, skeleton);
    const cog_motion rise = create_rise(skeleton);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, rise, COG_MOTION_HOLD, 0));
    CHECK_EQ_FLOAT(2, get_height(scene, hero, "spine"), 1e-6f);
    spoil_pose(world, hero, 2);
    CHECK_EQ_FLOAT(-7, get_height(scene, hero, "hips"), 0);
    step(scene);
    CHECK_EQ_FLOAT(1.25f, get_height(scene, hero, "hips"), 1e-6f);
    // At the same moment something else plays.
    spoil_pose(world, hero, 2);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, rise, COG_MOTION_HOLD, 0));
    CHECK_EQ_FLOAT(1, get_height(scene, hero, "hips"), 1e-6f);
    // At the motion's end the clock moves and the pose does not.
    for (int i = 0; i < 5; i++) step(scene);
    CHECK_EQ_FLOAT(2, get_height(scene, hero, "hips"), 1e-6f);
    spoil_pose(world, hero, 2);
    step(scene);
    CHECK_EQ_FLOAT(-7, get_height(scene, hero, "hips"), 0);
    // Another body, of more joints, on which the same motion plays.
    const cog_skeleton tall = create_skeleton(tall_joints, 5);
    put(world, hero, mesh_anim_api->skeleton_component(), &tall);
    CHECK_EQ_FLOAT(6, get_height(scene, hero, "hat"), 1e-6f);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, create_rise(tall), COG_MOTION_HOLD, 0));
    step(scene);
    CHECK_EQ_FLOAT(5.25f, get_height(scene, hero, "hat"), 1e-6f);
    // What plays on its morph targets alone needs no pose.
    CHECK(mesh_anim_api->motion_play(scene, hero, COG_BODY_PART_MORPHS, rise, COG_MOTION_LOOP, 0));
    CHECK(mesh_anim_api->motion_stop(scene, hero, nullptr, 0));
    mesh_anim_character character;
    CHECK(mesh_anim_find_character(scene, hero, "test", &character));
    CHECK(!mesh_anim_prepare_pose(&character));
}

TEST_CHILD(keeps_a_pose) {
    compose();
    run_stepping(0.25f, check_kept);
}

TEST(a_pose_is_worked_out_at_the_first_ask_and_kept_until_the_clock_moves_it_or_something_else_plays) {
    CHECK_CHILD_PASSED(keeps_a_pose);
}

// Composes the child's engine with every allocation counted.
static void compose_counting(void) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
}

TEST_CHILD(lets_poses_go) {
    compose_counting();
    enum { WORLD_COUNT = 10, HERO_COUNT = 100 };
    const cog_skeleton skeleton = create_skeleton(tall_joints, 5);
    const cog_motion rise = create_rise(skeleton);
    int64_t most = 0;
    for (int i = 0; i < WORLD_COUNT; i++) {
        const cog_world world = ecs_api->world_create();
        const cog_scene scene = scene_api->create(world);
        cog_entity heroes[HERO_COUNT];
        for (int hero = 0; hero < HERO_COUNT; hero++) {
            // Each with a start of its own, and so a pose.
            cog_motion_state state = {.motions = {{.motion = rise, .speed = 1, .start = -(float)hero / HERO_COUNT}}};
            const cog_component components[] = {mesh_anim_api->skeleton_component(),
                                                mesh_anim_api->motion_state_component()};
            heroes[hero] = entity_in(world, components, (const void *const[]){&skeleton, &state}, 2);
            CHECK_EQ_FLOAT(5 + (float)hero / HERO_COUNT, get_height(scene, heroes[hero], "hat"), 1e-5f);
        }
        for (int hero = 0; hero < HERO_COUNT; hero++)
            CHECK_EQ_FLOAT(5 + (float)hero / HERO_COUNT, get_height(scene, heroes[hero], "hat"), 1e-5f);
        scene_api->destroy(scene);
        ecs_api->world_destroy(world);
        const int64_t live = test_allocations_count_live();
        if (i == 0) most = live + 2 * HERO_COUNT;
        CHECK(live <= most);
    }
}

TEST(the_poses_of_a_crowd_are_each_its_own_and_those_of_the_gone_do_not_pile_up) {
    CHECK_CHILD_PASSED(lets_poses_go);
}

TEST_CHILD(leaves_out_what_does_not_change) {
    compose_counting();
    enum { KEY_COUNT = 1000 };
    static float times[KEY_COUNT], unturned_keys[4 * KEY_COUNT], raised_keys[3 * KEY_COUNT];
    for (int i = 0; i < KEY_COUNT; i++) {
        times[i] = (float)i;
        unturned_keys[4 * i + 3] = i % 2 ? -1 : 1; // one rotation, whichever sign it has
        raised_keys[3 * i + 1] = 4;
    }
    const cog_motion_track tracks[] = {
        {"hips", COG_MOTION_TRACK_TURN, false, KEY_COUNT, times, unturned_keys},
        {"hips", COG_MOTION_TRACK_MOVE, false, KEY_COUNT, times, raised_keys},
    };
    const cog_skeleton skeleton = create_skeleton(tall_joints, 2);
    create_rise(skeleton); // so that the thread has its arena
    test_allocations.largest = 0;
    const cog_motion_desc desc = {skeleton, tracks, 2};
    const cog_motion motion = mesh_anim_api->motion_create(core_api->new_resource_id(), &desc);
    CHECK(test_allocations.largest < 500);
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero = create_character(world, (cog_entity){}, still, skeleton);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, motion, COG_MOTION_LOOP, 0));
    CHECK_EQ_FLOAT(5, get_height(scene, hero, "spine"), 1e-6f);
    CHECK_EQ_FLOAT(KEY_COUNT - 1, mesh_anim_get_motion_length(mesh_anim_read_motion(motion)), 0);
}

TEST(a_track_that_never_changes_takes_one_key_at_most_and_counts_in_the_motions_length) {
    CHECK_CHILD_PASSED(leaves_out_what_does_not_change);
}

// ---- skeletons matched

typedef struct worn_mesh {
    cog_entity entity;
    cog_skin skin;
} worn_mesh;

// Gives character a mesh with a skin made for skeleton, for which a box is made of each motion it plays.
static worn_mesh put_on_skin(cog_world world, cog_entity character, cog_skeleton skeleton) {
    const cog_skin_joint joint = {"hat", cog_mat4_identity(), {{-1, -1, -1}, {1, 1, 1}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &joint, 1});
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        mesh_anim_api->skin_component()};
    const void *const values[] = {&still, &(cog_node){.parent = character}, &skin};
    return (worn_mesh){entity_in(world, components, values, 3), skin};
}

static float get_box_top(cog_world world, cog_entity mesh) {
    const cog_local_bounds *held = ecs_api->entity_read(world, mesh, scene_api->local_bounds_component());
    return held ? held->box.max.y : NAN;
}

static void check_matches_go(void) {
    const cog_skeleton library = create_skeleton(tall_joints, 5);
    const cog_motion rise = create_rise(library);
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    int64_t most = 0;
    for (int i = 0; i < 20; i++) {
        // A body for the library's motion, then a library for the body's: each match goes with the one of the two made
        // here.
        const cog_skeleton body = create_skeleton(tall_joints, 5);
        const cog_entity hero = create_character(world, (cog_entity){}, still, body);
        const cog_entity guest = create_character(world, (cog_entity){}, still, library);
        const cog_motion own = create_rise_to(body, (float)(2 + i));
        CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, rise, COG_MOTION_HOLD, 0));
        CHECK(mesh_anim_api->motion_play(scene, guest, nullptr, own, COG_MOTION_HOLD, 0));
        CHECK_EQ_FLOAT(5, get_height(scene, hero, "hat"), 0);
        CHECK_EQ_FLOAT(5, get_height(scene, guest, "hat"), 0);
        const worn_mesh of_hero = put_on_skin(world, hero, library), of_guest = put_on_skin(world, guest, body);
        scene_api->update(scene);
        // Not the box of a motion that is gone, in whose memory this one may be.
        CHECK_EQ_FLOAT(7, get_box_top(world, of_hero.entity), 1e-5f);
        CHECK_EQ_FLOAT((float)(7 + i), get_box_top(world, of_guest.entity), 1e-5f);
        mesh_anim_api->skin_destroy(of_hero.skin);
        mesh_anim_api->skin_destroy(of_guest.skin);
        mesh_anim_api->motion_destroy(own);
        mesh_anim_api->skeleton_destroy(body);
        destroy_entity(world, hero);
        destroy_entity(world, guest);
        CHECK(platform_api->test_step());
        CHECK(platform_api->test_step());
        const int64_t live = test_allocations_count_live();
        if (i == 4) most = live;
        CHECK(i < 4 || live <= most);
    }
}

TEST_CHILD(lets_matches_go) {
    compose_counting();
    core_api->on_log(keep_log, nullptr);
    run_stepping(0.25f, check_matches_go);
}

TEST(what_two_skeletons_matched_and_the_boxes_of_motions_took_goes_with_what_they_were_made_of) {
    CHECK_CHILD_PASSED(lets_matches_go);
}

// ---- what motions do to a mesh with morph targets

static void check_growths_go(void) {
    const cog_skeleton skeleton = create_skeleton(tall_joints, 1);
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity hero = create_character(world, (cog_entity){}, still, skeleton);
    const cog_motion_track track = {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = (const float[]){0},
                                    .values = (const float[]){1}, .target = "Hat"};
    const cog_motion lift =
        mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &track, 1});
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, lift, COG_MOTION_LOOP, 0));
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component()};
    for (int i = 0; i < 4; i++) {
        const cog_vec3 changes[3] = {{}, {}, {0, (float)i, 0}};
        const cog_mesh mesh = create_morph_mesh(core_api->new_resource_id(),
                                                &(cog_morph_target){.name = "Hat", .positions = COG_BYTES(changes)}, 1);
        while (!scene_api->mesh_get_extra(mesh)) CHECK(platform_api->test_step());
        const cog_entity hat =
            entity_in(world, components, (const void *const[]){&still, &(cog_node){.parent = hero}, &mesh}, 3);
        scene_api->update(scene);
        CHECK_EQ_FLOAT((float)(50 + i), get_box_top(world, hat), 1e-3f);
        scene_api->mesh_destroy(mesh);
        destroy_entity(world, hat);
        for (int step_count = 0; step_count < 2; step_count++) CHECK(platform_api->test_step());
    }
}

TEST_CHILD(lets_growths_go) {
    compose();
    run_stepping(0.25f, check_growths_go);
}

TEST(what_a_motion_does_to_a_mesh_is_not_taken_for_that_of_one_that_is_gone) {
    CHECK_CHILD_PASSED(lets_growths_go);
}
