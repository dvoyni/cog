// Which shadow maps are drawn again and which are kept (architecture.md, Scene, Shadows), in children stepping a
// cog_test_run on headless, by the two counts of a frame: each change that shows in a map, those that do not, what is
// drawn in every frame, and the layers that lamps keep. What mesh_anim moves and a terrain's land are in their own
// tests, and two cameras' pictures, by pixels, in shadow_tests.c.

#include "cog.h"
#include "kept_maps.h"
#include "run.h"
#include "scene/builtin/shadows.h"
#include "test.h"

static const cog_light asking = {
    .type = COG_LIGHT_SPOT, .intensity = 1, .range = 10, .outer_angle = .7f, .cast_shadows = true};

static cog_entity add_light(cog_vec3 position, cog_light light) {
    const cog_transform transform = {position, cog_quat_from_euler(-1.57079633f, 0, 0), {1, 1, 1}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                       (const void *const[]){&transform, &light}, 2);
}

static cog_entity add_mesh(cog_mesh mesh, cog_vec3 position, float size) {
    const cog_transform transform = {position, cog_quat_identity(), {size, size, size}};
    return make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                       (const void *const[]){&transform, &mesh}, 2);
}

static void turn_camera(float angle) {
    transform_of(scene_world, scene_camera)->rotation = cog_quat_from_euler(0, angle, 0);
}

static cog_mesh make_triangle(float size) {
    const cog_vec3 corners[] = {{-size, 0, 0}, {size, 0, 0}, {0, 0, size}};
    return scene_api->mesh_create(core_api->new_resource_id(),
                                  (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners), (cog_bytes){});
}

static cog_material make_material(const char *shader, float alpha_cutoff) {
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = gfx_api->shader_get(shader), .alpha_cutoff = alpha_cutoff});
}

// A lamp at -10 and one at 10 m, each over a cube, seen from the middle 50 m off, both maps kept.
static cog_entity lamps[2], cubes[2];

static void make_lamps(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_inspect(true);
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = .8f, .far_plane = 300});
    for (int i = 0; i < 2; i++) {
        const float x = i ? 10 : -10;
        lamps[i] = add_light((cog_vec3){x, 5, -50}, asking);
        cubes[i] = add_mesh(scene_api->mesh_get("cog:meshes/cube"), (cog_vec3){x, 0, -50}, 2);
    }
    // The second time for the variants that the maps ask for.
    for (int i = 0; i < 2; i++)
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_MAPS("nothing", 0, 2);
}

// What a game's own subscriber draws the first cube's row with.
static uint32_t given_number;

static void give_number(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    for (uint32_t i = 0; given_number && i < draw->entity_count; i++)
        if (same_entity(draw->entities[i], cubes[0]))
            *scene_api->drawing_add(draw->scene, &(cog_scene_drawing){.entity = i, .count = 1}) = given_number;
}

