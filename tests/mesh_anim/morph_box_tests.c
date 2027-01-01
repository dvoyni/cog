// The boxes of meshes with morph targets (architecture.md, Morph targets, Boxes that grow), on headless, each test in a
// child stepping a cog_test_run: that a moved shape stays in its box, with a skin and without, that the box is no
// larger than it is to be, and when an entity has one and when it is written.

#include "mesh_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

static cog_world world;
static cog_scene scene;

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

static void create_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
}

static void step(void) {
    CHECK(platform_api->test_step());
    scene_api->update(scene);
}

// ---- a face

enum { VERTEX_COUNT = 4, TARGET_COUNT = 3 };

static const cog_vec3 face[VERTEX_COUNT] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
static const cog_vec3 changes[TARGET_COUNT][VERTEX_COUNT] = {
    {{-2, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}, {0, 0, 1}},   // Wide
    {{0, 0, 0}, {0, -0.25f, 0}, {3, 4, 0}, {0, 0, 0}},  // Tall
    {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, 0, -1}},   // Deep
};
static const char *const target_names[TARGET_COUNT] = {"Wide", "Tall", "Deep"};
static const float distances[TARGET_COUNT] = {2, 5, 1};

constexpr float slack = 5e-4f; // a change is kept in 16 bits of the largest

static cog_mesh make_face(float wide) {
    cog_morph_target targets[TARGET_COUNT];
    for (int i = 0; i < TARGET_COUNT; i++)
        targets[i] = (cog_morph_target){.name = target_names[i], .positions = COG_BYTES(changes[i])};
    targets[0].weight = wide;
    static const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    return mesh_anim_api->morph_mesh_create(core_api->new_resource_id(),
                                            (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(face),
                                            COG_BYTES(indices), targets, TARGET_COUNT);
}

static void wait_for(cog_mesh mesh) {
    CHECK(mesh.id);
    while (mesh.id && !scene_api->mesh_get_extra(mesh) && platform_api->test_step()) {}
}

static cog_entity put_mesh(cog_entity parent, cog_mesh mesh, cog_skin skin) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component(), mesh_anim_api->skin_component()};
    return entity_in(world, components, (const void *const[]){&unmoved, &(cog_node){.parent = parent}, &mesh, &skin},
                     skin.id ? 4 : 3);
}

static void set_weights(cog_entity entity, const float weights[TARGET_COUNT]) {
    for (int i = 0; i < TARGET_COUNT; i++)
        CHECK(mesh_anim_api->morph_set_weight(scene, entity, target_names[i], weights[i]));
}

static cog_vec3 move_vertex(int vertex, const float weights[TARGET_COUNT]) {
    cog_vec3 at = face[vertex];
    for (int i = 0; i < TARGET_COUNT; i++) at = cog_vec3_add(at, cog_vec3_scale(changes[i][vertex], weights[i]));
    return at;
}

// ---- its box

static const cog_box *read_box(cog_entity mesh) {
    return ecs_api->entity_read(world, mesh, scene_api->local_bounds_component());
}

static bool is_in_box(const cog_box *box, cog_vec3 point) {
    return point.x >= box->min.x - slack && point.y >= box->min.y - slack && point.z >= box->min.z - slack &&
           point.x <= box->max.x + slack && point.y <= box->max.y + slack && point.z <= box->max.z + slack;
}

static bool is_box(cog_entity mesh, cog_box expected) {
    const cog_box *box = read_box(mesh);
    return box && is_in_box(box, expected.min) && is_in_box(box, expected.max) && is_in_box(&expected, box->min) &&
           is_in_box(&expected, box->max);
}

static uint64_t get_version(cog_entity mesh) {
    return cog_record_version(cog_world_record(ecs_api->world_head(world, nullptr), mesh),
                              scene_api->local_bounds_component());
}

static bool is_hit(float x, cog_entity mesh) {
    cog_scene_hit hit;
    return scene_api->raycast(scene, (cog_ray){{x, 0, 9}, {0, 0, -1}}, 1, &hit) && same_entity(hit.entity, mesh);
}

static const cog_box own_box = {{-1, -1, 0}, {1, 1, 0}};

// ---- with no skin

