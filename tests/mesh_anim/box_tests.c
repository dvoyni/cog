// The boxes of skinned meshes (architecture.md, Skeletal animation, Boxes), on headless: that the body stays in its
// box, asked by its joints' places, whatever plays and is turned, that the box is no larger than it is to be and is
// worked out again only when it must, and what a ray finds. Each body is a child's, as motion_tests.c's are, in a loop
// of steps of an eighth of a second.

#include "mesh_anim/characters.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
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

// ---- a body

enum { JOINT_COUNT = 7 };

// 2 high, and as wide with its arms out.
static const cog_joint body[JOINT_COUNT] = {
    {"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"spine", "hips", {{0, 0.5f, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"head", "spine", {{0, 0.4f, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm.l", "spine", {{0.2f, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hand.l", "arm.l", {{0.7f, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"hand.r", "spine", {{-0.9f, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"foot", "hips", {{0, -0.9f, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

constexpr float reach = 0.1f; // of the vertices from each joint, along each axis

static cog_skin create_skin(cog_skeleton skeleton) {
    cog_skin_joint joints[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++)
        joints[i] = (cog_skin_joint){body[i].name, cog_mat4_identity(),
                                     {{-reach, -reach, -reach}, {reach, reach, reach}}};
    return mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, joints, JOINT_COUNT});
}

static cog_entity create_mesh(cog_entity parent, cog_skin skin) {
    const cog_transform still = {{}, unturned, unscaled};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component(), mesh_anim_api->skin_component()};
    return entity_in(world, components, (const void *const[]){&still, &(cog_node){.parent = parent}, &mesh, &skin}, 4);
}

typedef struct dressed {
    cog_entity character, mesh;
} dressed;

static dressed create_dressed(cog_skeleton skeleton, cog_skin skin) {
    const cog_entity character =
        create_character(world, (cog_entity){}, (cog_transform){{}, unturned, unscaled}, skeleton);
    return (dressed){character, create_mesh(character, skin)};
}

static cog_motion create_motion(cog_skeleton skeleton, const cog_motion_track *tracks, uint32_t count) {
    return mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, count});
}

static const float second[] = {0, 1};

// Falls on its back within a second.
static cog_motion create_fall(cog_skeleton skeleton) {
    const cog_motion_track tracks[] = {
        {"hips", COG_MOTION_TRACK_MOVE, false, 2, second, (const float[]){0, 1, 0, 0, 0.2f, 0}},
        {"hips", COG_MOTION_TRACK_TURN, false, 2, second,
         (const float[]){0, 0, 0, 1, -0.70710678f, 0, 0, 0.70710678f}},
    };
    return create_motion(skeleton, tracks, 2);
}

// Goes up by 3 and down again within a second.
static cog_motion create_leap(cog_skeleton skeleton) {
    const cog_motion_track track = {"hips", COG_MOTION_TRACK_MOVE, false, 3, (const float[]){0, 0.4f, 1},
                                    (const float[]){0, 1, 0, 0, 4, 0, 0, 1, 0}};
    return create_motion(skeleton, &track, 1);
}

// Lifts its left arm within a second.
static cog_motion create_wave(cog_skeleton skeleton) {
    const cog_motion_track track = {"arm.l", COG_MOTION_TRACK_TURN, false, 2, second,
                                    (const float[]){0, 0, 0, 1, 0, 0, 0.70710678f, 0.70710678f}};
    return create_motion(skeleton, &track, 1);
}

static bool play(dressed hero, const char *body_part, cog_motion motion, cog_motion_end end, float fade) {
    return mesh_anim_api->motion_play(scene, hero.character, body_part, motion, end, fade);
}

// ---- its box

// The mesh's box, all NAN where it has none.
static cog_box get_box(cog_entity mesh) {
    const cog_local_bounds *held = ecs_api->entity_read(world, mesh, scene_api->local_bounds_component());
    return held ? held->box : (cog_box){{NAN, NAN, NAN}, {NAN, NAN, NAN}};
}

