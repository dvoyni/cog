// Animations (api.md, scene; architecture.md, Scene, Time and animation): creates refused, stale animations and nodes,
// handle 0 and node calls from a background job, in this process; then, each in a child stepping an offscreen
// cog_test_run a quarter of a second at a time, a test shader reading each node's animation data, its time and its
// fade through cog:wgsl/scene, read back at probe pixels: the time advanced by the frame time times the time scale,
// looped or held, continued at a new speed, a fade halfway, a cut, a stop, an animation created in a background job,
// and a managed animation gone with its id.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float red[] = {1, 0, 0, 0};

// ---- creates refused

TEST(an_animation_whose_duration_is_not_a_positive_finite_number_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_animation_create: duration is 0, not a finite number above 0");
    EXPECT_ERROR("cog_animation_create: duration is -1, not a finite number above 0");
    EXPECT_ERROR("cog_animation_create: duration is nan, not a finite number above 0");
    EXPECT_ERROR("cog_animation_create: duration is inf, not a finite number above 0");
    const float durations[] = {0, -1, NAN, INFINITY};
    const char *messages[] = {"cog_animation_create: duration is 0, not a finite number above 0",
                              "cog_animation_create: duration is -1, not a finite number above 0",
                              "cog_animation_create: duration is nan, not a finite number above 0",
                              "cog_animation_create: duration is inf, not a finite number above 0"};
    for (int i = 0; i < 4; i++) {
        CHECK_EQ_UINT(0, cog_animation_create(cog_new_resource_id(), COG_BYTES(red), durations[i]).id);
        CHECK_EQ_STR(messages[i], cog_get_last_error());
    }
}

TEST(an_animation_whose_data_has_a_size_and_no_pointer_is_0_and_sets_the_last_error) {
    EXPECT_ERROR("cog_animation_create: data.ptr is NULL with a size of 16");
    CHECK_EQ_UINT(0, cog_animation_create(cog_new_resource_id(), (cog_bytes){nullptr, 16}, 1).id);
    CHECK_EQ_STR("cog_animation_create: data.ptr is NULL with a size of 16", cog_get_last_error());
}

TEST(an_animation_with_no_data_is_created_into_a_new_resource_id_and_destroyed) {
    cog_resource res = cog_new_resource_id();
    cog_animation animation = cog_animation_create(res, (cog_bytes){}, 1);
    CHECK_EQ_UINT(res.id, animation.id);
    cog_animation_destroy(animation);
    // Handle 0 is ignored silently.
    CHECK_EQ_UINT(0, cog_animation_create((cog_resource){}, COG_BYTES(red), 1).id);
    cog_animation_destroy((cog_animation){});
}

// ---- playing outside a render: the scene's time stays 0

TEST(a_node_playing_nothing_or_an_animation_on_a_scene_never_rendered_reads_time_0) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(node), 0);
    cog_animation animation = cog_animation_create(cog_new_resource_id(), COG_BYTES(red), 1);
    cog_legacy_node_play_animation(node, animation, true, 0);
    cog_legacy_node_set_animation_speed(node, 2);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(node), 0);
    cog_legacy_node_stop_animation(node);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(node), 0);
    cog_animation_destroy(animation);
    cog_scene_destroy(scene);
}

TEST(a_fade_or_speed_that_is_not_a_finite_number_of_0_or_more_is_refused_and_sets_the_last_error) {
    EXPECT_ERROR("cog_legacy_node_play_animation: fade_seconds is -1, not a finite number of 0 or more");
    EXPECT_ERROR("cog_legacy_node_play_animation: fade_seconds is nan, not a finite number of 0 or more");
    EXPECT_ERROR("cog_legacy_node_set_animation_speed: speed is inf, not a finite number");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_animation animation = cog_animation_create(cog_new_resource_id(), COG_BYTES(red), 1);
    cog_legacy_node_play_animation(node, animation, true, -1);
    CHECK_EQ_STR("cog_legacy_node_play_animation: fade_seconds is -1, not a finite number of 0 or more",
                 cog_get_last_error());
    cog_legacy_node_play_animation(node, animation, true, NAN);
    CHECK_EQ_STR("cog_legacy_node_play_animation: fade_seconds is nan, not a finite number of 0 or more",
                 cog_get_last_error());
    cog_legacy_node_set_animation_speed(node, INFINITY);
    CHECK_EQ_STR("cog_legacy_node_set_animation_speed: speed is inf, not a finite number", cog_get_last_error());
    cog_animation_destroy(animation);
    cog_scene_destroy(scene);
}

