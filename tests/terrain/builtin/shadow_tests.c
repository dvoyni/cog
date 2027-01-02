// Land's shadows (architecture.md, Scene, Shadows), each test in a child stepping an offscreen cog_test_run, by pixels:
// land alone, in whose picture each place is in shadow where a ray of raycast's toward the light meets the land and as
// bright as with no shadows where none does, from a sun at every choice of levels, under an orthographic camera, from a
// lamp and after a change; by a shader of the game's own too; and none where shadows do not reach. Then a roof of four
// terrains with no light through it but by a hole that is cut and closed. And slopes that face the sun on land of
// kilometres, with maps of 16 bits. And on headless, by the count of maps drawn, which changes of land a map shows.

#include "run.h"
#include "scene/builtin/kept_maps.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>

typedef uint8_t picture[target_width * target_height * 4];

static picture shown, hidden, uncast; // with shadows, with the light that casts hidden, and with its casting none

static cog_entity light; // that casts

static bool settle_land(void) {
    return settle_shader(gfx_api->shader_get("cog:shaders/terrain"));
}

static void set_light(bool is_visible, bool is_casting) {
    put(scene_world, light, scene_api->visibility_component(), &(cog_visibility){is_visible, 1});
    ((cog_light *)ecs_api->entity_write(scene_world, light, scene_api->light_component()))->cast_shadows = is_casting;
}

static bool read_without_shadows(void) {
    set_light(true, false);
    if (!settle_land() || !read_whole_target(uncast)) return false;
    set_light(false, false);
    if (!read_whole_target(hidden)) return false;
    set_light(true, true);
    return true;
}

static bool read_shown(void) {
    return platform_api->test_step() && settle_land() && read_whole_target(shown);
}

static void add_light(cog_transform place, cog_light value) {
    light = make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                                scene_api->visibility_component()},
                        (const void *const[]){&place, &value, &(cog_visibility){true, 1}}, 3);
}

// A sun that shines toward +x from degrees up.
static cog_quat turn_sun(float degrees) {
    return cog_quat_from_euler(-cog_deg_to_rad(degrees), -pi / 2, 0);
}

static void make_lit_scene(float sun_degrees) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){.05f, .05f, .05f});
    add_light((cog_transform){{}, turn_sun(sun_degrees), {1, 1, 1}},
              (cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 3});
}

static void set_camera(cog_transform place, cog_camera camera) {
    *transform_of(scene_world, scene_camera) = place;
    put(scene_world, scene_camera, scene_api->camera_component(), &camera);
}

static void set_levels(cog_scene_level_choice choice) {
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.level_choice = choice;
    scene_api->set_shadow_settings(&settings);
}

static void compose_shadowed(void) {
    test_register_builtins();
    cog_shadows_register();
    cog_terrain_builtin_register();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    scene_inspect(true);
}

// ---- hills

static uint16_t raise_hills_at_border(uint32_t x, uint32_t z) {
    // The land is highest on its border toward the sun, which so shines on it from below alone. Its hill stands free.
    const float across = (float)x / 12, side = ((float)x - 75) / 8, depth = ((float)z - 50) / 8;
    return (uint16_t)(1024 * (5 + 12 * expf(-across * across) + 16 * expf(-side * side - depth * depth)));
}

// A hill more, before which the sun shone.
static float raise_second_hill(int32_t x, int32_t z, float height) {
    const float side = ((float)x - 20) / 6, depth = ((float)z - 15) / 6;
    return height + 14 * expf(-side * side - depth * depth);
}

// Whether the land keeps the light from position, by a ray to it.
static bool is_kept_out(cog_vec3 position) {
    const cog_transform *place = transform_of(scene_world, light);
    const bool is_sun =
        ((const cog_light *)ecs_api->entity_read(scene_world, light, scene_api->light_component()))->type ==
        COG_LIGHT_DIRECTIONAL;
    const cog_vec3 to_light = is_sun ? cog_quat_rotate(place->rotation, (cog_vec3){0, 0, 1})
                                     : cog_vec3_sub(place->position, position);
    cog_terrain_hit hit;
    return terrain_api->raycast(scene_world, (cog_ray){position, cog_vec3_normalize(to_light)}, &hit) &&
           (is_sun || hit.distance < cog_vec3_length(to_light));
}

// Where the picture is looked at: every 16th pixel across and 8th down.
constexpr int32_t place_count = target_width / 16 * (target_height / 8);
typedef enum place_kind { UNCLEAR, LIT, SHADOWED } place_kind;
static place_kind places[place_count];

