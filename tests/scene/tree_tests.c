// The tree, which the scene over a world keeps: nodes made or given cog_node by buffers linked at the next settle in
// the order the buffers placed them, nodes leaving through REMOVED, the node functions moving them at once and stamping
// cog_node, both walks of the forest, destroying a subtree through a buffer, and the node functions on a world with no
// scene.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

static cog_component tag_component, score_component;

static void register_components(void) {
    if (tag_component) return;
    tag_component = ecs_api->component_register("tree_tag", 0);
    score_component = ecs_api->component_register("tree_score", sizeof(uint32_t));
}

// The scene over the world create_world made, which holds its tree.
static cog_scene scene;

static cog_world create_world(void) {
    cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    return world;
}

// Destroys world's scene, then world, as a game does.
static void destroy_world(cog_world world) {
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

static const cog_entity none = {0};

// Submits buffer and drains it; the number of commands dropped.
static uint32_t drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    return ecs_api->world_drain_buffers(world);
}

// Records count nodes under parent, each with it as its value's parent and with extra, when not 0, beside cog_node.
static void record_nodes(cog_command_buffer buffer, cog_entity parent, uint32_t count, cog_component extra,
                         cog_entity *nodes) {
    cog_node values[8];
    for (uint32_t i = 0; i < count; i++) values[i] = (cog_node){.parent = parent};
    ecs_api->command_buffer_create_entities(buffer, count, (cog_component[]){scene_api->node_component(), extra},
                                            (const void *const[]){values, nullptr}, extra ? 2 : 1, nodes);
}

// count nodes under parent, made in one command and drained.
static void create_nodes(cog_world world, cog_entity parent, uint32_t count, cog_entity *nodes) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, parent, count, 0, nodes);
    CHECK_EQ_UINT(0, drain(world, buffer));
}

static cog_entity create_node(cog_world world, cog_entity parent) {
    cog_entity node;
    create_nodes(world, parent, 1, &node);
    return node;
}

static cog_entity create_plain(cog_world world) {
    cog_entity plain;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    drain(world, buffer);
    return plain;
}

// Whether parent's children, or the roots for {0}, are expected's, in order, walked forwards from the first and
// backwards from the last, each naming parent.
static bool children_are(cog_world world, cog_entity parent, const cog_entity *expected, uint32_t count) {
    cog_entity at = parent.index ? scene_api->node_get_first_child(world, parent) : scene_api->world_first_root(world);
    for (uint32_t i = 0; i < count; i++, at = scene_api->node_get_next_sibling(world, at)) {
        if (!same(at, expected[i]) || !same(scene_api->node_get_parent(world, at), parent)) return false;
    }
    if (at.index) return false;
    at = parent.index ? scene_api->node_get_last_child(world, parent) : scene_api->world_last_root(world);
    for (uint32_t i = count; i-- > 0; at = scene_api->node_get_prev_sibling(world, at)) {
        if (!same(at, expected[i])) return false;
    }
    return at.index == 0;
}

#define CHILDREN_ARE(world, parent, ...)                                                                              \
    CHECK(children_are((world), (parent), (cog_entity[]){__VA_ARGS__},                                                \
                       sizeof (cog_entity[]){__VA_ARGS__} / sizeof(cog_entity)))
#define NO_CHILDREN(world, parent) CHECK(children_are((world), (parent), nullptr, 0))

// ---- joining

