// A game's own terrain shader (architecture.md, Terrain, A shader of the game's own for terrain), in a child stepping
// an offscreen cog_test_run, read by pixels: the guide's, taken from the page itself, is drawn as cog's where it asks
// for the same, on land with levels, holes, two splat maps and steep slopes, and in a depth pass; its
// wetness and its features change it, and one it never tests warns. And one over cog:wgsl/terrain alone needs no
// grounds, and has all of group 1.

#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static char guide[] = {
#embed "../../../docs/architecture.md"
    , 0};

// The shader of the guide, the first WGSL under its heading, ended there; NULL for none.
static const char *find_guides_shader(void) {
    static const char fence[] = "\n```wgsl\n";
    char *heading = strstr(guide, "\n### A shader of the game's own for terrain\n");
    char *start = heading ? strstr(heading, fence) : nullptr;
    char *end = start ? strstr(start + strlen(fence), "\n```\n") : nullptr;
    if (!end) return nullptr;
    end[1] = '\0';
    return start + strlen(fence);
}

constexpr uint32_t squares = 128;

// Hills with slopes of up to 60 degrees, their tops 40 metres apart, and holes on them.
static uint16_t give_holed_hills(uint32_t x, uint32_t z) {
    if (x % 16 < 3 && z % 16 < 2) return 65535;
    const float turn = 2 * pi / 40;
    return (uint16_t)(1000 * (20 + 9 * (sinf((float)x * turn) + cosf((float)z * turn))));
}

// Land around the world's origin, on 8 grounds, each strong somewhere and most points of several.
static cog_terrain create_land(void) {
    constexpr uint32_t points = 17;
    static uint8_t weights[2][points * points][4];
    for (uint32_t ground = 0; ground < 8; ground++)
        for (uint32_t i = 0; i < points * points; i++) {
            const uint32_t apart = (i % points * 3 + i / points * 5 + ground * 3) % 8;
            weights[ground / 4][i][ground % 4] = apart < 3 ? (uint8_t)(250 - 80 * apart) : 0;
        }
    return create_terrain((cog_terrain_desc){.squares = squares, .grid_step = 1, .lowest = 0, .highest = 65.535f,
                                             .holes = true, .splat_points = points,
                                             .splat_maps = {weights[0][0], weights[1][0]}},
                          give_holed_hills);
}

// A material of shader with textures and the features whose names are not NULL.
static cog_material create_look(cog_gfx_shader shader, const cog_material_texture textures[3],
                                const char *const features[3]) {
    uint32_t feature_count = 0;
    while (feature_count < 3 && features[feature_count]) feature_count++;
    return scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .textures = textures, .texture_count = 3, .features = features,
                             .feature_count = feature_count});
}

// Puts what the camera sees of land in look into target. What a render asks for is waited for from ten times as far off:
// there the land covers few pixels, and on the web a software GPU has every frame until then still to draw.
static bool take_picture(cog_entity land, cog_material look, uint8_t target[target_width * target_height * 4]) {
    put(scene_world, land, scene_api->material_component(), &look);
    const cog_vec3 place = transform_of(scene_world, scene_camera)->position;
    transform_of(scene_world, scene_camera)->position = cog_vec3_scale(place, 10);
    if (!platform_api->test_step() || !settle_variants()) return false;
    transform_of(scene_world, scene_camera)->position = place;
    return read_whole_target(target);
}

// What the guide's shader and cog's are asked, for the same picture.
static const struct {
    const char *guides[3], *cogs[3];
    uint8_t wetness[8]; // of each ground
    float rain;         // the guide's RAIN
    bool is_dark;       // where wet
    float height_blend; // 0 where it is never set
} looks[] = {
    {.guides = {"TRIPLANAR", "HIDE_REPEATS"}, .cogs = {"TRIPLANAR", "HIDE_REPEATS"}, .height_blend = 3,
     .wetness = {230, 200, 170, 140, 110, 80, 50, 20}, .rain = 1},
    // As wet everywhere, since the blend is darkened and not each ground.
    {.guides = {"DARK_WHERE_WET", "RAIN=0.4"}, .wetness = {255, 255, 255, 255, 255, 255, 255, 255}, .rain = 0.4f,
     .is_dark = true},
};

