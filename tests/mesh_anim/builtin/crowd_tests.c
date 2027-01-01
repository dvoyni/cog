// A crowd posed (architecture.md, Skeletal animation, When a pose is made), on headless in a child with profiling on:
// split over the workers it is given the very matrices that one thread works out, a few characters are not split, and
// core's metrics count each character posed once a frame, for however many views and asks.

#include "mesh_anim/builtin/mesh_anim.h"
#include "mesh_anim/characters.h"
#include "scene/builtin/scene_run.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

#include "cog.h"

#include <string.h>

enum { CROWD_COUNT = 100, JOINT_COUNT = 5 };

typedef struct dressed {
    cog_entity character, mesh;
} dressed;

static dressed crowd[CROWD_COUNT], hero, hidden;
static cog_skeleton skeleton;
static cog_skin skin;
static cog_motion sway;

static void create_resources(void) {
    static const char *const names[JOINT_COUNT] = {"hips", "spine", "arm", "hand", "head"};
    static const char *const parents[JOINT_COUNT] = {nullptr, "hips", "spine", "arm", "spine"};
    cog_joint joints[JOINT_COUNT];
    cog_skin_joint skin_joints[JOINT_COUNT];
    cog_motion_track tracks[JOINT_COUNT];
    for (int i = 0; i < JOINT_COUNT; i++) {
        joints[i] = (cog_joint){names[i], parents[i], {{0.3f, 1, 0}, unturned, {1, 1.1f, 1}}};
        skin_joints[i] = (cog_skin_joint){names[i], cog_mat4_translate((cog_vec3){0.1f, -(float)i, 0}), {}};
        tracks[i] = (cog_motion_track){names[i], COG_MOTION_TRACK_TURN, false, 2, (const float[]){0, 3},
                                       (const float[]){0, 0, 0, 1, 0.6f, 0, 0, 0.8f}};
    }
    skeleton = create_skeleton(joints, JOINT_COUNT);
    skin = mesh_anim_api->skin_create(core_api->new_resource_id(),
                                      &(cog_skin_desc){skeleton, skin_joints, JOINT_COUNT});
    sway = mesh_anim_api->motion_create(core_api->new_resource_id(),
                                        &(cog_motion_desc){skeleton, tracks, JOINT_COUNT});
}

// A character at x with a mesh, start seconds into its motion, which has half faded in, with another half in on its arm
// alone, its head turned in the world's space.
static dressed create_dressed(float x, float start) {
    const cog_transform place = {{x, 0, 0}, QUARTER_TURN, unscaled}, still = {{}, unturned, unscaled};
    const cog_motion_state state = {.motions = {
        {.motion = sway, .end = COG_MOTION_LOOP, .speed = 1, .start = -start, .fade_start = -500, .fade_length = 1000},
        {.motion = sway, .body_part = "arm", .end = COG_MOTION_LOOP, .speed = 1, .start = -start - 1,
         .fade_start = -500, .fade_length = 1000},
    }};
    const cog_joint_turns turns = {
        .turns = {{"head", {0.6f, 0, 0, 0.8f}, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_ADD, 0.7f}}};
    dressed made;
    made.character = make_entity(
        (const cog_component[]){scene_api->transform_component(), scene_api->node_component(),
                                mesh_anim_api->skeleton_component(), mesh_anim_api->motion_state_component(),
                                mesh_anim_api->joint_turns_component()},
        (const void *const[]){&place, &(cog_node){}, &skeleton, &state, &turns}, 5);
    const cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    made.mesh = make_entity((const cog_component[]){scene_api->transform_component(), scene_api->node_component(),
                                                    scene_api->mesh_component(), mesh_anim_api->skin_component()},
                            (const void *const[]){&still, &(cog_node){.parent = made.character}, &quad, &skin}, 4);
    return made;
}

// The matrices that each mesh was given in the frame's last view, by its entity's index.
static cog_joint_matrix given[2 * CROWD_COUNT + 16][JOINT_COUNT];

static void keep_given(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    uint32_t end;
    const cog_joint_matrix *added = scene_api->joint_matrices_add(draw->scene, 1, &end);
    memset(given, 0, sizeof given);
    for (uint32_t i = 0; i < draw->entity_count; i++)
        if (draw->first_joints[i] && draw->entities[i].index < sizeof given / sizeof given[0])
            memcpy(given[draw->entities[i].index], added - end + draw->first_joints[i], sizeof given[0]);
}