TEST(a_three_level_tree_made_by_commands_walks_in_recording_order_whatever_the_component_sets) {
    register_components();
    cog_world world = create_world();
    // One buffer, each node naming its parent by the id an earlier creation handed back, siblings in tables of their
    // own, so the order can come from the recording alone.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity roots[2], first[2], second, third, grandchildren[2], late;
    record_nodes(buffer, none, 1, tag_component, &roots[0]);
    record_nodes(buffer, none, 1, 0, &roots[1]);
    record_nodes(buffer, roots[0], 2, score_component, first);
    record_nodes(buffer, roots[0], 1, 0, &second);
    record_nodes(buffer, roots[0], 1, tag_component, &third);
    record_nodes(buffer, first[1], 2, 0, grandchildren);
    CHECK_EQ_UINT(0, drain(world, buffer));
    late = create_node(world, roots[0]);

    CHILDREN_ARE(world, none, roots[0], roots[1]);
    CHILDREN_ARE(world, roots[0], first[0], first[1], second, third, late);
    CHILDREN_ARE(world, first[1], grandchildren[0], grandchildren[1]);
    NO_CHILDREN(world, roots[1]);
    NO_CHILDREN(world, grandchildren[0]);
    destroy_world(world);
}

TEST(a_prefab_s_copies_walk_as_it_was_recorded_under_their_parents_or_as_roots) {
    register_components();
    cog_world world = create_world();
    // Indices freed come again last first, so the order cannot come from them.
    cog_entity parent = create_node(world, none), freed[8];
    create_nodes(world, none, 8, freed);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, freed, 8);
    CHECK_EQ_UINT(0, drain(world, buffer));

    // Siblings in sets of components of their own, one of them the root's, and a child below the first.
    buffer = ecs_api->prefab_get_command_buffer();
    cog_entity top, first, others[3];
    record_nodes(buffer, none, 1, score_component, &top);
    record_nodes(buffer, top, 1, tag_component, &first);
    record_nodes(buffer, top, 1, score_component, &others[0]);
    record_nodes(buffer, top, 1, 0, &others[1]);
    record_nodes(buffer, first, 1, score_component, &others[2]);
    cog_prefab prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, top);
    CHECK(prefab.id);

    cog_entity roots[3];
    cog_component given = scene_api->node_component();
    cog_node nodes[2] = {{.parent = parent}, {.parent = parent}};
    buffer = ecs_api->world_get_command_buffer(world);
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 2, .components = &given, .values = (const void *const[]){nodes}, .component_count = 1,
        .roots = roots}));
    CHECK(ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = 1, .roots = &roots[2]}));
    CHECK_EQ_UINT(0, drain(world, buffer));

    CHILDREN_ARE(world, none, parent, roots[2]);
    CHILDREN_ARE(world, parent, roots[0], roots[1]);
    for (uint32_t i = 0; i < 3; i++) {
        // Told apart by what each carries: a tag, a score, neither.
        cog_entity tagged = scene_api->node_get_first_child(world, roots[i]);
        cog_entity scored = scene_api->node_get_next_sibling(world, tagged);
        cog_entity plain = scene_api->node_get_next_sibling(world, scored);
        CHECK(ecs_api->entity_read(world, tagged, tag_component));
        CHECK(ecs_api->entity_read(world, scored, score_component));
        CHECK(plain.index && !ecs_api->entity_read(world, plain, score_component));
        CHILDREN_ARE(world, roots[i], tagged, scored, plain);
        CHECK(ecs_api->entity_read(world, scene_api->node_get_first_child(world, tagged), score_component));
        NO_CHILDREN(world, scored);
        NO_CHILDREN(world, plain);
    }
    ecs_api->prefab_destroy(prefab);
    destroy_world(world);
}

TEST(a_node_given_cog_node_by_a_command_goes_last_under_its_parent_its_links_ignored) {
    register_components();
    cog_world world = create_world();
    cog_entity parent = create_node(world, none);
    cog_entity first = create_node(world, parent);
    cog_entity plains[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &plains[0]);
    ecs_api->command_buffer_create_entities(buffer, 1, &tag_component, nullptr, 1, &plains[1]);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(!scene_api->node_get_parent(world, plains[0]).index);

    // Added in the order 1, 0, but linked by their generations, 0 first. Links in a value are the settle's to write.
    buffer = ecs_api->world_get_command_buffer(world);
    cog_node value = {.parent = parent, .first_child = first, .next_sibling = first, .prev_sibling = parent};
    ecs_api->command_buffer_add(buffer, &plains[1], 1, scene_api->node_component(), &value);
    ecs_api->command_buffer_add(buffer, &plains[0], 1, scene_api->node_component(), &value);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, parent, first, plains[0], plains[1]);
    NO_CHILDREN(world, plains[0]);

    // A linked node moved to another table stays where it is.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &first, 1, score_component, nullptr);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, parent, first, plains[0], plains[1]);
    destroy_world(world);
}

