// The main loop: cog_run windowless, and frames driven through platform's private header with a fake clock and
// surface (api.md, Main loop; architecture.md, Main loop and Threading). The loop runs once per process, so each test
// runs its body in a child.

#include "core/builtin/core.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "metrics.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// What the callbacks saw, in order: U for an update, R for a render, Q for queued work, B for a plugin's
// between_updates, as one string.
static char seen[256];
static size_t seen_length;

static void see(char what) {
    if (seen_length < sizeof seen - 1) seen[seen_length++] = what;
}

// Work queued to see what it is.
typedef struct note {
    char what;
} note;

static void apply_note(void *data) {
    see(((note *)data)->what);
}

static uint64_t updates, renders, acquires, presents;
static uint64_t rendered_state; // the updates run when the last render ran
static uint32_t update_thread, render_thread;

static void count_update(void *) {
    updates++;
    update_thread = core_api->job_get_thread_index();
    see('U');
}

static void count_render(void *, cog_gfx_texture target) {
    renders++;
    rendered_state = updates;
    render_thread = core_api->job_get_thread_index();
    if (target.id == 7) see('R');
}

// The fake clock and surface.

static double now;

static double fake_clock(void) {
    return now;
}

static cog_gfx_texture fake_acquire(void) {
    acquires++;
    return (cog_gfx_texture){7};
}

static void fake_present(void) {
    presents++;
}

static void use_fakes(void) {
    cog_hooks = (cog_loop_hooks){.clock = fake_clock, .acquire = fake_acquire, .present = fake_present};
    platform_api->on_update(count_update, nullptr);
    platform_api->on_render(count_render, nullptr);
}

// Runs frames, each waited for, time moving by dt after each.
static void run_frames(int frames, double dt) {
    for (int i = 0; i < frames; i++) {
        cog_loop_frame();
        cog_loop_wait_for_update();
        now += dt;
    }
}

static void check_child(struct test_child *child) {
    // The first line is the version's; anything after it is a failure's.
    const char *rest = strchr(child->output, '\n');
    CHECK_EQ_STR("", rest ? rest + 1 : child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

// cog_run windowless.

static void quit_on_the_third_update(void *) {
    if (++updates == 3) platform_api->quit();
    update_thread = core_api->job_get_thread_index();
}

TEST_CHILD(runs_windowless_until_quit) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(quit_on_the_third_update, nullptr);
    platform_api->on_render(count_render, nullptr);
    cog_run();
    CHECK(updates >= 3);
    CHECK_EQ_UINT(0, renders);
    if (core_api->job_get_worker_count() > 0)
        CHECK(update_thread >= 1);
    else
        CHECK_EQ_UINT(0, update_thread);
}

TEST(cog_run_windowless_updates_on_a_worker_renders_nothing_and_returns_after_cog_quit) {
#if TARGET_OS_IOS
    SKIP("platform_api->quit does nothing on iOS, whose apps never quit themselves, so cog_run never returns there");
#endif
    struct test_child child;
    SPAWN(runs_windowless_until_quit, &child);
    check_child(&child);
}

static bool quit_after_three_updates(void *, uint32_t) {
    if (__atomic_load_n(&updates, __ATOMIC_SEQ_CST) < 3) return false;
    platform_api->quit();
    return true;
}

static void count_update_atomically(void *) {
    __atomic_fetch_add(&updates, 1, __ATOMIC_SEQ_CST);
}

TEST_CHILD(quits_from_a_background_job) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(count_update_atomically, nullptr);
    core_api->job_release(core_api->job_run(quit_after_three_updates, nullptr, 1, COG_JOB_BACKGROUND));
    cog_run();
    CHECK(updates >= 3);
}

TEST(cog_quit_from_a_background_job_ends_cog_run_whose_first_line_is_the_version) {
#if TARGET_OS_IOS
    SKIP("platform_api->quit does nothing on iOS, whose apps never quit themselves, so cog_run never returns there");
#endif
    struct test_child child;
    SPAWN(quits_from_a_background_job, &child);
    int version = core_api->get_version();
    char first[64];
    snprintf(first, sizeof first, "INFO: cog %d.%d.%d\n", version / 1000000, version / 1000 % 1000, version % 1000);
    CHECK_EQ_INT(0, strncmp(first, child.output, strlen(first)));
    check_child(&child);
}