// Whether the mesh was given what this thread alone makes of its character's pose, worked out anew, to the last bit.
static bool has_exact_matrices(dressed drawn) {
    mesh_anim_get_kept_pose(scene_world, drawn.character, JOINT_COUNT)->skeleton = nullptr;
    mesh_anim_character character;
    if (!mesh_anim_find_character(scene, drawn.character, "test", &character)) return false;
    const mesh_anim_skin *worn = mesh_anim_read_skin(skin, "test");
    cog_joint_matrix expected[JOINT_COUNT];
    mesh_anim_work_out_skin(mesh_anim_get_pose(&character).matrices, worn->joints, worn->inverse_binds,
                            JOINT_COUNT, expected);
    return memcmp(expected, given[drawn.mesh.index], sizeof expected) == 0;
}

// ---- the jobs run

static const cog_core_api *wrapped_core;
static uint32_t jobs_run; // an atomic, since loaders run them on workers

static cog_job count_job(cog_job_fn function, void *payload, uint32_t count, cog_job_priority priority) {
    __atomic_add_fetch(&jobs_run, 1, __ATOMIC_RELAXED);
    return wrapped_core->job_run(function, payload, count, priority);
}

static void *construct_job_counting_core(void *, const void *current, uint32_t *) {
    static cog_core_api counting;
    wrapped_core = current;
    counting = *wrapped_core;
    counting.job_run = count_job;
    return &counting;
}

// ---- the frames

// Asks for a joint of the hero and of the hidden, then draws the camera's view and one twice as wide.
static void render_two_views(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    const cog_entity asked[] = {hero.character, hidden.character};
    for (int i = 0; i < 2; i++) {
        cog_transform place;
        CHECK(mesh_anim_api->joint_get_transform(scene, asked[i], "hand", COG_JOINT_SPACE_WORLD, &place));
    }
    scene_api->render_forward(scene, target);
    const cog_scene_pass pass = {
        .name = "color",
        .view = cog_mat4_identity(),
        .projection = cog_mat4_ortho(-target_width, target_width, -target_height, target_height, -1000, 1000),
        .targets.color[0] = {.texture = target, .keep = true},
    };
    scene_api->draw(scene, &pass);
}

static void check_posed(uint32_t characters, uint32_t jobs) {
    const uint32_t jobs_before = __atomic_load_n(&jobs_run, __ATOMIC_RELAXED);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(jobs, __atomic_load_n(&jobs_run, __ATOMIC_RELAXED) - jobs_before);
    CHECK_EQ_FLOAT(characters, find_metric("cog.mesh_anim.characters").value, 0);
    CHECK_EQ_FLOAT(characters * JOINT_COUNT, find_metric("cog.mesh_anim.joints").value, 0);
}

static void check_crowd(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    scene_api->set_smallest_size(0); // the second view shows each quad under a pixel large
    create_resources();
    // In both views and asked for; out of both and asked for; and out of both.
    hero = create_dressed(0, 0.5f);
    hidden = create_dressed(5000, 0);
    create_dressed(-5000, 0);
    platform_api->on_render(render_two_views, nullptr);
    CHECK(step_until_shader_ready(gfx_api->shader_get("cog:shaders/lit")));
    check_posed(2, 0);
    CHECK(find_metric("cog.mesh_anim.pose").value > 0);

    for (int i = 0; i < CROWD_COUNT; i++)
        crowd[i] = create_dressed((float)(i * 6 - 300), (float)i * 0.029f);
    check_posed(2 + CROWD_COUNT, 1);
    for (int i = 0; i < CROWD_COUNT; i++) CHECK(has_exact_matrices(crowd[i]));
    CHECK(memcmp(given[crowd[0].mesh.index], given[crowd[1].mesh.index], sizeof given[0]) != 0);

    // While nothing moves the poses are kept.
    scene_api->set_time_scale(scene, 0);
    CHECK(platform_api->test_step());
    check_posed(0, 1);
}

BODY(check_crowd)

TEST_CHILD(poses_a_crowd) {
    test_register_headless();
    cog_plugin_register_builtins_3d();
    cog_api_register(COG_CORE_API, construct_job_counting_core, nullptr);
    cog_core_metrics_register();
    register_stepped_clock();
    test_get_apis();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_given, nullptr);
    run_offscreen(body_check_crowd);
}

TEST(a_crowd_split_over_the_workers_stands_as_one_thread_poses_it_and_each_character_counts_once_a_frame) {
    struct test_child child;
    SPAWN(poses_a_crowd, &child);
    check_child(&child);
}
