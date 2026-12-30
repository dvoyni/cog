// scene's hooks, by a plugin of the test's own, in children on headless (api.md, scene, Hooks; architecture.md, Scene,
// scene's hooks): what a subscriber of COG_SCENE_UPDATE_HOOK writes counting in that same update, whose clock has
// moved; and COG_SCENE_DRAW_HOOK's called once a frame for each view, a camera's or a pass's own, with what the view
// shows after culling, the joints' matrices it gives an entity standing for the frame's later views, and
// scene_api->joint_matrices_add and scene_api->moved_vertices_add refused outside it, the latter past its room too.

#include "cog.h"
#include "run.h"
#include "scene_run.h"
#include "test.h"

// ---- the update's

static cog_entity moved, added;
static double time_in_hook;

// Moves moved to 7 along x, and adds added below it, 2 further.
static void change_the_world(void *payload, void *data) {
    CHECK(payload == &moved);
    cog_scene given = ((const cog_scene_update_data *)data)->scene;
    CHECK_EQ_UINT(scene.id, given.id);
    time_in_hook = scene_api->get_time(given);
    write_transform(scene_world, moved, 7, 0, (cog_vec3){1, 1, 1});
    if (!added.index)
        added = make_entity(
            (const cog_component[]){scene_api->node_component(), scene_api->transform_component()},
            (const void *const[]){&(cog_node){.parent = moved},
                                  &(cog_transform){{2, 0, 0}, cog_quat_identity(), {1, 1, 1}}},
            2);
}

static float world_x_get(cog_entity entity) {
    const cog_world_transform *world =
        ecs_api->entity_read(scene_world, entity, scene_api->world_transform_component());
    return world ? world->matrix.m[12] : -1;
}

static void changing_the_world(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    moved = square((cog_entity){}, 0, 0, (cog_material){});
    // The loop's clock moves with its frames.
    CHECK(platform_api->test_step());
    scene_api->update(scene);
    CHECK(time_in_hook > 0);
    CHECK_EQ_FLOAT(scene_api->get_time(scene), time_in_hook, 0);
    CHECK_EQ_FLOAT(7, world_x_get(moved), 0);
    CHECK_EQ_FLOAT(9, world_x_get(added), 0);
}

BODY(changing_the_world)

TEST_CHILD(changes_the_world_at_the_updates_hook) {
    test_register_headless();
    cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, change_the_world, &moved);
    test_get_apis();
    run_offscreen(body_changing_the_world);
}

TEST(what_a_subscriber_writes_at_the_updates_hook_counts_in_that_update) {
    struct test_child child;
    SPAWN(changes_the_world_at_the_updates_hook, &child);
    check_child(&child);
}

// ---- a view's draw

// Seen by the camera and by the pass's own view; by that view alone; and by neither.
static cog_entity in_both, in_one, in_none;

// What the subscriber was told of the frame's views, and what it gave in_both in the first.
static struct {
    uint32_t count;
    uint32_t entity_counts[4];
    bool has_in_both[4], has_in_one[4], has_in_none[4];
    uint32_t first_joints[4]; // in_both's, as the view found it
    uint32_t first_joint_given;
} drawn_views;

