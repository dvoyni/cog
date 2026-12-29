// Terrains painted (architecture.md, Terrain, Grounds and splat maps), each test in a child stepping an offscreen
// cog_test_run, read by pixels: each ground is drawn where get_points finds it, in the look of the entity's material,
// repeated from the world's origin, one the set lacks as its last; the normal maps and the light are a mesh's; grounds
// meet by their heights, and their repeats are hidden; land of several terrains is painted as one, near and far, of 4
// grounds and of 8, and repainted too; and the colour picture takes the grounds' place far away, with no line on the
// land. And the splat maps' mips, side by side to the bit, and the shader's textures counted.

#include "gfx/png.h"
#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/builtin/terrain.h"
#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint16_t give_level(uint32_t, uint32_t) {
    return 0;
}

static cog_entity show_at(cog_vec3 place, cog_terrain terrain, cog_material material) {
    const cog_entity entity = show_terrain(scene_world, (cog_entity){}, place, terrain);
    put(scene_world, entity, scene_api->material_component(), &material);
    return entity;
}

// An array of layers of size, its texels rows of each layer in turn, as they are or, for is_color, of sRGB.
static cog_gfx_texture create_set(cog_bytes texels, cog_size size, uint32_t layers, bool is_color) {
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                .format = is_color ? COG_GFX_FORMAT_RGBA8_SRGB : COG_GFX_FORMAT_RGBA8, .size = size,
                                .layers = layers, .data = texels});
}

// A material of cog's shader over a set of base colours and, where heights is not 0, one of heights, with feature on
// where it is not NULL.
static cog_material create_blended_look(cog_gfx_texture base_colors, cog_gfx_texture heights, const char *feature) {
    const cog_material_texture textures[] = {{"base_color_texture", base_colors}, {"height_texture", heights}};
    const cog_material_desc desc = {.shader = gfx_api->shader_get("cog:shaders/terrain"), .textures = textures,
                                    .texture_count = heights.id ? 2 : 1, .features = &feature,
                                    .feature_count = feature ? 1 : 0};
    return scene_api->material_create(core_api->new_resource_id(), &desc);
}

static cog_material create_look(cog_gfx_texture base_colors) {
    return create_blended_look(base_colors, (cog_gfx_texture){}, nullptr);
}

// ---- which ground is where, and how it looks

// A quarter of the land for each channel, of 9 points a side over 64 squares, the points between them the first's.
static void paint_quarters(uint8_t weights[9][9][4]) {
    for (uint32_t z = 0; z < 9; z++)
        for (uint32_t x = 0; x < 9; x++)
            for (uint32_t i = 0; i < 4; i++) weights[z][x][i] = (x > 4) + 2 * (z > 4) == i ? 255 : 0;
}

static void check_grounds(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    look_down_at((cog_vec3){0, 10, 0}, 2);
    static const uint8_t summer[3][2][4] = {{{255, 0, 0, 255}, {255, 0, 0, 255}},
                                            {{0, 255, 0, 255}, {0, 255, 0, 255}},
                                            {{0, 0, 255, 255}, {255, 255, 0, 255}}},
                         winter[3][2][4] = {{{255, 255, 255, 255}, {255, 255, 255, 255}},
                                            {{0, 255, 255, 255}, {0, 255, 255, 255}},
                                            {{255, 0, 255, 255}, {255, 0, 255, 255}}};
    const cog_gfx_sampler nearest = gfx_api->sampler_get("cog:samplers/nearest_repeat");
    const cog_material looks[] = {create_look(create_set(COG_BYTES(summer), (cog_size){2, 1}, 3, true)),
                                  create_look(create_set(COG_BYTES(winter), (cog_size){2, 1}, 3, true))};
    scene_api->material_set_binding(looks[0], "material_sampler", (cog_gfx_bind){.sampler = nearest});
    scene_api->material_set_var(looks[0], "repeat_every", (const float[]){1, 1, 24}, 3);
    uint8_t weights[9][9][4];
    paint_quarters(weights);
    // The set has no ground 9.
    const cog_terrain land = create_terrain(
        (cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = 9,
                           .splat_maps = {&weights[0][0][0]}, .grounds = (const uint32_t[]){1, 0, 2, 9},
                           .ground_count = 4}, give_level);
    const cog_entity shown = show_at((cog_vec3){-32, 0, -32}, land, looks[0]);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(shown));
    PROBE(AT(-40, 40), GREEN);
    PROBE(AT(40, 40), RED);
    // Of the last ground's 24 metres the first half is blue and the other yellow, from the world's origin on, on the
    // third quarter and on the fourth, which has the last in the place of its own.
    PROBE(AT(-2 * 14, -40), BLUE);
    PROBE(AT(-2 * 10, -40), YELLOW);
    PROBE(AT(2 * 10, -40), BLUE);
    PROBE(AT(2 * 14, -40), YELLOW);
    PROBE(AT(2 * 26, -40), BLUE);
    char warning[256];
    snprintf(warning, sizeof warning, "terrain 0x%016llx is painted with ground 9, and its material has 3, counted "
                                      "from 0: the last of them is drawn in its place", (unsigned long long)land.id);
    CHECK_EQ_STR(warning, logged);
    CHECK_EQ_UINT(9, get_point(scene_world, 20, 20).ground);

    // Another material is another look, warned of no second time.
    logged[0] = '\0';
    put(scene_world, shown, scene_api->material_component(), &looks[1]);
    CHECK(platform_api->test_step() && settle_variants());
    PROBE(AT(-40, 40), CYAN);
    PROBE(AT(40, 40), WHITE);
    PROBE(AT(40, -40), MAGENTA);
    CHECK_EQ_STR("", logged);
}

BODY(check_grounds)

TEST_CHILD(draws_grounds) {
    compose_drawn();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_grounds);
}

