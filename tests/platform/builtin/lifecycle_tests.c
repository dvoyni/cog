// The app's lifecycle: suspend with one last update and the writes in flight waited for, nothing run while suspended,
// resume with no catch-up and no time counted, low memory, callbacks removed, a plugin's lifetime, quitting only once
// the writes in flight have completed, which iOS skips, and iOS's trips to the background and back (api.md, Window
// events and lifecycle, Tests; architecture.md, Window events and lifecycle). The loop runs once per process, so each
// test runs its body in a child.

#include "platform/builtin/platform.h"
#if TARGET_OS_IOS
#include "platform/builtin/ios/ios.h"
#endif
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// What the callbacks heard, in order, each as a word and a space: written on the update's thread, read by the body
// once its step has waited for the update.
static char heard[1024];

static void hear(const char *what) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s ", what);
}

// Copies what heard holds into the array into, cut to fit, then empties it: for the body to read what each step heard.
#define TAKE_HEARD(into)                                                                                               \
    do {                                                                                                               \
        snprintf((into), sizeof(into), "%s", heard);                                                                   \
        heard[0] = 0;                                                                                                  \
    } while (0)

static void hear_suspend(void *) {
    hear("suspend");
}

static void hear_resume(void *) {
    hear("resume");
}

static void hear_low_memory(void *) {
    hear("low-memory");
}

static void hear_focus(void *, bool focused) {
    hear(focused ? "focus" : "blur");
}

static void hear_update(void *) {
    hear("update");
}

static void hear_all(void) {
    platform_api->on_app_suspend(hear_suspend, nullptr);
    platform_api->on_app_resume(hear_resume, nullptr);
    platform_api->on_app_low_memory(hear_low_memory, nullptr);
    platform_api->on_window_focus(hear_focus, nullptr);
    platform_api->on_update(hear_update, nullptr);
}

// A game writer whose writes complete later, from a background job whose item finishes on its third call; reads,
// stats, lists and removes find nothing.

static cog_fs_request write_request;
static uint32_t completion_calls;

static bool complete_on_the_third_call(void *, uint32_t) {
    if (__atomic_add_fetch(&completion_calls, 1, __ATOMIC_SEQ_CST) < 3) return false;
    fs_api->complete(write_request, COG_FS_OK);
    return true;
}

static void write_later(void *, cog_fs_request request, const char *, cog_bytes) {
    write_request = request;
    core_api->job_release(core_api->job_run(complete_on_the_third_call, nullptr, 1, COG_JOB_BACKGROUND));
}

static void read_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static void stat_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void list_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void remove_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete(request, COG_FS_NOT_FOUND);
}

static const cog_fs_writer later_writer = {{read_nothing, stat_nothing, list_nothing}, write_later, remove_nothing};

// Mounts the writer at saves/.
static void mount_saves(void) {
    fs_api->mount_read_write(fs_api->rw_create(&later_writer, nullptr), "saves", 0);
}

// The save written, from the update's thread.
static cog_file saved;

static void save(void) {
    static const char progress[] = "level 3";
    saved = fs_api->write("saves/slot", COG_BYTES(progress));
}

static void check_saved(cog_file_state state) {
    CHECK_EQ_INT(COG_FILE_READY, state);
    CHECK_EQ_UINT(3, completion_calls);
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
}

static void save_on_suspend(void *) {
    hear("suspend");
    save();
}

// A fake surface, so the tests make no GPU device, and what each render read: the loop's time in frames.
static char rendered[256];

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void note_render(void *, cog_gfx_texture) {
    size_t length = strlen(rendered);
    snprintf(rendered + length, sizeof rendered - length, "%d ", (int)lround(platform_loop_time() * 60));
}

// Runs body offscreen on the fake surface, checking it returned 0.
#define RUN_OFFSCREEN(body)                                                                                            \
    do {                                                                                                               \
        cog_hooks.acquire = acquire_fake;                                                                              \
        cog_hooks.present = present_nothing;                                                                           \
        platform_api->on_render(note_render, nullptr);                                                                 \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, (body), nullptr));                         \
    } while (0)

