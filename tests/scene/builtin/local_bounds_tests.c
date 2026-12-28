// An entity's own box, cog_local_bounds (api.md, scene; architecture.md, Scene, Transforms and visibility), each in a
// child stepping an offscreen cog_test_run: the world bounds an update derives from it, in the tree, outside it and for
// a sprite, with what a ray hits, as it is added, changed, moved and removed; and what a camera, a view of its own and
// a clip leave out by it, and the order blended entities draw in, by the inspection hook.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "run.h"
#include "test.h"

#include "offscreen.h"

// Gives entity cog_local_bounds of box, or takes it away for NULL, drained at once.
static void set_local_bounds(cog_entity entity, const cog_box *box) {
    put(scene_world, entity, scene_api->local_bounds_component(), box ? &(cog_local_bounds){*box} : nullptr);
}

// ---- the world bounds, and what a ray hits

static void check_bounds(cog_entity entity, cog_box expected) {
    const cog_bounds *bounds = ecs_api->entity_read(scene_world, entity, scene_api->bounds_component());
    CHECK(bounds);
    CHECK_EQ_FLOAT(expected.min.x, bounds->box.min.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.min.y, bounds->box.min.y, 1e-4f);
    CHECK_EQ_FLOAT(expected.min.z, bounds->box.min.z, 1e-4f);
    CHECK_EQ_FLOAT(expected.max.x, bounds->box.max.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.max.y, bounds->box.max.y, 1e-4f);
    CHECK_EQ_FLOAT(expected.max.z, bounds->box.max.z, 1e-4f);
}

// The entity a ray down -Z at x, y hits first, {0} for none.
static cog_entity get_hit_at(float x, float y) {
    cog_scene_hit hit = {};
    scene_api->raycast(scene, (cog_ray){{x, y, 500}, {0, 0, -1}}, 1, &hit);
    return hit.entity;
}

static void bounding(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Two outside the tree sharing a chunk and the quad, two nodes, one below the other, and a sprite.
    const cog_transform t = {{0, 0, 0}, cog_quat_identity(), {100, 100, 1}};
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component()};
    const void *values[] = {&t, &quad};
    cog_entity flag = make_entity(components, values, 2), other = make_entity(components, values, 2);
    cog_entity parent = square((cog_entity){}, 0, 0, (cog_material){});
    write_transform(scene_world, parent, 1000, 0, (cog_vec3){1, 1, 1});
    cog_entity child = square(parent, 0, 0, (cog_material){});
    cog_gfx_sprite white = gfx_api->sprite_get("cog:sprites/white");
    cog_entity sprite = sprite_entity(scene_world, white, (cog_vec2){10, 10}, 2000, 0);
    while (!ecs_api->entity_read(scene_world, child, scene_api->bounds_component()) ||
           !ecs_api->entity_read(scene_world, sprite, scene_api->bounds_component()))
        CHECK(platform_api->test_step());

    // Added: it counts at the next update, under each one's world transform, a sprite's size not scaling it.
    const cog_box box = {{0, 0, -1}, {2, 1, 3}};
    set_local_bounds(flag, &box);
    set_local_bounds(child, &box);
    set_local_bounds(sprite, &box);
    CHECK(!get_hit_at(150, 25).index);
    scene_api->update(scene);
    check_bounds(flag, (cog_box){{0, 0, -1}, {200, 100, 3}});
    check_bounds(other, (cog_box){{-50, -50, 0}, {50, 50, 0}});
    check_bounds(child, (cog_box){{1000, 0, -1}, {1200, 100, 3}});
    check_bounds(sprite, (cog_box){{2000, 0, -1}, {2002, 1, 3}});
    CHECK(same_entity(flag, get_hit_at(150, 25)));
    CHECK(same_entity(other, get_hit_at(-25, -25)));

    // Changed in place, with nothing else written.
    const cog_box low = {{-1, -2, 0}, {1, -1, 0}};
    const cog_component component = scene_api->local_bounds_component();
    ((cog_local_bounds *)ecs_api->entity_write(scene_world, flag, component))->box = low;
    ((cog_local_bounds *)ecs_api->entity_write(scene_world, child, component))->box = low;
    CHECK(same_entity(flag, get_hit_at(150, 25)));
    scene_api->update(scene);
    check_bounds(flag, (cog_box){{-100, -200, 0}, {100, -100, 0}});
    check_bounds(child, (cog_box){{900, -200, 0}, {1100, -100, 0}});
    CHECK(!get_hit_at(150, 25).index);
    CHECK(same_entity(flag, get_hit_at(75, -150)));

    // Followed as its entity, or one above it, moves.
    move_to(scene_world, flag, (cog_vec3){0, 500, 0});
    move_to(scene_world, parent, (cog_vec3){1000, 500, 0});
    scene_api->update(scene);
    check_bounds(flag, (cog_box){{-100, 300, 0}, {100, 400, 0}});
    check_bounds(child, (cog_box){{900, 300, 0}, {1100, 400, 0}});

    // Removed: the mesh's again.
    set_local_bounds(flag, nullptr);
    set_local_bounds(child, nullptr);
    set_local_bounds(sprite, nullptr);
    scene_api->update(scene);
    check_bounds(flag, (cog_box){{-50, 450, 0}, {50, 550, 0}});
    check_bounds(child, (cog_box){{950, 450, 0}, {1050, 550, 0}});
    check_bounds(sprite, (cog_box){{1995, -5, 0}, {2005, 5, 0}});
}

