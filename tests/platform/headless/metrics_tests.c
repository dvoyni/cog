// The loop's ending of a frame's metrics, cog.frame and the parts it is made of (architecture.md, Profiling: Which
// frame a read is of): once each step of cog_test_run and each frame of cog_run, before the plugins' between_updates,
// minimised too; the time the real clock's; no frame while suspended, whose time is in none; and with profiling off no
// clock read. The rounds that draw nothing while an update runs are loop_tests.c's. The parts are read by a clock the
// test moves alone, each part spending a time of its own. And the process's memory, read once a second by that clock.

#include "cog.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

#include <string.h>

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

// ---- the frame's parts

static void spend_queued_time(void *) {
    spend_time(2);
}

static bool spend_background_time(void *, uint32_t) {
    spend_time(4);
    return true;
}

static void spend_update_time(void *) {
    spend_time(8);
    platform_api->loop_queue(spend_queued_time, nullptr, 0);
}

static void spend_render_time(void *, cog_gfx_texture) {
    spend_time(32);
}

static const cog_gfx_api *wrapped_gfx;

static cog_gfx_texture spend_acquire_time(void) {
    spend_time(128);
    return wrapped_gfx->acquire_offscreen();
}

static void spend_present_time(void) {
    spend_time(64);
    wrapped_gfx->present_offscreen();
}

static void *construct_spending_gfx(void *, const void *current, uint32_t *) {
    static cog_gfx_api wrapper;
    wrapped_gfx = current;
    wrapper = *wrapped_gfx;
    wrapper.acquire_offscreen = spend_acquire_time;
    wrapper.present_offscreen = spend_present_time;
    return &wrapper;
}

typedef struct frame_parts {
    double wait, uploads, background, update, updates, render, present;
} frame_parts;

// The last finished frame's parts, which add up to its time exactly.
static void check_frame_parts(frame_parts expected) {
    CHECK_EQ_FLOAT(expected.wait, find_metric("cog.wait").value, 0);
    CHECK_EQ_FLOAT(expected.uploads, find_metric("cog.uploads").value, 0);
    CHECK_EQ_FLOAT(expected.background, find_metric("cog.background").value, 0);
    CHECK_EQ_FLOAT(expected.update, find_metric("cog.update").value, 0);
    CHECK_EQ_FLOAT(expected.updates, find_metric("cog.updates").value, 0);
    CHECK_EQ_FLOAT(expected.render, find_metric("cog.render").value, 0);
    CHECK_EQ_FLOAT(expected.present, find_metric("cog.present").value, 0);
    CHECK_EQ_FLOAT(expected.wait + expected.uploads + expected.background + expected.update + expected.render +
                       expected.present,
                   find_metric("cog.frame").value, 0);
}

static int body_spending_time(void *) {
    platform_api->set_update_rate(120, 0); // two a step
    platform_api->loop_queue(spend_queued_time, nullptr, 0);
    core_api->job_release(core_api->job_run(spend_background_time, nullptr, 1, COG_JOB_BACKGROUND));
    spend_time(1);
    platform_api->test_step();
    check_frame_parts((frame_parts){
        .wait = 1 + 128,
        .uploads = 3 * 2,
        .background = 4,
        .update = 2 * 8,
        .updates = 2,
        .render = 32,
        .present = 64,
    });

    platform_api->loop_pause();
    platform_api->test_step();
    check_frame_parts((frame_parts){.wait = 128, .render = 32, .present = 64});
    platform_api->loop_step(1);
    platform_api->test_step();
    check_frame_parts(
        (frame_parts){.wait = 128, .uploads = 2, .update = 8, .updates = 1, .render = 32, .present = 64});
    platform_api->loop_resume();

    platform_api->test_app_suspend();
    spend_time(1);
    platform_api->test_step();
    check_frame_parts((frame_parts){.wait = 1, .update = 8, .updates = 1});
    spend_time(1000);
    platform_api->loop_queue(spend_queued_time, nullptr, 0);
    platform_api->test_step();
    platform_api->test_app_resume();
    spend_time(1);
    platform_api->test_step();
    check_frame_parts((frame_parts){
        .wait = 1 + 128, .uploads = 2 * 2, .update = 2 * 8, .updates = 2, .render = 32, .present = 64});

    platform_api->test_window_minimize(true);
    platform_api->test_step();
    check_frame_parts((frame_parts){.uploads = 2 * 2, .update = 2 * 8, .updates = 2});
    return 0;
}

TEST_CHILD(times_a_frame_s_parts) {
    test_register_headless();
    cog_core_metrics_register();
    register_spent_clock();
    cog_api_register(COG_GFX_API, construct_spending_gfx, nullptr);
    test_get_apis();
    platform_api->on_update(spend_update_time, nullptr);
    platform_api->on_render(spend_render_time, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_spending_time, nullptr));
}

TEST(a_frame_s_parts_add_up_to_its_time_with_no_update_s_while_paused_and_none_of_a_suspended_time) {
    struct test_child child;
    SPAWN(times_a_frame_s_parts, &child);
    CHECK_EQ_INT(0, child.exit_code); // its output tells of the pause and the resume
}

// ---- the process's memory

static int body_holding_a_block(void *) {
    platform_api->test_step();
    cog_metric_value first_reading = find_metric("cog.platform.process_bytes");
    if (!first_reading.name || first_reading.unit != COG_METRIC_BYTES) return 1;
    if (!first_reading.stands || first_reading.value <= 0) return 1;

    constexpr size_t size = (32 << 20) - 4096; // with its header under the power of two the web's allocator rounds to
    void *block = core_api->alloc(size);
    memset(block, 1, size); // resident only once written
    spend_time(0.5);
    platform_api->test_step();
    if (find_metric("cog.platform.process_bytes").value != first_reading.value) return 2;
    spend_time(0.5);
    platform_api->test_step();
    double grown_bytes = find_metric("cog.platform.process_bytes").value - first_reading.value;
    core_api->free(block);
    // About the block: the system may take back or give a little else meanwhile.
    return grown_bytes > size / 2.0 && grown_bytes < size * 2.0 ? 0 : 3;
}

TEST_CHILD(holds_a_block) {
    test_register_headless();
    cog_core_metrics_register();
    register_spent_clock();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_holding_a_block, nullptr));
}

TEST(the_process_s_bytes_stand_from_the_first_frame_and_are_read_again_a_second_later) {
    struct test_child child;
    SPAWN(holds_a_block, &child);
    check_child(&child);
}

// ---- before between_updates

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

static void count_an_update(void *) {
    updates++;
}

static int body_stepping(void *) {
    platform_api->on_update(count_an_update, nullptr);
    __atomic_store_n(&clock_reads, 0, __ATOMIC_RELAXED);
    for (int i = 0; i < 3; i++) platform_api->test_step();
    if (updates != 3 || __atomic_load_n(&clock_reads, __ATOMIC_RELAXED) != 0) return 1;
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