TEST(an_entity_given_cog_node_by_an_add_beside_new_nodes_is_linked_by_its_older_generation) {
    register_components();
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity old;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &old);
    CHECK_EQ_UINT(0, drain(world, buffer));

    cog_entity before, after;
    buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, root, 1, 0, &before);
    ecs_api->command_buffer_add(buffer, &old, 1, scene_api->node_component(), &(cog_node){.parent = root});
    record_nodes(buffer, root, 1, tag_component, &after);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, root, old, before, after);

    scene_api->node_set_parent_after(world, old, root, before);
    CHILDREN_ARE(world, root, before, old, after);
    destroy_world(world);
}

TEST(entities_given_cog_node_in_no_order_are_linked_by_their_generations) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity plains[7];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 7, nullptr, nullptr, 0, plains);
    static const uint32_t order[7] = {3, 6, 1, 5, 0, 4, 2};
    for (uint32_t i = 0; i < 7; i++)
        ecs_api->command_buffer_add(buffer, &plains[order[i]], 1, scene_api->node_component(),
                                    &(cog_node){.parent = root});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(children_are(world, root, plains, 7));
    destroy_world(world);
}

TEST(a_drain_touching_no_node_table_makes_the_settle_link_nothing) {
    register_components();
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity child = create_node(world, root);
    scene_api->world_first_root(world); // settled
    cog_query changed =
        ecs_api->query_create(world, &(cog_term){scene_api->node_component(), COG_TERM_CHANGED | COG_TERM_READONLY}, 1);
    uint32_t count;
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(1, count);

    cog_entity plain;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, &score_component, nullptr, 1, &plain);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, none, root);
    CHILDREN_ARE(world, root, child);
    ecs_api->query_chunks(changed, &count); // nothing the settles stamped
    CHECK_EQ_UINT(0, count);
    ecs_api->query_destroy(changed);
    destroy_world(world);
}

TEST(a_command_naming_a_parent_that_is_no_node_makes_a_root_at_the_settle_and_logs) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity plain = create_plain(world);
    cog_entity orphan;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->node_component()},
                                            (const void *const[]){&(cog_node){.parent = plain}}, 1, &orphan);
    CHECK_EQ_UINT(0, drain(world, buffer));
    char expected[128];
    snprintf(expected, sizeof expected, "node %u: its parent %u is no node, so it is made a root", orphan.index,
             plain.index);
    EXPECT_ERROR(expected);
    CHILDREN_ARE(world, none, root, orphan);
    destroy_world(world);
}

// ---- moving

TEST(set_parent_after_puts_a_node_first_or_after_a_sibling_and_roots_alike) {
    cog_world world = create_world();
    cog_entity parent = create_node(world, none);
    cog_entity children[3];
    create_nodes(world, parent, 3, children);

    scene_api->node_set_parent_after(world, children[2], parent, none);
    CHILDREN_ARE(world, parent, children[2], children[0], children[1]);
    scene_api->node_set_parent_after(world, children[2], parent, children[0]);
    CHILDREN_ARE(world, parent, children[0], children[2], children[1]);
    scene_api->node_set_parent_after(world, children[0], parent, children[1]);
    CHILDREN_ARE(world, parent, children[2], children[1], children[0]);
    scene_api->node_set_parent_after(world, children[1], parent, children[1]); // after itself: where it is
    CHILDREN_ARE(world, parent, children[2], children[1], children[0]);
    scene_api->node_set_parent(world, children[2], parent);
    CHILDREN_ARE(world, parent, children[1], children[0], children[2]);

    cog_entity roots[2];
    create_nodes(world, none, 2, roots);
    CHILDREN_ARE(world, none, parent, roots[0], roots[1]);
    scene_api->node_set_parent_after(world, roots[1], none, none);
    CHILDREN_ARE(world, none, roots[1], parent, roots[0]);
    scene_api->node_set_parent_after(world, roots[1], none, parent);
    CHILDREN_ARE(world, none, parent, roots[1], roots[0]);
    scene_api->node_set_parent(world, parent, none);
    CHILDREN_ARE(world, none, roots[1], roots[0], parent);
    destroy_world(world);
}