static void changing_things(void) {
    make_lamps();
    given_number = 1;
    CHECK(platform_api->test_step() && step_until_variants_ready() && platform_api->test_step());
    CHECK_DRAWN_AGAIN(1, 2, given_number = 2);
    given_number = 0;
    CHECK(platform_api->test_step() && platform_api->test_step());
    const cog_component mesh = scene_api->mesh_component(), material = scene_api->material_component();
    CHECK_DRAWN_AGAIN(1, 2, transform_of(scene_world, lamps[0])->position.y = 6);
    CHECK_DRAWN_AGAIN(1, 2, write_light(lamps[0])->range = 12);
    CHECK_DRAWN_AGAIN(1, 2, write_light(lamps[0])->outer_angle = .8f);
    CHECK_DRAWN_AGAIN(1, 2, transform_of(scene_world, cubes[0])->position.x += .01f);
    cog_entity added = {};
    CHECK_DRAWN_AGAIN(1, 2, added = add_mesh(make_triangle(1), (cog_vec3){-10, 2, -50}, 1));
    const cog_mesh triangle = mesh_of(scene_world, added), other = make_triangle(1);
    CHECK_DRAWN_AGAIN(1, 2, put(scene_world, added, mesh, &other));
    put(scene_world, added, mesh, &triangle);
    const cog_vec3 corners[] = {{-2, 0, 0}, {2, 0, 0}, {0, 0, 2}};
    CHECK_DRAWN_AGAIN(1, 2, scene_api->mesh_update(triangle, COG_BYTES(corners), (cog_bytes){}));
    // Without a cutoff what a material holds is not in a map, and with one it is, and so is a tint.
    const cog_material whole = make_material("cog:shaders/unlit", 0), cut = make_material("cog:shaders/unlit", .5f);
    const float clear[] = {1, 1, 1, .2f};
    CHECK_DRAWN_AGAIN(1, 2, put(scene_world, added, material, &whole);
                      CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
                      transform_of(scene_world, added)->position.y += .01f);
    scene_api->material_set_var(whole, "base_color", clear, 4);
    put(scene_world, added, scene_api->tint_component(), &(cog_tint){{255, 0, 0, 255}});
    CHECK_MAPS("the values of a material without a cutoff", 0, 2);
    put(scene_world, added, material, &cut);
    CHECK(platform_api->test_step() && step_until_variants_ready());
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_DRAWN_AGAIN(1, 2, put(scene_world, added, material, &whole)); // with both drawn by before
    CHECK_DRAWN_AGAIN(1, 2, put(scene_world, added, material, &cut));
    CHECK_DRAWN_AGAIN(1, 2, scene_api->material_set_var(cut, "base_color", clear, 4));
    CHECK_DRAWN_AGAIN(1, 2, put(scene_world, added, scene_api->tint_component(), &(cog_tint){{255, 0, 0, 9}}));
    CHECK_DRAWN_AGAIN(1, 2, destroy_entity(scene_world, added));

    // What it is lit by, and not where.
    write_light(lamps[0])->intensity = 3;
    write_light(lamps[0])->color = (cog_vec3){1, .5f, 0};
    CHECK_MAPS("the light's brightness and colour", 0, 2);

    // A level that the camera is near enough for, and one that fades in as it comes nearer.
    const cog_mesh_lods lods = scene_api->mesh_lods_create(
        core_api->new_resource_id(),
        (cog_mesh_lod[]){{scene_api->mesh_get("cog:meshes/sphere")}, {scene_api->mesh_get("cog:meshes/cube"), 20}}, 2);
    put(scene_world, cubes[0], mesh, nullptr);
    put(scene_world, cubes[0], scene_api->mesh_lods_component(), &lods);
    CHECK(platform_api->test_step() && step_until_variants_ready() && platform_api->test_step());
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_MAPS("a list of levels", 0, 2);
    uint32_t fading_count = 0;
    for (int i = 0; i < 30; i++) {
        transform_of(scene_world, scene_camera)->position.z--;
        CHECK(platform_api->test_step());
        const double drawn = find_metric("cog.scene.shadow_maps").value;
        CHECK(has_maps("a step nearer", (uint32_t)drawn, 2 - (uint32_t)drawn, __FILE__, __LINE__) && drawn <= 1);
        fading_count += drawn == 1;
    }
    CHECK(fading_count > 4); // by how much of it has come, not by its meshes alone
}

BODY(changing_things)

static void turning_cards(void) {
    make_lamps();
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    put(scene_world, cubes[0], scene_api->mesh_component(), &quad);
    static const char *const features[] = {"FACE_CAMERA", "FACE_CAMERA_FULLY"};
    for (int i = 0; i < 2; i++) {
        const cog_material card = scene_api->material_create(
            core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit"),
                                                              .features = &features[i],
                                                              .feature_count = 1});
        put(scene_world, cubes[0], scene_api->material_component(), &card);
        CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));
        CHECK(platform_api->test_step() && step_until_variants_ready());
        CHECK(platform_api->test_step() && platform_api->test_step());
        CHECK_MAPS("a card", 0, 2);
        CHECK_DRAWN_AGAIN(1, 2, transform_of(scene_world, scene_camera)->position.x += .5f);
        // Its roll turns the second alone.
        CHECK_DRAWN_AGAIN(i, 2, transform_of(scene_world, scene_camera)->rotation = cog_quat_from_euler(0, 0, .2f));
        transform_of(scene_world, scene_camera)->rotation = cog_quat_identity();
    }
}

