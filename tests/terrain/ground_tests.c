// The grounds a terrain is painted with (architecture.md, Terrain, Grounds and splat maps), on headless, each body a
// child's, which registers terrain: the strongest asked for at a point, from a desc's bytes and from a file's splat map
// and list, the material a file names, what is painted while a file loads again, and what is refused. What is drawn is
// in builtin/ground_tests.c.

#include "gfx/png.h"
#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"
#include "cog/test.h"

#include <string.h>

static uint16_t give_level(uint32_t, uint32_t) {
    return 40;
}

static uint32_t get_ground(cog_world world, float x, float z) {
    return get_point(world, x, z).ground;
}

// ---- from code

// Weights of 5 points a side: the first ground left of x 2, the second right of it, the third in the far row, and the
// fourth everywhere more than any.
static void fill_weights(uint8_t weights[5][5][4]) {
    for (uint32_t z = 0; z < 5; z++)
        for (uint32_t x = 0; x < 5; x++)
            memcpy(weights[z][x], (const uint8_t[]){z < 4 && x < 2 ? 200 : 0, z < 4 && x >= 2 ? 100 : 0, z == 4 ? 9 : 0,
                                                    250}, 4);
}

TEST_CHILD(asks_for_grounds) {
    compose();
    const cog_world world = ecs_api->world_create();
    uint8_t weights[5][5][4];
    fill_weights(weights);
    uint32_t grounds[] = {7, 0, 300};
    // 4 squares to a splat point, half a metre each.
    cog_terrain_desc desc = {.squares = 16, .grid_step = 0.5f, .lowest = 0, .highest = 100, .splat_points = 5,
                             .splat_maps = {&weights[0][0][0]}, .grounds = grounds, .ground_count = 3};
    show_terrain(world, (cog_entity){}, (cog_vec3){10, 0, 0}, create_terrain(desc, give_level));
    memset(weights, 0, sizeof weights); // the terrain has its own
    grounds[0] = 5;
    CHECK_EQ_UINT(7, get_ground(world, 10, 0));
    // Between the points at 2 and 4 metres the first goes from 200 to 0 and the second from 0 to 100: alike at a third
    // of the way from the latter.
    CHECK_EQ_UINT(7, get_ground(world, 13.3f, 3));
    CHECK_EQ_UINT(0, get_ground(world, 13.4f, 3));
    CHECK_EQ_UINT(300, get_ground(world, 18, 8));
    cog_terrain_hit hit;
    CHECK(terrain_api->raycast(world, (cog_ray){{11, 50, 7.99f}, {0, -1, 0}}, &hit));
    CHECK_EQ_UINT(300, hit.point.ground);

    // Of 8, the first channel of the second map has less than the first map's strongest, and its third more. The one
    // left out has more than any.
    fill_weights(weights);
    uint8_t second[5][5][4];
    for (uint32_t i = 0; i < 25; i++)
        memcpy(second[i / 5][i % 5], (const uint8_t[]){50, 0, i % 5 == 4 ? 255 : 0, 255}, 4);
    const uint32_t of_two[] = {7, 0, 300, 3, 20, 21, 22};
    cog_terrain_desc two = desc;
    two.splat_maps[0] = &weights[0][0][0];
    two.splat_maps[1] = &second[0][0][0];
    two.grounds = of_two;
    two.ground_count = 7;
    show_terrain(world, (cog_entity){}, (cog_vec3){70, 0, 0}, create_terrain(two, give_level));
    CHECK_EQ_UINT(3, get_ground(world, 71, 3)); // the first map's fourth, which counts now
    CHECK_EQ_UINT(22, get_ground(world, 78, 3));

    // Without numbers each channel is its own, and nothing at a point is the first.
    fill_weights(weights);
    memset(weights[0], 0, sizeof weights[0]);
    desc.grounds = nullptr;
    desc.ground_count = 0;
    show_terrain(world, (cog_entity){}, (cog_vec3){30, 0, 0}, create_terrain(desc, give_level));
    CHECK_EQ_UINT(3, get_ground(world, 31, 3));
    CHECK_EQ_UINT(0, get_ground(world, 31, 0));
    // Without a splat map all of it is ground 0.
    desc.splat_maps[0] = nullptr;
    show_terrain(world, (cog_entity){}, (cog_vec3){50, 0, 0}, create_terrain(desc, give_level));
    CHECK_EQ_UINT(0, get_ground(world, 51, 3));
    CHECK_EQ_STR("", logged);
}

