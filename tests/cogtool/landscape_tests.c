// cogtool cut-landscape: the files it writes for each terrain, its heights, its grounds and its part of the colour
// picture, the sizes it takes and refuses, and, in a child that runs cog, that what it writes loads and stands as the
// whole land. That it is drawn as the whole land is in drawn_landscape_tests.c.

#include "scratch.h"
#include "terrain/lands.h"
#include "text_files.h"

#include "cogtool.h"

#include "cog/test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// 0 to 65535 stand for 0 to 65535 metres, so a height is its number.
#define RANGE "\"lowest\": 0, \"highest\": 65535"

// The land's height at a point: another at each of the first 200 of a row, and more than a byte holds.
static uint16_t get_land_height(uint32_t x, uint32_t z) {
    return (uint16_t)(x + 200 * z);
}

// The same land with one hole, inside the terrain x1_z0 of 16 squares.
static uint16_t get_holed_height(uint32_t x, uint32_t z) {
    return x == 24 && z == 8 ? 65535 : get_land_height(x, z);
}

static void put_height(uint8_t *at, uint16_t height, bool is_high_first) {
    at[is_high_first] = (uint8_t)height, at[!is_high_first] = (uint8_t)(height >> 8);
}

// Writes the land's first width by depth heights in the scratch folder at name, a .r16 or else a 16-bit grey PNG.
static bool write_land(const char *name, uint32_t width, uint32_t depth, height_fn get_height) {
    const bool is_png = !strstr(name, ".r16");
    const size_t size = (size_t)width * depth * 2;
    uint8_t *bytes = malloc(size);
    for (uint32_t z = 0; z < depth; z++)
        for (uint32_t x = 0; x < width; x++) put_height(bytes + 2 * (z * width + x), get_height(x, z), is_png);
    const char *path = in_scratch(name);
    const bool is_written = is_png ? write_png(path, (int)width, (int)depth, 1, 16, bytes)
                                   : write_file(path, bytes, size);
    free(bytes);
    return is_written;
}

// Whether the .r16 cut into out for the terrain of 16 squares at x and z holds its part of a land of width by depth
// heights, whose last row and column stand for those past them.
static bool has_its_heights(uint32_t x, uint32_t z, uint32_t width, uint32_t depth) {
    uint8_t bytes[17 * 17 * 2];
    for (uint32_t i = 0; i < 17 * 17; i++) {
        uint32_t at_x = x * 16 + i % 17, at_z = z * 16 + i / 17;
        if (at_x == width) at_x--;
        if (at_z == depth) at_z--;
        put_height(bytes + 2 * i, get_land_height(at_x, at_z), false);
    }
    char name[64];
    snprintf(name, sizeof name, "out/island_x%u_z%u.r16", x, z);
    return holds(in_scratch(name), bytes, sizeof bytes);
}

// ---- what it writes

SCRATCH_TEST(a_land_is_cut_into_terrains_with_a_file_and_heights_each_and_a_prefab_over_what_was_there) {
    const char *landscape = write_scratch("island.landscape.json",
                                          "{\"squares\": 16, \"grid_step\": 0.50, \"lowest\": -20,\n"
                                          " \"highest\": 480, \"heights\": \"island.png\", \"folder\": \"levels\",\n"
                                          " \"material\": \"a\\\"b\",\n"
                                          " \"seed\": {\"big\": [ 12345678901234567890.10 ]}}");
    CHECK(landscape && write_land("island.png", 49, 33, get_land_height));
    CHECK(write_scratch("out/island_x0_z0.r16", "an older cut") && write_scratch("out/island_x9_z9.r16", "another's"));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("", child.output);
    for (uint32_t i = 0; i < 6; i++) CHECK(has_its_heights(i % 3, i / 3, 49, 33));
    CHECK(has_text(in_scratch("out/island_x2_z1.terrain.json"), "{\n"
                                                                "  \"grid_step\": 0.50,\n"
                                                                "  \"lowest\": -20,\n"
                                                                "  \"highest\": 480,\n"
                                                                "  \"material\": \"a\\\"b\",\n"
                                                                "  \"seed\": {\"big\": [ 12345678901234567890.10 ]},\n"
                                                                "  \"heights\": \"island_x2_z1.r16\"\n"
                                                                "}\n"));
    CHECK(exists(in_scratch("out/island.prefab.json")));
    CHECK(has_text(in_scratch("out/island_x9_z9.r16"), "another's"));
}