static void give_joints(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    CHECK_EQ_UINT(scene.id, draw->scene.id);
    uint32_t view = drawn_views.count++;
    if (view >= 4) return;
    drawn_views.entity_counts[view] = draw->entity_count;
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        drawn_views.has_in_one[view] |= cog_entity_equal(draw->entities[i], in_one);
        drawn_views.has_in_none[view] |= cog_entity_equal(draw->entities[i], in_none);
        if (!cog_entity_equal(draw->entities[i], in_both)) {
            CHECK_EQ_UINT(0, draw->first_joints[i]);
            continue;
        }
        drawn_views.has_in_both[view] = true;
        drawn_views.first_joints[view] = draw->first_joints[i];
        if (draw->first_joints[i]) continue;
        // Room for 3, then for 2 more after them.
        uint32_t others;
        cog_joint_matrix *matrices = scene_api->joint_matrices_add(scene, 3, &drawn_views.first_joint_given);
        CHECK(matrices);
        CHECK(drawn_views.first_joint_given);
        memset(matrices, 0, 3 * sizeof *matrices);
        CHECK(scene_api->joint_matrices_add(scene, 2, &others));
        CHECK_EQ_UINT(drawn_views.first_joint_given + 3, others);
        CHECK(!scene_api->joint_matrices_add(scene, 0, &others));
        CHECK_EQ_UINT(0, others);
        draw->first_joints[i] = drawn_views.first_joint_given;
        // Vertices, 3 in a matrix's room, after them, and none, silently, past the 120 MiB they may reach.
        const uint32_t end = drawn_views.first_joint_given + 5;
        CHECK_EQ_UINT(end * 3, scene_api->moved_vertices_add(scene, 4));
        CHECK_EQ_UINT(0, scene_api->moved_vertices_add(scene, 120 * 1024 * 1024 / 16));
        CHECK_EQ_UINT(0, scene_api->moved_vertices_add(scene, UINT32_MAX));
        CHECK_EQ_UINT((end + 2) * 3, scene_api->moved_vertices_add(scene, 1));
    }
}

// The camera's view, twice, then twice a view of the pass's own, twice as wide.
static void render_two_views(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    drawn_views = (typeof(drawn_views)){};
    scene_api->render_forward(scene, target);
    cog_scene_pass pass = {
        .name = "color", .camera = scene_camera, .targets.color[0] = {.texture = target, .keep = true}};
    scene_api->draw(scene, &pass);
    pass.camera = (cog_entity){};
    pass.view = cog_mat4_identity();
    pass.projection = cog_mat4_ortho(-target_width, target_width, -target_height, target_height, -1000, 1000);
    for (int i = 0; i < 2; i++) scene_api->draw(scene, &pass);
}

static void giving_joints(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    in_both = square((cog_entity){}, 0, 0, (cog_material){});
    in_one = square((cog_entity){}, 500, 0, (cog_material){});
    in_none = square((cog_entity){}, 5000, 0, (cog_material){});
    platform_api->on_render(render_two_views, nullptr);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/unlit")));
    // Each frame begins with none given.
    for (int frame = 0; frame < 2; frame++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_UINT(2, drawn_views.count);
        CHECK_EQ_UINT(1, drawn_views.entity_counts[0]);
        CHECK(drawn_views.has_in_both[0]);
        CHECK_EQ_UINT(0, drawn_views.first_joints[0]);
        CHECK_EQ_UINT(2, drawn_views.entity_counts[1]);
        CHECK(drawn_views.has_in_both[1] && drawn_views.has_in_one[1] && !drawn_views.has_in_none[1]);
        CHECK(drawn_views.first_joint_given);
        CHECK_EQ_UINT(drawn_views.first_joint_given, drawn_views.first_joints[1]);
    }
    uint32_t first = 1;
    CHECK(!scene_api->joint_matrices_add(scene, 1, &first));
    CHECK_EQ_UINT(0, first);
    CHECK_EQ_STR("scene_api->joint_matrices_add: called outside a subscriber of COG_SCENE_DRAW_HOOK for this scene",
                 core_api->get_last_error());
    CHECK_EQ_UINT(0, scene_api->moved_vertices_add(scene, 1));
    CHECK_EQ_STR("scene_api->moved_vertices_add: called outside a subscriber of COG_SCENE_DRAW_HOOK for this scene",
                 core_api->get_last_error());
}

BODY(giving_joints)

TEST_CHILD(gives_joints_at_each_views_draw) {
    test_register_headless();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, give_joints, nullptr);
    test_get_apis();
    run_offscreen(body_giving_joints);
}

TEST(the_draws_hook_is_called_once_for_each_view_with_what_it_shows_and_the_joints_given_stand_for_later_views) {
    struct test_child child;
    SPAWN(gives_joints_at_each_views_draw, &child);
    CHECK_EQ_INT(0, child.exit_code);
    // Nothing logged but what was refused.
    for (char *line = strtok(after_version(&child), "\n"); line; line = strtok(nullptr, "\n"))
        CHECK(strstr(line, "ERROR: scene_api->joint_matrices_add: ") ||
              strstr(line, "ERROR: scene_api->moved_vertices_add: called outside"));
}