static cog_vec2 get_place_pixel(int32_t place) {
    return (cog_vec2){(float)(place % (target_width / 16) * 16) + 8.5f,
                      (float)(place / (target_width / 16) * 8) + 4.5f};
}

// Finds what each place should be: unclear off the land, by a shadow's edge and where the light shines along the land.
static void find_places(void) {
    for (int32_t i = 0; i < place_count; i++) {
        places[i] = UNCLEAR;
        const cog_vec2 pixel = get_place_pixel(i);
        cog_ray ray;
        cog_terrain_hit hit;
        if (!scene_api->camera_get_ray(scene, scene_camera, pixel, &ray) ||
            !terrain_api->raycast(scene_world, ray, &hit))
            continue;
        const int32_t x = (int32_t)pixel.x, y = (int32_t)pixel.y;
        if (pixel_in(uncast, x, y)[0] < pixel_in(hidden, x, y)[0] + 20) continue;
        uint32_t kept_count = 0, near_count = 0;
        static const cog_vec2 apart[] = {{0, 0}, {-3, 0}, {3, 0}, {0, -1.5f}, {0, 1.5f}};
        for (uint32_t near = 0; near < 5; near++) {
            const cog_terrain_point point =
                get_point(scene_world, hit.point.position.x + apart[near].x, hit.point.position.z + apart[near].y);
            if (is_nowhere(point)) continue;
            near_count++;
            kept_count += is_kept_out(cog_vec3_add(point.position, cog_vec3_scale(point.normal, .05f)));
        }
        if (!kept_count) places[i] = LIT;
        else if (kept_count == near_count) places[i] = SHADOWED;
    }
}

// Checks each place of shown against what find_places found, at least least of them in shadow and as many lit.
static void check_places(uint32_t least) {
    uint32_t lit_count = 0, shadowed_count = 0;
    for (int32_t i = 0; i < place_count; i++) {
        if (places[i] == UNCLEAR) continue;
        const int32_t x = (int32_t)get_place_pixel(i).x, y = (int32_t)get_place_pixel(i).y;
        const bool is_lit = places[i] == LIT;
        lit_count += is_lit, shadowed_count += !is_lit;
        const uint8_t *is = pixel_in(shown, x, y), *wanted = pixel_in(is_lit ? uncast : hidden, x, y);
        char message[96];
        snprintf(message, sizeof message, "pixel %d, %d is %u, not %u as where it is %s", x, y, is[0], wanted[0],
                 is_lit ? "lit" : "in shadow");
        CHECK(test_check(probe_near(is, wanted, 2), __FILE__, __LINE__, message));
    }
    char message[64];
    snprintf(message, sizeof message, "%u places are in shadow and %u lit", shadowed_count, lit_count);
    CHECK(test_check(lit_count >= least && shadowed_count >= least, __FILE__, __LINE__, message));
}

// As cog's terrain shader draws a land with no grounds, by a game's own.
static const char own_wgsl[] =
    "#include cog:wgsl/terrain\n"
    "#include cog:wgsl/lighting\n" LAND_WGSL
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let surface = CogSurface(in.at, cog_terrain_normal(in.i, in.at), vec3f(1.0), 0.0, 1.0, 1.0);\n"
    "    return vec4f(cog_lighting(surface, cog_layers(in.i)), 1.0);\n"
    "}\n";

// How many patches of land, and things beside them, the last frame's pass at index drew.
static uint32_t count_drawn(uint32_t index) {
    uint32_t pass_count, drawn_count = 0;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    for (uint32_t i = 0; index < pass_count && i < passes[index].draw_count; i++)
        drawn_count += passes[index].draws[i].instance_count;
    return drawn_count;
}

