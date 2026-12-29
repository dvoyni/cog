// Terrains made in code and refused, the ground asked for at any point and where terrains meet, and terrains held by a
// prefab's file and a world's save (architecture.md, Terrain), on headless. No plugin of the harness's own process has
// them, so each body is a child's, which registers terrain, and but for the one that loads files, no loop runs.

#include "metrics.h"
#include "terrain/lands.h"
#include "test.h"
#include "text_files.h"

#include "cog.h"

#include <math.h>
#include "cog/test.h"

#include <string.h>

static bool is_near(cog_vec3 expected, cog_vec3 actual) {
    return is_within(1e-3f, expected, actual);
}

// 0 to 65535 stand for 0 to 65535 metres here, so a height is its number.
#define METRES .lowest = 0, .highest = 65535

// ---- on the ground

// Flat, but for one point of the square at (4, 6) risen by 8, which each of its triangles has or has not.
static uint16_t raise_near_corner(uint32_t x, uint32_t z) {
    return x == 4 && z == 6 ? 108 : 100;
}

static uint16_t raise_right_corner(uint32_t x, uint32_t z) {
    return x == 5 && z == 6 ? 108 : 100;
}

TEST_CHILD(asks_by_the_triangle) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_terrain_desc desc = {.squares = 16, .grid_step = 2, METRES};
    show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(desc, raise_near_corner));
    show_terrain(world, (cog_entity){}, (cog_vec3){100, 0, 0}, create_terrain(desc, raise_right_corner));
    // Quarters of the square in, from its corner at (8, 12) metres. The diagonal from (x + 1, z) to (x, z + 1) leaves
    // the near corner to one triangle, and puts half the right corner's rise at the square's middle.
    CHECK_EQ_FLOAT(104, get_point(world, 8.5f, 12.5f).position.y, 1e-3f);
    CHECK_EQ_FLOAT(100, get_point(world, 9, 13).position.y, 1e-3f);
    CHECK_EQ_FLOAT(100, get_point(world, 9.5f, 13.5f).position.y, 1e-3f);
    CHECK_EQ_FLOAT(104, get_point(world, 109, 13).position.y, 1e-3f);
    CHECK_EQ_FLOAT(102, get_point(world, 108.5f, 12.5f).position.y, 1e-3f);
    CHECK_EQ_FLOAT(102, get_point(world, 109.5f, 13.5f).position.y, 1e-3f);
    CHECK_EQ_STR("", logged);
}

TEST(the_ground_is_on_the_triangles_that_one_diagonal_cuts_each_square_into) {
    CHECK_CHILD_PASSED(asks_by_the_triangle);
}

// 3 up for each point along x and 2 for each along z.
static uint16_t give_slope(uint32_t x, uint32_t z) {
    return (uint16_t)(3 * x + 2 * z);
}

// A ridge along z, at x = 8.
static uint16_t raise_ridge(uint32_t x, uint32_t) {
    return (uint16_t)(x < 8 ? x : 16 - x);
}

TEST_CHILD(asks_for_normals) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_terrain_desc desc = {.squares = 16, .grid_step = 2, METRES};
    show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(desc, give_slope));
    show_terrain(world, (cog_entity){}, (cog_vec3){100, 0, 0}, create_terrain(desc, raise_ridge));
    // The same all over a plane, at its edges and corners too.
    const cog_vec3 up_the_slope = cog_vec3_normalize((cog_vec3){-1.5f, 1, -1});
    CHECK(is_near(up_the_slope, get_point(world, 11.3f, 6.1f).normal));
    CHECK(is_near(up_the_slope, get_point(world, 0, 0).normal));
    CHECK(is_near(up_the_slope, get_point(world, 32, 32).normal));
    // Over the ridge it turns bit by bit where the triangles' jumps: straight up on top, and half way there between.
    const cog_vec3 up = {0, 1, 0}, side = cog_vec3_normalize((cog_vec3){-0.5f, 1, 0});
    CHECK(is_near(side, get_point(world, 114, 9).normal));
    const float half = side.x / 2;
    CHECK(is_near((cog_vec3){half, sqrtf(1 - half * half), 0}, get_point(world, 115, 9).normal));
    CHECK(is_near(up, get_point(world, 116, 9).normal));
}

