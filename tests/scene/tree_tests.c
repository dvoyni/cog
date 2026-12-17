// The node tree: parents, children in creation order through moves and reused slots, subtrees destroyed with their
// records, refused moves, and each node's visibility, layers and user data (api.md, scene; architecture.md, Scene and
// Errors).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Checks that parent's children, walked through first children and next siblings, are expected's count nodes, in order.
static void check_children(cog_legacy_node parent, const cog_legacy_node *expected, int count) {
    cog_legacy_node child = cog_legacy_node_get_first_child(parent);
    for (int i = 0; i < count; i++) {
        CHECK_EQ_UINT(expected[i].id, child.id);
        CHECK_EQ_UINT(parent.id, cog_legacy_node_get_parent(child).id);
        child = cog_legacy_node_get_next_sibling(child);
    }
    CHECK_EQ_UINT(0, child.id);
}

#define CHILDREN(parent, ...)                                                                                          \
    check_children(parent, (cog_legacy_node[]){__VA_ARGS__}, sizeof (cog_legacy_node[]){__VA_ARGS__} / sizeof(cog_legacy_node))

TEST(walking_from_the_root_gives_creation_order_after_moves_and_slot_reuse) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    CHECK_EQ_UINT(0, cog_legacy_node_get_parent(root).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_first_child(root).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_next_sibling(root).id);
    cog_legacy_node a = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node b = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node c = cog_legacy_node_create(scene, root);
    cog_legacy_node x = cog_legacy_node_create(scene, a);
    CHILDREN(root, a, b, c);
    CHILDREN(a, x);
    cog_legacy_node_destroy(b);
    cog_legacy_node d = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT((uint32_t)b.id, (uint32_t)d.id); // d takes b's slot, below c's and x's
    CHILDREN(root, a, c, d);
    cog_legacy_node_set_parent(d, a);
    CHILDREN(a, x, d);
    cog_legacy_node_set_parent(c, a);
    CHILDREN(a, c, x, d);
    CHILDREN(root, a);
    cog_legacy_node_set_parent(c, (cog_legacy_node){});
    CHILDREN(root, a, c);
    CHILDREN(a, x, d);
    cog_legacy_node_set_parent(d, root);
    CHILDREN(root, a, c, d);
    cog_scene_destroy(scene);
}

TEST(set_parent_moves_a_node_with_its_subtree_and_keeps_its_local_transform) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    cog_legacy_node target = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node moved = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, moved);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, child);
    cog_legacy_node_set_transform(target, (cog_vec3){10, 0, 0}, cog_quat_identity(), (cog_vec3){1, 1, 1});
    cog_legacy_node_set_transform(moved, (cog_vec3){0, 5, 0}, cog_quat_identity(), (cog_vec3){1, 1, 1});
    cog_legacy_node_set_parent(moved, target);
    CHECK_EQ_UINT(target.id, cog_legacy_node_get_parent(moved).id);
    CHILDREN(root, target);
    CHILDREN(target, moved);
    CHILDREN(moved, child);
    CHILDREN(child, grandchild);
    cog_mat4 world = cog_legacy_node_get_world_transform(grandchild);
    CHECK_EQ_FLOAT(10, world.m[12], 1e-6);
    CHECK_EQ_FLOAT(5, world.m[13], 1e-6);
    cog_legacy_node_set_parent(moved, (cog_legacy_node){});
    CHECK_EQ_UINT(root.id, cog_legacy_node_get_parent(moved).id);
    CHILDREN(root, target, moved);
    CHILDREN(target);
    CHILDREN(moved, child);
    cog_legacy_node_set_parent(moved, root); // already there
    CHILDREN(root, target, moved);
    cog_scene_destroy(scene);
}

TEST(destroying_a_node_makes_its_subtree_stale_silently_and_its_parents_children_skip_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node before = cog_legacy_node_create(scene, parent);
    cog_legacy_node doomed = cog_legacy_node_create(scene, parent);
    cog_legacy_node after = cog_legacy_node_create(scene, parent);
    cog_legacy_node subtree[4] = {doomed, cog_legacy_node_create(scene, doomed)};
    subtree[2] = cog_legacy_node_create(scene, subtree[1]);
    subtree[3] = cog_legacy_node_create(scene, doomed);
    cog_legacy_node_destroy(doomed);
    for (int i = 0; i < 4; i++) CHECK(!cog_legacy_node_is_valid(subtree[i]));
    CHILDREN(parent, before, after);
    CHECK(cog_legacy_node_is_valid(before) && cog_legacy_node_is_valid(after));
    cog_legacy_node_destroy(before);
    CHILDREN(parent, after);
    cog_legacy_node_destroy(after);
    CHILDREN(parent);
    cog_scene_destroy(scene);
}