BODY(turning_cards)

static void compose_kept(void) {
    test_register_headless();
    cog_shadows_register();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
}

TEST_CHILD(changes_things) {
    compose_kept();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, give_number, nullptr);
    run_offscreen(body_changing_things);
}

TEST(a_map_is_drawn_again_for_each_change_that_shows_in_it_and_kept_for_any_other) {
    struct test_child child;
    SPAWN(changes_things, &child);
    check_child(&child);
}

TEST_CHILD(turns_kept_cards) {
    compose_kept();
    run_offscreen(body_turning_cards);
}

TEST(a_map_that_shows_a_card_is_drawn_again_as_the_cameras_move_turns_it_and_as_its_roll_does_one_fully_turned) {
    struct test_child child;
    SPAWN(turns_kept_cards, &child);
    check_child(&child);
}

// ---- which map is whose

static uint32_t get_map_layer(cog_entity light) {
    uint32_t pass_count, light_count;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    const gpu_shadows *values = passes[pass_count - 1].bindings[4].data.ptr;
    const cog_entity *visible = scene_api->get_visible_lights(scene, scene_camera, &light_count);
    for (uint32_t i = 0; i < light_count; i++)
        if (same_entity(visible[i], light)) return values->lights[i] & 0xffff;
    return 0;
}

static void changing_lights(void) {
    make_lamps();
    const uint32_t layer = get_map_layer(lamps[1]);
    // The camera turns until it sees the last alone, whose map stays where it is, and back.
    turn_camera(-.9f);
    CHECK_MAPS("the camera turned to the last lamp", 0, 1);
    CHECK_EQ_UINT(layer, get_map_layer(lamps[1]));
    turn_camera(0);
    CHECK_MAPS("the camera turned back", 0, 2);

    // A shadow that fades keeps its map, and one that takes its place draws its own.
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.most_spots = 2;
    scene_api->set_shadow_settings(&settings);
    CHECK_MAPS("places for two", 0, 2);
    const cog_entity larger = add_light((cog_vec3){0, 5, -20}, asking);
    add_mesh(scene_api->mesh_get("cog:meshes/cube"), (cog_vec3){0, 0, -20}, 2);
    int frames = 0;
    do {
        CHECK(platform_api->test_step() && ++frames < 60);
        if (!get_map_layer(larger)) CHECK(has_maps("a shadow's fade", 0, 2, __FILE__, __LINE__));
    } while (!get_map_layer(larger));
    CHECK(frames > 5);
    CHECK(has_maps("another lamp in its place", 1, 1, __FILE__, __LINE__));
    CHECK(platform_api->test_step());
    CHECK_MAPS("another lamp, still", 0, 2);

    // A place more, whose layer has the array made anew, and a bias, whose pipelines each map asks for.
    CHECK_DRAWN_AGAIN(3, 3, settings.most_spots = 3; scene_api->set_shadow_settings(&settings));
    settings.slope_bias = 2;
    scene_api->set_shadow_settings(&settings);
    CHECK_MAPS("a bias", 3, 0);
    CHECK(step_until_variants_ready() && platform_api->test_step() && platform_api->test_step());
    CHECK_MAPS("a bias, still", 0, 3);

    // Maps made anew, and lost.
    CHECK_DRAWN_AGAIN(3, 3, settings.spot_size = 256; scene_api->set_shadow_settings(&settings));
    platform_api->test_lose_device();
    frames = 0;
    do CHECK(platform_api->test_step() && ++frames < 60);
    while (!find_metric("cog.scene.shadow_maps").value && !find_metric("cog.scene.shadow_maps_kept").value);
    CHECK(has_maps("a lost device", 3, 0, __FILE__, __LINE__));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")) && step_until_variants_ready());
    CHECK(platform_api->test_step() && platform_api->test_step());
    CHECK_MAPS("a lost device, still", 0, 3);
}