// Suspend: one last update, the suspend callback first, its write completed as the step returns, and nothing
// rendered.

static char heard_at_suspend[256];
static cog_file_state saved_at_suspend;

static int body_suspending(void *) {
    platform_api->test_step();
    heard[0] = 0;
    platform_api->test_app_suspend();
    platform_api->test_step();
    saved_at_suspend = fs_api->poll(saved);
    TAKE_HEARD(heard_at_suspend);
    return 0;
}

TEST_CHILD(suspends_after_one_last_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    mount_saves();
    hear_all();
    platform_api->on_app_suspend(save_on_suspend, nullptr);
    RUN_OFFSCREEN(body_suspending);
    CHECK_EQ_STR("suspend update ", heard_at_suspend);
    check_saved(saved_at_suspend);
    CHECK_EQ_STR("1 ", rendered);
}

TEST(the_step_after_a_suspend_calls_the_suspend_callback_then_one_update_and_waits_for_its_write) {
    struct test_child child;
    SPAWN(suspends_after_one_last_update, &child);
    check_child(&child);
}

// At 120 updates a second, the suspending step still runs one update.

TEST_CHILD(suspends_after_one_update_at_120) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    platform_api->set_update_rate(120, 0);
    RUN_OFFSCREEN(body_suspending);
    CHECK_EQ_STR("suspend update ", heard_at_suspend);
}

TEST(at_120_updates_a_second_the_suspending_step_runs_one_update) {
    struct test_child child;
    SPAWN(suspends_after_one_update_at_120, &child);
    check_child(&child);
}

// While suspended: no update, no render, and the events wait; the resume comes first in the next update, with no
// updates caught up and the time suspended not counted.

static char heard_suspended[256], heard_resumed[256], heard_after[256];

static int body_suspended_then_resumed(void *) {
    platform_api->test_step();
    platform_api->test_app_suspend();
    platform_api->test_step();
    heard[0] = 0;
    platform_api->test_window_focus(false);
    platform_api->test_app_low_memory();
    for (int i = 0; i < 3; i++) platform_api->test_step();
    TAKE_HEARD(heard_suspended);
    platform_api->test_app_resume();
    platform_api->test_step();
    TAKE_HEARD(heard_resumed);
    platform_api->test_step();
    TAKE_HEARD(heard_after);
    return 0;
}

TEST_CHILD(runs_nothing_while_suspended) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_suspended_then_resumed);
    CHECK_EQ_STR("", heard_suspended);
    CHECK_EQ_STR("resume blur low-memory update ", heard_resumed);
    CHECK_EQ_STR("update ", heard_after);
    // Step 1 rendered, the suspending step 2 and the suspended 3 to 5 did not; steps 6 and 7 follow step 2.
    CHECK_EQ_STR("1 3 4 ", rendered);
}

TEST(while_suspended_steps_run_no_update_or_render_and_after_resume_the_next_update_hears_resume_first_and_none_is_caught_up) {
    struct test_child child;
    SPAWN(runs_nothing_while_suspended, &child);
    check_child(&child);
}

// Without a suspend callback, the last update still runs; a suspend while suspended and a resume while running are
// ignored.

static char heard_without_callback[256];

static int body_suspending_without_a_callback(void *) {
    platform_api->test_app_suspend();
    platform_api->test_step();
    TAKE_HEARD(heard_without_callback);
    return 0;
}

TEST_CHILD(runs_the_last_update_without_a_suspend_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(hear_update, nullptr);
    RUN_OFFSCREEN(body_suspending_without_a_callback);
    CHECK_EQ_STR("update ", heard_without_callback);
    CHECK_EQ_STR("", rendered);
}

TEST(with_no_suspend_callback_the_last_update_still_runs) {
    struct test_child child;
    SPAWN(runs_the_last_update_without_a_suspend_callback, &child);
    check_child(&child);
}

static char heard_per_step[5][64];