TEST(destroying_a_scene_makes_every_node_of_it_stale_silently) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node nodes[5] = {cog_scene_get_root(scene), cog_legacy_node_create(scene, (cog_legacy_node){})};
    nodes[2] = cog_legacy_node_create(scene, nodes[1]);
    nodes[3] = cog_legacy_node_create(scene, nodes[2]);
    nodes[4] = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_scene_destroy(scene);
    for (int i = 0; i < 5; i++) CHECK(!cog_legacy_node_is_valid(nodes[i]));
}

// Checks that every kind's table of scene holds count nodes, none of them a node that is no longer valid.
static void check_tables(cog_scene scene, uint32_t count) {
    for (cog_scene_kind kind = 0; kind < COG_SCENE_KIND_COUNT; kind++) {
        const cog_scene_table *table = cog_scene_get_table(scene, kind, "test");
        CHECK(table);
        CHECK_EQ_UINT(count, table->count);
        for (uint32_t i = 0; i < table->count; i++) {
            CHECK(cog_legacy_node_is_valid(table->nodes[i]));
            CHECK(cog_scene_node_carries(table->nodes[i], kind));
        }
    }
}

TEST(destroying_a_subtree_removes_every_record_its_nodes_carry_from_every_kinds_table) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node kept_before = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node doomed = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, doomed);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, child);
    cog_legacy_node kept_after = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node carriers[] = {kept_before, doomed, grandchild, kept_after};
    for (cog_scene_kind kind = 0; kind < COG_SCENE_KIND_COUNT; kind++)
        for (int i = 0; i < 4; i++) CHECK(cog_scene_attach(carriers[i], kind, "test"));
    check_tables(scene, 4);
    cog_legacy_node_destroy(doomed);
    check_tables(scene, 2);
    for (cog_scene_kind kind = 0; kind < COG_SCENE_KIND_COUNT; kind++) {
        CHECK(cog_scene_node_carries(kept_before, kind));
        CHECK(cog_scene_node_carries(kept_after, kind));
    }
    cog_scene_destroy(scene);
}

TEST(moving_the_root_or_a_node_under_its_own_subtree_or_another_scene_does_nothing_and_logs_it) {
    cog_scene scene = cog_scene_create(cog_world_create()), other = cog_scene_create(cog_world_create());
    cog_legacy_node root = cog_scene_get_root(scene);
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, node);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, child);
    cog_legacy_node elsewhere = cog_legacy_node_create(other, (cog_legacy_node){});

    EXPECT_ERROR("root, which cannot be moved");
    cog_legacy_node_set_parent(root, node);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_parent: node 0x"));
    CHECK(strstr(cog_get_last_error(), "root, which cannot be moved"));
    CHECK_EQ_UINT(0, cog_legacy_node_get_parent(root).id);

    EXPECT_ERROR("or under it");
    cog_legacy_node_set_parent(node, node);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_parent: parent 0x"));
    cog_legacy_node_set_parent(node, grandchild);
    CHECK(strstr(cog_get_last_error(), "or under it"));
    CHILDREN(root, node);
    CHILDREN(node, child);
    CHILDREN(child, grandchild);

    EXPECT_ERROR("is in another scene");
    cog_legacy_node_set_parent(node, elsewhere);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_set_parent: parent 0x"));
    CHECK(strstr(cog_get_last_error(), "is in another scene"));
    CHECK_EQ_UINT(root.id, cog_legacy_node_get_parent(node).id);
    CHILDREN(cog_scene_get_root(other), elsewhere);

    CHECK_EQ_UINT(0, cog_legacy_node_create(other, node).id);
    CHECK(strstr(cog_get_last_error(), "cog_legacy_node_create: parent 0x"));
    CHILDREN(cog_scene_get_root(other), elsewhere);
    cog_scene_destroy(scene);
    cog_scene_destroy(other);
}

// Visibility and layers, as drawing reads them through scene's private header.

// Whether a view of layers, 0 meaning 1, draws node, as render reads it: the last update derived it shown, and its
// layers share a bit with layers.
static bool drawn(cog_legacy_node node, uint32_t layers) {
    const cog_visibility *v = cog_scene_node_read(node, COG_VISIBILITY);
    const cog_world_transform *world = cog_scene_node_read(node, COG_WORLD_TRANSFORM);
    return v && v->layers & (layers ? layers : 1) && world && world->shown;
}