static void check_hills(void) {
    redraw_every_map();
    make_lit_scene(20);
    const cog_camera wide = {.fov_y = .6f, .far_plane = 300};
    const cog_transform above = {{0, 45, 80}, cog_quat_from_euler(-.5f, 0, 0), {1, 1, 1}};
    set_camera(above, wide);
    // Nothing else is there, of several levels in the picture.
    const cog_entity land = show_terrain(scene_world, (cog_entity){}, (cog_vec3){-64, 0, -64},
                                         create_terrain((cog_terrain_desc){.squares = 128, .grid_step = 1, .lowest = 0,
                                                                           .highest = 64}, raise_hills_at_border));
    // By a material that shows it from above alone, though its border toward the sun casts by its other face.
    const cog_gfx_shader terrain_shader = gfx_api->shader_get("cog:shaders/terrain");
    const cog_material culled = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = terrain_shader, .cull = COG_GFX_CULL_BACK});
    put(scene_world, land, scene_api->material_component(), &culled);
    CHECK(settle_land() && step_until_drawn(land));
    CHECK(read_without_shadows());
    find_places();
    for (int choice = COG_SCENE_LEVEL_FADING; choice <= COG_SCENE_LEVEL_SIMPLEST; choice++) {
        set_levels((cog_scene_level_choice)choice);
        CHECK(read_shown());
        check_places(50);
    }
    set_levels(COG_SCENE_LEVEL_FADING);
    // The first two maps in which there is land, each of its own part of it alone.
    const uint32_t near_count = count_drawn(0), far_count = count_drawn(1);
    CHECK(near_count && near_count < far_count / 2);

    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), own_wgsl, nullptr, 0);
    const cog_material own =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    static picture by_own;
    put(scene_world, land, scene_api->material_component(), &own);
    CHECK(platform_api->test_step() && settle_shader(shader) && read_whole_target(by_own));
    CHECK(has_same_pixels(by_own, shown, 3)); // 3 on macOS, at a crest
    put(scene_world, land, scene_api->material_component(), &culled);

    // The land begins farther off.
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.camera.distance = 30;
    scene_api->set_shadow_settings(&settings);
    CHECK(read_shown());
    CHECK(has_same_pixels(shown, uncast, 1));
    settings.camera.distance = 500;
    settings.spot_fade_time = 0; // a lamp's shadow, below
    scene_api->set_shadow_settings(&settings);

    // In the very next frame.
    CHECK(read_shown());
    change_area(scene_world, (cog_terrain_area){0, -5, 40, 40}, raise_second_hill);
    CHECK(read_whole_target(shown));
    CHECK(read_without_shadows());
    find_places();
    check_places(50);

    set_camera((cog_transform){{0, 60, 60}, cog_quat_from_euler(-.8f, 0, 0), {1, 1, 1}},
               (cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 50, .far_plane = 200});
    CHECK(read_without_shadows());
    find_places();
    CHECK(read_shown());
    check_places(50);

    set_camera(above, wide);
    destroy_entity(scene_world, light);
    add_light((cog_transform){{-25, 30, 25}, cog_quat_from_euler(-.55f, -.8f, 0), {1, 1, 1}},
              (cog_light){.type = COG_LIGHT_SPOT, .intensity = 20000, .range = 120, .inner_angle = .7f,
                          .outer_angle = .75f});
    CHECK(read_without_shadows());
    find_places();
    CHECK(read_shown());
    check_places(20);
}

BODY(check_hills)

TEST_CHILD(casts_hills) {
    compose_shadowed();
    run_offscreen(body_check_hills);
}

TEST(land_is_in_its_own_shadow_where_a_ray_to_the_light_meets_it_and_nowhere_else_and_so_after_a_change) {
    struct test_child child;
    SPAWN(casts_hills, &child);
    check_child(&child);
}

// ---- a roof

static int32_t roof_x, roof_z; // the point of the grid at the corner of the terrain being made

// Rugged by up to a metre, so that two levels that did not meet would leave a gap as high, and nowhere as steep as the
// sun stands: a square seen edge on from it is put back by its bias without end. The same on a shared edge.
static uint16_t raise_roof(uint32_t x, uint32_t z) {
    uint32_t mixed = (uint32_t)(roof_x + (int32_t)x) * 0x9e3779b1u ^ (uint32_t)(roof_z + (int32_t)z) * 0x85ebca77u;
    mixed ^= mixed >> 15;
    return (uint16_t)((mixed * 0xc2b2ae3du >> 16) / 10);
}