TEST(a_stale_animation_or_node_played_does_nothing_and_is_logged_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_play_animation: resource 0x");
    EXPECT_ERROR("cog_legacy_node_play_animation: node 0x");
    EXPECT_ERROR("cog_legacy_node_set_animation_speed: node 0x");
    EXPECT_ERROR("cog_legacy_node_stop_animation: node 0x");
    EXPECT_ERROR("cog_legacy_node_get_animation_time: node 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_animation stale = cog_animation_create(cog_new_resource_id(), COG_BYTES(red), 1);
    cog_animation_destroy(stale);
    cog_legacy_node_play_animation(node, stale, true, 0);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_play_animation: resource 0x%016llx is stale",
             (unsigned long long)stale.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    // Nothing was attached: the node plays nothing.
    CHECK(!cog_scene_node_read(node, COG_ANIMATION_STATE));
    cog_animation animation = cog_animation_create(cog_new_resource_id(), COG_BYTES(red), 1);
    cog_legacy_node gone = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(gone);
    cog_legacy_node_play_animation(gone, animation, true, 0);
    snprintf(expected, sizeof expected, "cog_legacy_node_play_animation: node 0x%016llx is stale",
             (unsigned long long)gone.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_legacy_node_set_animation_speed(gone, 2);
    cog_legacy_node_stop_animation(gone);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(gone), 0);
    // Handle 0, the node's or the animation's, logs nothing and leaves the last error as it was.
    snprintf(expected, sizeof expected, "cog_legacy_node_get_animation_time: node 0x%016llx is stale",
             (unsigned long long)gone.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_legacy_node_play_animation(node, (cog_animation){}, true, 0);
    cog_legacy_node_play_animation((cog_legacy_node){}, animation, true, 0);
    cog_legacy_node_set_animation_speed((cog_legacy_node){}, 2);
    cog_legacy_node_stop_animation((cog_legacy_node){});
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time((cog_legacy_node){}), 0);
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK(!cog_scene_node_read(node, COG_ANIMATION_STATE));
    cog_animation_destroy(animation);
    cog_scene_destroy(scene);
}

TEST(an_animation_handle_holding_another_type_or_nothing_is_not_played_and_is_logged) {
    EXPECT_ERROR("cog_legacy_node_play_animation: resource 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_resource empty = cog_new_resource_id();
    cog_legacy_node_play_animation(node, (cog_animation){empty.id}, true, 0);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_play_animation: resource 0x%016llx holds no animation",
             (unsigned long long)empty.id);
    CHECK_EQ_STR(expected, cog_get_last_error());
    CHECK(!cog_scene_node_read(node, COG_ANIMATION_STATE));
    cog_scene_destroy(scene);
}

// The node calls an item makes from a background job.
static bool animate_node(void *payload, uint32_t) {
    cog_legacy_node node = *(cog_legacy_node *)payload;
    cog_legacy_node_play_animation(node, cog_animation_create(cog_new_resource_id(), COG_BYTES(red), 1), true, 0);
    cog_legacy_node_set_animation_speed(node, 2);
    cog_legacy_node_stop_animation(node);
    cog_legacy_node_get_animation_time(node);
    return true;
}

TEST(animation_node_calls_from_a_background_job_do_nothing_and_log_it) {
    EXPECT_ERROR("cog_legacy_node_play_animation: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_set_animation_speed: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_stop_animation: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_get_animation_time: scene and node calls do nothing in a background job");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_job job = cog_job_run(animate_node, &node, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK(!cog_scene_node_read(node, COG_ANIMATION_STATE));
    cog_scene_destroy(scene);
}

#include "offscreen.h"

// A cog_test_run of the offscreen target stepping a quarter of a second, exact in a float and a double, at a time.
static void run_in_quarters(cog_test_fn body) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true,
                                                  .size = {target_width, target_height},
                                                  .frame_time = 0.25f},
                                 body, nullptr));
}

