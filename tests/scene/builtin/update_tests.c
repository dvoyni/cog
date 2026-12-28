// What scene_api->update derives, built from entities (api.md, scene; architecture.md, Scene, Transforms and
// visibility): cog_world_transform with shown on each entity carrying cog_transform, derived top down below what
// changed, a sibling subtree's chunks left unstamped, and not below a node whose child or sibling alone came or went;
// an entity outside the tree at its local transform, one without cog_visibility visible;
// scene_api->entity_world_transform composing what the next update derives; and, in a child
// stepping a headless cog_test_run, cog_bounds on an entity whose mesh is ready, following it as it moves, and a
// sprite's its size too, and a new sprite's or text's row moved once for all an update adds to it.

#include "ecs/builtin/ecs.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "run.h"
#include "scene/entities.h"
#include "test.h"

static const cog_vec3 one = {1, 1, 1};

static cog_component left_tag, right_tag;

// Tags putting subtrees in tables, so chunks, of their own.
static void register_tags(void) {
    if (left_tag) return;
    left_tag = ecs_api->component_register("update_left", 0);
    right_tag = ecs_api->component_register("update_right", 0);
}

// What an entity is made with: a node under parent where node is set, a transform, a visibility and a tag, each where
// given.
typedef struct made {
    bool node;
    cog_entity parent;
    const cog_transform *transform;
    const cog_visibility *visibility;
    cog_component tag;
} made;

// An entity made as made says, drained at once.
static cog_entity make(cog_world world, made m) {
    cog_component components[4];
    const void *values[4];
    uint32_t count = 0;
    cog_node links = {.parent = m.parent};
    if (m.node) components[count] = scene_api->node_component(), values[count++] = &links;
    if (m.transform) components[count] = scene_api->transform_component(), values[count++] = m.transform;
    if (m.visibility) components[count] = scene_api->visibility_component(), values[count++] = m.visibility;
    if (m.tag) components[count] = m.tag, values[count++] = nullptr;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

static cog_transform at(float x, float y, float z) {
    return (cog_transform){{x, y, z}, cog_quat_identity(), one};
}

static cog_mat4 local(cog_transform t) {
    return cog_mat4_trs(t.position, t.rotation, t.scale);
}

static void check_mat4(cog_mat4 expected, cog_mat4 actual) {
    for (int i = 0; i < 16; i++) CHECK_EQ_FLOAT(expected.m[i], actual.m[i], 1e-4f);
}

static const cog_world_transform *derived(cog_world world, cog_entity entity) {
    return ecs_api->entity_read(world, entity, scene_api->world_transform_component());
}

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

TEST(an_update_derives_world_transforms_down_the_tree_and_an_entity_outside_it_has_its_local_transform) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_transform pt = {{1, 2, 0}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.5f), {2, 2, 2}};
    cog_transform ct = {{0, 3, 1}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, 0.3f), one};
    cog_transform gt = {{4, 0, 0}, cog_quat_identity(), {1, 2, 3}};
    cog_transform ot = at(7, 8, 9);
    cog_entity parent = make(world, (made){.node = true, .transform = &pt});
    cog_entity child = make(world, (made){.node = true, .parent = parent, .transform = &ct});
    cog_entity grandchild = make(world, (made){.node = true, .parent = child, .transform = &gt});
    cog_entity outside = make(world, (made){.transform = &ot});
    // A node without cog_transform moves nothing below it, and has no world transform of its own.
    cog_entity bare = make(world, (made){.node = true, .parent = parent});
    cog_entity below_bare = make(world, (made){.node = true, .parent = bare, .transform = &gt});
    CHECK(!derived(world, parent));
    scene_api->update(scene);
    cog_mat4 p = local(pt), c = cog_mat4_mul(p, local(ct));
    check_mat4(p, derived(world, parent)->matrix);
    check_mat4(c, derived(world, child)->matrix);
    check_mat4(cog_mat4_mul(c, local(gt)), derived(world, grandchild)->matrix);
    check_mat4(local(ot), derived(world, outside)->matrix);
    CHECK(!derived(world, bare));
    check_mat4(cog_mat4_mul(p, local(gt)), derived(world, below_bare)->matrix);
    // None carries cog_visibility, so each is visible, and shown.
    CHECK(derived(world, parent)->shown);
    CHECK(derived(world, grandchild)->shown);
    CHECK(derived(world, outside)->shown);
    CHECK(derived(world, below_bare)->shown);

    // Losing cog_transform loses what was derived from it at the next update.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &outside, 1, scene_api->transform_component());
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK(derived(world, outside));
    scene_api->update(scene);
    CHECK(!derived(world, outside));

    // A scene destroyed leaves what it derived.
    scene_api->destroy(scene);
    check_mat4(c, derived(world, child)->matrix);
    ecs_api->world_destroy(world);
}