TEST(a_hidden_node_hides_its_whole_subtree_from_drawing_while_its_children_keep_their_own_flag) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, node);
    cog_legacy_node grandchild = cog_legacy_node_create(scene, child);
    cog_legacy_node sibling = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK(cog_legacy_node_is_visible(node));
    cog_scene_update(scene);
    CHECK(drawn(grandchild, 1));
    cog_legacy_node_set_visible(node, false);
    // Drawing reads what the next update derives.
    CHECK(drawn(grandchild, 1));
    cog_scene_update(scene);
    CHECK(!cog_legacy_node_is_visible(node));
    CHECK(cog_legacy_node_is_visible(child));
    CHECK(cog_legacy_node_is_visible(grandchild));
    CHECK(!drawn(node, 1));
    CHECK(!drawn(child, 1));
    CHECK(!drawn(grandchild, 1));
    CHECK(drawn(sibling, 1));
    cog_legacy_node_set_visible(node, true);
    cog_scene_update(scene);
    CHECK(drawn(node, 1));
    CHECK(drawn(child, 1));
    CHECK(drawn(grandchild, 1));
    cog_legacy_node_set_visible(cog_scene_get_root(scene), false);
    cog_scene_update(scene);
    CHECK(!drawn(sibling, 1));
    cog_scene_destroy(scene);
}

TEST(layers_default_to_1_and_a_node_sharing_no_bit_with_the_view_is_not_drawn) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(1, cog_legacy_node_get_layers(node));
    cog_scene_update(scene);
    CHECK(drawn(node, 1));
    CHECK(drawn(node, 0)); // 0 means 1
    CHECK(!drawn(node, 2));
    cog_legacy_node_set_layers(node, 0x80000004u);
    CHECK_EQ_UINT(0x80000004u, cog_legacy_node_get_layers(node));
    CHECK(!drawn(node, 0));
    CHECK(!drawn(node, 3));
    CHECK(drawn(node, 4));
    CHECK(drawn(node, 0x80000000u));
    cog_legacy_node_set_layers(node, 0);
    CHECK(!drawn(node, UINT32_MAX));
    cog_scene_destroy(scene);
    CHECK(!drawn(node, 1));
}

TEST(user_data_keeps_all_64_bits_and_reads_0_by_default) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node other = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(node));
    cog_legacy_node_set_user_data(node, 0xfedcba9876543210u);
    CHECK_EQ_UINT(0xfedcba9876543210u, cog_legacy_node_get_user_data(node));
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(other));
    cog_legacy_node_destroy(node);
    cog_legacy_node reused = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT((uint32_t)node.id, (uint32_t)reused.id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(reused));
    CHECK(cog_legacy_node_is_visible(reused));
    CHECK_EQ_UINT(1, cog_legacy_node_get_layers(reused));
    cog_scene_destroy(scene);
}

// Stale nodes, node 0 and background jobs.

static char logged[256];
static int logged_count;

static void remember(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    snprintf(logged, sizeof logged, "%s", message);
    logged_count++;
}

// Checks that the call before it logged one error naming call.
#define CHECK_LOGGED(call)                                                                                             \
    do {                                                                                                               \
        CHECK_EQ_INT(1, logged_count);                                                                                 \
        CHECK(strncmp(logged, call ": ", strlen(call ": ")) == 0);                                                     \
        logged_count = 0;                                                                                              \
    } while (0)