static void check_unskinned(void) {
    create_scene();
    const cog_mesh mesh = make_face(0);
    const cog_entity hero = put_mesh((cog_entity){}, (cog_mesh){}, (cog_skin){});
    const cog_entity head = put_mesh(hero, mesh, (cog_skin){});
    wait_for(mesh);
    for (int i = 0; i < 2; i++) step();
    CHECK(!read_box(head));

    // Each side by its own, a weight below 0 swapping them, and more than 1 in full.
    static const struct {
        float weights[TARGET_COUNT];
        cog_box box;
    } cases[] = {
        {{1, 0, 0}, {{-3, -1, 0}, {1.5f, 1, 1}}},
        {{-1, 0, 0}, {{-1.5f, -1, -1}, {3, 1, 0}}},
        {{0, 1.5f, 0}, {{-1, -1.375f, 0}, {5.5f, 7, 0}}},
        {{-0.5f, 2, 3}, {{-1.25f, -1.5f, -3.5f}, {8, 9, 0}}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        set_weights(hero, cases[i].weights);
        step();
        CHECK(is_box(head, cases[i].box));
        for (int vertex = 0; vertex < VERTEX_COUNT; vertex++)
            CHECK(is_in_box(read_box(head), move_vertex(vertex, cases[i].weights)));
    }
    CHECK(is_hit(7, head));
    const cog_box bounds = scene_api->mesh_get_bounds(mesh);
    CHECK(memcmp(&bounds, &own_box, sizeof bounds) == 0);

    // All at 0 it stays, holding the mesh's own.
    CHECK(mesh_anim_api->morph_clear_weight(scene, hero, nullptr));
    step();
    CHECK(is_box(head, own_box));
    CHECK(!is_hit(7, head));

    // It goes with the targets, and comes back with a mesh whose own default is on.
    const cog_mesh wide = make_face(1);
    put(world, head, scene_api->mesh_component(), (const cog_mesh[]){scene_api->mesh_get("cog:meshes/quad")});
    step();
    CHECK(!read_box(head));
    put(world, head, scene_api->mesh_component(), &wide);
    wait_for(wide);
    step();
    CHECK(is_box(head, cases[0].box));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(grows_with_no_skin) {
    compose();
    run_stepping(0, check_unskinned);
}

TEST(a_mesh_has_a_box_once_a_target_is_on_each_side_grown_by_its_reach_until_its_mesh_has_no_targets) {
    CHECK_CHILD_PASSED(grows_with_no_skin);
}

// ---- with a skin

static const float second[] = {0, 1};

static void check_skinned(void) {
    create_scene();
    // The mesh is modelled ten times as small as the character wears it.
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, unmoved}, 1);
    const cog_mat4 enlarge = cog_mat4_trs((cog_vec3){}, unturned, (cog_vec3){10, 10, 10});
    const cog_skin_joint joint = {"hips", enlarge, {{-10, -10, 0}, {10, 10, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &joint, 1});
    const cog_mesh mesh = make_face(0);
    const cog_entity hero = create_character(world, (cog_entity){}, unmoved, skeleton);
    const cog_entity head = put_mesh(hero, mesh, skin);
    const cog_entity shirt = put_mesh(hero, scene_api->mesh_get("cog:meshes/quad"), skin);
    wait_for(mesh);
    step();
    const cog_box worn = {{-10, -10, 0}, {10, 10, 0}};
    CHECK(is_box(head, worn));

    // Turned as far as it goes by a motion, whose box keeps being its own.
    const cog_motion_track track = {"hips", COG_MOTION_TRACK_TURN, false, 2, second,
                                    (const float[]){0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f}};
    const cog_motion turn =
        mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &track, 1});
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, turn, COG_MOTION_HOLD, 0));
    step();
    const cog_box turned = *read_box(shirt);
    CHECK(is_box(head, turned));
    const float weights[TARGET_COUNT] = {-0.5f, 2, 0};
    set_weights(hero, weights);
    float distance = 0;
    for (int i = 0; i < TARGET_COUNT; i++) distance += 10 * fabsf(weights[i]) * distances[i];
    for (int i = 0; i < 5; i++) {
        step();
        cog_transform place;
        CHECK(mesh_anim_api->joint_get_transform(scene, hero, "hips", COG_JOINT_SPACE_CHARACTER, &place));
        const cog_mat4 matrix = cog_mat4_mul(cog_mat4_trs(place.position, place.rotation, place.scale), enlarge);
        for (int vertex = 0; vertex < VERTEX_COUNT; vertex++)
            CHECK(is_in_box(read_box(head), cog_mat4_transform_point(matrix, move_vertex(vertex, weights))));
    }
    const cog_vec3 grown = {distance, distance, distance};
    const cog_box *box = read_box(head);
    CHECK_EQ_FLOAT(turned.min.x - grown.x, box->min.x, 0.02f);
    CHECK_EQ_FLOAT(turned.max.z + grown.z, box->max.z, 0.02f);
    CHECK(is_box(shirt, turned));

    // Taken off, it stands as it was modelled.
    scene_api->node_set_parent(world, head, (cog_entity){});
    set_weights(head, (const float[]){1, 0, 0});
    step();
    CHECK(is_box(head, (cog_box){{-3, -1, 0}, {1.5f, 1, 1}}));
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(grows_with_a_skin) {
    compose();
    run_stepping(0.125f, check_skinned);
}

