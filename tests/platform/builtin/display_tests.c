// The display: the snapshot the getters read, shared by every system, a whole update reading one state; the update
// count following the rate, not the display's; and on macOS the main screen while windowless, the window's screen once
// it opens, and the display link and the getters following the window to another screen (api.md, Window;
// architecture.md, Main loop and Window). cog_run runs once per process, so each test of it runs in a child, on a
// fake surface, so no GPU device is made.

#include "core/builtin/core.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>

#define CHECK_DISPLAY(expected, read)                                                                                  \
    do {                                                                                                               \
        cog_display_state checked = (read);                                                                            \
        CHECK_EQ_INT((expected).size.w, checked.size.w);                                                               \
        CHECK_EQ_INT((expected).size.h, checked.size.h);                                                               \
        CHECK_EQ_FLOAT((expected).refresh_rate, checked.refresh_rate, 0);                                              \
    } while (0)

static cog_display_state read_display(void) {
    return (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
}

TEST(the_display_getters_read_the_display_reported_as_of_the_last_snapshot) {
    cog_display_state first = {{5120, 2880}, 60}, second = {{3024, 1964}, 120};
    cog_display_report(&first);
    cog_window_snapshot();
    cog_display_report(&second);
    CHECK_DISPLAY(first, read_display());
    cog_window_snapshot();
    CHECK_DISPLAY(second, read_display());
    cog_display_report(&(cog_display_state){});
    cog_window_snapshot();
}

// A fake surface in gfx's place: a target while the window is open, presented by doing nothing.

static cog_gfx_texture acquire_once_open(void) {
    return (cog_gfx_texture){cog_window_is_open() ? 1 : 0};
}

static void present_nothing(void) {}

static void run(void) {
    cog_hooks.acquire = acquire_once_open;
    cog_hooks.present = present_nothing;
    cog_run();
}

// A whole update reads one display: one reported while it runs shows from the next update, read from the update and
// from a high-priority job alike. Frames on a fake clock, a step of the default rate apart, run one update each: frame
// k runs update k + 1. Update 2 has a changed display reported and waits for it: with workers, the main thread reports
// it at step 2 of a frame run meanwhile, at the same time, which starts no update; without, the update reports it
// inline.

static double now;

static double fake_clock(void) {
    return now;
}

static cog_display_state before, after_change, in_job, next;
static uint32_t asked, changed; // atomics: update 2 has queued the report, and the main thread has reported it

static cog_display_state changed_from(cog_display_state display) {
    return (cog_display_state){{display.size.w + 1, display.size.h + 1}, display.refresh_rate + 1};
}

static void report_changed(void *) {
    cog_display_state display = changed_from(before);
    cog_display_report(&display);
    __atomic_store_n(&changed, 1, __ATOMIC_RELEASE);
    cog_wake_all(&changed);
}

static void change_display_during_update(void) {
    if (core_api->job_get_worker_count() == 0) {
        report_changed(nullptr);
        return;
    }
    platform_loop_queue(report_changed, nullptr, 0);
    now += 1; // so that the frame gives this update up, and the next applies the report beside it
    __atomic_store_n(&asked, 1, __ATOMIC_RELEASE);
    cog_wake_all(&asked);
    while (!__atomic_load_n(&changed, __ATOMIC_ACQUIRE)) cog_wait(&changed, 0);
}

static bool read_in_job(void *, uint32_t) {
    in_job = read_display();
    return true;
}

static void update_changing_the_display(void *) {
    updates++;
    if (updates == 2) {
        before = read_display();
        change_display_during_update();
        after_change = read_display();
        cog_job job = core_api->job_run(read_in_job, nullptr, 1, COG_JOB_HIGH);
        core_api->job_wait(job);
        core_api->job_release(job);
    } else if (updates == 3) {
        next = read_display();
    }
}

TEST_CHILD(reads_one_display_for_a_whole_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    cog_display_report(&(cog_display_state){{1024, 768}, 60});
    platform_api->on_update(update_changing_the_display, nullptr);
    cog_loop_start();
    for (uint32_t frame = 0; frame < 3; frame++) {
        now = frame / 60.0;
        cog_loop_frame();
        if (frame == 1 && core_api->job_get_worker_count() > 0) {
            while (!__atomic_load_n(&asked, __ATOMIC_ACQUIRE)) cog_wait(&asked, 0);
            now = frame / 60.0;
            cog_loop_frame();
            // The one that draws it, unless it ended within the last, with no other due.
            cog_loop_wait_for_update();
            cog_loop_frame();
        }
        cog_loop_wait_for_update();
    }
    CHECK_EQ_UINT(3, updates);
    CHECK_DISPLAY(((cog_display_state){{1024, 768}, 60}), before);
    CHECK_DISPLAY(before, after_change);
    CHECK_DISPLAY(before, in_job);
    CHECK_DISPLAY(changed_from(before), next);
}

TEST(a_display_reported_during_an_update_shows_from_the_next_in_the_update_and_its_high_priority_jobs_alike) {
    struct test_child child;
    SPAWN(reads_one_display_for_a_whole_update, &child);
    check_child(&child);
}

// The display as AppKit's NSScreen and CVDisplayLink give it: macOS's own, which Windows' tests check against their
// monitors in win32_window_tests.c and X11's against xrandr in x11_tests.c; loop_tests.c paces frames at other rates
// on every system.

#if TARGET_OS_OSX

// A screen's size in pixels and refresh rate, as AppKit gives them.
static cog_display_state screen_display(const cog_macos_screen_info *screen) {
    return (cog_display_state){
        {(int32_t)lround(screen->width * screen->scale), (int32_t)lround(screen->height * screen->scale)},
        (float)screen->refresh_rate,
    };
}

// At a rate other than 0, updates follow the rate, whatever the display: frames paced at each screen's frame interval
// on a fake clock run 30 updates in each second at a rate of 30.

static void count_plainly(void *) {
    updates++;
}

TEST_CHILD(updates_at_the_rate_on_every_screens_frames) {
    cog_plugin_register_builtins();
    test_get_apis();
    uint32_t screens = cog_macos_screen_count();
    CHECK(screens > 0);
    cog_hooks = (cog_loop_hooks){.clock = fake_clock};
    platform_api->on_update(count_plainly, nullptr);
    platform_api->set_update_rate(30, 0);
    cog_loop_start();
    cog_loop_frame();
    cog_loop_wait_for_update();
    for (uint32_t s = 0; s < screens; s++) {
        cog_macos_screen_info screen;
        cog_macos_read_screen(s, &screen);
        CHECK(screen.refresh_rate > 0);
        uint64_t from = updates;
        for (uint32_t frame = 1; frame <= (uint32_t)screen.refresh_rate; frame++) {
            now = s + frame / screen.refresh_rate;
            cog_loop_frame();
            cog_loop_wait_for_update();
        }
        CHECK_EQ_UINT(30, updates - from);
    }
}

TEST(at_a_rate_of_30_frames_at_each_screens_refresh_rate_run_30_updates_a_second) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(updates_at_the_rate_on_every_screens_frames, &child);
    check_child(&child);
}

