// The window: the changes the setters record and the snapshot the getters read; under cog_run, windowless without a
// setter; on macOS, the window the first setter opens, frames from the display link, its close and quit, a window that
// cannot be made, and the title, size, minimum size, resizability and fullscreen applied to it (api.md, Window;
// architecture.md, Main loop and Window). cog_run runs once per process, so each test of it runs its body in a child,
// whose window stays brief.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "test.h"

#include <math.h>
#include <string.h>

// Each update's number, from 0, and the time cog_run gives up on a test that never quits.
static uint64_t updates;
static double give_up_after = 5;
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

// The changes and the snapshot, shared by every system.

// A system's open and apply, which keep the changes given and the title's copy. Each test of them runs in a child,
// since the window it opens stays open.
static cog_window_changes opened_with, applied_with;
static char opened_title[64], applied_title[64];
static uint32_t opens, applies;

static void keep(cog_window_changes *kept, char *title, const cog_window_changes *changes) {
    *kept = *changes;
    if (changes->title) snprintf(title, 64, "%s", changes->title);
}

static const char *fake_open(const cog_window_changes *changes) {
    opens++;
    keep(&opened_with, opened_title, changes);
    return nullptr;
}

static void fake_apply(const cog_window_changes *changes) {
    applies++;
    keep(&applied_with, applied_title, changes);
}

static void begin_frame(void) {
    cog_window_begin_frame(fake_open, fake_apply);
}

