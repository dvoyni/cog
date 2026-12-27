// Animations (api.md, scene; architecture.md, Scene, Time and animation): creates refused; the calls on entities with
// stale animations, entities and scenes, handle 0, and from a background job, in this process; then, each in a child
// stepping an offscreen cog_test_run a quarter of a second at a time, whose update callback updates the scene, a test
// shader reading each entity's animation data, its time and its fade through cog:wgsl/scene, read back at probe pixels:
// the time advanced by the real time times the time scale, looped or held, continued at a new speed, a fade halfway, a
// cut, a stop, an entity made playing one, an animation created in a background job, and a managed animation gone with
// its id; and a scene not updated keeping its time until its next update.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float red[] = {1, 0, 0, 0};

// ---- creates refused

TEST(an_animation_whose_duration_is_not_a_positive_finite_number_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->animation_create: duration is 0, not a finite number above 0");
    EXPECT_ERROR("scene_api->animation_create: duration is -1, not a finite number above 0");
    EXPECT_ERROR("scene_api->animation_create: duration is nan, not a finite number above 0");
    EXPECT_ERROR("scene_api->animation_create: duration is inf, not a finite number above 0");
    const float durations[] = {0, -1, NAN, INFINITY};
    const char *messages[] = {"scene_api->animation_create: duration is 0, not a finite number above 0",
                              "scene_api->animation_create: duration is -1, not a finite number above 0",
                              "scene_api->animation_create: duration is nan, not a finite number above 0",
                              "scene_api->animation_create: duration is inf, not a finite number above 0"};
    for (int i = 0; i < 4; i++) {
        CHECK_EQ_UINT(0, scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), durations[i]).id);
        CHECK_EQ_STR(messages[i], core_api->get_last_error());
    }
}

TEST(an_animation_whose_data_has_a_size_and_no_pointer_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->animation_create: data.ptr is NULL with a size of 16");
    CHECK_EQ_UINT(0, scene_api->animation_create(core_api->new_resource_id(), (cog_bytes){nullptr, 16}, 1).id);
    CHECK_EQ_STR("scene_api->animation_create: data.ptr is NULL with a size of 16", core_api->get_last_error());
}

TEST(an_animation_with_no_data_is_created_into_a_new_resource_id_and_destroyed) {
    cog_resource res = core_api->new_resource_id();
    cog_animation animation = scene_api->animation_create(res, (cog_bytes){}, 1);
    CHECK_EQ_UINT(res.id, animation.id);
    scene_api->animation_destroy(animation);
    // Handle 0 is ignored silently.
    CHECK_EQ_UINT(0, scene_api->animation_create((cog_resource){}, COG_BYTES(red), 1).id);
    scene_api->animation_destroy((cog_animation){});
}

// A new entity of world carrying count components, values each's, drained at once.
static cog_entity entity_of(cog_world world, const cog_component *components, const void *const *values,
                            uint32_t count) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return entity;
}

// A scene over a new world, into *world, with an entity carrying nothing into *entity.
static cog_scene bare_entity(cog_world *world, cog_entity *entity) {
    *world = ecs_api->world_create();
    *entity = entity_of(*world, nullptr, nullptr, 0);
    return scene_api->create(*world);
}

// ---- playing outside a frame: the scene's time stays 0

TEST(an_entity_playing_nothing_or_an_animation_on_a_scene_never_updated_reads_time_0) {
    cog_world world;
    cog_entity entity;
    cog_scene made = bare_entity(&world, &entity);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(made, entity), 0);
    cog_animation animation = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    scene_api->animation_play(made, entity, animation, true, 0);
    scene_api->animation_set_speed(made, entity, 2);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(made, entity), 0);
    scene_api->animation_stop(made, entity);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(made, entity), 0);
    scene_api->animation_destroy(animation);
    scene_api->destroy(made);
}