// Each node's animations' data is a linear colour, three floats: the shader shows its animation's colour mixed from
// the previous one's by the fade, blue for none; or, where its instance data's x is 1, its animation's time over 4 as
// grey.
static const char animated_wgsl[] =
    "#include cog:wgsl/scene\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Fragment { @builtin(position) position: vec4f, @location(0) @interpolate(flat) node: u32 }\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f) -> Fragment {\n"
    "    return Fragment(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), i);\n"
    "}\n"
    "fn color_of(animation: CogAnimation) -> vec3f {\n"
    "    if animation.duration == 0.0 { return vec3f(0.0, 0.0, 1.0); }\n"
    "    let at = animation.data_offset;\n"
    "    return vec3f(bitcast<f32>(animation_data[at]), bitcast<f32>(animation_data[at + 1u]),\n"
    "                 bitcast<f32>(animation_data[at + 2u]));\n"
    "}\n"
    "@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {\n"
    "    let playing = cog_animations(in.node);\n"
    "    if instances[cog_slot(in.node)].x == 1.0 { return vec4f(vec3f(cog_animation_time(playing.animation) / 4.0), 1.0); }\n"
    "    let mixed = mix(color_of(playing.previous_animation), color_of(playing.animation), cog_animation_fade(playing));\n"
    "    return vec4f(mixed, 1.0);\n"
    "}\n";

static const float green[] = {0, 1, 0}, yellow[] = {1, 1, 0}, grey[] = {0.5f, 0.5f, 0.5f};

// The time, linear, over 4, as the target stores grey, within one step of rounding.
#define TIME_GREY(time) {srgb_byte((time) / 4.0), srgb_byte((time) / 4.0), srgb_byte((time) / 4.0), 255}, 1

// Makes the scene over black, and its test material in *material, with instance data of 16 bytes: false if the
// engine quit before its shader settled.
static bool make_animated_scene(cog_material *material) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), animated_wgsl, nullptr, 0);
    *material = cog_material_create(cog_new_resource_id(),
                                    &(cog_material_desc){.shader = shader,
                                                         .instance_component = cog_scene_legacy_instance_component(16)});
    return settle_shader(shader);
}

// A square at x, y showing its animation's time.
static cog_legacy_node timing_square(float x, float y, cog_material material) {
    cog_legacy_node node = square((cog_legacy_node){}, x, y, material);
    const float time_mode[] = {1, 0, 0, 0};
    cog_legacy_node_set_material_instance_data(node, 0, COG_BYTES(time_mode));
    return node;
}

static cog_animation animation_of(const float *color, float duration) {
    return cog_animation_create(cog_new_resource_id(), (cog_bytes){color, 3 * sizeof(float)}, duration);
}

// Steps once, then checks node's animation time.
#define STEP_TO(node, time)                                                                                            \
    do {                                                                                                               \
        CHECK(cog_test_step());                                                                                        \
        CHECK_EQ_FLOAT(time, cog_legacy_node_get_animation_time(node), 0);                                                    \
    } while (0)

// ---- the data: each node's animation's, at its data offset

static void reading_the_data(void) {
    cog_material material;
    CHECK(make_animated_scene(&material));
    square((cog_legacy_node){}, -200, 0, material);
    cog_legacy_node first = square((cog_legacy_node){}, 0, 0, material), second = square((cog_legacy_node){}, 200, 0, material);
    cog_legacy_node same = square((cog_legacy_node){}, 100, 0, material);
    cog_animation red_one = animation_of(red, 1), green_one = animation_of(green, 1);
    cog_legacy_node_play_animation(first, red_one, true, 0);
    cog_legacy_node_play_animation(second, green_one, false, 0);
    cog_legacy_node_play_animation(same, red_one, true, 0);
    PROBE({AT(-200, 0), BLUE}, {AT(0, 0), RED}, {AT(200, 0), GREEN}, {AT(100, 0), RED});
}

BODY(reading_the_data)

TEST_CHILD(reads_the_data) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_reading_the_data);
}

TEST(a_shader_reads_each_nodes_animation_data_at_its_data_offset_and_sees_none_for_a_node_playing_nothing) {
    struct test_child child;
    SPAWN(reads_the_data, &child);
    check_child(&child);
}

// ---- the time: the frame time times the time scale each rendered step, looped or held, and at a new speed