static bool is_in_box(const cog_box *box, cog_vec3 point) {
    constexpr float slack = 0.02f; // 1% of the body's height, since a box is made of poses some way apart
    return point.x >= box->min.x - slack && point.y >= box->min.y - slack && point.z >= box->min.z - slack &&
           point.x <= box->max.x + slack && point.y <= box->max.y + slack && point.z <= box->max.z + slack;
}

// Whether all that follows the hero's joints is in its box as it stands now.
static bool is_body_in_box(dressed hero) {
    const cog_box box = get_box(hero.mesh);
    for (int i = 0; i < JOINT_COUNT; i++) {
        cog_transform place;
        if (!mesh_anim_api->joint_get_transform(scene, hero.character, body[i].name, COG_JOINT_SPACE_CHARACTER,
                                                &place))
            return false;
        const cog_mat4 matrix = cog_mat4_trs(place.position, place.rotation, place.scale);
        for (int corner = 0; corner < 8; corner++) {
            const cog_vec3 at = {corner & 1 ? reach : -reach, corner & 2 ? reach : -reach, corner & 4 ? reach : -reach};
            if (!is_in_box(&box, cog_mat4_transform_point(matrix, at))) return false;
        }
    }
    return true;
}

// Within half a percent of the body's height: a corner that turns goes a little further than at either end.
#define CHECK_BOX(min_x, min_y, min_z, max_x, max_y, max_z, mesh)                                                      \
    do {                                                                                                               \
        const cog_box box = get_box(mesh);                                                                             \
        CHECK_EQ_FLOAT(min_x, box.min.x, 0.01f);                                                                       \
        CHECK_EQ_FLOAT(min_y, box.min.y, 0.01f);                                                                       \
        CHECK_EQ_FLOAT(min_z, box.min.z, 0.01f);                                                                       \
        CHECK_EQ_FLOAT(max_x, box.max.x, 0.01f);                                                                       \
        CHECK_EQ_FLOAT(max_y, box.max.y, 0.01f);                                                                       \
        CHECK_EQ_FLOAT(max_z, box.max.z, 0.01f);                                                                       \
    } while (0)

// ---- one motion

static bool is_hit(cog_vec3 from, cog_vec3 direction, cog_entity mesh) {
    cog_scene_hit hit;
    return scene_api->raycast(scene, (cog_ray){from, direction}, 1, &hit) && same_entity(hit.entity, mesh);
}

static void check_one_motion(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(body, JOINT_COUNT);
    const dressed hero = create_dressed(skeleton, create_skin(skeleton));
    step();
    CHECK_BOX(-1, 0, -0.1f, 1, 2, 0.1f, hero.mesh);

    CHECK(play(hero, nullptr, create_leap(skeleton), COG_MOTION_LOOP, 0.5f));
    for (int i = 0; i < 10; i++) {
        step();
        CHECK(is_body_in_box(hero));
    }
    CHECK_BOX(-1, 0, -0.1f, 1, 5, 0.1f, hero.mesh);

    CHECK(play(hero, nullptr, create_fall(skeleton), COG_MOTION_HOLD, 0));
    for (int i = 0; i < 9; i++) {
        step();
        CHECK(is_body_in_box(hero));
    }
    // It lies along -Z, its head 0.9 from the hips, where no mesh of its own is: from above, and past it.
    CHECK(is_hit((cog_vec3){0, 5, -0.95f}, (cog_vec3){0, -1, 0}, hero.mesh));
    CHECK(!is_hit((cog_vec3){0, 5, -1.3f}, (cog_vec3){0, -1, 0}, hero.mesh));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_one_motion) {
    compose();
    run_stepping(0.125f, check_one_motion);
}

TEST(a_body_that_leaps_or_lies_down_stays_in_a_box_with_no_margin_and_a_ray_finds_it_where_it_lies) {
    CHECK_CHILD_PASSED(plays_one_motion);
}

// ---- several

