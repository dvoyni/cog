// Terrains loaded from their files and their heights' (architecture.md, Terrain, A terrain, and Size and heights), on
// headless, each body a child's, which registers terrain. The files are made in the test.

#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <math.h>
#include <string.h>

static const char land_id[] = "levels/hills.terrain.json";

// What the files hold: land_id's text, and the heights beside it.
static const char *land_text;
static uint8_t *heights;
static size_t heights_size;

// 0 to 65535 stand for 0 to 65535 metres, so a height is its number.
#define RANGE "\"lowest\": 0, \"highest\": 65535"

static cog_bytes get_file(const char *path) {
    static const char prefab[] = "[{\"entity\": 1, \"cog_transform\": {\"position\": [100, 7, 0]},"
                                 " \"cog_terrain\": {\"id\": \"levels/hills.terrain.json\"}}]";
    if (strcmp(path, land_id) == 0) return (cog_bytes){land_text, strlen(land_text)};
    if (strcmp(path, "levels/hills.r16") == 0) return (cog_bytes){heights, heights_size};
    if (strcmp(path, "hills.prefab.json") == 0) return (cog_bytes){prefab, strlen(prefab)};
    return (cog_bytes){};
}

// While is_held, the reads of the heights stay under way until complete_held.
static bool is_held;
static cog_fs_request held[4];
static int held_count;

static void read_file(void *, cog_fs_request request, const char *path) {
    const cog_bytes bytes = get_file(path);
    if (is_held && bytes.ptr == heights) held[held_count++] = request;
    else fs_api->complete_read(request, bytes.ptr ? COG_FS_OK : COG_FS_NOT_FOUND, bytes);
}

// Completes the held read at an index with the heights there are now.
static void complete_held(int index) {
    fs_api->complete_read(held[index], COG_FS_OK, (cog_bytes){heights, heights_size});
}

static void step_a_few(void) {
    for (int i = 0; i < 4; i++) platform_api->test_step();
}

// Makes the heights' file, squares + 1 a side, each get_height's in two bytes, the low one first.
static void write_heights_file(uint32_t squares, height_fn get_height) {
    const uint32_t side = squares + 1;
    free(heights);
    heights_size = (size_t)side * side * 2;
    heights = malloc(heights_size);
    for (uint32_t z = 0; z < side; z++) {
        for (uint32_t x = 0; x < side; x++) {
            const uint16_t height = get_height(x, z);
            heights[((size_t)z * side + x) * 2] = (uint8_t)height;
            heights[((size_t)z * side + x) * 2 + 1] = (uint8_t)(height >> 8);
        }
    }
}

// Another height at each point, a row's first more than 255 above the last's.
static uint16_t give_own(uint32_t x, uint32_t z) {
    return (uint16_t)(x + 300 * z);
}

static uint16_t give_level(uint32_t, uint32_t) {
    return 40;
}

static void wait_for_land(void) {
    while (core_api->get_resource_state(land_id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
}

static int run_body(void *body) {
    static const cog_fs_reader reader = {read_file, stat_text_file, list_text_files, release_text_file, nullptr};
    mount_files_of(&reader, nullptr);
    (*(void (**)(void))body)();
    return 0;
}

// Runs body in cog_test_run, which mounts the files above.
static void run_with_files(void (*body)(void)) {
    compose();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, &body));
}

// ---- loaded

static void check_loaded(void) {
    land_text = "{\"grid_step\": 2, " RANGE ", \"heights\": \"hills.r16\"}";
    write_heights_file(64, give_own);
    const cog_world world = ecs_api->world_create();
    is_held = true;
    show_terrain(world, (cog_entity){}, (cog_vec3){}, terrain_api->get(land_id));
    step_a_few();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(land_id));
    CHECK(is_nowhere(get_point(world, 4, 4)));
    is_held = false;
    complete_held(0);
    wait_for_land();
    // Rows run towards +Z, each towards +X, all of them there.
    bool is_whole = true;
    for (uint32_t z = 0; z <= 64; z++)
        for (uint32_t x = 0; x <= 64; x++)
            is_whole &= fabsf(get_point(world, 2 * (float)x, 2 * (float)z).position.y - give_own(x, z)) < 0.01f;
    CHECK(is_whole);
    CHECK(is_nowhere(get_point(world, 129, 4)));

    cog_prefab_loader_register();
    const cog_prefab prefab = ecs_api->prefab_get("hills.prefab.json");
    while (ecs_api->prefab_get_state(prefab, true) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1});
    drain(world, buffer);
    CHECK_EQ_FLOAT(7 + 52 + 300, get_point(world, 204, 2).position.y, 0.01f);
}

TEST_CHILD(loads_a_file) {
    run_with_files(check_loaded);
    CHECK_EQ_STR("", logged);
}

TEST(a_terrains_file_loads_its_heights_row_by_row_from_the_corner_and_a_prefab_holds_it) {
    CHECK_CHILD_PASSED(loads_a_file);
}