static void timing(void) {
    cog_material material;
    CHECK(make_animated_scene(&material));
    cog_legacy_node looping = timing_square(-200, 0, material), held = timing_square(0, 0, material);
    cog_legacy_node_play_animation(looping, animation_of(red, 1), true, 0);
    cog_legacy_node_play_animation(held, animation_of(red, 0.75f), false, 0);
    STEP_TO(looping, 0.25f);
    CHECK_EQ_FLOAT(0.25f, cog_legacy_node_get_animation_time(held), 0);
    STEP_TO(looping, 0.5f);
    STEP_TO(looping, 0.75f);
    CHECK_EQ_FLOAT(0.75f, cog_legacy_node_get_animation_time(held), 0);
    // Looping, it wraps at its duration; not, it holds there.
    STEP_TO(looping, 0);
    CHECK_EQ_FLOAT(0.75f, cog_legacy_node_get_animation_time(held), 0);
    // The shader reads the time the render after this step's update sees, a step on.
    PROBE({AT(-200, 0), TIME_GREY(0.25)}, {AT(0, 0), TIME_GREY(0.75)});
    CHECK_EQ_FLOAT(0.25f, cog_legacy_node_get_animation_time(looping), 0);
    // The time scale applies, and 0 stands still.
    cog_scene_set_time_scale(scene, 2);
    STEP_TO(looping, 0.75f);
    cog_scene_set_time_scale(scene, 0);
    STEP_TO(looping, 0.75f);
    STEP_TO(looping, 0.75f);
    PROBE({AT(-200, 0), TIME_GREY(0.75)});
    cog_scene_set_time_scale(scene, 1);
    STEP_TO(looping, 0);
}

BODY(timing)

TEST_CHILD(times) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_timing);
}

TEST(an_animation_time_advances_by_the_frame_time_times_the_time_scale_wraps_when_looping_and_stands_at_scale_0) {
    struct test_child child;
    SPAWN(times, &child);
    check_child(&child);
}

static void changing_speed(void) {
    cog_material material;
    CHECK(make_animated_scene(&material));
    cog_legacy_node node = timing_square(0, 0, material);
    cog_legacy_node_play_animation(node, animation_of(red, 4), true, 0);
    STEP_TO(node, 0.25f);
    STEP_TO(node, 0.5f);
    // From where it was, at twice the rate; then backwards; then held at 0 speed.
    cog_legacy_node_set_animation_speed(node, 2);
    CHECK_EQ_FLOAT(0.5f, cog_legacy_node_get_animation_time(node), 0);
    STEP_TO(node, 1);
    STEP_TO(node, 1.5f);
    PROBE({AT(0, 0), TIME_GREY(2)});
    cog_legacy_node_set_animation_speed(node, -1);
    STEP_TO(node, 1.75f);
    cog_legacy_node_set_animation_speed(node, 0);
    STEP_TO(node, 1.75f);
    PROBE({AT(0, 0), TIME_GREY(1.75)});
    // An animation played next takes the node's speed.
    cog_legacy_node_set_animation_speed(node, 0.5f);
    cog_legacy_node_play_animation(node, animation_of(red, 4), true, 0);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(node), 0);
    STEP_TO(node, 0.125f);
}

BODY(changing_speed)

TEST_CHILD(changes_speed) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_changing_speed);
}

TEST(after_a_speed_change_the_animation_time_continues_from_where_it_was_at_the_new_rate) {
    struct test_child child;
    SPAWN(changes_speed, &child);
    check_child(&child);
}

// ---- fades, cuts and stops