static void check_roof(void) {
    make_lit_scene(60);
    const cog_camera wide = {.fov_y = .7f, .far_plane = 200};
    set_camera((cog_transform){{0, 60, 0}, cog_quat_from_euler(-pi / 2, 0, 0), {1, 1, 1}}, wide);
    const cog_mesh cube = scene_api->mesh_get("cog:meshes/cube");
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->mesh_component()},
                (const void *const[]){&(cog_transform){{0, -11, 0}, cog_quat_identity(), {400, 2, 400}}, &cube}, 2);
    cog_entity roofs[4];
    for (int i = 0; i < 4; i++) {
        roof_x = i & 1 ? 0 : -64, roof_z = i & 2 ? 0 : -64;
        roofs[i] = show_terrain(scene_world, (cog_entity){}, (cog_vec3){(float)roof_x, 0, (float)roof_z},
                            create_terrain((cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = 0, .highest = 10,
                                                              .holes = true}, raise_roof));
    }
    CHECK(settle_land() && settle_shader(gfx_api->shader_get("cog:shaders/lit")));
    for (int i = 0; i < 4; i++) CHECK(step_until_drawn(roofs[i]));
    // Under the roof, all of the picture the floor. Its squares double in size 9 m from the camera, so that of its
    // parts of 32 m the one over it alone is of the finest level, and three others, across the edges of terrains and
    // within one, meet it over the picture.
    scene_api->set_detail(.2f);
    set_camera((cog_transform){{-14, -3, 10}, cog_quat_from_euler(-.7f, 0, 0), {1, 1, 1}}, wide);
    CHECK(read_without_shadows() && read_shown());
    CHECK(has_same_pixels(shown, hidden, 2));

    // A hole across the edge of two, through which the sun shines at 60 degrees, and the next frame has it.
    const cog_terrain_area hole = {-14, -3, 7, 7};
    fill_area(scene_world, hole, COG_TERRAIN_HOLE);
    CHECK(read_whole_target(shown));
    cog_vec2 pixel;
    const float across = 10.5f / tanf(cog_deg_to_rad(60));
    CHECK(scene_api->camera_get_target_pixel(scene, scene_camera, (cog_vec3){-11 + across, -10, 0}, &pixel));
    CHECK(probe_near(pixel_in(shown, (int32_t)pixel.x, (int32_t)pixel.y),
                     pixel_in(uncast, (int32_t)pixel.x, (int32_t)pixel.y), 2));
    // And no more than the hole lets through: 9 m a side, and a metre more where its edge is soft.
    uint32_t lit_count = 0;
    for (int32_t z = -20; z < 20; z++)
        for (int32_t x = -20; x < 20; x++) {
            if (!scene_api->camera_get_target_pixel(scene, scene_camera,
                                                    (cog_vec3){(float)x + .5f, -10, (float)z + .5f}, &pixel))
                continue;
            lit_count += !probe_near(pixel_in(shown, (int32_t)pixel.x, (int32_t)pixel.y),
                                     pixel_in(hidden, (int32_t)pixel.x, (int32_t)pixel.y), 2);
        }
    CHECK(lit_count > 30 && lit_count <= 121);
    fill_area(scene_world, hole, .5f);
    CHECK(read_whole_target(shown));
    CHECK(has_same_pixels(shown, hidden, 2));
}

BODY(check_roof)

TEST_CHILD(casts_roof) {
    compose_shadowed();
    run_offscreen(body_check_roof);
}

TEST(no_light_comes_through_land_where_its_terrains_and_its_levels_meet_but_through_a_hole_from_the_next_frame_on) {
    struct test_child child;
    SPAWN(casts_roof, &child);
    check_child(&child);
}

// ---- wide land

static uint16_t raise_slope(uint32_t x, uint32_t) {
    return (uint16_t)(200 * (x < 256 ? 10 : x < 280 ? 10 + 8 * (x - 256) : 202));
}

static void check_wide(void) {
    redraw_every_map();
    make_lit_scene(40);
    set_camera((cog_transform){{-3, 16, 0}, cog_quat_from_euler(.2f, -pi / 2, 0), {1, 1, 1}},
               (cog_camera){.fov_y = .9f, .far_plane = 2000});
    cog_shadow_settings settings = scene_api->get_shadow_settings();
    settings.depth_bits = 16;
    scene_api->set_shadow_settings(&settings);
    // 4 km, with a slope of 45 degrees across its middle, all that is seen.
    const cog_entity land = show_terrain(scene_world, (cog_entity){}, (cog_vec3){-2048, 0, -2048},
                                         create_terrain((cog_terrain_desc){.squares = 512, .grid_step = 8, .lowest = 0,
                                                                           .highest = 327.675f}, raise_slope));
    CHECK(settle_land() && step_until_drawn(land));
    for (float degrees = 40; degrees <= 50; degrees += 10) {
        transform_of(scene_world, light)->rotation = turn_sun(degrees);
        CHECK(read_without_shadows() && read_shown());
        CHECK(pixel_in(uncast, 320, 100)[0] > pixel_in(hidden, 320, 100)[0] + 100);
        CHECK(count_drawn(0) && count_drawn(1));
        // A step of theirs is some 7 mm here, by which a few rows are darker by less than can be seen.
        CHECK(has_same_pixels(shown, uncast, 8));
    }
}

BODY(check_wide)

TEST_CHILD(casts_wide) {
    compose_shadowed();
    run_offscreen(body_check_wide);
}

