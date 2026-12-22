// cog/test.h's driver: cog_test_run offscreen and windowed, steps on a fixed frame time, background work in the steps
// and errors' repeats on their clock, quitting, and the calls refused (api.md, Tests; architecture.md, Testing).
// cog_test_run runs once per process, so each engine test runs its body in a child.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// Steps refused outside cog_test_run's body.

TEST(a_step_outside_cog_test_run_runs_nothing_and_fails) {
    EXPECT_ERROR("platform_api->test_step: valid only in cog_test_run's body");
    CHECK(!platform_api->test_step());
}

// What the callbacks counted: the updates finished, and the renders, which are always given a target.
static uint64_t finished_updates, renders;

static void finish_update(void *) {
    __atomic_fetch_add(&finished_updates, 1, __ATOMIC_SEQ_CST);
}

static uint64_t updates_now(void) {
    return __atomic_load_n(&finished_updates, __ATOMIC_SEQ_CST);
}

static void count_render(void *, cog_gfx_texture) {
    renders++;
}

static void count_both(void) {
    platform_api->on_update(finish_update, nullptr);
    platform_api->on_render(count_render, nullptr);
}

// An offscreen run: its body, the window it never made, and its exit code. On macOS, no NSApplication and no NSWindow.

// Set on the main thread alone, where the child's body runs.
static thread_local bool on_the_main_thread;

static bool body_on_the_main_thread, window_created, window_open_in_offscreen_body;
#if TARGET_OS_OSX
static bool has_application;
static uint32_t windows;
#endif

static void update_reading_the_window(void *) {
    window_created |= platform_api->is_window_created();
}

static int body_stepping_offscreen(void *payload) {
    body_on_the_main_thread = on_the_main_thread;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    window_open_in_offscreen_body = cog_window_is_open();
#if TARGET_OS_OSX
    has_application = cog_macos_has_application();
    windows = cog_macos_window_count();
#endif
    return *(int *)payload;
}

TEST_CHILD(runs_offscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    on_the_main_thread = true;
    platform_api->on_update(update_reading_the_window, nullptr);
    int code = 7;
    CHECK_EQ_INT(7, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_offscreen, &code));
    CHECK(body_on_the_main_thread);
    CHECK(!window_created);
    CHECK(!window_open_in_offscreen_body);
#if TARGET_OS_OSX
    CHECK(!has_application);
    CHECK_EQ_UINT(0, windows);
#endif
}

TEST(an_offscreen_run_calls_the_body_on_the_main_thread_makes_no_window_and_returns_its_exit_code) {
    struct test_child child;
    SPAWN(runs_offscreen, &child);
    check_child(&child);
}

// Updates per step: one at the default rate, two at 120, each finished as the step returns.

static void check_updates_per_step(int steps, uint64_t each) {
    for (int i = 0; i < steps; i++) {
        uint64_t before = updates_now();
        CHECK(platform_api->test_step());
        CHECK_EQ_UINT(each, updates_now() - before);
    }
}

static void step_at_60_then_120(void) {
    check_updates_per_step(5, 1);
    platform_api->set_update_rate(120, 0);
    check_updates_per_step(5, 2);
}

static int body_counting_updates(void *) {
    step_at_60_then_120();
    return 0;
}

TEST_CHILD(counts_updates_per_step) {
    cog_plugin_register_builtins();
    test_get_apis();
    count_both();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_counting_updates, nullptr));
}

TEST(each_step_runs_one_update_at_the_default_rate_and_two_at_120_finished_as_it_returns) {
    struct test_child child;
    SPAWN(counts_updates_per_step, &child);
    check_child(&child);
}

static int body_counting_updates_from_the_start_at_120(void *) {
    check_updates_per_step(3, 2);
    return 0;
}

TEST_CHILD(counts_updates_at_120_from_the_start) {
    cog_plugin_register_builtins();
    test_get_apis();
    count_both();
    platform_api->set_update_rate(120, 0);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_counting_updates_from_the_start_at_120,
                                 nullptr));
}

TEST(at_rate_120_the_first_step_runs_two_updates_too) {
    struct test_child child;
    SPAWN(counts_updates_at_120_from_the_start, &child);
    check_child(&child);
}

