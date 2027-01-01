// Culling, sorting by blend and instanced batching (api.md, scene; architecture.md, Scene, Materials, Instancing and
// Render pipelines), read through scene's inspection hook (spec-v0.1.0.md, Testing Decisions) and at probe pixels: the
// world bounds of boxes under transforms and the frustum's reach, in this process; then, each in a child stepping an
// offscreen cog_test_run, a thousand entities as one draw, a crowd over several threads, thousands of many materials,
// depths and orders, thousands of many looks, culling to the frustum, entities left out, the order by blend and depth,
// draws per mesh and material, stale and loading meshes and materials, blended sprites in tree order, and blended
// sprites by cog_draw_order before depth and the tree.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// ---- world bounds and the frustum, with no device

TEST(a_box_under_a_rotation_scale_and_translation_is_bounded_by_its_eight_corners) {
    cog_box box = {{-1, -2, -3}, {1, 2, 3}};
    // A quarter turn about Z takes X onto Y; then scale 2 on each axis, and a move.
    cog_mat4 m = cog_mat4_trs((cog_vec3){10, 20, 30}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 3.14159265f / 2),
                              (cog_vec3){2, 2, 2});
    cog_box world = scene_box_transform(box, m);
    CHECK_EQ_FLOAT(10 - 4, world.min.x, 1e-4f);
    CHECK_EQ_FLOAT(10 + 4, world.max.x, 1e-4f);
    CHECK_EQ_FLOAT(20 - 2, world.min.y, 1e-4f);
    CHECK_EQ_FLOAT(20 + 2, world.max.y, 1e-4f);
    CHECK_EQ_FLOAT(30 - 6, world.min.z, 1e-4f);
    CHECK_EQ_FLOAT(30 + 6, world.max.z, 1e-4f);
    // An eighth turn widens it to the rotated corners' reach.
    world = scene_box_transform((cog_box){{-1, -1, 0}, {1, 1, 0}},
                                cog_mat4_from_quat(cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 3.14159265f / 4)));
    CHECK_EQ_FLOAT(-sqrtf(2), world.min.x, 1e-5f);
    CHECK_EQ_FLOAT(sqrtf(2), world.max.y, 1e-5f);
}

TEST(a_box_inside_or_crossing_a_frustums_plane_reaches_it_and_one_wholly_outside_does_not) {
    // Looking down -Z from the origin, 100 wide and high, from 1 to 100 away.
    scene_frustum f = scene_frustum_of(cog_mat4_ortho(-50, 50, -50, 50, 1, 100));
    CHECK(scene_frustum_reaches_box(&f, (cog_box){{-10, -10, -20}, {10, 10, -10}}));
    CHECK(scene_frustum_reaches_box(&f, (cog_box){{40, -10, -20}, {60, 10, -10}}));
    CHECK(!scene_frustum_reaches_box(&f, (cog_box){{51, -10, -20}, {60, 10, -10}}));
    CHECK(!scene_frustum_reaches_box(&f, (cog_box){{-10, -10, 0}, {10, 10, 0.5f}}));
    CHECK(scene_frustum_reaches_box(&f, (cog_box){{-10, -10, -101}, {10, 10, -99}}));
    CHECK(!scene_frustum_reaches_box(&f, (cog_box){{-10, -10, -120}, {10, 10, -101}}));
    // A perspective frustum's slanted sides.
    f = scene_frustum_of(cog_mat4_perspective(3.14159265f / 2, 1, 1, 100));
    CHECK(scene_frustum_reaches_box(&f, (cog_box){{9, -1, -10}, {11, 1, -10}}));
    CHECK(!scene_frustum_reaches_box(&f, (cog_box){{11, -1, -10}, {13, 1, -10}}));
    CHECK(scene_frustum_reaches_sphere(&f, (cog_vec3){12, 0, -10}, 2));
    CHECK(!scene_frustum_reaches_sphere(&f, (cog_vec3){12, 0, -10}, 1));
}

#include "gfx/resources.h"
#include "offscreen.h"

// The only pass the last frame drew, failing the test with none or several.
static const scene_inspected_pass *only_pass(void) {
    return passes_drawn(1);
}

// A draw as a test expects it: its material, and its instances' entities in order.
typedef struct expected_draw {
    cog_material material;
    uint32_t count;
    cog_entity entities[4];
} expected_draw;

// Checks the only pass's draws against the count expected, and that it culled none.
static void check_draws(const expected_draw *expected, uint32_t count) {
    const scene_inspected_pass *pass = only_pass();
    if (!pass) return;
    CHECK_EQ_UINT(count, pass->draw_count);
    for (uint32_t i = 0; i < count; i++) {
        const scene_inspected_draw *draw = &pass->draws[i];
        CHECK_EQ_UINT(expected[i].material.id, draw->material.id);
        CHECK_EQ_UINT(expected[i].count, draw->instance_count);
        for (uint32_t j = 0; j < expected[i].count; j++) CHECK(same_entity(expected[i].entities[j], draw->entities[j]));
    }
    CHECK_EQ_UINT(0, pass->culled_count);
}

#define CHECK_DRAWS(...)                                                                                               \
    do {                                                                                                               \
        const expected_draw expected[] = {__VA_ARGS__};                                                                \
        check_draws(expected, sizeof expected / sizeof *expected);                                                     \
    } while (0)

