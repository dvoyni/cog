// Headless platform under cog_run (architecture.md, Headless platform): one update a frame, however late, over a clock
// that moves one step each, paused too; frames never before their time in wall time, the lag past the most
// allowed dropped; the virtual window, made by its first setter, rendered into builtin and headless gfx's target; and
// the signals and the console's events that close the game, its writes finished. Each runs in a child, as cog_run runs once a
// process.
//
// What is timed is only that a frame never comes too soon, which holds on however slow a machine.

// sigaction, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "cog.h"
#include "platform/headless/compose.h"
#include "run.h"
#include "test.h"

// ---- running a child

constexpr uint64_t most_updates = 32;

// What each update read as it ran, by its number.
static struct {
    double time, clock, wall; // the loop's time and clock, and core_api->get_time
    uint64_t frame;
    bool has_window;
    cog_size window_size, display_size;
} seen[most_updates];

static uint64_t updates_wanted;

static void note_update(void) {
    seen[updates].time = platform_api->loop_time();
    seen[updates].clock = platform_api->clock();
    seen[updates].wall = core_api->get_time();
    seen[updates].frame = platform_api->loop_frames();
    seen[updates].has_window = platform_api->is_window_created();
    seen[updates].window_size = platform_api->get_window_size();
    seen[updates].display_size = platform_api->get_display_size();
    if (++updates == updates_wanted) platform_api->quit();
}

// Keeps an update running for seconds, so that its frame ends late.
static void outlast(double seconds) {
    double end = core_api->get_time() + seconds;
    while (core_api->get_time() < end) {}
}

static void run_for(uint64_t count, cog_update_fn update) {
    updates_wanted = count;
    platform_api->on_update(update, nullptr);
    cog_run();
}

static void compose_without_gfx(void) {
    compose_core_and_headless_platform();
    test_get_apis();
}

// ---- the frames and the clock

static void update_changing_the_rate_and_running_late(void *) {
    // Several steps long, so that frames fall behind.
    if (updates == 3) outlast(0.1);
    if (updates == 5) platform_api->set_update_rate(200, 0);
    note_update();
}

TEST_CHILD(runs_one_update_a_frame) {
    compose_without_gfx();
    platform_api->set_update_rate(100, 0);
    run_for(10, update_changing_the_rate_and_running_late);
    CHECK_EQ_UINT(10, updates);
    for (uint64_t i = 0; i < updates; i++) {
        CHECK_EQ_UINT(i + 1, seen[i].frame);
        // A new rate's steps follow the one its update began.
        double time = i <= 6 ? (double)i / 100 : 6.0 / 100 + (double)(i - 6) / 200;
        CHECK_EQ_FLOAT(time, seen[i].time, 1e-12);
        CHECK_EQ_FLOAT(time, seen[i].clock, 1e-12);
    }
}

TEST(on_headless_platform_cog_run_s_frames_run_one_update_each_and_move_the_clock_one_step_even_late) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_one_update_a_frame, &child);
    check_child(&child);
}

// A plugin's frame that steps the loop its second update paused, and resumes it, by the frames.
static void step_and_resume(void *) {
    if (platform_api->loop_frames() == 5) platform_api->loop_step(2);
    if (platform_api->loop_frames() == 9) platform_api->loop_resume();
}

static void update_pausing_at_the_second(void *) {
    if (updates == 1) platform_api->loop_pause();
    note_update();
}

TEST_CHILD(runs_paused_frames) {
    compose_without_gfx();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.frame = step_and_resume}, nullptr);
    platform_api->set_update_rate(100, 0);
    run_for(6, update_pausing_at_the_second);
    static const struct {
        uint64_t frame;
        double time; // in updates
    } expected[] = {{1, 0}, {2, 1}, {5, 2}, {6, 3}, {9, 3}, {10, 4}};
    for (uint64_t i = 0; i < updates; i++) {
        CHECK_EQ_UINT(expected[i].frame, seen[i].frame);
        CHECK_EQ_FLOAT(expected[i].time / 100, seen[i].time, 1e-9);
        CHECK_EQ_FLOAT((double)(expected[i].frame - 1) / 100, seen[i].clock, 1e-9);
    }
}