static int body_suspending_and_resuming_twice(void *) {
    platform_api->test_app_resume();
    platform_api->test_step();
    platform_api->test_app_suspend();
    platform_api->test_app_suspend();
    platform_api->test_step();
    platform_api->test_app_suspend();
    platform_api->test_step();
    platform_api->test_app_resume();
    platform_api->test_app_resume();
    platform_api->test_step();
    platform_api->test_app_resume();
    platform_api->test_step();
    return 0;
}

static uint32_t updates_heard;

static void hear_numbered_update(void *) {
    hear("update");
    TAKE_HEARD(heard_per_step[updates_heard]);
    updates_heard++;
}

TEST_CHILD(ignores_a_suspend_while_suspended_and_a_resume_while_running) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    platform_api->on_update(hear_numbered_update, nullptr);
    RUN_OFFSCREEN(body_suspending_and_resuming_twice);
    CHECK_EQ_UINT(4, updates_heard);
    CHECK_EQ_STR("update ", heard_per_step[0]);
    CHECK_EQ_STR("suspend update ", heard_per_step[1]);
    CHECK_EQ_STR("resume update ", heard_per_step[2]);
    CHECK_EQ_STR("update ", heard_per_step[3]);
}

TEST(a_suspend_while_suspended_or_a_resume_while_running_is_ignored) {
    struct test_child child;
    SPAWN(ignores_a_suspend_while_suspended_and_a_resume_while_running, &child);
    check_child(&child);
}

// Low memory: once, at the next update, before its callback.

static char heard_low_memory[2][64];

static int body_warning_of_low_memory(void *) {
    platform_api->test_app_low_memory();
    platform_api->test_step();
    TAKE_HEARD(heard_low_memory[0]);
    platform_api->test_step();
    TAKE_HEARD(heard_low_memory[1]);
    return 0;
}

TEST_CHILD(warns_of_low_memory_once) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_warning_of_low_memory);
    CHECK_EQ_STR("low-memory update ", heard_low_memory[0]);
    CHECK_EQ_STR("update ", heard_low_memory[1]);
}

TEST(an_injected_low_memory_calls_its_callback_once_at_the_next_update) {
    struct test_child child;
    SPAWN(warns_of_low_memory_once, &child);
    check_child(&child);
}

// A callback set to NULL is removed, and its event dropped.

static int body_removing_the_callbacks(void *) {
    platform_api->test_app_low_memory();
    platform_api->test_app_suspend();
    platform_api->on_app_low_memory(nullptr, nullptr);
    platform_api->on_app_suspend(nullptr, nullptr);
    platform_api->test_step();
    platform_api->test_app_resume();
    platform_api->on_app_resume(nullptr, nullptr);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(drops_the_app_events_with_no_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    hear_all();
    RUN_OFFSCREEN(body_removing_the_callbacks);
    CHECK_EQ_STR("update update ", heard);
}

TEST(an_app_event_whose_callback_was_set_to_null_is_dropped) {
    struct test_child child;
    SPAWN(drops_the_app_events_with_no_callback, &child);
    check_child(&child);
}

// A plugin's lifetime: init before the window opens, suspend after the suspend's last update and its write, and
// shutdown after the last update and its write, though the body returned with the write in flight; and the window hidden
// between that update and the wait for its write.

static bool window_opened_by_init, window_opened_by_body;

static void note_window_at_init(void *) {
    window_opened_by_init = cog_window_is_open();
}

static int body_noting_the_window(void *) {
    window_opened_by_body = cog_window_is_open();
    return 0;
}

TEST_CHILD(starts_a_plugin_before_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.init = note_window_at_init}, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_noting_the_window, nullptr));
    CHECK(!window_opened_by_init);
    CHECK(window_opened_by_body);
}

TEST(a_plugin_s_init_runs_before_a_windowed_test_s_window_opens) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(starts_a_plugin_before_the_window, &child);
    check_child(&child);
}

static cog_file_state saved_at_phase;

static void poll_saved(void *phase) {
    hear(phase);
    saved_at_phase = fs_api->poll(saved);
}