// An unlit material, opaque, or blending with blend.
static cog_material unlit(cog_gfx_blend blend) {
    return scene_api->material_create(core_api->new_resource_id(),
                               &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit"), .blend = blend});
}

// Steps until the unlit shader is ready, then once more, so its materials are too.
static bool settle_unlit(void) {
    return settle_shader(gfx_api->shader_get("cog:shaders/unlit"));
}

// ---- a thousand entities sharing a mesh and a material: one draw, each instance at its place with its own colour

// The grid of a thousand: 40 columns of 16 pixels by 25 rows of 8, filling the target from its top left.
constexpr int columns = 40, rows = 25;

// The linear colour of the cell in column and row.
static void cell_color(int column, int row, float color[4]) {
    color[0] = column / (float)(columns - 1);
    color[1] = row / (float)(rows - 1);
    color[2] = 0.5f;
    color[3] = 1;
}

// The centre of the cell in column and row, in world units.
#define CELL_X(column) (-target_width / 2 + 8 + 16 * (column))
#define CELL_Y(row) (target_height / 2 - 4 - 8 * (row))

// The cell's colour as the target stores it, in BGRA order, within one step of rounding.
#define CELL(column, row)                                                                                              \
    {AT(CELL_X(column), CELL_Y(row)),                                                                                  \
     {srgb_byte(0.5), srgb_byte((row) / (double)(rows - 1)), srgb_byte((column) / (double)(columns - 1)), 255},        \
     1}

static void drawing_a_thousand(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), colored_wgsl, nullptr, 0);
    cog_material material =
        scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader,
                                                                        .instance_component = sized_component(16)});
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    // Made through one buffer, in order.
    static cog_entity entities[columns * rows];
    static cog_transform transforms[columns * rows];
    static float colors[columns * rows][4];
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            transforms[row * columns + column] =
                (cog_transform){{CELL_X(column), CELL_Y(row), 0}, cog_quat_identity(), {16, 8, 1}};
            cell_color(column, row, colors[row * columns + column]);
        }
    }
    static cog_mesh meshes[columns * rows];
    static cog_material materials[columns * rows];
    for (int i = 0; i < columns * rows; i++) {
        meshes[i] = quad;
        materials[i] = material;
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(),
                                        sized_component(16)};
    const void *values[] = {transforms, meshes, materials, colors};
    ecs_api->command_buffer_create_entities(buffer, columns * rows, components, values, 4, entities);
    drain(scene_world, buffer);
    scene_inspect(true);
    CHECK(settle_shader(shader));
    PROBE(CELL(0, 0), CELL(39, 24), CELL(17, 9), CELL(5, 20), CELL(30, 3));
    const scene_inspected_pass *pass = only_pass();
    CHECK(pass);
    CHECK_EQ_STR("color", pass->name);
    CHECK_EQ_UINT(scene.id, pass->scene.id);
    uint32_t count;
    CHECK_EQ_UINT(scene_api->get_cameras(scene, &count)[0].index, pass->camera.index);
    CHECK_EQ_UINT(1, pass->layers);
    CHECK_EQ_UINT(0, pass->binding_count);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(0, pass->culled_count);
    const scene_inspected_draw *draw = &pass->draws[0];
    CHECK_EQ_UINT(quad.id, draw->mesh.id);
    CHECK_EQ_UINT(material.id, draw->material.id);
    CHECK_EQ_UINT(columns * rows, draw->instance_count);
    // All at one depth, outside the tree: by entity index.
    for (int i = 0; i < columns * rows; i++) CHECK(same_entity(entities[i], draw->entities[i]));
}

BODY(drawing_a_thousand)

TEST_CHILD(batch_draws_a_thousand) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_thousand);
}

TEST(a_thousand_entities_sharing_a_mesh_and_a_material_are_one_draw_each_at_its_place_with_its_own_instance_data) {
    struct test_child child;
    SPAWN(batch_draws_a_thousand, &child);
    check_child(&child);
}

// ---- thousands of entities, in so many chunks that several threads derive and gather them

// Past the 64 chunks one thread takes alone.
constexpr uint32_t crowd = 12000;

// Checks that the last frame drew crowd's visible entities in one draw, in order of their indices, that it culled those
// put right of the target, every fourth, and that each has its place in its world transform and its bounds.
static void check_crowd(const cog_entity *entities) {
    const scene_inspected_pass *pass = only_pass();
    if (!pass) return;
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(crowd / 4, pass->culled_count);
    CHECK_EQ_UINT(crowd - crowd / 4, pass->draws[0].instance_count);
    const cog_entity *drawn = pass->draws[0].entities;
    for (uint32_t i = 1; i < pass->draws[0].instance_count; i++) CHECK(drawn[i - 1].index < drawn[i].index);
    for (uint32_t i = 0; i < pass->draws[0].instance_count; i++)
        CHECK(transform_of(scene_world, drawn[i])->position.x < 400);
    for (uint32_t i = 0; i < crowd; i++) {
        cog_vec3 at = transform_of(scene_world, entities[i])->position;
        const cog_world_transform *world =
            ecs_api->entity_read(scene_world, entities[i], scene_api->world_transform_component());
        const cog_bounds *bounds = ecs_api->entity_read(scene_world, entities[i], scene_api->bounds_component());
        CHECK(world && bounds && world->shown);
        CHECK_EQ_FLOAT(at.x, world->matrix.m[12], 0);
        CHECK_EQ_FLOAT(at.y, world->matrix.m[13], 0);
        CHECK_EQ_FLOAT(at.x - 1, bounds->box.min.x, 1e-3f);
        CHECK_EQ_FLOAT(at.y + 1, bounds->box.max.y, 1e-3f);
    }
}

// Where entity i of the crowd is, moved by shift: every fourth right of the target, the others in it.
static cog_transform crowd_place(uint32_t i, float shift) {
    float x = i % 4 ? (float)(i % 500) - 250 : 1000 + (float)(i % 500);
    return (cog_transform){{x + shift, (float)(i / 100) - 60, 0}, cog_quat_identity(), {2, 2, 1}};
}

