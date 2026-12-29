// A ray against the ground of a world's terrains (architecture.md, Terrain, Asking it), on headless: held to a walk of
// every triangle, along lines and edges, from above alone, through holes, and beside scene's picking. Each body is a
// child's, which registers terrain.

#include "terrain/lands.h"
#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static cog_vec3 get_place_along(cog_ray ray, float distance) {
    return cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, distance));
}

// ---- held to a walk of every triangle

enum { SIDE = 64, PART_COUNT = 2, RAY_COUNT = 400 };

// Two terrains of one rough land, side by side along x, with holes, one of them over the edge between.
static const float step = 0.5f, lowest = -10, highest = 30;
static uint32_t part_x;

static uint16_t give_rough(uint32_t x, uint32_t z) {
    if ((x - 60) <= 9 && (z - 20) <= 9) return 65535;
    if (x % 23 == 5 && z % 19 == 7) return 65535;
    const float hills = 24000 + 14000 * sinf((float)x * 0.11f) * cosf((float)z * 0.13f);
    return (uint16_t)(hills + (float)((x * 7919 + z * 104729 + x * z * 31) % 6000));
}

static uint16_t give_part(uint32_t x, uint32_t z) {
    return give_rough(part_x + x, z);
}

typedef struct triangle {
    double x[3], y[3], z[3];
} triangle;

static triangle triangles[PART_COUNT * SIDE * SIDE * 2];
static uint32_t triangle_count;

static double get_rough_metres(uint32_t x, uint32_t z) {
    return lowest + (double)(highest - lowest) * give_rough(x, z) / 65535;
}

static void add_triangle(const uint32_t (*points)[2]) {
    triangle *added = &triangles[triangle_count++];
    for (int i = 0; i < 3; i++) {
        added->x[i] = points[i][0] * (double)step;
        added->y[i] = get_rough_metres(points[i][0], points[i][1]);
        added->z[i] = points[i][1] * (double)step;
    }
}

static void list_triangles(void) {
    for (uint32_t z = 0; z < SIDE; z++) {
        for (uint32_t x = 0; x < PART_COUNT * SIDE; x++) {
            if (give_rough(x, z) == 65535 || give_rough(x + 1, z) == 65535 || give_rough(x, z + 1) == 65535 ||
                give_rough(x + 1, z + 1) == 65535)
                continue;
            add_triangle((const uint32_t[][2]){{x, z}, {x + 1, z}, {x, z + 1}});
            add_triangle((const uint32_t[][2]){{x + 1, z + 1}, {x, z + 1}, {x + 1, z}});
        }
    }
}

// How far along ray it goes down through t, INFINITY where it does not. The corner at 1 is one step from that at 0
// along x, and that at 2 along z.
static double find_distance(cog_ray ray, const triangle *t) {
    const double wide = t->x[1] - t->x[0], deep = t->z[2] - t->z[0];
    const double slope_x = (t->y[1] - t->y[0]) / wide, slope_z = (t->y[2] - t->y[0]) / deep;
    const double down = ray.direction.y - slope_x * ray.direction.x - slope_z * ray.direction.z;
    if (down >= 0) return INFINITY;
    const double from_x = ray.origin.x - t->x[0], from_z = ray.origin.z - t->z[0];
    const double above = ray.origin.y - t->y[0] - slope_x * from_x - slope_z * from_z;
    if (above < 0) return INFINITY;
    const double distance = above / -down;
    const double u = (from_x + distance * ray.direction.x) / wide;
    const double v = (from_z + distance * ray.direction.z) / deep;
    return u >= -1e-9 && v >= -1e-9 && u + v <= 1 + 1e-9 ? distance : INFINITY;
}

static double find_nearest_distance(cog_ray ray) {
    double nearest = INFINITY;
    for (uint32_t i = 0; i < triangle_count; i++) nearest = fmin(nearest, find_distance(ray, &triangles[i]));
    return nearest;
}

static float give_between(cog_rng *rng, float least, float greatest) {
    return cog_lerp(least, greatest, core_api->rng_float(rng));
}

// Any way at all, from in, over, under and beside the land; each fourth along one axis plane, and so with no x or no z.
static cog_ray give_ray(cog_rng *rng, uint32_t number) {
    cog_ray ray = {{give_between(rng, -5, 69), give_between(rng, -5, 40), give_between(rng, -5, 37)},
                   {give_between(rng, -1, 1), give_between(rng, -1, 0.4f), give_between(rng, -1, 1)}};
    if (number % 4 == 0) ray.direction.x = 0;
    if (number % 4 == 1) ray.direction.z = 0;
    ray.direction = cog_vec3_normalize(ray.direction);
    return ray;
}