TEST(a_point_and_a_rays_hit_tell_the_number_of_the_strongest_ground_there) {
    CHECK_CHILD_PASSED(asks_for_grounds);
}

static void check_refused(cog_terrain_desc desc, const char *message) {
    CHECK_EQ_UINT(0, create_terrain(desc, give_level).id);
    CHECK_EQ_STR(message, core_api->get_last_error());
}

TEST_CHILD(refuses_splat_maps) {
    compose();
    static const uint8_t weights[33 * 33 * 4];
    const uint32_t grounds[8] = {};
    cog_terrain_desc desc = {.squares = 16, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = 33,
                             .splat_maps = {weights}};
#define CALL "terrain_api->create: "
    check_refused(desc, CALL "splat_points is 33: a splat map of a terrain of 16 squares has 1 point more a side than "
                        "a power of two from 1 to 16");
    desc.splat_points = 16;
    check_refused(desc, CALL "splat_points is 16: a splat map of a terrain of 16 squares has 1 point more a side than "
                        "a power of two from 1 to 16");
    desc.splat_points = 17;
    desc.grounds = grounds;
    desc.ground_count = 5;
    check_refused(desc, CALL "ground_count is 5, more than 4: 4 for each splat map");
    desc.splat_maps[1] = weights;
    desc.ground_count = 9;
    check_refused(desc, CALL "ground_count is 9, more than 8: 4 for each splat map");
    desc.ground_count = 8;
    desc.splat_maps[0] = nullptr;
    check_refused(desc, CALL "splat_maps has a second and no first");
    desc.splat_maps[0] = weights;
    const cog_gfx_texture picture = gfx_api->texture_create(
        core_api->new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {1, 1}});
    gfx_api->texture_destroy(picture);
    desc.color_picture = picture;
    CHECK_EQ_UINT(0, create_terrain(desc, give_level).id);
    CHECK(strstr(core_api->get_last_error(), CALL));
#undef CALL
}

TEST(a_splat_map_of_a_wrong_size_one_with_no_first_too_many_grounds_and_a_stale_picture_are_refused) {
    CHECK_CHILD_PASSED(refuses_splat_maps);
}

// ---- from files

static const char land_id[] = "levels/hills.terrain.json";

// What the files hold: land_id's text, its heights, and the splat maps beside them, the first's pixels all pixel, and
// the second's, half as many squares a side, or as many for has_same_size, all of its first ground.
static const char *land_text;
static uint16_t heights[17 * 17];
static uint8_t pixel[4];
static cog_size splat_size = {9, 9};
static bool has_same_size;

// The PNG of size whose pixels are all color, in the place of last.
static cog_bytes make_png(cog_bytes last, const uint8_t color[4], cog_size size) {
    uint8_t pixels[17 * 17 * 4];
    for (int32_t i = 0; i < size.w * size.h; i++) memcpy(&pixels[i * 4], color, 4);
    core_api->free((void *)last.ptr);
    return png_of(pixels, size);
}

static cog_bytes get_file(const char *path) {
    static cog_bytes splat, second;
    if (strcmp(path, land_id) == 0) return (cog_bytes){land_text, strlen(land_text)};
    if (strcmp(path, "levels/hills.r16") == 0) return COG_BYTES(heights);
    if (strcmp(path, "levels/grey.png") == 0) return (cog_bytes){"no PNG", 6};
    if (strcmp(path, "levels/second.png") == 0) {
        static const uint8_t strongest[4] = {255, 0, 0, 0};
        return second = make_png(second, strongest, has_same_size ? splat_size : (cog_size){5, 5});
    }
    if (strcmp(path, "levels/splat.png") != 0) return (cog_bytes){};
    return splat = make_png(splat, pixel, splat_size);
}