// Makes count of the crowd from first through one buffer.
static void make_crowd(cog_material material, uint32_t first, uint32_t count, cog_entity *entities) {
    static cog_transform transforms[crowd];
    static cog_mesh meshes[crowd];
    static cog_material materials[crowd];
    for (uint32_t i = 0; i < count; i++) {
        transforms[i] = crowd_place(first + i, 0);
        meshes[i] = scene_api->mesh_get("cog:meshes/quad");
        materials[i] = material;
    }
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    const void *values[] = {transforms, meshes, materials};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(buffer, count, components, values, 3, entities + first);
    drain(scene_world, buffer);
}

static void drawing_a_crowd(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_entity entities[crowd];
    cog_material material = unlit(COG_GFX_BLEND_ALPHA);
    make_crowd(material, 0, crowd, entities);
    scene_inspect(true);
    CHECK(settle_unlit());
    const cog_term terms[] = {{scene_api->world_transform_component(), COG_TERM_READONLY}};
    uint32_t chunks;
    ecs_api->query_chunks(ecs_api->query_create(scene_world, terms, 1), &chunks);
    CHECK(chunks > 64);
    check_crowd(entities);
    for (uint32_t i = 0; i < crowd; i++) *transform_of(scene_world, entities[i]) = crowd_place(i, 5);
    CHECK(platform_api->test_step());
    check_crowd(entities);
    // Those made in the places of others destroyed have their indices, latest first, in rows out of that order.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, entities + crowd / 4, crowd / 2);
    drain(scene_world, buffer);
    make_crowd(material, crowd / 4, crowd / 2, entities);
    CHECK(platform_api->test_step());
    check_crowd(entities);
}

BODY(drawing_a_crowd)

TEST_CHILD(batch_draws_a_crowd) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_crowd);
}

TEST(thousands_of_entities_are_each_derived_culled_and_drawn_in_order_after_a_move_and_after_half_are_made_again) {
    struct test_child child;
    SPAWN(batch_draws_a_crowd, &child);
    check_child(&child);
}

// ---- thousands of entities of many materials, depths and draw orders: each in one draw, all in order

// Each opaque one's material is one of opaque_looks, more than a thread remembers at once.
constexpr uint32_t mixed = 4000, opaque_looks = 41;

// Whether a of the mixed draws before b, both opaque, the nearest first, or both blended.
static bool is_drawn_before(cog_entity a, cog_entity b, bool blended) {
    float a_z = transform_of(scene_world, a)->position.z, b_z = transform_of(scene_world, b)->position.z;
    if (blended) {
        const cog_draw_order *a_order = ecs_api->entity_read(scene_world, a, scene_api->draw_order_component());
        const cog_draw_order *b_order = ecs_api->entity_read(scene_world, b, scene_api->draw_order_component());
        if (a_order->order != b_order->order) return a_order->order < b_order->order;
        if (a_z != b_z) return a_z < b_z;
    } else if (a_z != b_z) return a_z > b_z;
    return a.index < b.index;
}

static void drawing_the_mixed(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_transform transforms[mixed];
    static cog_mesh meshes[mixed];
    static cog_material materials[mixed];
    static cog_draw_order orders[mixed];
    static cog_entity entities[mixed];
    static const int32_t some_orders[] = {0, INT32_MAX, -1, 256, INT32_MIN, 70000, -300, 1};
    cog_material opaque[opaque_looks], blended[] = {unlit(COG_GFX_BLEND_ALPHA), unlit(COG_GFX_BLEND_ADD)};
    for (uint32_t i = 0; i < opaque_looks; i++) opaque[i] = unlit(COG_GFX_BLEND_NONE);
    uint32_t opaque_count = 0;
    for (uint32_t i = 0; i < mixed; i++) {
        // Few enough depths that some are shared, most of them no whole numbers, on both sides of 0.
        float z = (float)(i * 7919 % 301) * 0.05f - 7.5f;
        cog_vec3 at = {(float)(i % 500) - 250, (float)(i / 100) - 20, z};
        transforms[i] = (cog_transform){at, cog_quat_identity(), {2, 2, 1}};
        meshes[i] = scene_api->mesh_get("cog:meshes/quad");
        bool blends = i * 31 % 5 < 2;
        materials[i] = blends ? blended[i % 2] : opaque[i * 13 % opaque_looks];
        opaque_count += !blends;
        orders[i].order = some_orders[i / 3 % 8];
    }
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component(), scene_api->draw_order_component()};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(buffer, mixed, components,
                                            (const void *[]){transforms, meshes, materials, orders}, 4, entities);
    drain(scene_world, buffer);
    scene_inspect(true);
    CHECK(settle_unlit());
    const scene_inspected_pass *pass = only_pass();
    if (!pass) return;
    CHECK_EQ_UINT(0, pass->culled_count);
    // One draw for each opaque material, by its nearest entity, then the blended ones.
    uint32_t drawn = 0;
    const cog_entity *last = nullptr;
    for (uint32_t i = 0; i < pass->draw_count; i++) {
        const scene_inspected_draw *draw = &pass->draws[i];
        bool blends = i >= opaque_looks;
        CHECK_EQ_INT(blends, draw->material.id == blended[0].id || draw->material.id == blended[1].id);
        if (i && i != opaque_looks) CHECK(is_drawn_before(*last, draw->entities[0], blends));
        for (uint32_t j = 0; j < draw->instance_count; j++) {
            CHECK_EQ_UINT(draw->material.id, material_of(scene_world, draw->entities[j]).id);
            if (j) CHECK(is_drawn_before(draw->entities[j - 1], draw->entities[j], blends));
        }
        // The next opaque draw starts farther than this one, the next blended one after this one's last.
        last = &draw->entities[blends ? draw->instance_count - 1 : 0];
        drawn += draw->instance_count;
        if (i == opaque_looks - 1) CHECK_EQ_UINT(opaque_count, drawn);
    }
    CHECK_EQ_UINT(mixed, drawn);
}

