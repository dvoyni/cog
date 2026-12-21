// cog_run and cog_test_run reaching the modules through the registry alone: core and platform required, the registered
// platform's test_run called, gfx, audio and scene each used where the game composed it, and each call they make of
// them seen by a wrapper (api.md, platform; architecture.md, Plugins). Each test composes its child as a game would, so
// each runs its body in a child.

#include "cog.h"
#include "audio_calls.h"
#include "gfx_calls.h"
#include "run.h"
#include "scene_calls.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// What the callbacks counted: the updates finished, and the renders, each with the target it was given.
static uint64_t finished_updates, renders, rendered_into;
static bool window_created;

static void finish_update(void *) {
    __atomic_fetch_add(&finished_updates, 1, __ATOMIC_SEQ_CST);
    window_created |= platform_api->is_window_created();
}

static void count_render(void *, cog_gfx_texture target) {
    renders++;
    if (target.id) rendered_into++;
}

// The bodies: 0 once their steps ran, 1 where one found the engine quit.
static int step_three_times(void *) {
    for (int i = 0; i < 3; i++)
        if (!platform_api->test_step()) return 1;
    return 0;
}

// ---- core and platform required

// The line core's reach writes, where the console takes it: the web's writes none before its abort.
static void check_core_missing(struct test_child *child) {
    CHECK(child->aborted);
#if !defined(__wasm__)
    CHECK_EQ_STR("FATAL: cog requires " COG_CORE_API ", which is not registered: compose first, with "
                 "cog_plugin_register_builtins()\n",
                 child->output);
#endif
}

TEST_CHILD(runs_a_test_without_core) {
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_test_run(&(cog_test_desc){.offscreen = true}, step_three_times, nullptr);
    puts("went on without core");
}

TEST(cog_test_run_without_core_stops_at_once_saying_core_is_missing) {
    struct test_child child;
    SPAWN(runs_a_test_without_core, &child);
    check_core_missing(&child);
}

TEST_CHILD(runs_without_core) {
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_run();
    puts("went on without core");
}

TEST(cog_run_without_core_stops_at_once_saying_core_is_missing) {
    struct test_child child;
    SPAWN(runs_without_core, &child);
    check_core_missing(&child);
}

TEST_CHILD(runs_a_test_without_platform) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_test_run(&(cog_test_desc){.offscreen = true}, step_three_times, nullptr);
    puts("went on without platform");
}

TEST(cog_test_run_without_platform_stops_at_once_with_a_fatal_log_naming_platform) {
    struct test_child child;
    SPAWN(runs_a_test_without_platform, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR("FATAL: cog_test_run requires " COG_PLATFORM_API ", which is not registered: compose first, with "
                 "cog_plugin_register_builtins()\n",
                 child.output);
}

TEST_CHILD(runs_without_platform) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_run();
    puts("went on without platform");
}

TEST(cog_run_without_platform_stops_at_once_with_a_fatal_log_naming_platform) {
    struct test_child child;
    SPAWN(runs_without_platform, &child);
    CHECK(child.aborted);
    CHECK_EQ_STR("FATAL: cog_run requires " COG_PLATFORM_API ", which is not registered: compose first, with "
                 "cog_plugin_register_builtins()\n",
                 child.output);
}

// ---- platform's test_run, which cog_test_run calls

// A platform wrapper seeing cog_test_run arrive: its test_run keeps what it was given and passes it on to the platform
// it wraps, the builtin's.
static const cog_platform_api *wrapped_platform;
static cog_platform_api test_run_wrapper;
static int test_runs_seen;
static const cog_test_desc *desc_seen;
static cog_test_fn body_seen;
static void *payload_seen;

static int see_test_run(const cog_test_desc *desc, cog_test_fn body, void *payload) {
    test_runs_seen++;
    desc_seen = desc;
    body_seen = body;
    payload_seen = payload;
    return wrapped_platform->test_run(desc, body, payload);
}