TEST(what_an_entity_plays_is_its_cog_animation_state_which_a_speed_alone_adds_and_a_stop_keeps_the_speed_of) {
    cog_world world;
    cog_entity entity;
    cog_scene made = bare_entity(&world, &entity);
    // Stopping an entity playing nothing adds nothing; a speed alone is kept for what it plays next.
    scene_api->animation_stop(made, entity);
    CHECK(!ecs_api->entity_read(world, entity, scene_api->animation_state_component()));
    scene_api->animation_set_speed(made, entity, 2);
    const cog_animation_state *state = ecs_api->entity_read(world, entity, scene_api->animation_state_component());
    CHECK(state);
    CHECK_EQ_UINT(0, state->current.animation.id);
    CHECK_EQ_FLOAT(2, state->current.speed, 0);
    cog_animation animation = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    scene_api->animation_play(made, entity, animation, true, 0);
    state = ecs_api->entity_read(world, entity, scene_api->animation_state_component());
    CHECK_EQ_UINT(animation.id, state->current.animation.id);
    CHECK_EQ_FLOAT(2, state->current.speed, 0);
    CHECK_EQ_UINT(1, state->current.loop);
    CHECK_EQ_UINT(0, state->previous.animation.id);
    scene_api->animation_stop(made, entity);
    state = ecs_api->entity_read(world, entity, scene_api->animation_state_component());
    CHECK_EQ_UINT(0, state->current.animation.id);
    CHECK_EQ_FLOAT(2, state->current.speed, 0);
    scene_api->animation_destroy(animation);
    scene_api->destroy(made);
}

TEST(a_fade_or_speed_that_is_not_a_finite_number_of_0_or_more_is_refused_and_sets_the_last_error) {
    EXPECT_ERROR("scene_api->animation_play: fade_seconds is -1, not a finite number of 0 or more");
    EXPECT_ERROR("scene_api->animation_play: fade_seconds is nan, not a finite number of 0 or more");
    EXPECT_ERROR("scene_api->animation_set_speed: speed is inf, not a finite number");
    cog_world world;
    cog_entity entity;
    cog_scene made = bare_entity(&world, &entity);
    cog_animation animation = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    scene_api->animation_play(made, entity, animation, true, -1);
    CHECK_EQ_STR("scene_api->animation_play: fade_seconds is -1, not a finite number of 0 or more", core_api->get_last_error());
    scene_api->animation_play(made, entity, animation, true, NAN);
    CHECK_EQ_STR("scene_api->animation_play: fade_seconds is nan, not a finite number of 0 or more", core_api->get_last_error());
    scene_api->animation_set_speed(made, entity, INFINITY);
    CHECK_EQ_STR("scene_api->animation_set_speed: speed is inf, not a finite number", core_api->get_last_error());
    CHECK(!ecs_api->entity_read(world, entity, scene_api->animation_state_component()));
    scene_api->animation_destroy(animation);
    scene_api->destroy(made);
}