TEST_CHILD(suspends_a_plugin_after_the_last_update_and_its_write) {
    cog_plugin_register_builtins();
    test_get_apis();
    mount_saves();
    hear_all();
    platform_api->on_app_suspend(save_on_suspend, nullptr);
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.suspend = poll_saved}, "plugin-suspend");
    RUN_OFFSCREEN(body_suspending);
    CHECK_EQ_STR("suspend update plugin-suspend ", heard_at_suspend);
    check_saved(saved_at_phase);
}

TEST(a_plugin_s_suspend_runs_once_the_last_update_has_ended_and_its_write_has_completed) {
    struct test_child child;
    SPAWN(suspends_a_plugin_after_the_last_update_and_its_write, &child);
    check_child(&child);
}

static void hear_update_and_save(void *) {
    hear("update");
    save();
}

static uint32_t writes_in_flight_at_hide;

static void hear_hide(void) {
    hear("hide");
    writes_in_flight_at_hide = cog_file_writes_in_flight();
}

static int body_stepping_once(void *) {
    return platform_api->test_step() ? 0 : 1;
}

TEST_CHILD(shuts_a_plugin_down_after_the_last_update_and_its_write) {
    cog_plugin_register_builtins();
    test_get_apis();
    mount_saves();
    platform_api->on_update(hear_update_and_save, nullptr);
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.shutdown = poll_saved}, "plugin-shutdown");
    cog_hooks.hide_window = hear_hide;
    RUN_OFFSCREEN(body_stepping_once);
    CHECK_EQ_STR("update hide plugin-shutdown ", heard);
    CHECK_EQ_UINT(1, writes_in_flight_at_hide);
    check_saved(saved_at_phase);
}

TEST(once_the_last_update_has_ended_the_window_is_hidden_then_its_write_completes_then_a_plugin_s_shutdown_runs) {
    struct test_child child;
    SPAWN(shuts_a_plugin_down_after_the_last_update_and_its_write, &child);
    check_child(&child);
}

// The injections refused outside the body.

TEST(an_app_injection_outside_cog_test_run_fails) {
    EXPECT_ERROR("platform_api->test_app_suspend: valid only in cog_test_run's body");
    EXPECT_ERROR("platform_api->test_app_resume: valid only in cog_test_run's body");
    EXPECT_ERROR("platform_api->test_app_low_memory: valid only in cog_test_run's body");
    platform_api->test_app_suspend();
    platform_api->test_app_resume();
    platform_api->test_app_low_memory();
}

// Quitting: platform_api->quit from the update's worker ends the run once the write it started has completed.

static void save_and_quit_on_the_second_update(void *) {
    static uint32_t count;
    if (++count < 2) return;
    save();
    platform_api->quit();
}

static bool stepped[3];
static cog_file_state saved_at_quit;

static int body_stepping_until_quit(void *) {
    for (int i = 0; i < 3; i++) {
        stepped[i] = platform_api->test_step();
        if (!stepped[i]) {
            saved_at_quit = fs_api->poll(saved);
            break;
        }
    }
    return 0;
}

TEST_CHILD(quits_once_the_write_completed) {
    cog_plugin_register_builtins();
    test_get_apis();
    mount_saves();
    platform_api->on_update(save_and_quit_on_the_second_update, nullptr);
    RUN_OFFSCREEN(body_stepping_until_quit);
    CHECK(stepped[0]);
    CHECK(!stepped[1]);
    check_saved(saved_at_quit);
}

TEST(a_step_whose_update_wrote_then_quit_returns_false_once_the_write_has_completed) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(quits_once_the_write_completed, &child);
    check_child(&child);
}

TEST_CHILD(cog_run_returns_once_the_write_completed) {
    cog_plugin_register_builtins();
    test_get_apis();
    mount_saves();
    platform_api->on_update(save_and_quit_on_the_second_update, nullptr);
    cog_run();
    check_saved(fs_api->poll(saved));
}

TEST(cog_run_whose_update_wrote_then_quit_returns_once_the_write_has_completed) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(cog_run_returns_once_the_write_completed, &child);
    check_child(&child);
}

// macOS's memory-pressure warning under cog_run has no test: on CI's runner, memory_pressure -S -l warn raised the
// system's level to warn, but a windowless process heard nothing, so the test could only wait forever or race a timeout.