TEST(on_headless_platform_paused_frames_go_on_with_the_clock_and_run_a_step_s_updates_alone) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_paused_frames, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- injected input

// The window's and the app's calls stay a test's, on the main thread too.
static void inject_input(void *, uint64_t updates_run) {
    if (updates_run != 1) return;
    platform_api->test_key_down(COG_KEY_W);
    platform_api->test_text("w");
    platform_api->test_mouse_move((cog_vec2){3, 4});
    platform_api->test_mouse_button_down(COG_MOUSE_RIGHT);
    platform_api->test_mouse_button_up(COG_MOUSE_RIGHT);
    platform_api->test_mouse_wheel((cog_vec2){0, 1});
    platform_api->test_touch_down(9, (cog_vec2){5, 6});
    platform_api->test_gamepad_connect(2, COG_GAMEPAD_FAMILY_XBOX);
    platform_api->test_gamepad_button_down(2, COG_GAMEPAD_SOUTH);
    platform_api->test_window_focus(false);
}

static void update_reading_input(void *) {
    uint32_t touches;
    platform_api->get_touches(&touches);
    bool is_sent = updates == 1; // before this one
    CHECK_EQ_INT(is_sent, platform_api->is_key_pressed(COG_KEY_W));
    CHECK_EQ_STR(is_sent ? "w" : "", text_input_api->get_text_input());
    CHECK_EQ_INT(is_sent, platform_api->is_mouse_button_pressed(COG_MOUSE_RIGHT));
    CHECK_EQ_INT(is_sent, platform_api->is_mouse_button_released(COG_MOUSE_RIGHT));
    CHECK_EQ_FLOAT(is_sent, platform_api->get_mouse_wheel().y, 0);
    CHECK_EQ_FLOAT(updates ? 5 : 0, platform_api->get_mouse_position().x, 0); // the finger drives the mouse
    CHECK_EQ_UINT(updates > 0, touches);
    CHECK_EQ_INT(is_sent, platform_api->is_gamepad_button_pressed(2, COG_GAMEPAD_SOUTH));
    if (updates == 2) platform_api->test_key_up(COG_KEY_W);
    if (updates == 3) CHECK(platform_api->is_key_down(COG_KEY_W));
    note_update();
}

TEST_CHILD(injects_input) {
    compose_without_gfx();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.between_updates = inject_input}, nullptr);
    run_for(4, update_reading_input);
}

TEST(under_cog_run_input_is_injected_between_updates_and_refused_in_one_and_the_window_s_events_are_a_test_s_alone) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(injects_input, &child);
    CHECK_EQ_STR("ERROR: platform_api->test_window_focus: valid only in cog_test_run's body, outside callbacks and jobs\n"
                 "ERROR: platform_api->test_key_up: valid only on the main thread while the loop runs, outside an "
                 "update\n",
                 after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- its pace

static double late_until;

static void update_starting_late(void *) {
    note_update();
    if (updates > 1) return;
    outlast(0.2);
    late_until = core_api->get_time();
}

TEST_CHILD(paces_its_frames) {
    compose_without_gfx();
    platform_api->set_update_rate(100, 0.05f);
    double start = core_api->get_time();
    run_for(20, update_starting_late);
    for (uint64_t i = 1; i < updates; i++) {
        CHECK(seen[i].wall >= start + (double)i / 100);
        // Of the 20 steps the first update ran over, the schedule keeps 0.05 s and drops the rest.
        CHECK(seen[i].wall >= late_until - 0.05 + (double)(i - 1) / 100 - 1e-6);
    }
}

TEST(on_headless_platform_no_frame_comes_before_its_time_and_the_lag_past_the_most_allowed_is_dropped) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(paces_its_frames, &child);
    check_child(&child);
}