TEST(each_ground_is_drawn_where_it_is_painted_as_the_material_has_it_and_one_the_set_lacks_as_its_last) {
    CHECK_CHILD_PASSED(draws_grounds);
}

// ---- the normal maps and the light

// The normal that a set of normal maps gives, each part from -1 to 1 as 0 to 1.
static const char normals_wgsl[] =
    "#include cog:wgsl/ground\n" LAND_WGSL STORE_WGSL
    "@group(1) @binding(2) var normal_texture: texture_2d_array<f32>;\n"
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let splat = cog_terrain_splat(in.i, in.at);\n"
    "    let at = cog_ground_place(in.at, cog_terrain_normal(in.i, in.at));\n"
    "    return store(cog_ground_blend_normals(normal_texture, splat, at) * 0.5 + 0.5);\n"
    "}\n";

// A slope that rises by 3 metres for every 4 along x.
static uint16_t give_slope(uint32_t x, uint32_t) {
    return (uint16_t)(750 * x);
}

static cog_vec3 read_normal(const uint8_t *pixel) {
    return (cog_vec3){(float)pixel[2] / 127.5f - 1, (float)pixel[1] / 127.5f - 1, (float)pixel[0] / 127.5f - 1};
}

static void check_normal_maps(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    look_down_at((cog_vec3){0, 30, 0}, 4);
    // Tilted 0.6 to a picture's right, and 0.6 to its top.
    static const uint8_t maps[2][4] = {{204, 128, 230, 255}, {128, 204, 230, 255}};
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), normals_wgsl, nullptr, 0);
    const cog_material_texture texture = {"normal_texture",
                                          create_set(COG_BYTES(maps), (cog_size){1, 1}, 2, false)};
    const cog_material material = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .textures = &texture, .texture_count = 1});
    // Its far half the first, but for the last metres before the middle, and the near one the second.
    uint8_t weights[5][5][4] = {};
    for (uint32_t i = 0; i < 25; i++) weights[i / 5][i % 5][i / 5 >= 2] = 255;
    const cog_terrain_desc desc = {.squares = 16, .grid_step = 1, .lowest = 0, .highest = 65.535f, .splat_points = 5,
                                   .splat_maps = {&weights[0][0][0]}};
    show_at((cog_vec3){-20, 0, -8}, create_terrain(desc, give_level), material);
    const cog_entity slope = show_at((cog_vec3){4, 0, -8}, create_terrain(desc, give_slope), material);
    CHECK(settle_shader(shader) && step_until_drawn(slope));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
    CHECK(is_within(0.02f, (cog_vec3){0.6f, 0.8f, 0}, read_normal(pixel_in(target, AT(-48, 30)))));
    CHECK(is_within(0.02f, (cog_vec3){0, 0.8f, -0.6f}, read_normal(pixel_in(target, AT(-48, -20)))));
    // The slope's own normal is (-0.6, 0.8, 0), and its picture's right runs up along it.
    CHECK(is_within(0.02f, (cog_vec3){0, 1, 0}, read_normal(pixel_in(target, AT(48, 30)))));
    CHECK(is_within(0.02f, (cog_vec3){-0.48f, 0.64f, -0.6f}, read_normal(pixel_in(target, AT(48, -20)))));
}

BODY(check_normal_maps)

TEST_CHILD(draws_normal_maps) {
    compose_drawn();
    run_offscreen(body_check_normal_maps);
}

TEST(a_grounds_normal_map_tilts_the_lands_normal_by_the_way_its_picture_lies_on_it) {
    struct test_child child;
    SPAWN(draws_normal_maps, &child);
    check_child(&child);
}

static void check_light(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){0.5f, 0.5f, 0.5f});
    look_down_at((cog_vec3){0, 10, 0}, 24);
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{3, 6, 2}, cog_quat_identity(), {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_POINT, .color = {1, 1, 1}, .intensity = 40,
                                                   .range = 60}}, 2);
    // Metallic half, roughness 0.4, and no ambient light by the occlusion. The normal leans.
    static const uint8_t color[4] = {200, 120, 40, 255}, surface[4] = {0, 102, 128, 255},
                         leaning[4] = {170, 90, 220, 255};
    const cog_material_texture textures[] = {
        {"base_color_texture", create_set(COG_BYTES(color), (cog_size){1, 1}, 1, false)},
        {"metallic_roughness_texture", create_set(COG_BYTES(surface), (cog_size){1, 1}, 1, false)},
        {"normal_texture", create_set(COG_BYTES(leaning), (cog_size){1, 1}, 1, false)},
    };
    cog_material_desc desc = {.shader = gfx_api->shader_get("cog:shaders/terrain"), .textures = textures,
                              .texture_count = 3};
    const cog_material plain = scene_api->material_create(core_api->new_resource_id(), &desc);
    desc.features = (const char *const[]){"OCCLUSION"};
    desc.feature_count = 1;
    const cog_material occluded = scene_api->material_create(core_api->new_resource_id(), &desc);
    const cog_entity land = show_at((cog_vec3){-16, 0, -16}, create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 1}, give_level), plain);
    const cog_component material = scene_api->material_component();
    CHECK(settle_shader(desc.shader) && step_until_drawn(land));
    static uint8_t target[target_width * target_height * 4], expected[sizeof target];
    CHECK(read_whole_target(target));

    // A mesh of cog's lit shader, of the same surface, in its place.
    cog_transform hidden = {{0, -500, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_transform shown = *transform_of(scene_world, land);
    *transform_of(scene_world, land) = hidden;
    const cog_gfx_shader lit = gfx_api->shader_get("cog:shaders/lit");
    const cog_material same = scene_api->material_create(core_api->new_resource_id(),
                                                         &(cog_material_desc){.shader = lit});
    scene_api->material_set_var(same, "base_color", (const float[]){200 / 255.0f, 120 / 255.0f, 40 / 255.0f, 1}, 4);
    scene_api->material_set_var(same, "metallic", &(float){128 / 255.0f}, 1);
    scene_api->material_set_var(same, "roughness", &(float){102 / 255.0f}, 1);
    const cog_gfx_texture normal_map = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}, .data = COG_BYTES(leaning)});
    scene_api->material_set_binding(same, "normal_texture", (cog_gfx_bind){.texture = normal_map});
    const cog_mesh plane = scene_api->mesh_get("cog:meshes/plane");
    const cog_entity mesh = make_entity((const cog_component[]){scene_api->transform_component(),
                                                                scene_api->mesh_component(), material},
                                        (const void *const[]){&(cog_transform){{}, cog_quat_identity(), {32, 1, 32}},
                                                              &plane, &same}, 3);
    CHECK(settle_shader(lit) && step_until_drawn(mesh));
    CHECK(read_whole_target(expected));
    CHECK(has_same_pixels(target, expected, 2));

    // Occluded, it is as it would be with no ambient light at all.
    scene_api->set_ambient_light(scene, (cog_vec3){});
    CHECK(read_whole_target(expected));
    scene_api->set_ambient_light(scene, (cog_vec3){0.5f, 0.5f, 0.5f});
    destroy_entity(scene_world, mesh);
    *transform_of(scene_world, land) = shown;
    put(scene_world, land, material, &occluded);
    CHECK(platform_api->test_step() && settle_variants());
    CHECK(read_whole_target(target));
    CHECK(has_same_pixels(target, expected, 2));
}