// Two runs of one test: the updates and renders of each step, written as "updates/renders " per step.

static int body_writing_counts(void *) {
    for (int i = 0; i < 12; i++) {
        platform_api->test_step();
        printf("%llu/%llu ", (unsigned long long)updates_now(), (unsigned long long)renders);
    }
    printf("\n");
    return 0;
}

TEST_CHILD(writes_counts_per_step) {
    cog_plugin_register_builtins();
    test_get_apis();
    count_both();
    // 1.2 updates per step: those whose slots fall before each step's end.
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .frame_time = 1.0f / 50}, body_writing_counts,
                                 nullptr));
}

TEST(two_runs_of_one_test_give_the_same_updates_and_renders_step_by_step) {
    struct test_child first, second;
    SPAWN(writes_counts_per_step, &first);
    SPAWN(writes_counts_per_step, &second);
    const char *counts = "2/1 3/2 4/3 5/4 6/5 8/6 9/7 10/8 11/9 12/10 14/11 15/12 \n";
    CHECK_EQ_STR(counts, after_version(&first));
    CHECK_EQ_STR(counts, after_version(&second));
    CHECK_EQ_INT(0, first.exit_code);
    CHECK_EQ_INT(0, second.exit_code);
}

// Offscreen renders: once per step, with a target a pass clears, in the screen format, which a probe reads back.

static cog_gfx_format format_in_body;
static bool errors_left;

static void render_clearing(void *, cog_gfx_texture target) {
    count_render(nullptr, target);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    gfx_api->pass_end();
    errors_left |= *core_api->get_last_error() != 0;
    probe_read(target);
}

static void check_renders_per_step(void) {
    for (uint64_t i = 1; i <= 5; i++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_UINT(i, renders);
    }
}

// The clear colour at the target's centre: linear 0.25, 0.5 and 0.75, sRGB-encoded as the target stores them, each
// within the rounding.
static void probe_the_clear(void) {
    PROBE({32, 16, {SCREEN_BYTES(srgb_byte(0.25), srgb_byte(0.5), srgb_byte(0.75))}, 1});
}

static int body_rendering(void *) {
    format_in_body = gfx_api->get_screen_format();
    check_renders_per_step();
    probe_the_clear();
    return 0;
}

TEST_CHILD(renders_offscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {64, 32}}, body_rendering, nullptr));
    CHECK_EQ_INT(COG_GFX_FORMAT_BGRA8_SRGB, format_in_body);
    CHECK(!errors_left);
}

TEST(offscreen_each_step_renders_once_into_a_target_in_the_screen_format_bgra8_srgb_which_a_probe_reads_back_cleared) {
    struct test_child child;
    SPAWN(renders_offscreen, &child);
    check_child(&child);
}

// Quitting from the update.

static void quit_on_the_third_update(void *) {
    if (__atomic_add_fetch(&finished_updates, 1, __ATOMIC_SEQ_CST) == 3) platform_api->quit();
}

static bool stepped[4];

static int body_stepping_past_quit(void *) {
    for (int i = 0; i < 4; i++) stepped[i] = platform_api->test_step();
    return 0;
}

TEST_CHILD(quits_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(quit_on_the_third_update, nullptr);
    platform_api->on_render(count_render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_past_quit, nullptr));
    CHECK(stepped[0]);
    CHECK(stepped[1]);
    CHECK(!stepped[2]);
    CHECK(!stepped[3]);
    // The step that quit rendered nothing after its update, and the one after ran nothing.
    CHECK_EQ_UINT(3, updates_now());
    CHECK_EQ_UINT(2, renders);
}

TEST(once_the_update_calls_cog_quit_the_step_returns_false_and_later_steps_run_nothing) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(quits_from_the_update, &child);
    check_child(&child);
}

// Background work in the steps: a load's jobs run on the main thread, one round a step, the same with worker threads as
// in single-thread mode, which this test's one count of steps holds in both.

// A file system whose reads background jobs complete, as the disk's, each file holding its payload, a cog_bytes.
typedef struct file_read {
    cog_fs_request request;
    cog_bytes bytes;
} file_read;

static bool complete_file_read(void *payload, uint32_t) {
    file_read *read = payload;
    platform_api->fs_complete_read(read->request, COG_FS_OK, read->bytes);
    core_api->free(read);
    return true;
}

