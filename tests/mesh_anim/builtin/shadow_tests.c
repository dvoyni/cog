// The shadows of what mesh_anim moves (architecture.md, Scene, Shadows), in a child stepping an offscreen cog_test_run:
// by pixels, the shadows alone of a skinned mesh in its character's pose and of one with a morph target on, neither of
// which the camera itself shows, against those of meshes placed and made so by hand. And on headless, by the count of
// maps drawn, that a map is drawn again while what is in it moves and kept while it does not.

#include "mesh_anim/characters.h"
#include "mesh_anim/builtin/moving.h"
#include "scene/builtin/kept_maps.h"
#include "scene/builtin/offscreen.h"
#include "run.h"
#include "test.h"

#include "cog.h"

// A layer of the sun's that the camera leaves out.
constexpr uint32_t cast_alone = 2;

// A figure 1 wide and 2 high that stands on its middle's left, facing +Z, its right side moved by moved, all of it bound
// to a first joint, with a target, Wide, that moves that side 1 further right.
static cog_mesh make_figure(float moved) {
    struct {
        cog_vec3 position, normal;
        uint8_t joints[4];
        float weights[4];
    } vertices[4];
    for (int i = 0; i < 4; i++)
        vertices[i] = (typeof(vertices[0])){{i & 1 ? 1 + moved : 0, i & 2 ? 2 : 0, 0}, {0, 0, 1}, {0}, {1}};
    static const uint32_t indices[] = {0, 1, 2, 1, 3, 2};
    static const cog_vec3 wide[4] = {{}, {1, 0, 0}, {}, {1, 0, 0}};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(),
        (cog_mesh_layout){{[0] = COG_GFX_VERTEX_FLOAT32X3, [1] = COG_GFX_VERTEX_FLOAT32X3,
                           [5] = COG_GFX_VERTEX_UINT8X4, [6] = COG_GFX_VERTEX_FLOAT32X4}},
        COG_BYTES(vertices), COG_BYTES(indices), &(cog_morph_target){"Wide", .positions = COG_BYTES(wide)}, 1);
}

static cog_entity put_figure(cog_transform place, cog_mesh mesh) {
    const cog_entity figure = put_shape(place, mesh, (cog_material){});
    put(scene_world, figure, scene_api->visibility_component(), &(cog_visibility){true, cast_alone});
    return figure;
}

static void check_shadows(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.2f, .2f, .2f});
    // From above, 8 m of the ground over the height of the picture.
    put(scene_world, scene_camera, scene_api->transform_component(),
        &(cog_transform){{0, 20, 0}, cog_quat_from_euler(-1.57079633f, 0, 0), unscaled});
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .4f, .far_plane = 50});
    put_shape((cog_transform){{0, -1, 0}, unturned, {100, 2, 100}}, scene_api->mesh_get("cog:meshes/cube"),
              (cog_material){});
    const cog_transform sun = {{}, cog_quat_from_euler(-.8f, 0, 0), unscaled};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&sun, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .cast_shadows = true,
                                                         .layers = 1 | cast_alone}}, 2);

    const cog_joint bones[] = {{"hips", nullptr, {{}, {0, 0, 0, 1}, {1, 1, 1}}},
                               {"arm", "hips", {{1, 1, 0}, QUARTER_TURN, {1, 1, 1}}}};
    const cog_skeleton skeleton = create_skeleton(bones, 2);
    const cog_skin_joint bound = {"arm", cog_mat4_identity(), {{0, 0, 0}, {1, 2, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
    const cog_mesh mesh = make_figure(0), widened = make_figure(1);
    const cog_entity character =
        create_character(scene_world, (cog_entity){}, (cog_transform){{-4, 0, 0}, unturned, unscaled}, skeleton);
    const cog_entity skinned = put_figure((cog_transform){{}, unturned, unscaled}, mesh);
    put(scene_world, skinned, scene_api->node_component(), &(cog_node){.parent = character});
    put(scene_world, skinned, mesh_anim_api->skin_component(), &skin);
    const cog_transform right = {{3, 0, 0}, unturned, unscaled};
    const cog_entity morphed = put_figure(right, mesh);
    CHECK(mesh_anim_api->morph_set_weight(scene, morphed, "Wide", 1));
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    CHECK(settle_shader(lit) && step_until_dispatch_ready() && settle_shader(lit));
    static uint8_t moved[target_width * target_height * 4], by_hand[sizeof moved], unmoved[sizeof moved];
    CHECK(read_whole_target(moved));

    destroy_entity(scene_world, skinned);
    destroy_entity(scene_world, morphed);
    CHECK(read_whole_target(unmoved)); // no shadow at all
    CHECK(count_other_pixels(moved, unmoved, 2) > 1000);
    const cog_entity turned = put_figure((cog_transform){{-3, 1, 0}, QUARTER_TURN, unscaled}, mesh),
                     wide = put_figure(right, widened);
    CHECK(read_whole_target(by_hand));
    CHECK(has_same_pixels(moved, by_hand, 2));
    // And as neither was moved.
    put(scene_world, turned, scene_api->transform_component(), &(cog_transform){{-4, 0, 0}, unturned, unscaled});
    put(scene_world, wide, scene_api->mesh_component(), &mesh);
    CHECK(read_whole_target(unmoved));
    CHECK(count_other_pixels(moved, unmoved, 2) > 1000);
}

BODY(check_shadows)

TEST_CHILD(casts_moved) {
    compose_moving();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_check_shadows);
}

TEST(a_shadow_has_its_characters_pose_and_its_meshs_shape_where_the_camera_does_not_show_them) {
    struct test_child child;
    SPAWN(casts_moved, &child);
    check_child(&child);
}

// ---- which maps are kept

// A character at x whose figure its hips hold and a lamp over it, in whose map it is alone, above a floor.
static cog_entity put_lit_character(float x, cog_skeleton skeleton, cog_mesh mesh, cog_entity *figure) {
    const cog_skin_joint bound = {"hips", cog_mat4_identity(), {{0, 0, 0}, {1, 2, 0}}};
    const cog_skin skin =
        mesh_anim_api->skin_create(core_api->new_resource_id(), &(cog_skin_desc){skeleton, &bound, 1});
    const cog_entity character =
        create_character(scene_world, (cog_entity){}, (cog_transform){{x, 0, -20}, unturned, unscaled}, skeleton);
    *figure = put_shape((cog_transform){{}, unturned, unscaled}, mesh, (cog_material){});
    put(scene_world, *figure, scene_api->node_component(), &(cog_node){.parent = character});
    put(scene_world, *figure, mesh_anim_api->skin_component(), &skin);
    put_shape((cog_transform){{x, -1, -20}, unturned, unscaled}, scene_api->mesh_get("cog:meshes/cube"),
              (cog_material){});
    const cog_transform above = {{x, 5, -20}, cog_quat_from_euler(-1.57079633f, 0, 0), unscaled};
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&above, &(cog_light){.type = COG_LIGHT_SPOT, .range = 8, .outer_angle = .6f,
                                                           .cast_shadows = true, .layers = 1 | cast_alone}}, 2);
    return character;
}