// Frames, as cog_run and the systems drive them, with a fake clock: a suspend runs its last update and its write
// within the frame, and a resume after any time runs only the updates due from then on, the time suspended not
// counted.

static double now;

static double fake_clock(void) {
    return now;
}

static uint32_t frame_updates;

static void count_frame_update(void *) {
    __atomic_fetch_add(&frame_updates, 1, __ATOMIC_SEQ_CST);
}

static uint32_t updates_now(void) {
    return __atomic_load_n(&frame_updates, __ATOMIC_SEQ_CST);
}

// The updates a frame at time ran, waited for.
static uint32_t frame_at(double time) {
    now = time;
    uint32_t before = updates_now();
    cog_loop_frame();
    cog_loop_wait_for_update();
    return updates_now() - before;
}

static uint32_t plugin_frames;

static void count_plugin_frame(void *) {
    plugin_frames++;
}

static uint32_t between_updates_calls;
static uint64_t updates_given;

static void count_between_updates(void *, uint64_t updates_run) {
    between_updates_calls++;
    updates_given = updates_run;
}

TEST_CHILD(suspends_and_resumes_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    static const cog_plugin_lifetime counting_lifetime = {.frame = count_plugin_frame,
                                                          .between_updates = count_between_updates};
    cog_plugin_register_lifetime(&counting_lifetime, nullptr);
    mount_saves();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    platform_api->on_update(count_frame_update, nullptr);
    platform_api->on_app_suspend(save_on_suspend, nullptr);
    cog_loop_start();
    CHECK_EQ_UINT(1, frame_at(0));
    cog_loop_suspend();
    now = 1.0 / 60;
    cog_loop_frame();
    // Not waited for here: the frame itself waited for the last update and its write.
    CHECK_EQ_UINT(2, updates_now());
    check_saved(fs_api->poll(saved));
    CHECK_EQ_STR("suspend ", heard);
    double suspended_at = platform_loop_time();
    CHECK_EQ_UINT(2, plugin_frames);
    CHECK_EQ_UINT(0, frame_at(5));
    CHECK_EQ_UINT(2, plugin_frames);
    CHECK_EQ_UINT(1, between_updates_calls);
    CHECK_EQ_FLOAT(suspended_at, platform_loop_time(), 1e-9);
    now = 10;
    cog_loop_resume();
    CHECK_EQ_FLOAT(suspended_at, platform_loop_time(), 1e-9);
    CHECK_EQ_UINT(1, frame_at(10 + 1.0 / 60));
    CHECK_EQ_UINT(1, frame_at(10 + 2.0 / 60));
    CHECK_EQ_FLOAT(suspended_at + 2.0 / 60, platform_loop_time(), 1e-9);
    CHECK_EQ_UINT(4, plugin_frames);
    CHECK_EQ_UINT(3, between_updates_calls);
    // The first frame's, the suspend's last and the two after the resume.
    CHECK_EQ_UINT(4, updates_given);
    cog_loop_stop();
}

TEST(a_frame_after_cog_loop_suspend_runs_the_last_update_and_its_write_and_after_resume_none_is_caught_up) {
    struct test_child child;
    SPAWN(suspends_and_resumes_frames, &child);
    check_child(&child);
}

#if TARGET_OS_IOS

// iOS's scene delegate's trips to the background and back, as a plain executable spawned in the Simulator meets them,
// with no app, so no display link or timer runs the frames: entering the background runs the suspending frame before
// it returns, the last update's write waited for, with a suspend callback or without; entering it again does nothing;
// the first frame after entering the foreground resumes the loop, the time away, and the time until that frame, not
// caught up; entering it again does nothing. Real trips, focus and the memory warning are checked by hand in an app.

// The updates the driver's frame at time ran, waited for.
static uint32_t ios_frame_at(double time) {
    now = time;
    uint32_t before = updates_now();
    cog_ios_run_frame();
    cog_loop_wait_for_update();
    return updates_now() - before;
}