static bool quit_once_updated(void *, uint32_t) {
    if (!__atomic_load_n(&updates, __ATOMIC_SEQ_CST)) return false;
    platform_api->quit();
    return true;
}

static void count_update_atomically(void *) {
    __atomic_fetch_add(&updates, 1, __ATOMIC_SEQ_CST);
}

TEST_CHILD(quits_while_it_waits) {
    compose_without_gfx();
    // The second frame falls due some 11 days on.
    platform_api->set_update_rate(1e-6f, 0);
    core_api->job_release(core_api->job_run(quit_once_updated, nullptr, 1, COG_JOB_BACKGROUND));
    run_for(0, count_update_atomically);
    CHECK_EQ_UINT(1, updates);
}

TEST(on_headless_platform_a_quit_from_a_job_ends_the_wait_for_the_next_frame) {
    SKIP_QUITTING_ON_IOS();
    if (core_api->job_get_worker_count() == 0) SKIP("without workers no job runs while the loop waits");
    struct test_child child;
    SPAWN(quits_while_it_waits, &child);
    check_child(&child);
}

// ---- the window

static uint64_t renders;
static cog_size rendered_size;

static void render_clearing(void *, cog_gfx_texture target) {
    renders++;
    rendered_size = gfx_api->texture_get_size(target);
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->pass_end();
}

static void update_setting_the_title(void *) {
    if (updates == 1) platform_api->set_window_title("a title");
    note_update();
}

static void run_opening_a_window(void (*register_gfx)(void)) {
    compose_core_and_headless_platform();
    register_gfx();
    test_get_apis();
    platform_api->on_render(render_clearing, nullptr);
    run_for(5, update_setting_the_title);
    for (uint64_t i = 0; i < updates; i++) {
        CHECK_EQ_INT(i >= 2, seen[i].has_window);
        CHECK_EQ_INT(i >= 2 ? 1280 : 0, seen[i].window_size.w);
        CHECK_EQ_INT(i >= 2 ? 720 : 0, seen[i].window_size.h);
        CHECK_EQ_INT(1280, seen[i].display_size.w);
        CHECK_EQ_INT(720, seen[i].display_size.h);
    }
    // The frames of the third update and the fourth: none before the window, nor of the one that quit.
    CHECK_EQ_UINT(2, renders);
    CHECK_EQ_INT(1280, rendered_size.w);
    CHECK_EQ_INT(720, rendered_size.h);
}

TEST_CHILD(opens_a_window_on_builtin_gfx) {
    run_opening_a_window(cog_gfx_builtin_register);
}

TEST_CHILD(opens_a_window_on_headless_gfx) {
    run_opening_a_window(cog_gfx_headless_register);
}

TEST(under_cog_run_the_first_setter_makes_the_virtual_window_and_only_then_do_frames_render_on_builtin_gfx) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(opens_a_window_on_builtin_gfx, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(under_cog_run_the_first_setter_makes_the_virtual_window_and_only_then_do_frames_render_on_headless_gfx) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(opens_a_window_on_headless_gfx, &child);
    check_child(&child);
}

// ---- closing from outside, on desktop alone

#if defined(_WIN32) || TARGET_OS_OSX || (defined(__linux__) && !defined(__ANDROID__))

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef DWORD close_ask;
constexpr close_ask interrupt = CTRL_C_EVENT, terminate = CTRL_BREAK_EVENT;

// A console of the child's own, which its events reach alone, since they go to every process on one. Ctrl+C is heard
// there though the parent had it ignored.
static void prepare_to_ask(void) {
    FreeConsole();
    CHECK(AllocConsole());
    CHECK(SetConsoleCtrlHandler(nullptr, FALSE));
}

static void ask_to_close(close_ask event) {
    if (!GenerateConsoleCtrlEvent(event, 0)) abort();
}

