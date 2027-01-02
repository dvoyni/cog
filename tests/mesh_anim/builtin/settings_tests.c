// The settings of skeletal animation and morph targets (architecture.md, Skeletal animation, Boxes), each test in a
// child and with no GPU: the defaults, what is taken and refused, that what is read is whole while another thread sets,
// and, by the boxes of a character, that box_margin reaches one that mixes already and box_poses the motions first
// played after it alone. What smallest_morph does is in morph_draw_tests.c.

#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

static bool is_same(cog_mesh_anim_settings a, cog_mesh_anim_settings b) {
    return !memcmp(&a, &b, sizeof a);
}

// Checks that given is refused, by an error that ends with error, and changes nothing.
static void check_refused(const cog_mesh_anim_settings *given, const char *error) {
    static const char call[] = "mesh_anim_api->set_settings: ";
    const cog_mesh_anim_settings before = mesh_anim_api->get_settings();
    mesh_anim_api->set_settings(given);
    const char *last = core_api->get_last_error();
    CHECK(!strncmp(last, call, sizeof call - 1));
    CHECK_EQ_STR(error, last + sizeof call - 1);
    CHECK(is_same(before, mesh_anim_api->get_settings()));
}

static void check_taken(cog_mesh_anim_settings given) {
    mesh_anim_api->set_settings(&given);
    CHECK(is_same(given, mesh_anim_api->get_settings()));
}

TEST_CHILD(takes_and_refuses_mesh_anim_settings) {
    compose();
    CHECK(is_same((cog_mesh_anim_settings){.box_margin = 0.15f, .box_poses = 15, .smallest_morph = 1},
                  mesh_anim_api->get_settings()));
    check_taken((cog_mesh_anim_settings){0, 1e-6f, 0});
    check_taken((cog_mesh_anim_settings){1e9f, 1000, 1e9f});
    // Each beside others that differ from what is set.
    check_refused(&(cog_mesh_anim_settings){-0.1f, 2, 3},
                  "settings->box_margin is -0.1, not a finite number of 0 or more");
    check_refused(&(cog_mesh_anim_settings){INFINITY, 2, 3},
                  "settings->box_margin is inf, not a finite number of 0 or more");
    check_refused(&(cog_mesh_anim_settings){1, 0, 3},
                  "settings->box_poses is 0, not a finite number above 0 and up to 1000");
    check_refused(&(cog_mesh_anim_settings){1, 1001, 3},
                  "settings->box_poses is 1001, not a finite number above 0 and up to 1000");
    check_refused(&(cog_mesh_anim_settings){1, NAN, 3},
                  "settings->box_poses is nan, not a finite number above 0 and up to 1000");
    check_refused(&(cog_mesh_anim_settings){1, 2, -1},
                  "settings->smallest_morph is -1, not a finite number of 0 or more");
    check_refused(&(cog_mesh_anim_settings){1, 2, INFINITY},
                  "settings->smallest_morph is inf, not a finite number of 0 or more");
    check_refused(nullptr, "settings is NULL");
}

TEST(mesh_anims_settings_are_what_was_last_set_and_a_field_out_of_its_range_has_all_refused) {
    CHECK_CHILD_PASSED(takes_and_refuses_mesh_anim_settings);
}

// ---- from any thread

static const cog_mesh_anim_settings low = {1, 1, 1}, high = {2, 2, 2};
static uint32_t torn_count; // atomically

// Each even item sets, and each odd one reads.
static bool set_or_read(void *, uint32_t index) {
    for (int i = 0; i < 20000; i++) {
        if (index % 2 == 0) {
            mesh_anim_api->set_settings(i % 2 ? &low : &high);
            continue;
        }
        const cog_mesh_anim_settings read = mesh_anim_api->get_settings();
        if (!is_same(read, low) && !is_same(read, high)) __atomic_add_fetch(&torn_count, 1, __ATOMIC_RELAXED);
    }
    return true;
}