// Frames with the fake clock.

TEST_CHILD(renders_after_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    cog_loop_start();
    run_frames(3, 1.0 / 60);
    CHECK_EQ_STR("URURUR", seen);
    CHECK_EQ_UINT(0, render_thread);
#ifdef COG_SINGLE_THREAD
    CHECK_EQ_UINT(0, update_thread);
#else
    if (core_api->job_get_worker_count() > 0) CHECK(update_thread >= 1);
#endif
}

TEST(update_runs_on_a_worker_or_in_single_thread_mode_on_the_main_thread_before_render) {
    struct test_child child;
    SPAWN(renders_after_the_update, &child);
    check_child(&child);
}

TEST_CHILD(renders_twice_per_update_at_30) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_update_rate(30, 0);
    cog_loop_start();
    run_frames(7, 1.0 / 60);
    CHECK_EQ_STR("URRURRURRUR", seen);
    CHECK_EQ_UINT(7, presents);
}

TEST(at_rate_30_and_frames_1_60_s_apart_render_runs_twice_per_update) {
    struct test_child child;
    SPAWN(renders_twice_per_update_at_30, &child);
    check_child(&child);
}

TEST_CHILD(updates_twice_per_frame_at_120) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_update_rate(120, 0);
    cog_loop_start();
    run_frames(3, 1.0 / 60);
    CHECK_EQ_STR("URUURUUR", seen);
    // The second of the last frame's two updates.
    CHECK_EQ_UINT(5, rendered_state);
}

TEST(at_rate_120_two_updates_run_per_frame_and_render_sees_the_second) {
    struct test_child child;
    SPAWN(updates_twice_per_frame_at_120, &child);
    check_child(&child);
}

TEST_CHILD(catches_up_an_overrun) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    cog_loop_start();
    // The first frame takes three steps, so the one after it owes three.
    run_frames(1, 3.0 / 60);
    run_frames(2, 1.0 / 60);
    CHECK_EQ_STR("URUUURUR", seen);
}

TEST(a_frame_that_takes_three_steps_is_followed_by_three_updates_back_to_back) {
    struct test_child child;
    SPAWN(catches_up_an_overrun, &child);
    check_child(&child);
}

// Runs a frame, stalls two seconds, and runs two frames: the updates each ran in seen.
static void stall(void) {
    use_fakes();
    cog_loop_start();
    run_frames(1, 2);
    run_frames(2, 1.0 / 60);
}

TEST_CHILD(drops_lag_beyond_the_default) {
    cog_plugin_register_builtins();
    test_get_apis();
    stall();
    CHECK_EQ_STR("URUUUUUUUUUUUUUUURUR", seen);
}

TEST_CHILD(drops_lag_beyond_half_a_second) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_update_rate(60, 0.5);
    stall();
    CHECK_EQ_STR("URUUUUUUUUUUUUUUUUUUUUUUUUUUUUUURUR", seen);
}

TEST(a_two_second_stall_runs_only_the_updates_within_max_lag) {
    struct test_child child;
    SPAWN(drops_lag_beyond_the_default, &child);
    check_child(&child);
    SPAWN(drops_lag_beyond_half_a_second, &child);
    check_child(&child);
}

TEST_CHILD(refuses_negative_rates) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_update_rate(30, 0);
    platform_api->set_update_rate(-1, 0);
    CHECK_EQ_STR("platform_api->set_update_rate: rate is -1, not 0 or more", core_api->get_last_error());
    platform_api->set_update_rate(60, -0.5f);
    CHECK_EQ_STR("platform_api->set_update_rate: max_lag is -0.5, not 0 or more", core_api->get_last_error());
    cog_loop_start();
    run_frames(4, 1.0 / 60);
    CHECK_EQ_STR("URRURR", seen);
}