// Every entity of the chunks query hands out, in order, into entities, up to max; their count.
static uint32_t handed_out(cog_query query, cog_entity *entities, uint32_t max, uint32_t *chunks) {
    uint32_t count, total = 0;
    const cog_chunk *given = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *ids = (const cog_entity *)((const char *)given[i].base + given[i].offsets[0]);
        for (uint32_t row = 0; row < given[i].count; row++)
            if (total < max) entities[total++] = ids[row];
    }
    *chunks = count;
    return total;
}

static bool listed(cog_entity entity, const cog_entity *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (same(entity, list[i])) return true;
    return false;
}

TEST(moving_a_parent_by_a_write_updates_its_descendants_at_the_next_update_and_stamps_no_sibling_subtrees_chunk) {
    register_tags();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_transform pt = at(1, 0, 0), ct = at(0, 2, 0), st = at(0, 0, 5), sct = at(3, 0, 0);
    cog_entity parent = make(world, (made){.node = true, .transform = &pt, .tag = left_tag});
    cog_entity child = make(world, (made){.node = true, .parent = parent, .transform = &ct, .tag = right_tag});
    cog_entity grandchild = make(world, (made){.node = true, .parent = child, .transform = &ct, .tag = right_tag});
    cog_entity sibling = make(world, (made){.node = true, .transform = &st});
    cog_entity sibling_child = make(world, (made){.node = true, .parent = sibling, .transform = &sct});
    cog_term term = {scene_api->world_transform_component(), COG_TERM_READONLY | COG_TERM_CHANGED};
    cog_query observed = ecs_api->query_create(world, &term, 1);
    scene_api->update(scene);
    cog_entity seen[16];
    uint32_t chunks;
    handed_out(observed, seen, 16, &chunks);
    // A still world: an update derives nothing, so stamps nothing.
    scene_api->update(scene);
    CHECK_EQ_UINT(0, handed_out(observed, seen, 16, &chunks));
    cog_mat4 sibling_before = derived(world, sibling_child)->matrix;

    cog_transform *moved = ecs_api->entity_write(world, parent, scene_api->transform_component());
    moved->position = (cog_vec3){-4, 1, 0};
    moved->rotation = cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 0.7f);
    // Not yet derived.
    check_mat4(cog_mat4_mul(cog_mat4_mul(local(pt), local(ct)), local(ct)), derived(world, grandchild)->matrix);
    scene_api->update(scene);
    cog_mat4 p = local(*moved), c = cog_mat4_mul(p, local(ct));
    check_mat4(p, derived(world, parent)->matrix);
    check_mat4(c, derived(world, child)->matrix);
    check_mat4(cog_mat4_mul(c, local(ct)), derived(world, grandchild)->matrix);
    check_mat4(sibling_before, derived(world, sibling_child)->matrix);
    // Only the moved subtree's two chunks were stamped: the parent's and its descendants'.
    uint32_t count = handed_out(observed, seen, 16, &chunks);
    CHECK_EQ_UINT(2, chunks);
    CHECK_EQ_UINT(3, count);
    CHECK(listed(parent, seen, count));
    CHECK(listed(child, seen, count));
    CHECK(listed(grandchild, seen, count));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// A cog_world_transform no update derives, put on an entity to tell whether one derives it again.
static void spoil(cog_world world, cog_entity entity) {
    cog_world_transform *derived = ecs_api->entity_write(world, entity, scene_api->world_transform_component());
    derived->matrix.m[12] = 1234;
}