// Windowless, the getters give the main screen.

static cog_display_state windowless_read;

static void update_reading_windowless(void *) {
    updates++;
    windowless_read = read_display();
    platform_api->quit();
}

TEST_CHILD(reads_the_main_screen_windowless) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_macos_screen_info main_screen;
    cog_macos_read_screen(0, &main_screen);
    platform_api->on_update(update_reading_windowless, nullptr);
    run();
    CHECK(!cog_macos_has_application());
    CHECK(main_screen.refresh_rate > 0);
    CHECK_DISPLAY(screen_display(&main_screen), windowless_read);
}

TEST(windowless_the_getters_give_the_main_screens_size_in_pixels_and_refresh_rate) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_main_screen_windowless, &child);
    check_child(&child);
}

// With the window open, the getters give its screen. The update that first reads the window created asks the main
// thread to read the window's screen and the display link's, and the test ends once it has.

static cog_display_state *reads; // each update's, by its number, kept for every update however many run
static uint64_t first_created = UINT64_MAX;
static cog_macos_window_info window_shown;
static cog_macos_screen_info screen_shown;
static uint32_t link_display;
static bool shown; // an atomic: the main thread has read them

static void read_the_window_screen(void) {
    cog_macos_read_window(&window_shown);
    if (window_shown.screen != UINT32_MAX) cog_macos_read_screen(window_shown.screen, &screen_shown);
    link_display = cog_macos_display_link_display();
}