TEST(a_characters_box_is_grown_alike_for_the_mesh_whose_targets_are_on_as_large_as_it_is_worn) {
    CHECK_CHILD_PASSED(grows_with_a_skin);
}

// ---- under motions

static cog_motion create_motion(cog_skeleton skeleton, const cog_motion_track *tracks, uint32_t count) {
    return mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, tracks, count});
}

static bool is_shape_in_box(cog_entity mesh) {
    float weights[TARGET_COUNT];
    for (int i = 0; i < TARGET_COUNT; i++)
        if (!mesh_anim_api->morph_get_weight(scene, mesh, target_names[i], &weights[i])) return false;
    for (int vertex = 0; vertex < VERTEX_COUNT; vertex++)
        if (!is_in_box(read_box(mesh), move_vertex(vertex, weights))) return false;
    return true;
}

// Steps count times, in each of which the shapes of head and suit are in their boxes, head's being box and suit's the
// mesh's own grown by distance on every side, and from the first on neither is written.
static void check_steps(int count, cog_entity head, cog_box box, cog_entity suit, float distance) {
    const cog_vec3 grown = {distance, distance, distance};
    uint64_t head_version = 0, suit_version = 0;
    for (int i = 0; i < count; i++) {
        step();
        CHECK(is_shape_in_box(head));
        CHECK(is_shape_in_box(suit));
        CHECK(is_box(head, box));
        CHECK(is_box(suit, (cog_box){cog_vec3_sub(own_box.min, grown), cog_vec3_add(own_box.max, grown)}));
        if (i) {
            CHECK_EQ_UINT(head_version, get_version(head));
            CHECK_EQ_UINT(suit_version, get_version(suit));
        }
        head_version = get_version(head);
        suit_version = get_version(suit);
    }
}