TEST(a_negative_rate_or_lag_does_nothing_and_fails_the_call) {
    struct test_child child;
    SPAWN(refuses_negative_rates, &child);
    CHECK(strstr(child.output, "ERROR: platform_api->set_update_rate: rate is -1, not 0 or more\n"));
    CHECK(strstr(child.output, "ERROR: platform_api->set_update_rate: max_lag is -0.5, not 0 or more\n"));
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(takes_the_defaults_for_0) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_update_rate(30, 0.5);
    platform_api->set_update_rate(0, 0);
    stall();
    CHECK_EQ_STR("URUUUUUUUUUUUUUUURUR", seen);
}

TEST(rate_and_lag_0_give_60_and_a_quarter_second) {
    struct test_child child;
    SPAWN(takes_the_defaults_for_0, &child);
    check_child(&child);
}

TEST_CHILD(changes_rate_between_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    cog_loop_start();
    run_frames(2, 1.0 / 60);
    platform_api->set_update_rate(30, 0);
    run_frames(4, 1.0 / 60);
    CHECK_EQ_STR("URURURRURR", seen);
}

TEST(a_new_rate_counts_its_steps_from_the_next_update_due) {
    struct test_child child;
    SPAWN(changes_rate_between_frames, &child);
    check_child(&child);
}

static void see_between_updates(void *, uint64_t updates_run) {
    CHECK_EQ_UINT(0, core_api->job_get_thread_index());
    CHECK_EQ_UINT(updates, updates_run);
    see('B');
}

static void register_between_updates(void) {
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.between_updates = see_between_updates}, nullptr);
}

static cog_gfx_texture acquire_nothing(void) {
    return (cog_gfx_texture){};
}

TEST_CHILD(runs_the_plugins_between_updates) {
    cog_plugin_register_builtins();
    test_get_apis();
    register_between_updates();
    use_fakes();
    platform_api->set_update_rate(120, 0);
    cog_loop_start();
    run_frames(1, 3.0 / 120);
    run_frames(1, 1.0 / 120);
    cog_hooks.acquire = acquire_nothing;
    run_frames(1, 1.0 / 120);
    platform_api->on_update(nullptr, nullptr);
    run_frames(2, 1.0 / 120);
    CHECK_EQ_STR("URBUUURBUBBB", seen);
}

TEST(a_plugin_s_between_updates_runs_after_each_render_and_without_one_given_every_update_run_the_caught_up_included) {
    struct test_child child;
    SPAWN(runs_the_plugins_between_updates, &child);
    check_child(&child);
}

// What a frame takes its input after: W for the wait for the display, I for the events read, P for the present.

static double event_read_at; // now as the last events were read

static void wait_seen(void) {
    now += 1.0 / 60;
    see('W');
}

static void read_events_seen(void) {
    event_read_at = now;
    cog_event_record((cog_event){COG_EVENT_CLOSE});
    see('I');
}

static void close_seen(void *) {
    CHECK_EQ_FLOAT(now, event_read_at, 0);
    see('C');
}

static void present_seen(void) {
    CHECK_EQ_FLOAT(now, event_read_at, 0);
    see('P');
}

TEST_CHILD(reads_input_after_the_wait) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->on_window_close(close_seen, nullptr);
    cog_hooks.wait_for_surface = wait_seen;
    cog_hooks.begin_frame = read_events_seen;
    cog_hooks.present = present_seen;
    cog_loop_start();
    run_frames(2, 0);
    CHECK_EQ_STR("WICUURPWICURP", seen);
}

TEST(a_frame_waits_for_the_display_then_reads_input_updates_with_it_renders_and_presents) {
    struct test_child child;
    SPAWN(reads_input_after_the_wait, &child);
    check_child(&child);
}

// Frames of the loop paused, the plugins' between_updates in each: at rate 120, two updates due a frame.

static void step_once_on_the_second(void *) {
    updates++;
    see('U');
    if (updates == 2) platform_api->loop_step(1);
}