static void fading(void) {
    cog_material material;
    CHECK(make_animated_scene(&material));
    cog_legacy_node faded = square((cog_legacy_node){}, -200, 0, material), cut = square((cog_legacy_node){}, 0, 0, material);
    cog_legacy_node stopped = square((cog_legacy_node){}, 200, 0, material);
    cog_animation red_one = animation_of(red, 1), green_one = animation_of(green, 1);
    cog_legacy_node_play_animation(faded, red_one, true, 0);
    cog_legacy_node_play_animation(cut, red_one, true, 0);
    cog_legacy_node_play_animation(stopped, red_one, true, 0);
    PROBE({AT(-200, 0), RED}, {AT(0, 0), RED}, {AT(200, 0), RED});
    // Over a second from now: a quarter in at the next render, halfway at the one after.
    cog_legacy_node_play_animation(faded, green_one, true, 1);
    cog_legacy_node_play_animation(cut, green_one, true, 0);
    cog_legacy_node_stop_animation(stopped);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(stopped), 0);
    CHECK(cog_test_step());
    CHECK_EQ_FLOAT(0.25f, cog_legacy_node_get_animation_time(faded), 0);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(stopped), 0);
    PROBE({AT(-200, 0), {0, srgb_byte(0.5), srgb_byte(0.5), 255}, 1}, {AT(0, 0), GREEN}, {AT(200, 0), BLUE});
    // Once the fade has ended, the animation shows alone.
    CHECK(cog_test_step());
    PROBE({AT(-200, 0), GREEN});
    // Fading from nothing is a cut.
    cog_legacy_node_play_animation(stopped, green_one, true, 1);
    PROBE({AT(200, 0), GREEN});
}

BODY(fading)

TEST_CHILD(fades) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_fading);
}

TEST(a_fade_gives_shaders_both_animations_mixed_halfway_through_0_cuts_and_a_stop_leaves_none_at_time_0) {
    struct test_child child;
    SPAWN(fades, &child);
    check_child(&child);
}

// ---- an animation created in a background job, and a managed one gone with its id

static bool create_yellow(void *payload, uint32_t) {
    cog_animation_create(*(cog_resource *)payload, (cog_bytes){yellow, sizeof yellow}, 1);
    return true;
}

static const char managed_id[] = "gen/grey.animation";

static void load_grey(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_animation_create(res, (cog_bytes){grey, sizeof grey}, 1000);
}

static void creating_elsewhere(void) {
    cog_material material;
    CHECK(make_animated_scene(&material));
    cog_legacy_node from_job = square((cog_legacy_node){}, -200, 0, material), managed = square((cog_legacy_node){}, 200, 0, material);
    cog_resource res = cog_new_resource_id();
    cog_job job = cog_job_run(create_yellow, &res, 1, COG_JOB_BACKGROUND);
    while (!cog_job_is_done(job)) CHECK(cog_test_step());
    cog_job_release(job);
    cog_legacy_node_play_animation(from_job, (cog_animation){res.id}, true, 0);
    // A managed one is played while it loads, and shows once it is READY.
    cog_on_resource_request(managed_id, false, load_grey, nullptr);
    cog_animation grey_one = cog_animation_get(managed_id);
    CHECK_EQ_UINT(cog_resource_id(managed_id).id, grey_one.id);
    cog_legacy_node_play_animation(managed, grey_one, true, 0);
    while (cog_get_resource_state(managed_id) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(managed_id));
    CHECK_EQ_UINT(grey_one.id, cog_animation_get(managed_id).id);
    PROBE({AT(-200, 0), YELLOW}, {AT(200, 0), {srgb_byte(0.5), srgb_byte(0.5), srgb_byte(0.5), 255}, 1});
    CHECK(cog_legacy_node_get_animation_time(managed) > 0);
    // Unloading its id destroys it, keeping its handle: the node plays nothing, silently, until it loads again.
    const char *ids[] = {managed_id};
    cog_resources_unload(ids, 1);
    CHECK_EQ_UINT(grey_one.id, cog_resource_id(managed_id).id);
    CHECK_EQ_FLOAT(0, cog_legacy_node_get_animation_time(managed), 0);
    PROBE({AT(200, 0), BLUE}, {AT(-200, 0), YELLOW});
    CHECK_EQ_UINT(grey_one.id, cog_animation_get(managed_id).id);
    while (cog_get_resource_state(managed_id) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    PROBE({AT(200, 0), {srgb_byte(0.5), srgb_byte(0.5), srgb_byte(0.5), 255}, 1});
}

BODY(creating_elsewhere)

TEST_CHILD(creates_elsewhere) {
    cog_on_render(render_scene, nullptr);
    run_in_quarters(body_creating_elsewhere);
}

TEST(an_animation_made_in_a_background_job_shows_once_uploaded_and_a_managed_one_goes_with_its_id_keeping_its_handle) {
    struct test_child child;
    SPAWN(creates_elsewhere, &child);
    check_child(&child);
}