static void keep_maps(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .8f, .far_plane = 50});
    const cog_joint bone = {"hips", nullptr, {{}, {0, 0, 0, 1}, {1, 1, 1}}};
    const cog_skeleton skeleton = create_skeleton(&bone, 1);
    const cog_mesh mesh = make_figure(0);
    cog_entity figures[2], characters[2];
    for (int i = 0; i < 2; i++) characters[i] = put_lit_character(i ? 6 : -6, skeleton, mesh, &figures[i]);
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    CHECK(step_until_shader_ready(lit) && step_until_dispatch_ready() && step_until_shader_ready(lit));
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_MAPS("nothing", 0, 2);

    // One that plays, after one that stands still, both posed for one view.
    const cog_motion_track sways = {"hips", COG_MOTION_TRACK_MOVE, false, 2, (const float[]){0, 1},
                                    (const float[]){0, 0, 0, 1, 0, 0}};
    const cog_motion swaying =
        mesh_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){skeleton, &sways, 1});
    CHECK(mesh_anim_api->motion_play(scene, characters[1], nullptr, swaying, COG_MOTION_LOOP, 0));
    CHECK(platform_api->test_step());
    for (int i = 0; i < 3; i++) CHECK_MAPS("a motion that plays", 1, 1);
    CHECK(mesh_anim_api->motion_set_speed(scene, characters[1], nullptr, 0));
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_MAPS("the motion held", 0, 2);

    // And a face, here a side.
    CHECK_DRAWN_AGAIN(1, 2, CHECK(mesh_anim_api->morph_set_weight(scene, figures[0], "Wide", .5f));
                      CHECK(platform_api->test_step() && step_until_variants_ready());
                      CHECK(platform_api->test_step() && platform_api->test_step());
                      CHECK(mesh_anim_api->morph_set_weight(scene, figures[0], "Wide", .6f)));
    // And one that the camera does not show, so that the map alone has it moved.
    put(scene_world, figures[0], scene_api->visibility_component(), &(cog_visibility){true, cast_alone});
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_DRAWN_AGAIN(1, 2, CHECK(mesh_anim_api->morph_set_weight(scene, figures[0], "Wide", .7f)));
}

BODY(keep_maps)

TEST_CHILD(keeps_maps) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_keep_maps);
}

TEST(a_shadows_map_is_drawn_again_while_a_character_or_a_face_in_it_moves_and_kept_while_they_do_not) {
    struct test_child child;
    SPAWN(keeps_maps, &child);
    check_child(&child);
}