static void see_close(void *) {
    see('C');
}

static void render_resuming(void *, cog_gfx_texture) {
    see('R');
    if (renders++ == 5) platform_api->loop_resume();
}

TEST_CHILD(pauses_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    register_between_updates();
    use_fakes();
    platform_api->set_update_rate(120, 0);
    platform_api->on_update(step_once_on_the_second, nullptr);
    platform_api->on_render(render_resuming, nullptr);
    platform_api->on_window_close(see_close, nullptr);
    cog_loop_start();
    // The second frame's first update pauses for a step, so its second does not run: the step's is the next frame's.
    run_frames(3, 1.0 / 60);
    CHECK_EQ_STR("URBURBURB", seen);
    // Events wait for the time of an update, half a step on.
    cog_event_record((cog_event){COG_EVENT_CLOSE});
    now -= 1.0 / 60 - 1.0 / 480;
    run_frames(1, 1.0 / 60);
    CHECK_EQ_STR("URBURBURBRB", seen);
    // The sixth render resumes, two seconds later and between two updates' times: none is owed, and the next frame runs
    // its two.
    double paused_at = platform_api->loop_time();
    run_frames(1, 2);
    CHECK_EQ_STR("URBURBURBRBCRB", seen);
    cog_loop_frame();
    cog_loop_wait_for_update();
    CHECK_EQ_FLOAT(paused_at, platform_api->loop_time(), 1e-9);
    now += 1.0 / 60;
    run_frames(1, 0);
    CHECK_EQ_STR("URBURBURBRBCRBRBUURB", seen);
    CHECK_EQ_FLOAT(paused_at + 1.0 / 60, platform_api->loop_time(), 1e-9);
}

TEST(paused_by_an_update_the_rest_of_its_frame_s_do_not_run_and_a_resume_after_a_long_frame_owes_none) {
    struct test_child child;
    SPAWN(pauses_frames, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

static uint32_t held;

static void see_queued(void *) {
    see('Q');
}

static void hold_update(void *) {
    updates++;
    see('U');
    now += 1; // so that its frame gives it up
    while (__atomic_load_n(&held, __ATOMIC_SEQ_CST)) cog_wait(&held, 1);
    platform_loop_queue(see_queued, nullptr, 0);
}

// Lets the update end within the third frame, after its step 2 has applied the work queued.
static void release_update_on_the_third_frame(void *) {
    if (platform_api->loop_frames() != 3) return;
    __atomic_store_n(&held, 0, __ATOMIC_SEQ_CST);
    cog_wake_all(&held);
    cog_loop_wait_for_update();
}

TEST_CHILD(skips_render_while_an_update_runs) {
    cog_plugin_register_builtins();
    cog_core_metrics_register();
    test_get_apis();
    register_between_updates();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.frame = release_update_on_the_third_frame}, nullptr);
    use_fakes();
    platform_api->on_update(hold_update, nullptr);
    __atomic_store_n(&held, 1, __ATOMIC_SEQ_CST);
    cog_loop_start();
    cog_loop_frame();
    cog_loop_frame();
    CHECK_EQ_UINT(0, acquires);
    CHECK_EQ_UINT(0, presents);
    CHECK_EQ_UINT(0, renders);
    CHECK_EQ_UINT(0, core_api->metrics_read(nullptr, 0, nullptr));
    // It is drawn, with what it queued, before the next starts, whatever is due by now, and ends the one frame of
    // metrics that all three were.
    cog_loop_frame();
    CHECK_EQ_STR("UQRB", seen);
    uint64_t metrics_frame;
    core_api->metrics_read(nullptr, 0, &metrics_frame);
    CHECK_EQ_UINT(1, metrics_frame);
}

TEST(an_update_longer_than_its_frame_holds_up_no_frame_and_is_drawn_before_the_next_starts) {
#ifdef COG_SINGLE_THREAD
    SKIP("in single-thread mode the update runs inline, never during a frame");
#else
    if (core_api->job_get_worker_count() == 0) SKIP("one core: the update runs inline, never during a frame");
    struct test_child child;
    SPAWN(skips_render_while_an_update_runs, &child);
    check_child(&child);
#endif
}