BODY(check_light)

TEST_CHILD(draws_lit_grounds) {
    compose_drawn();
    run_offscreen(body_check_light);
}

TEST(a_grounds_colour_metal_roughness_and_occlusion_are_lit_as_a_meshs) {
    struct test_child child;
    SPAWN(draws_lit_grounds, &child);
    check_child(&child);
}

// ---- grounds that meet by their heights, and repeats hidden

// Red, green and blue, each the same all over.
static const uint8_t plain_colors[3][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}};

// create_blended_look, its texels unmixed.
static cog_material create_sharp_look(cog_gfx_texture base_colors, cog_gfx_texture heights, const char *feature) {
    const cog_material look = create_blended_look(base_colors, heights, feature);
    const cog_gfx_sampler nearest = gfx_api->sampler_get("cog:samplers/nearest_repeat");
    scene_api->material_set_binding(look, "material_sampler", (cog_gfx_bind){.sampler = nearest});
    return look;
}

// Has shown drawn in look from the next render on.
static bool wear(cog_entity shown, cog_material look) {
    put(scene_world, shown, scene_api->material_component(), &look);
    return platform_api->test_step() && settle_variants();
}

// Whether target shows red and green, and no blue, at metre along x.
static bool is_showing(const uint8_t *target, int32_t metre, uint8_t red, uint8_t green) {
    return probe_near(pixel_in(target, AT(4 * metre, 0)), (const uint8_t[]){0, green, red, 255}, 3);
}

static void check_heights_and_repeats(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    look_down_at((cog_vec3){0, 10, 0}, 4);
    // Of the default 4 metres the first ground stands high in the first two and low in the others, the second halfway
    // everywhere, and the third, of which there is none, high.
    static const uint8_t halves[3][2][4] = {{{255, 0, 0, 255}, {0, 0, 0, 255}},
                                            {{128, 0, 0, 255}, {128, 0, 0, 255}},
                                            {{255, 0, 0, 255}, {255, 0, 0, 255}}},
                         stripes[3][2][4] = {{{255, 0, 0, 255}, {0, 255, 0, 255}},
                                             {{255, 0, 0, 255}, {0, 255, 0, 255}},
                                             {{255, 0, 0, 255}, {0, 255, 0, 255}}};
    const cog_gfx_texture colors = create_set(COG_BYTES(plain_colors), (cog_size){1, 1}, 3, true),
                          heights = create_set(COG_BYTES(halves), (cog_size){2, 1}, 3, false);
    // As much of the first ground as of the second, everywhere.
    uint8_t weights[5][5][4];
    for (uint32_t i = 0; i < 25; i++) memcpy(weights[i / 5][i % 5], (const uint8_t[]){100, 100, 0, 0}, 4);
    const cog_entity land = show_at((cog_vec3){-32, 0, -32}, create_terrain(
        (cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = 5,
                           .splat_maps = {&weights[0][0][0]}}, give_level),
        create_sharp_look(colors, heights, nullptr));
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(land));
    static uint8_t target[target_width * target_height * 4];
    CHECK(read_whole_target(target));
    // Half a height is 2 to the power of 6 times the weight, 64 parts of 65, and 2 of 3 where HEIGHT_BLEND is 2.
    CHECK(is_showing(target, 1, 253, 33));
    CHECK(is_showing(target, 3, 33, 253));
    CHECK(is_showing(target, 5, 253, 33));
    CHECK(wear(land, create_sharp_look(colors, heights, "HEIGHT_BLEND=2")));
    CHECK(read_whole_target(target));
    CHECK(is_showing(target, 1, 213, 156));
    CHECK(is_showing(target, 3, 156, 213));

    // The larger pattern turns at 11.7 metres: 1 is in the first half of both, 3 and 13 in that of one, 15 of neither.
    CHECK(wear(land, create_sharp_look(create_set(COG_BYTES(stripes), (cog_size){2, 1}, 3, true),
                                       (cog_gfx_texture){}, "HIDE_REPEATS")));
    CHECK(read_whole_target(target));
    CHECK(is_showing(target, 1, 255, 0));
    CHECK(is_showing(target, 3, 188, 188));
    CHECK(is_showing(target, 13, 188, 188));
    CHECK(is_showing(target, 15, 0, 255));

    // Heights are mixed as the colours are, so where only one pattern is high the grounds are even.
    CHECK(wear(land, create_sharp_look(colors, heights, "HIDE_REPEATS")));
    CHECK(read_whole_target(target));
    CHECK(is_showing(target, 1, 253, 33));
    CHECK(is_showing(target, 3, 188, 188));
    CHECK(is_showing(target, 15, 33, 253));
}