SCRATCH_TEST(a_land_one_row_and_one_column_short_has_its_last_ones_twice_and_is_told_of) {
    const char *landscape = write_scratch("island.landscape.json", "{\"squares\": 16, \"grid_step\": 1, " RANGE
                                                                   ", \"heights\": \"island.r16\"}");
    CHECK(landscape && write_land("island.r16", 32, 32, get_land_height));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "written twice"));
    for (uint32_t i = 0; i < 4; i++) CHECK(has_its_heights(i % 2, i / 2, 32, 32));
}

// ---- its paint

// What the splat maps of a land of 2 by 2 terrains hold at a splat point, 4 squares of them to a terrain's side. By
// their channels: 0 is nowhere but in the last terrain; 1 and 9 are everywhere; 2 says 255 everywhere, and holds no
// ground; 4 to 8 are past x 4, so in the terrains on the right alone; 3, 10 and 11 are nowhere. The point 0, 0 has no
// weight at all, but for channel 2.
static uint8_t get_splat_weight(uint32_t channel, uint32_t x, uint32_t z) {
    if (channel == 2) return 255;
    if (!x && !z) return 0;
    if (channel == 0) return x > 4 && z > 4 ? 77 : 0;
    if (channel == 1) return (uint8_t)(100 + x);
    if (channel == 9) return (uint8_t)(z + 1);
    return channel >= 4 && channel <= 8 && x > 4 ? (uint8_t)(channel * 10 + x + z) : 0;
}

// Whether the splat map cut into out at name has 5 points a side and at each what the land has from first_x, first_z
// on, in the four channels, 12 for one that is to be empty.
static bool has_its_weights(const char *name, uint32_t first_x, uint32_t first_z, const uint32_t channels[4]) {
    const picture map = png_read_weights(in_scratch(name));
    bool is_right = map.width == 5 && map.depth == 5 && map.channels == 4;
    for (uint32_t i = 0; i < 5 * 5 * 4 && is_right; i++)
        is_right = map.samples[i] == get_splat_weight(channels[i % 4], first_x + i / 4 % 5, first_z + i / 20);
    if (!is_right) printf("    %s does not hold what it should\n", name);
    free(map.samples);
    return is_right;
}

// Of a picture with an alpha of 0 in places, whose colours stay.
static uint8_t get_color(uint32_t channel, uint32_t x, uint32_t z) {
    return (uint8_t)(channel == 3 ? 85 * (x % 4) : 20 * x + 5 * z + 70 * channel);
}

#define LAND_START "{\"squares\": 16, \"grid_step\": 1, " RANGE ", \"heights\": \"island.r16\", "