TEST_CHILD(casts_at_rough_land) {
    compose();
    const cog_world world = ecs_api->world_create();
    for (uint32_t i = 0; i < PART_COUNT; i++) {
        part_x = i * SIDE;
        const cog_terrain part = create_terrain(
            (cog_terrain_desc){.squares = SIDE, .grid_step = step, .lowest = lowest, .highest = highest, .holes = true},
            give_part);
        show_terrain(world, (cog_entity){}, (cog_vec3){(float)part_x * step, 0, 0}, part);
    }
    list_triangles();
    cog_rng rng = core_api->rng_seed(11);
    uint32_t wrong = 0, hit_count = 0;
    for (uint32_t i = 0; i < RAY_COUNT; i++) {
        const cog_ray ray = give_ray(&rng, i);
        const double expected = find_nearest_distance(ray);
        cog_terrain_hit hit;
        if (terrain_api->raycast(world, ray, &hit) != isfinite(expected)) {
            wrong++;
            continue;
        }
        if (!isfinite(expected)) continue;
        hit_count++;
        // The point is where the ray is, and what the call for points gives there.
        const cog_terrain_point ground = get_point(world, hit.point.position.x, hit.point.position.z);
        wrong += fabs(expected - hit.distance) > 1e-3 ||
                 !is_within(1e-3f, get_place_along(ray, hit.distance), hit.point.position) ||
                 !same_entity(ground.terrain, hit.point.terrain) ||
                 !is_within(1e-3f, ground.position, hit.point.position) ||
                 !is_within(1e-3f, ground.normal, hit.point.normal);
    }
    CHECK_EQ_UINT(0, wrong);
    CHECK(hit_count > RAY_COUNT / 4 && hit_count < RAY_COUNT * 3 / 4);
    CHECK_EQ_STR("", logged);
}

TEST(a_ray_meets_the_ground_where_a_walk_of_every_triangle_does) {
    CHECK_CHILD_PASSED(casts_at_rough_land);
}

// ---- lines and edges

static uint16_t give_waves(uint32_t x, uint32_t z) {
    return (uint16_t)(20000 + (x % 16) * (16 - x % 16) * 20 + (z % 16) * (16 - z % 16) * 12);
}

TEST_CHILD(casts_at_lines) {
    compose();
    const cog_world world = ecs_api->world_create();
    // Four around one corner, whose places are not whole in float, and a hundredth of a step apart along x.
    const float width = 0.1f, side = 16 * width, second_x = side + 0.0099f * width;
    const cog_terrain land = create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = width, .lowest = -3, .highest = 5}, give_waves);
    for (int i = 0; i < 4; i++)
        show_terrain(world, (cog_entity){}, (cog_vec3){i & 1 ? second_x : 0, 7, i & 2 ? side : 0}, land);
    // Straight down onto every grid point and the middles between, and in the gap.
    uint32_t wrong = 0;
    for (int i = 0; i < 66 * 65; i++) {
        const float x = i % 66 == 65 ? (side + second_x) / 2 : (float)(i % 66) * width / 2;
        const cog_vec3 place = {x, 50, (float)(i / 66) * width / 2};
        const cog_terrain_point ground = get_point(world, place.x, place.z);
        cog_terrain_hit hit;
        wrong += !terrain_api->raycast(world, (cog_ray){place, {0, -1, 0}}, &hit) ||
                 !same_entity(ground.terrain, hit.point.terrain) ||
                 !is_within(1e-4f, ground.position, hit.point.position) ||
                 fabsf(50 - ground.position.y - hit.distance) > 1e-4f;
        // Aslant to the same place, along lines, across them and through corners.
        static const cog_vec3 ways[] = {{1, -1, 0}, {-1, -1, 0}, {0, -1, 1}, {1, -1, 1}, {-1, -1, 1}, {3, -4, -2}};
        for (uint32_t way = 0; way < sizeof ways / sizeof *ways; way++) {
            const cog_vec3 direction = cog_vec3_normalize(ways[way]);
            const cog_ray ray = {cog_vec3_sub(ground.position, cog_vec3_scale(direction, 9)), direction};
            wrong += !terrain_api->raycast(world, ray, &hit) || fabsf(9 - hit.distance) > 1e-3f;
        }
    }
    CHECK_EQ_UINT(0, wrong);
    CHECK_EQ_STR("", logged);
}

TEST(no_ray_falls_through_a_grid_line_a_corner_or_an_edge_where_terrains_meet) {
    CHECK_CHILD_PASSED(casts_at_lines);
}

// ---- from above alone, and which terrain

static uint16_t give_flat_with_hole(uint32_t x, uint32_t z) {
    return x >= 4 && x <= 28 && z >= 4 && z <= 28 ? 65535 : 100;
}

static uint16_t give_flat(uint32_t, uint32_t) {
    return 100;
}

static void check_misses(cog_world world, cog_ray ray) {
    cog_terrain_hit hit = {.distance = 1};
    CHECK(!terrain_api->raycast(world, ray, &hit));
    CHECK(is_nowhere(hit.point) && hit.distance == 0);
}

static void check_hits(cog_world world, cog_ray ray, cog_entity terrain, float distance) {
    cog_terrain_hit hit;
    CHECK(terrain_api->raycast(world, ray, &hit));
    CHECK(same_entity(terrain, hit.point.terrain));
    CHECK_EQ_FLOAT(distance, hit.distance, 1e-3f);
}