BODY(check_heights_and_repeats)

TEST_CHILD(draws_heights_and_repeats) {
    compose_drawn();
    run_offscreen(body_check_heights_and_repeats);
}

TEST(grounds_meet_by_their_heights_and_hidden_repeats_mix_a_larger_pattern_into_each_map) {
    struct test_child child;
    SPAWN(draws_heights_and_repeats, &child);
    check_child(&child);
}

// ---- side by side, near and far

constexpr uint32_t half_squares = 128; // of each of the four terrains below, side by side around the origin
constexpr uint32_t points_apart = 2;   // the squares from one of their splat points to the next

// How much there is of ground at the splat point x, z of the land: one more and the other less from one corner of it to
// the other, and a third in a band across it. The last four are past the middle alone, so none is in the terrain at the
// least x and z, nor on its edges, from which they rise slowly: an edge's means are along it, and those of one terrain
// across it.
static uint8_t get_weight(uint32_t x, uint32_t z, uint32_t ground) {
    const uint32_t ramp = x + z; // 256 at the far corner
    const uint32_t past_x = x > 64 ? x - 64 : 0, past_z = z > 64 ? z - 64 : 0;
    switch (ground) {
    case 1: return (uint8_t)(ramp * 195 / 256);
    case 2: return (uint8_t)(195 - ramp * 195 / 256);
    case 3: return x > 60 && x < 68 ? 60 : 0;
    case 4: return (uint8_t)(past_x * past_x / 64);
    case 5: return (uint8_t)(past_z * past_z / 64);
    case 6: return (uint8_t)(past_x * past_z / 32);
    case 7: return (uint8_t)(past_x * past_z / 64);
    default: return 0;
    }
}

// The splat map of the land from point first_x, first_z on, side points a side, its channels grounds'.
static uint8_t *paint_land(uint32_t first_x, uint32_t first_z, uint32_t side, const uint32_t grounds[4]) {
    uint8_t *weights = malloc((size_t)side * side * 4), *at = weights;
    for (uint32_t z = 0; z < side; z++)
        for (uint32_t x = 0; x < side; x++)
            for (uint32_t i = 0; i < 4; i++) *at++ = get_weight(first_x + x, first_z + z, grounds[i]);
    return weights;
}

static cog_terrain create_painted(uint32_t squares, uint32_t patch_squares, uint32_t first_x, uint32_t first_z,
                                  const uint32_t *grounds, uint32_t ground_count) {
    const uint32_t side = squares / points_apart + 1;
    uint8_t *weights = paint_land(first_x, first_z, side, grounds);
    uint8_t *second = ground_count > 4 ? paint_land(first_x, first_z, side, grounds + 4) : nullptr;
    const cog_terrain terrain = create_terrain(
        (cog_terrain_desc){.squares = squares, .grid_step = 1, .lowest = 0, .highest = 1,
                           .patch_squares = patch_squares, .splat_points = side, .splat_maps = {weights, second},
                           .grounds = grounds, .ground_count = ground_count}, give_level);
    free(weights);
    free(second);
    return terrain;
}

// Seen from close by, and from so far that each mip of the smaller ones is read, the last at 8 squares to a pixel.
static const float pixels_per_metre[] = {8, 0.8f, 0.3f, 0.125f};
constexpr uint32_t view_count = sizeof pixels_per_metre / sizeof *pixels_per_metre, look_count = 2;

static const uint32_t orders[4][8] = {
    {0, 1, 2, 3, 4, 5, 6, 7}, {3, 6, 1, 0, 5, 4, 7, 2}, {7, 0, 3, 5, 6, 2, 1, 4}, {1, 3, 4, 2, 0, 7, 5, 6}};

// Each ground's weight as a colour, none of them dark, since there it would show that a ground of a hundredth is left
// out of one pixel and not of its neighbour.
static cog_material get_weights_look(void) {
    static const uint8_t colors[8][4] = {
        {160, 160, 160, 255}, {255, 160, 160, 255}, {160, 255, 160, 255}, {160, 160, 255, 255},
        {160, 160, 160, 255}, {255, 255, 160, 255}, {160, 255, 255, 255}, {255, 255, 255, 255}};
    return create_look(create_set(COG_BYTES(colors), (cog_size){1, 1}, 8, true));
}

// The same with a pattern that no terrain's side is a whole number of, a height map, and its repeats hidden.
static cog_material get_patterned_look(void) {
    static const uint8_t colors[8][2][4] = {{{160, 160, 160, 255}, {200, 200, 200, 255}},
                                            {{255, 160, 160, 255}, {200, 180, 160, 255}},
                                            {{160, 255, 160, 255}, {160, 200, 180, 255}},
                                            {{160, 160, 255, 255}, {180, 160, 200, 255}},
                                            {{160, 160, 160, 255}, {220, 160, 220, 255}},
                                            {{255, 255, 160, 255}, {200, 200, 160, 255}},
                                            {{160, 255, 255, 255}, {160, 200, 200, 255}},
                                            {{255, 255, 255, 255}, {180, 180, 180, 255}}},
                         heights[8][2][4] = {{{0}}, {{200}, {40}}, {{90}, {160}}, {{255}, {0}},
                                             {{60}, {180}}, {{140}, {20}}, {{0}, {230}}, {{120}, {70}}};
    const cog_material look = create_blended_look(create_set(COG_BYTES(colors), (cog_size){2, 1}, 8, true),
                                                  create_set(COG_BYTES(heights), (cog_size){2, 1}, 8, false),
                                                  "HIDE_REPEATS");
    scene_api->material_set_var(look, "repeat_every", (const float[]){30, 30, 50, 70, 50, 30, 70, 50}, 8);
    return look;
}

