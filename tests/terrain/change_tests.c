// Heights, holes and grounds read and changed while the game runs (architecture.md, Terrain, Changing it), on headless:
// over the edges of terrains, past them and past their ranges, what a ray meets right after, and what a ground written
// leaves of the others. Each body is a child's, which registers terrain. What rests on the heights is held to a terrain
// made with them, in builtin/patch_tests.c and builtin/draw_tests.c, what is painted is looked at in
// builtin/ground_tests.c, and what loads again is in file_tests.c and ground_tests.c.

#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static uint16_t give_middle(uint32_t, uint32_t) {
    return 32768;
}

// ---- read and written

// Another height at each point, within every range below.
static float give_own(int32_t x, int32_t z, float) {
    return 20 + 0.25f * (float)x + 0.5f * (float)z;
}

static float keep_height(int32_t, int32_t, float height) {
    return height;
}

TEST_CHILD(reads_and_writes) {
    compose();
    const cog_world world = ecs_api->world_create();
    // Side by side along x, from the grid's point -16 to 16, of other heights and ranges. The second is a little off.
    show_terrain(world, (cog_entity){}, (cog_vec3){-8, -5, 0}, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 0.5f, .lowest = 0, .highest = 100, .holes = true}, give_middle));
    const cog_entity right = show_terrain(world, (cog_entity){}, (cog_vec3){0.004f, 10, 0}, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 0.5f, .lowest = -20, .highest = 60}, give_middle));
    // Of another step, which no area counts.
    const cog_entity other = show_terrain(world, (cog_entity){}, (cog_vec3){0, 0, 0}, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 2, .lowest = 0, .highest = 10}, give_middle));

    // Past every edge but one.
    const cog_terrain_area area = {-20, 3, 40, 20};
    float heights[20][40];
    change_area(world, area, give_own);
    terrain_api->read_heights(world, area, &heights[0][0]);
    uint32_t wrong = 0;
    for (int32_t z = 0; z < 20; z++) {
        for (int32_t x = 0; x < 40; x++) {
            const bool is_land = x >= 4 && x <= 36 && z <= 13;
            const float expected = is_land ? give_own(x - 20, z + 3, 0) : COG_TERRAIN_HOLE;
            wrong += fabsf(heights[z][x] - expected) > 1e-3f;
        }
    }
    CHECK_EQ_UINT(0, wrong);
    CHECK_EQ_FLOAT(45, read_height(world, -4, 2), 1e-3f); // before the area

    // Cut to the range, whose top a hole's mark is no part of.
    write_height(world, -4, 2, 1000);
    CHECK_EQ_FLOAT(95, read_height(world, -4, 2), 2e-3f);
    CHECK(!is_nowhere(get_point(world, -2, 1)));
    write_height(world, -4, 2, -1000);
    CHECK_EQ_FLOAT(-5, read_height(world, -4, 2), 1e-3f);
    write_height(world, 4, 2, 1000);
    CHECK_EQ_FLOAT(70, read_height(world, 4, 2), 1e-3f);

    // A hole goes where terrains have them, stays as it is written back, and a height closes it.
    CHECK_EQ_STR("", logged);
    const cog_terrain_area across = {-2, 8, 5, 1};
    fill_area(world, across, COG_TERRAIN_HOLE);
    CHECK(strstr(logged, "is not made with holes, so a hole written into it changes nothing"));
    logged[0] = '\0';
    fill_area(world, across, COG_TERRAIN_HOLE);
    CHECK_EQ_STR("", logged);
    CHECK(read_height(world, -1, 8) == COG_TERRAIN_HOLE);
    CHECK(is_nowhere(get_point(world, -0.25f, 4.25f)));
    CHECK_EQ_FLOAT(24, read_height(world, 0, 8), 1e-3f); // the right one's
    change_area(world, across, keep_height);
    CHECK(read_height(world, -1, 8) == COG_TERRAIN_HOLE);
    change_area(world, across, give_own);
    CHECK_EQ_FLOAT(give_own(-1, 8, 0), get_point(world, -0.5f, 4).position.y, 1e-3f);

    // Each has the row they share.
    destroy_entity(world, other);
    destroy_entity(world, right);
    CHECK_EQ_FLOAT(give_own(0, 8, 0), read_height(world, 0, 8), 1e-3f);
    CHECK(read_height(world, 1, 8) == COG_TERRAIN_HOLE);

    CHECK_EQ_STR("", logged);
    terrain_api->write_heights(world, across, nullptr);
    CHECK_EQ_STR("terrain_api->write_heights: heights is NULL", core_api->get_last_error());
    CHECK(read_height((cog_world){}, 0, 8) == COG_TERRAIN_HOLE);
    ecs_api->world_destroy(world);
    write_height(world, 0, 8, 1);
    CHECK(strstr(core_api->get_last_error(), "terrain_api->write_heights: "));
}

TEST(a_read_after_a_write_gives_what_was_written_in_every_terrain_under_the_area) {
    CHECK_CHILD_PASSED(reads_and_writes);
}

// ---- a ray right after