static bool is_spoilt(cog_world world, cog_entity entity) {
    return derived(world, entity)->matrix.m[12] == 1234;
}

// Checks that a child made under a node, destroyed and moved there and away derives nothing below the node's other
// child, whose own child, in a chunk of its own, tells. The node has cog_transform, or cog_visibility alone.
static void check_children_come_and_go(bool placed) {
    register_tags();
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_transform t = at(1, 2, 3);
    cog_visibility visible = {.visible = true, .layers = 1};
    cog_entity parent = make(world, (made){.node = true, .transform = placed ? &t : nullptr, .visibility = &visible});
    cog_entity sibling = make(world, (made){.node = true, .parent = parent, .transform = &t, .tag = left_tag});
    cog_entity below = make(world, (made){.node = true, .parent = sibling, .transform = &t, .tag = right_tag});
    cog_entity other = make(world, (made){.node = true, .transform = &t});
    scene_api->update(scene);
    cog_mat4 expected = derived(world, below)->matrix;
    spoil(world, below);

    cog_entity child = make(world, (made){.node = true, .parent = parent, .transform = &t});
    scene_api->update(scene);
    check_mat4(scene_api->entity_world_transform(world, child), derived(world, child)->matrix);
    CHECK(is_spoilt(world, below));
    scene_api->node_set_parent(world, child, other);
    scene_api->update(scene);
    check_mat4(scene_api->entity_world_transform(world, child), derived(world, child)->matrix);
    CHECK(is_spoilt(world, below));
    scene_api->node_set_parent_after(world, child, parent, (cog_entity){});
    scene_api->update(scene);
    CHECK(is_spoilt(world, below));
    destroy_entity(world, child);
    scene_api->update(scene);
    CHECK(is_spoilt(world, below));

    // The node moved itself, under one at another place, has all below it derived.
    scene_api->node_set_parent(world, parent, other);
    scene_api->update(scene);
    CHECK(!is_spoilt(world, below));
    check_mat4(cog_mat4_mul(local(t), expected), derived(world, below)->matrix);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(a_child_made_destroyed_or_moved_derives_nothing_below_its_siblings_and_its_parent_moved_derives_all) {
    check_children_come_and_go(true);
    check_children_come_and_go(false);
}

// ---- many changes at once

enum { FOREST_SIZE = 48, FOREST_UPDATES = 300 };

static cog_rng forest_rng;

static int32_t random_below(int32_t count) {
    return core_api->rng_range(&forest_rng, 0, count - 1);
}

static cog_transform random_transform(void) {
    return at((float)random_below(5), (float)random_below(5), (float)random_below(5));
}

static cog_entity make_random(cog_world world, cog_entity parent) {
    cog_transform t = random_transform();
    cog_visibility visibility = {.visible = random_below(4) > 0, .layers = 1};
    return make(world, (made){.node = true, .parent = parent, .transform = random_below(3) ? &t : nullptr,
                              .visibility = random_below(2) ? &visibility : nullptr,
                              .tag = (cog_component[]){0, left_tag, right_tag}[random_below(3)]});
}

// Gives entity component with value, or takes it where it has it.
static void toggle(cog_world world, cog_entity entity, cog_component component, const void *value) {
    put(world, entity, component, ecs_api->entity_read(world, entity, component) ? nullptr : value);
}

// Makes one change of any kind to one of the forest's entities.
static void change_one(cog_world world, cog_entity *forest) {
    cog_entity *entity = &forest[random_below(FOREST_SIZE)], other = forest[random_below(FOREST_SIZE)];
    cog_transform t = random_transform();
    cog_visibility visibility = {.visible = random_below(2), .layers = 1};
    switch (random_below(6)) {
    case 0: {
        cog_transform *moved = ecs_api->entity_write(world, *entity, scene_api->transform_component());
        if (moved) *moved = t;
        break;
    }
    case 1: {
        cog_visibility *hidden = ecs_api->entity_write(world, *entity, scene_api->visibility_component());
        if (hidden) *hidden = visibility;
        break;
    }
    case 2:
        for (cog_entity above = other; above.index; above = scene_api->node_get_parent(world, above))
            if (same(above, *entity)) return;
        scene_api->node_set_parent(world, *entity, other);
        break;
    case 3: toggle(world, *entity, scene_api->transform_component(), &t); break;
    case 4: toggle(world, *entity, scene_api->visibility_component(), &visibility); break;
    case 5:
        if (same(*entity, other)) return;
        destroy_entity(world, *entity);
        *entity = make_random(world, other);
        break;
    }
}

TEST(whatever_changes_in_a_forest_between_updates_each_node_is_derived_as_its_ancestors_place_and_show_it) {
    register_tags();
    forest_rng = core_api->rng_seed(1);
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity forest[FOREST_SIZE];
    for (uint32_t i = 0; i < FOREST_SIZE; i++)
        forest[i] = make_random(world, i ? forest[random_below(i)] : (cog_entity){});
    for (uint32_t update = 0; update < FOREST_UPDATES; update++) {
        scene_api->update(scene);
        for (uint32_t i = 0; i < FOREST_SIZE; i++) {
            const cog_world_transform *given = derived(world, forest[i]);
            CHECK_EQ_UINT(ecs_api->entity_read(world, forest[i], scene_api->transform_component()) != nullptr,
                          given != nullptr);
            if (!given) continue;
            bool shown = true;
            for (cog_entity at = forest[i]; at.index; at = scene_api->node_get_parent(world, at)) {
                const cog_visibility *own = ecs_api->entity_read(world, at, scene_api->visibility_component());
                shown &= !own || own->visible;
            }
            CHECK_EQ_UINT(shown, given->shown);
            check_mat4(scene_api->entity_world_transform(world, forest[i]), given->matrix);
        }
        for (uint32_t change = random_below(4); change-- > 0;) change_one(world, forest);
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

TEST(hiding_a_parent_through_cog_visibility_makes_its_subtree_not_shown_while_its_children_keep_their_own_flag) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_transform t = at(0, 0, 0);
    cog_visibility visible = {.visible = true, .layers = 1};
    cog_entity parent = make(world, (made){.node = true, .transform = &t, .visibility = &visible});
    cog_entity child = make(world, (made){.node = true, .parent = parent, .transform = &t, .visibility = &visible});
    cog_entity grandchild = make(world, (made){.node = true, .parent = child, .transform = &t});
    cog_entity sibling = make(world, (made){.node = true, .transform = &t, .visibility = &visible});
    scene_api->update(scene);
    CHECK(derived(world, grandchild)->shown);

    ((cog_visibility *)ecs_api->entity_write(world, parent, scene_api->visibility_component()))->visible = false;
    scene_api->update(scene);
    CHECK(!derived(world, parent)->shown);
    CHECK(!derived(world, child)->shown);
    CHECK(!derived(world, grandchild)->shown);
    CHECK(derived(world, sibling)->shown);
    CHECK(((const cog_visibility *)ecs_api->entity_read(world, child, scene_api->visibility_component()))->visible);

    // Hiding the child too, then showing the parent, leaves the child's subtree hidden.
    ((cog_visibility *)ecs_api->entity_write(world, child, scene_api->visibility_component()))->visible = false;
    scene_api->update(scene);
    ((cog_visibility *)ecs_api->entity_write(world, parent, scene_api->visibility_component()))->visible = true;
    scene_api->update(scene);
    CHECK(derived(world, parent)->shown);
    CHECK(!derived(world, child)->shown);
    CHECK(!derived(world, grandchild)->shown);
    ((cog_visibility *)ecs_api->entity_write(world, child, scene_api->visibility_component()))->visible = true;
    scene_api->update(scene);
    CHECK(derived(world, grandchild)->shown);

    // A node moved under a hidden one is hidden, and shown again moved out.
    ((cog_visibility *)ecs_api->entity_write(world, sibling, scene_api->visibility_component()))->visible = false;
    scene_api->node_set_parent(world, child, sibling);
    scene_api->update(scene);
    CHECK(!derived(world, grandchild)->shown);
    scene_api->node_set_parent(world, child, parent);
    scene_api->update(scene);
    CHECK(derived(world, grandchild)->shown);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// Checks that scene_api->entity_world_transform gives each of the count entities what the next update derives.
static void check_composed_then_derived(cog_world world, cog_scene scene, const cog_entity *entities, uint32_t count) {
    cog_mat4 composed[8];
    for (uint32_t i = 0; i < count; i++) composed[i] = scene_api->entity_world_transform(world, entities[i]);
    scene_api->update(scene);
    for (uint32_t i = 0; i < count; i++) check_mat4(composed[i], derived(world, entities[i])->matrix);
}

TEST(cog_entity_world_transform_gives_what_the_next_update_derives_before_it_runs) {
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_transform a_t = {{1, 0, 0}, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.4f), one};
    cog_transform b_t = {{0, -3, 2}, cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, 1.1f), {2, 1, 1}};
    cog_transform n_t = {{0, 5, 0}, cog_quat_from_axis_angle((cog_vec3){1, 0, 0}, 0.2f), {1, 2, 3}};
    cog_entity a = make(world, (made){.node = true, .transform = &a_t});
    cog_entity b = make(world, (made){.node = true, .transform = &b_t});
    cog_entity node = make(world, (made){.node = true, .parent = a, .transform = &n_t});
    cog_entity child = make(world, (made){.node = true, .parent = node, .transform = &n_t});
    cog_entity outside = make(world, (made){.transform = &b_t});
    cog_entity all[] = {a, b, node, child, outside};
    check_composed_then_derived(world, scene, all, 5);
    check_mat4(local(b_t), scene_api->entity_world_transform(world, outside));

    // Moved by writes, reparented, and a parent destroyed: its children become roots at their local transforms.
    ((cog_transform *)ecs_api->entity_write(world, a, scene_api->transform_component()))->position = (cog_vec3){-2, 4, 0};
    check_composed_then_derived(world, scene, all, 5);
    scene_api->node_set_parent(world, node, b);
    ((cog_transform *)ecs_api->entity_write(world, b, scene_api->transform_component()))->scale = (cog_vec3){1, 1, 4};
    check_composed_then_derived(world, scene, all, 5);
    check_mat4(cog_mat4_mul(cog_mat4_mul(derived(world, b)->matrix, local(n_t)), local(n_t)),
               derived(world, child)->matrix);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &node, 1);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    cog_entity left[] = {a, b, child};
    check_composed_then_derived(world, scene, left, 3);
    check_mat4(local(n_t), derived(world, child)->matrix);

    // A stale entity, and one of no world, is at the identity.
    check_mat4(cog_mat4_identity(), scene_api->entity_world_transform(world, node));
    check_mat4(cog_mat4_identity(), scene_api->entity_world_transform(world, (cog_entity){}));
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// ---- bounds, on headless

#include "scene_run.h"

static void bounding(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_world world = scene_world;
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    cog_transform t = {{10, 20, 0}, cog_quat_identity(), {100, 50, 1}};
    cog_mesh none = {};
    cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component()};
    cog_entity entities[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, (const void *[]){&t, &quad}, 2, &entities[0]);
    ecs_api->command_buffer_create_entities(buffer, 1, components, (const void *[]){&t, &none}, 2, &entities[1]);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    // The render's prepare updates the scene in each frame; the mesh is ready at one of them.
    const cog_bounds *bounds;
    while (!(bounds = ecs_api->entity_read(world, entities[0], scene_api->bounds_component()))) CHECK(platform_api->test_step());
    cog_box expected = scene_box_transform(scene_api->mesh_get_bounds(quad), local(t));
    CHECK_EQ_FLOAT(expected.min.x, bounds->box.min.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.max.y, bounds->box.max.y, 1e-4f);
    // No mesh ready, no bounds.
    CHECK(!ecs_api->entity_read(world, entities[1], scene_api->bounds_component()));

    ((cog_transform *)ecs_api->entity_write(world, entities[0], scene_api->transform_component()))->position =
        (cog_vec3){-30, 0, 0};
    CHECK(platform_api->test_step());
    t.position = (cog_vec3){-30, 0, 0};
    expected = scene_box_transform(scene_api->mesh_get_bounds(quad), local(t));
    bounds = ecs_api->entity_read(world, entities[0], scene_api->bounds_component());
    CHECK_EQ_FLOAT(expected.min.x, bounds->box.min.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.max.x, bounds->box.max.x, 1e-4f);

    // Losing the mesh loses the bounds.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, entities, 1, scene_api->mesh_component());
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    CHECK(platform_api->test_step());
    CHECK(!ecs_api->entity_read(world, entities[0], scene_api->bounds_component()));
}