static void read_file(void *payload, cog_fs_request request, const char *) {
    file_read *read = core_api->alloc(sizeof *read);
    *read = (file_read){request, *(const cog_bytes *)payload};
    core_api->job_release(core_api->job_run(complete_file_read, read, 1, COG_JOB_BACKGROUND));
}

static void stat_file(void *payload, cog_fs_request request, const char *) {
    platform_api->fs_complete_stat(request, COG_FS_OK, (cog_fs_entry){.size = ((const cog_bytes *)payload)->size});
}

static void list_file(void *, cog_fs_request request, const char *) {
    platform_api->fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

// Mounts such a file system at path, each of its files holding *bytes, which stay.
static void mount_files(const char *path, cog_bytes *bytes) {
    cog_fs fs = platform_api->fs_create(
        &(cog_fs_reader){.read = read_file, .stat = stat_file, .list = list_file}, bytes);
    platform_api->fs_mount_read_only(fs, path, 0);
}

static uint32_t level_loads, loads_off_the_main_thread;

// The level's loader loads its part, level/b, too.
static void load_level(void *, cog_resource res, const char *id, cog_bytes file, bool) {
    level_loads++;
    loads_off_the_main_thread += core_api->job_get_thread_index() != 0;
    static const char *const part = "level/b";
    if (strcmp(id, part) != 0) core_api->resources_load(&part, 1);
    core_api->data_create(res, file);
}

static const char *const level_id = "level/a";

// The steps the level takes to load.
constexpr uint32_t level_steps = 3;

static void load_level_from_the_update(void *) {
    if (core_api->get_resource_state(level_id) == COG_RESOURCE_FAILED) core_api->resources_load(&level_id, 1);
}

// Steps until the level and its part are READY, which takes level_steps.
static void check_level_loads(void) {
    uint32_t steps = 0;
    do {
        CHECK(platform_api->test_step());
        steps++;
    } while (core_api->get_resource_state(level_id) == COG_RESOURCE_PENDING ||
             core_api->get_resource_state("level/b") == COG_RESOURCE_PENDING);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(level_id));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("level/b"));
    CHECK_EQ_UINT(level_steps, steps);
}

static void check_loading(void) {
    static cog_bytes level = {"level", 5};
    mount_files("level", &level);
    cog_plugin_register_loader("level/*", true, load_level, nullptr);
    core_api->resources_load(&level_id, 1);
    CHECK_EQ_UINT(0, level_loads);
    check_level_loads();
    // The same again, asked for by the update, on its worker.
    core_api->resources_unload(&level_id, 1);
    platform_api->on_update(load_level_from_the_update, nullptr);
    check_level_loads();
    CHECK_EQ_UINT(4, level_loads);
    CHECK_EQ_UINT(0, loads_off_the_main_thread);
}

static int body_loading(void *) {
    check_loading();
    return 0;
}

TEST_CHILD(loads_in_the_steps) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_loading, nullptr));
}

TEST(a_load_finishes_at_the_same_step_with_workers_as_in_single_thread_mode_its_jobs_on_the_main_thread) {
    struct test_child child;
    SPAWN(loads_in_the_steps, &child);
    check_child(&child);
}

// A file and an image, read and decoded in the same steps on the web, whose browser fetches the one and decodes the
// other, as natively, which this test's counts of steps hold in both.

static const uint8_t picture_png[] = {
#embed "../served/files/pictures/dot.png"
};

static const char *const picture_id = "pictures/dot.png";

static void check_loading_a_picture(void) {
#if !defined(__wasm__)
    // The web reads it over HTTP, beside its page, through the default mount.
    static cog_bytes picture = {picture_png, sizeof picture_png};
    mount_files("pictures", &picture);
#endif
    // A file is read in the step after its call, and an image decoded in it, its texture made at the next.
    cog_file file = platform_api->file_read(picture_id);
    cog_gfx_texture texture =
        gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(picture_png), false);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(file));
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(file));
    CHECK_EQ_UINT(sizeof picture_png, platform_api->file_get_data(file).size);
    platform_api->file_close(file);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(texture));
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(texture));
    gfx_api->texture_destroy(texture);
    // The same loaded by its id: read in one step, its loader run and its image decoded in the next, its texture made
    // at the third.
    core_api->resources_load(&picture_id, 1);
    for (int i = 0; i < 2; i++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state(picture_id));
    }
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(picture_id));
}