static void wait_for_land(void) {
    while (core_api->get_resource_state(land_id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
}

static int run_body(void *body) {
    mount_file_bytes(get_file);
    (*(void (**)(void))body)();
    return 0;
}

static void run_with_files(void (*body)(void)) {
    compose();
    cog_material_loader_register();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_body, &body));
}

#define LAND "\"grid_step\": 1, \"lowest\": 0, \"highest\": 9, \"heights\": \"hills.r16\""

// The material that an entity of the scene's world has.
static cog_material read_material(cog_world world, cog_entity entity) {
    const cog_material *held = ecs_api->entity_read(world, entity, scene_api->material_component());
    return held ? *held : (cog_material){};
}

static void check_loaded(void) {
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    land_text = "{" LAND ", \"splat_maps\": [\"splat.png\"], \"grounds\": [12, 3, 5],"
                " \"material\": \"looks/summer.material.json\"}";
    // Its fourth weight is 0, by which a browser's decoder would multiply the others.
    memcpy(pixel, (const uint8_t[]){20, 90, 80, 0}, 4);
    const cog_terrain land = terrain_api->get(land_id);
    const cog_entity bare = show_terrain(world, (cog_entity){}, (cog_vec3){}, land),
                     own = show_terrain(world, (cog_entity){}, (cog_vec3){100, 0, 0}, land);
    const cog_material games = scene_api->material_get("cog:materials/default");
    put(world, own, scene_api->material_component(), &games);
    wait_for_land();
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(land_id));
    CHECK_EQ_UINT(3, get_ground(world, 4, 4));
    scene_api->update(scene);
    CHECK_EQ_UINT(core_api->resource_id("looks/summer.material.json").id, read_material(world, bare).id);
    CHECK_EQ_UINT(games.id, read_material(world, own).id);

    // With a second map, and grounds for its first channel alone.
    has_same_size = true;
    land_text = "{" LAND ", \"grounds\": [12, 3, 5, 4, 8], \"splat_maps\": [\"splat.png\", \"second.png\"]}";
    core_api->resource_reload(land_id);
    wait_for_land();
    CHECK_EQ_UINT(8, get_ground(world, 4, 4));

    // Loaded again, all of it is its files' as they are now, on an entity it was given to too.
    land_text = "{" LAND ", \"splat_maps\": [\"splat.png\"], \"material\": \"looks/winter.material.json\"}";
    memcpy(pixel, (const uint8_t[]){1, 2, 3, 4}, 4);
    core_api->resource_reload(land_id);
    wait_for_land();
    CHECK_EQ_UINT(3, get_ground(world, 4, 4));
    scene_api->update(scene);
    CHECK_EQ_UINT(core_api->resource_id("looks/winter.material.json").id, read_material(world, bare).id);
    CHECK_EQ_UINT(games.id, read_material(world, own).id);
    land_text = "{" LAND "}";
    core_api->resource_reload(land_id);
    wait_for_land();
    CHECK_EQ_UINT(0, get_ground(world, 4, 4));
    scene_api->update(scene);
    CHECK_EQ_UINT(scene_api->material_get("cog:materials/terrain").id, read_material(world, bare).id);
}

TEST_CHILD(loads_grounds) {
    run_with_files(check_loaded);
}

TEST(a_terrains_file_gives_its_splat_map_its_grounds_and_its_material_which_an_entitys_own_goes_before) {
    CHECK_CHILD_PASSED(loads_grounds);
}