BODY(bounding)

TEST_CHILD(bounds_meshes) {
    test_register_headless();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_bounding);
}

TEST(an_entity_whose_mesh_is_ready_has_its_bounds_under_its_world_transform_following_it_as_it_moves) {
    struct test_child child;
    SPAWN(bounds_meshes, &child);
    check_child(&child);
}

// ---- a sprite's bounds, as it moves and changes

static void check_bounds(cog_entity entity, float x, float y, float w, float h) {
    const cog_bounds *bounds = ecs_api->entity_read(scene_world, entity, scene_api->bounds_component());
    CHECK(bounds);
    CHECK_EQ_FLOAT(x - w / 2, bounds->box.min.x, 1e-4f);
    CHECK_EQ_FLOAT(x + w / 2, bounds->box.max.x, 1e-4f);
    CHECK_EQ_FLOAT(y - h / 2, bounds->box.min.y, 1e-4f);
    CHECK_EQ_FLOAT(y + h / 2, bounds->box.max.y, 1e-4f);
}

static cog_sprite *sprite_written(cog_entity entity) {
    return ecs_api->entity_write(scene_world, entity, scene_api->sprite_component());
}

static void bounding_sprites(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_world world = scene_world;
    const cog_sprite sprite = {gfx_api->sprite_get("cog:sprites/white"), {10, 10}, {255, 255, 255, 255}};
    const cog_transform origin = at(0, 0, 0);
    const cog_node root = {};
    const cog_component components[] = {scene_api->transform_component(), scene_api->sprite_component(),
                                        scene_api->node_component()};
    const void *values[] = {&origin, &sprite, &root};
    // Two outside the tree, sharing a chunk, and a node with a child, in another.
    cog_entity outside = make_entity(components, values, 2), neighbour = make_entity(components, values, 2);
    cog_entity parent = make_entity(components, values, 3);
    const cog_node below = {.parent = parent};
    cog_entity child = make_entity(components, (const void *[]){&origin, &sprite, &below}, 3);
    while (!ecs_api->entity_read(world, child, scene_api->bounds_component())) CHECK(platform_api->test_step());
    const cog_term term = {scene_api->bounds_component(), COG_TERM_READONLY | COG_TERM_CHANGED};
    cog_query changed = ecs_api->query_create(world, &term, 1);
    uint32_t count;
    ecs_api->query_chunks(changed, &count);

    // A colour alone changes no bounds.
    sprite_written(outside)->color.a = 100;
    sprite_written(child)->color.a = 100;
    CHECK(platform_api->test_step());
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);

    // A size alone does, in the tree and outside it.
    sprite_written(outside)->size = (cog_vec2){20, 30};
    sprite_written(child)->size = (cog_vec2){40, 50};
    CHECK(platform_api->test_step());
    check_bounds(outside, 0, 0, 20, 30);
    check_bounds(neighbour, 0, 0, 10, 10);
    check_bounds(parent, 0, 0, 10, 10);
    check_bounds(child, 0, 0, 40, 50);

    // And a move with a size, a child's following its parent's move.
    ((cog_transform *)ecs_api->entity_write(world, outside, scene_api->transform_component()))->position.x = 100;
    sprite_written(outside)->size = (cog_vec2){60, 70};
    sprite_written(neighbour)->size = (cog_vec2){4, 4};
    ((cog_transform *)ecs_api->entity_write(world, parent, scene_api->transform_component()))->position.y = 50;
    sprite_written(child)->size = (cog_vec2){80, 90};
    CHECK(platform_api->test_step());
    check_bounds(outside, 100, 0, 60, 70);
    check_bounds(neighbour, 0, 0, 4, 4);
    check_bounds(parent, 0, 50, 10, 10);
    check_bounds(child, 0, 50, 80, 90);

    // Then a size again, once nothing moves.
    sprite_written(outside)->size = (cog_vec2){6, 8};
    CHECK(platform_api->test_step());
    check_bounds(outside, 100, 0, 6, 8);
}