static void read_the_window_screen_queued(void *) {
    read_the_window_screen();
    __atomic_store_n(&shown, true, __ATOMIC_RELEASE);
}

// Counts the update and keeps the display it read; the first update after the window opened sets first_created.
static void record_update(void) {
    updates++;
    reads = core_api->realloc(reads, updates * sizeof *reads);
    reads[updates - 1] = read_display();
    if (updates == 1) platform_api->set_window_title("cog display");
}

static bool first_open_update(void) {
    if (!platform_api->is_window_created() || first_created != UINT64_MAX) return false;
    first_created = updates - 1;
    return true;
}

static void update_reading_the_window_screen(void *) {
    record_update();
    if (first_open_update()) platform_loop_queue(read_the_window_screen_queued, nullptr, 0);
    if (__atomic_load_n(&shown, __ATOMIC_ACQUIRE)) platform_api->quit();
}

TEST_CHILD(reads_the_window_screen) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_the_window_screen, nullptr);
    run();
    CHECK(first_created < updates);
    CHECK(window_shown.screen != UINT32_MAX);
    CHECK(screen_shown.refresh_rate > 0);
    CHECK_DISPLAY(screen_display(&screen_shown), reads[first_created]);
    CHECK_EQ_UINT(screen_shown.display, link_display);
}

TEST(with_the_window_open_the_getters_give_its_screen_whose_display_the_display_link_follows) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(reads_the_window_screen, &child);
    check_child(&child);
}

// Moving the window to another screen moves the display link to its display, and the getters read it from the next
// update. The main thread moves the window, then checks at step 2 of each frame until the display link follows the new
// display, which the display was reported with: then, once the running update ends, the next update to run is the
// first to read it.

static cog_macos_screen_info from_screen, to_screen;
static uint64_t first_reading = UINT64_MAX; // an atomic: the first update to read the new screen

static void watch(void *) {
    if (cog_macos_display_link_display() != to_screen.display) {
        platform_loop_queue(watch, nullptr, 0);
        return;
    }
    cog_loop_wait_for_update();
    __atomic_store_n(&first_reading, updates, __ATOMIC_RELEASE);
}

static void move_to_another_screen(void *) {
    read_the_window_screen();
    from_screen = screen_shown;
    uint32_t to = (window_shown.screen + 1) % cog_macos_screen_count();
    cog_macos_read_screen(to, &to_screen);
    cog_macos_move_window_to_screen(to);
    watch(nullptr);
}

static void update_moving_the_window(void *) {
    record_update();
    if (first_open_update()) platform_loop_queue(move_to_another_screen, nullptr, 0);
    uint64_t first = __atomic_load_n(&first_reading, __ATOMIC_ACQUIRE);
    if (first != UINT64_MAX && updates - 1 == first) platform_api->quit();
}

TEST_CHILD(follows_the_window_to_another_screen) {
    cog_plugin_register_builtins();
    test_get_apis();
    if (cog_macos_screen_count() < 2) {
        printf("one screen\n");
        return;
    }
    platform_api->on_update(update_moving_the_window, nullptr);
    run();
    uint64_t first = first_reading;
    CHECK(first > first_created && first < updates);
    CHECK_DISPLAY(screen_display(&from_screen), reads[first_created]);
    CHECK_DISPLAY(screen_display(&to_screen), reads[first]);
}

TEST(moving_the_window_to_another_screen_moves_the_display_link_and_the_getters_read_it_from_the_next_update) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(follows_the_window_to_another_screen, &child);
    if (strstr(child.output, "one screen\n")) SKIP("one screen: no other screen to move the window to");
    check_child(&child);
}

#endif