// A child that runs no cog_run, so writes nothing unless a check fails.
static void check_quiet_child(struct test_child *child) {
    CHECK_EQ_STR("", child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

TEST_CHILD(opens_with_the_last_values_then_applies_the_changes_since) {
    char title[] = "first";
    cog_set_window_title(title);
    cog_set_window_title("second");
    title[0] = 'F';
    cog_set_window_size((cog_size){640, 480});
    cog_set_window_size((cog_size){800, 600});
    cog_set_window_min_size((cog_size){320, 240});
    cog_set_window_resizable(false);
    cog_set_window_fullscreen(true);
    cog_set_window_fullscreen(false);
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_UINT(0, applies);
    CHECK_EQ_STR("second", opened_title);
    CHECK_EQ_INT(800, opened_with.size.w);
    CHECK_EQ_INT(600, opened_with.size.h);
    CHECK_EQ_INT(320, opened_with.min_size.w);
    CHECK_EQ_INT(240, opened_with.min_size.h);
    CHECK(opened_with.resizable_set && !opened_with.resizable);
    CHECK(opened_with.fullscreen_set && !opened_with.fullscreen);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
    cog_set_window_fullscreen(true);
    begin_frame();
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_UINT(1, applies);
    CHECK(!applied_with.title && !applied_with.size.w && !applied_with.min_size.w && !applied_with.resizable_set);
    CHECK(applied_with.fullscreen_set && applied_with.fullscreen);
}

TEST(the_window_opens_with_the_last_value_of_each_setter_and_a_copy_of_the_title_then_takes_only_later_changes) {
    struct test_child child;
    SPAWN(opens_with_the_last_values_then_applies_the_changes_since, &child);
    check_quiet_child(&child);
}

TEST_CHILD(opens_with_the_defaults) {
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    cog_set_window_fullscreen(true);
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK(!opened_with.title && !opened_with.min_size.w);
    CHECK_EQ_INT(1280, opened_with.size.w);
    CHECK_EQ_INT(720, opened_with.size.h);
    CHECK(opened_with.resizable_set && opened_with.resizable);
    CHECK(opened_with.fullscreen_set && opened_with.fullscreen);
}

TEST(without_a_setter_no_window_opens_and_the_first_opens_it_at_1280_by_720_resizable) {
    struct test_child child;
    SPAWN(opens_with_the_defaults, &child);
    check_quiet_child(&child);
}

TEST_CHILD(changes_nothing_for_bad_arguments) {
    cog_set_window_size((cog_size){0, 600});
    CHECK_EQ_STR("cog_set_window_size: {0, 600}: a side is 0 or less", cog_get_last_error());
    cog_set_window_min_size((cog_size){320, -1});
    CHECK_EQ_STR("cog_set_window_min_size: {320, -1}: a side is 0 or less", cog_get_last_error());
    cog_set_window_title(nullptr);
    CHECK_EQ_STR("cog_set_window_title: title is NULL", cog_get_last_error());
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    cog_set_window_title("cog");
    begin_frame();
    cog_set_window_size((cog_size){-1, 600});
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_UINT(0, applies);
}

TEST(a_size_or_minimum_size_with_a_side_of_0_or_less_or_a_null_title_changes_nothing_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(changes_nothing_for_bad_arguments, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "cog_set_window_size: {0, 600}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "cog_set_window_min_size: {320, -1}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "cog_set_window_title: title is NULL\n"));
    CHECK(strstr(child.output, "cog_set_window_size: {-1, 600}: a side is 0 or less\n"));
}

TEST(the_getters_read_the_state_reported_as_of_the_last_snapshot) {
    cog_window_report(&(cog_window_state){{1280, 720}, false});
    cog_window_snapshot();
    cog_window_report(&(cog_window_state){{1920, 1080}, true});
    CHECK_EQ_INT(1280, cog_get_window_size().w);
    CHECK_EQ_INT(720, cog_get_window_size().h);
    CHECK(!cog_is_window_fullscreen());
    cog_window_snapshot();
    CHECK_EQ_INT(1920, cog_get_window_size().w);
    CHECK_EQ_INT(1080, cog_get_window_size().h);
    CHECK(cog_is_window_fullscreen());
    cog_window_report(&(cog_window_state){});
    cog_window_snapshot();
}

// Bad arguments ask for no window.

static void update_with_bad_arguments(void *) {
    if (!count_update()) return;
    created_while_windowless |= cog_is_window_created();
    if (updates == 1) {
        cog_set_window_size((cog_size){-640, 480});
        cog_set_window_min_size((cog_size){320, 0});
        cog_set_window_title(nullptr);
    }
    if (updates == 5) cog_quit();
}

TEST_CHILD(runs_windowless_after_bad_arguments) {
    cog_on_update(update_with_bad_arguments, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK(!created_while_windowless);
}

TEST(setters_given_bad_arguments_open_no_window) {
    struct test_child child;
    SPAWN(runs_windowless_after_bad_arguments, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "cog_set_window_size: {-640, 480}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "cog_set_window_min_size: {320, 0}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "cog_set_window_title: title is NULL\n"));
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

// When a change first shows in the snapshot, however the loop batches updates into jobs. The update queues watch, then
// calls the setters: watch runs at step 2 of every frame from then on until applied() reads true on the main thread,
// which happens first in the frame whose step 1 applied the change, since no earlier step 1 came after the setters.
// Every job that started before that step 1 reads the state before the change, and every job from that frame's step 4
// on reads it: so once the running job ends, the next update to run is the first to read the change.
static bool (*applied)(void);
static uint64_t first_reading = UINT64_MAX; // an atomic: the first update to read the change
static uint32_t windows_when_applied;

static void watch(void *) {
    if (!applied()) {
        cog_loop_queue(watch, nullptr, 0);
        return;
    }
    windows_when_applied = cog_macos_window_count();
    cog_loop_wait_for_update();
    __atomic_store_n(&first_reading, updates, __ATOMIC_RELEASE);
}

static void watch_then(bool (*applied_now)(void)) {
    applied = applied_now;
    cog_loop_queue(watch, nullptr, 0);
}

static uint64_t first_reading_known(void) {
    return __atomic_load_n(&first_reading, __ATOMIC_ACQUIRE);
}

// The update that calls the first setter, the first that read the window created, and the windows open at the frame
// that opened it and when the test ends, counted on the main thread.
constexpr uint64_t setter_update = 3;
static uint64_t first_created = UINT64_MAX;
static uint32_t windows_at_end;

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
        watch_then(cog_window_is_open);
        set();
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
    CHECK_EQ_UINT(1, windows_when_applied);
    CHECK(first_created > setter_update);
    CHECK_EQ_UINT(first_reading_known(), first_created);
    CHECK_EQ_UINT(1, windows_at_end);
}

TEST(a_title_set_from_the_update_opens_one_window_at_a_frame_after_it_read_created_from_the_first_update_after_that) {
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
    CHECK_EQ_UINT(1, windows_when_applied);
    CHECK_EQ_UINT(first_reading_known(), first_created);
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

// The window's properties, applied at the frame after the update that set them, shown on the NSWindow in points at the
// backing scale, and read back from the snapshot from the first update after that.

static cog_macos_window_info shown;

// An atomic: the info a queued read filled last, so a setter called after it cannot have been applied first.
static cog_macos_window_info *last_read;

static void read_into(void *data) {
    cog_macos_window_info *info = *(cog_macos_window_info **)data;
    cog_macos_read_window(info);
    __atomic_store_n(&last_read, info, __ATOMIC_RELEASE);
}

// Reads the NSWindow into *info at step 2 of the next frame.
static void queue_read(cog_macos_window_info *info) {
    cog_loop_queue(read_into, &info, sizeof info);
}

static bool has_read(cog_macos_window_info *info) {
    return __atomic_load_n(&last_read, __ATOMIC_ACQUIRE) == info;
}

#define CHECK_SIZE(w_expected, h_expected, size)                                                                       \
    do {                                                                                                               \
        cog_size checked = (size);                                                                                     \
        CHECK_EQ_INT(w_expected, checked.w);                                                                           \
        CHECK_EQ_INT(h_expected, checked.h);                                                                           \
    } while (0)

// The points AppKit shows, converted at the backing scale, as pixels.
#define CHECK_PIXELS(info, w_expected, h_expected, w_points, h_points)                                                \
    do {                                                                                                               \
        CHECK_EQ_FLOAT(w_expected, (info).w_points * (info).scale, 0.01);                                              \
        CHECK_EQ_FLOAT(h_expected, (info).h_points * (info).scale, 0.01);                                              \
    } while (0)

// The size each update read, by its number, and the setters' update, which reads it again after them.
constexpr uint32_t sizes_kept = 256;
static cog_size sizes_read[sizes_kept];
static uint64_t setters_at = UINT64_MAX;
static cog_size size_after_setting;

// The first update after the window opened: the setters' update.
static bool first_open_update(void) {
    if (!cog_is_window_created() || first_created != UINT64_MAX) return false;
    first_created = setters_at = updates - 1;
    return true;
}

// Counts the update and keeps the size it read. False once the test has run too long.
static bool record_update(void) {
    if (!count_update()) return false;
    if (updates <= sizes_kept) sizes_read[updates - 1] = cog_get_window_size();
    return true;
}

// Reads the NSWindow two updates after the first to read the change, and then quits.
static void read_window_and_quit(void *) {
    cog_macos_read_window(&shown);
    cog_quit();
}

static void read_once_read_back(void) {
    uint64_t first = first_reading_known();
    if (first != UINT64_MAX && updates - 1 == first + 2) cog_loop_queue(read_window_and_quit, nullptr, 0);
}

static bool not_resizable(void) {
    cog_macos_window_info info;
    cog_macos_read_window(&info);
    return !info.resizable;
}

static void update_setting_the_properties(void *) {
    if (!record_update()) return;
    if (updates == 1) {
        cog_set_window_size((cog_size){800, 600});
        cog_set_window_title("opened");
    }
    if (first_open_update()) {
        watch_then(not_resizable);
        cog_set_window_title("cog properties");
        cog_set_window_size((cog_size){500, 400});
        cog_set_window_size((cog_size){640, 480});
        cog_set_window_min_size((cog_size){320, 240});
        // Last, so that once the watch sees it, every setter's change has been applied.
        cog_set_window_resizable(false);
        size_after_setting = cog_get_window_size();
    }
    read_once_read_back();
}

TEST_CHILD(applies_the_properties_at_a_frame_after_the_update) {
    cog_on_update(update_setting_the_properties, nullptr);
    cog_run();
    CHECK(!gave_up);
    uint64_t first = first_reading_known();
    CHECK(first > setters_at && first + 2 < sizes_kept);
    // Opened at the size set before; the setters' update reads it to its end.
    CHECK_SIZE(800, 600, sizes_read[setters_at]);
    CHECK_SIZE(800, 600, size_after_setting);
    for (uint64_t update = setters_at; update < first; update++) CHECK_SIZE(800, 600, sizes_read[update]);
    // Only the second size applied, read from the first update after.
    for (uint64_t update = first; update <= first + 2; update++) CHECK_SIZE(640, 480, sizes_read[update]);
    CHECK_EQ_STR("cog properties", shown.title);
    CHECK(shown.scale >= 1);
    CHECK_PIXELS(shown, 640, 480, width, height);
    CHECK_PIXELS(shown, 320, 240, min_width, min_height);
    CHECK(!shown.resizable);
    CHECK(!shown.fullscreen);
}

TEST(a_title_size_minimum_size_and_resizability_set_from_an_update_show_on_the_nswindow_in_pixels_and_read_back_after) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(applies_the_properties_at_a_frame_after_the_update, &child);
    check_child(&child);
}

// The minimum size bounds the content: a smaller size set with it is raised to it, and a window smaller than a new
// minimum grows to it.
static cog_macos_window_info raised_shown;
static uint64_t raised_first = UINT64_MAX;

static bool shown_at(int32_t w, int32_t h) {
    cog_macos_window_info info;
    cog_macos_read_window(&info);
    return fabs(info.width * info.scale - w) < 0.01 && fabs(info.height * info.scale - h) < 0.01;
}

static bool raised(void) {
    return shown_at(700, 500);
}

static bool grown(void) {
    return shown_at(900, 640);
}

static void update_bounding_the_size(void *) {
    if (!record_update()) return;
    if (updates == 1) cog_set_window_title("cog minimum size");
    if (first_open_update()) {
        watch_then(raised);
        cog_set_window_min_size((cog_size){700, 500});
        cog_set_window_size((cog_size){400, 300});
        return;
    }
    if (raised_first == UINT64_MAX) {
        raised_first = first_reading_known();
        if (raised_first != UINT64_MAX) queue_read(&raised_shown);
    } else if (setters_at < raised_first) {
        if (!has_read(&raised_shown)) return;
        __atomic_store_n(&first_reading, UINT64_MAX, __ATOMIC_RELEASE);
        setters_at = updates - 1;
        watch_then(grown);
        cog_set_window_min_size((cog_size){900, 640});
    } else {
        read_once_read_back();
    }
}

TEST_CHILD(bounds_the_content_by_the_minimum_size) {
    cog_on_update(update_bounding_the_size, nullptr);
    cog_run();
    CHECK(!gave_up);
    uint64_t first = first_reading_known();
    CHECK(raised_first <= setters_at && first > setters_at && first + 2 < sizes_kept);
    CHECK_SIZE(700, 500, sizes_read[raised_first]);
    CHECK_PIXELS(raised_shown, 700, 500, width, height);
    CHECK_SIZE(900, 640, sizes_read[first]);
    CHECK_PIXELS(shown, 900, 640, width, height);
    CHECK_PIXELS(shown, 900, 640, min_width, min_height);
    CHECK(shown.resizable);
}

TEST(a_size_below_the_minimum_is_raised_to_it_and_a_window_below_a_new_minimum_grows_to_it) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(bounds_the_content_by_the_minimum_size, &child);
    check_child(&child);
}