// ---- with holes

static uint16_t give_peak(uint32_t x, uint32_t z) {
    return x == 4 && z == 4 ? 65535 : 40;
}

static void check_holes(void) {
    write_heights_file(16, give_peak);
    const cog_world world = ecs_api->world_create();
    land_text = "{\"grid_step\": 1, " RANGE ", \"heights\": \"hills.r16\", \"holes\": true}";
    show_terrain(world, (cog_entity){}, (cog_vec3){}, terrain_api->get(land_id));
    wait_for_land();
    CHECK(is_nowhere(get_point(world, 4, 4)));
    CHECK_EQ_FLOAT(40, get_point(world, 5.5f, 4).position.y, 0.01f);
    land_text = "{\"grid_step\": 1, " RANGE ", \"heights\": \"hills.r16\"}";
    core_api->resource_reload(land_id);
    wait_for_land();
    CHECK_EQ_FLOAT(65535, get_point(world, 4, 4).position.y, 0.01f);
}

TEST_CHILD(loads_holes) {
    run_with_files(check_holes);
    CHECK_EQ_STR("", logged);
}

TEST(the_highest_height_is_a_hole_where_the_terrains_file_says_it_has_holes) {
    CHECK_CHILD_PASSED(loads_holes);
}

// ---- loaded again

static void check_reloaded(void) {
    land_text = "{\"grid_step\": 1, " RANGE ", \"heights\": \"hills.r16\"}";
    write_heights_file(32, give_own);
    const cog_world world = ecs_api->world_create();
    show_terrain(world, (cog_entity){}, (cog_vec3){}, terrain_api->get(land_id));
    wait_for_land();

    // Two reloads, smaller now, the second asked for while the first is under way. What was there stays until the
    // second is whole, and the first, whose file comes later, is dropped.
    is_held = true;
    core_api->resource_reload(land_id);
    step_a_few();
    core_api->resource_reload(land_id);
    step_a_few();
    CHECK_EQ_INT(2, held_count);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(land_id));
    CHECK_EQ_FLOAT(20 + 300 * 2, get_point(world, 20, 2).position.y, 0.01f);
    write_heights_file(16, give_level);
    complete_held(1);
    wait_for_land();
    CHECK_EQ_FLOAT(40, get_point(world, 3, 2).position.y, 0.01f);
    CHECK(is_nowhere(get_point(world, 20, 2)));
    write_heights_file(16, give_own);
    complete_held(0);
    step_a_few();
    CHECK_EQ_FLOAT(40, get_point(world, 3, 2).position.y, 0.01f);

    // Unloaded while it loads, and loaded once more.
    const char *const id = land_id;
    core_api->resource_reload(land_id);
    step_a_few();
    core_api->resources_unload(&id, 1);
    CHECK(is_nowhere(get_point(world, 3, 2)));
    step_a_few();
    is_held = false;
    terrain_api->get(land_id);
    wait_for_land();
    CHECK_EQ_FLOAT(3 + 300 * 2, get_point(world, 3, 2).position.y, 0.01f);
}

TEST_CHILD(reloads_a_file) {
    run_with_files(check_reloaded);
    CHECK_EQ_STR("", logged);
}

TEST(a_terrain_loaded_again_is_as_it_was_until_the_new_one_is_whole) {
    CHECK_CHILD_PASSED(reloads_a_file);
}

// ---- written while it loads again

static float dig_ten(int32_t, int32_t, float height) {
    return height - 10;
}

static float raise_to_70(int32_t, int32_t, float) {
    return 70;
}

static void check_held(void) {
    land_text = "{\"grid_step\": 1, " RANGE ", \"heights\": \"hills.r16\"}";
    write_heights_file(16, give_level);
    const cog_world world = ecs_api->world_create();
    is_held = true;
    show_terrain(world, (cog_entity){}, (cog_vec3){0, 5, 0}, terrain_api->get(land_id));
    step_a_few();
    write_height(world, 3, 3, 90); // to none yet
    complete_held(0);
    wait_for_land();
    CHECK_EQ_FLOAT(45, read_height(world, 3, 3), 0.01f);
    change_area(world, (cog_terrain_area){0, 0, 17, 17}, dig_ten);
    CHECK_EQ_FLOAT(35, read_height(world, 3, 3), 0.01f);

    // Two writes, the one that comes before the loader has begun too, are made in their order once the file's are
    // back, and nothing else is as it was dug.
    core_api->resource_reload(land_id);
    change_area(world, (cog_terrain_area){-4, 2, 12, 4}, raise_to_70);
    step_a_few();
    write_height(world, 4, 3, 80);
    CHECK_EQ_FLOAT(35, read_height(world, 4, 3), 0.01f);
    complete_held(1);
    wait_for_land();
    CHECK_EQ_FLOAT(80, read_height(world, 4, 3), 0.01f);
    CHECK_EQ_FLOAT(70, read_height(world, 0, 2), 0.01f);
    CHECK_EQ_FLOAT(70, read_height(world, 7, 5), 0.01f);
    CHECK_EQ_FLOAT(45, read_height(world, 8, 5), 0.01f);

    // One made after a second reload was asked for waits for that, though the first ends meanwhile.
    core_api->resource_reload(land_id);
    step_a_few();
    core_api->resource_reload(land_id);
    write_height(world, 1, 1, 60);
    complete_held(2);
    step_a_few();
    CHECK_EQ_INT(4, held_count);
    complete_held(3);
    wait_for_land();
    CHECK_EQ_FLOAT(60, read_height(world, 1, 1), 0.01f);
    CHECK_EQ_FLOAT(45, read_height(world, 0, 2), 0.01f);
}