static void check_repainted(void) {
    const cog_world world = ecs_api->world_create();
    land_text = "{" LAND ", \"splat_maps\": [\"splat.png\"], \"grounds\": [12, 3, 5]}";
    memcpy(pixel, (const uint8_t[]){55, 200, 0, 0}, 4);
    show_terrain(world, (cog_entity){}, (cog_vec3){}, terrain_api->get(land_id));
    wait_for_land();
    const cog_terrain_area area = {2, 2, 7, 7};
    paint_area(world, area, 5, 255);
    CHECK_EQ_UINT(5, get_ground(world, 4, 4));

    // Two are held, and made over the file's in their order: the second takes half of the first.
    core_api->resource_reload(land_id);
    paint_area(world, area, 5, 200);
    fill_area(world, area, 7);
    paint_area(world, area, 12, 155);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 5));
    wait_for_land();
    CHECK_EQ_UINT(155, read_weight(world, 4, 4, 12));
    CHECK_EQ_FLOAT(100 * 200 / 243.0f, read_weight(world, 4, 4, 5), 1);
    CHECK_EQ_FLOAT(7, read_height(world, 4, 4), 1e-3f);

    core_api->resource_reload(land_id);
    wait_for_land();
    CHECK_EQ_UINT(55, read_weight(world, 4, 4, 12));
    CHECK_EQ_UINT(200, read_weight(world, 4, 4, 3));
    CHECK_EQ_UINT(0, read_weight(world, 4, 4, 5));
}

TEST_CHILD(reloads_repainted) {
    run_with_files(check_repainted);
    CHECK_EQ_STR("", logged);
}

TEST(a_terrain_loaded_again_is_painted_as_its_file_is_and_then_as_was_written_meanwhile) {
    CHECK_CHILD_PASSED(reloads_repainted);
}

// Loads text as the terrain's file, whose last error is then message.
static void check_file(const char *message, const char *text) {
    const char *const id = land_id;
    land_text = text;
    logged[0] = '\0';
    core_api->resources_load(&id, 1);
    wait_for_land();
    CHECK_EQ_STR(message, logged);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(land_id));
    core_api->resources_unload(&id, 1);
}

static void check_wrong_files(void) {
#define ID "\"levels/hills.terrain.json\": "
    check_file(ID "line 2: splat_maps has more than 2, of 4 grounds each",
               "{" LAND ",\n\"splat_maps\": [\"splat.png\", \"splat.png\", \"splat.png\"]}");
    check_file(ID "line 2: it has 5 grounds, more than 4 for each splat map",
               "{" LAND ", \"splat_maps\": [\"splat.png\"],\n\"grounds\": [0, 1, 2, 3, 4]}");
    check_file(ID "line 1: grounds has more than 8, and a terrain has 8 at most",
               "{" LAND ", \"grounds\": [0, 1, 2, 3, 4, 5, 6, 7, 8]}");
    check_file(ID "terrain: its splat map, \"levels/second.png\", is 5x5, and the first 9x9: both are of one size",
               "{" LAND ", \"splat_maps\": [\"splat.png\", \"second.png\"]}");
    check_file(ID "line 1: it has grounds and no splat_maps", "{" LAND ", \"grounds\": [0]}");
    check_file(ID "terrain: its splat map, \"levels/grey.png\": it is no PNG",
               "{" LAND ", \"splat_maps\": [\"grey.png\"]}");
    check_file(ID "terrain: its splat map's weights, \"levels/a.png\", are not found",
               "{" LAND ", \"splat_maps\": [\"a.png\"]}");
    splat_size = (cog_size){8, 8};
    check_file(ID "terrain: its splat map, \"levels/splat.png\", is 8x8: that of a terrain of 16 squares has 1 point "
                  "more a side than a power of two from 1 to 16",
               "{" LAND ", \"splat_maps\": [\"splat.png\"]}");
#undef ID
}

TEST_CHILD(loads_wrong_grounds) {
    run_with_files(check_wrong_files);
}

TEST(what_is_wrong_with_a_files_splat_map_or_its_grounds_is_told) {
    CHECK_CHILD_PASSED(loads_wrong_grounds);
}
