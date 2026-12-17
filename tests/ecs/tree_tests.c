// The tree: nodes made or given cog_node by commands going last under the parent their value names, the node
// functions moving them at once, both walks of the forest, and the two destroys.

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "ecs/ecs.h"

#include <stdio.h>

static bool same(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// Submits buffer and drains it; the number of commands dropped.
static uint32_t drain(cog_world world, cog_command_buffer buffer) {
    cog_world_submit(world, buffer);
    return cog_world_drain_buffers(world);
}

// count nodes under parent, each made with it as its value's parent, in one command, drained.
static void create_nodes(cog_world world, cog_entity parent, uint32_t count, cog_entity *nodes) {
    cog_node values[8];
    for (uint32_t i = 0; i < count; i++) values[i] = (cog_node){.parent = parent};
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, count, (cog_component[]){COG_NODE}, (const void *const[]){values}, 1,
                                       nodes);
    CHECK_EQ_UINT(0, drain(world, buffer));
}

static cog_entity create_node(cog_world world, cog_entity parent) {
    cog_entity node;
    create_nodes(world, parent, 1, &node);
    return node;
}

// Whether parent's children, or the roots for {0}, are expected's, in order, walked forwards from the first and
// backwards from the last, each naming parent.
static bool children_are(cog_world world, cog_entity parent, const cog_entity *expected, uint32_t count) {
    cog_entity at = parent.index ? cog_node_get_first_child(world, parent) : cog_world_first_root(world);
    for (uint32_t i = 0; i < count; i++, at = cog_node_get_next_sibling(world, at)) {
        if (!same(at, expected[i]) || !same(cog_node_get_parent(world, at), parent)) return false;
    }
    if (at.index) return false;
    at = parent.index ? cog_node_get_last_child(world, parent) : cog_world_last_root(world);
    for (uint32_t i = count; i-- > 0; at = cog_node_get_prev_sibling(world, at)) {
        if (!same(at, expected[i])) return false;
    }
    return at.index == 0;
}

#define CHILDREN_ARE(world, parent, ...)                                                                              \
    CHECK(children_are((world), (parent), (cog_entity[]){__VA_ARGS__},                                                \
                       sizeof (cog_entity[]){__VA_ARGS__} / sizeof(cog_entity)))

static const cog_entity none = {0};

TEST(a_three_level_tree_made_by_commands_walks_in_creation_order_both_ways) {
    cog_world world = cog_world_create();
    cog_entity roots[2], children[3], grandchildren[2];
    create_nodes(world, none, 2, roots);
    create_nodes(world, roots[0], 3, children);
    create_nodes(world, children[1], 2, grandchildren);
    cog_entity late = create_node(world, roots[0]);

    CHILDREN_ARE(world, none, roots[0], roots[1]);
    CHILDREN_ARE(world, roots[0], children[0], children[1], children[2], late);
    CHILDREN_ARE(world, children[1], grandchildren[0], grandchildren[1]);
    CHECK(children_are(world, roots[1], nullptr, 0));
    CHECK(children_are(world, grandchildren[0], nullptr, 0));
    cog_world_destroy(world);
}

TEST(a_tree_recorded_in_one_buffer_names_parents_by_the_ids_handed_back) {
    cog_world world = cog_world_create();
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_entity root, children[2], grandchild;
    cog_command_buffer_create_entities(buffer, 1, (cog_component[]){COG_NODE},
                                       (const void *const[]){&(cog_node){}}, 1, &root);
    cog_node child_values[2] = {{.parent = root}, {.parent = root}};
    cog_command_buffer_create_entities(buffer, 2, (cog_component[]){COG_NODE},
                                       (const void *const[]){child_values}, 1, children);
    cog_command_buffer_create_entities(buffer, 1, (cog_component[]){COG_NODE},
                                       (const void *const[]){&(cog_node){.parent = children[1]}}, 1, &grandchild);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, none, root);
    CHILDREN_ARE(world, root, children[0], children[1]);
    CHILDREN_ARE(world, children[1], grandchild);
    cog_world_destroy(world);
}

TEST(a_node_given_cog_node_by_a_command_goes_last_under_its_parent) {
    cog_world world = cog_world_create();
    cog_entity parent = create_node(world, none);
    cog_entity first = create_node(world, parent);
    cog_entity plain;
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(!cog_node_get_parent(world, plain).index);

    // Links in the value given are cog's and ignored; only the parent counts.
    cog_node value = {.parent = parent, .first_child = first, .next_sibling = first};
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_add(buffer, &plain, 1, COG_NODE, &value);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, parent, first, plain);
    CHECK(children_are(world, plain, nullptr, 0));
    cog_world_destroy(world);
}

