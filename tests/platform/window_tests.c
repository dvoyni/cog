// The window under cog_run: windowless without a setter; on macOS, the window the first setter opens, frames from the
// display link, its close and quit, and a window that cannot be made (api.md, Window; architecture.md, Main loop and
// Window). cog_run runs once per process, so each test runs its body in a child, whose window stays brief.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "test.h"

#include <string.h>

// Each update's number, from 0, and the time cog_run gives up on a test that never quits.
static uint64_t updates;
constexpr double give_up_after = 5;
static bool gave_up;

// Counts the update, and quits once the test has run too long. False then.
static bool count_update(void) {
    updates++;
    if (cog_get_time() < give_up_after) return true;
    gave_up = true;
    cog_quit();
    return false;
}

static void check_child(struct test_child *child) {
    // The first line is the version's; anything after it is a failure's.
    const char *rest = strchr(child->output, '\n');
    CHECK_EQ_STR("", rest ? rest + 1 : child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

// Windowless.

static bool created_while_windowless;

static void update_windowless(void *) {
    if (!count_update()) return;
    created_while_windowless |= cog_is_window_created();
    if (updates == 15) cog_quit();
}

TEST_CHILD(runs_without_a_setter) {
    cog_on_update(update_windowless, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK_EQ_UINT(15, updates);
    CHECK(!created_while_windowless);
#if TARGET_OS_OSX
    CHECK(!cog_macos_has_application());
#endif
}

TEST(without_a_window_setter_the_game_runs_windowless_and_no_application_is_made) {
    struct test_child child;
    SPAWN(runs_without_a_setter, &child);
    check_child(&child);
}

#if TARGET_OS_OSX

#include <dlfcn.h>

// Whether this process may open windows: a login session with the window server, which a process started over SSH
// lacks. CoreGraphics' call, looked up since AppKit has loaded it but the tests do not link it.
static bool has_window_server(void) {
    const void *(*session)(void) = (const void *(*)(void))dlsym(RTLD_DEFAULT, "CGSessionCopyCurrentDictionary");
    return session && session();
}

#define SKIP_WITHOUT_WINDOW_SERVER()                                                                                   \
    do {                                                                                                               \
        if (!has_window_server()) SKIP("no window server session to open a window in");                               \
    } while (0)

// The update that calls the first setter, the first that read the window created, and the windows open at the frame
// after the setter's and when the test ends, counted on the main thread.
constexpr uint64_t setter_update = 3;
static uint64_t first_created = UINT64_MAX;
static uint32_t windows_next_frame, windows_at_end;

static void count_windows_next_frame(void *) {
    windows_next_frame = cog_macos_window_count();
}

static void count_windows_at_end(void *) {
    windows_at_end = cog_macos_window_count();
    cog_quit();
}

// Opens the window at the setter's update, and ends the test two updates after it reads the window created.
static void update_opening(void (*set)(void)) {
    if (!count_update()) return;
    uint64_t update = updates - 1;
    if (cog_is_window_created()) {
        if (first_created == UINT64_MAX) first_created = update;
        if (update == first_created + 2) cog_loop_queue(count_windows_at_end, nullptr, 0);
    } else if (update == setter_update) {
        set();
        cog_loop_queue(count_windows_next_frame, nullptr, 0);
    }
}

static void set_title(void) {
    cog_set_window_title("cog");
}

static void update_setting_the_title(void *) {
    update_opening(set_title);
}

TEST_CHILD(opens_the_window_from_the_update) {
    cog_on_update(update_setting_the_title, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK(cog_macos_has_application());
    CHECK_EQ_UINT(1, windows_next_frame);
    CHECK_EQ_UINT(setter_update + 1, first_created);
    CHECK_EQ_UINT(1, windows_at_end);
}

TEST(a_title_set_from_the_update_opens_one_window_by_the_next_frame_created_from_the_following_update) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(opens_the_window_from_the_update, &child);
    check_child(&child);
}

// Each item calls one of the setters.
static bool set_one(void *, uint32_t index) {
    switch (index % 6) {
    case 0: cog_set_window_title("cog"); break;
    case 1: cog_set_window_size((cog_size){640, 480}); break;
    case 2: cog_set_window_min_size((cog_size){320, 240}); break;
    case 3: cog_set_window_resizable(false); break;
    case 4: cog_set_window_fullscreen(false); break;
    default: cog_set_window_orientation(COG_ORIENTATION_ANY); break;
    }
    return true;
}

static void set_from_several_threads(void) {
    cog_job job = cog_job_run(set_one, nullptr, 48, COG_JOB_HIGH);
    cog_set_window_title("cog");
    cog_job_wait(job);
    cog_job_release(job);
}

static void update_setting_from_several_threads(void *) {
    update_opening(set_from_several_threads);
}

TEST_CHILD(opens_one_window_for_setters_on_several_threads) {
    cog_on_update(update_setting_from_several_threads, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK_EQ_UINT(1, windows_next_frame);
    CHECK_EQ_UINT(1, windows_at_end);
}

TEST(setters_called_from_several_threads_before_one_frame_open_a_single_window) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(opens_one_window_for_setters_on_several_threads, &child);
    check_child(&child);
}

// Renders a second with the window open: a fake target, since gfx's surface comes later, counted on the main thread
// with the display's refresh rate read there.
static uint64_t renders, renders_at_start, updates_at_start, renders_in_a_second, updates_in_a_second;
static double created_at, second_start, refresh_rate;
constexpr double settle = 0.5;

static cog_gfx_texture acquire_once_open(void) {
    return (cog_gfx_texture){cog_window_is_open() ? 1 : 0};
}

static void count_render(void *, cog_gfx_texture) {
    __atomic_fetch_add(&renders, 1, __ATOMIC_RELAXED);
    refresh_rate = cog_macos_refresh_rate();
}

static void update_for_a_second(void *) {
    if (!count_update()) return;
    if (updates == 1) cog_set_window_title("cog");
    if (!cog_is_window_created()) return;
    double now = cog_get_time();
    uint64_t rendered = __atomic_load_n(&renders, __ATOMIC_RELAXED);
    if (created_at == 0) created_at = now;
    // The updates opening the window held up are caught up before the second starts.
    if (now - created_at < settle) return;
    if (second_start == 0) {
        second_start = now;
        renders_at_start = rendered;
        updates_at_start = updates;
    } else if (now - second_start >= 1) {
        renders_in_a_second = rendered - renders_at_start;
        updates_in_a_second = updates - updates_at_start;
        cog_quit();
    }
}

TEST_CHILD(renders_at_the_refresh_rate) {
    cog_hooks.acquire = acquire_once_open;
    cog_on_update(update_for_a_second, nullptr);
    cog_on_render(count_render, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK(refresh_rate > 0);
    CHECK_EQ_FLOAT(refresh_rate, (double)renders_in_a_second, refresh_rate * 0.1);
    CHECK_EQ_FLOAT(60, (double)updates_in_a_second, 6);
}

TEST(with_the_window_open_a_second_renders_as_often_as_the_display_refreshes_and_updates_at_their_rate) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(renders_at_the_refresh_rate, &child);
    check_child(&child);
}

// Asks the main thread, once the window is open, to end the run as the user would.
static void close_window(void *) {
    cog_macos_close_window();
}

static void terminate(void *) {
    cog_macos_terminate();
}

static void (*end_the_run)(void *);

static void update_ending_the_run(void *) {
    if (!count_update()) return;
    if (updates == 1) cog_set_window_title("cog");
    if (cog_is_window_created() && first_created == UINT64_MAX) {
        first_created = updates - 1;
        cog_loop_queue(end_the_run, nullptr, 0);
    }
}

static void run_until_ended_by(void (*end)(void *)) {
    end_the_run = end;
    cog_on_update(update_ending_the_run, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK(first_created != UINT64_MAX);
}

TEST_CHILD(ends_on_a_close_request) {
    run_until_ended_by(close_window);
}

TEST(a_close_request_ends_cog_run) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(ends_on_a_close_request, &child);
    check_child(&child);
}

TEST_CHILD(ends_on_terminate) {
    run_until_ended_by(terminate);
}

TEST(terminate_ends_cog_run) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(ends_on_terminate, &child);
    check_child(&child);
}

TEST_CHILD(fails_to_make_the_window) {
    cog_window_failure = "forced by a test";
    cog_set_window_title("cog");
    cog_run();
}

TEST(a_window_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_window, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: forced by a test\n"));
}

#endif