static void check_guides_shader(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){0.3f, 0.3f, 0.3f});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){
                    &(cog_transform){{}, cog_quat_from_axis_angle((cog_vec3){0.6f, 0.8f, 0}, -pi / 4), {1, 1, 1}},
                    &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1}, .intensity = 1.5f}}, 2);
    const cog_gfx_shader unlit = lay_white_floor((cog_vec3){0, -1, 0}, 2 * squares);
    // From the land's near edge over all of it, its squares of several levels.
    put(scene_world, scene_camera, scene_api->camera_component(), &(cog_camera){.fov_y = pi / 3});
    *transform_of(scene_world, scene_camera) =
        (cog_transform){{0, 60, 70}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -pi / 4), {1, 1, 1}};
    CHANGE_DETAIL(detail, 0.3f);
    const cog_entity land = show_terrain(scene_world, (cog_entity){},
                                         (cog_vec3){-(float)squares / 2, 0, -(float)squares / 2}, create_land());

    const char *source = find_guides_shader();
    CHECK(source);
    const cog_gfx_shader cogs = gfx_api->shader_get("cog:shaders/terrain"),
                         guides = gfx_api->shader_create(core_api->new_resource_id(), source, nullptr, 0);
    CHECK(settle_shader(unlit) && settle_shader(cogs) && settle_shader(guides));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(guides));
    CHECK(step_until_drawn(land));

    uint8_t colors[8][8], heights[8][8]; // two texels for each ground
    for (uint32_t i = 0; i < 64; i++) {
        const uint32_t ground = i / 8, channel = i % 8;
        colors[ground][channel] = channel % 4 == 3 ? 255 : (uint8_t)(5 * (10 + (ground * 7 + channel * 11) % 40));
        heights[ground][channel] = (uint8_t)(ground * 90 + channel / 4 * 130);
    }
    const cog_gfx_texture color_map = create_set(COG_BYTES(colors), (cog_size){2, 1}, 8, false),
                          height_map = create_set(COG_BYTES(heights), (cog_size){2, 1}, 8, false);
    static uint8_t target[target_width * target_height * 4], expected[sizeof target];
    cog_material cogs_look, guides_look;
    for (uint32_t i = 0; i < sizeof looks / sizeof *looks; i++) {
        uint8_t wetness[8][4] = {}, dimmed[8][8], surfaces[8][4] = {};
        for (uint32_t ground = 0; ground < 8; ground++) {
            const float wet = looks[i].rain * (float)looks[i].wetness[ground] / 255;
            wetness[ground][0] = looks[i].wetness[ground];
            surfaces[ground][1] = (uint8_t)(255 * (1 - wet) + 0.5f); // the roughness
            const float brightness = looks[i].is_dark ? 1 - 0.5f * wet : 1;
            for (uint32_t k = 0; k < 8; k++)
                dimmed[ground][k] = (uint8_t)((float)colors[ground][k] * brightness + 0.5f);
        }
        const cog_material_texture of_guides[] = {
            {"base_color_texture", color_map},
            {"wetness_texture", create_set(COG_BYTES(wetness), (cog_size){1, 1}, 8, false)},
            {"height_texture", height_map}};
        const cog_material_texture of_cogs[] = {
            {"base_color_texture", create_set(COG_BYTES(dimmed), (cog_size){2, 1}, 8, false)},
            {"metallic_roughness_texture", create_set(COG_BYTES(surfaces), (cog_size){1, 1}, 8, false)},
            {"height_texture", height_map}};
        cogs_look = create_look(cogs, of_cogs, looks[i].cogs);
        guides_look = create_look(guides, of_guides, looks[i].guides);
        if (looks[i].height_blend > 0) {
            scene_api->material_set_var(cogs_look, "height_blend", &looks[i].height_blend, 1);
            scene_api->material_set_var(guides_look, "height_blend", &looks[i].height_blend, 1);
        }
        CHECK(take_picture(land, cogs_look, expected));
        CHECK(take_picture(land, guides_look, target));
        CHECK(has_same_pixels(target, expected, 2));
    }

    // After a depth pass the color pass draws nothing but the floor, and that through the holes alone.
    draw_depth_first();
    CHECK(take_picture(land, cogs_look, expected));
    CHECK(take_picture(land, guides_look, target));
    CHECK(has_same_pixels(target, expected, 0));
    CHECK(probe_near(pixel_in(target, AT(0, 0)), (const uint8_t[])BLUE, 0));
    CHECK_EQ_STR("", logged);

    // A feature of cog's own shader's, which the guide's never tests.
    scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = guides, .features = (const char *const[]){"OCCLUSION"},
                                                    .feature_count = 1});
    CHECK(platform_api->test_step());
    CHECK(strstr(logged, "its shader tests no OCCLUSION, so its feature \"OCCLUSION\" does nothing"));
}

BODY(check_guides_shader)

TEST_CHILD(draws_guides_shader) {
    compose_drawn();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_guides_shader);
}

TEST(the_guides_shader_is_drawn_as_cogs_where_it_asks_for_the_same_with_its_wetness_and_its_own_features) {
    CHECK_CHILD_PASSED(draws_guides_shader);
}

// ---- with no grounds

// Land of one colour, whose binding is where cog:wgsl/ground's first would be.
static const char bare_wgsl[] =
    "#include cog:wgsl/terrain\n" LAND_WGSL STORE_WGSL
    "@group(1) @binding(0) var<uniform> land_color: vec4f;\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let light = cog_terrain_normal(in.i, in.at).y;\n"
    "    cog_terrain_cut_holes(in.i, in.at);\n"
    "    return store(land_color.rgb * light);\n"
    "}\n";

static uint16_t give_level_with_a_hole(uint32_t x, uint32_t) {
    return x > 8 ? 65535 : 0;
}

static void check_bare_shader(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    look_down_at((cog_vec3){0, 10, 0}, 8);
    const cog_entity land = show_terrain(
        scene_world, (cog_entity){}, (cog_vec3){-8, 0, -8},
        create_terrain((cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = 0, .highest = 1, .holes = true},
                       give_level_with_a_hole));
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), bare_wgsl, nullptr, 0);
    const cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    scene_api->material_set_var(material, "land_color", (const float[]){1, 1, 0, 1}, 4);
    put(scene_world, land, scene_api->material_component(), &material);
    CHECK(settle_shader(shader) && step_until_drawn(land));
    PROBE(AT(-20, 0), YELLOW);
    PROBE(AT(20, 0), BLACK);
}

BODY(check_bare_shader)

TEST_CHILD(draws_bare_shader) {
    compose_drawn();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_bare_shader);
}

TEST(a_shader_over_the_land_alone_needs_no_grounds_and_has_all_of_the_materials_bindings) {
    CHECK_CHILD_PASSED(draws_bare_shader);
}
