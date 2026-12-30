// cogtool cut-landscape: a land it cut is drawn, by pixels, as the same land in one terrain is, near and far, in its
// light, its paint and its colour picture, in a child stepping an offscreen cog_test_run.

#include "scratch.h"

#include "run.h"
#include "scene/builtin/offscreen.h"
#include "terrain/builtin/looks.h"
#include "terrain/lands.h"
#include "text_files.h"

#include "cogtool.h"

#include "cog.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The land: its squares a side, their metres, and its splat points a side, one for every other height.
constexpr uint32_t squares = 128, grid_step = 4, splat_side = squares / 2 + 1;

// Low hills, 0 to 65535 standing for 0 to 60 metres.
static uint16_t get_hill_height(uint32_t x, uint32_t z) {
    return (uint16_t)(20000 + 12000 * sinf((float)x * 0.09f) * cosf((float)z * 0.07f));
}

// How much there is of a ground at a splat point: some everywhere, the last four past the middle alone, so that the
// first terrain has one splat map and the others two, and the first nowhere. In a square of the first terrain's no
// ground has any, so there it is the first after all.
static uint8_t get_weight(uint32_t channel, uint32_t x, uint32_t z) {
    const uint32_t past_x = x > 32 ? x - 32 : 0, past_z = z > 32 ? z - 32 : 0;
    if (x >= 10 && x < 16 && z >= 22 && z < 29) return 0;
    switch (channel) {
    case 1: return (uint8_t)((x + z) * 195 / 128);
    case 2: return (uint8_t)(195 - (x + z) * 195 / 128);
    case 3: return x > 28 && x < 36 ? 60 : 0;
    case 4: return (uint8_t)(past_x * past_x / 16);
    case 5: return (uint8_t)(past_z * past_z / 16);
    case 6: return (uint8_t)(past_x * past_z / 8);
    case 7: return (uint8_t)(past_x * past_z / 16);
    default: return 0;
    }
}

static uint8_t get_color(uint32_t channel, uint32_t x, uint32_t z) {
    return (uint8_t)(channel == 0 ? 250 - 20 * x : channel == 1 ? 60 + 20 * z : 90 + 80 * ((x + z) % 2));
}

// Writes the land's files, a terrain's file for the whole of it, and the landscape's for the four it is cut into.
static bool write_land(void) {
    static uint16_t heights[(squares + 1) * (squares + 1)];
    for (uint32_t i = 0; i < sizeof heights / sizeof *heights; i++)
        heights[i] = get_hill_height(i % (squares + 1), i / (squares + 1));
    static const char keys[] = "{%s\"grid_step\": 4, \"lowest\": 0, \"highest\": 60, \"heights\": \"land.r16\", "
                               "\"splat_maps\": [\"a.png\", \"b.png\"], \"color_picture\": \"colors.png\"}";
    char whole[256], cut[256];
    snprintf(whole, sizeof whole, keys, "");
    snprintf(cut, sizeof cut, keys, "\"squares\": 64, ");
    return write_file(in_scratch("land.r16"), heights, sizeof heights) &&
           write_picture("a.png", splat_side, splat_side, 4, 0, get_weight) &&
           write_picture("b.png", splat_side, splat_side, 4, 4, get_weight) &&
           write_picture("colors.png", 9, 9, 3, 0, get_color) && write_scratch("land.terrain.json", whole) &&
           write_scratch("land.landscape.json", cut);
}

static cog_material create_look(void) {
    static const uint8_t colors[8][4] = {{120, 120, 120, 255}, {255, 160, 160, 255}, {160, 255, 160, 255},
                                         {160, 160, 255, 255}, {90, 160, 160, 255},  {255, 255, 160, 255},
                                         {160, 255, 255, 255}, {255, 255, 255, 255}};
    const cog_gfx_texture set = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA8_SRGB,
                                .size = {1, 1}, .layers = 8, .data = COG_BYTES(colors)});
    const cog_material_texture texture = {"base_color_texture", set};
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/terrain"),
                                                           .textures = &texture, .texture_count = 1});
}

// The terrain of the file at path, its corner at x and z, drawn.
static cog_entity show_file(const char *path, float x, float z, cog_material look) {
    const cog_entity entity = show_terrain(scene_world, (cog_entity){}, (cog_vec3){x, 0, z}, terrain_api->get(path));
    put(scene_world, entity, scene_api->material_component(), &look);
    test_check(step_until_drawn(entity), __FILE__, __LINE__, path);
    return entity;
}

// Where the camera looks down from, in metres, and how close: near, its grounds close by and its picture at the sides;
// the same from further, where the splat maps' mips are read; and from so high that the picture alone is seen.
static const struct {
    float height, pixels_per_metre;
} views[] = {{100, 4}, {100, 0.9f}, {100, 0.3f}, {400, 0.36f}};
constexpr size_t view_count = sizeof views / sizeof *views;

static bool read_views(uint8_t targets[view_count][target_width * target_height * 4]) {
    for (size_t i = 0; i < view_count; i++) {
        look_down_at((cog_vec3){0, views[i].height, 0}, views[i].pixels_per_metre);
        if (!platform_api->test_step() || !settle_variants() || !read_whole_target(targets[i])) return false;
    }
    return true;
}

static void check_drawn(void) {
    mount_file_bytes(get_scratch_file);
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_ambient_light(scene, (cog_vec3){0.4f, 0.4f, 0.4f});
    make_entity((const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
                (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, -1),
                                                       {1, 1, 1}},
                                      &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 1, 1},
                                                   .intensity = 1.5f}}, 2);
    look_down_at((cog_vec3){0, 100, 0}, 0.3f);
    const cog_material look = create_look();
    static uint8_t whole[view_count][target_width * target_height * 4], cut[view_count][sizeof *whole];
    constexpr float half = (float)(squares / 2 * grid_step);
    const cog_entity one = show_file("land.terrain.json", -half, -half, look);
    CHECK(read_views(whole));
    destroy_entity(scene_world, one);
    for (uint32_t i = 0; i < 4; i++) {
        char path[64];
        snprintf(path, sizeof path, "cut/land_x%u_z%u.terrain.json", i % 2, i / 2);
        show_file(path, i % 2 ? 0 : -half, i / 2 ? 0 : -half, look);
    }
    CHECK(read_views(cut));
    for (size_t i = 0; i < view_count; i++) CHECK(has_same_pixels(cut[i], whole[i], 2));
}

BODY(check_drawn)

TEST_CHILD(cuts_and_draws_a_land) {
    scratch();
    test_at_end(remove_scratch);
    CHECK(write_land());
    // In this process, which is given no path of cogtool's.
    CHECK_EQ_INT(0, cut_landscape_command(in_scratch("land.landscape.json"), in_scratch("cut")));
    compose_drawn();
    cog_decoder_register_png();
    core_api->on_log(keep_log, nullptr);
    run_offscreen(body_check_drawn);
    CHECK_EQ_STR("", logged);
}

TEST(a_land_cut_and_drawn_is_the_same_picture_as_the_whole_land_in_one_terrain) {
    struct test_child child;
    SPAWN(cuts_and_draws_a_land, &child);
    check_child(&child);
}