TEST(a_stale_animation_or_scene_is_logged_while_a_stale_entity_and_handle_0_do_nothing_silently) {
    EXPECT_ERROR("scene_api->animation_play: resource 0x");
    EXPECT_ERROR("scene_api->animation_play: scene 0x");
    EXPECT_ERROR("scene_api->animation_set_speed: scene 0x");
    EXPECT_ERROR("scene_api->animation_stop: scene 0x");
    EXPECT_ERROR("scene_api->animation_get_time: scene 0x");
    cog_world world;
    cog_entity entity;
    cog_scene made = bare_entity(&world, &entity);
    cog_animation stale = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    scene_api->animation_destroy(stale);
    scene_api->animation_play(made, entity, stale, true, 0);
    char expected[96];
    snprintf(expected, sizeof expected, "scene_api->animation_play: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    // Nothing was added: the entity plays nothing.
    CHECK(!ecs_api->entity_read(world, entity, scene_api->animation_state_component()));
    // A stale entity, one of another world, and handle 0, the scene's, the entity's or the animation's, log nothing
    // and leave the last error as it was.
    cog_animation animation = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    cog_world other_world;
    cog_entity other;
    cog_scene elsewhere = bare_entity(&other_world, &other);
    cog_entity gone = entity_of(world, nullptr, nullptr, 0);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &gone, 1);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    const cog_entity ignored[] = {gone, other, {}};
    for (int i = 0; i < 3; i++) {
        scene_api->animation_play(made, ignored[i], animation, true, 0);
        scene_api->animation_set_speed(made, ignored[i], 2);
        scene_api->animation_stop(made, ignored[i]);
        CHECK_EQ_FLOAT(0, scene_api->animation_get_time(made, ignored[i]), 0);
    }
    scene_api->animation_play((cog_scene){}, entity, animation, true, 0);
    scene_api->animation_set_speed((cog_scene){}, entity, 2);
    scene_api->animation_stop((cog_scene){}, entity);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time((cog_scene){}, entity), 0);
    scene_api->animation_play(made, entity, (cog_animation){}, true, 0);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK(!ecs_api->entity_read(world, entity, scene_api->animation_state_component()));
    CHECK(!ecs_api->entity_read(other_world, other, scene_api->animation_state_component()));
    // A stale scene is logged.
    scene_api->destroy(made);
    scene_api->animation_play(made, entity, animation, true, 0);
    snprintf(expected, sizeof expected, "scene_api->animation_play: scene 0x%016llx is stale", (unsigned long long)made.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    scene_api->animation_set_speed(made, entity, 2);
    scene_api->animation_stop(made, entity);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(made, entity), 0);
    snprintf(expected, sizeof expected, "scene_api->animation_get_time: scene 0x%016llx is stale",
             (unsigned long long)made.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    scene_api->animation_destroy(animation);
    scene_api->destroy(elsewhere);
}

TEST(an_animation_handle_holding_another_type_or_nothing_is_not_played_and_is_logged) {
    EXPECT_ERROR("scene_api->animation_play: resource 0x");
    cog_world world;
    cog_entity entity;
    cog_scene made = bare_entity(&world, &entity);
    cog_resource empty = core_api->new_resource_id();
    scene_api->animation_play(made, entity, (cog_animation){empty.id}, true, 0);
    char expected[96];
    snprintf(expected, sizeof expected, "scene_api->animation_play: resource 0x%016llx holds no animation",
             (unsigned long long)empty.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    CHECK(!ecs_api->entity_read(world, entity, scene_api->animation_state_component()));
    scene_api->destroy(made);
}

// The scene and entity a background job's item plays on.
static struct {
    cog_scene scene;
    cog_entity entity;
} played;

// The calls an item makes from a background job.
static bool animate_entity(void *, uint32_t) {
    cog_animation animation = scene_api->animation_create(core_api->new_resource_id(), COG_BYTES(red), 1);
    scene_api->animation_play(played.scene, played.entity, animation, true, 0);
    scene_api->animation_set_speed(played.scene, played.entity, 2);
    scene_api->animation_stop(played.scene, played.entity);
    scene_api->animation_get_time(played.scene, played.entity);
    return true;
}

TEST(animation_calls_from_a_background_job_do_nothing_and_log_it) {
    EXPECT_ERROR("scene_api->animation_play: scene calls do nothing in a background job");
    EXPECT_ERROR("scene_api->animation_set_speed: scene calls do nothing in a background job");
    EXPECT_ERROR("scene_api->animation_stop: scene calls do nothing in a background job");
    EXPECT_ERROR("scene_api->animation_get_time: scene calls do nothing in a background job");
    cog_world world;
    played.scene = bare_entity(&world, &played.entity);
    cog_job job = core_api->job_run(animate_entity, nullptr, 1, COG_JOB_BACKGROUND);
    core_api->job_wait(job);
    core_api->job_release(job);
    CHECK(!ecs_api->entity_read(world, played.entity, scene_api->animation_state_component()));
    scene_api->destroy(played.scene);
}

#include "offscreen.h"

// The update callback: the scene's update, as a game's ends with.
static void update_scene(void *) {
    scene_api->update(scene);
}

// A cog_test_run of the offscreen target stepping a quarter of a second, exact in a float and a double, at a time.
static void run_in_quarters(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
                                                  .frame_time = 0.25f},
                                 body, nullptr));
}

// run_in_quarters, the update callback updating the scene and the render callback drawing it.
static void run_drawn(cog_test_fn body) {
    platform_api->on_update(update_scene, nullptr);
    platform_api->on_render(render_scene, nullptr);
    run_in_quarters(body);
}