// Fullscreen in and out, as quickly as macOS's transitions allow. Where macOS never finishes the transition in, as when
// the application could not become active while the user works in another, the child says so instead of failing, and
// the test skips.
constexpr double fullscreen_give_up_after = 15, inactive_give_up_after = 3;
static double asked_at;
static bool inactive;
static const char cannot_go_fullscreen[] = "macOS did not take the window into fullscreen";
static cog_size windowed_size, fullscreen_size, restored_size;
static cog_macos_window_info fullscreen_shown;
static uint64_t entered, left;
static bool left_asked;

// Fullscreen once the window has opened; windowed again once fullscreen has been read, then the window read and quit.
static void update_going_fullscreen(void *) {
    if (!count_update()) return;
    if (updates == 1) {
        cog_set_window_title("cog fullscreen");
        cog_set_window_size((cog_size){640, 400});
    }
    if (first_open_update()) {
        windowed_size = cog_get_window_size();
        asked_at = cog_get_time();
        cog_set_window_fullscreen(true);
    } else if (!entered) {
        if (!cog_is_window_fullscreen()) {
            // Read at a frame before this update started.
            inactive = !shown.key && cog_get_time() - asked_at > inactive_give_up_after;
            if (inactive) cog_quit();
            queue_read(&shown);
            return;
        }
        entered = updates;
        fullscreen_size = cog_get_window_size();
        queue_read(&fullscreen_shown);
    } else if (!left_asked) {
        if (!has_read(&fullscreen_shown)) return;
        left_asked = true;
        cog_set_window_fullscreen(false);
    } else if (!left) {
        if (cog_is_window_fullscreen()) return;
        left = updates;
        restored_size = cog_get_window_size();
        cog_loop_queue(read_window_and_quit, nullptr, 0);
    }
}