// How high the ground is that a ray straight down at 40, 40 meets, NAN for none.
static float cast_down(cog_world world) {
    cog_terrain_hit hit;
    const cog_ray ray = {{40, 500, 40}, {0, -1, 0}};
    return terrain_api->raycast(world, ray, &hit) ? hit.point.position.y : NAN;
}

static uint16_t give_flat_with_hole(uint32_t x, uint32_t z) {
    return x >= 60 && x <= 90 && z >= 60 && z <= 90 ? 65535 : 32768;
}

TEST_CHILD(casts_after_writes) {
    compose();
    const cog_world world = ecs_api->world_create();
    show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 128, .grid_step = 0.5f, .lowest = 0, .highest = 100, .holes = true},
        give_flat_with_hole));
    const cog_terrain_area area = {70, 70, 21, 21};
    // Closed, all of its patch having been a hole, then raised, lowered, and opened again.
    CHECK(isnan(cast_down(world)));
    static const float heights[] = {30, 90, 10};
    for (uint32_t i = 0; i < 3; i++) {
        fill_area(world, area, heights[i]);
        CHECK_EQ_FLOAT(heights[i], cast_down(world), 2e-3f);
    }
    fill_area(world, area, COG_TERRAIN_HOLE);
    CHECK(isnan(cast_down(world)));
    CHECK_EQ_STR("", logged);
}

TEST(a_ray_meets_the_ground_as_it_was_last_written_before_any_update) {
    CHECK_CHILD_PASSED(casts_after_writes);
}

// ---- grounds

static uint16_t give_level(uint32_t, uint32_t) {
    return 0;
}

// Shows a terrain of 16 squares, its corner at place, whose splat maps of points a side have weights everywhere, count
// of them, one for each of grounds.
static cog_entity show_painted(cog_world world, cog_vec3 place, uint32_t points, const uint32_t *grounds,
                               const uint8_t *weights, uint32_t count) {
    static uint8_t maps[2][17 * 17 * 4];
    memset(maps, 0, sizeof maps);
    for (uint32_t i = 0; i < points * points; i++)
        for (uint32_t channel = 0; channel < count; channel++)
            maps[channel / 4][i * 4 + channel % 4] = weights[channel];
    return show_terrain(world, (cog_entity){}, place, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = 0, .highest = 1, .splat_points = points,
                           .splat_maps = {maps[0], count > 4 ? maps[1] : nullptr}, .grounds = grounds,
                           .ground_count = count}, give_level));
}

// Whether the point x, z of the world's grid is one of the splat map's of the terrain there, of the two below.
static bool is_splat_point(int32_t x, int32_t z) {
    const int32_t spacing = x < 0 ? 4 : 2;
    return x % spacing == 0 && z % spacing == 0;
}

TEST_CHILD(paints) {
    compose();
    const cog_world world = ecs_api->world_create();
    // Side by side along x, meeting at 0, of the same grounds in other channels, the left one's with a point every 4
    // squares and the right one's every 2. All add up to 200, not 255.
    show_painted(world, (cog_vec3){-16, 0, 0}, 5, (const uint32_t[]){7, 3, 12, 5}, (const uint8_t[]){0, 120, 80, 0}, 4);
    const cog_entity right = show_painted(world, (cog_vec3){}, 9, (const uint32_t[]){12, 1, 2, 4, 3, 7},
                                          (const uint8_t[]){80, 0, 0, 0, 120, 0}, 6);
    CHECK_EQ_UINT(153, read_weight(world, -3, 5, 3));
    CHECK_EQ_UINT(102, read_weight(world, 0, 5, 12));

    // Over all of both and past them. The values on their splat points alone count, here a slope's, so a read between
    // them, which mixes, gives the slope back.
    uint8_t weights[21][41], read[21][41];
    for (int32_t z = 0; z < 21; z++)
        for (int32_t x = 0; x < 41; x++) weights[z][x] = is_splat_point(x - 20, z - 2) ? (uint8_t)(60 + 3 * x) : 255;
    const cog_terrain_area area = {-20, -2, 41, 21};
    terrain_api->write_ground(world, area, 7, &weights[0][0]);
    terrain_api->read_ground(world, area, 7, &read[0][0]);
    uint32_t wrong = 0;
    for (int32_t z = 0; z < 21; z++)
        for (int32_t x = 0; x < 41; x++)
            wrong += read[z][x] != (x >= 4 && x <= 36 && z >= 2 && z <= 18 ? 60 + 3 * x : 0);
    CHECK_EQ_UINT(0, wrong);
    // The others share the 135 that are left at 0 as 120 to 80, alike in both terrains.
    CHECK_EQ_UINT(120, read_weight(world, 0, 4, 7));
    CHECK_EQ_UINT(81, read_weight(world, 0, 4, 3));
    CHECK_EQ_UINT(54, read_weight(world, 0, 4, 12));
    CHECK_EQ_UINT(3, get_point(world, -16, 4).ground);
    CHECK_EQ_UINT(7, get_point(world, 16, 4).ground);
    paint_area(world, (cog_terrain_area){0, 4, 1, 1}, 7, 119);
    const uint8_t of_right = read_weight(world, 0, 4, 3);
    CHECK_EQ_UINT(119, read_weight(world, 0, 4, 7));

    // One that a terrain does not have is no paint there, and neither is a 0 written back.
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(0, read_weight(world, -8, 4, 1));
    paint_area(world, (cog_terrain_area){-8, 4, 5, 1}, 1, 0);
    CHECK_EQ_STR("", logged);
    paint_area(world, (cog_terrain_area){-8, 4, 17, 1}, 1, 250);
    CHECK(strstr(logged, "does not have ground 1, so painting it there changes nothing"));
    logged[0] = '\0';
    paint_area(world, (cog_terrain_area){-8, 4, 17, 1}, 1, 200);
    CHECK_EQ_STR("", logged);
    CHECK_EQ_UINT(0, read_weight(world, -8, 4, 1));
    CHECK_EQ_UINT(96, read_weight(world, -8, 4, 7));
    CHECK_EQ_UINT(200, read_weight(world, 0, 4, 1));

    destroy_entity(world, right);
    CHECK_EQ_UINT(of_right, read_weight(world, 0, 4, 3)); // the left one's
    terrain_api->write_ground(world, area, 7, nullptr);
    CHECK_EQ_STR("terrain_api->write_ground: weights is NULL", core_api->get_last_error());
    CHECK_EQ_UINT(0, read_weight((cog_world){}, 0, 4, 3));
}