static void check_several(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(body, JOINT_COUNT);
    const dressed hero = create_dressed(skeleton, create_skin(skeleton));
    const cog_motion leap = create_leap(skeleton), fall = create_fall(skeleton), wave = create_wave(skeleton);

    // A mix: 0.3 more on each side, of a body 2 high, than the two have together.
    CHECK(mesh_anim_api->motion_play_mix(scene, hero.character, nullptr, (const cog_motion[]){leap, wave},
                                         (const float[]){1, 2}, 2, 0));
    for (int i = 0; i < 10; i++) {
        step();
        CHECK(is_body_in_box(hero));
    }
    CHECK_BOX(-1.3f, -0.3f, -0.4f, 1.3f, 5.3f, 0.4f, hero.mesh);

    // Faded over to one that lifts an arm, then that one alone.
    CHECK(play(hero, nullptr, wave, COG_MOTION_HOLD, 0.5f));
    for (int i = 0; i < 3; i++) {
        step();
        CHECK(is_body_in_box(hero));
        CHECK_EQ_FLOAT(5.3f, get_box(hero.mesh).max.y, 1e-4f);
    }
    for (int i = 0; i < 2; i++) step();
    CHECK(is_body_in_box(hero));
    CHECK_BOX(-1, 0, -0.1f, 1, 2.3f, 0.1f, hero.mesh);

    // One more on the body from the spine up, given back at its end.
    CHECK(play(hero, nullptr, fall, COG_MOTION_HOLD, 0));
    CHECK(play(hero, "spine", wave, COG_MOTION_GIVE_BACK, 0.25f));
    for (int i = 0; i < 7; i++) {
        step();
        CHECK(is_body_in_box(hero));
        CHECK(get_box(hero.mesh).max.y > 2.5f);
    }
    for (int i = 0; i < 2; i++) step();
    CHECK(is_body_in_box(hero));
    CHECK(get_box(hero.mesh).max.y < 2.1f);

    // The whole body's given back to its rest pose, which shows only as it fades out.
    CHECK(play(hero, nullptr, leap, COG_MOTION_GIVE_BACK, 0.25f));
    for (int i = 0; i < 4; i++) step();
    CHECK_EQ_FLOAT(5, get_box(hero.mesh).max.y, 1e-4f);
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_FLOAT(5.3f, get_box(hero.mesh).max.y, 1e-4f);
    CHECK(is_body_in_box(hero));
    for (int i = 0; i < 2; i++) step();
    CHECK_BOX(-1, 0, -0.1f, 1, 2, 0.1f, hero.mesh);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_several) {
    compose();
    run_stepping(0.125f, check_several);
}

TEST(a_box_joins_all_that_plays_with_a_margin_while_several_do_and_lets_go_of_what_has_faded_out) {
    CHECK_CHILD_PASSED(plays_several);
}

// ---- a joint turned