TEST_CHILD(casts_at_two_floors) {
    compose();
    const cog_world world = ecs_api->world_create();
    cog_terrain_desc desc = {.squares = 32, .grid_step = 1, .lowest = 0, .highest = 65535};
    const cog_entity ground = show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(desc, give_flat));
    desc.holes = true;
    const cog_entity roof =
        show_terrain(world, (cog_entity){}, (cog_vec3){0, 50, 0}, create_terrain(desc, give_flat_with_hole));
    const cog_vec3 down = {0, -1, 0}, up = {0, 1, 0};
    check_hits(world, (cog_ray){{1, 200, 1}, down}, roof, 50);
    check_hits(world, (cog_ray){{16, 200, 16}, down}, ground, 100);
    // Under the roof's edge, in through the hole.
    check_hits(world, (cog_ray){{16, 151, 16}, cog_vec3_normalize((cog_vec3){-14, -51, 0})}, ground,
               sqrtf(14 * 14 + 51 * 51));
    // From under the roof, and from under the ground.
    check_hits(world, (cog_ray){{1, 140, 1}, down}, ground, 40);
    check_misses(world, (cog_ray){{1, 140, 1}, up});
    check_misses(world, (cog_ray){{1, 90, 1}, up});
    check_misses(world, (cog_ray){{1, 90, 1}, down});
    // From the ground itself, away from it, level over it, and with no way to go.
    check_hits(world, (cog_ray){{16, 100, 16}, down}, ground, 0);
    check_misses(world, (cog_ray){{16, 100, 16}, up});
    check_misses(world, (cog_ray){{16, 101, 16}, {1, 0, 0}});
    check_misses(world, (cog_ray){{16, 200, 16}, {}});
    check_misses(world, (cog_ray){{NAN, 200, 16}, down});
    check_misses(world, (cog_ray){{16, 200, 16}, {0, -INFINITY, 0}});
    // As they stand at the call.
    move_to(world, roof, (cog_vec3){0, 60, 0});
    check_hits(world, (cog_ray){{1, 200, 1}, down}, roof, 40);

    check_misses((cog_world){}, (cog_ray){{1, 200, 1}, down});
    CHECK_EQ_STR("", logged);
    CHECK(!terrain_api->raycast(world, (cog_ray){{1, 200, 1}, down}, nullptr));
    CHECK_EQ_STR("terrain_api->raycast: hit is NULL", core_api->get_last_error());
    ecs_api->world_destroy(world);
    check_misses(world, (cog_ray){{1, 200, 1}, down});
    CHECK(strstr(core_api->get_last_error(), "terrain_api->raycast: "));
}

TEST(a_ray_hits_the_nearest_ground_from_above_alone_and_goes_through_holes) {
    CHECK_CHILD_PASSED(casts_at_two_floors);
}

// ---- beside scene's picking

static uint16_t give_valley(uint32_t x, uint32_t) {
    return x == 8 ? 0 : 100;
}

static void pick_in_valley(void) {
    const cog_world world = ecs_api->world_create();
    const cog_scene scene = scene_api->create(world);
    const cog_entity land = show_terrain(world, (cog_entity){}, (cog_vec3){}, create_terrain(
        (cog_terrain_desc){.squares = 16, .grid_step = 1, .lowest = 0, .highest = 65535}, give_valley));
    static const float corners[] = {-1, 0, -1, 1, 0, -1, 0, 2, 1};
    static const uint32_t triangle_indices[] = {0, 1, 2};
    const cog_mesh mesh = scene_api->mesh_create(core_api->new_resource_id(),
                                                 (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(corners),
                                                 COG_BYTES(triangle_indices));
    const cog_transform transform = {{8, 1, 8}, {0, 0, 0, 1}, {1, 1, 1}};
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        scene_api->mesh_component()};
    const cog_entity stone = entity_in(world, components, (const void *const[]){&transform, &(cog_node){}, &mesh}, 3);
    CHECK(platform_api->test_step());
    scene_api->update(scene);
    CHECK(ecs_api->entity_read(world, land, scene_api->local_bounds_component()));
    const cog_ray ray = {{8, 200, 8}, {0, -1, 0}};
    cog_scene_hit picked;
    CHECK(scene_api->raycast(scene, ray, UINT32_MAX, &picked));
    CHECK(same_entity(stone, picked.entity));
    CHECK_EQ_FLOAT(197, picked.distance, 1e-3f);
    check_hits(world, ray, land, 200);
}

static int run_pick_in_valley(void *) {
    pick_in_valley();
    return 0;
}

TEST_CHILD(picks_in_a_valley) {
    compose();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.no_audio = true}, run_pick_in_valley, nullptr));
    CHECK_EQ_STR("", logged);
}

TEST(what_stands_in_a_valley_is_picked_from_above_though_the_terrains_box_is_around_it) {
    CHECK_CHILD_PASSED(picks_in_a_valley);
}