// Work applied beside the update that queued it.

static uint32_t applied;

static void apply_beside(void *) {
    see('Q');
    __atomic_fetch_add(&applied, 1, __ATOMIC_SEQ_CST);
    cog_wake_all(&applied);
}

// Waits, half a second at most, until count pieces of work have been applied.
static void wait_for_applied(uint32_t count) {
    for (int i = 0; i < 50; i++) {
        uint32_t so_far = __atomic_load_n(&applied, __ATOMIC_SEQ_CST);
        if (so_far >= count) return;
        cog_wait_for(&applied, so_far, 10);
    }
}

static void queue_a_follow_up(void *) {
    platform_loop_queue(apply_beside, nullptr, 0);
}

static void queue_and_wait_twice(void *) {
    platform_loop_queue(queue_a_follow_up, nullptr, 0);
    wait_for_applied(1);
    platform_loop_queue(apply_beside, nullptr, 0);
    wait_for_applied(2);
    see('U');
}

TEST_CHILD(applies_work_beside_its_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->on_update(queue_and_wait_twice, nullptr);
    cog_loop_start();
    cog_loop_frame();
    CHECK_EQ_STR("QQUR", seen);
}

TEST(work_an_update_queues_is_applied_while_it_runs_with_what_that_queues) {
#ifdef COG_SINGLE_THREAD
    SKIP("in single-thread mode the update runs inline, and what it queues after it");
#else
    if (core_api->job_get_worker_count() == 0) SKIP("one core: the update runs inline, and what it queues after it");
    struct test_child child;
    SPAWN(applies_work_beside_its_update, &child);
    check_child(&child);
#endif
}

static void apply_and_queue_again(void *) {
    platform_loop_queue(apply_and_queue_again, nullptr, 0); // before the update, told next, queues more
    apply_beside(nullptr);
}

static void queue_work_that_queues_itself(void *) {
    platform_loop_queue(apply_and_queue_again, nullptr, 0);
    wait_for_applied(1);
    platform_loop_queue(apply_note, &(note){'q'}, sizeof(note));
    uint32_t never = 0;
    cog_wait_for(&never, 0, 20); // long enough for the main thread to go round it many times
    see('U');
}

TEST_CHILD(leaves_work_queued_again_for_the_update_s_end) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->on_update(queue_work_that_queues_itself, nullptr);
    cog_loop_start();
    cog_loop_frame();
    CHECK_EQ_STR("QUQqR", seen);
}

TEST(work_that_queues_itself_again_waits_for_the_update_s_end_and_what_is_queued_after_it_keeps_its_place) {
#ifdef COG_SINGLE_THREAD
    SKIP("in single-thread mode the update runs inline, and what it queues after it");
#else
    if (core_api->job_get_worker_count() == 0) SKIP("one core: the update runs inline, and what it queues after it");
    struct test_child child;
    SPAWN(leaves_work_queued_again_for_the_update_s_end, &child);
    check_child(&child);
#endif
}

static void spend_queued_time(void *) {
    spend_time(4);
}

static void spend_time_and_hold_update(void *) {
    spend_time(1);
    hold_update(nullptr);
}

static void spend_surface_time(void) {
    spend_time(32);
}

