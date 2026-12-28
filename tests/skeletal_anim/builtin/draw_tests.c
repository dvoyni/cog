// Skinned meshes drawn as their characters stand (architecture.md, Skeletal animation, Skins and When a pose is made),
// each test in a child stepping an offscreen cog_test_run: by pixels, a shirt and a hat of one character, the hat put
// on another and taken off, all of it again after a device loss, and the pose that an ask made; and on headless what
// each view's meshes are given, each character and skin once a frame, no pose for a character out of view, a skin that
// no skeleton above it fits, and armour made for another body.

#include "scene/builtin/offscreen.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "skeletal_anim/characters.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

// The arm 3 to the right of the hips and turned to the left.
static const cog_joint bones[] = {
    {"hips", nullptr, {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{3, 0, 0}, QUARTER_TURN, {1, 1, 1}}},
};

// A skin whose first joint is the arm, bound where x moves the mesh to, and whose others are the hips.
static cog_skin create_skin(cog_skeleton skeleton, float x, uint32_t joint_count) {
    cog_skin_joint joints[4] = {{"arm", cog_mat4_translate((cog_vec3){x, 0, 0}), {}}};
    for (uint32_t i = 1; i < joint_count; i++) joints[i] = (cog_skin_joint){"hips", cog_mat4_identity(), {}};
    return skeletal_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, joints, joint_count});
}

static cog_material make_unlit(void) {
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

// An entity below parent that draws mesh with skin, in color.
static cog_entity put_on(cog_entity parent, cog_mesh mesh, cog_material material, cog_skin skin, cog_color color) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component(), scene_api->material_component(),
                                        scene_api->tint_component(), skeletal_anim_api->skin_component()};
    return make_entity(components,
                       (const void *const[]){&(cog_transform){{}, unturned, unscaled}, &(cog_node){.parent = parent},
                                             &mesh, &material, &(cog_tint){color}, &skin},
                       6);
}

static cog_entity stand_at(float x, cog_skeleton skeleton) {
    return create_character(scene_world, (cog_entity){}, (cog_transform){{x, 0, 0}, unturned, {20, 20, 1}}, skeleton);
}

// Has the arm of character stand 3 above the hips in place of beside them.
static void raise_arm(cog_entity character, cog_skeleton skeleton) {
    const cog_motion_track track = {"arm", COG_MOTION_TRACK_MOVE, false, 1, (const float[]){0},
                                    (const float[]){0, 3, 0}};
    const cog_motion raised =
        skeletal_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &track, 1});
    CHECK(skeletal_anim_api->motion_play(scene, character, nullptr, raised, COG_MOTION_HOLD, 0));
}

// ---- by pixels

// A square from -1 to 1 facing the camera that follows its first joint alone.
static cog_mesh make_square(void) {
    static const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
    struct {
        float position[3];
        uint8_t joints[4];
        float weights[4];
    } vertices[4];
    static const float x[4] = {-1, 1, 1, -1}, y[4] = {-1, -1, 1, 1};
    for (int i = 0; i < 4; i++) vertices[i] = (typeof(vertices[0])){{x[i], y[i], 0}, {0}, {1}};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [5] = COG_GFX_VERTEX_UINT8X4,
                                                     [6] = COG_GFX_VERTEX_FLOAT32X4}},
                                  COG_BYTES(vertices), COG_BYTES(indices));
}

static void check_pixels(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_entity left = stand_at(-200, skeleton), right = stand_at(100, skeleton);
    cog_mesh mesh = make_square();
    const cog_material unlit = make_unlit();
    // Moved 1 along the arm, which is up, and 2 back.
    const cog_entity shirt = put_on(left, mesh, unlit, create_skin(skeleton, 1, 2), (cog_color){255, 255, 255, 255});
    const cog_entity hat = put_on(left, mesh, unlit, create_skin(skeleton, -2, 1), (cog_color){255, 0, 0, 255});
    const cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/unlit");
    CHECK(settle_shader(shader));
#define SHIRT {AT(-200, 0), BLACK}, {AT(-140, 20), WHITE}, {AT(-140, 35), WHITE}, {AT(-120, -5), BLACK}
    PROBE(SHIRT, {AT(-140, -40), RED}, {AT(-140, -55), RED}, {AT(-140, -10), BLACK});

    scene_api->node_set_parent(scene_world, hat, right);
    PROBE(SHIRT, {AT(-140, -40), BLACK}, {AT(160, -40), RED}, {AT(100, 0), BLACK});

    // A mesh goes with a lost device, and is its maker's to make again; the skeleton and the skins stay.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    mesh = make_square();
    put(scene_world, shirt, scene_api->mesh_component(), &mesh);
    put(scene_world, hat, scene_api->mesh_component(), &mesh);
    CHECK(settle_shader(shader));
    PROBE(SHIRT, {AT(160, -40), RED});

    destroy_entity(scene_world, hat);
    PROBE(SHIRT, {AT(160, -40), BLACK});
#undef SHIRT

    raise_arm(left, skeleton);
    PROBE({AT(-140, 20), BLACK}, {AT(-200, 80), WHITE});
    // The pose an ask made, changed here to tell it from one that the draw would make.
    cog_transform arm;
    CHECK(skeletal_anim_api->joint_get_transform(scene, left, "arm", COG_JOINT_SPACE_CHARACTER, &arm));
    CHECK_EQ_FLOAT(3, arm.position.y, 0);
    skeletal_anim_get_kept_pose(scene_world, left, 2)->matrices[1].rows[1][3] = -4;
    PROBE({AT(-200, 80), BLACK}, {AT(-200, -60), WHITE});
}