static void check_motions(void) {
    create_scene();
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, unmoved}, 1);
    const cog_skin_joint joint = {"hips", cog_mat4_identity(), own_box};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &joint, 1});
    const cog_mesh mesh = make_face(1);
    const cog_entity hero = create_character(world, (cog_entity){}, unmoved, skeleton);
    const cog_entity head = put_mesh(hero, mesh, (cog_skin){}), suit = put_mesh(hero, mesh, skin);
    wait_for(mesh);

    // At its largest as it begins, and just before the step in its middle: less than each target's own peak together.
    // It moves Wide all the while, so that its default does not show.
    static const float times[] = {0, 0.5f, 1};
    const cog_motion_track tracks[] = {
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 3, .times = times, .values = (const float[]){1, 0, 0},
         .target = "Wide"},
        {.kind = COG_MOTION_TRACK_MORPH, .key_count = 3, .times = times, .values = (const float[]){0, 0.5f, 0},
         .target = "Tall"},
        {.kind = COG_MOTION_TRACK_MORPH, .is_stepped = true, .key_count = 2, .times = times,
         .values = (const float[]){-1, 0}, .target = "Deep"},
    };
    const cog_motion talk = create_motion(skeleton, tracks, 3);
    CHECK(mesh_anim_api->motion_play(scene, hero, nullptr, talk, COG_MOTION_LOOP, 0));
    check_steps(10, head, (cog_box){{-3, -1.125f, 0}, {2.5f, 3, 2}}, suit, 3.5f);

    // Another fades in over it, and both are counted in full.
    const cog_motion_track bent = {.kind = COG_MOTION_TRACK_MORPH, .key_count = 1, .times = times,
                                   .values = (const float[]){-1}, .target = "Tall"};
    CHECK(mesh_anim_api->motion_play(scene, hero, COG_BODY_PART_MORPHS, create_motion(skeleton, &bent, 1),
                                     COG_MOTION_LOOP, 0.5f));
    step(); // it shows from here on
    check_steps(6, head, (cog_box){{-6, -5.125f, 0}, {2.5f, 3.25f, 2}}, suit, 8.5f);

    // As the first fades out the default shows below it, and then with the other alone. A body that is given back to
    // its rest pose has a margin meanwhile, 0.15 of its height.
    CHECK(mesh_anim_api->motion_stop(scene, hero, nullptr, 0.5f));
    step();
    check_steps(2, head, (cog_box){{-8, -5.125f, 0}, {3, 3.25f, 3}}, suit, 10.5f + 0.3f);
    step();
    check_steps(2, head, (cog_box){{-6, -5, 0}, {1.5f, 1.25f, 1}}, suit, 7);

    // The game's weights on top, one in place of the motion's and one of the default.
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Tall", 2));
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Wide", 0));
    check_steps(2, head, (cog_box){{-4, -5.5f, 0}, {7, 9.25f, 0}}, suit, 15);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(grows_by_motions) {
    compose();
    run_stepping(0.125f, check_motions);
}

TEST(a_box_holds_all_that_the_motions_that_show_do_at_any_moment_and_the_games_weights_and_stands_while_they_play) {
    CHECK_CHILD_PASSED(grows_by_motions);
}

// ---- when it is worked out

static void check_kept(void) {
    create_scene();
    const cog_mesh mesh = make_face(0);
    const cog_entity hero = put_mesh((cog_entity){}, (cog_mesh){}, (cog_skin){});
    const cog_entity head = put_mesh(hero, mesh, (cog_skin){});
    // A box that the game gives a mesh without targets is the game's.
    const cog_entity flag = put_mesh((cog_entity){}, scene_api->mesh_get("cog:meshes/quad"), (cog_skin){});
    static const cog_local_bounds given = {{{-5, -5, -5}, {5, 5, 5}}};
    put(world, flag, scene_api->local_bounds_component(), &given);
    set_weights(hero, (const float[]){1, 0, 0});
    wait_for(mesh);
    for (int i = 0; i < 3; i++) step();
    static const cog_box wide = {{-3, -1, 0}, {1.5f, 1, 1}};
    CHECK(is_box(head, wide));

    // Spoiled behind its back, which one worked out again does not show, it stays so while nothing changes.
    cog_box *held = (cog_box *)read_box(head);
    const cog_box right = *held;
    const uint64_t version = get_version(head);
    held->max.y = -7;
    for (int i = 0; i < 3; i++) step();
    CHECK_EQ_FLOAT(-7, read_box(head)->max.y, 0);
    *held = right;
    // Worked out again to what it was, it is not written.
    CHECK(mesh_anim_api->morph_set_weight(scene, hero, "Wide", 1));
    step();
    CHECK_EQ_UINT(version, get_version(head));

    // Another parent's weights.
    const cog_entity other = put_mesh((cog_entity){}, (cog_mesh){}, (cog_skin){});
    set_weights(other, (const float[]){-1, 0, 0});
    scene_api->node_set_parent(world, head, other);
    step();
    CHECK(is_box(head, (cog_box){{-1.5f, -1, -1}, {3, 1, 0}}));
    CHECK(memcmp(read_box(flag), &given, sizeof given) == 0);
    CHECK_EQ_STR("", logged);
}

TEST_CHILD(keeps_a_grown_box) {
    compose();
    run_stepping(0, check_kept);
}

TEST(a_grown_box_is_worked_out_when_what_moves_the_mesh_changes_and_written_when_it_comes_out_otherwise) {
    CHECK_CHILD_PASSED(keeps_a_grown_box);
}