BODY(drawing_the_mixed)

TEST_CHILD(batch_draws_the_mixed) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_the_mixed);
}

TEST(thousands_of_many_materials_are_each_drawn_once_opaque_ones_by_material_and_others_by_order_depth_and_index) {
    struct test_child child;
    SPAWN(batch_draws_the_mixed, &child);
    check_child(&child);
}

// ---- thousands of entities of many looks, over several threads: each look found once, and in one draw

// Far more than a thread remembers at once: a material for every two, one of them drawn mirrored.
constexpr uint32_t many_looks = 200;

// The linear colour of look i's material.
static void get_look_color(uint32_t i, float color[4]) {
    color[0] = (float)(i / 2 % 10) / 9;
    color[1] = (float)(i / 20) / 9;
    color[2] = 0.5f;
    color[3] = 1;
}

// The cell in column and row of the grid of a thousand, which shows the look its entities share.
static probe_point make_look_cell(int column, int row) {
    float color[4];
    get_look_color((uint32_t)(row * columns + column) % many_looks, color);
    return (probe_point){AT(CELL_X(column), CELL_Y(row)),
                         {srgb_byte(color[2]), srgb_byte(color[1]), srgb_byte(color[0]), 255},
                         1};
}

static void drawing_many_looks(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    static cog_transform transforms[crowd];
    static cog_mesh meshes[crowd];
    static cog_material materials[crowd];
    static cog_entity entities[crowd];
    cog_material colored[many_looks / 2];
    for (uint32_t i = 0; i < many_looks; i += 2) {
        float color[4];
        get_look_color(i, color);
        const cog_material_var var = {"base_color", color, 4};
        colored[i / 2] = scene_api->material_create(
            core_api->new_resource_id(),
            &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit"), .vars = &var, .var_count = 1});
    }
    // The grid again and again, those at one cell of one look, neighbours of different ones.
    for (uint32_t i = 0; i < crowd; i++) {
        const uint32_t cell = i % (columns * rows), kind = cell % many_looks;
        transforms[i] = (cog_transform){{CELL_X((int)cell % columns), CELL_Y((int)cell / columns), 0},
                                        cog_quat_identity(), {kind % 2 ? -16 : 16, 8, 1}};
        meshes[i] = scene_api->mesh_get("cog:meshes/quad");
        materials[i] = colored[kind / 2];
    }
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_create_entities(buffer, crowd, components, (const void *[]){transforms, meshes, materials},
                                            3, entities);
    drain(scene_world, buffer);
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE(make_look_cell(0, 0), make_look_cell(1, 0), make_look_cell(39, 24), make_look_cell(17, 9),
          make_look_cell(5, 20));
    CHECK_EQ_UINT(many_looks, scene_get_look_count(scene));
    const scene_inspected_pass *pass = only_pass();
    if (!pass) return;
    CHECK_EQ_UINT(many_looks, pass->draw_count);
    for (uint32_t i = 0; i < pass->draw_count; i++)
        CHECK_EQ_UINT(crowd / many_looks, pass->draws[i].instance_count);
}

BODY(drawing_many_looks)

TEST_CHILD(batch_draws_many_looks) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_many_looks);
}

TEST(thousands_of_far_more_looks_than_a_thread_remembers_have_each_found_once_and_drawn_in_one_draw) {
    struct test_child child;
    SPAWN(batch_draws_many_looks, &child);
    check_child(&child);
}

// ---- culled to the frustum, the next frame after a move in or out

// Whether entity is among the count entities of list.
static bool listed(cog_entity entity, const cog_entity *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (same_entity(list[i], entity)) return true;
    return false;
}

static void culling(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE);
    cog_entity inside = square((cog_entity){}, -150, 0, material), outside = square((cog_entity){}, 1000, 0, material);
    // Half in at the right edge, and past the far plane.
    cog_entity crossing = square((cog_entity){}, target_width / 2, 0, material);
    cog_entity deep = square((cog_entity){}, 0, 0, material);
    move_to(scene_world, deep, (cog_vec3){0, 0, -2000});
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-150, 0), WHITE}, {AT(target_width / 2 - 10, 0), WHITE}, {AT(0, 0), BLUE});
    const scene_inspected_pass *pass = only_pass();
    CHECK(pass);
    CHECK_EQ_UINT(2, pass->culled_count);
    CHECK(same_entity(outside, pass->culled[0]));
    CHECK(same_entity(deep, pass->culled[1]));
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    CHECK(same_entity(inside, pass->draws[0].entities[0]));
    CHECK(same_entity(crossing, pass->draws[0].entities[1]));
    // Moved in and out in an update: so drawn and culled the next frame.
    move_to(scene_world, outside, (cog_vec3){0, 0, 0});
    move_to(scene_world, inside, (cog_vec3){-1000, 0, 0});
    CHECK(platform_api->test_step());
    pass = only_pass();
    CHECK(pass);
    CHECK_EQ_UINT(2, pass->culled_count);
    CHECK(listed(inside, pass->culled, 2));
    CHECK(listed(deep, pass->culled, 2));
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    CHECK(same_entity(outside, pass->draws[0].entities[0]));
    CHECK(same_entity(crossing, pass->draws[0].entities[1]));
    PROBE({AT(-150, 0), BLUE}, {AT(0, 0), WHITE});
    // A perspective camera 500 above the plane sees 923 to each side at its distance: one node crosses that edge,
    // one lies past it, and one is behind the camera.
    uint32_t count;
    cog_entity camera = scene_api->get_cameras(scene, &count)[0];
    put(scene_world, camera, scene_api->camera_component(), &(cog_camera){.projection = COG_CAMERA_PERSPECTIVE});
    move_to(scene_world, camera, (cog_vec3){0, 0, 500});
    move_to(scene_world, inside, (cog_vec3){900, 0, 0});
    move_to(scene_world, outside, (cog_vec3){1100, 0, 0});
    move_to(scene_world, crossing, (cog_vec3){0, 0, 600});
    move_to(scene_world, deep, (cog_vec3){0, 0, 0});
    CHECK(platform_api->test_step());
    pass = only_pass();
    CHECK(pass);
    CHECK_EQ_UINT(2, pass->culled_count);
    CHECK(listed(outside, pass->culled, 2));
    CHECK(listed(crossing, pass->culled, 2));
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    // At one depth: in tree order.
    CHECK(same_entity(inside, pass->draws[0].entities[0]));
    CHECK(same_entity(deep, pass->draws[0].entities[1]));
}