TEST_CHILD(times_an_update_over_several_frames) {
    test_register_headless();
    cog_core_metrics_register();
    register_spent_clock();
    test_get_apis();
    use_fakes();
    cog_hooks.wait_for_surface = spend_surface_time; // the first frame's and the last's, with no update running
    platform_api->on_update(spend_time_and_hold_update, nullptr);
    __atomic_store_n(&held, 1, __ATOMIC_SEQ_CST);
    cog_loop_start();
    cog_loop_frame();
    spend_time(2);
    platform_loop_queue(spend_queued_time, nullptr, 0);
    cog_loop_frame();
    spend_time(8);
    __atomic_store_n(&held, 0, __ATOMIC_SEQ_CST);
    cog_wake_all(&held);
    cog_loop_wait_for_update();
    spend_time(16);
    cog_loop_frame();
    CHECK_EQ_FLOAT(1 + 2 + 4 + 8, find_metric("cog.update").value, 0);
    CHECK_EQ_FLOAT(1, find_metric("cog.updates").value, 0);
    CHECK_EQ_FLOAT(0, find_metric("cog.uploads").value, 0);
    CHECK_EQ_FLOAT(32 + 16 + 32, find_metric("cog.wait").value, 0);
    CHECK_EQ_FLOAT(32 + 1 + 2 + 4 + 8 + 16 + 32, find_metric("cog.frame").value, 0);
}

TEST(what_the_main_thread_does_while_an_update_runs_is_the_update_s_time_alone_and_after_its_end_a_wait) {
#ifdef COG_SINGLE_THREAD
    SKIP("in single-thread mode the update runs inline, never during a frame");
#else
    if (core_api->job_get_worker_count() == 0) SKIP("one core: the update runs inline, never during a frame");
    struct test_child child;
    SPAWN(times_an_update_over_several_frames, &child);
    check_child(&child);
#endif
}

static void other_update(void *) {
    see('O');
}

static bool set_other_update(void *, uint32_t) {
    platform_api->on_update(other_update, nullptr);
    return true;
}

TEST_CHILD(follows_the_update_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    cog_loop_start();
    run_frames(1, 1.0 / 60);
    platform_api->on_update(nullptr, nullptr);
    run_frames(2, 1.0 / 60);
    cog_job job = core_api->job_run(set_other_update, nullptr, 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    run_frames(1, 1.0 / 60);
    CHECK_EQ_STR("URRROR", seen);
}

TEST(a_null_update_stops_updates_and_one_set_from_another_thread_is_called_next) {
    struct test_child child;
    SPAWN(follows_the_update_callback, &child);
    check_child(&child);
}

static uint32_t left_items;
static cog_job left;

static bool count_left_item(void *, uint32_t) {
    __atomic_fetch_add(&left_items, 1, __ATOMIC_SEQ_CST);
    return true;
}

static void leave_high_items(void *) {
    left = core_api->job_run(count_left_item, nullptr, 4, COG_JOB_HIGH);
}

TEST_CHILD(runs_the_high_items_the_update_left) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->on_update(leave_high_items, nullptr);
    cog_loop_start();
    cog_loop_frame();
#ifndef COG_SINGLE_THREAD
    // Workers run them whenever; without workers, they ran before the frame returned.
    cog_loop_wait_for_update();
    core_api->job_wait(left);
#endif
    CHECK_EQ_UINT(4, left_items);
    core_api->job_release(left);
}

TEST(the_high_priority_items_an_update_left_run_right_after_it) {
    struct test_child child;
    SPAWN(runs_the_high_items_the_update_left, &child);
    check_child(&child);
}

// The thread arena, allocated from by every callback and never reset by the game.

static size_t update_marks[8];
static uint32_t update_mark_count;
static uint32_t damaged;

// Allocates size bytes from the calling thread's arena, filled with fill.
static unsigned char *fill_from_the_thread_arena(size_t size, unsigned char fill) {
    return memset(core_api->arena_alloc(core_api->get_thread_arena(), size, 16), fill, size);
}

static bool allocate_in_an_item(void *, uint32_t) {
    fill_from_the_thread_arena(4000, 0xcd);
    return true;
}

// Notes the arena's mark it was called at, then allocates and waits on items that allocate too.
static void allocate_in_an_update(void *) {
    if (update_mark_count < 8) update_marks[update_mark_count++] = core_api->arena_mark(core_api->get_thread_arena());
    enum { size = 1000 };
    unsigned char *mine = fill_from_the_thread_arena(size, 0xab);
    cog_job job = core_api->job_run(allocate_in_an_item, nullptr, 20, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int i = 0; i < size; i++) damaged += mine[i] != 0xab;
}