SCRATCH_TEST(each_terrain_has_the_grounds_it_uses_as_the_land_has_them_and_its_part_of_the_picture) {
    const char *landscape = write_scratch(
        "island.landscape.json",
        LAND_START "\"splat_maps\": [\"a.png\", \"b.png\", \"c.png\"], \"color_picture\": \"colors.png\",\n"
                   "\"grounds\": [40, 41, null, 43, 44, 45, 46, 47, 48, 49, 50]}");
    CHECK(landscape && write_land("island.r16", 33, 33, get_land_height));
    // The last, of three channels, has none for a fourth.
    CHECK(write_picture("a.png", 9, 9, 4, 0, get_splat_weight));
    CHECK(write_picture("b.png", 9, 9, 4, 4, get_splat_weight));
    CHECK(write_picture("c.png", 9, 9, 3, 8, get_splat_weight));
    CHECK(write_picture("colors.png", 7, 5, 4, 0, get_color));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
#define PAINT_START "{\n  \"grid_step\": 1,\n  \"lowest\": 0,\n  \"highest\": 65535,\n  \"heights\": \"island_"
    // The first ground is among those of the first, where a point has no weight at all.
    CHECK(has_text(in_scratch("out/island_x0_z0.terrain.json"),
                   PAINT_START "x0_z0.r16\",\n  \"splat_maps\": [\"island_x0_z0_splat_0.png\"],\n"
                               "  \"grounds\": [40, 41, 49],\n  \"color_picture\": \"island_x0_z0_color.png\"\n}\n"));
    CHECK(has_text(in_scratch("out/island_x0_z1.terrain.json"),
                   PAINT_START "x0_z1.r16\",\n  \"splat_maps\": [\"island_x0_z1_splat_0.png\"],\n"
                               "  \"grounds\": [41, 49],\n  \"color_picture\": \"island_x0_z1_color.png\"\n}\n"));
    CHECK(has_text(in_scratch("out/island_x1_z1.terrain.json"),
                   PAINT_START "x1_z1.r16\",\n"
                               "  \"splat_maps\": [\"island_x1_z1_splat_0.png\", \"island_x1_z1_splat_1.png\"],\n"
                               "  \"grounds\": [40, 41, 44, 45, 46, 47, 48, 49],\n"
                               "  \"color_picture\": \"island_x1_z1_color.png\"\n}\n"));
    CHECK(has_its_weights("out/island_x0_z0_splat_0.png", 0, 0, (const uint32_t[]){0, 1, 9, 12}));
    CHECK(has_its_weights("out/island_x0_z1_splat_0.png", 0, 4, (const uint32_t[]){1, 9, 12, 12}));
    CHECK(has_its_weights("out/island_x1_z0_splat_0.png", 4, 0, (const uint32_t[]){1, 4, 5, 6}));
    CHECK(has_its_weights("out/island_x1_z0_splat_1.png", 4, 0, (const uint32_t[]){7, 8, 9, 12}));
    CHECK(has_its_weights("out/island_x1_z1_splat_0.png", 4, 4, (const uint32_t[]){0, 1, 4, 5}));
    CHECK(has_its_weights("out/island_x1_z1_splat_1.png", 4, 4, (const uint32_t[]){6, 7, 8, 9}));
    // 7 by 5 pixels, of which each terrain has 4 by 3.
    const picture part = png_read_colors(in_scratch("out/island_x1_z1_color.png"));
    CHECK(part.width == 4 && part.depth == 3 && part.channels == 4);
    for (uint32_t i = 0; i < 4 * 3 * 4; i++)
        CHECK_EQ_INT(get_color(i % 4, 3 + i / 4 % 4, 2 + i / 16), part.samples[i]);
    free(part.samples);
}

// Of 10 grounds at 4 points: 3 and 6 are the least, 6 alone at one of the points, and the rest more the later.
static uint8_t get_many_weight(uint32_t channel, uint32_t x, uint32_t z) {
    if (x && z) return channel == 6 ? 1 : channel == 3 ? 0 : 20;
    return channel == 6 ? 0 : channel == 3 ? 1 : (uint8_t)(channel + 10);
}

SCRATCH_TEST(a_terrain_of_more_than_8_grounds_keeps_the_8_with_the_most_paint_and_the_others_are_told_of) {
    const char *landscape = write_scratch("island.landscape.json",
                                          LAND_START "\"splat_maps\": [\"a.png\", \"b.png\", \"c.png\"],\n"
                                                     "\"grounds\": [0, 1, 2, 30, 4, 5, 60, 7, 8, 9]}");
    CHECK(landscape && write_land("island.r16", 17, 17, get_land_height));
    CHECK(write_picture("a.png", 2, 2, 4, 0, get_many_weight) && write_picture("b.png", 2, 2, 4, 4, get_many_weight) &&
          write_picture("c.png", 2, 2, 4, 8, get_many_weight));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_INT(0, child.exit_code);
    // 1 of 161 at one point of four, and 1 of 117 + 1 at three.
    CHECK(strstr(child.output, "island_x0_z0: it uses 10 grounds"));
    CHECK(strstr(child.output, "left out, 60 on 0.16 %, 30 on 0.64 % of it"));
    size_t size;
    uint8_t *text = read_file(in_scratch("out/island_x0_z0.terrain.json"), &size);
    static const char kept[] = "\"grounds\": [0, 1, 2, 4, 5, 7, 8, 9]\n}\n";
    CHECK(text && size > sizeof kept && memcmp(text + size - (sizeof kept - 1), kept, sizeof kept - 1) == 0);
    free(text);
}