BODY(bounding_sprites)

TEST_CHILD(bounds_sprites) {
    test_register_headless();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_bounding_sprites);
}

TEST(a_sprites_bounds_follow_its_size_and_its_move_in_one_update_in_the_tree_and_outside_it_and_not_its_colour) {
    struct test_child child;
    SPAWN(bounds_sprites, &child);
    check_child(&child);
}

// ---- a new sprite's or text's row, moved once

static uint32_t count_tables(void) {
    return ecs_world_get(scene_world, "test")->table_count;
}

// Makes *entity showing value, which is ready, as its component, with own as its material but for {0}, and updates the
// scene once: the tables that made, those its row passed through but for any there before.
static void check_shown(cog_component component, const void *value, cog_material own, uint32_t tables_made,
                        cog_entity *entity) {
    const cog_transform origin = at(0, 0, 0);
    *entity = make_entity(
        (const cog_component[]){scene_api->transform_component(), component, scene_api->material_component()},
        (const void *const[]){&origin, value, &own}, own.id ? 3 : 2);
    uint32_t before = count_tables();
    scene_api->update(scene);
    CHECK(ecs_api->entity_read(scene_world, *entity, scene_api->bounds_component()));
    CHECK_EQ_UINT(tables_made, count_tables() - before);
}

// Shows value twice, the second time with a material of the entity's own, which leads to the same table.
static void check_moved_once(cog_component component, const void *value, cog_component data) {
    cog_entity entity, owner;
    check_shown(component, value, (cog_material){}, 1, &entity);
    CHECK(mesh_of(scene_world, entity).id && material_of(scene_world, entity).id);
    CHECK(ecs_api->entity_read(scene_world, entity, data));
    cog_material own = scene_api->material_get("cog:materials/default");
    CHECK(own.id && own.id != material_of(scene_world, entity).id);
    check_shown(component, value, own, 0, &owner);
    CHECK_EQ_UINT(own.id, material_of(scene_world, owner).id);
    CHECK_EQ_UINT(mesh_of(scene_world, entity).id, mesh_of(scene_world, owner).id);
}