TEST(the_normal_is_smooth_and_mixed_from_the_grid_points_around) {
    CHECK_CHILD_PASSED(asks_for_normals);
}

// ---- holes

static uint16_t give_holed_slope(uint32_t x, uint32_t z) {
    return x == 8 && z == 6 ? 65535 : give_slope(x, z);
}

TEST_CHILD(asks_beside_a_hole) {
    compose();
    const cog_world world = ecs_api->world_create();
    cog_terrain_desc desc = {.squares = 16, .grid_step = 2, METRES};
    show_terrain(world, (cog_entity){}, (cog_vec3){100, 0, 0}, create_terrain(desc, give_holed_slope));
    desc.holes = true;
    const cog_entity holed = show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(desc, give_holed_slope));
    // The middle and a point near each corner of every square: none in the four around the mark, and the slope as it
    // was in all others, their normals with it.
    const cog_vec3 normal = cog_vec3_normalize((cog_vec3){-1.5f, 1, -1});
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < 16 * 16 * 5; i++) {
        const uint32_t x = i / 5 % 16, z = i / 5 / 16, at = i % 5;
        const float u = at == 4 ? 0.5f : at & 1 ? 0.99f : 0.01f, v = at == 4 ? 0.5f : at & 2 ? 0.99f : 0.01f;
        const cog_vec3 place = {((float)x + u) * 2, 0, ((float)z + v) * 2};
        const cog_terrain_point point = get_point(world, place.x, place.z);
        const bool is_hole = (x == 7 || x == 8) && (z == 5 || z == 6);
        wrong += is_hole ? !is_nowhere(point)
                         : !same_entity(holed, point.terrain) || !is_near(normal, point.normal) ||
                               fabsf(point.position.y - (place.x * 1.5f + place.z)) > 1e-3f;
    }
    CHECK_EQ_UINT(0, wrong);
    // Where a terrain has no holes it is the highest peak.
    CHECK_EQ_FLOAT(65535, get_point(world, 116, 12).position.y, 0.01f);
}

TEST(a_hole_is_no_ground_in_every_square_that_touches_its_mark_and_the_land_beside_it_is_as_it_was) {
    CHECK_CHILD_PASSED(asks_beside_a_hole);
}

// ---- which terrain

static uint16_t give_ends(uint32_t x, uint32_t) {
    return x < 8 ? 0 : 65535;
}

TEST_CHILD(asks_a_world) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_terrain_desc desc = {.squares = 16, .grid_step = 0.1f, .lowest = -20, .highest = 480};
    const cog_terrain land = create_terrain(desc, give_ends);
    CHECK(is_nowhere(get_point(world, 0.2f, 0.2f)));

    // Two entities show one terrain, one of them below a node, hidden and on no layer.
    const cog_component transform = scene_api->transform_component(), node = scene_api->node_component();
    const cog_transform moved = {{10, 5, 0}, {0, 0, 0, 1}, {1, 1, 1}};
    const cog_entity raft = entity_in(world, (const cog_component[]){transform, node},
                                      (const void *const[]){&moved, &(cog_node){}}, 2);
    const cog_entity first = show_terrain(world, (cog_entity){}, (cog_vec3){}, land);
    const cog_entity second = show_terrain(world, raft, (cog_vec3){0, 1, 3}, land);
    put(world, second, scene_api->visibility_component(), &(cog_visibility){.layers = 0});
    cog_terrain_point points[4];
    const cog_vec3 places[] = {{10.2f, -7, 3.2f}, {5, 0, 5}, {1.5f, 9, 0.3f}, {0.2f, 0, -0.2f}};
    terrain_api->get_points(world, places, points, 4);
    CHECK(same_entity(second, points[0].terrain) && is_near((cog_vec3){10.2f, -14, 3.2f}, points[0].position));
    CHECK(is_nowhere(points[1]));
    CHECK(same_entity(first, points[2].terrain) && is_near((cog_vec3){1.5f, 480, 0.3f}, points[2].position));
    CHECK(is_nowhere(points[3]));

    // As they stand at the call, with no update since, and in no other world.
    move_to(world, raft, (cog_vec3){20, 5, 0});
    CHECK(is_nowhere(get_point(world, 10.2f, 3.2f)));
    CHECK(same_entity(second, get_point(world, 20.2f, 3.2f).terrain));
    const cog_world other = ecs_api->world_create();
    CHECK(is_nowhere(get_point(other, 0.2f, 0.2f)));
    ecs_api->world_destroy(other);
    CHECK(is_nowhere(get_point((cog_world){}, 0.2f, 0.2f)));
    CHECK_EQ_STR("", logged);
    CHECK(is_nowhere(get_point(other, 0.2f, 0.2f)));
    CHECK(strstr(logged, "terrain_api->get_points: "));

    // A neighbour may stand a hundredth of a step off, and no place falls between the two.
    show_terrain(world, (cog_entity){}, (cog_vec3){1.6008f, 0, 0}, land);
    CHECK(same_entity(first, get_point(world, 1.6004f, 1).terrain));
    CHECK(is_nowhere(get_point(world, -0.002f, 1)));

    terrain_api->destroy(land);
    CHECK(is_nowhere(get_point(world, 0.2f, 0.2f)));
    CHECK(strstr(logged, "terrain_api->get_points: "));
}

