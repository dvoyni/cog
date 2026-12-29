// Joints turned by the game (architecture.md, Skeletal animation, Joints asked for, hung on and turned), on headless:
// in each space, in place of a motion and over it, faded, let go and saved, and what hangs on them. Each body is a
// child's, as motion_tests.c's are, in a loop of steps of a quarter of a second.

#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

static cog_world world;
static cog_scene scene;

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};
static const cog_quat quarter = QUARTER_TURN;

// A body 5 high, whose joints are given from the hat down.
static const cog_joint tall_joints[] = {
    {"hat", "head", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"head", "neck", {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"neck", "spine", {{0, 1, 0}, {0.6f, 0, 0, 0.8f}, {1, 1, 1}}},
    {"spine", "hips", {{0, 1, 0}, {0, 0, 0, 1}, {2, 2, 2}}},
    {"hips", nullptr, {{0, 1, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

// Has every joint in names turn by a quarter about +X in a second, and hero play it.
static void sway(cog_entity hero, cog_skeleton skeleton, const char *const *names, uint32_t count) {
    cog_motion_track tracks[4];
    for (uint32_t i = 0; i < count; i++)
        tracks[i] = (cog_motion_track){names[i], COG_MOTION_TRACK_TURN, false, 2, (const float[]){0, 1},
                                       (const float[]){0, 0, 0, 1, 0.70710678f, 0, 0, 0.70710678f}};
    const cog_motion motion =
        skeletal_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, count});
    CHECK(skeletal_anim_api->motion_play(scene, hero, nullptr, motion, COG_MOTION_HOLD, 0));
}

// Not a number where there is no place, which is near nothing.
static cog_transform get_place(cog_entity hero, const char *joint, cog_joint_space space) {
    cog_transform place;
    if (!skeletal_anim_api->joint_get_transform(scene, hero, joint, space, &place))
        place = (cog_transform){{NAN, NAN, NAN}, {NAN, NAN, NAN, NAN}, {NAN, NAN, NAN}};
    return place;
}

// Whether two unit rotations turn alike.
static bool is_same_rotation(cog_quat a, cog_quat b) {
    return is_near(1, fabsf(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w));
}

static bool is_turned_to(cog_entity hero, const char *joint, cog_joint_space space, cog_quat rotation) {
    return is_same_rotation(rotation, get_place(hero, joint, space).rotation);
}

static bool turn(cog_entity hero, const char *joint, cog_quat rotation, cog_joint_space space, cog_joint_turn_way way,
                 float weight) {
    return skeletal_anim_api->joint_turn(scene, hero, joint, rotation, space, way, weight);
}

// ---- spaces, ways and weights

static void check_turning(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(tall_joints, 5);
    const cog_quat look = cog_quat_from_euler(0.3f, 0.8f, -0.4f), pitch = cog_quat_from_euler(0.5f, 0, 0.2f);
    // The second one's place mirrors it.
    const cog_transform places[] = {{{3, 0, 1}, {0, 0.6f, 0, 0.8f}, {1, 1, 1}}, {{}, QUARTER_TURN, {-1, 1, 1}}};
    for (int i = 0; i < 2; i++) {
        const cog_entity hero = create_character(world, (cog_entity){}, places[i], skeleton);
        sway(hero, skeleton, (const char *const[]){"spine", "head"}, 2);
        step();
        const cog_transform spine = get_place(hero, "spine", COG_JOINT_SPACE_CHARACTER);
        const cog_transform head = get_place(hero, "head", COG_JOINT_SPACE_PARENT);
        const cog_transform neck = get_place(hero, "neck", COG_JOINT_SPACE_PARENT);

        // The head first, though the spine stands above it.
        CHECK(turn(hero, "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 1));
        CHECK(turn(hero, "spine", pitch, COG_JOINT_SPACE_CHARACTER, COG_JOINT_TURN_ADD, 1));
        CHECK(is_turned_to(hero, "spine", COG_JOINT_SPACE_CHARACTER, cog_quat_mul(pitch, spine.rotation)));
        CHECK(is_turned_to(hero, "head", COG_JOINT_SPACE_WORLD, look));
        CHECK(is_same_place(neck, get_place(hero, "neck", COG_JOINT_SPACE_PARENT)));
        // The hat follows, twice as far from the head as at rest, by the spine's scale.
        const cog_vec3 from_head = cog_vec3_sub(get_place(hero, "hat", COG_JOINT_SPACE_WORLD).position,
                                                get_place(hero, "head", COG_JOINT_SPACE_WORLD).position);
        const cog_vec3 expected = cog_quat_rotate(look, (cog_vec3){0, 2, 0});
        CHECK(is_near(expected.x, from_head.x) && is_near(expected.y, from_head.y) && is_near(expected.z, from_head.z));

        // The character turns, with nothing else changed, and the head still looks there.
        transform_of(world, hero)->rotation = pitch;
        CHECK(is_turned_to(hero, "head", COG_JOINT_SPACE_WORLD, look));

        // Turned again it is this turn alone, from what plays, and half of one is halfway.
        CHECK(turn(hero, "head", quarter, COG_JOINT_SPACE_PARENT, COG_JOINT_TURN_ADD, 1));
        CHECK(is_turned_to(hero, "head", COG_JOINT_SPACE_PARENT, cog_quat_mul(quarter, head.rotation)));
        CHECK(turn(hero, "head", quarter, COG_JOINT_SPACE_PARENT, COG_JOINT_TURN_REPLACE, 0.5f));
        CHECK(is_turned_to(hero, "head", COG_JOINT_SPACE_PARENT, cog_quat_slerp(head.rotation, quarter, 0.5f)));

        CHECK(turn(hero, "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 0));
        CHECK(turn(hero, "spine", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 0));
        const cog_transform let_go = get_place(hero, "head", COG_JOINT_SPACE_PARENT);
        CHECK(memcmp(&head, &let_go, sizeof head) == 0);
        destroy_entity(world, hero);
    }

    // One that plays nothing.
    const cog_entity still = create_character(world, (cog_entity){}, unmoved, skeleton);
    CHECK(turn(still, "hips", quarter, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 1));
    step();
    CHECK(is_turned_to(still, "hips", COG_JOINT_SPACE_CHARACTER, quarter));
    CHECK(is_near(-1, get_place(still, "spine", COG_JOINT_SPACE_WORLD).position.x));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(turns_joints) {
    compose();
    run_stepping(0.25f, check_turning);
}

TEST(a_joint_is_turned_after_what_plays_from_the_root_down_and_is_its_motions_again_once_let_go) {
    CHECK_CHILD_PASSED(turns_joints);
}

// ---- things hung on what is turned

static cog_entity hang(cog_entity parent, const char *joint) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        skeletal_anim_api->joint_bind_component()};
    return entity_in(world, components,
                     (const void *const[]){&unmoved, &(cog_node){.parent = parent}, &(cog_joint_bind){joint}}, 3);
}

// Whether the last update put entity where joint of character is.
static bool is_drawn_at_joint(cog_entity entity, cog_entity character, const char *joint) {
    const cog_world_transform *drawn = ecs_api->entity_read(world, entity, scene_api->world_transform_component());
    const cog_transform place = get_place(character, joint, COG_JOINT_SPACE_WORLD);
    const cog_mat4 expected = cog_mat4_trs(place.position, place.rotation, place.scale);
    for (int i = 0; drawn && i < 16; i++)
        if (!is_near(expected.m[i], drawn->matrix.m[i])) return false;
    return drawn;
}

static void check_hung(void) {
    create_scene();
    const cog_quat look = cog_quat_from_euler(0.3f, 0.8f, -0.4f);
    const cog_skeleton skeleton = create_skeleton(tall_joints, 5);
    const cog_joint_bind on_head = {"head"};
    // A rider on a horse's head on a cart's, their hats and themselves made from the top down, and the other way round.
    enum { CART, HORSE, RIDER, COUNT };
    cog_entity riders[2][COUNT], hats[2][COUNT];
    for (int i = 0; i < 2; i++) {
        for (int n = 0; n < COUNT; n++) {
            const int at = i ? COUNT - 1 - n : n;
            riders[i][at] = create_character(world, (cog_entity){}, unmoved, skeleton);
            hats[i][at] = hang(riders[i][at], "hat");
            sway(riders[i][at], skeleton, (const char *const[]){"spine", "head"}, 2);
        }
        for (int at = HORSE; at < COUNT; at++) {
            scene_api->node_set_parent(world, riders[i][at], riders[i][at - 1]);
            put(world, riders[i][at], skeletal_anim_api->joint_bind_component(), &on_head);
        }
        CHECK(turn(riders[i][RIDER], "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 1));
        CHECK(turn(riders[i][CART], "spine", quarter, COG_JOINT_SPACE_CHARACTER, COG_JOINT_TURN_ADD, 1));
    }
    for (int moment = 0; moment < 2; moment++) {
        step();
        for (int i = 0; i < 2; i++) {
            for (int at = 0; at < COUNT; at++) CHECK(is_drawn_at_joint(hats[i][at], riders[i][at], "hat"));
            for (int at = HORSE; at < COUNT; at++)
                CHECK(is_drawn_at_joint(riders[i][at], riders[i][at - 1], "head"));
            CHECK(is_turned_to(riders[i][RIDER], "head", COG_JOINT_SPACE_WORLD, look));
        }
    }
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(hangs_on_turned) {
    compose();
    run_stepping(0.25f, check_hung);
}

TEST(what_hangs_on_a_joint_moved_and_turned_is_there_in_one_update_and_a_riders_head_looks_where_it_was_told) {
    CHECK_CHILD_PASSED(hangs_on_turned);
}

// ---- what is refused

static void check_refused(const char *expected, bool is_turned) {
    CHECK(!is_turned);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_turns) {
    compose();
    create_scene();
    static char names[COG_JOINT_MAX_TURNS + 1][4];
    cog_joint joints[COG_JOINT_MAX_TURNS + 1];
    for (int i = 0; i <= COG_JOINT_MAX_TURNS; i++) {
        snprintf(names[i], sizeof names[i], "%d", i);
        joints[i] = (cog_joint){names[i], nullptr, unmoved};
    }
    const cog_entity hero =
        create_character(world, (cog_entity){}, unmoved, create_skeleton(joints, COG_JOINT_MAX_TURNS + 1));
    const cog_joint_space in_parent = COG_JOINT_SPACE_PARENT;
    const cog_joint_turn_way replace = COG_JOINT_TURN_REPLACE;
#define TURN "skeletal_anim_api->joint_turn: "
    check_refused(TURN "the skeleton of entity 1 has no joint \"tail\"",
                  turn(hero, "tail", quarter, in_parent, replace, 1));
    check_refused(TURN "joint is NULL", turn(hero, nullptr, quarter, in_parent, replace, 1));
    check_refused(TURN "space is 3, no cog_joint_space", turn(hero, "0", quarter, (cog_joint_space)3, replace, 1));
    check_refused(TURN "way is 2, no cog_joint_turn_way",
                  turn(hero, "0", quarter, in_parent, (cog_joint_turn_way)2, 1));
    check_refused(TURN "rotation has a number that is not finite",
                  turn(hero, "0", (cog_quat){NAN, 0, 0, 1}, in_parent, replace, 1));
    check_refused(TURN "weight is not a number", turn(hero, "0", quarter, in_parent, replace, NAN));
    CHECK(turn(hero, "0", quarter, in_parent, replace, 0));
    CHECK(!ecs_api->entity_read(world, hero, skeletal_anim_api->joint_turns_component()));

    for (int i = 0; i < COG_JOINT_MAX_TURNS; i++) CHECK(turn(hero, names[i], quarter, in_parent, replace, 2));
    check_refused(TURN "8 joints of entity 1 are turned already, the most there may be",
                  turn(hero, "8", quarter, in_parent, replace, 1));
    CHECK(is_turned_to(hero, "8", in_parent, unturned));
    for (int i = 0; i < COG_JOINT_MAX_TURNS; i++) CHECK(is_turned_to(hero, names[i], in_parent, quarter));
    // One of them turned again takes no other place, and one let go leaves its own.
    CHECK(turn(hero, "3", unturned, in_parent, replace, 1));
    CHECK(turn(hero, "5", quarter, in_parent, replace, 0));
    CHECK(turn(hero, "8", quarter, in_parent, replace, 1));
    CHECK(is_turned_to(hero, "3", in_parent, unturned));
    CHECK(is_turned_to(hero, "5", in_parent, unturned));
    CHECK(is_turned_to(hero, "8", in_parent, quarter));
#undef TURN
}

TEST(eight_joints_are_turned_at_once_and_a_turn_that_is_refused_changes_nothing) {
    CHECK_CHILD_PASSED(refuses_turns);
}

// ---- in a save

// Every "*.bones" is the tall body.
static void load_bones(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    skeletal_anim_api->skeleton_create(res, &(cog_skeleton_desc){tall_joints, 5});
}

static void check_saved(void) {
    create_scene();
    core_api->loader_register("*.bones", 0, load_bones, nullptr);
    const cog_quat look = cog_quat_from_euler(0.3f, 0.8f, -0.4f);
    const cog_entity hero =
        create_character(world, (cog_entity){}, unmoved, skeletal_anim_api->skeleton_get("hero.bones"));
    while (core_api->get_resource_state("hero.bones") == COG_RESOURCE_PENDING) step();
    CHECK(turn(hero, "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 0.75f));
    CHECK(turn(hero, "spine", look, COG_JOINT_SPACE_CHARACTER, COG_JOINT_TURN_ADD, 1));
    const cog_transform hat = get_place(hero, "hat", COG_JOINT_SPACE_WORLD);

    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, world, nullptr);
    create_scene();
    cog_json in = cog_json_open((cog_bytes){out.ptr, strlen(out.ptr)});
    const cog_world_recording read = cog_world_read_json(world, &in);
    CHECK(cog_json_close(&in));
    CHECK_EQ_UINT(1, read.root_count);
    const cog_entity loaded = read.roots[0];
    drain(world, read.buffer);
    core_api->free(out.ptr);
    CHECK(is_same_place(hat, get_place(loaded, "hat", COG_JOINT_SPACE_WORLD)));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(saves_turns) {
    compose();
    run_stepping(0.25f, check_saved);
}

TEST(a_save_keeps_a_turned_head_turned) {
    CHECK_CHILD_PASSED(saves_turns);
}