static void *wrap_test_run(const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    wrapped_platform = (const cog_platform_api *)current;
    test_run_wrapper = *wrapped_platform;
    test_run_wrapper.test_run = see_test_run;
    return &test_run_wrapper;
}

TEST_CHILD(runs_a_test_through_a_wrapped_test_run) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, wrap_test_run);
    test_get_apis();
    platform_api->on_update(finish_update, nullptr);
    static int payload;
    cog_test_desc desc = {.offscreen = true};
    CHECK_EQ_INT(0, cog_test_run(&desc, step_three_times, &payload));
    CHECK_EQ_INT(1, test_runs_seen);
    CHECK(desc_seen == &desc);
    CHECK(body_seen == step_three_times);
    CHECK(payload_seen == &payload);
    // The builtin's test_run ran the body, whose steps ran the updates.
    CHECK_EQ_UINT(3, finished_updates);
}

TEST(cog_test_run_calls_the_registered_platform_s_test_run_which_a_wrapper_sees_and_passes_on) {
    struct test_child child;
    SPAWN(runs_a_test_through_a_wrapped_test_run, &child);
    check_child(&child);
}

// ---- without gfx, headless

// core and platform alone, as a server composes.
static void compose_core_and_platform(void) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    test_get_apis();
}

// A windowed test's body without gfx: its window asked for, its steps run, and the GPU's strings read.
static bool gpu_unnamed;

static int ask_for_the_window_and_step(void *) {
    platform_api->set_window_size((cog_size){320, 240});
    if (step_three_times(nullptr)) return 1;
    cog_platform_info info = platform_api->get_platform_info();
    gpu_unnamed = strcmp(info.gpu_vendor, "") == 0 && strcmp(info.gpu_name, "") == 0;
    return 0;
}

TEST_CHILD(runs_a_windowed_test_without_gfx) {
    compose_core_and_platform();
    CHECK(!gfx_api);
    platform_api->on_update(finish_update, nullptr);
    platform_api->on_render(count_render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, ask_for_the_window_and_step, nullptr));
    CHECK_EQ_UINT(3, finished_updates);
    CHECK_EQ_UINT(0, renders);
    CHECK(!window_created);
    CHECK(gpu_unnamed);
}

TEST(cog_test_run_without_gfx_runs_its_steps_headless_with_no_window_and_nothing_rendered) {
    struct test_child child;
    SPAWN(runs_a_windowed_test_without_gfx, &child);
    check_child(&child);
}

// cog_run without gfx: the window asked for, three updates, then quit.
static void ask_for_the_window_then_quit_on_the_third(void *) {
    platform_api->set_window_size((cog_size){320, 240});
    window_created |= platform_api->is_window_created();
    if (__atomic_add_fetch(&finished_updates, 1, __ATOMIC_SEQ_CST) == 3) platform_api->quit();
}

TEST_CHILD(runs_without_gfx) {
    compose_core_and_platform();
    platform_api->on_update(ask_for_the_window_then_quit_on_the_third, nullptr);
    platform_api->on_render(count_render, nullptr);
    cog_run();
    CHECK(finished_updates >= 3);
    CHECK_EQ_UINT(0, renders);
    CHECK(!window_created);
}

TEST(cog_run_without_gfx_runs_headless_its_window_asked_for_never_opening_and_nothing_rendered) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_without_gfx, &child);
    check_child(&child);
}

// ---- gfx's frames through the registry

TEST_CHILD(steps_through_a_counting_gfx) {
    test_compose_counting_gfx();
    platform_api->on_render(count_render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, step_three_times, nullptr));
    CHECK_EQ_INT(1, TEST_GFX_CALLS(open_offscreen));
    // The web's frames waiting for its device acquire and present too, before the body.
    CHECK(TEST_GFX_CALLS(acquire_offscreen) >= 3);
    CHECK(TEST_GFX_CALLS(present_offscreen) >= 3);
    CHECK_EQ_UINT(3, rendered_into);
    CHECK_EQ_INT(1, TEST_GFX_CALLS(wait_for_gpu));
}