TEST(points_are_of_whichever_terrain_stands_there_at_the_call) {
    CHECK_CHILD_PASSED(asks_a_world);
}

static uint16_t give_rough(uint32_t x, uint32_t z) {
    return (uint16_t)(x * 7919 + z * 104729);
}

enum { WORLD_COUNT = 64, ASKER_COUNT = 32, ASKED_COUNT = 50 };

typedef struct asking {
    cog_world worlds[WORLD_COUNT];
    cog_vec3 places[ASKED_COUNT];
    cog_terrain_point points[ASKER_COUNT][WORLD_COUNT][ASKED_COUNT];
} asking;

static bool ask(void *payload, uint32_t index) {
    asking *asked = payload;
    for (int i = 0; i < WORLD_COUNT; i++)
        terrain_api->get_points(asked->worlds[i], asked->places, asked->points[index][i], ASKED_COUNT);
    return true;
}

TEST_CHILD(asks_from_threads) {
    compose();
    static asking asked;
    const cog_terrain land = create_terrain((cog_terrain_desc){.squares = 64, .grid_step = 1, METRES}, give_rough);
    for (int i = 0; i < WORLD_COUNT; i++) {
        asked.worlds[i] = ecs_api->world_create();
        for (int side = 0; side < 2; side++)
            show_terrain(asked.worlds[i], (cog_entity){}, (cog_vec3){64.0f * (float)side, 0, 0}, land);
    }
    cog_rng rng = core_api->rng_seed(3);
    for (int i = 0; i < ASKED_COUNT; i++)
        asked.places[i] = (cog_vec3){140 * core_api->rng_float(&rng), 0, 70 * core_api->rng_float(&rng)};
    // Each world's first question comes from several threads.
    core_api->job_wait(core_api->job_run(ask, &asked, ASKER_COUNT, COG_JOB_HIGH));
    for (int i = 0; i < WORLD_COUNT; i++) {
        cog_terrain_point expected[ASKED_COUNT];
        terrain_api->get_points(asked.worlds[i], asked.places, expected, ASKED_COUNT);
        for (int asker = 0; asker < ASKER_COUNT; asker++)
            CHECK(memcmp(expected, asked.points[asker][i], sizeof expected) == 0);
    }
}

TEST(several_threads_ask_at_once_and_get_what_one_does) {
    CHECK_CHILD_PASSED(asks_from_threads);
}

// ---- where terrains meet

static uint32_t part_x, part_z; // where the terrain being made has its corner in a land of 32 squares
static uint32_t part_unit;      // what its whole numbers count of the land's
static uint32_t part_rise;      // how much higher it is than the land has it

// Even, so that it is whole in twice the unit.
static uint16_t give_land(uint32_t x, uint32_t z) {
    return (uint16_t)(2 * ((x * 7919 + z * 104729 + x * z * 31) % 97) + 200);
}

static height_fn part_of;       // the land it is a part of

static uint16_t give_part(uint32_t x, uint32_t z) {
    const uint16_t height = part_of(part_x + x, part_z + z);
    return height == 65535 ? height : (uint16_t)((height + part_rise) / part_unit);
}