#define SKIP_WITHOUT_A_CONSOLE_TO_SPARE()                                                                              \
    do {                                                                                                               \
        if (!on_github_actions()) SKIP("its console window would take the user's focus");                              \
    } while (0)

#else

#include <signal.h>

typedef int close_ask;
constexpr close_ask interrupt = SIGINT, terminate = SIGTERM;

// The signals' own actions, though the shell that started the tests in the background had them ignored.
static void prepare_to_ask(void) {
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
}

// Handled before it returns.
static void ask_to_close(close_ask asked_signal) {
    raise(asked_signal);
}

#define SKIP_WITHOUT_A_CONSOLE_TO_SPARE()                                                                              \
    do {                                                                                                               \
    } while (0)

#endif

static close_ask sent_ask;

static void update_asking_once(void *) {
    if (++updates == 1) ask_to_close(sent_ask);
}

// No callback is set: the ask quits, at the start of the update after it.
static void run_until_closed(close_ask ask) {
    sent_ask = ask;
    compose_without_gfx();
    prepare_to_ask();
    run_for(0, update_asking_once);
#if !defined(_WIN32)
    CHECK_EQ_UINT(1, updates);
    struct sigaction action;
    CHECK_EQ_INT(0, sigaction(ask, nullptr, &action));
    CHECK(action.sa_handler == SIG_DFL);
#endif
}

TEST_CHILD(closes_by_an_interrupt) {
    run_until_closed(interrupt);
}

TEST_CHILD(closes_by_a_termination) {
    run_until_closed(terminate);
}

TEST(on_headless_platform_ctrl_c_and_a_service_s_stop_quit_cog_run_where_no_close_callback_is_set) {
    SKIP_WITHOUT_A_CONSOLE_TO_SPARE();
    struct test_child child;
    SPAWN(closes_by_an_interrupt, &child);
    check_child(&child);
    SPAWN(closes_by_a_termination, &child);
    check_child(&child);
}

// A game writer whose write completes only once the game has quit, asked to close once more meanwhile.
static bool quit_asked; // an atomic
static cog_fs_request write_request;
static cog_file saved_file;

static bool complete_after_the_quit(void *, uint32_t) {
    if (!__atomic_load_n(&quit_asked, __ATOMIC_SEQ_CST)) return false;
#if !defined(_WIN32)
    // On Windows the console tells of it later, perhaps once cog_run has returned, when it ends the process.
    ask_to_close(interrupt);
#endif
    fs_api->complete(write_request, COG_FS_OK);
    return true;
}

static void write_later(void *, cog_fs_request request, const char *, cog_bytes) {
    write_request = request;
    core_api->job_release(core_api->job_run(complete_after_the_quit, nullptr, 1, COG_JOB_BACKGROUND));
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

static uint32_t closes;

// The first ask is refused, asking again; the second saves and quits.
static void hear_close(void *) {
    if (++closes == 1) {
        ask_to_close(terminate);
        return;
    }
    static const char progress[] = "level 3";
    saved_file = fs_api->write("saves/slot", COG_BYTES(progress));
    platform_api->quit();
    __atomic_store_n(&quit_asked, true, __ATOMIC_SEQ_CST);
}

TEST_CHILD(saves_as_it_closes) {
    compose_without_gfx();
    prepare_to_ask();
    fs_api->mount_read_write(fs_api->rw_create(&later_writer, nullptr), "saves", 0);
    platform_api->on_window_close(hear_close, nullptr);
    sent_ask = interrupt;
    run_for(0, update_asking_once);
    CHECK_EQ_UINT(2, closes);
    CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(saved_file));
}

TEST(on_headless_platform_ctrl_c_and_a_service_s_stop_call_the_close_callback_and_a_save_it_starts_finishes) {
    SKIP_WITHOUT_A_CONSOLE_TO_SPARE();
    struct test_child child;
    SPAWN(saves_as_it_closes, &child);
    check_child(&child);
}

#endif