// Each animation's data is four floats: a linear colour and a mode. The shader shows an entity's animation's colour
// mixed from the previous one's by the fade, blue for none; or, where its animation's mode is 1, its time over 4 as
// grey.
static const char animated_wgsl[] =
    "#include cog:wgsl/scene\n"
    "struct Fragment { @builtin(position) position: vec4f, @location(0) @interpolate(flat) instance: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Fragment {\n"
    "    return Fragment(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "fn data_of(animation: CogAnimation, i: u32) -> f32 {\n"
    "    return bitcast<f32>(animation_data[animation.data_offset + i]);\n"
    "}\n"
    "fn color_of(animation: CogAnimation) -> vec3f {\n"
    "    if animation.duration == 0.0 { return vec3f(0.0, 0.0, 1.0); }\n"
    "    return vec3f(data_of(animation, 0u), data_of(animation, 1u), data_of(animation, 2u));\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let playing = cog_animations(in.instance);\n"
    "    if playing.animation.duration > 0.0 && data_of(playing.animation, 3u) == 1.0 {\n"
    "        return vec4f(vec3f(cog_animation_time(playing.animation) / 4.0), 1.0);\n"
    "    }\n"
    "    let mixed = mix(color_of(playing.previous_animation), color_of(playing.animation), cog_animation_fade(playing));\n"
    "    return vec4f(mixed, 1.0);\n"
    "}\n";

static const float red_color[] = {1, 0, 0, 0}, green[] = {0, 1, 0, 0}, yellow[] = {1, 1, 0, 0},
                   grey[] = {0.5f, 0.5f, 0.5f, 0}, timed[] = {0, 0, 0, 1};

// The time, linear, over 4, as the target stores grey, within one step of rounding.
#define TIME_GREY(time) {srgb_byte((time) / 4.0), srgb_byte((time) / 4.0), srgb_byte((time) / 4.0), 255}, 1

// Makes the scene over black, and its test material in *material: its shader, which a test settles once it has made
// the quads drawing with it, so that the pipelines they draw through are made and answered before it probes.
static cog_gfx_shader make_animated_scene(cog_material *material) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), animated_wgsl, nullptr, 0);
    *material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){.shader = shader});
    return shader;
}

// An entity outside the tree drawing the quad, 100 by 100, at x, y, with material.
static cog_entity quad(float x, float y, cog_material material) {
    const cog_transform transform = {{x, y, 0}, cog_quat_identity(), {100, 100, 1}};
    const cog_mesh mesh = scene_api->mesh_get("cog:meshes/quad");
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component()};
    const void *values[] = {&transform, &mesh, &material};
    return entity_of(scene_world, components, values, 3);
}

static cog_animation animation_of(const float *data, float duration) {
    return scene_api->animation_create(core_api->new_resource_id(), (cog_bytes){data, 4 * sizeof(float)}, duration);
}

// Steps once, then checks entity's animation time.
#define STEP_TO(entity, time)                                                                                          \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        CHECK_EQ_FLOAT(time, scene_api->animation_get_time(scene, entity), 0);                                         \
    } while (0)

// ---- the data: each entity's animation's, at its data offset

static void reading_the_data(void) {
    cog_material material;
    cog_gfx_shader shader = make_animated_scene(&material);
    quad(-200, 0, material);
    cog_entity first = quad(0, 0, material), second = quad(200, 0, material), same = quad(100, 0, material);
    CHECK(settle_shader(shader));
    cog_animation red_one = animation_of(red_color, 1), green_one = animation_of(green, 1);
    scene_api->animation_play(scene, first, red_one, true, 0);
    scene_api->animation_play(scene, second, green_one, false, 0);
    scene_api->animation_play(scene, same, red_one, true, 0);
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), RED}, {AT(200, 0), GREEN}, {AT(100, 0), RED});
}

BODY(reading_the_data)

TEST_CHILD(reads_the_data) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_reading_the_data);
}