// Shows a quarter of the land in world, x and z 0 or 1, with other heights for the same places in each: its whole
// numbers count another unit, and its entity stands where that puts it right.
static cog_entity show_part(cog_world world, uint32_t x, uint32_t z) {
    part_x = x * 16, part_z = z * 16, part_unit = x + 1;
    const float unit = 0.01f * (float)part_unit, lowest = z ? 5 : 0;
    const cog_terrain part = create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = lowest,
                           .highest = lowest + 65535 * unit, .holes = true}, give_part);
    return show_terrain(world, (cog_entity){}, (cog_vec3){(float)part_x, -lowest, (float)part_z}, part);
}

// How many places on both sides of the lines the quarters meet in have another normal in world than in the whole land.
static uint32_t count_other_normals(cog_world world, cog_world whole) {
    uint32_t count = 0;
    for (float along = 0.25f; along < 32; along += 0.5f)
        for (int side = -1; side <= 1; side += 2) {
            const float across = 16 + 0.02f * (float)side; // past where the terrain before the edge still answers
            count += !is_near(get_point(whole, along, across).normal, get_point(world, along, across).normal);
            count += !is_near(get_point(whole, across, along).normal, get_point(world, across, along).normal);
        }
    return count;
}

TEST_CHILD(asks_along_edges) {
    test_register_headless();
    cog_core_metrics_register();
    register_stepped_clock();
    cog_terrain_builtin_register();
    test_get_apis();
    core_api->on_log(keep_log, nullptr);
    const cog_world world = ecs_api->world_create(), whole = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    show_terrain(whole, (cog_entity){}, (cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 655.35f}, give_land));

    // They come one after another, the last by moving to its place.
    part_of = give_land;
    cog_entity parts[4];
    for (uint32_t i = 0; i < 4; i++) parts[i] = show_part(world, i & 1, i >> 1);
    const cog_vec3 place = {16, -5, 16};
    move_to(world, parts[3], (cog_vec3){16, -5, 17});
    scene_api->update(scene);
    CHECK(count_other_normals(world, whole) > 32);
    move_to(world, parts[3], place);
    scene_api->update(scene);
    CHECK_EQ_UINT(0, count_other_normals(world, whole));

    // Nothing is looked for where nothing changed.
    core_api->metrics_end_frame();
    CHECK(find_metric("cog.terrain.update").value > 0);
    scene_api->update(scene);
    core_api->metrics_end_frame();
    CHECK(find_metric("cog.terrain.update").value == 0);

    // The edge stays as it was once a neighbour has gone, and as it was made where one of other heights has come.
    const cog_vec3 near_part = {20, 0, 15.989f}, far_part = {20, 0, 16.011f};
    const cog_vec3 before = get_point(world, near_part.x, near_part.z).normal;
    destroy_entity(world, parts[3]);
    scene_api->update(scene);
    CHECK(is_near(before, get_point(world, near_part.x, near_part.z).normal));
    part_rise = 100;
    const cog_entity raised = show_part(world, 1, 1);
    scene_api->update(scene);
    const cog_vec3 normal = get_point(world, near_part.x, near_part.z).normal;
    CHECK(!is_near(before, normal));
    CHECK(cog_vec3_length(cog_vec3_sub(normal, get_point(world, far_part.x, far_part.z).normal)) < 0.05f);
    CHECK(same_entity(raised, get_point(world, far_part.x, far_part.z).terrain));
    CHECK_EQ_STR("", logged);
}

TEST(along_an_edge_the_normal_is_that_of_one_land_on_both_sides_from_when_a_neighbour_comes) {
    CHECK_CHILD_PASSED(asks_along_edges);
}

// The land with holes over the lines its quarters meet in, one of them where all four do.
static uint16_t give_holed_land(uint32_t x, uint32_t z) {
    const bool is_mark = (x == 16 && z == 16) || (x == 16 && z >= 4 && z <= 6) || (x == 17 && z == 25) ||
                         (x >= 5 && x <= 8 && z == 16) || (x == 26 && z == 15);
    return is_mark ? 65535 : give_land(x, z);
}

static uint16_t give_slope_down_from_hole(uint32_t x, uint32_t z) {
    return x == 0 && (z == 0 || (z >= 7 && z <= 9)) ? 65535 : (uint16_t)(100 + 3 * (16 + x) + 2 * z);
}

static uint16_t give_slope_up_to_hole(uint32_t x, uint32_t z) {
    return (uint16_t)(100 + 3 * x + 2 * z);
}