TEST(set_parent_moves_a_node_with_its_subtree_between_parents_and_roots) {
    cog_world world = create_world();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    cog_entity child = create_node(world, parents[0]);
    cog_entity grandchild = create_node(world, child);

    scene_api->node_set_parent(world, child, parents[1]);
    NO_CHILDREN(world, parents[0]);
    CHILDREN_ARE(world, parents[1], child);
    CHILDREN_ARE(world, child, grandchild);
    scene_api->node_set_parent(world, child, none);
    CHILDREN_ARE(world, none, parents[0], parents[1], child);
    scene_api->node_set_parent_after(world, child, parents[0], none);
    CHILDREN_ARE(world, parents[0], child);
    CHILDREN_ARE(world, none, parents[0], parents[1]);
    destroy_world(world);
}

TEST(parenting_a_node_under_itself_or_its_descendant_does_nothing_and_logs) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity child = create_node(world, root);
    cog_entity grandchild = create_node(world, child);

    char below[128], itself[128];
    snprintf(below, sizeof below, "scene_api->node_set_parent: parent %u of node %u is the node or below it",
             grandchild.index, root.index);
    snprintf(itself, sizeof itself, "scene_api->node_set_parent_after: parent %u of node %u is the node or below it",
             child.index, child.index);
    EXPECT_ERROR(below);
    EXPECT_ERROR(itself);
    scene_api->node_set_parent(world, root, grandchild);
    scene_api->node_set_parent_after(world, child, child, none);

    CHILDREN_ARE(world, none, root);
    CHILDREN_ARE(world, root, child);
    CHILDREN_ARE(world, child, grandchild);
    destroy_world(world);
}

TEST(a_non_node_or_an_after_not_the_parents_child_does_nothing_and_logs) {
    cog_world world = create_world();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    cog_entity child = create_node(world, parents[0]);
    cog_entity stranger = create_node(world, parents[1]);
    cog_entity plain = create_plain(world);

    char not_node[128], not_parent[128], not_child[128], not_subtree[128];
    snprintf(not_node, sizeof not_node, "scene_api->node_set_parent: entity %u is no node", plain.index);
    snprintf(not_parent, sizeof not_parent, "scene_api->node_set_parent_after: parent %u of node %u is no node", plain.index,
             child.index);
    snprintf(not_child, sizeof not_child, "scene_api->node_set_parent_after: entity %u is no child of %u", stranger.index,
             parents[0].index);
    snprintf(not_subtree, sizeof not_subtree, "scene_api->node_destroy_subtree: entity %u is no node", plain.index);
    EXPECT_ERROR(not_node);
    EXPECT_ERROR(not_parent);
    EXPECT_ERROR(not_child);
    EXPECT_ERROR(not_subtree);
    scene_api->node_set_parent(world, plain, parents[0]);
    scene_api->node_set_parent_after(world, child, plain, none);
    scene_api->node_set_parent_after(world, child, parents[0], stranger);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    scene_api->node_destroy_subtree(world, buffer, plain);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(ecs_api->entity_is_alive(world, plain));

    CHILDREN_ARE(world, none, parents[0], parents[1]);
    CHILDREN_ARE(world, parents[0], child);
    CHILDREN_ARE(world, parents[1], stranger);
    CHECK(!scene_api->node_get_first_child(world, plain).index);
    destroy_world(world);
}

