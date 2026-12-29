// Heights and holes read and changed while the game runs (architecture.md, Terrain, Changing it), on headless: over the
// edges of terrains, past them and past their ranges, and what a ray meets right after. Each body is a child's, which
// registers terrain. What rests on the heights is held to a terrain made with them, in builtin/patch_tests.c and
// builtin/draw_tests.c, and what loads again is in file_tests.c.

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

static float give_hole(int32_t, int32_t, float) {
    return COG_TERRAIN_HOLE;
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
    change_area(world, across, give_hole);
    CHECK(strstr(logged, "is not made with holes, so a hole written into it changes nothing"));
    logged[0] = '\0';
    change_area(world, across, give_hole);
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

static float changed_height;

static float give_changed(int32_t, int32_t, float) {
    return changed_height;
}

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
        changed_height = heights[i];
        change_area(world, area, give_changed);
        CHECK_EQ_FLOAT(heights[i], cast_down(world), 2e-3f);
    }
    changed_height = COG_TERRAIN_HOLE;
    change_area(world, area, give_changed);
    CHECK(isnan(cast_down(world)));
    CHECK_EQ_STR("", logged);
}

TEST(a_ray_meets_the_ground_as_it_was_last_written_before_any_update) {
    CHECK_CHILD_PASSED(casts_after_writes);
}