// Puts what each view of the land shows, in each look, into targets.
static bool read_views(const cog_entity *shown, uint32_t count, const cog_material looks[look_count],
                       uint8_t targets[look_count][view_count][target_width * target_height * 4]) {
    for (uint32_t look = 0; look < look_count; look++) {
        for (uint32_t i = 0; i < count; i++) put(scene_world, shown[i], scene_api->material_component(), &looks[look]);
        if (!platform_api->test_step() || !settle_variants()) return false;
        for (uint32_t i = 0; i < view_count; i++) {
            look_down_at((cog_vec3){0, 10, 0}, pixels_per_metre[i]);
            if (!read_whole_target(targets[look][i])) return false;
        }
    }
    return true;
}

static void check_side_by_side(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_material looks[look_count] = {get_weights_look(), get_patterned_look()};
    static uint8_t whole[look_count][view_count][target_width * target_height * 4],
                   parts[look_count][view_count][sizeof **whole];
    const cog_vec3 corner = {-(float)half_squares, 0, -(float)half_squares};
    look_down_at((cog_vec3){0, 10, 0}, 0.5f);
    const cog_entity one = show_at(corner, create_painted(2 * half_squares, 16, 0, 0, orders[0], 8), looks[0]);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(one));
    CHECK(read_views(&one, 1, looks, whole));
    destroy_entity(scene_world, one);
    look_down_at((cog_vec3){0, 10, 0}, 0.5f);
    static const uint32_t patch_squares[] = {16, 64, 32, 16};
    cog_entity shown[4];
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t x = i & 1 ? half_squares : 0, z = i & 2 ? half_squares : 0;
        // The first has 4 grounds, and all there is in it.
        const cog_terrain terrain = create_painted(half_squares, patch_squares[i], x / points_apart, z / points_apart,
                                                   orders[i], i ? 8 : 4);
        shown[i] = show_at((cog_vec3){corner.x + (float)x, 0, corner.z + (float)z}, terrain, looks[0]);
        CHECK(step_until_drawn(shown[i]));
    }
    CHECK(read_views(shown, 4, looks, parts));
    for (uint32_t i = 0; i < look_count * view_count; i++)
        CHECK(has_same_pixels(parts[i / view_count][i % view_count], whole[i / view_count][i % view_count], 3));
}

BODY(check_side_by_side)

TEST_CHILD(draws_side_by_side) {
    compose_drawn();
    run_offscreen(body_check_side_by_side);
}

TEST(land_of_four_terrains_is_painted_as_one_is_near_and_far_whichever_channels_hold_its_grounds) {
    struct test_child child;
    SPAWN(draws_side_by_side, &child);
    check_child(&child);
}

// The texels of a column of terrain's splat map in mip, count of them.
static void lay_out_column(const terrain_resource *terrain, uint32_t mip, int32_t column, int32_t count,
                           uint8_t texels[][4]) {
    terrain_lay_out_splat_maps(terrain, &(cog_gfx_texture_region){.mip = mip, .x = column, .size = {1, count}},
                              texels[0]);
}

// ---- repainted

// A path of ground 3, with soft sides, which all four terrains have in channels of their own, across the corner they
// share, and a wide one along an edge between two.
static void paint_paths(cog_world world) {
    static uint8_t weights[45][45];
    for (int32_t z = 0; z < 45; z++)
        for (int32_t x = 0; x < 45; x++) weights[z][x] = (uint8_t)cog_clamp(300 - 12 * abs(x - z), 0, 240);
    terrain_api->write_ground(world, (cog_terrain_area){-22, -22, 45, 45}, 3, &weights[0][0]);
    paint_area(world, (cog_terrain_area){51, -13, 42, 30}, 3, 200);
}

// Puts what each view of the land shows from the next frame on into targets.
static bool take_views(uint8_t targets[view_count][target_width * target_height * 4]) {
    for (uint32_t i = 0; i < view_count; i++) {
        look_down_at((cog_vec3){0, 10, 0}, pixels_per_metre[i]);
        if (!read_whole_target(targets[i])) return false;
    }
    return true;
}

static void check_repainted(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_material look = get_weights_look();
    static uint8_t before[view_count][target_width * target_height * 4], painted[view_count][sizeof *before],
        expected[view_count][sizeof *before];
    look_down_at((cog_vec3){0, 10, 0}, 0.5f);
    cog_entity shown[4];
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t x = i & 1 ? half_squares : 0, z = i & 2 ? half_squares : 0;
        shown[i] = show_at((cog_vec3){(float)x - half_squares, 0, (float)z - half_squares},
                           create_painted(half_squares, 16, x / points_apart, z / points_apart, orders[i], i ? 8 : 4),
                           look);
    }
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")));
    for (uint32_t i = 0; i < 4; i++) CHECK(step_until_drawn(shown[i]));
    CHECK(settle_variants() && take_views(before));
    paint_paths(scene_world);
    // The first frame after them has all of it.
    CHECK(take_views(painted));
    CHECK(memcmp(painted[0], before[0], sizeof *before) != 0);

    // One terrain made of those weights.
    for (uint32_t i = 0; i < 4; i++) destroy_entity(scene_world, shown[i]);
    const cog_vec3 corner = {-(float)half_squares, 0, -(float)half_squares};
    const cog_world world = ecs_api->world_create(); // drawn by no scene
    const cog_terrain one = create_painted(2 * half_squares, 16, 0, 0, orders[0], 8);
    show_terrain(world, (cog_entity){}, corner, one);
    paint_paths(world);
    const terrain_resource *terrain = terrain_read(one, nullptr);
    const cog_entity whole = show_at(corner, create_terrain(
        (cog_terrain_desc){.squares = 2 * half_squares, .grid_step = 1, .lowest = 0, .highest = 1,
                           .splat_points = terrain->splat_squares + 1,
                           .splat_maps = {terrain->splat_maps[0], terrain->splat_maps[1]}}, give_level), look);
    CHECK(step_until_drawn(whole));
    CHECK(take_views(expected));
    for (uint32_t i = 0; i < view_count; i++) CHECK(has_same_pixels(painted[i], expected[i], 3));
    destroy_entity(scene_world, whole);

    // A ground the look's set lacks is warned of as soon as there is any of it.
    const uint32_t past_set[] = {1, 2, 3, 40};
    const cog_entity lacking = show_at(corner, create_painted(half_squares, 16, 0, 0, past_set, 4), look);
    CHECK(step_until_drawn(lacking));
    CHECK_EQ_STR("", logged);
    paint_area(scene_world, (cog_terrain_area){-100, -100, 5, 5}, 40, 9);
    CHECK(platform_api->test_step());
    CHECK(strstr(logged, "is painted with ground 40, and its material has 8"));
}