static void check_turned(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(body, JOINT_COUNT);
    const dressed hero = create_dressed(skeleton, create_skin(skeleton));
    const cog_motion wave = create_wave(skeleton);
    CHECK(play(hero, nullptr, wave, COG_MOTION_LOOP, 0));
    static const cog_vec3 axes[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 6; i++) {
        const cog_joint_turn_way way = i % 2 ? COG_JOINT_TURN_REPLACE : COG_JOINT_TURN_ADD;
        const cog_quat turned = cog_quat_from_axis_angle(axes[i / 2], 2.5f);
        CHECK(mesh_anim_api->joint_turn(scene, hero.character, i < 3 ? "arm.l" : "spine", turned,
                                        COG_JOINT_SPACE_WORLD, way, 1));
        step();
        CHECK(is_body_in_box(hero));
    }
    // The arm's vertices reach 0.8 along it, and 0.1 to each side. Turned by a sixth of a turn, whose chord is the
    // radius, and by half of that.
    const float farthest = sqrtf(0.8f * 0.8f + 0.01f + 0.01f);
    CHECK(mesh_anim_api->joint_turn(scene, hero.character, "spine", unturned, COG_JOINT_SPACE_PARENT,
                                    COG_JOINT_TURN_ADD, 0));
    const cog_quat sixth = cog_quat_from_axis_angle(axes[1], 1.04719755f);
    CHECK(mesh_anim_api->joint_turn(scene, hero.character, "arm.l", sixth, COG_JOINT_SPACE_PARENT,
                                    COG_JOINT_TURN_ADD, 1));
    step();
    CHECK_EQ_FLOAT(-0.1f - farthest, get_box(hero.mesh).min.z, 1e-4f);
    CHECK(mesh_anim_api->joint_turn(scene, hero.character, "arm.l", sixth, COG_JOINT_SPACE_PARENT,
                                    COG_JOINT_TURN_ADD, 0.5f));
    step();
    CHECK_EQ_FLOAT(-0.1f - farthest * 2 * sinf(0.26179939f), get_box(hero.mesh).min.z, 1e-4f);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(turns_an_arm) {
    compose();
    run_stepping(0.125f, check_turned);
}

TEST(a_box_is_larger_for_a_turned_joint_by_as_far_as_what_is_below_it_swings) {
    CHECK_CHILD_PASSED(turns_an_arm);
}

// ---- another skeleton's

static void check_strange(void) {
    create_scene();
    const cog_skeleton library = create_skeleton(body, JOINT_COUNT);
    cog_joint tall[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++) {
        tall[i] = body[i];
        tall[i].rest.position = cog_vec3_scale(tall[i].rest.position, 3);
    }
    const cog_skeleton giant = create_skeleton(tall, JOINT_COUNT);
    // The library's motion on the giant, in a skin of its own and in the library's.
    const dressed hero = create_dressed(giant, create_skin(giant));
    const dressed guest = {hero.character, create_mesh(hero.character, create_skin(library))};
    CHECK(play(hero, nullptr, create_leap(library), COG_MOTION_LOOP, 0));
    for (int i = 0; i < 10; i++) {
        step();
        CHECK(is_body_in_box(hero));
        CHECK(is_body_in_box(guest));
    }
    // The hips go up from 3 by 9, the head standing 2.7 above them.
    CHECK_BOX(-2.8f, 0.2f, -0.1f, 2.8f, 14.8f, 0.1f, hero.mesh);
    CHECK_BOX(-2.8f, 0.2f, -0.1f, 2.8f, 14.8f, 0.1f, guest.mesh);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(plays_another_skeletons) {
    compose();
    run_stepping(0.125f, check_strange);
}

TEST(a_box_holds_a_body_that_plays_another_skeletons_motion_or_wears_its_skin) {
    CHECK_CHILD_PASSED(plays_another_skeletons);
}

// ---- when it is worked out

// Puts a box in the place of the mesh's that nothing plays has, stamped by nothing, which one worked out again does not
// show.
static void spoil_box(cog_entity mesh) {
    ((cog_local_bounds *)ecs_api->entity_read(world, mesh, scene_api->local_bounds_component()))->box.max.y = -7;
}

static bool is_spoiled(cog_entity mesh) {
    return get_box(mesh).max.y == -7;
}

static uint64_t get_version(cog_entity mesh) {
    return cog_record_version(cog_world_record(ecs_api->world_head(world, nullptr), mesh),
                              scene_api->local_bounds_component());
}

static void check_kept(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(body, JOINT_COUNT);
    const cog_skin skin = create_skin(skeleton);
    const dressed hero = create_dressed(skeleton, skin);
    const cog_motion leap = create_leap(skeleton);
    CHECK(play(hero, nullptr, leap, COG_MOTION_LOOP, 0.5f));
    for (int i = 0; i < 2; i++) step();
    CHECK_EQ_FLOAT(5, get_box(hero.mesh).max.y, 1e-4f);
    // While it plays on nothing is written, and nothing is worked out.
    const uint64_t version = get_version(hero.mesh);
    spoil_box(hero.mesh);
    for (int i = 0; i < 10; i++) step();
    CHECK(is_spoiled(hero.mesh));
    CHECK_EQ_UINT(version, get_version(hero.mesh));
    // Nor by the joints of what plays on its morph targets alone, or by its fade.
    CHECK(play(hero, COG_BODY_PART_MORPHS, create_fall(skeleton), COG_MOTION_LOOP, 0.5f));
    step();
    CHECK_EQ_FLOAT(5, get_box(hero.mesh).max.y, 1e-4f);
    spoil_box(hero.mesh);
    step();
    CHECK(is_spoiled(hero.mesh));
    // What plays, what is turned, and what it plays being gone.
    CHECK(play(hero, nullptr, leap, COG_MOTION_LOOP, 0));
    step();
    CHECK_EQ_FLOAT(5, get_box(hero.mesh).max.y, 1e-4f);
    CHECK(mesh_anim_api->joint_turn(scene, hero.character, "hips", unturned, COG_JOINT_SPACE_PARENT,
                                    COG_JOINT_TURN_REPLACE, 1));
    step();
    CHECK(get_box(hero.mesh).max.y > 5.5f);
    CHECK(mesh_anim_api->joint_turn(scene, hero.character, "hips", unturned, COG_JOINT_SPACE_PARENT,
                                    COG_JOINT_TURN_REPLACE, 0));
    mesh_anim_api->motion_destroy(leap);
    step();
    CHECK_BOX(-1, 0, -0.1f, 1, 2, 0.1f, hero.mesh);

    // Taken off it stands in its bind pose, by its mesh's own box, and put on another by that one's.
    const dressed other = create_dressed(skeleton, skin);
    CHECK(play(other, nullptr, create_leap(skeleton), COG_MOTION_LOOP, 0));
    scene_api->node_set_parent(world, hero.mesh, (cog_entity){});
    step();
    CHECK(isnan(get_box(hero.mesh).max.y));
    scene_api->node_set_parent(world, hero.mesh, other.character);
    step();
    CHECK_EQ_FLOAT(5, get_box(hero.mesh).max.y, 1e-4f);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(keeps_a_box) {
    compose();
    run_stepping(0.125f, check_kept);
}

TEST(a_box_is_worked_out_and_written_only_when_what_plays_changes_and_goes_with_the_character_it_is_of) {
    CHECK_CHILD_PASSED(keeps_a_box);
}

// ---- a motion that is there later

static cog_skeleton loaded_for;

static void load_leap(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    const cog_motion_track track = {"hips", COG_MOTION_TRACK_MOVE, false, 1, second, (const float[]){0, 4, 0}};
    mesh_anim_api->motion_create(res, &(cog_motion_desc){loaded_for, &track, 1});
}

static const char *get_text(const char *path) {
    return strcmp(path, "high.motion") == 0 ? "high" : nullptr;
}

static void check_loaded(void) {
    create_scene();
    mount_text_files(get_text);
    core_api->loader_register("*.motion", COG_LOADER_READ_FILE, load_leap, nullptr);
    loaded_for = create_skeleton(body, JOINT_COUNT);
    const dressed hero = create_dressed(loaded_for, create_skin(loaded_for));
    CHECK(play(hero, nullptr, mesh_anim_api->motion_get("high.motion"), COG_MOTION_HOLD, 0));
    scene_api->update(scene);
    CHECK_BOX(-1, 0, -0.1f, 1, 2, 0.1f, hero.mesh);
    while (core_api->get_resource_state("high.motion") == COG_RESOURCE_PENDING) step();
    step();
    CHECK_BOX(-1, 3, -0.1f, 1, 5, 0.1f, hero.mesh);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(loads_a_motion) {
    compose();
    run_stepping(0.125f, check_loaded);
}

TEST(a_box_is_worked_out_again_once_a_motion_that_loaded_is_there) {
    CHECK_CHILD_PASSED(loads_a_motion);
}