TEST(a_ground_is_painted_by_its_number_in_every_terrain_under_the_area_and_the_others_share_what_is_left) {
    CHECK_CHILD_PASSED(paints);
}

TEST_CHILD(paints_points) {
    compose();
    const cog_world world = ecs_api->world_create();
    const cog_terrain_area point = {4, 4, 1, 1};
    cog_entity shown = show_painted(world, (cog_vec3){}, 17, (const uint32_t[]){3, 7, 7, 5},
                                    (const uint8_t[]){0, 60, 40, 100}, 4);
    // Listed twice it is one ground, in the first of its channels from then on.
    CHECK_EQ_UINT(128, read_weight(world, 4, 4, 7));
    paint_area(world, point, 7, 105);
    CHECK_EQ_UINT(105, read_weight(world, 4, 4, 7));
    CHECK_EQ_UINT(150, read_weight(world, 4, 4, 5));
    // Whole it leaves nothing of the others, and so stays whole until another is painted.
    paint_area(world, point, 7, 255);
    CHECK_EQ_UINT(0, read_weight(world, 4, 4, 5));
    paint_area(world, point, 7, 0);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 7));
    paint_area(world, point, 3, 55);
    CHECK_EQ_UINT(200, read_weight(world, 4, 4, 7));
    destroy_entity(world, shown);

    // A point with nothing is the first channel's.
    shown = show_painted(world, (cog_vec3){}, 17, (const uint32_t[]){3, 7}, (const uint8_t[]){0, 0}, 2);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 3));
    paint_area(world, point, 3, 10);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 3));
    paint_area(world, point, 7, 10);
    CHECK_EQ_UINT(245, read_weight(world, 4, 4, 3));
    destroy_entity(world, shown);

    // Without a splat map all is ground 0, which is there to be painted and no other.
    CHECK_EQ_STR("", logged);
    shown = show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = 0, .highest = 1}, give_level));
    paint_area(world, point, 0, 10);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 0));
    CHECK_EQ_STR("", logged);
    paint_area(world, point, 7, 10);
    CHECK_EQ_UINT(0, read_weight(world, 4, 4, 7));
    CHECK(strstr(logged, "does not have ground 7"));
    destroy_entity(world, shown);

    // Raised to 150 and lowered again a step at a time, over and over, and up and down between two, the others stay as
    // 140 to 60 to 55, and what is there adds up.
    show_painted(world, (cog_vec3){}, 17, nullptr, (const uint8_t[]){140, 60, 55, 0}, 4);
    int32_t weight = 0;
    for (uint32_t i = 0; i < 1200; i++) {
        weight = i % 300 < 150 ? weight + 1 : weight - 1;
        paint_area(world, point, 3, (uint8_t)weight);
    }
    for (uint32_t i = 0; i < 1001; i++) paint_area(world, point, 3, i % 2 ? 0 : 1);
    paint_area(world, point, 3, 0);
    CHECK_EQ_UINT(0, read_weight(world, 4, 4, 3));
    CHECK_EQ_FLOAT(140, read_weight(world, 4, 4, 0), 8);
    CHECK_EQ_FLOAT(60, read_weight(world, 4, 4, 1), 8);
    CHECK_EQ_FLOAT(55, read_weight(world, 4, 4, 2), 8);
    CHECK_EQ_UINT(255, read_weight(world, 4, 4, 0) + read_weight(world, 4, 4, 1) + read_weight(world, 4, 4, 2));
}

TEST(a_point_painted_over_and_over_keeps_its_other_grounds_in_proportion_and_is_never_without_one) {
    CHECK_CHILD_PASSED(paints_points);
}