BODY(check_repainted)

TEST_CHILD(draws_repainted) {
    compose_drawn();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_repainted);
}

TEST(a_path_across_the_corner_of_four_terrains_is_that_in_one_near_and_far_in_the_same_frame) {
    CHECK_CHILD_PASSED(draws_repainted);
}

// ---- the colour picture

// A look whose one ground is red.
static cog_material get_red_look(void) {
    static const uint8_t red[4] = {255, 0, 0, 255};
    return create_look(create_set(COG_BYTES(red), (cog_size){1, 1}, 1, true));
}

// A level terrain of squares of 16 metres with picture.
static cog_terrain create_pictured(uint32_t squares, cog_gfx_texture picture) {
    return create_terrain((cog_terrain_desc){.squares = squares, .grid_step = 16, .lowest = 0, .highest = 1,
                                             .color_picture = picture}, give_level);
}

// Of a picture of the whole land, 5 pixels a side, with no red, those from first_x, first_z on, side a side.
static cog_gfx_texture create_picture(uint32_t first_x, uint32_t first_z, uint32_t side) {
    uint8_t pixels[5 * 5 * 4];
    for (uint32_t i = 0; i < side * side; i++) {
        const uint8_t x = (uint8_t)(first_x + i % side), z = (uint8_t)(first_z + i / side);
        memcpy(&pixels[i * 4], (const uint8_t[]){0, x * 60, z * 60, 255}, 4);
    }
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {(int32_t)side, (int32_t)side},
                                .data = {pixels, (size_t)side * side * 4}});
}

static void check_picture(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    const cog_material look = get_red_look();
    const float near_scale = 0.8f, far_scale = 0.18f; // pixels a metre
    look_down_at((cog_vec3){0, 10, 0}, near_scale);
    static const uint8_t green[4] = {0, 255, 0, 255};
    const cog_gfx_texture plain = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {1, 1}, .data = COG_BYTES(green)});
    const cog_entity land = show_at((cog_vec3){-512, 0, -512}, create_pictured(64, plain), look);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")) && step_until_drawn(land));
    static uint8_t target[target_width * target_height * 4], whole[sizeof target];
    CHECK(read_whole_target(target));
    // Along the row through the middle, red as far as 200 metres and green from 300 on, and between them always more
    // of the one and less of the other, no pixel far from the one before.
    const uint8_t *last = pixel_in(target, AT(0, 0));
    for (int32_t x = 0; x < target_width / 2; x++) {
        const uint8_t *pixel = pixel_in(target, AT(x, 0));
        const float distance = ((float)x + 0.5f) / near_scale;
        if (distance < 198) CHECK(pixel[2] == 255 && pixel[1] == 0);
        if (distance > 302) CHECK(pixel[2] == 0 && pixel[1] == 255);
        CHECK(pixel[2] <= last[2] && pixel[1] >= last[1]);
        CHECK(last[2] - pixel[2] < 26 && pixel[1] - last[1] < 26);
        last = pixel;
    }
    destroy_entity(scene_world, land);

    // Its outermost pixels stand on the land's edges, so that of four terrains is that of one.
    look_down_at((cog_vec3){0, 400, 0}, far_scale);
    const cog_entity one = show_at((cog_vec3){-512, 0, -512}, create_pictured(64, create_picture(0, 0, 5)), look);
    CHECK(step_until_drawn(one));
    CHECK(read_whole_target(whole));
    const uint8_t middle[] = {120, 120, 0, 255}, corner[] = {0, 240, 0, 255};
    CHECK(probe_near(pixel_in(whole, AT(0, 0)), middle, 2) && probe_near(pixel_in(whole, AT(91, 91)), corner, 8));
    destroy_entity(scene_world, one);
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t x = i & 1, z = i >> 1;
        const cog_entity part = show_at((cog_vec3){(float)x * 512 - 512, 0, (float)z * 512 - 512},
                                        create_pictured(32, create_picture(x * 2, z * 2, 3)), look);
        CHECK(step_until_drawn(part));
    }
    CHECK(read_whole_target(target));
    CHECK(has_same_pixels(target, whole, 2));
}

BODY(check_picture)

TEST_CHILD(draws_picture) {
    compose_drawn();
    run_offscreen(body_check_picture);
}

TEST(a_terrains_colour_picture_takes_the_grounds_place_far_away_little_by_little_and_four_are_as_one) {
    struct test_child child;
    SPAWN(draws_picture, &child);
    check_child(&child);
}