BODY(culling)

TEST_CHILD(batch_culls) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_culling);
}

TEST(entities_whose_world_bounds_lie_outside_the_frustum_are_culled_one_crossing_its_edge_is_drawn_and_a_move_counts_next_frame) {
    struct test_child child;
    SPAWN(batch_culls, &child);
    check_child(&child);
}

// ---- hidden entities, entities outside the view's layers and entities without a mesh are in no draw

static void leaving_out(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE);
    cog_entity drawn = square((cog_entity){}, -200, 0, material);
    cog_entity hidden = square((cog_entity){}, -100, 0, material);
    put(scene_world, hidden, scene_api->visibility_component(), &(cog_visibility){false, 1});
    square(hidden, 1, 0, material);
    put(scene_world, square((cog_entity){}, 100, 0, material), scene_api->visibility_component(), &(cog_visibility){true, 2});
    cog_entity bare = square((cog_entity){}, 0, 0, material);
    put(scene_world, bare, scene_api->mesh_component(), nullptr);
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-200, 0), WHITE}, {AT(-100, 0), BLUE}, {AT(0, 0), BLUE}, {AT(100, 0), BLUE});
    CHECK_DRAWS({material, 1, {drawn}});
}

BODY(leaving_out)

TEST_CHILD(leaves_out) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_leaving_out);
}

TEST(hidden_entities_their_children_entities_outside_the_views_layers_and_entities_without_a_mesh_are_in_no_draw) {
    struct test_child child;
    SPAWN(leaves_out, &child);
    check_child(&child);
}

// ---- opaque draws first, nearest first, whatever their cog_draw_order; then the others farthest first, their
// instances back to front

// A square of material at depth z.
static cog_entity at_depth(cog_material material, float z) {
    cog_entity entity = square((cog_entity){}, 0, 0, material);
    move_to(scene_world, entity, (cog_vec3){0, 0, z});
    return entity;
}

static void sorting(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material a = unlit(COG_GFX_BLEND_NONE), b = unlit(COG_GFX_BLEND_NONE), c = unlit(COG_GFX_BLEND_NONE);
    cog_material d = unlit(COG_GFX_BLEND_ALPHA), e = unlit(COG_GFX_BLEND_ADD), f = unlit(COG_GFX_BLEND_ALPHA);
    // The camera at the origin looks down -Z: the lower z, the farther.
    cog_entity a_far = at_depth(a, -30), f_near = at_depth(f, -5), b_mid = at_depth(b, -10), d_mid = at_depth(d, -10);
    cog_entity f_far = at_depth(f, -25), c_mid = at_depth(c, -20), e_far = at_depth(e, -30), f_mid = at_depth(f, -15);
    cog_entity a_near = at_depth(a, -1);
    scene_inspect(true);
    CHECK(settle_unlit());
    CHECK(platform_api->test_step());
    CHECK_DRAWS({a, 2, {a_near, a_far}}, {b, 1, {b_mid}}, {c, 1, {c_mid}}, {e, 1, {e_far}}, {f, 2, {f_far, f_mid}},
                {d, 1, {d_mid}}, {f, 1, {f_near}});
    // Moving a's near entity back puts a's draw after c's.
    move_to(scene_world, a_near, (cog_vec3){0, 0, -40});
    CHECK(platform_api->test_step());
    CHECK_DRAWS({b, 1, {b_mid}}, {c, 1, {c_mid}}, {a, 2, {a_far, a_near}}, {e, 1, {e_far}}, {f, 2, {f_far, f_mid}},
                {d, 1, {d_mid}}, {f, 1, {f_near}});
    // cog_draw_order on the opaque ones changes none of their draws.
    put(scene_world, a_far, scene_api->draw_order_component(), &(cog_draw_order){-5});
    put(scene_world, b_mid, scene_api->draw_order_component(), &(cog_draw_order){9});
    put(scene_world, c_mid, scene_api->draw_order_component(), &(cog_draw_order){3});
    CHECK(platform_api->test_step());
    CHECK_DRAWS({b, 1, {b_mid}}, {c, 1, {c_mid}}, {a, 2, {a_far, a_near}}, {e, 1, {e_far}}, {f, 2, {f_far, f_mid}},
                {d, 1, {d_mid}}, {f, 1, {f_near}});
}

BODY(sorting)

TEST_CHILD(sorts) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sorting);
}