SCRATCH_TEST(splat_maps_and_a_picture_one_row_and_one_column_short_have_their_last_ones_twice) {
    const char *landscape = write_scratch("island.landscape.json", LAND_START "\"splat_maps\": [\"a.png\"], "
                                                                              "\"color_picture\": \"colors.png\"}");
    CHECK(landscape && write_land("island.r16", 33, 33, get_land_height));
    CHECK(write_picture("a.png", 4, 4, 4, 1, get_color) && write_picture("colors.png", 6, 4, 3, 0, get_color));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "a.png: 4 x 4 points, a row and a column short"));
    CHECK(strstr(child.output, "colors.png: 6 x 4 points, a row and a column short"));
    const picture map = png_read_weights(in_scratch("out/island_x1_z1_splat_0.png")),
                  colors = png_read_colors(in_scratch("out/island_x1_z1_color.png"));
    CHECK(map.width == 3 && map.depth == 3 && colors.width == 4 && colors.depth == 3 && colors.channels == 3);
    for (uint32_t i = 0; i < 9; i++) {
        const uint32_t x = i % 3 == 2 ? 3 : 2 + i % 3, z = i / 3 == 2 ? 3 : 2 + i / 3;
        CHECK_EQ_INT(get_color(1, x, z), map.samples[i * 4]);
    }
    CHECK(memcmp(colors.samples + 2 * 3, colors.samples + 3 * 3, 3) == 0);
    CHECK(memcmp(colors.samples + 4 * 3, colors.samples + 8 * 3, 4 * 3) == 0);
    free(map.samples);
    free(colors.samples);
}

// ---- what it refuses

SCRATCH_TEST(a_wrong_landscape_fails_in_one_line_writing_nothing) {
    CHECK(write_land("wrong.png", 40, 33, get_land_height) && write_land("short.png", 32, 33, get_land_height));
    CHECK(write_land("oblong.r16", 49, 33, get_land_height) && write_land("good.r16", 33, 33, get_land_height));
    CHECK(write_land("three.r16", 49, 49, get_land_height));
    static const uint8_t bytes[33 * 33];
    CHECK(write_png(in_scratch("coarse.png"), 33, 33, 1, 8, bytes));
    CHECK(write_picture("splat.png", 9, 9, 3, 0, get_color) && write_picture("small.png", 5, 5, 3, 0, get_color) &&
          write_picture("odd.png", 7, 7, 3, 0, get_color));
    static const struct {
        const char *file, *text, *message;
    } cases[] = {
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"wrong.png\"", "33 or 49 wide and 33 deep"},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"short.png\"", "17 or 33 wide and 33 deep"},
        {"a.landscape.json", "\"squares\": 64, \"heights\": \"good.r16\"", "65 wide and 65 deep"},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"oblong.r16\"", "no square of 16-bit heights"},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"coarse.png\"", "8-bit grey"},
        {"a.landscape.json", "\"squares\": 24, \"heights\": \"good.r16\"", "line 1: squares is 24"},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"good.r16\", \"patch_squares\": 32", "one patch's 32"},
        {"a.landscape.json", "\"squares\": 16", "it has no \"heights\""},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"good.r16\", \"folder\": \"../a\"", "contains \"..\""},
        {"a.json", "\"squares\": 16, \"heights\": \"good.r16\"", "<name>.landscape.json"},