TEST_CHILD(asks_beside_holes_over_edges) {
    compose();
    const cog_world world = ecs_api->world_create(), whole = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    show_terrain(whole, (cog_entity){}, (cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 32, .grid_step = 1, .lowest = 0, .highest = 655.35f, .holes = true},
        give_holed_land));
    part_of = give_holed_land;
    for (uint32_t i = 0; i < 4; i++) show_part(world, i & 1, i >> 1);
    scene_api->update(scene);
    CHECK(is_nowhere(get_point(world, 16.5f, 5)) && is_nowhere(get_point(world, 15.5f, 5)));
    CHECK_EQ_UINT(0, count_other_normals(world, whole));

    // A hole on one side of the edge alone, which is that land's own: the slope is the same all along the other's.
    const cog_terrain_desc desc = {.squares = 16, .grid_step = 1, METRES, .holes = true};
    show_terrain(world, (cog_entity){}, (cog_vec3){200, 0, 0}, create_terrain(desc, give_slope_up_to_hole));
    show_terrain(world, (cog_entity){}, (cog_vec3){216, 0, 0}, create_terrain(desc, give_slope_down_from_hole));
    scene_api->update(scene);
    const cog_vec3 normal = cog_vec3_normalize((cog_vec3){-3, 1, -2});
    for (float z = 0.5f; z < 16; z++) {
        CHECK(is_near(normal, get_point(world, 215.5f, z).normal));
        const cog_terrain_point beyond = get_point(world, 216.5f, z);
        CHECK(z < 1 || (z > 6 && z < 10) ? is_nowhere(beyond) : is_near(normal, beyond.normal));
    }
    CHECK_EQ_STR("", logged);
}

TEST(beside_a_hole_over_an_edge_the_normal_is_that_of_one_land_and_one_on_one_side_is_that_side_s_alone) {
    CHECK_CHILD_PASSED(asks_beside_holes_over_edges);
}

TEST_CHILD(shows_unlike_terrains) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    cog_terrain_desc desc = {.squares = 16, .grid_step = 1, METRES};
    // The first is the one that differs, once there are two of the others.
    desc.grid_step = 2;
    show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(desc, give_land));
    desc.grid_step = 1;
    cog_entity shown = {};
    for (int i = 0; i < 2; i++)
        shown = show_terrain(world, (cog_entity){}, (cog_vec3){100.0f + 16.0f * (float)i, 0, 0},
                             create_terrain(desc, give_land));
    scene_api->update(scene);
    CHECK(strstr(logged, " has 16 squares of 2 m a side, and the scene's others 16 of 1 m"));
    CHECK(!strstr(logged, "scaled"));

    logged[0] = 0;
    put(world, shown, scene_api->transform_component(), &(cog_transform){{100, 0, 16}, {0, 1, 0, 0}, {1, 1, 1}});
    scene_api->update(scene);
    CHECK(strstr(logged, " is turned or scaled"));
    CHECK(!strstr(logged, "squares"));
    // Once, though they move on.
    logged[0] = 0;
    move_to(world, shown, (cog_vec3){200, 0, 0});
    scene_api->update(scene);
    CHECK_EQ_STR("", logged);
}

TEST(a_terrain_unlike_the_scene_s_others_or_turned_or_scaled_is_warned_of_once) {
    CHECK_CHILD_PASSED(shows_unlike_terrains);
}

// ---- what is refused

