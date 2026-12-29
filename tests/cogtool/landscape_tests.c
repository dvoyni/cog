// cogtool cut-landscape: the files it writes for each terrain, the sizes it takes and refuses, and, in a child that
// runs cog, that what it writes loads and stands as the whole land.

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
                                          " \"grounds\": [0, null],\n"
                                          " \"material\": \"a\\\"b\",\n"
                                          " \"seed\": {\"big\": [ 12345678901234567890.10 ]}}");
    CHECK(landscape && write_land("island.png", 49, 33, get_land_height));
    CHECK(write_scratch("out/island_x0_z0.r16", "an older cut") && write_scratch("out/island_x9_z9.r16", "another's"));
    struct test_child child;
    COGTOOL(&child, "cut-landscape", landscape, in_scratch("out"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "grounds is not cut yet"));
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

// ---- what it refuses

SCRATCH_TEST(a_wrong_landscape_fails_in_one_line_writing_nothing) {
    CHECK(write_land("wrong.png", 40, 33, get_land_height) && write_land("short.png", 32, 33, get_land_height));
    CHECK(write_land("oblong.r16", 49, 33, get_land_height) && write_land("good.r16", 33, 33, get_land_height));
    static const uint8_t bytes[33 * 33];
    CHECK(write_png(in_scratch("coarse.png"), 33, 33, 1, 8, bytes));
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

// What a file of the game's holds, kept until the child ends; ptr NULL where it is not there.
static cog_bytes get_file(const char *path) {
    size_t size;
    const uint8_t *bytes = read_file(in_scratch(path), &size);
    return bytes ? (cog_bytes){bytes, size} : (cog_bytes){};
}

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
    mount_file_bytes(get_file);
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