TEST(opaque_draws_come_first_nearest_first_then_the_others_farthest_first_with_their_instances_back_to_front) {
    struct test_child child;
    SPAWN(sorts, &child);
    check_child(&child);
}

// ---- different meshes or materials make separate draws; an entity given another material moves the next frame

// A square of side 1 in the XY plane, centred: two triangles of positions.
static const float square_positions[] = {
    -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0,
};

// A mesh of the square, into res.
static cog_mesh square_mesh(cog_resource res) {
    return scene_api->mesh_create(res, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, COG_BYTES(square_positions),
                           (cog_bytes){});
}

static void separating(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material first = unlit(COG_GFX_BLEND_NONE), second = unlit(COG_GFX_BLEND_NONE);
    cog_mesh own = square_mesh(core_api->new_resource_id());
    cog_entity a = square((cog_entity){}, -240, 0, first), b = square((cog_entity){}, -80, 0, first),
             c = square((cog_entity){}, 80, 0, second), d = square((cog_entity){}, 240, 0, first);
    put(scene_world, d, scene_api->mesh_component(), &own);
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-240, 0), WHITE}, {AT(-80, 0), WHITE}, {AT(80, 0), WHITE}, {AT(240, 0), WHITE});
    // At one depth: draws in the tree order of their first entities.
    CHECK_DRAWS({first, 2, {a, b}}, {second, 1, {c}}, {first, 1, {d}});
    const scene_inspected_pass *pass = only_pass();
    CHECK(pass);
    CHECK_EQ_UINT(scene_api->mesh_get("cog:meshes/quad").id, pass->draws[0].mesh.id);
    CHECK_EQ_UINT(own.id, pass->draws[2].mesh.id);
    put(scene_world, b, scene_api->material_component(), &second);
    CHECK(platform_api->test_step());
    CHECK_DRAWS({first, 1, {a}}, {second, 2, {b, c}}, {first, 1, {d}});
    PROBE({AT(-240, 0), WHITE}, {AT(-80, 0), WHITE}, {AT(80, 0), WHITE}, {AT(240, 0), WHITE});
}

BODY(separating)

TEST_CHILD(separates) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_separating);
}

TEST(different_meshes_or_materials_make_separate_draws_and_an_entity_given_another_material_moves_to_its_draw_next_frame) {
    struct test_child child;
    SPAWN(separates, &child);
    check_child(&child);
}

// ---- a destroyed mesh or material: nothing drawn, the stale handle logged

static cog_entity good, stale_entity;
static uint64_t stale_handle;

static void drawing_a_destroyed_mesh(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE);
    good = square((cog_entity){}, -150, 0, material);
    cog_mesh mesh = square_mesh(core_api->new_resource_id());
    stale_entity = square((cog_entity){}, 150, 0, material);
    put(scene_world, stale_entity, scene_api->mesh_component(), &mesh);
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), WHITE});
    scene_api->mesh_destroy(mesh);
    stale_handle = mesh.id;
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), BLUE});
    CHECK_DRAWS({material, 1, {good}});
}

BODY(drawing_a_destroyed_mesh)

TEST_CHILD(draws_a_destroyed_mesh) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_destroyed_mesh);
    printf("stale 0x%016llx\n", (unsigned long long)stale_handle);
}

static void drawing_a_destroyed_material(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE), doomed = unlit(COG_GFX_BLEND_NONE);
    good = square((cog_entity){}, -150, 0, material);
    stale_entity = square((cog_entity){}, 150, 0, doomed);
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), WHITE});
    scene_api->material_destroy(doomed);
    stale_handle = doomed.id;
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), BLUE});
    CHECK_DRAWS({material, 1, {good}});
}

BODY(drawing_a_destroyed_material)

TEST_CHILD(draws_a_destroyed_material) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_destroyed_material);
    printf("stale 0x%016llx\n", (unsigned long long)stale_handle);
}

// Checks child exited cleanly having logged its stale handle, which it printed last.
static void check_stale_logged(struct test_child *child) {
    CHECK_EQ_INT(0, child->exit_code);
    const char *printed = strstr(child->output, "stale 0x");
    CHECK(printed);
    char expected[64];
    snprintf(expected, sizeof expected, "resource %.18s is stale", printed + 6);
    CHECK(strstr(child->output, expected));
}

TEST(an_entity_whose_unmanaged_mesh_was_destroyed_draws_nothing_and_the_stale_handle_is_logged) {
    struct test_child child;
    SPAWN(draws_a_destroyed_mesh, &child);
    check_stale_logged(&child);
}

TEST(an_entity_whose_unmanaged_material_was_destroyed_draws_nothing_and_the_stale_handle_is_logged) {
    struct test_child child;
    SPAWN(draws_a_destroyed_material, &child);
    check_stale_logged(&child);
}

// ---- a mesh or material still loading, or unloaded with its id: in no draw, nothing logged

static void load_mesh(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    square_mesh(res);
}

static void load_material(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

static void drawing_what_loads(void) {
    mount_held();
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE);
    cog_entity drawn = square((cog_entity){}, -200, 0, material);
    cog_entity loading = square((cog_entity){}, 0, 0, material);
    put(scene_world, loading, scene_api->mesh_component(), &(cog_mesh){scene_api->mesh_get("held/square.mesh").id});
    static const char *const managed = "materials/white.mat";
    cog_material white = scene_api->material_get(managed);
    cog_entity unloaded = square((cog_entity){}, 200, 0, white);
    scene_inspect(true);
    CHECK(settle_unlit());
    CHECK(settle_id(managed));
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), BLUE}, {AT(200, 0), WHITE});
    CHECK_DRAWS({material, 1, {drawn}}, {white, 1, {unloaded}});
    core_api->resources_unload(&managed, 1);
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), BLUE}, {AT(200, 0), BLUE});
    CHECK_DRAWS({material, 1, {drawn}});
    // Loaded at last, the mesh draws with no call from the game.
    CHECK(release_read());
    CHECK(settle_id("held/square.mesh"));
    PROBE({AT(-200, 0), WHITE}, {AT(0, 0), WHITE}, {AT(200, 0), BLUE});
    CHECK_DRAWS({material, 1, {drawn}}, {material, 1, {loading}});
}