TEST(a_shader_reads_each_entitys_animation_data_at_its_data_offset_and_sees_none_for_one_playing_nothing) {
    struct test_child child;
    SPAWN(reads_the_data, &child);
    check_child(&child);
}

// ---- the time: the frame time times the time scale each updated step, looped or held, and at a new speed

static void timing(void) {
    cog_material material;
    cog_gfx_shader shader = make_animated_scene(&material);
    cog_entity looping = quad(-200, 0, material), held = quad(0, 0, material);
    CHECK(settle_shader(shader));
    scene_api->animation_play(scene, looping, animation_of(timed, 1), true, 0);
    scene_api->animation_play(scene, held, animation_of(timed, 0.75f), false, 0);
    STEP_TO(looping, 0.25f);
    CHECK_EQ_FLOAT(0.25f, scene_api->animation_get_time(scene, held), 0);
    STEP_TO(looping, 0.5f);
    STEP_TO(looping, 0.75f);
    CHECK_EQ_FLOAT(0.75f, scene_api->animation_get_time(scene, held), 0);
    // Looping, it wraps at its duration; not, it holds there.
    STEP_TO(looping, 0);
    CHECK_EQ_FLOAT(0.75f, scene_api->animation_get_time(scene, held), 0);
    // The shader reads the time the render after this step's update sees, a step on.
    PROBE({AT(-200, 0), TIME_GREY(0.25)}, {AT(0, 0), TIME_GREY(0.75)});
    CHECK_EQ_FLOAT(0.25f, scene_api->animation_get_time(scene, looping), 0);
    // The time scale applies, and 0 stands still.
    scene_api->set_time_scale(scene, 2);
    STEP_TO(looping, 0.75f);
    scene_api->set_time_scale(scene, 0);
    STEP_TO(looping, 0.75f);
    STEP_TO(looping, 0.75f);
    PROBE({AT(-200, 0), TIME_GREY(0.75)});
    scene_api->set_time_scale(scene, 1);
    STEP_TO(looping, 0);
}

BODY(timing)

TEST_CHILD(times) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_timing);
}

TEST(an_animation_time_advances_by_the_frame_time_times_the_time_scale_wraps_when_looping_and_stands_at_scale_0) {
    struct test_child child;
    SPAWN(times, &child);
    check_child(&child);
}

static void changing_speed(void) {
    cog_material material;
    cog_gfx_shader shader = make_animated_scene(&material);
    cog_entity entity = quad(0, 0, material);
    CHECK(settle_shader(shader));
    scene_api->animation_play(scene, entity, animation_of(timed, 4), true, 0);
    STEP_TO(entity, 0.25f);
    STEP_TO(entity, 0.5f);
    // From where it was, at twice the rate; then backwards; then held at 0 speed.
    scene_api->animation_set_speed(scene, entity, 2);
    CHECK_EQ_FLOAT(0.5f, scene_api->animation_get_time(scene, entity), 0);
    STEP_TO(entity, 1);
    STEP_TO(entity, 1.5f);
    PROBE({AT(0, 0), TIME_GREY(2)});
    scene_api->animation_set_speed(scene, entity, -1);
    STEP_TO(entity, 1.75f);
    scene_api->animation_set_speed(scene, entity, 0);
    STEP_TO(entity, 1.75f);
    PROBE({AT(0, 0), TIME_GREY(1.75)});
    // An animation played next takes the entity's speed.
    scene_api->animation_set_speed(scene, entity, 0.5f);
    scene_api->animation_play(scene, entity, animation_of(timed, 4), true, 0);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, entity), 0);
    STEP_TO(entity, 0.125f);
}

BODY(changing_speed)

TEST_CHILD(changes_speed) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_changing_speed);
}

TEST(after_a_speed_change_the_animation_time_continues_from_where_it_was_at_the_new_rate) {
    struct test_child child;
    SPAWN(changes_speed, &child);
    check_child(&child);
}

// ---- entities made playing: each from when it appears

// A new entity of the scene's world playing animation, given at start.
static cog_entity create_playing_entity(cog_animation animation, float start) {
    const cog_animation_state state = {.current = {animation, start, 1, false}, .spawned = 7}; // whatever was given
    return entity_of(scene_world, (const cog_component[]){scene_api->animation_state_component()},
                     (const void *const[]){&state}, 1);
}