TEST(cog_test_run_opens_acquires_presents_and_waits_for_the_gpu_through_the_registry_s_gfx) {
    struct test_child child;
    SPAWN(steps_through_a_counting_gfx, &child);
    check_child(&child);
}

// ---- the device's loss asked of the registry's gfx

static int lose_the_device_and_step(void *) {
    platform_api->test_lose_device();
    return step_three_times(nullptr);
}

TEST_CHILD(loses_the_device_through_a_counting_gfx) {
    test_compose_counting_gfx();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, lose_the_device_and_step, nullptr));
    CHECK_EQ_INT(1, TEST_GFX_CALLS(lose_device));
}

TEST(platform_api_test_lose_device_asks_the_registry_s_gfx_for_the_loss) {
    struct test_child child;
    SPAWN(loses_the_device_through_a_counting_gfx, &child);
    check_child(&child);
}

// ---- audio through the registry, and none without it

static int suspend_and_resume(void *) {
    if (!platform_api->test_step()) return 1;
    platform_api->test_app_suspend();
    if (!platform_api->test_step()) return 1;
    platform_api->test_app_resume();
    return platform_api->test_step() ? 0 : 1;
}

TEST_CHILD(steps_through_a_counting_audio) {
    test_compose_counting_audio();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, suspend_and_resume, nullptr));
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(start));
    CHECK(!test_audio_calls.started_with_device);
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(suspend));
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(resume));
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(stop));
}

TEST(cog_test_run_starts_suspends_resumes_and_stops_the_mix_through_the_registry_s_audio) {
    struct test_child child;
    SPAWN(steps_through_a_counting_audio, &child);
    check_child(&child);
}

// core, platform and gfx, counted: no audio, and so no audio device, and no scene.
static void compose_without_audio_and_scene(void) {
    cog_plugin_register(COG_CORE_API, cog_core_builtin_plugin);
    cog_plugin_register(COG_PLATFORM_API, cog_platform_builtin_plugin);
    cog_plugin_register(COG_GFX_API, cog_gfx_builtin_plugin);
    cog_plugin_register(COG_GFX_API, test_gfx_calls_gfx);
    test_get_apis();
}

TEST_CHILD(runs_a_test_without_audio) {
    compose_without_audio_and_scene();
    CHECK(!audio_api);
    platform_api->on_update(finish_update, nullptr);
    platform_api->on_render(count_render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, suspend_and_resume, nullptr));
    CHECK(finished_updates >= 2);
    CHECK(rendered_into >= 2);
}

TEST(cog_test_run_without_audio_runs_suspends_and_resumes_with_no_audio_device) {
    struct test_child child;
    SPAWN(runs_a_test_without_audio, &child);
    check_child(&child);
}

// ---- scene's default render and debug update through the registry, and nothing drawn without it

TEST_CHILD(steps_through_a_counting_scene) {
    test_compose_counting_scene();
    platform_api->on_update(finish_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, step_three_times, nullptr));
    CHECK_EQ_INT(3, TEST_SCENE_CALLS(render_default));
    CHECK_EQ_INT(3, TEST_SCENE_CALLS(debug_update));
}

TEST(cog_test_run_renders_by_default_and_updates_the_debug_shapes_through_the_registry_s_scene) {
    struct test_child child;
    SPAWN(steps_through_a_counting_scene, &child);
    check_child(&child);
}

TEST_CHILD(renders_by_default_without_scene) {
    compose_without_audio_and_scene();
    CHECK(!scene_api);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, step_three_times, nullptr));
    CHECK(TEST_GFX_CALLS(present_offscreen) >= 3);
    CHECK_EQ_INT(0, TEST_GFX_CALLS(pass_begin));
    CHECK_EQ_INT(0, TEST_GFX_CALLS(draws));
}

TEST(cog_test_run_without_scene_renders_by_default_drawing_nothing) {
    struct test_child child;
    SPAWN(renders_by_default_without_scene, &child);
    check_child(&child);
}