static int body_loading_a_picture(void *) {
    check_loading_a_picture();
    return 0;
}

TEST_CHILD(loads_a_picture_in_the_steps) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_loading_a_picture, nullptr));
}

TEST(a_file_and_an_image_load_in_the_same_steps_on_the_web_as_natively) {
    struct test_child child;
    SPAWN(loads_a_picture_in_the_steps, &child);
    check_child(&child);
}

// A wait in the update for a background job whose item waits for the next step.

static bool item_let;
static cog_job unfinished;
static bool done_after_the_wait;

static bool finish_once_let(void *, uint32_t) {
    return item_let;
}

static void wait_for_the_item(void *) {
    if (unfinished.id) return;
    unfinished = core_api->job_run(finish_once_let, nullptr, 1, COG_JOB_BACKGROUND);
    core_api->job_wait(unfinished);
    done_after_the_wait = core_api->job_is_done(unfinished);
}

static void check_waiting_in_the_update(void) {
    platform_api->on_update(wait_for_the_item, nullptr);
    platform_api->test_step();
    CHECK(!done_after_the_wait);
    CHECK(!core_api->job_is_done(unfinished));
    item_let = true;
    platform_api->test_step();
    CHECK(core_api->job_is_done(unfinished));
    core_api->job_release(unfinished);
}

static int body_waiting_in_the_update(void *) {
    check_waiting_in_the_update();
    return 0;
}

TEST_CHILD(waits_in_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_waiting_in_the_update, nullptr));
}

TEST(a_wait_on_a_background_job_whose_item_returned_false_logs_it_and_returns_the_job_unfinished) {
    struct test_child child;
    SPAWN(waits_in_the_update, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logged = after_version(&child);
    CHECK(strncmp(logged, "ERROR: core_api->job_wait: job 0x", 33) == 0);
    CHECK_EQ_PTR(logged + strlen(logged) - 1, strchr(logged, '\n'));
}

// Once the test's run has ended, the workers run background work again, what the run left queued too.

static bool count_item(void *payload, uint32_t) {
    __atomic_fetch_add((uint32_t *)payload, 1, __ATOMIC_SEQ_CST);
    return true;
}

static uint32_t left_items;
static cog_job left_job;

static uint32_t items_run_in_the_body;

static int body_leaving_a_job(void *) {
    platform_api->test_step();
    left_job = core_api->job_run(count_item, &left_items, 4, COG_JOB_BACKGROUND);
    items_run_in_the_body = __atomic_load_n(&left_items, __ATOMIC_SEQ_CST);
    return 0;
}

TEST_CHILD(leaves_a_background_job) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_leaving_a_job, nullptr));
    CHECK_EQ_UINT(0, items_run_in_the_body);
    if (core_api->job_get_worker_count() == 0) return; // nothing runs it any more
    while (!core_api->job_is_done(left_job)) {}
    CHECK_EQ_UINT(4, left_items);
}

TEST(a_background_job_left_as_the_run_ends_is_the_workers_where_there_are_some) {
    struct test_child child;
    SPAWN(leaves_a_background_job, &child);
    check_child(&child);
}

// An error's repeats, counted by the steps' clock: logged anew as the run starts, then every 60 steps, however fast
// they run, and anew once it has ended.

static void fail_again(void) {
    core_api->fail_at_call("test", "again");
}

static int body_failing_each_step(void *) {
    fail_again();
    for (int i = 0; i < 180; i++) {
        platform_api->test_step();
        fail_again();
    }
    return 0;
}

TEST_CHILD(fails_each_step) {
    cog_plugin_register_builtins();
    test_get_apis();
    fail_again();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_failing_each_step, nullptr));
    fail_again();
}

