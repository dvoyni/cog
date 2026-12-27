// The loop's ending of a frame's metrics, and cog.frame (architecture.md, Profiling: Which frame a read is of): once
// each step of cog_test_run and each frame of cog_run, before the plugins' between_updates, minimised too; the time
// the real clock's; no frame while suspended, whose time is in none; and with profiling off no clock read. The rounds
// that draw nothing while an update runs are loop_tests.c's.

#include "cog.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

static void compose_profiling(void) {
    test_register_headless();
    cog_core_metrics_register();
    test_get_apis();
}

static uint64_t read_frame_number(void) {
    uint64_t frame;
    core_api->metrics_read(nullptr, 0, &frame);
    return frame;
}

// How far a difference of two clock reads may round.
constexpr double rounding = 1e-9;

static int body_timing_frames(void *) {
    double before = core_api->get_time();
    platform_api->test_step();
    double between = core_api->get_time();
    if (read_frame_number() != 1) return 1;
    double stepping = core_api->get_time();
    platform_api->test_step();
    double after = core_api->get_time();
    cog_metric_value frame = find_metric("cog.frame");
    if (!frame.name || frame.unit != COG_METRIC_SECONDS || frame.stands) return 2;
    if (frame.value < stepping - between - rounding || frame.value > after - before + rounding) return 3;

    platform_api->test_window_minimize(true);
    platform_api->test_step();
    if (read_frame_number() != 3) return 4;

    platform_api->test_app_suspend();
    platform_api->test_step();
    if (read_frame_number() != 4) return 5;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    if (read_frame_number() != 4) return 6;
    double resuming = core_api->get_time();
    platform_api->test_app_resume();
    platform_api->test_step();
    if (read_frame_number() != 5) return 7;
    if (find_metric("cog.frame").value > core_api->get_time() - resuming + rounding) return 8;
    return 0;
}

TEST_CHILD(ends_a_frame_each_step) {
    compose_profiling();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_timing_frames, nullptr));
}

TEST(each_step_ends_a_frame_timed_by_the_real_clock_the_suspending_one_too_and_none_while_suspended) {
    struct test_child child;
    SPAWN(ends_a_frame_each_step, &child);
    check_child(&child);
}

static uint64_t late_frames;

static void check_frame_ended(void *, uint64_t) {
    if (read_frame_number() != platform_api->loop_frames()) late_frames++;
}

static void quit_on_the_third(void *) {
    if (++updates == 3) platform_api->quit();
}

TEST_CHILD(ends_a_frame_before_between_updates) {
    compose_profiling();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.between_updates = check_frame_ended}, nullptr);
    platform_api->on_update(quit_on_the_third, nullptr);
    cog_run();
    CHECK_EQ_UINT(0, late_frames);
    CHECK_EQ_UINT(2, read_frame_number());
}

TEST(under_cog_run_on_headless_each_frame_has_ended_by_the_plugins_between_updates) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(ends_a_frame_before_between_updates, &child);
    check_child(&child);
}

// ---- profiling off

static const cog_core_api *wrapped_core;
static uint64_t clock_reads;

static double count_clock_read(void) {
    __atomic_fetch_add(&clock_reads, 1, __ATOMIC_RELAXED);
    return wrapped_core->get_time();
}

static void *wrap_clock(void *, const void *current, uint32_t *) {
    static cog_core_api wrapper;
    wrapped_core = current;
    wrapper = *wrapped_core;
    wrapper.get_time = count_clock_read;
    return &wrapper;
}

static int body_stepping(void *) {
    __atomic_store_n(&clock_reads, 0, __ATOMIC_RELAXED);
    for (int i = 0; i < 3; i++) platform_api->test_step();
    if (__atomic_load_n(&clock_reads, __ATOMIC_RELAXED) != 0) return 1;
    return core_api->metrics_read(nullptr, 0, nullptr) == 0 && read_frame_number() == 0 ? 0 : 2;
}

TEST_CHILD(steps_with_profiling_off) {
    test_register_headless();
    cog_api_register(COG_CORE_API, wrap_clock, nullptr);
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_stepping, nullptr));
}

TEST(with_profiling_off_steps_read_no_clock_and_the_list_is_empty) {
    struct test_child child;
    SPAWN(steps_with_profiling_off, &child);
    check_child(&child);
}