TEST(the_tree_visibility_layers_and_user_data_calls_given_a_stale_node_do_nothing_return_0_and_log_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node stale = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node child = cog_legacy_node_create(scene, stale);
    cog_legacy_node live = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(stale);
    cog_on_log(remember, nullptr);
    logged_count = 0;
    cog_legacy_node_set_parent(stale, live);
    CHECK_LOGGED("cog_legacy_node_set_parent");
    cog_legacy_node_set_parent(live, child); // stale too, and a message of its own: a repeat within a second is not logged
    CHECK_LOGGED("cog_legacy_node_set_parent");
    CHECK_EQ_UINT(cog_scene_get_root(scene).id, cog_legacy_node_get_parent(live).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_parent(stale).id);
    CHECK_LOGGED("cog_legacy_node_get_parent");
    CHECK_EQ_UINT(0, cog_legacy_node_get_first_child(stale).id);
    CHECK_LOGGED("cog_legacy_node_get_first_child");
    CHECK_EQ_UINT(0, cog_legacy_node_get_next_sibling(stale).id);
    CHECK_LOGGED("cog_legacy_node_get_next_sibling");
    cog_legacy_node_set_visible(stale, false);
    CHECK_LOGGED("cog_legacy_node_set_visible");
    CHECK(!cog_legacy_node_is_visible(stale));
    CHECK_LOGGED("cog_legacy_node_is_visible");
    cog_legacy_node_set_layers(stale, 2);
    CHECK_LOGGED("cog_legacy_node_set_layers");
    CHECK_EQ_UINT(0, cog_legacy_node_get_layers(stale));
    CHECK_LOGGED("cog_legacy_node_get_layers");
    cog_legacy_node_set_user_data(stale, 7);
    CHECK_LOGGED("cog_legacy_node_set_user_data");
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(stale));
    CHECK_LOGGED("cog_legacy_node_get_user_data");
    CHECK(!cog_legacy_node_is_valid(child));
    CHECK_EQ_INT(0, logged_count);
    cog_scene_destroy(scene);
}

TEST(the_tree_visibility_layers_and_user_data_calls_ignore_node_0_silently) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node nothing = {};
    cog_legacy_node_set_parent(nothing, node);
    cog_legacy_node_set_parent(node, nothing); // {0} as a parent means the root
    CHECK_EQ_UINT(0, cog_legacy_node_get_parent(nothing).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_first_child(nothing).id);
    CHECK_EQ_UINT(0, cog_legacy_node_get_next_sibling(nothing).id);
    cog_legacy_node_set_visible(nothing, false);
    CHECK(!cog_legacy_node_is_visible(nothing));
    cog_legacy_node_set_layers(nothing, 2);
    CHECK_EQ_UINT(0, cog_legacy_node_get_layers(nothing));
    cog_legacy_node_set_user_data(nothing, 7);
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(nothing));
    CHECK(!drawn(nothing, 1));
    CHECK_EQ_UINT(cog_scene_get_root(scene).id, cog_legacy_node_get_parent(node).id);
    cog_scene_destroy(scene);
}

typedef struct in_background {
    cog_legacy_node node, parent;
    cog_legacy_node got_parent, first_child, next_sibling;
    bool visible;
    uint32_t layers;
    uint64_t user_data;
} in_background;

static bool call_everything(void *payload, uint32_t) {
    in_background *b = payload;
    cog_legacy_node_set_parent(b->node, b->parent);
    cog_legacy_node_set_visible(b->node, false);
    cog_legacy_node_set_layers(b->node, 2);
    cog_legacy_node_set_user_data(b->node, 7);
    b->got_parent = cog_legacy_node_get_parent(b->node);
    b->first_child = cog_legacy_node_get_first_child(b->parent);
    b->next_sibling = cog_legacy_node_get_next_sibling(b->parent);
    b->visible = cog_legacy_node_is_visible(b->node);
    b->layers = cog_legacy_node_get_layers(b->node);
    b->user_data = cog_legacy_node_get_user_data(b->node);
    return true;
}

TEST(the_tree_visibility_layers_and_user_data_calls_from_a_background_job_do_nothing_and_log_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    in_background b = {
        .parent = parent,
        .node = cog_legacy_node_create(scene, (cog_legacy_node){}),
        .visible = true,
        .layers = 9,
        .user_data = 9,
    };
    cog_on_log(remember, nullptr);
    logged_count = 0;
    cog_job job = cog_job_run(call_everything, &b, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK_EQ_INT(10, logged_count); // one per call, each naming its own
    CHECK(strstr(logged, ": scene and node calls do nothing in a background job"));
    CHECK_EQ_UINT(0, b.got_parent.id);
    CHECK_EQ_UINT(0, b.first_child.id);
    CHECK_EQ_UINT(0, b.next_sibling.id);
    CHECK(!b.visible);
    CHECK_EQ_UINT(0, b.layers);
    CHECK_EQ_UINT(0, b.user_data);
    CHECK_EQ_UINT(cog_scene_get_root(scene).id, cog_legacy_node_get_parent(b.node).id);
    CHILDREN(cog_scene_get_root(scene), b.parent, b.node);
    CHECK(cog_legacy_node_is_visible(b.node));
    CHECK_EQ_UINT(1, cog_legacy_node_get_layers(b.node));
    CHECK_EQ_UINT(0, cog_legacy_node_get_user_data(b.node));
    cog_scene_destroy(scene);
}