// A terrain's file whose picture is picture_name's, a file of one colour, picture_color, or none for "none.png".
static const char *picture_name;
static uint8_t picture_color[4];

static cog_bytes get_pictured_file(const char *path) {
    static char text[128];
    static uint16_t heights[17 * 17];
    static cog_bytes png;
    if (strcmp(path, "levels/far.r16") == 0) return COG_BYTES(heights);
    if (strcmp(path, "levels/far.terrain.json") == 0) {
        snprintf(text, sizeof text, "{\"grid_step\": 64, \"lowest\": 0, \"highest\": 1, \"heights\": \"far.r16\", "
                                    "\"color_picture\": \"%s\"}", picture_name);
        return (cog_bytes){text, strlen(text)};
    }
    if (strstr(path, "traits") || strstr(path, "none")) return (cog_bytes){};
    core_api->free((void *)png.ptr);
    return png = png_of(picture_color, (cog_size){1, 1});
}

// Reads the target frame by frame until its middle is after: false for one that is neither that nor before.
static bool step_until_middle(const uint8_t before[4], const uint8_t after[4]) {
    static uint8_t target[target_width * target_height * 4];
    for (;;) {
        if (!read_whole_target(target)) return false;
        const uint8_t *middle = pixel_in(target, AT(0, 0));
        if (probe_near(middle, after, 0)) return true;
        if (!probe_near(middle, before, 0)) return false;
    }
}

static void check_picture_file(void) {
    mount_file_bytes(get_pictured_file);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){1, 1, 1});
    look_down_at((cog_vec3){0, 400, 0}, 1);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/terrain")));
    static const char id[] = "levels/far.terrain.json";
    const uint8_t black[] = BLACK, green[] = GREEN, blue[] = BLUE, red[] = RED;
    const cog_material look = get_red_look();
    // One that is not there leaves the grounds.
    picture_name = "none.png";
    const cog_entity bare = show_at((cog_vec3){-512, 0, -512}, terrain_api->get(id), look);
    CHECK(step_until_middle(black, red));
    CHECK(strstr(logged, "levels/none.png"));
    destroy_entity(scene_world, bare);
    core_api->resources_unload(&(const char *){id}, 1);
    CHECK(platform_api->test_step());

    picture_name = "green.png";
    memcpy(picture_color, (const uint8_t[]){0, 255, 0, 255}, 4);
    show_at((cog_vec3){-512, 0, -512}, terrain_api->get(id), look);
    CHECK(step_until_middle(black, green));
    // Loaded again it is as it was until the new picture is there too.
    picture_name = "blue.png";
    memcpy(picture_color, (const uint8_t[]){0, 0, 255, 255}, 4);
    core_api->resource_reload(id);
    CHECK(step_until_middle(green, blue));
}

BODY(check_picture_file)

TEST_CHILD(draws_picture_file) {
    compose_drawn();
    cog_decoder_register_builtins();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_picture_file);
}

TEST(a_terrains_file_names_its_picture_which_changes_at_once_and_without_which_the_grounds_are_drawn) {
    CHECK_CHILD_PASSED(draws_picture_file);
}

// ---- the shader's textures

static void check_texture_count(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    const cog_gfx_shader shader = gfx_api->shader_get("cog:shaders/terrain");
    terrain_embed();
    CHECK(settle_shader(shader));
    // All that it can have at once.
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(shader);
    static char defines[32][64];
    const char *all[32];
    CHECK(reflection->flag_count >= 7 && reflection->flag_count <= 32);
    for (uint32_t i = 0; i < reflection->flag_count; i++) {
        snprintf(defines[i], sizeof defines[i], "%s%s", reflection->flags[i].name,
                 reflection->flags[i].has_value ? "=1" : "");
        all[i] = defines[i];
    }
    const cog_gfx_shader full =
        gfx_api->shader_create_variant(core_api->new_resource_id(), shader, all, reflection->flag_count);
    CHECK(settle_shader(full));
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->shader_get_state(full));
    reflection = gfx_api->shader_reflection(full);
    uint32_t texture_count = 0;
    for (uint32_t i = 0; i < reflection->binding_count; i++)
        texture_count += reflection->bindings[i].kind == COG_WGSL_TEXTURE;
    CHECK(texture_count >= 8 && texture_count <= 9);
}

BODY(check_texture_count)

TEST_CHILD(counts_textures) {
    compose_drawn();
    run_offscreen(body_check_texture_count);
}

TEST(cogs_terrain_shader_with_all_it_can_have_takes_9_textures_at_most) {
    struct test_child child;
    SPAWN(counts_textures, &child);
    check_child(&child);
}

// ---- after a lost device

// The weights of the first two channels of each map as a colour, and far away the colour picture's.
static const char weights_wgsl[] =
    "#include cog:wgsl/terrain\n" LAND_WGSL STORE_WGSL
    "@fragment fn fs_color(in: Out) -> @location(0) vec4f {\n"
    "    let splat = cog_terrain_splat(in.i, in.at);\n"
    "    var color = vec3f(splat.weights[0], splat.weights[1], 0.0);\n"
    "//#if HAS_TWO_SPLAT_MAPS\n"
    "    color += splat.weights[4] * vec3f(0.0, 0.0, 1.0) + splat.weights[5] * vec3f(1.0, 1.0, 0.0);\n"
    "//#endif\n"
    "    let picture = cog_terrain_picture(in.i, in.at);\n"
    "    return store(mix(color, picture.rgb, picture.a));\n"
    "}\n";

// A loader of a picture that is all magenta, which so comes back by itself.
static void load_magenta(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const uint8_t magenta[4] = {255, 0, 255, 255};
    gfx_api->texture_create(res, &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .size = {1, 1},
                                                         .data = COG_BYTES(magenta)});
}