static void allocate_in_an_event(void *) {
    fill_from_the_thread_arena(100, 0xef);
    see('E');
}

TEST_CHILD(allocates_in_every_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->on_update(allocate_in_an_update, nullptr);
    platform_api->on_app_low_memory(allocate_in_an_event, nullptr);
    platform_api->set_update_rate(120, 0);
    cog_loop_start();
    // One update, then two a frame, the last frame's after an event.
    run_frames(2, 1.0 / 60);
    cog_loop_low_memory();
    run_frames(1, 1.0 / 60);
    CHECK_EQ_STR("RRER", seen);
    CHECK_EQ_UINT(5, update_mark_count);
    for (uint32_t i = 1; i < update_mark_count; i++) CHECK_EQ_UINT(update_marks[0], update_marks[i]);
    CHECK_EQ_UINT(0, damaged);
}

TEST(each_update_starts_at_the_same_thread_arena_mark_the_caught_up_and_one_after_an_event_included) {
    struct test_child child;
    SPAWN(allocates_in_every_update, &child);
    check_child(&child);
}

// Work queued in main() before the loop.

static uint32_t background_items;

static bool count_background_item(void *, uint32_t) {
    __atomic_fetch_add(&background_items, 1, __ATOMIC_SEQ_CST);
    return true;
}

TEST_CHILD(applies_work_queued_before_the_loop) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    note first = {'Q'}, second = {'q'};
    platform_loop_queue(apply_note, &first, sizeof first);
    platform_loop_queue(apply_note, &second, sizeof second);
    // The queue holds a copy.
    first.what = 'X';
    cog_job job = core_api->job_run(count_background_item, nullptr, 8, COG_JOB_BACKGROUND);
    cog_loop_start();
    run_frames(1, 1.0 / 60);
    CHECK_EQ_STR("QqUR", seen);
    // Frames until the job is done, however many that takes, slept between.
    uint32_t never = 0;
    while (!core_api->job_is_done(job)) {
        run_frames(1, 1.0 / 60);
        cog_wait_for(&never, 0, 1);
    }
    CHECK_EQ_UINT(8, background_items);
    core_api->job_release(job);
}

TEST(work_queued_before_the_loop_is_applied_before_the_first_update_and_render_and_a_background_job_runs) {
    struct test_child child;
    SPAWN(applies_work_queued_before_the_loop, &child);
    check_child(&child);
}

// Resource progress: P while loading, D once done.

static void see_progress(void *, bool loading, float) {
    see(loading ? 'P' : 'D');
}

static cog_resource_request *_Atomic held_work;

static void create_and_hold(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->data_create(res, (cog_bytes){"x", 1});
    held_work = cog_resource_work_hold();
}

TEST_CHILD(delivers_resource_progress) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    core_api->on_resource_progress(see_progress, nullptr);
    const char *id = "held";
    core_api->loader_register(id, 0, create_and_hold, nullptr);
    core_api->resources_load(&id, 1);
    cog_loop_start();
    run_frames(1, 1.0 / 60);
    uint32_t never = 0;
    while (!held_work) cog_wait_for(&never, 0, 1);
    cog_resource_work_done(held_work);
    run_frames(3, 1.0 / 60);
    CHECK_EQ_STR("PURDURURUR", seen);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(id));
}

TEST(resource_progress_reaches_each_update_before_its_callback_while_loading_then_once_with_loading_false) {
    struct test_child child;
    SPAWN(delivers_resource_progress, &child);
    check_child(&child);
}

TEST_CHILD(stops_after_quit) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    cog_loop_start();
    run_frames(1, 1.0 / 60);
    platform_api->quit();
    CHECK(!cog_loop_frame());
    CHECK_EQ_STR("UR", seen);
}

TEST(a_frame_after_cog_quit_runs_nothing) {
#if TARGET_OS_IOS
    SKIP("platform_api->quit does nothing on iOS, whose apps never quit themselves, so frames go on");
#endif
    struct test_child child;
    SPAWN(stops_after_quit, &child);
    check_child(&child);
}