// Whether text is laid out with all its glyphs there, so an update gives an entity showing it its mesh at once.
static bool is_whole(cog_gfx_text text) {
    bool settled;
    const cog_gfx_text_layout *layout = gfx_api->text_hold_layout(text, "test", &settled);
    bool whole = layout && !gfx_api->text_layout_pending(layout);
    gfx_api->text_layout_drop(layout);
    return whole;
}

static void moving_once(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    CHECK(platform_api->test_step());
    const cog_color white = {255, 255, 255, 255};
    const cog_sprite sprite = {gfx_api->sprite_get("cog:sprites/white"), {10, 10}, white};
    check_moved_once(scene_api->sprite_component(), &sprite, scene_api->sprite_data_component());
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_text text = {.text = gfx_api->text_create(core_api->new_resource_id(), font, "Hello",
                                                        &(cog_gfx_text_style){.size = 32}),
                           .color = white};
    while (!is_whole(text.text)) CHECK(platform_api->test_step());
    check_moved_once(scene_api->text_component(), &text, scene_api->text_data_component());
}

BODY(moving_once)

TEST_CHILD(moves_once) {
    test_register_headless();
    test_get_apis();
    platform_api->on_render(draw_scene, nullptr);
    run_offscreen(body_moving_once);
}

TEST(a_new_sprites_or_texts_row_moves_once_for_all_an_update_adds_and_a_material_of_its_own_stays) {
    struct test_child child;
    SPAWN(moves_once, &child);
    check_child(&child);
}
