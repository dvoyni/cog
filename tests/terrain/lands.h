// What the tests of terrain share: the child's engine they compose, terrains made in code from a height for each grid
// point, and entities that show them.

#pragma once

#include "scene/entities.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char logged[512];

static inline void keep_log(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_WARN) snprintf(logged, sizeof logged, "%s", message);
}

// Composes the child's engine, with no device, whose warnings and errors are kept in logged.
static inline void compose(void) {
    test_register_headless();
    cog_terrain_builtin_register();
    test_get_apis();
    core_api->on_log(keep_log, nullptr);
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

typedef uint16_t (*height_fn)(uint32_t x, uint32_t z); // the height at a grid point, counted from the terrain's corner

// Makes desc's terrain into res, its heights get_height's.
static inline cog_terrain create_terrain_into(cog_resource res, cog_terrain_desc desc, height_fn get_height) {
    const uint32_t side = desc.squares + 1;
    uint16_t *heights = malloc((size_t)side * side * sizeof *heights);
    for (uint32_t z = 0; z < side; z++)
        for (uint32_t x = 0; x < side; x++) heights[z * side + x] = get_height(x, z);
    desc.heights = heights;
    const cog_terrain terrain = terrain_api->create(res, &desc);
    free(heights); // the terrain has its own
    return terrain;
}

static inline cog_terrain create_terrain(cog_terrain_desc desc, height_fn get_height) {
    return create_terrain_into(core_api->new_resource_id(), desc, get_height);
}

// An entity of world that shows terrain, its corner at place in parent, {0} for the world.
static inline cog_entity show_terrain(cog_world world, cog_entity parent, cog_vec3 place, cog_terrain terrain) {
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(),
                                        terrain_api->component()};
    const cog_transform transform = {place, {0, 0, 0, 1}, {1, 1, 1}};
    return entity_in(world, components, (const void *const[]){&transform, &(cog_node){.parent = parent}, &terrain}, 3);
}

// The ground of world at x, z.
static inline cog_terrain_point get_point(cog_world world, float x, float z) {
    cog_terrain_point point;
    terrain_api->get_points(world, &(cog_vec3){x, 1000, z}, &point, 1);
    return point;
}

static inline bool is_within(float reach, cog_vec3 expected, cog_vec3 actual) {
    return cog_vec3_length(cog_vec3_sub(expected, actual)) < reach;
}

// The height, in metres, that a change gives the point at x, z of the world's grid, which stands at height.
typedef float (*change_fn)(int32_t x, int32_t z, float height);

// Reads the heights of world in area and writes them as change gives them.
static inline void change_area(cog_world world, cog_terrain_area area, change_fn change) {
    float *heights = malloc((size_t)area.width * area.depth * sizeof *heights);
    terrain_api->read_heights(world, area, heights);
    for (uint32_t i = 0; i < area.width * area.depth; i++)
        heights[i] = change(area.x + (int32_t)(i % area.width), area.z + (int32_t)(i / area.width), heights[i]);
    terrain_api->write_heights(world, area, heights);
    free(heights);
}

// The height of world at the point x, z of its grid.
static inline float read_height(cog_world world, int32_t x, int32_t z) {
    float height = 0;
    terrain_api->read_heights(world, (cog_terrain_area){x, z, 1, 1}, &height);
    return height;
}

static inline void write_height(cog_world world, int32_t x, int32_t z, float height) {
    terrain_api->write_heights(world, (cog_terrain_area){x, z, 1, 1}, &height);
}

// Writes height at every point of area.
static inline void fill_area(cog_world world, cog_terrain_area area, float height) {
    float *heights = malloc((size_t)area.width * area.depth * sizeof *heights);
    for (uint32_t i = 0; i < area.width * area.depth; i++) heights[i] = height;
    terrain_api->write_heights(world, area, heights);
    free(heights);
}

// How much there is of ground at the point x, z of world's grid.
static inline uint8_t read_weight(cog_world world, int32_t x, int32_t z, uint32_t ground) {
    uint8_t weight = 0;
    terrain_api->read_ground(world, (cog_terrain_area){x, z, 1, 1}, ground, &weight);
    return weight;
}

// Writes weight of ground at every point of area.
static inline void paint_area(cog_world world, cog_terrain_area area, uint32_t ground, uint8_t weight) {
    uint8_t *weights = malloc((size_t)area.width * area.depth);
    memset(weights, weight, (size_t)area.width * area.depth);
    terrain_api->write_ground(world, area, ground, weights);
    free(weights);
}

// Whether point is all zero, as where there is no terrain.
static inline bool is_nowhere(cog_terrain_point point) {
    static const cog_terrain_point nowhere;
    return memcmp(&point, &nowhere, sizeof point) == 0;
}