TEST(an_error_repeated_each_step_is_logged_every_60_steps_and_anew_as_the_run_starts_and_ends) {
    struct test_child child;
    SPAWN(fails_each_step, &child);
    CHECK_EQ_INT(0, child.exit_code);
    int version = core_api->get_version();
    char expected[512];
    snprintf(expected, sizeof expected,
             "ERROR: test: again\n"
             "INFO: cog %d.%d.%d\n"
             "ERROR: test: again\n"
             "ERROR: test: again (repeated 59 times)\n"
             "ERROR: test: again (repeated 59 times)\n"
             "ERROR: test: again (repeated 59 times)\n"
             "ERROR: test: again\n",
             version / 1000000, version / 1000 % 1000, version % 1000);
    CHECK_EQ_STR(expected, child.output);
}

#if TARGET_OS_IOS

// On iOS platform_api->quit does nothing: every step goes on, updating and rendering, and nothing is logged.

TEST_CHILD(goes_on_after_cog_quit) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(quit_on_the_third_update, nullptr);
    platform_api->on_render(count_render, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_past_quit, nullptr));
    for (int i = 0; i < 4; i++) CHECK(stepped[i]);
    CHECK_EQ_UINT(4, updates_now());
    CHECK_EQ_UINT(4, renders);
}

TEST(on_ios_once_the_update_calls_cog_quit_every_step_goes_on_and_nothing_is_logged) {
    struct test_child child;
    SPAWN(goes_on_after_cog_quit, &child);
    check_child(&child);
}

#endif

// The calls refused: a second run, a step from a callback, and wrong arguments.

static int body_returning_0(void *) {
    return 0;
}

static bool stepped_from_the_render = true;

static void render_stepping(void *, cog_gfx_texture) {
    stepped_from_the_render &= platform_api->test_step();
}

static int body_stepping_once(void *) {
    platform_api->test_step();
    return 0;
}

TEST_CHILD(runs_twice_and_steps_from_the_render) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_stepping, nullptr);
    CHECK_EQ_INT(1, cog_test_run(nullptr, body_returning_0, nullptr));
    CHECK_EQ_INT(1, cog_test_run(&(cog_test_desc){.offscreen = true}, nullptr, nullptr));
    CHECK_EQ_INT(1, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {0, 720}}, body_returning_0, nullptr));
    CHECK_EQ_INT(1, cog_test_run(&(cog_test_desc){.offscreen = true, .frame_time = -1}, body_returning_0, nullptr));
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_once, nullptr));
    CHECK(!stepped_from_the_render);
    CHECK_EQ_INT(1, cog_test_run(&(cog_test_desc){.offscreen = true}, body_returning_0, nullptr));
}

TEST(cog_test_run_refuses_wrong_arguments_and_a_second_run_and_a_step_from_a_callback_fails) {
    struct test_child child;
    SPAWN(runs_twice_and_steps_from_the_render, &child);
    CHECK_EQ_INT(0, child.exit_code);
    int version = core_api->get_version();
    char expected[512];
    snprintf(expected, sizeof expected,
             "ERROR: cog_test_run: desc is NULL\n"
             "ERROR: cog_test_run: body is NULL\n"
             "ERROR: cog_test_run: {0, 720}: a side is 0 or less\n"
             "ERROR: cog_test_run: frame_time is -1, not 0 or more\n"
             "INFO: cog %d.%d.%d\n"
             "ERROR: platform_api->test_step: valid only in cog_test_run's body, outside callbacks and jobs\n"
             "ERROR: cog_test_run: runs once per process\n",
             version / 1000000, version / 1000 % 1000, version % 1000);
    CHECK_EQ_STR(expected, child.output);
}

#if TARGET_OS_IOS

#include <CoreFoundation/CoreFoundation.h>

// On iOS a windowed run needs an app, which a plain executable spawned in the Simulator is not: cog_test_run fails it,
// saying so, before UIKit, which would end the process. Where this program runs as a Simulator app, as iOS's test
// runner runs it where a spawned process gets no Metal, its children are its bundle's executable too, which
// cog_test_run cannot tell from an app's.

TEST_CHILD(runs_windowed_outside_an_app) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(1, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_returning_0, nullptr));
}

TEST(on_ios_a_windowed_run_outside_an_app_fails_saying_it_needs_one) {
    if (CFBundleGetIdentifier(CFBundleGetMainBundle()))
        SKIP("this program runs as an app, whose bundle its children share, so none runs outside an app");
    struct test_child child;
    SPAWN(runs_windowed_outside_an_app, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: cog_test_run: a window needs an app: a plain executable, as xcrun simctl spawn runs, runs "
                 "offscreen tests only\n",
                 child.output);
}