TEST_CHILD(goes_fullscreen_and_back) {
    give_up_after = fullscreen_give_up_after;
    cog_on_update(update_going_fullscreen, nullptr);
    cog_run();
    if (inactive) {
        printf("%s: the application did not become active, as macOS refuses while the user works in another\n",
               cannot_go_fullscreen);
        return;
    }
    if (gave_up && !entered) {
        printf("%s within %g s\n", cannot_go_fullscreen, fullscreen_give_up_after);
        return;
    }
    CHECK(!gave_up);
    CHECK_SIZE(640, 400, windowed_size);
    CHECK(fullscreen_shown.fullscreen);
    CHECK(fullscreen_size.w != windowed_size.w || fullscreen_size.h != windowed_size.h);
    CHECK(!shown.fullscreen);
    CHECK_SIZE(640, 400, restored_size);
    CHECK_PIXELS(shown, 640, 400, width, height);
}

TEST(fullscreen_reads_true_once_macos_has_entered_it_and_false_once_the_window_is_back) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(goes_fullscreen_and_back, &child);
    const char *cannot = strstr(child.output, cannot_go_fullscreen);
    if (cannot && child.exit_code == 0) SKIP("%.*s", (int)strcspn(cannot, "\n"), cannot);
    check_child(&child);
}

#endif