BODY(bounding)

TEST_CHILD(bounds_by_its_own_box) {
    test_register_headless();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_bounding);
}

TEST(an_entitys_own_box_takes_the_place_of_its_meshs_at_the_next_update_after_it_is_added_changed_or_removed) {
    struct test_child child;
    SPAWN(bounds_by_its_own_box, &child);
    check_child(&child);
}

// ---- culling and the order of drawing

// The scene through its camera, then through a view of the pass's own that sees the same.
static void draw_both_views(void *, cog_gfx_texture target) {
    draw_scene(nullptr, target);
    cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_identity(),
        .projection = cog_mat4_ortho(-target_width / 2.0f, target_width / 2.0f, -target_height / 2.0f,
                                     target_height / 2.0f, -1000, 1000),
        .targets.color[0] = {.texture = target},
    };
    scene_api->draw(scene, &pass);
}

// Checks that the last frame's two passes each drew the count entities, in this order, and culled one.
static void check_drawn(const cog_entity *entities, uint32_t count) {
    const scene_inspected_pass *passes = passes_drawn(2);
    if (!passes) return;
    for (int p = 0; p < 2; p++) {
        uint32_t drawn = 0;
        for (uint32_t d = 0; d < passes[p].draw_count; d++)
            for (uint32_t i = 0; i < passes[p].draws[d].instance_count; i++, drawn++)
                CHECK(drawn < count && same_entity(entities[drawn], passes[p].draws[d].entities[i]));
        CHECK_EQ_UINT(count, drawn);
        CHECK_EQ_UINT(1, passes[p].culled_count);
    }
}

#define CHECK_DRAWN(...)                                                                                               \
    do {                                                                                                               \
        const cog_entity expected[] = {__VA_ARGS__};                                                                   \
        check_drawn(expected, sizeof expected / sizeof *expected);                                                     \
    } while (0)

static void drawing(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_material material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/unlit"), .blend = COG_GFX_BLEND_ALPHA});
    // Past the right edge, one with a box that reaches back into view.
    cog_entity flag = square((cog_entity){}, 400, 0, material);
    square((cog_entity){}, 400, 0, material);
    set_local_bounds(flag, &(cog_box){{-3, -0.5f, 0}, {0.5f, 0.5f, 0}});
    // Clipped to what lies right of their quads, where one's box reaches.
    cog_entity clipped = square((cog_entity){}, 0, 0, material), away = square((cog_entity){}, 0, 0, material);
    const cog_clip right = {{1, -0.5f, 1, 1}};
    put(scene_world, clipped, scene_api->clip_component(), &right);
    put(scene_world, away, scene_api->clip_component(), &right);
    set_local_bounds(clipped, &(cog_box){{0, -0.5f, 0}, {2, 0.5f, 0}});
    // The nearest and the farthest, until the nearest's box lies behind all.
    cog_entity nearest = square((cog_entity){}, 0, 0, material), farthest = square((cog_entity){}, 0, 0, material);
    move_to(scene_world, nearest, (cog_vec3){0, 0, 10});
    move_to(scene_world, farthest, (cog_vec3){0, 0, -10});
    scene_inspect(true);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/unlit")));
    CHECK(platform_api->test_step());
    CHECK_DRAWN(farthest, flag, clipped, nearest);
    set_local_bounds(nearest, &(cog_box){{-0.5f, -0.5f, -50}, {0.5f, 0.5f, -50}});
    CHECK(platform_api->test_step());
    CHECK_DRAWN(nearest, farthest, flag, clipped);
    // A box that leaves the clip, though its mesh reaches into it, leaves the entity out.
    ((cog_clip *)ecs_api->entity_write(scene_world, clipped, scene_api->clip_component()))->rect =
        (cog_rect){-0.5f, -0.5f, 0.4f, 1};
    CHECK(platform_api->test_step());
    CHECK_DRAWN(nearest, farthest, flag);
}

BODY(drawing)

TEST_CHILD(draws_by_its_own_box) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(draw_both_views, nullptr);
    run_offscreen(body_drawing);
}

TEST(an_entity_is_culled_by_a_camera_a_view_and_its_clip_and_ordered_by_its_own_box) {
    struct test_child child;
    SPAWN(draws_by_its_own_box, &child);
    check_child(&child);
}