BODY(check_pixels)

TEST_CHILD(draws_characters) {
    test_register_builtins();
    cog_plugin_register_builtins_3d();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_pixels);
}

TEST(a_characters_meshes_stand_in_its_pose_each_by_its_own_skin_and_after_a_device_loss_too) {
    struct test_child child;
    SPAWN(draws_characters, &child);
    check_child(&child);
}

// ---- what is given to whom

// Where each entity's matrices began in the frame's last view, by its index.
static uint32_t first_given[64];

static void keep_given(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    memset(first_given, 0, sizeof first_given);
    for (uint32_t i = 0; i < draw->entity_count; i++)
        if (draw->entities[i].index < 64) first_given[draw->entities[i].index] = draw->first_joints[i];
}

static uint32_t warning_count;

static void count_warnings(void *, cog_log_level level, const char *message) {
    warning_count += level >= COG_LOG_WARN;
    keep_log(nullptr, level, message);
}

// The camera's view, then one twice as wide.
static void render_two_views(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_identity(),
        .projection = cog_mat4_ortho(-target_width, target_width, -target_height, target_height, -1000, 1000),
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(scene, &pass);
}

static void check_given(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_transform still = {{}, unturned, unscaled};
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_skeleton other = create_skeleton(&(cog_joint){"root", nullptr, still}, 1);
    const cog_skin of_body = create_skin(skeleton, 0, 4), of_hat = create_skin(skeleton, 1, 1);
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    const cog_material unlit = make_unlit();
    const cog_color white = {255, 255, 255, 255};
    // In both views, two meshes sharing a skin and one of another, a group between; in the wide one alone; and in none.
    const cog_entity hero = stand_at(0, skeleton);
    const cog_entity clothes =
        make_entity((const cog_component[]){scene_api->transform_component(), scene_api->node_component()},
                    (const void *const[]){&still, &(cog_node){.parent = hero}}, 2);
    const cog_entity body = put_on(hero, quad, unlit, of_body, white);
    const cog_entity shirt = put_on(clothes, quad, unlit, of_body, white);
    const cog_entity hat = put_on(clothes, quad, unlit, of_hat, white);
    const cog_entity beside = put_on(stand_at(500, skeleton), quad, unlit, of_body, white);
    const cog_entity hidden = stand_at(5000, skeleton);
    put_on(hidden, quad, unlit, of_body, white);
    raise_arm(hero, skeleton);
    raise_arm(hidden, skeleton);
    platform_api->on_render(render_two_views, nullptr);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK(first_given[body.index] && first_given[hat.index] && first_given[beside.index]);
    CHECK_EQ_UINT(first_given[body.index], first_given[shirt.index]);
    CHECK(first_given[body.index] != first_given[hat.index] && first_given[body.index] != first_given[beside.index]);
    uint64_t uploaded = scene_uploaded_joint_matrices_get();
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(uploaded + 4 + 1 + 4, scene_uploaded_joint_matrices_get());
    CHECK_EQ_UINT(0, warning_count);
    CHECK(skeletal_anim_get_kept_pose(scene_world, hero, 2)->skeleton);
    CHECK(!skeletal_anim_get_kept_pose(scene_world, hidden, 2)->skeleton);

    // Off its character, then below one of whose joints it has none, once each.
    char expected[192];
    scene_api->node_set_parent(scene_world, hat, (cog_entity){});
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, first_given[hat.index]);
    CHECK_EQ_UINT(1, warning_count);
    snprintf(expected, sizeof expected, "skeletal_anim: entity %u has a skin and no skeleton at or above it, so its "
                                        "mesh is drawn in its bind pose", hat.index);
    CHECK_EQ_STR(expected, logged);
    const cog_entity stranger = stand_at(0, other);
    scene_api->node_set_parent(scene_world, hat, stranger);
    for (int i = 0; i < 2; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, first_given[hat.index]);
    CHECK_EQ_UINT(3, warning_count); // the error for the two skeletons among them
    snprintf(expected, sizeof expected, "skeletal_anim: the skin of entity %u does not fit the skeleton of entity %u, "
                                        "which it is below, so its mesh is drawn in its bind pose",
             hat.index, stranger.index);
    CHECK_EQ_STR(expected, logged);
}