BODY(changing_lights)

TEST_CHILD(changes_lights) {
    compose_kept();
    run_offscreen(body_changing_lights);
}

TEST(a_lamp_keeps_its_layer_as_the_camera_turns_and_its_map_as_it_fades_and_another_in_its_place_has_its_own) {
    struct test_child child;
    SPAWN(changes_lights, &child);
    check_child(&child);
}

// ---- what is drawn in every frame

static const char own_wgsl[] = "#include cog:wgsl/scene\n"
                               "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) at: vec3f) -> "
                               "@builtin(position) vec4f {\n"
                               "    return scene.projection * scene.view * cog_world(i) * vec4f(at, 1.0);\n"
                               "}\n"
                               "@fragment fn fs_color() -> @location(0) vec4f { return vec4f(1.0); }\n";

static void drawing_always(void) {
    make_lamps();
    // A sun's map goes with the camera, by whole texels of 5 cm or more, and the lamps' do not.
    const cog_entity sun = add_light((cog_vec3){}, (cog_light){.type = COG_LIGHT_DIRECTIONAL, .cast_shadows = true});
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.cascades = 1;
    settings.camera.distance = 100;
    scene_api->set_shadow_settings(&settings);
    CHECK_DRAWN_AGAIN(1, 3, );
    for (int i = 0; i < 3; i++) {
        transform_of(scene_world, scene_camera)->position.x += .5f;
        CHECK_MAPS("the camera's move", 1, 2);
    }
    // With two cameras it is drawn for each.
    const cog_camera second = {.fov_y = .8f, .far_plane = 300, .order = 1};
    const cog_transform aside = {{3, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_entity other = make_entity(
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&aside, &second}, 2);
    for (int i = 0; i < 3; i++) CHECK_MAPS("a second camera", 2, 2);
    CHECK_DRAWN_AGAIN(1, 3, destroy_entity(scene_world, other));
    write_light(sun)->cast_shadows = false;
    settings.unused_time = 0;
    scene_api->set_shadow_settings(&settings);
    CHECK_MAPS("no sun", 0, 2);
    CHECK_DRAWN_AGAIN(1, 3, write_light(sun)->cast_shadows = true); // since its maps were let go of
    write_light(sun)->cast_shadows = false;
    CHECK_MAPS("no sun again", 0, 2);

    settings.always_redraw = true;
    scene_api->set_shadow_settings(&settings);
    for (int i = 0; i < 3; i++) CHECK_MAPS("always_redraw", 2, 0);
    settings.always_redraw = false;
    scene_api->set_shadow_settings(&settings);
    CHECK_DRAWN_AGAIN(2, 2, );

    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0);
    const cog_material own =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    add_mesh(scene_api->mesh_get("cog:meshes/cube"), (cog_vec3){-10, -3, -50}, 2); // which shows its shadow
    put(scene_world, cubes[0], scene_api->material_component(), &own);
    CHECK(step_until_shader_ready(shader));
    for (int i = 0; i < 3; i++) CHECK_MAPS("a shader of the game's own", 1, 1);
}

BODY(drawing_always)

TEST_CHILD(draws_always) {
    compose_kept();
    run_offscreen(body_drawing_always);
}

TEST(a_suns_map_that_moves_or_that_two_cameras_share_one_with_a_games_own_shader_and_all_by_setting_are_drawn_always) {
    struct test_child child;
    SPAWN(draws_always, &child);
    check_child(&child);
}