static void set_from_jobs(void) {
    mesh_anim_api->set_settings(&low);
    const cog_job job = core_api->job_run(set_or_read, nullptr, 4, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK_EQ_UINT(0, torn_count);
}

TEST_CHILD(sets_mesh_anim_settings_from_jobs) {
    compose();
    run_stepping(0.125f, set_from_jobs);
}

TEST(mesh_anims_settings_read_are_whole_while_another_thread_sets_them) {
    CHECK_CHILD_PASSED(sets_mesh_anim_settings_from_jobs);
}

// ---- what they do to a box

static cog_world world;
static cog_scene scene;
static cog_skeleton skeleton;
static cog_entity hero;

// A body that is one joint and a cube 2 wide about it, so 2 high.
static void create_hero(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    skeleton = create_skeleton(&(cog_joint){"root", nullptr, {{}, unturned, unscaled}}, 1);
    const cog_skin_joint joint = {"root", cog_mat4_identity(), {{-1, -1, -1}, {1, 1, 1}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &joint, 1});
    hero = create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
    put(world, hero, mesh_anim_api->skin_component(), &skin);
}

// How high its box reaches after an update, NAN where it has none. The scene's clock stands still.
static float measure_top(void) {
    scene_api->update(scene);
    const cog_local_bounds *held = ecs_api->entity_read(world, hero, scene_api->local_bounds_component());
    return held ? held->box.max.y : NAN;
}

// The same, playing motion.
static float measure_top_playing(cog_motion motion) {
    return mesh_anim_api->motion_play(scene, hero, nullptr, motion, COG_MOTION_LOOP, 0) ? measure_top() : NAN;
}

// Goes up by 4 within a quarter of its second, and is down again by half of it.
static cog_motion create_hop(void) {
    const cog_motion_track track = {"root", COG_MOTION_TRACK_MOVE, false, 4, (const float[]){0, 0.25f, 0.5f, 1},
                                    (const float[]){0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0}};
    return mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &track, 1});
}

static void check_margin(void) {
    create_hero();
    const cog_motion hops[] = {create_hop(), create_hop()};
    CHECK(mesh_anim_api->motion_play_mix(scene, hero, nullptr, hops, (const float[]){1, 1}, 2, 0));
    const float top = measure_top() - 0.15f * 2;
    cog_mesh_anim_settings settings = mesh_anim_api->get_settings();
    for (int i = 0; i < 2; i++) {
        settings.box_margin = i ? 0 : 0.5f;
        mesh_anim_api->set_settings(&settings);
        CHECK_EQ_FLOAT(top + settings.box_margin * 2, measure_top(), 1e-4f);
    }
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(sets_a_margin) {
    compose();
    run_stepping(0.125f, check_margin);
}

TEST(a_character_that_mixes_motions_has_a_box_by_the_margin_set_last_from_the_next_update) {
    CHECK_CHILD_PASSED(sets_a_margin);
}

static void check_poses(void) {
    create_hero();
    cog_mesh_anim_settings settings = mesh_anim_api->get_settings();
    settings.box_poses = 2; // at 0, a half and 1, where it is down
    mesh_anim_api->set_settings(&settings);
    const cog_motion first = create_hop(), second = create_hop();
    CHECK_EQ_FLOAT(1, measure_top_playing(first), 1e-4f);
    settings.box_poses = 4;
    mesh_anim_api->set_settings(&settings);
    CHECK_EQ_FLOAT(5, measure_top_playing(second), 1e-4f);
    CHECK_EQ_FLOAT(1, measure_top_playing(first), 1e-4f);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(sets_poses) {
    compose();
    run_stepping(0.125f, check_poses);
}

TEST(a_motion_first_played_after_more_poses_are_set_has_its_box_made_of_more_and_one_made_stays) {
    CHECK_CHILD_PASSED(sets_poses);
}