#endif

// A windowed run: the window open before the body, at the desc's size in pixels as the system reported it, and steps
// rendering to its surface. On macOS, one NSWindow, its content that size in pixels.

static bool window_open_in_body;
static cog_size window_reported_in_body;
#if TARGET_OS_OSX
static bool one_nswindow_in_body;
static double window_pixels_w, window_pixels_h;
#endif

// Whether the windowed body found the window occluded after a step, and so printed run.h's never_drawn. Kept from that
// step on, since a later acquire may find the window shown again.
static bool body_saw_occlusion;

static int body_windowed(void *) {
    window_open_in_body = cog_window_is_open();
    window_reported_in_body = cog_window_reported()->size;
#if TARGET_OS_OSX
    one_nswindow_in_body = cog_macos_window_count() == 1 && cog_macos_has_application();
    cog_macos_window_info info;
    cog_macos_read_window(&info);
    window_pixels_w = info.width * info.scale;
    window_pixels_h = info.height * info.scale;
#endif
    // The web's device comes some steps after the window opens, rendering from the step it comes in: the renders
    // counted are the three steps' after it.
    while (!cog_gfx_has_device()) platform_api->test_step();
    renders = 0;
    for (int i = 0; i < 3; i++) {
        platform_api->test_step();
        if (cog_gfx_window_occluded) {
            body_saw_occlusion = true;
            printf("%s\n", never_drawn);
            return 0;
        }
    }
    return 0;
}

TEST_CHILD(runs_windowed) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_window, nullptr);
    platform_api->on_render(render_clearing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_windowed, nullptr));
    if (body_saw_occlusion) return;
    CHECK(window_open_in_body);
    CHECK_EQ_FLOAT(320, window_reported_in_body.w, 0);
    CHECK_EQ_FLOAT(240, window_reported_in_body.h, 0);
#if TARGET_OS_OSX
    CHECK(one_nswindow_in_body);
    CHECK_EQ_FLOAT(320, window_pixels_w, 0);
    CHECK_EQ_FLOAT(240, window_pixels_h, 0);
#endif
    CHECK(window_created);
    CHECK_EQ_UINT(3, renders);
    CHECK(!errors_left);
}

TEST(a_windowed_run_opens_the_window_at_its_size_before_the_body_and_its_steps_render_to_the_surface_without_errors) {
    struct test_child child;
    SPAWN_DRAWN(runs_windowed, &child);
    check_child(&child);
}

#if TARGET_OS_OSX

// A windowed run's window floats above other applications' normal windows and joins every Space, so the window server
// shows it while the user works in another application. On a fake surface, so no GPU device is made.

static cog_macos_window_info floating;

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static int body_reading_the_window(void *) {
    cog_macos_read_window(&floating);
    return 0;
}

TEST_CHILD(floats_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_window, nullptr));
    CHECK(floating.above_normal);
    CHECK(floating.on_every_space);
}

TEST(a_windowed_runs_window_sits_above_normal_windows_and_joins_every_space) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(floats_the_window, &child);
    check_child(&child);
}

#endif

#if defined(__wasm__)

// cog_test_run on the web, each step waiting for the browser's next animation frame through JSPI. Offscreen, nothing
// renders until gfx's web device; the canvas is the window.

static uint64_t web_updates;

static void count_web_update(void *) {
    web_updates++;
}

// Ten steps at the default rate: one update each, finished as each returns, ten in all.

static void step_ten_times(void) {
    for (uint64_t i = 1; i <= 10; i++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_UINT(i, web_updates);
    }
}

static int body_stepping_ten_times(void *) {
    step_ten_times();
    return 0;
}

TEST_CHILD(web_steps_ten_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(count_web_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_ten_times, nullptr));
    CHECK_EQ_UINT(10, web_updates);
}

TEST(on_the_web_ten_steps_at_the_default_rate_run_exactly_ten_updates) {
    struct test_child child;
    SPAWN(web_steps_ten_frames, &child);
    check_child(&child);
}

// The body's exit code, returned.

static int body_returning_its_payload(void *payload) {
    platform_api->test_step();
    return *(int *)payload;
}