BODY(drawing_what_loads)

TEST_CHILD(draws_what_loads) {
    test_register_builtins();
    test_get_apis();
    core_api->loader_register("held/*.mesh", COG_LOADER_READ_FILE, load_mesh, nullptr);
    core_api->loader_register("materials/*.mat", 0, load_material, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_what_loads);
}

TEST(an_entity_whose_mesh_still_loads_or_whose_material_was_unloaded_with_its_id_is_in_no_draw_and_logs_nothing) {
    struct test_child child;
    SPAWN(draws_what_loads, &child);
    check_child(&child);
}

// ---- blended sprites at one z: tree order, depth first, one draw per run of an atlas

// A 4 by 4 sprite of one colour, as the atlas's RGBA pixels take it, inserted into atlas.
static cog_gfx_sprite solid(cog_gfx_atlas atlas, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t pixels[4 * 4][4];
    for (int i = 0; i < 16; i++) memcpy(pixels[i], (uint8_t[]){r, g, b, 255}, 4);
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){4, 4}, nullptr);
}

static cog_gfx_atlas make_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                              .filter = COG_GFX_FILTER_NEAREST,
                                                                              .page_size = 64});
}

// A sprite node under parent, a root for {0}, last among its children, drawing sprite 40 by 40, at x.
static cog_entity sprite_at(cog_entity parent, cog_gfx_sprite sprite, float x) {
    const cog_node node = {.parent = parent};
    const cog_transform transform = {{x, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_sprite value = {sprite, {40, 40}, {255, 255, 255, 255}};
    return make_entity((const cog_component[]){scene_api->node_component(), scene_api->transform_component(), scene_api->sprite_component()},
                       (const void *const[]){&node, &transform, &value}, 3);
}

static void drawing_sprites_in_order(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas first = make_atlas(), second = make_atlas();
    cog_gfx_sprite red = solid(first, 255, 0, 0), blue = solid(first, 0, 0, 255);
    cog_gfx_sprite green = solid(second, 0, 255, 0), yellow = solid(second, 255, 255, 0);
    // Each 40 wide, overlapping its neighbours: the first atlas's, the second's, the second's, the first's twice and
    // the second's, in tree order, the yellow one a child of the first, made last.
    cog_entity s1 = sprite_at((cog_entity){}, red, -40);
    cog_entity s2 = sprite_at((cog_entity){}, green, -20);
    cog_entity s3 = sprite_at((cog_entity){}, blue, 0);
    cog_entity s4 = sprite_at((cog_entity){}, red, 20);
    cog_entity s5 = sprite_at((cog_entity){}, green, 40);
    cog_entity child = sprite_at(s1, yellow, 10);
    scene_inspect(true);
    while (state_of(yellow.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    // Each later one covers the earlier where they overlap.
    PROBE({AT(-55, 0), RED}, {AT(-45, 0), YELLOW}, {AT(-35, 0), GREEN}, {AT(-15, 0), BLUE}, {AT(5, 0), RED},
          {AT(25, 0), GREEN}, {AT(55, 0), GREEN});
    // Scene's one sprite material, each run of an atlas a draw.
    cog_material material = material_of(scene_world, s1);
    CHECK_EQ_UINT(material.id, material_of(scene_world, s2).id);
    CHECK_DRAWS({material, 1, {s1}}, {material, 2, {child, s2}}, {material, 2, {s3, s4}}, {material, 1, {s5}});
}

BODY(drawing_sprites_in_order)

TEST_CHILD(draws_sprites_in_order) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_sprites_in_order);
}

TEST(blended_sprites_at_one_z_draw_in_tree_order_depth_first_one_draw_per_run_of_an_atlas) {
    struct test_child child;
    SPAWN(draws_sprites_in_order, &child);
    check_child(&child);
}

// ---- two sprites at one z: tree order, swapped by reordering them

static void reordering_sprites(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite red = solid(atlas, 255, 0, 0), green = solid(atlas, 0, 255, 0);
    // 40 wide each, overlapping from -10 to 10.
    cog_entity a = sprite_at((cog_entity){}, red, -10);
    cog_entity b = sprite_at((cog_entity){}, green, 10);
    scene_inspect(true);
    while (state_of(green.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    PROBE({AT(-25, 0), RED}, {AT(0, 0), GREEN}, {AT(25, 0), GREEN});
    cog_material material = material_of(scene_world, a);
    CHECK_DRAWS({material, 2, {a, b}});
    // b the first root, so before a in tree order.
    scene_api->node_set_parent_after(scene_world, b, (cog_entity){}, (cog_entity){});
    PROBE({AT(-25, 0), RED}, {AT(0, 0), RED}, {AT(25, 0), GREEN});
    CHECK_DRAWS({material, 2, {b, a}});
}

BODY(reordering_sprites)

TEST_CHILD(reorders_sprites) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_reordering_sprites);
}

TEST(two_sprites_at_one_z_draw_in_tree_order_and_reordering_their_nodes_swaps_them) {
    struct test_child child;
    SPAWN(reorders_sprites, &child);
    check_child(&child);
}

// ---- cog_draw_order: before depth and the tree for blended entities

static void ordering_sprites(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite red = solid(atlas, 255, 0, 0), green = solid(atlas, 0, 255, 0);
    // 40 wide each, overlapping from -10 to 10, at one z: green, later in the tree, on top.
    cog_entity a = sprite_at((cog_entity){}, red, -10);
    cog_entity b = sprite_at((cog_entity){}, green, 10);
    scene_inspect(true);
    while (state_of(green.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    PROBE({AT(0, 0), GREEN});
    cog_material material = material_of(scene_world, a);
    CHECK_DRAWS({material, 2, {a, b}});
    // A higher order puts the earlier in the tree on top.
    set_draw_order(a, 1);
    PROBE({AT(-25, 0), RED}, {AT(0, 0), RED}, {AT(25, 0), GREEN});
    CHECK_DRAWS({material, 2, {b, a}});
    // Equal orders leave it to the tree again.
    set_draw_order(b, 1);
    PROBE({AT(0, 0), GREEN});
    CHECK_DRAWS({material, 2, {a, b}});
    // Then to depth before the tree: the nearer, the higher z, on top.
    move_to(scene_world, a, (cog_vec3){-10, 0, 1});
    PROBE({AT(0, 0), RED});
    CHECK_DRAWS({material, 2, {b, a}});
    // An order below the other's puts it under, whatever its depth.
    set_draw_order(a, -1);
    PROBE({AT(0, 0), GREEN});
    CHECK_DRAWS({material, 2, {a, b}});
}

BODY(ordering_sprites)

TEST_CHILD(orders_sprites) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_ordering_sprites);
}

TEST(a_higher_draw_order_puts_a_blended_sprite_on_top_and_equal_orders_leave_it_to_depth_then_the_tree) {
    struct test_child child;
    SPAWN(orders_sprites, &child);
    check_child(&child);
}

// ---- an isometric scene writing z = -y: its tiles sort by z

// Moves tile to x, y, at z = -y, as an isometric game does.
static void place_tile(cog_entity tile, float x, float y) {
    move_to(scene_world, tile, (cog_vec3){x, y, -y});
}

static void sorting_tiles(void) {
    make_scene_clearing_to((cog_color){255, 0, 255, 255});
    cog_gfx_atlas atlas = make_atlas();
    cog_gfx_sprite red = solid(atlas, 255, 0, 0), green = solid(atlas, 0, 255, 0), blue = solid(atlas, 0, 0, 255);
    // Three 40 by 40 tiles, each overlapping the next, made from the lowest on screen to the highest, so the tree
    // alone would put the highest on top.
    cog_entity low = sprite_at((cog_entity){}, red, 0), mid = sprite_at((cog_entity){}, green, 0);
    cog_entity high = sprite_at((cog_entity){}, blue, 0);
    place_tile(low, 0, -20);
    place_tile(mid, 10, 0);
    place_tile(high, 20, 20);
    scene_inspect(true);
    while (state_of(blue.id, &cog_gfx_sprite_resource) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/sprite")));
    // The lower on screen covers the higher where they overlap.
    PROBE({AT(5, -5), RED}, {AT(15, 15), GREEN}, {AT(25, 35), BLUE});
    cog_material material = material_of(scene_world, low);
    CHECK_DRAWS({material, 3, {high, mid, low}});
    // The highest moved lowest draws on top of the rest.
    place_tile(high, 20, -40);
    PROBE({AT(15, -25), BLUE}, {AT(5, -5), RED});
    CHECK_DRAWS({material, 3, {mid, low, high}});
}

BODY(sorting_tiles)

TEST_CHILD(sorts_tiles) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sorting_tiles);
}

TEST(an_isometric_scene_writing_z_as_minus_y_draws_its_tiles_by_z) {
    struct test_child child;
    SPAWN(sorts_tiles, &child);
    check_child(&child);
}

// ---- a parent hidden through cog_visibility: its subtree not shown and not drawn

static void hiding_a_parent(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_material material = unlit(COG_GFX_BLEND_NONE);
    cog_entity parent = square((cog_entity){}, -150, 0, material);
    put(scene_world, parent, scene_api->visibility_component(), &(cog_visibility){true, 1});
    // Its child is 100 to the right of it in its parent's units, whose scale is 100.
    cog_entity child = square(parent, 3, 0, material);
    transform_of(scene_world, child)->scale = (cog_vec3){1, 1, 1};
    put(scene_world, child, scene_api->visibility_component(), &(cog_visibility){true, 1});
    scene_inspect(true);
    CHECK(settle_unlit());
    PROBE({AT(-150, 0), WHITE}, {AT(150, 0), WHITE});
    CHECK_DRAWS({material, 2, {parent, child}});

    ((cog_visibility *)ecs_api->entity_write(scene_world, parent, scene_api->visibility_component()))->visible = false;
    PROBE({AT(-150, 0), BLUE}, {AT(150, 0), BLUE});
    const scene_inspected_pass *pass = only_pass();
    CHECK(pass);
    CHECK_EQ_UINT(0, pass->draw_count);
    const cog_world_transform *derived = ecs_api->entity_read(scene_world, child, scene_api->world_transform_component());
    CHECK(!derived->shown);
    CHECK(((const cog_visibility *)ecs_api->entity_read(scene_world, child, scene_api->visibility_component()))->visible);
}

BODY(hiding_a_parent)

TEST_CHILD(hides_a_parent) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_hiding_a_parent);
}

TEST(a_parent_hidden_through_cog_visibility_leaves_its_subtree_not_shown_and_undrawn) {
    struct test_child child;
    SPAWN(hides_a_parent, &child);
    check_child(&child);
}