// The update writing the save on its second call, the last update's, with no suspend callback.
static void save_on_the_second_update(void *) {
    count_frame_update(nullptr);
    if (updates_now() == 2) save();
}

static void enter_the_background_and_come_back(void) {
    mount_saves();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    platform_api->on_app_resume(hear_resume, nullptr);
    cog_loop_start();
    CHECK_EQ_UINT(1, frame_at(0));
    now = 1.0 / 60;
    cog_ios_enter_background();
    // Not waited for here: the handler ran the last update and waited for its write before it returned.
    CHECK_EQ_UINT(2, updates_now());
    check_saved(fs_api->poll(saved));
    cog_ios_enter_background();
    CHECK_EQ_UINT(2, updates_now());
    now = 10;
    cog_ios_enter_foreground();
    cog_ios_enter_foreground();
    // The scene took a second to show again. Its first frame resumes the loop, with no update owed yet, the next one
    // falling a step later, and each frame after runs its own.
    CHECK_EQ_UINT(0, ios_frame_at(11));
    CHECK_EQ_UINT(1, ios_frame_at(11 + 1.0 / 60));
    CHECK_EQ_UINT(1, ios_frame_at(11 + 2.0 / 60));
    cog_loop_stop();
}

TEST_CHILD(ios_enters_the_background_and_comes_back) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(count_frame_update, nullptr);
    platform_api->on_app_suspend(save_on_suspend, nullptr);
    enter_the_background_and_come_back();
    CHECK_EQ_STR("suspend resume ", heard);
}

TEST(on_ios_entering_the_background_runs_the_last_update_and_its_write_before_returning_and_the_foreground_resumes) {
    struct test_child child;
    SPAWN(ios_enters_the_background_and_comes_back, &child);
    check_child(&child);
}

TEST_CHILD(ios_enters_the_background_without_a_suspend_callback) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(save_on_the_second_update, nullptr);
    enter_the_background_and_come_back();
    CHECK_EQ_STR("resume ", heard);
}

TEST(on_ios_entering_the_background_without_a_suspend_callback_still_runs_the_last_update_and_waits_for_its_write) {
    struct test_child child;
    SPAWN(ios_enters_the_background_without_a_suspend_callback, &child);
    check_child(&child);
}

#endif

#if defined(_WIN32)

#include <windows.h>

// Windows' low-memory notification, polled as each frame begins, replaced by an event the test signals and resets:
// one warning as it turns signalled, at the next update, none while it stays signalled, and one again after a reset
// and a new signal.

// What the frame at time heard, each update waited for.
static void check_frame_heard(double time, const char *expected) {
    now = time;
    cog_loop_frame();
    cog_loop_wait_for_update();
    CHECK_EQ_STR(expected, heard);
    heard[0] = 0;
}

TEST_CHILD(lifecycle_polls_low_memory_on_windows) {
    cog_plugin_register_builtins();
    test_get_apis();
    HANDLE low_memory = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(low_memory);
    cog_windows_low_memory_notification = low_memory;
    cog_hooks = (cog_loop_hooks){.clock = fake_clock, .begin_frame = cog_system_poll_low_memory};
    platform_api->on_update(hear_update, nullptr);
    platform_api->on_app_low_memory(hear_low_memory, nullptr);
    cog_loop_start();
    check_frame_heard(0, "update ");
    SetEvent(low_memory);
    check_frame_heard(1.0 / 60, "low-memory update ");
    check_frame_heard(2.0 / 60, "update ");
    check_frame_heard(3.0 / 60, "update ");
    ResetEvent(low_memory);
    check_frame_heard(4.0 / 60, "update ");
    SetEvent(low_memory);
    check_frame_heard(5.0 / 60, "low-memory update ");
    check_frame_heard(6.0 / 60, "update ");
    cog_loop_stop();
    CloseHandle(low_memory);
}

TEST(on_windows_low_memory_signalled_calls_its_callback_once_at_the_next_update_and_again_only_after_a_reset) {
    struct test_child child;
    SPAWN(lifecycle_polls_low_memory_on_windows, &child);
    check_child(&child);
}

#endif