TEST_CHILD(web_returns_the_bodys_exit_code) {
    cog_plugin_register_builtins();
    test_get_apis();
    int code = 7;
    CHECK_EQ_INT(7, cog_test_run(&(cog_test_desc){.offscreen = true}, body_returning_its_payload, &code));
}

TEST(on_the_web_cog_test_run_returns_the_bodys_exit_code) {
    struct test_child child;
    SPAWN(web_returns_the_bodys_exit_code, &child);
    check_child(&child);
}

// Quitting from the third update: the steps after it return false and run nothing.

static void quit_on_the_third_web_update(void *) {
    if (++web_updates == 3) platform_api->quit();
}

static bool web_stepped[5];

static int body_stepping_past_the_quit(void *) {
    for (int i = 0; i < 5; i++) web_stepped[i] = platform_api->test_step();
    return 0;
}

TEST_CHILD(web_quits_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(quit_on_the_third_web_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_stepping_past_the_quit, nullptr));
    CHECK(web_stepped[0]);
    CHECK(web_stepped[1]);
    CHECK(!web_stepped[2]);
    CHECK(!web_stepped[3]);
    CHECK(!web_stepped[4]);
    CHECK_EQ_UINT(3, web_updates);
}

TEST(on_the_web_once_the_update_quits_test_step_returns_false) {
    struct test_child child;
    SPAWN(web_quits_from_the_update, &child);
    check_child(&child);
}

// Each step waits for one animation frame: a counter the page bumps on every frame, from the body's start, has seen
// one frame more than the steps, its first count made at once.

static void count_frames_over_ten_steps(void) {
    test_web_run_script("window.cogFramesSeen = 0;"
                        "(function count() { window.cogFramesSeen++; requestAnimationFrame(count); })();");
    for (int i = 0; i < 10; i++) platform_api->test_step();
    CHECK_EQ_INT(11, test_web_run_script("return window.cogFramesSeen;"));
}

static int body_counting_frames(void *) {
    count_frames_over_ten_steps();
    return 0;
}

TEST_CHILD(web_waits_a_frame_per_step) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_counting_frames, nullptr));
}

TEST(on_the_web_each_step_waits_for_the_next_animation_frame) {
    struct test_child child;
    SPAWN(web_waits_a_frame_per_step, &child);
    check_child(&child);
}

// Each step returns with the browser owing it nothing: the page counts the fetches, the IndexedDB requests and the
// decodes it has yet to answer. The update and the render ask for more in every step.

static const char count_unanswered[] =
    "window.cogUnansweredRequests = 0;"
    "window.cogRequestsMade = 0;"
    "const count = (promise) => {"
    "  window.cogRequestsMade++;"
    "  window.cogUnansweredRequests++;"
    "  const answered = () => { window.cogUnansweredRequests--; };"
    "  promise.then(answered, answered);"
    "  return promise;"
    "};"
    "const { fetch, createImageBitmap } = window;"
    "window.fetch = (...given) => count(fetch(...given));"
    "window.createImageBitmap = (...given) => count(createImageBitmap(...given));"
    "for (const name of ['get', 'put']) {"
    "  const ask = IDBObjectStore.prototype[name];"
    "  IDBObjectStore.prototype[name] = function (...given) {"
    "    const request = ask.apply(this, given);"
    "    count(new Promise((resolve) => {"
    "      request.addEventListener('success', resolve);"
    "      request.addEventListener('error', resolve);"
    "    }));"
    "    return request;"
    "  };"
    "}";

constexpr int asking_steps = 5;

static cog_file reads_by_update[asking_steps], writes_by_update[asking_steps], reads_by_render[asking_steps];
static int updates_asking, renders_asking;

static void ask_from_the_update(void *) {
    if (updates_asking == asking_steps) return;
    reads_by_update[updates_asking] = platform_api->file_read(picture_id);
    writes_by_update[updates_asking] = platform_api->file_write("saves/slot", (cog_bytes){"save", 4});
    updates_asking++;
    gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(picture_png), false);
}

static void ask_from_the_render(void *, cog_gfx_texture) {
    if (renders_asking < asking_steps) reads_by_render[renders_asking++] = platform_api->file_read("saves/slot");
}