TEST(a_reparent_stamps_cog_node_so_a_changed_query_sees_the_moved_nodes_chunk) {
    register_components();
    cog_world world = create_world();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    // The moved node sits in a table of its own, so its chunk is told apart.
    cog_entity moved;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, parents[0], 1, tag_component, &moved);
    CHECK_EQ_UINT(0, drain(world, buffer));
    void *moved_chunk = cog_world_record(ecs_api->world_head(world, "test"), moved)->chunk;
    scene_api->world_first_root(world); // settled, so the links the settle writes are stamped before the query's first call

    cog_query changed =
        ecs_api->query_create(world, &(cog_term){scene_api->node_component(), COG_TERM_CHANGED | COG_TERM_READONLY}, 1);
    uint32_t count;
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(2, count);
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);
    scene_api->node_set_parent(world, moved, parents[0]); // already last there: nothing changes
    ecs_api->query_chunks(changed, &count);
    CHECK_EQ_UINT(0, count);

    scene_api->node_set_parent(world, moved, parents[1]);
    cog_chunk *chunks = ecs_api->query_chunks(changed, &count);
    bool seen = false;
    for (uint32_t i = 0; i < count; i++) seen |= chunks[i].base == moved_chunk;
    CHECK(seen);
    ecs_api->query_destroy(changed);
    destroy_world(world);
}

// ---- leaving

TEST(destroying_a_parent_entity_makes_its_children_roots_in_order) {
    cog_world world = create_world();
    cog_entity roots[2];
    create_nodes(world, none, 2, roots);
    cog_entity children[4];
    create_nodes(world, roots[0], 4, children);
    cog_entity grandchild = create_node(world, children[1]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &roots[0], 1);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(!ecs_api->entity_is_alive(world, roots[0]));
    // A node function straight after the drain sees the tree settled.
    CHECK(!scene_api->node_get_parent(world, children[0]).index);
    CHILDREN_ARE(world, none, roots[1], children[0], children[1], children[2], children[3]);
    CHILDREN_ARE(world, children[1], grandchild);

    // Siblings side by side leaving at one drain leave their neighbours linked around them.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, (cog_entity[]){children[2], children[1]}, 2);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(same(scene_api->node_get_next_sibling(world, children[0]), children[3]));
    CHILDREN_ARE(world, none, roots[1], children[0], children[3], grandchild);
    destroy_world(world);
}

TEST(removing_cog_node_takes_the_node_out_and_its_children_become_roots) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity middle = create_node(world, root);
    cog_entity children[2];
    create_nodes(world, middle, 2, children);
    cog_entity grandchild = create_node(world, children[0]);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_remove(buffer, &middle, 1, scene_api->node_component());
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(ecs_api->entity_is_alive(world, middle));
    CHECK(!scene_api->node_get_parent(world, middle).index);
    CHILDREN_ARE(world, none, root, children[0], children[1]);
    NO_CHILDREN(world, root);
    CHILDREN_ARE(world, children[0], grandchild);

    // Given cog_node again, it joins as a new node.
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_add(buffer, &middle, 1, scene_api->node_component(), &(cog_node){.parent = root});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, root, middle);
    NO_CHILDREN(world, middle);
    destroy_world(world);
}

TEST(a_node_made_and_destroyed_between_settles_leaves_the_tree_as_it_was) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    cog_entity passing;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, root, 1, 0, &passing);
    CHECK_EQ_UINT(0, drain(world, buffer));
    buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &passing, 1);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, none, root);
    NO_CHILDREN(world, root);
    destroy_world(world);
}

TEST(a_node_made_stripped_of_cog_node_and_given_it_again_between_settles_is_linked) {
    cog_world world = create_world();
    cog_entity root = create_node(world, none);
    scene_api->world_first_root(world); // settled
    cog_entity child;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, root, 1, 0, &child);
    ecs_api->command_buffer_remove(buffer, &child, 1, scene_api->node_component());
    ecs_api->command_buffer_add(buffer, &child, 1, scene_api->node_component(), &(cog_node){.parent = root});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, root, child);
    destroy_world(world);
}