#define PAINTED "\"squares\": 16, \"heights\": \"good.r16\", "
        {"a.landscape.json", PAINTED "\"splat_maps\": [\"odd.png\"]", "the nearest that fit are 5 x 5 or 9 x 9"},
        {"a.landscape.json", PAINTED "\"splat_maps\": [\"splat.png\", \"small.png\"]", "splat maps are of one size"},
        {"a.landscape.json", PAINTED "\"splat_maps\": [\"coarse.png\"]", "a PNG of 8-bit grey; a splat map is read"},
        {"a.landscape.json", PAINTED "\"splat_maps\": [\"splat.png\"], \"grounds\": [0, 1, 2, 3, 4]", "more than 4"},
        {"a.landscape.json", PAINTED "\"splat_maps\": [\"splat.png\"], \"grounds\": [null]", "its grounds name none"},
        {"a.landscape.json", PAINTED "\"grounds\": [0]", "grounds and no splat_maps"},
        {"a.landscape.json", PAINTED "\"color_picture\": \"missing.png\"", "cannot read it"},
        {"a.landscape.json", "\"squares\": 16, \"heights\": \"three.r16\", \"color_picture\": \"small.png\"",
         "4 or 7 wide and 4 or 7 deep"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        char text[256];
        snprintf(text, sizeof text, "{\"grid_step\": 1, " RANGE ", %s}", cases[i].text);
        struct test_child child;
        COGTOOL(&child, "cut-landscape", write_scratch(cases[i].file, text), in_scratch("out"));
        CHECK(failed_in_one_line(&child, 1));
        if (!strstr(child.output, cases[i].message)) printf("    %s", child.output);
        CHECK(strstr(child.output, cases[i].message));
        CHECK(!exists(in_scratch("out")));
    }
}

// ---- loaded

static void check_whole_land(void) {
    cog_prefab_loader_register();
    const cog_prefab prefab = ecs_api->prefab_get("levels/island/island.prefab.json");
    while (ecs_api->prefab_get_state(prefab, true) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_world world = ecs_api->world_create();
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1});
    drain(world, buffer);
    int wrong_points = 0;
    for (uint32_t z = 0; z <= 32; z++) {
        for (uint32_t x = 0; x <= 48; x++) {
            const cog_terrain_point point = get_point(world, 2.5f * (float)x, 2.5f * (float)z);
            // A point is of the square from it on, and the hole takes out the four squares that touch it.
            if ((x == 23 || x == 24) && (z == 7 || z == 8)) wrong_points += !is_nowhere(point);
            else wrong_points += is_nowhere(point) || fabsf(point.position.y - get_land_height(x, z)) > 0.01f;
        }
    }
    CHECK_EQ_INT(0, wrong_points);
}

static int run_check(void *) {
    mount_file_bytes(get_scratch_file);
    check_whole_land();
    return 0;
}

TEST_CHILD(cuts_and_loads_a_land) {
    scratch();
    test_at_end(remove_scratch);
    const char *landscape = write_scratch("island.landscape.json",
                                          "{\"squares\": 16, \"folder\": \"levels/island\", \"grid_step\": 2.5, " RANGE
                                          ", \"heights\": \"island.png\", \"holes\": true}");
    CHECK(landscape && write_land("island.png", 49, 33, get_holed_height));
    // In this process, which is given no path of cogtool's.
    CHECK_EQ_INT(0, cut_landscape_command(landscape, in_scratch("levels/island")));
#define TERRAIN_START "{\n  \"grid_step\": 2.5,\n  \"lowest\": 0,\n  \"highest\": 65535,\n  \"heights\": "
    CHECK(has_text(in_scratch("levels/island/island_x0_z0.terrain.json"), TERRAIN_START "\"island_x0_z0.r16\"\n}\n"));
    CHECK(has_text(in_scratch("levels/island/island_x1_z0.terrain.json"),
                   TERRAIN_START "\"island_x1_z0.r16\",\n  \"holes\": true\n}\n"));
    compose();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_check, nullptr));
    CHECK_EQ_STR("", logged);
}

TEST(what_it_writes_loads_and_its_prefab_stands_as_the_whole_land) {
    CHECK_CHILD_PASSED(cuts_and_loads_a_land);
}