static void check_nothing_unanswered(void) {
    cog_fs_rw saves = platform_api->fs_rw_create_disk("cog-test-tests-unanswered", "saves");
    platform_api->fs_mount_read_write(saves, "saves", 0);
    test_web_run_script(count_unanswered);
    platform_api->on_update(ask_from_the_update, nullptr);
    platform_api->on_render(ask_from_the_render, nullptr);
    for (int i = 0; i < asking_steps + 1; i++) {
        CHECK(platform_api->test_step());
        CHECK_EQ_INT(0, test_web_run_script("return window.cogUnansweredRequests;"));
        // What the step's update asked for is answered in it, and what its render did, after the background jobs, in
        // the next.
        if (i < asking_steps) {
            CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(reads_by_update[i]));
            CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(writes_by_update[i]));
            CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(reads_by_render[i]));
        }
        if (i > 0) CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(reads_by_render[i - 1]));
    }
    // A fetch, a write, a decode and a read of the save a step.
    CHECK_EQ_INT(4 * asking_steps, test_web_run_script("return window.cogRequestsMade;"));
}

static int body_asking_the_browser(void *) {
    check_nothing_unanswered();
    return 0;
}

TEST_CHILD(web_asks_the_browser_in_every_step) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_asking_the_browser, nullptr));
}

TEST(on_the_web_a_step_returns_with_no_fetch_indexeddb_request_or_decode_unanswered) {
    struct test_child child;
    SPAWN(web_asks_the_browser_in_every_step, &child);
    check_child(&child);
}

// The step a visibility change runs cannot wait: what it asks for is answered by the body's next step, before its
// update.

static cog_file asked_as_it_hides;
static cog_file_state file_state_as_page_returns;

static void ask_as_it_hides(void *) {
    asked_as_it_hides = platform_api->file_read(picture_id);
}

static void poll_in_the_update(void *) {
    file_state_as_page_returns = platform_api->file_poll(asked_as_it_hides);
}

static void check_hiding_the_page(void) {
    platform_api->on_app_suspend(ask_as_it_hides, nullptr);
    platform_api->test_step();
    platform_api->on_update(poll_in_the_update, nullptr);
    // Its fetch takes longer than a step's own animation frame.
    test_web_run_script("const { fetch } = window;"
                        "window.fetch = async (...given) => {"
                        "  for (let i = 0; i < 3; i++) await new Promise(requestAnimationFrame);"
                        "  return fetch(...given);"
                        "};");
    test_web_run_script("let state = 'hidden';"
                        "Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => state });"
                        "document.dispatchEvent(new Event('visibilitychange'));"
                        "state = 'visible';"
                        "document.dispatchEvent(new Event('visibilitychange'));");
    CHECK(asked_as_it_hides.id != 0);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(asked_as_it_hides));
    platform_api->test_step();
    CHECK_EQ_INT(COG_FILE_READY, file_state_as_page_returns);
}

static int body_hiding_the_page(void *) {
    check_hiding_the_page();
    return 0;
}

TEST_CHILD(web_asks_as_the_page_hides) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_hiding_the_page, nullptr));
}

TEST(on_the_web_a_file_asked_for_as_the_page_hides_is_read_by_the_next_step) {
    struct test_child child;
    SPAWN(web_asks_as_the_page_hides, &child);
    check_child(&child);
}

// Windowed: the canvas, the window, open before the body, where the browser has WebGPU.

static bool web_window_created_in_body, web_window_created_in_update;

static void update_reading_the_web_window(void *) {
    web_window_created_in_update |= platform_api->is_window_created();
}

static int body_reading_the_web_window(void *) {
    web_window_created_in_body = cog_window_is_open();
    for (int i = 0; i < 3; i++) platform_api->test_step();
    return 0;
}

TEST_CHILD(web_runs_windowed) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_web_window, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_web_window, nullptr));
    CHECK(web_window_created_in_body);
    CHECK(web_window_created_in_update);
}

TEST(on_the_web_a_windowed_run_opens_the_canvas_before_the_body) {
    if (!test_web_run_script("return navigator.gpu !== undefined")) SKIP("the browser has no WebGPU, which the canvas needs");
    struct test_child child;
    SPAWN(web_runs_windowed, &child);
    check_child(&child);
}

#endif