static void appearing(void) {
    scene_world = ecs_api->world_create();
    ecs_api->world_set_time(scene_world, 100); // an earlier scene's
    scene = scene_api->create(scene_world);
    cog_animation animation = animation_of(timed, 4);
    cog_entity first = create_playing_entity(animation, 0);
    STEP_TO(first, 0.25f);
    scene_api->set_time_scale(scene, 2);
    cog_entity second = create_playing_entity(animation, 0), delayed = create_playing_entity(animation, 0.5f);
    STEP_TO(second, 0.5f);
    CHECK_EQ_FLOAT(0.75f, scene_api->animation_get_time(scene, first), 0);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, delayed), 0);
    STEP_TO(delayed, 0.5f);
    // One that appears while the scene is paused waits.
    scene_api->set_time_scale(scene, 0);
    cog_entity third = create_playing_entity(animation, 0);
    STEP_TO(third, 0);
    scene_api->set_time_scale(scene, 1);
    STEP_TO(third, 0.25f);
    // Played over what it was made with, from then.
    scene_api->animation_play(scene, first, animation, false, 0.5f);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, first), 0);
    STEP_TO(first, 0.25f);
}

BODY(appearing)

TEST_CHILD(appears) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(update_scene, nullptr);
    run_in_quarters(body_appearing);
}

TEST(an_entity_made_playing_an_animation_plays_it_from_when_it_appears_by_the_scene_s_clock) {
    struct test_child child;
    SPAWN(appears, &child);
    check_child(&child);
}

// ---- fades, cuts and stops

static void fading(void) {
    cog_material material;
    cog_gfx_shader shader = make_animated_scene(&material);
    cog_entity faded = quad(-200, 0, material), cut = quad(0, 0, material), stopped = quad(200, 0, material);
    CHECK(settle_shader(shader));
    cog_animation red_one = animation_of(red_color, 1), green_one = animation_of(green, 1);
    scene_api->animation_play(scene, faded, red_one, true, 0);
    scene_api->animation_play(scene, cut, red_one, true, 0);
    scene_api->animation_play(scene, stopped, red_one, true, 0);
    PROBE({AT(-200, 0), RED}, {AT(0, 0), RED}, {AT(200, 0), RED});
    // Over a second from now: a quarter in at the next render, halfway at the one after.
    scene_api->animation_play(scene, faded, green_one, true, 1);
    scene_api->animation_play(scene, cut, green_one, true, 0);
    scene_api->animation_stop(scene, stopped);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, stopped), 0);
    CHECK(platform_api->test_step());
    CHECK_EQ_FLOAT(0.25f, scene_api->animation_get_time(scene, faded), 0);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, stopped), 0);
    PROBE({AT(-200, 0), {0, srgb_byte(0.5), srgb_byte(0.5), 255}, 1}, {AT(0, 0), GREEN}, {AT(200, 0), BLUE});
    // Once the fade has ended, the animation shows alone.
    CHECK(platform_api->test_step());
    PROBE({AT(-200, 0), GREEN});
    // Fading from nothing is a cut.
    scene_api->animation_play(scene, stopped, green_one, true, 1);
    PROBE({AT(200, 0), GREEN});
}

BODY(fading)

TEST_CHILD(fades) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_fading);
}

TEST(a_fade_gives_shaders_both_animations_mixed_halfway_through_0_cuts_and_a_stop_leaves_none_at_time_0) {
    struct test_child child;
    SPAWN(fades, &child);
    check_child(&child);
}

// ---- an animation created in a background job, and a managed one gone with its id

static bool create_yellow(void *payload, uint32_t) {
    scene_api->animation_create(*(cog_resource *)payload, (cog_bytes){yellow, sizeof yellow}, 1);
    return true;
}

static const char managed_id[] = "gen/grey.animation";

static void load_grey(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    scene_api->animation_create(res, (cog_bytes){grey, sizeof grey}, 1000);
}