static void check_refused(const char *expected, cog_terrain_desc desc) {
    CHECK(!terrain_api->create(core_api->new_resource_id(), &desc).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

TEST_CHILD(refuses_terrains) {
    compose();
    static const uint16_t heights[17 * 17];
#define CREATE "terrain_api->create: "
#define SIZES ": a terrain in patches of 16 has a power of two from 16 to 4096 a side, and one height more"
    check_refused(CREATE "squares is 17" SIZES, (cog_terrain_desc){17, 1, 0, 1, heights});
    check_refused(CREATE "squares is 8" SIZES, (cog_terrain_desc){8, 1, 0, 1, heights});
    check_refused(CREATE "squares is 8192" SIZES, (cog_terrain_desc){8192, 1, 0, 1, heights});
    check_refused(CREATE "grid_step is 0, not above 0", (cog_terrain_desc){16, 0, 0, 1, heights});
    check_refused(CREATE "highest is 5, not above lowest, 5", (cog_terrain_desc){16, 1, 5, 5, heights});
    check_refused(CREATE "patch_squares is 128, not 16, 32 or 64",
                  (cog_terrain_desc){128, 1, 0, 1, heights, .patch_squares = 128});
    check_refused(CREATE "squares is 16: a terrain in patches of 32 has a power of two from 32 to 4096 a "
                         "side, and one height more",
                  (cog_terrain_desc){16, 1, 0, 1, heights, .patch_squares = 32});
    check_refused(CREATE "heights is NULL", (cog_terrain_desc){16, 1, 0, 1, nullptr});
#undef SIZES
#undef CREATE
}

TEST(a_terrain_that_does_not_fit_is_refused_by_a_message_that_says_what_does) {
    CHECK_CHILD_PASSED(refuses_terrains);
}

// ---- by its id

static cog_mutex holding_back; // held until the terrain may be made

static void load_land(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->mutex_lock(&holding_back);
    create_terrain_into(res, (cog_terrain_desc){.squares = 16, .grid_step = 1, METRES}, give_slope);
    core_api->mutex_unlock(&holding_back);
}

static const char *get_text(const char *path) {
    if (strcmp(path, "hills.prefab.json") == 0)
        return "[{\"entity\": 1, \"cog_transform\": {\"position\": [0, 7, 0]},"
               " \"cog_terrain\": {\"id\": \"hills.land\"}}]";
    return nullptr;
}

static void check_loaded(void) {
    mount_text_files(get_text);
    core_api->loader_register("*.land", 0, load_land, nullptr);
    core_api->mutex_lock(&holding_back);
    const char *const id = "hills.land";
    core_api->resources_load(&id, 1);
    const cog_world world = ecs_api->world_create();
    show_terrain(world, (cog_entity){}, (cog_vec3){}, (cog_terrain){core_api->resource_id(id).id});
    const bool is_there_early = !is_nowhere(get_point(world, 4, 4));
    core_api->mutex_unlock(&holding_back);
    CHECK(!is_there_early);

    const cog_prefab prefab = ecs_api->prefab_get("hills.prefab.json");
    while (ecs_api->prefab_get_state(prefab, true) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    const cog_world copied = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(copied);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = prefab, .count = 1});
    drain(copied, buffer);

    cog_json_writer out = {};
    cog_world_write_json(&out, nullptr, copied, nullptr);
    cog_json in = cog_json_open((cog_bytes){out.ptr, strlen(out.ptr)});
    const cog_world saved = ecs_api->world_create();
    const cog_world_recording read = cog_world_read_json(saved, &in);
    if (read.state == COG_RESOURCE_READY) drain(saved, read.buffer);
    const bool is_id_alone = strstr(out.ptr, "hills.land") && !strstr(out.ptr, "heights");
    core_api->free(out.ptr);
    CHECK(is_id_alone);

    const cog_world worlds[] = {world, copied, saved};
    for (int i = 0; i < 3; i++)
        CHECK(is_near((cog_vec3){4, i ? 27 : 20, 4}, get_point(worlds[i], 4, 4).position));

    // Loaded again by such a loader, it stays as it was changed, and has what was written meanwhile.
    write_height(world, 2, 2, 500);
    core_api->mutex_lock(&holding_back);
    core_api->resource_reload(id);
    write_height(world, 4, 4, 300);
    const float height = read_height(world, 4, 4);
    core_api->mutex_unlock(&holding_back);
    CHECK_EQ_FLOAT(20, height, 1e-3f);
    while (core_api->get_resource_state(id) == COG_RESOURCE_PENDING && platform_api->test_step()) {}
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(300, read_height(world, 4, 4), 1e-3f);
    CHECK_EQ_FLOAT(500, read_height(world, 2, 2), 1e-3f);
}

static int run_check_loaded(void *) {
    check_loaded();
    return 0;
}

TEST_CHILD(loads_a_terrain) {
    compose();
    cog_prefab_loader_register();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_check_loaded, nullptr));
    CHECK_EQ_STR("", logged);
}

TEST(a_terrain_is_no_ground_while_it_loads_and_a_prefabs_file_and_a_save_hold_its_id) {
    CHECK_CHILD_PASSED(loads_a_terrain);
}