static void check_after_loss(void) {
    core_api->loader_register("*.magenta", 0, load_magenta, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    look_down_at((cog_vec3){0, 10, 0}, 2);
    const cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), weights_wgsl, nullptr, 0);
    const cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    // The last two quarters are the second map's.
    uint8_t weights[9][9][4], second[9][9][4] = {};
    paint_quarters(weights);
    for (uint32_t i = 0; i < 81; i++) {
        uint8_t *first = weights[i / 9][i % 9];
        memcpy(second[i / 9][i % 9], &first[2], 2);
        memset(&first[2], 0, 2);
    }
    const cog_entity land = show_at((cog_vec3){-32, 0, -32}, create_terrain(
        (cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = 9,
                           .splat_maps = {&weights[0][0][0], &second[0][0][0]},
                           .color_picture = gfx_api->texture_get("far.magenta")}, give_level), material);
    CHECK(settle_shader(shader) && step_until_drawn(land));
    // What is painted since it was made is there after the loss too.
    paint_area(scene_world, (cog_terrain_area){-8, -8, 17, 17}, 5, 255);
    static uint8_t before[target_width * target_height * 4], after[sizeof before];
    CHECK(read_whole_target(before));
    const uint8_t red[] = RED, green[] = GREEN, blue[] = BLUE, yellow[] = YELLOW, magenta[] = MAGENTA;
    CHECK(probe_near(pixel_in(before, AT(-40, 40)), red, 1) && probe_near(pixel_in(before, AT(40, 40)), green, 1));
    CHECK(probe_near(pixel_in(before, AT(-40, -40)), blue, 1) && probe_near(pixel_in(before, AT(40, -40)), yellow, 1));
    CHECK(probe_near(pixel_in(before, AT(-8, 8)), yellow, 1));

    // The game's own shader goes with the device, and is the game's to make again.
    platform_api->test_lose_device();
    while (gfx_api->shader_get_state(shader) == COG_RESOURCE_READY) CHECK(platform_api->test_step());
    gfx_api->shader_create((cog_resource){shader.id}, weights_wgsl, nullptr, 0);
    CHECK(settle_shader(shader));
    do CHECK(platform_api->test_step());
    while (!was_drawn(land));
    CHECK(read_whole_target(after));
    CHECK(has_same_pixels(after, before, 0));
    look_down_at((cog_vec3){0, 400, 0}, 2);
    CHECK(read_whole_target(after));
    CHECK(probe_near(pixel_in(after, AT(40, 40)), magenta, 1));
}

BODY(check_after_loss)

TEST_CHILD(draws_after_loss) {
    compose_drawn();
    run_offscreen(body_check_after_loss);
}

TEST(a_terrain_is_painted_as_it_was_after_a_device_loss) {
    struct test_child child;
    SPAWN(draws_after_loss, &child);
    check_child(&child);
}

// ---- the splat maps' mips

TEST_CHILD(lays_out_splat_maps) {
    compose();
    // Two of 64 squares side by side along x, with a point of another ground here and there, a line of them along the
    // edge among them, and channels of their own.
    constexpr uint32_t side = 65;
    static uint8_t weights[2][side][side][4];
    for (uint32_t i = 0; i < 2; i++)
        for (uint32_t z = 0; z < side; z++)
            for (uint32_t x = 0; x < side; x++) {
                const uint32_t place = i * 64 + x, mixed = place * 7 + z * 13;
                const uint8_t first = place == 64 || mixed % 11 == 0 ? (uint8_t)(mixed * 5) : 0;
                weights[i][z][x][i] = first, weights[i][z][x][1 - i] = 255 - first;
            }
    const terrain_resource *terrains[2];
    for (uint32_t i = 0; i < 2; i++)
        terrains[i] = terrain_read(create_terrain(
            (cog_terrain_desc){.squares = 64, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = side,
                               .splat_maps = {&weights[i][0][0][0]}}, give_level), nullptr);
    for (uint32_t mip = 0; mip < 3; mip++) {
        const int32_t count = (64 >> mip) + 1;
        uint8_t left[side][4], right[side][4];
        lay_out_column(terrains[0], mip, count - 1, count, left);
        lay_out_column(terrains[1], mip, 0, count, right);
        uint32_t wrong = 0;
        for (int32_t z = 0; z < count; z++) wrong += left[z][0] != right[z][1] || left[z][1] != right[z][0];
        CHECK_EQ_UINT(0, wrong);
        // At a corner, where four meet, the point there alone.
        CHECK(memcmp(left[0], weights[0][0][64], 4) == 0 && memcmp(left[count - 1], weights[0][64][64], 4) == 0);
    }
    // Inside, a mip's texel is the mean of all the points around it, and any region of it alone is as in the whole.
    static uint8_t whole[17][17][4], part[3][5][4];
    terrain_lay_out_splat_maps(terrains[0], &(cog_gfx_texture_region){.mip = 2, .size = {17, 17}}, whole[0][0]);
    terrain_lay_out_splat_maps(terrains[0], &(cog_gfx_texture_region){.mip = 2, .x = 4, .y = 6, .size = {5, 3}},
                              part[0][0]);
    float mean = 0;
    for (int32_t z = -3; z <= 3; z++)
        for (int32_t x = -3; x <= 3; x++)
            mean += (float)(weights[0][24 + z][16 + x][0] * (4 - abs(x)) * (4 - abs(z))) / 256;
    CHECK_EQ_FLOAT(mean, whole[6][4][0], 0.51f);
    for (uint32_t z = 0; z < 3; z++) CHECK(memcmp(part[z], whole[6 + z][4], sizeof part[z]) == 0);
}

TEST(two_splat_maps_side_by_side_have_one_edge_in_every_mip_and_each_texel_is_a_mean_of_its_points) {
    CHECK_CHILD_PASSED(lays_out_splat_maps);
}