BODY(check_given)

TEST_CHILD(gives_matrices) {
    compose();
    core_api->on_log(count_warnings, nullptr);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_given, nullptr);
    run_offscreen(body_check_given);
}

TEST(each_character_in_view_gives_each_of_its_skins_its_matrices_once_a_frame_and_a_skin_that_fits_none_gets_none) {
    struct test_child child;
    SPAWN(gives_matrices, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "draw_tests.c"));
}

// ---- worn by another body

// An archer's armour: a pauldron and a cape of two joints, the cape hanging from the arm, turned.
static const cog_joint archer_bones[] = {
    {"hips", nullptr, {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"arm", "hips", {{1, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"cape", "arm", {{0, 2, 0}, QUARTER_TURN, {1, 1, 1}}},
    {"hem", "cape", {{4, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
    {"flag", nullptr, {{0, 7, 0}, {0, 0, 0, 1}, {1, 1, 1}}},
};

static cog_entity armour;
static cog_joint_matrix armour_matrices[3];

static void keep_armour(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    uint32_t end;
    const cog_joint_matrix *added = scene_api->joint_matrices_add(draw->scene, 1, &end);
    for (uint32_t i = 0; i < draw->entity_count; i++)
        if (draw->entities[i].index == armour.index && draw->first_joints[i])
            memcpy(armour_matrices, added - end + draw->first_joints[i], sizeof armour_matrices);
}

static uint32_t line_count;

static void keep_line(void *, cog_log_level, const char *message) {
    if (strncmp(message, "skeletal_anim", 13) != 0) return;
    line_count++;
    snprintf(logged, sizeof logged, "%s", message);
}

// Where a joint of the armour's puts a vertex at x, y of the mesh.
static void check_vertex(float expected_x, float expected_y, int joint, float x, float y) {
    const cog_vec4 *rows = armour_matrices[joint].rows;
    CHECK_EQ_FLOAT(expected_x, rows[0].x * x + rows[0].y * y + rows[0].w, 1e-5f);
    CHECK_EQ_FLOAT(expected_y, rows[1].x * x + rows[1].y * y + rows[1].w, 1e-5f);
}

static void check_armour(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_skeleton skeleton = create_skeleton(bones, 2), archer = create_skeleton(archer_bones, 5);
    const cog_skin_joint joints[] = {{"hem", cog_mat4_identity(), {}},
                                     {"arm", cog_mat4_translate((cog_vec3){-1, 0, 0}), {}},
                                     {"flag", cog_mat4_identity(), {}}};
    const cog_skin skin =
        skeletal_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){archer, joints, 3});
    const cog_entity hero = stand_at(0, skeleton);
    armour = put_on(hero, scene_api->mesh_get("cog:meshes/quad"), make_unlit(), skin, (cog_color){255, 255, 255, 255});
    platform_api->on_render(render_scene, nullptr);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
    // The hero's arm is 3 to the right and turned to the left, so the cape, 2 above the archer's, is 2 to its left, and
    // its hem 4 further along the cape's own turn. The flag hangs from nothing the hero has.
    check_vertex(3, 1, 1, 2, 0);
    check_vertex(1 - 4, 0, 0, 0, 0);
    check_vertex(1 - 5, 0, 0, 1, 0);
    check_vertex(0, 7, 2, 0, 0);
    // It follows the arm.
    raise_arm(hero, skeleton);
    CHECK(platform_api->test_step());
    check_vertex(0 - 6, 3, 0, 0, 0);
    CHECK_EQ_UINT(1, line_count);
    CHECK(strstr(logged, "3 of the 5 joints of skeleton"));
}

BODY(check_armour)

TEST_CHILD(wears_armour) {
    compose();
    core_api->on_log(keep_line, nullptr);
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_armour, nullptr);
    run_offscreen(body_check_armour);
}

TEST(armour_made_for_another_body_follows_the_joints_of_one_name_and_what_has_none_is_stiff_on_the_joint_above) {
    struct test_child child;
    SPAWN(wears_armour, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "draw_tests.c"));
}