TEST(destroy_subtree_destroys_the_subtree_children_first_through_the_buffer_and_removed_queries_see_every_one) {
    cog_world world = create_world();
    cog_entity roots[3];
    create_nodes(world, none, 3, roots);
    cog_entity children[3];
    create_nodes(world, roots[1], 3, children);
    cog_entity grandchildren[2];
    create_nodes(world, children[0], 2, grandchildren);
    cog_entity deep = create_node(world, grandchildren[1]);
    cog_entity kept = create_node(world, roots[2]);
    cog_query removed = ecs_api->query_create(world, &(cog_term){scene_api->node_component(), COG_TERM_REMOVED}, 1);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    scene_api->node_destroy_subtree(world, buffer, roots[1]);
    // Recorded, not applied: the tree stands until the drain.
    CHILDREN_ARE(world, none, roots[0], roots[1], roots[2]);
    CHECK_EQ_UINT(0, drain(world, buffer));

    cog_entity gone[] = {grandchildren[0], deep, grandchildren[1], children[0], children[1], children[2], roots[1]};
    uint32_t gone_count = sizeof gone / sizeof *gone;
    for (uint32_t i = 0; i < gone_count; i++) CHECK(!ecs_api->entity_is_alive(world, gone[i]));
    CHILDREN_ARE(world, none, roots[0], roots[2]);
    CHILDREN_ARE(world, roots[2], kept);

    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(removed, &count);
    CHECK_EQ_UINT(1, count);
    if (count == 1) {
        CHECK_EQ_UINT(gone_count, chunks[0].count);
        const cog_entity *ids = (const cog_entity *)((char *)chunks[0].base + chunks[0].offsets[0]);
        for (uint32_t i = 0; i < gone_count && i < chunks[0].count; i++) CHECK(same(gone[i], ids[i]));
    }
    ecs_api->query_destroy(removed);
    destroy_world(world);
}

TEST(the_tree_of_a_stale_world_or_entity_reads_none) {
    cog_world world = create_world();
    CHECK(!scene_api->world_first_root(world).index);
    CHECK(!scene_api->world_last_root(world).index);
    CHECK(!scene_api->node_get_parent(world, (cog_entity){1, 1}).index);
    CHECK(!scene_api->world_first_root((cog_world){}).index);
    destroy_world(world);
}

TEST(the_node_functions_on_a_world_with_no_scene_do_nothing_and_log) {
    register_components();
    cog_world world = ecs_api->world_create();
    cog_entity nodes[2];
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_nodes(buffer, none, 1, 0, &nodes[0]);
    record_nodes(buffer, nodes[0], 1, 0, &nodes[1]);
    CHECK_EQ_UINT(0, drain(world, buffer));
    EXPECT_ERROR("scene_api->world_first_root: world");
    EXPECT_ERROR("scene_api->node_get_parent: world");
    EXPECT_ERROR("scene_api->node_set_parent: world");
    EXPECT_ERROR("scene_api->node_destroy_subtree: world");
    CHECK(!scene_api->world_first_root(world).index);
    CHECK(strstr(core_api->get_last_error(), "has no scene") != nullptr);
    CHECK(!scene_api->node_get_parent(world, nodes[1]).index);
    scene_api->node_set_parent(world, nodes[0], nodes[1]);
    buffer = ecs_api->world_get_command_buffer(world);
    scene_api->node_destroy_subtree(world, buffer, nodes[0]);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(ecs_api->entity_is_alive(world, nodes[0]));
    CHECK(ecs_api->entity_is_alive(world, nodes[1]));

    // A scene made after the nodes links them at its first settle.
    cog_scene late = scene_api->create(world);
    CHILDREN_ARE(world, none, nodes[0]);
    CHILDREN_ARE(world, nodes[0], nodes[1]);
    scene_api->destroy(late);
    ecs_api->world_destroy(world);
}