TEST(setting_cog_node_by_a_command_moves_the_node_last_under_its_value_parent) {
    cog_world world = cog_world_create();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    cog_entity children[2];
    create_nodes(world, parents[0], 2, children);
    cog_entity other = create_node(world, parents[1]);

    cog_node value = {.parent = parents[1]};
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_set(buffer, &children[0], 1, COG_NODE, &value);
    cog_command_buffer_set_or_add(buffer, &children[1], 1, COG_NODE, &(cog_node){.parent = none});
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, parents[1], other, children[0]);
    CHILDREN_ARE(world, none, parents[0], parents[1], children[1]);
    CHECK(children_are(world, parents[0], nullptr, 0));
    cog_world_destroy(world);
}

TEST(removing_cog_node_takes_the_node_out_and_its_children_become_roots) {
    cog_world world = cog_world_create();
    cog_entity root = create_node(world, none);
    cog_entity middle = create_node(world, root);
    cog_entity children[2];
    create_nodes(world, middle, 2, children);
    cog_entity grandchild = create_node(world, children[0]);

    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_remove(buffer, &middle, 1, COG_NODE);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(cog_entity_is_alive(world, middle));
    CHECK(!cog_node_get_parent(world, middle).index);
    CHILDREN_ARE(world, none, root, children[0], children[1]);
    CHECK(children_are(world, root, nullptr, 0));
    CHILDREN_ARE(world, children[0], grandchild);
    cog_world_destroy(world);
}

TEST(set_parent_after_puts_a_node_first_or_after_a_sibling_and_roots_alike) {
    cog_world world = cog_world_create();
    cog_entity parent = create_node(world, none);
    cog_entity children[3];
    create_nodes(world, parent, 3, children);

    cog_node_set_parent_after(world, children[2], parent, none);
    CHILDREN_ARE(world, parent, children[2], children[0], children[1]);
    cog_node_set_parent_after(world, children[2], parent, children[0]);
    CHILDREN_ARE(world, parent, children[0], children[2], children[1]);
    cog_node_set_parent_after(world, children[0], parent, children[1]);
    CHILDREN_ARE(world, parent, children[2], children[1], children[0]);
    cog_node_set_parent_after(world, children[1], parent, children[1]); // after itself: where it is
    CHILDREN_ARE(world, parent, children[2], children[1], children[0]);
    cog_node_set_parent(world, children[2], parent);
    CHILDREN_ARE(world, parent, children[1], children[0], children[2]);

    cog_entity roots[2];
    create_nodes(world, none, 2, roots);
    CHILDREN_ARE(world, none, parent, roots[0], roots[1]);
    cog_node_set_parent_after(world, roots[1], none, none);
    CHILDREN_ARE(world, none, roots[1], parent, roots[0]);
    cog_node_set_parent_after(world, roots[1], none, parent);
    CHILDREN_ARE(world, none, parent, roots[1], roots[0]);
    cog_node_set_parent(world, parent, none);
    CHILDREN_ARE(world, none, roots[1], roots[0], parent);
    cog_world_destroy(world);
}

TEST(set_parent_moves_a_node_with_its_subtree_between_parents_and_roots) {
    cog_world world = cog_world_create();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    cog_entity child = create_node(world, parents[0]);
    cog_entity grandchild = create_node(world, child);

    cog_node_set_parent(world, child, parents[1]);
    CHECK(children_are(world, parents[0], nullptr, 0));
    CHILDREN_ARE(world, parents[1], child);
    CHILDREN_ARE(world, child, grandchild);
    cog_node_set_parent(world, child, none);
    CHILDREN_ARE(world, none, parents[0], parents[1], child);
    cog_node_set_parent_after(world, child, parents[0], none);
    CHILDREN_ARE(world, parents[0], child);
    CHILDREN_ARE(world, none, parents[0], parents[1]);
    cog_world_destroy(world);
}

TEST(parenting_a_node_under_itself_or_its_descendant_does_nothing_and_logs) {
    cog_world world = cog_world_create();
    cog_entity root = create_node(world, none);
    cog_entity child = create_node(world, root);
    cog_entity grandchild = create_node(world, child);

    char expected[128];
    snprintf(expected, sizeof expected, "cog_node_set_parent: parent %u is node %u or below it", grandchild.index,
             root.index);
    EXPECT_ERROR(expected);
    cog_node_set_parent(world, root, grandchild);
    char itself[128];
    snprintf(itself, sizeof itself, "cog_node_set_parent_after: parent %u is node %u or below it", child.index,
             child.index);
    EXPECT_ERROR(itself);
    cog_node_set_parent_after(world, child, child, none);

    CHILDREN_ARE(world, none, root);
    CHILDREN_ARE(world, root, child);
    CHILDREN_ARE(world, child, grandchild);
    cog_world_destroy(world);
}