TEST_CHILD(holds_writes) {
    run_with_files(check_held);
    CHECK_EQ_STR("", logged);
}

TEST(what_is_written_while_a_terrain_loads_again_is_made_over_its_files_heights_once_it_has) {
    CHECK_CHILD_PASSED(holds_writes);
}

// ---- warned of and refused

// Loads text as the terrain's file, whose state and last warning or error are then expected.
static void check_file(cog_resource_state expected, const char *message, const char *text) {
    const char *const id = land_id;
    land_text = text;
    logged[0] = '\0';
    core_api->resources_load(&id, 1);
    wait_for_land();
    CHECK_EQ_STR(message, logged);
    CHECK_EQ_INT(expected, core_api->get_resource_state(land_id));
    core_api->resources_unload(&id, 1);
}

static void check_wrong_files(void) {
    write_heights_file(16, give_level);
#define ID "\"levels/hills.terrain.json\": "
    check_file(COG_RESOURCE_READY, ID "line 2: a terrain has no key \"height\"",
               "{\"grid_step\": 1, " RANGE ",\n\"height\": [1, 2],\n\"heights\": \"hills.r16\"}");
    check_file(COG_RESOURCE_FAILED, ID "line 2: grid_step is 0, not above 0",
               "{" RANGE ",\n\"grid_step\": 0,\n\"heights\": \"hills.r16\"}");
    check_file(COG_RESOURCE_FAILED, ID "line 3: highest is 5, not above lowest, 5",
               "{\"highest\": 5,\n\"grid_step\": 1,\n\"lowest\": 5,\n\"heights\": \"hills.r16\"}");
    check_file(COG_RESOURCE_FAILED, ID "line 2: it has no \"grid_step\"", "{" RANGE ", \"heights\": \"hills.r16\"\n}");
    check_file(COG_RESOURCE_FAILED, ID "line 1: heights is \"levels/hills.png\", and heights are read from .r16 alone",
               "{\"heights\": \"hills.png\",\n\"grid_step\": 1, " RANGE "}");
    check_file(COG_RESOURCE_FAILED,
               ID "line 1: heights is \"../a.r16\", no file of the terrain's folder: paths may not contain \"..\"",
               "{\"heights\": \"../a.r16\",\n\"grid_step\": 1, " RANGE "}");
    check_file(COG_RESOURCE_FAILED, ID "terrain: its heights, \"levels/a.r16\", are not found",
               "{\"heights\": \"a.r16\", \"grid_step\": 1, " RANGE "}");
    heights_size = 16 * 16 * 2;
    check_file(COG_RESOURCE_FAILED,
               ID "terrain: its heights, \"levels/hills.r16\", are 512 bytes: a terrain in patches of 16 has 1 "
                  "height more a side than a power of two from 16 to 4096, of 2 bytes each",
               "{\"heights\": \"hills.r16\", \"grid_step\": 1, " RANGE "}");
    check_file(COG_RESOURCE_FAILED, ID "line 2: patch_squares is 48, not 16, 32 or 64",
               "{\"heights\": \"hills.r16\", \"grid_step\": 1, " RANGE ",\n\"patch_squares\": 48}");
    write_heights_file(32, give_level);
    check_file(COG_RESOURCE_READY, "",
               "{\"heights\": \"hills.r16\", \"grid_step\": 1, " RANGE ", \"patch_squares\": 32}");
    check_file(COG_RESOURCE_FAILED,
               ID "terrain: its heights, \"levels/hills.r16\", are 2178 bytes: a terrain in patches of 64 has 1 "
                  "height more a side than a power of two from 64 to 4096, of 2 bytes each",
               "{\"heights\": \"hills.r16\", \"grid_step\": 1, " RANGE ", \"patch_squares\": 64}");
#undef ID
}

TEST_CHILD(loads_wrong_files) {
    run_with_files(check_wrong_files);
}

TEST(what_is_wrong_in_a_terrains_file_is_told_with_its_line) {
    CHECK_CHILD_PASSED(loads_wrong_files);
}