static void creating_elsewhere(void) {
    cog_material material;
    cog_gfx_shader shader = make_animated_scene(&material);
    cog_entity from_job = quad(-200, 0, material), managed = quad(200, 0, material);
    CHECK(settle_shader(shader));
    cog_resource res = core_api->new_resource_id();
    cog_job job = core_api->job_run(create_yellow, &res, 1, COG_JOB_BACKGROUND);
    while (!core_api->job_is_done(job)) CHECK(platform_api->test_step());
    core_api->job_release(job);
    scene_api->animation_play(scene, from_job, (cog_animation){res.id}, true, 0);
    // A managed one is played while it loads, and shows once it is READY.
    core_api->loader_register(managed_id, 0, load_grey, nullptr);
    cog_animation grey_one = scene_api->animation_get(managed_id);
    CHECK_EQ_UINT(core_api->resource_id(managed_id).id, grey_one.id);
    scene_api->animation_play(scene, managed, grey_one, true, 0);
    while (core_api->get_resource_state(managed_id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(managed_id));
    CHECK_EQ_UINT(grey_one.id, scene_api->animation_get(managed_id).id);
    PROBE({AT(-200, 0), YELLOW}, {AT(200, 0), {srgb_byte(0.5), srgb_byte(0.5), srgb_byte(0.5), 255}, 1});
    CHECK(scene_api->animation_get_time(scene, managed) > 0);
    // Unloading its id destroys it, keeping its handle: the entity plays nothing, silently, until it loads again.
    const char *ids[] = {managed_id};
    core_api->resources_unload(ids, 1);
    CHECK_EQ_UINT(grey_one.id, core_api->resource_id(managed_id).id);
    CHECK_EQ_FLOAT(0, scene_api->animation_get_time(scene, managed), 0);
    PROBE({AT(200, 0), BLUE}, {AT(-200, 0), YELLOW});
    CHECK_EQ_UINT(grey_one.id, scene_api->animation_get(managed_id).id);
    while (core_api->get_resource_state(managed_id) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    PROBE({AT(200, 0), {srgb_byte(0.5), srgb_byte(0.5), srgb_byte(0.5), 255}, 1});
}

BODY(creating_elsewhere)

TEST_CHILD(creates_elsewhere) {
    test_register_builtins();
    test_get_apis();
    run_drawn(body_creating_elsewhere);
}

TEST(an_animation_made_in_a_background_job_shows_once_uploaded_and_a_managed_one_goes_with_its_id_keeping_its_handle) {
    struct test_child child;
    SPAWN(creates_elsewhere, &child);
    check_child(&child);
}

// ---- a scene not updated keeps its time, and its next update counts the time since its last

// Whether the update callback updates the scene, which no render draws.
static bool updating;

static void update_while_updating(void *) {
    if (updating) scene_api->update(scene);
}

static void render_nothing(void *, cog_gfx_texture) {}

static void keeping_time(void) {
    cog_entity entity;
    scene = bare_entity(&scene_world, &entity);
    scene_api->animation_play(scene, entity, animation_of(timed, 4), true, 0);
    updating = true;
    STEP_TO(entity, 0.25f);
    CHECK_EQ_FLOAT(0.25, scene_api->get_time(scene), 0);
    // Frames go on, and neither the scene's clock nor the entity's time moves.
    updating = false;
    STEP_TO(entity, 0.25f);
    STEP_TO(entity, 0.25f);
    CHECK_EQ_FLOAT(0.25, scene_api->get_time(scene), 0);
    // Updated again, it goes on by the real time since its last update: the three steps since.
    updating = true;
    STEP_TO(entity, 1);
    CHECK_EQ_FLOAT(1, scene_api->get_time(scene), 0);
}

BODY(keeping_time)

TEST_CHILD(keeps_time) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_update(update_while_updating, nullptr);
    platform_api->on_render(render_nothing, nullptr);
    run_in_quarters(body_keeping_time);
}

TEST(a_scene_not_updated_keeps_its_time_and_its_next_update_counts_the_real_time_since_its_last) {
    struct test_child child;
    SPAWN(keeps_time, &child);
    check_child(&child);
}