TEST(a_slope_that_faces_the_sun_on_land_of_kilometres_has_no_stripes_to_be_seen_by_maps_of_16_bits) {
    struct test_child child;
    SPAWN(casts_wide, &child);
    check_child(&child);
}

// ---- which maps are kept

static uint16_t lay_flat(uint32_t, uint32_t) {
    return 32768;
}

// Shows land of 64 m from x on, in patches of so many squares, and waits until the lamp's map has it.
static void show_kept_land(float x, uint32_t patch_squares, cog_entity *land) {
    static const uint8_t weights[65 * 65 * 4] = {255};
    static const uint32_t grounds[] = {0, 1};
    *land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){x, 0, -32},
        create_terrain((cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = -8, .highest = 8,
                                          .patch_squares = patch_squares, .splat_maps = {weights},
                                          .splat_points = 65, .grounds = grounds, .ground_count = 2}, lay_flat));
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(*land));
    CHECK(platform_api->test_step() && step_until_variants_ready() && platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK_MAPS("land", 0, 1);
}

// From 46 to 54 m the land's points slide to the next level, in every one of these frames.
static void check_sliding(void) {
    for (int i = 0; i < 4; i++) {
        transform_of(scene_world, scene_camera)->position.y = 48 + (float)i;
        CHECK_MAPS("the camera where land slides", 1, 0);
    }
}

// The camera where the land slides, a map shows what the settings make of it, but for the picture's.
static void check_settings(void) {
    cog_terrain_settings settings = terrain_api->get_settings();
    settings.picture_start = 10;
    terrain_api->set_settings(&settings);
    CHECK_MAPS("the picture's distance", 0, 1);
    settings.slide = .2f;
    CHECK_DRAWN_AGAIN(1, 1, terrain_api->set_settings(&settings));
    settings.square_pixels = 6.1f;
    CHECK_DRAWN_AGAIN(1, 1, terrain_api->set_settings(&settings));
}

static void check_kept(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    set_camera((cog_transform){{0, 40, 0}, cog_quat_from_euler(-pi / 2, 0, 0), {1, 1, 1}},
               (cog_camera){.fov_y = .6f, .far_plane = 100});
    add_light((cog_transform){{0, 20, 0}, cog_quat_from_euler(-pi / 2, 0, 0), {1, 1, 1}},
              (cog_light){.type = COG_LIGHT_SPOT, .range = 30, .outer_angle = .5f, .cast_shadows = true});
    cog_entity land, beside;
    show_kept_land(-32, 16, &land);
    CHECK_DRAWN_AGAIN(1, 1, write_height(scene_world, 0, 0, 3));
    paint_area(scene_world, (cog_terrain_area){-4, -4, 8, 8}, 1, 255);
    CHECK_MAPS("paint", 0, 1);
    // Far nearer all of them stand on their own.
    transform_of(scene_world, scene_camera)->position.y = 30;
    CHECK(platform_api->test_step());
    transform_of(scene_world, scene_camera)->position.y = 29;
    CHECK_MAPS("the camera, far nearer than any level ends", 0, 1);
    check_sliding();
    CHECK_MAPS("the camera at rest", 0, 1);
    check_settings();

    // Two side by side and made one after the other, both changed at once by each edit where they meet.
    destroy_entity(scene_world, land);
    transform_of(scene_world, scene_camera)->position = (cog_vec3){32, 20, 0};
    transform_of(scene_world, light)->position.x = 32;
    show_kept_land(-32, 16, &land);
    show_kept_land(32, 16, &beside);
    for (int i = 1; i <= 4; i++) CHECK_DRAWN_AGAIN(1, 1, write_height(scene_world, 32, 0, (float)i));

    // A patch as large as its land, which has no larger one to go over to, slides all the same.
    destroy_entity(scene_world, land);
    destroy_entity(scene_world, beside);
    transform_of(scene_world, scene_camera)->position.x = 0;
    transform_of(scene_world, light)->position.x = 0;
    show_kept_land(-32, 64, &land);
    check_sliding();
}

BODY(check_kept)

TEST_CHILD(keeps_maps) {
    test_register_headless();
    cog_shadows_register();
    cog_terrain_builtin_register();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    scene_inspect(true);
    run_offscreen(body_check_kept);
}

TEST(a_shadows_map_is_drawn_again_as_its_land_is_raised_or_slides_between_levels_and_not_as_it_is_painted) {
    struct test_child child;
    SPAWN(keeps_maps, &child);
    check_child(&child);
}