TEST(a_non_node_or_an_after_not_the_parents_child_does_nothing_and_logs) {
    cog_world world = cog_world_create();
    cog_entity parents[2];
    create_nodes(world, none, 2, parents);
    cog_entity child = create_node(world, parents[0]);
    cog_entity stranger = create_node(world, parents[1]);
    cog_entity plain;
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    CHECK_EQ_UINT(0, drain(world, buffer));

    char not_node[128], not_parent[128], not_child[128];
    snprintf(not_node, sizeof not_node, "cog_node_set_parent: entity %u is no node", plain.index);
    snprintf(not_parent, sizeof not_parent, "cog_node_set_parent_after: parent %u of node %u is no node", plain.index,
             child.index);
    snprintf(not_child, sizeof not_child, "cog_node_set_parent_after: entity %u is no child of %u", stranger.index,
             parents[0].index);
    EXPECT_ERROR(not_node);
    EXPECT_ERROR(not_parent);
    EXPECT_ERROR(not_child);
    cog_node_set_parent(world, plain, parents[0]);
    cog_node_set_parent_after(world, child, plain, none);
    cog_node_set_parent_after(world, child, parents[0], stranger);

    CHILDREN_ARE(world, none, parents[0], parents[1]);
    CHILDREN_ARE(world, parents[0], child);
    CHILDREN_ARE(world, parents[1], stranger);
    CHECK(!cog_node_get_first_child(world, plain).index);
    cog_world_destroy(world);
}

TEST(a_command_naming_a_parent_that_is_no_node_makes_a_root_and_logs) {
    cog_world world = cog_world_create();
    cog_entity root = create_node(world, none);
    cog_entity plain;
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    CHECK_EQ_UINT(0, drain(world, buffer));

    cog_entity orphan;
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, (cog_component[]){COG_NODE},
                                       (const void *const[]){&(cog_node){.parent = plain}}, 1, &orphan);
    char expected[128];
    snprintf(expected, sizeof expected, "cog_world_drain_buffers: parent %u of node %u is no node", plain.index,
             orphan.index);
    EXPECT_ERROR(expected);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, none, root, orphan);
    cog_world_destroy(world);
}

TEST(destroying_a_parent_entity_makes_its_children_roots_in_order) {
    cog_world world = cog_world_create();
    cog_entity roots[2];
    create_nodes(world, none, 2, roots);
    cog_entity children[3];
    create_nodes(world, roots[0], 3, children);
    cog_entity grandchild = create_node(world, children[1]);

    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_entities(buffer, &roots[0], 1);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHECK(!cog_entity_is_alive(world, roots[0]));
    CHILDREN_ARE(world, none, roots[1], children[0], children[1], children[2]);
    CHILDREN_ARE(world, children[1], grandchild);

    // A child in the middle leaves its siblings linked around it.
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_entities(buffer, &children[1], 1);
    CHECK_EQ_UINT(0, drain(world, buffer));
    CHILDREN_ARE(world, none, roots[1], children[0], children[2], grandchild);
    cog_world_destroy(world);
}

TEST(destroying_a_node_destroys_its_subtree_and_leaves_the_rest) {
    cog_world world = cog_world_create();
    cog_entity roots[3];
    create_nodes(world, none, 3, roots);
    cog_entity children[3];
    create_nodes(world, roots[1], 3, children);
    cog_entity grandchildren[2];
    create_nodes(world, children[0], 2, grandchildren);
    cog_entity deep = create_node(world, grandchildren[1]);
    cog_entity kept = create_node(world, roots[2]);

    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_nodes(buffer, &roots[1], 1);
    CHECK_EQ_UINT(0, drain(world, buffer));
    cog_entity gone[] = {roots[1], children[0], children[1], children[2], grandchildren[0], grandchildren[1], deep};
    for (uint32_t i = 0; i < sizeof gone / sizeof *gone; i++) CHECK(!cog_entity_is_alive(world, gone[i]));
    CHILDREN_ARE(world, none, roots[0], roots[2]);
    CHILDREN_ARE(world, roots[2], kept);

    // A subtree's node named again is dropped, as no longer alive; an entity outside the tree goes alone.
    cog_entity plain;
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_create_entities(buffer, 1, nullptr, nullptr, 0, &plain);
    CHECK_EQ_UINT(0, drain(world, buffer));
    buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_nodes(buffer, (cog_entity[]){roots[2], kept, plain}, 3);
    CHECK_EQ_UINT(1, drain(world, buffer));
    CHECK(!cog_entity_is_alive(world, plain));
    CHILDREN_ARE(world, none, roots[0]);
    cog_world_destroy(world);
}

TEST(the_tree_of_a_stale_world_or_entity_reads_none) {
    cog_world world = cog_world_create();
    CHECK(!cog_world_first_root(world).index);
    CHECK(!cog_world_last_root(world).index);
    CHECK(!cog_node_get_parent(world, (cog_entity){1, 1}).index);
    CHECK(!cog_world_first_root((cog_world){}).index);
    cog_world_destroy(world);
}
