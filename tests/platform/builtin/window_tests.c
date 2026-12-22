// The window: the changes the setters record and the snapshot the getters read; under cog_run, windowless without a
// setter, the window the first setter opens, frames rendered with it, and a window that cannot be made; on macOS, its
// close and quit and the title, size, minimum size and resizability applied to the NSWindow (api.md, Window;
// architecture.md, Main loop and Window), each in a child, on a fake surface, so no GPU device is made.

#include "platform/builtin/platform.h"
#if defined(_WIN32)
#include "platform/builtin/windows/win32.h"
#elif defined(__linux__) && !defined(__ANDROID__)
#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/linux/x11.h"
#endif
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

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

// Windowless.

static bool created_while_windowless;

static void update_windowless(void *) {
    updates++;
    created_while_windowless |= platform_api->is_window_created();
    if (updates == 15) platform_api->quit();
}

TEST_CHILD(runs_without_a_setter) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_windowless, nullptr);
    run();
    CHECK_EQ_UINT(15, updates);
    CHECK(!created_while_windowless);
#if TARGET_OS_OSX
    CHECK(!cog_macos_has_application());
#endif
}

TEST(without_a_window_setter_the_game_runs_windowless_and_no_application_is_made) {
    SKIP_QUITTING_ON_IOS();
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
    cog_plugin_register_builtins();
    test_get_apis();
    char title[] = "first";
    platform_api->set_window_title(title);
    platform_api->set_window_title("second");
    title[0] = 'F';
    platform_api->set_window_size((cog_size){640, 480});
    platform_api->set_window_size((cog_size){800, 600});
    platform_api->set_window_min_size((cog_size){320, 240});
    platform_api->set_window_resizable(false);
    platform_api->set_window_fullscreen(true);
    platform_api->set_window_fullscreen(false);
    platform_api->set_window_orientation(COG_ORIENTATION_PORTRAIT);
    platform_api->set_window_orientation(COG_ORIENTATION_LANDSCAPE);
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
    CHECK(opened_with.orientation_set);
    CHECK_EQ_INT(COG_ORIENTATION_LANDSCAPE, opened_with.orientation);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
    platform_api->set_window_fullscreen(true);
    begin_frame();
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_UINT(1, applies);
    CHECK(!applied_with.title && !applied_with.size.w && !applied_with.min_size.w && !applied_with.resizable_set);
    CHECK(applied_with.fullscreen_set && applied_with.fullscreen);
    CHECK(!applied_with.orientation_set);
    platform_api->set_window_orientation(COG_ORIENTATION_ANY);
    begin_frame();
    CHECK_EQ_UINT(2, applies);
    CHECK(applied_with.orientation_set && !applied_with.fullscreen_set);
    CHECK_EQ_INT(COG_ORIENTATION_ANY, applied_with.orientation);
}

TEST(the_window_opens_with_the_last_value_of_each_setter_and_a_copy_of_the_title_then_takes_only_later_changes) {
    struct test_child child;
    SPAWN(opens_with_the_last_values_then_applies_the_changes_since, &child);
    check_quiet_child(&child);
}

TEST_CHILD(opens_with_the_defaults) {
    cog_plugin_register_builtins();
    test_get_apis();
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    platform_api->set_window_fullscreen(true);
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

TEST_CHILD(records_text_input_without_asking_for_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    text_input_api->set_text_input(COG_TEXT_INPUT_EMAIL);
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    platform_api->set_window_title("cog");
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK(opened_with.text_input_set);
    CHECK_EQ_INT(COG_TEXT_INPUT_EMAIL, opened_with.text_input);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    begin_frame();
    CHECK_EQ_UINT(1, applies);
    CHECK(applied_with.text_input_set);
    CHECK_EQ_INT(COG_TEXT_INPUT_OFF, applied_with.text_input);
    CHECK(!applied_with.title && !applied_with.cursor_set);
}

TEST(text_input_asked_opens_no_window_and_reaches_the_window_as_it_opens_then_as_a_change) {
    struct test_child child;
    SPAWN(records_text_input_without_asking_for_the_window, &child);
    check_quiet_child(&child);
}

TEST_CHILD(records_the_text_input_area_only_where_it_changed) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_window_title("cog");
    begin_frame();
    text_input_api->set_text_input_area((cog_rect){0, 0, 0, 0}, 0);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
    text_input_api->set_text_input_area((cog_rect){10, 20, 200, 30}, 50);
    begin_frame();
    CHECK_EQ_UINT(1, applies);
    CHECK(applied_with.text_input_area_set);
    CHECK_EQ_FLOAT(10, applied_with.text_input_area.x, 0);
    CHECK_EQ_FLOAT(20, applied_with.text_input_area.y, 0);
    CHECK_EQ_FLOAT(200, applied_with.text_input_area.w, 0);
    CHECK_EQ_FLOAT(30, applied_with.text_input_area.h, 0);
    CHECK_EQ_FLOAT(50, applied_with.text_input_caret_x, 0);
    text_input_api->set_text_input_area((cog_rect){10, 20, 200, 30}, 50);
    begin_frame();
    CHECK_EQ_UINT(1, applies);
    text_input_api->set_text_input_area((cog_rect){10, 20, 200, 30}, 60);
    text_input_api->set_text_input_area((cog_rect){10, 20, 200, 30}, 50);
    begin_frame();
    CHECK_EQ_UINT(2, applies);
    CHECK_EQ_FLOAT(50, applied_with.text_input_caret_x, 0);
    text_input_api->set_text_input(COG_TEXT_INPUT_TEXT);
    begin_frame();
    CHECK_EQ_UINT(3, applies);
    CHECK(!applied_with.text_input_area_set);
}

TEST(the_text_input_area_reaches_the_window_at_the_next_frame_only_where_it_changed) {
    struct test_child child;
    SPAWN(records_the_text_input_area_only_where_it_changed, &child);
    check_quiet_child(&child);
}

TEST_CHILD(changes_nothing_for_bad_arguments) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_window_size((cog_size){0, 600});
    CHECK_EQ_STR("platform_api->set_window_size: {0, 600}: a side is 0 or less", core_api->get_last_error());
    platform_api->set_window_min_size((cog_size){320, -1});
    CHECK_EQ_STR("platform_api->set_window_min_size: {320, -1}: a side is 0 or less", core_api->get_last_error());
    platform_api->set_window_title(nullptr);
    CHECK_EQ_STR("platform_api->set_window_title: title is NULL", core_api->get_last_error());
    platform_api->set_window_orientation((cog_orientation)3);
    CHECK_EQ_STR("platform_api->set_window_orientation: orientation 3 is not a cog_orientation", core_api->get_last_error());
    text_input_api->set_text_input((cog_text_input)(COG_TEXT_INPUT_PASSWORD + 1));
    CHECK_EQ_STR("text_input_api->set_text_input: kind 7 is not a cog_text_input", core_api->get_last_error());
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    platform_api->set_window_title("cog");
    begin_frame();
    platform_api->set_window_size((cog_size){-1, 600});
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK_EQ_UINT(0, applies);
}

TEST(a_size_or_minimum_size_with_a_side_of_0_or_less_a_null_title_or_no_cog_orientation_or_text_input_changes_nothing_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(changes_nothing_for_bad_arguments, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "platform_api->set_window_size: {0, 600}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "platform_api->set_window_min_size: {320, -1}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "platform_api->set_window_title: title is NULL\n"));
    CHECK(strstr(child.output, "platform_api->set_window_orientation: orientation 3 is not a cog_orientation\n"));
    CHECK(strstr(child.output, "text_input_api->set_text_input: kind 7 is not a cog_text_input\n"));
    CHECK(strstr(child.output, "platform_api->set_window_size: {-1, 600}: a side is 0 or less\n"));
}

TEST(the_getters_read_the_state_reported_as_of_the_last_snapshot) {
    cog_window_report(&(cog_window_state){{1280, 720}, false});
    cog_window_snapshot();
    cog_window_report(&(cog_window_state){{1920, 1080}, true});
    CHECK_EQ_INT(1280, platform_api->get_window_size().w);
    CHECK_EQ_INT(720, platform_api->get_window_size().h);
    CHECK(!platform_api->is_window_fullscreen());
    cog_window_snapshot();
    CHECK_EQ_INT(1920, platform_api->get_window_size().w);
    CHECK_EQ_INT(1080, platform_api->get_window_size().h);
    CHECK(platform_api->is_window_fullscreen());
    cog_window_report(&(cog_window_state){});
    cog_window_snapshot();
    // The reports recorded resize and focus events: taken as an update would, with no callback set in this process,
    // so none is left for the next test.
    cog_events_take();
    cog_events_deliver();
    CHECK(!cog_events_recorded());
}

// Bad arguments ask for no window.

static void update_with_bad_arguments(void *) {
    updates++;
    created_while_windowless |= platform_api->is_window_created();
    if (updates == 1) {
        platform_api->set_window_size((cog_size){-640, 480});
        platform_api->set_window_min_size((cog_size){320, 0});
        platform_api->set_window_title(nullptr);
    }
    if (updates == 5) platform_api->quit();
}

TEST_CHILD(runs_windowless_after_bad_arguments) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_with_bad_arguments, nullptr);
    run();
    CHECK(!created_while_windowless);
}

TEST(setters_given_bad_arguments_open_no_window) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_windowless_after_bad_arguments, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "platform_api->set_window_size: {-640, 480}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "platform_api->set_window_min_size: {320, 0}: a side is 0 or less\n"));
    CHECK(strstr(child.output, "platform_api->set_window_title: title is NULL\n"));
}

// When a change first shows in the snapshot, however the loop batches updates into jobs. The update queues watch, then
// calls the setters: watch runs at step 2 of every frame from then on until applied() reads true on the main thread,
// which happens first in the frame whose step 1 applied the change, since no earlier step 1 came after the setters.
// Every job that started before that step 1 reads the state before the change, and every job from that frame's step 4
// on reads it: so once the running job ends, the next update to run is the first to read the change.
static bool (*applied)(void);
static uint64_t first_reading = UINT64_MAX; // an atomic: the first update to read the change
#if TARGET_OS_OSX
static uint32_t windows_when_applied; // the NSWindows open then
#endif

static void watch(void *) {
    if (!applied()) {
        platform_loop_queue(watch, nullptr, 0);
        return;
    }
#if TARGET_OS_OSX
    windows_when_applied = cog_macos_window_count();
#endif
    cog_loop_wait_for_update();
    __atomic_store_n(&first_reading, updates, __ATOMIC_RELEASE);
}

static void watch_then(bool (*applied_now)(void)) {
    applied = applied_now;
    platform_loop_queue(watch, nullptr, 0);
}

static uint64_t first_reading_known(void) {
    return __atomic_load_n(&first_reading, __ATOMIC_ACQUIRE);
}

// The update that calls the first setter, the first that read the window created, and on macOS the NSWindows open at
// the frame that opened it and when the test ends, counted on the main thread.
constexpr uint64_t setter_update = 3;
static uint64_t first_created = UINT64_MAX;
#if TARGET_OS_OSX
static uint32_t windows_at_end;
#endif

static void quit_at_the_end(void *) {
#if TARGET_OS_OSX
    windows_at_end = cog_macos_window_count();
#endif
    platform_api->quit();
}

// Opens the window at the setter's update, and ends the test two updates after it reads the window created.
static void update_opening(void (*set)(void)) {
    updates++;
    uint64_t update = updates - 1;
    if (platform_api->is_window_created()) {
        if (first_created == UINT64_MAX) first_created = update;
        if (update == first_created + 2) platform_loop_queue(quit_at_the_end, nullptr, 0);
    } else if (update == setter_update) {
        watch_then(cog_window_is_open);
        set();
    }
}

static void set_title(void) {
    platform_api->set_window_title("cog");
}

static void update_setting_the_title(void *) {
    update_opening(set_title);
}

TEST_CHILD(opens_the_window_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_setting_the_title, nullptr);
    run();
    CHECK(first_created > setter_update);
    CHECK_EQ_UINT(first_reading_known(), first_created);
#if TARGET_OS_OSX
    CHECK(cog_macos_has_application());
    CHECK_EQ_UINT(1, windows_when_applied);
    CHECK_EQ_UINT(1, windows_at_end);
#endif
}

TEST(a_title_set_from_the_update_opens_the_window_at_a_frame_after_it_read_created_from_the_first_update_after_that_on_macos_one_nswindow) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(opens_the_window_from_the_update, &child);
    check_child(&child);
}

// Each item calls one of the setters.
static bool set_one(void *, uint32_t index) {
    switch (index % 6) {
    case 0: platform_api->set_window_title("cog"); break;
    case 1: platform_api->set_window_size((cog_size){640, 480}); break;
    case 2: platform_api->set_window_min_size((cog_size){320, 240}); break;
    case 3: platform_api->set_window_resizable(false); break;
    case 4: platform_api->set_window_fullscreen(false); break;
    default: platform_api->set_window_orientation(COG_ORIENTATION_ANY); break;
    }
    return true;
}

static void set_from_several_threads(void) {
    cog_job job = core_api->job_run(set_one, nullptr, 48, COG_JOB_HIGH);
    platform_api->set_window_title("cog");
    core_api->job_wait(job);
    core_api->job_release(job);
}

static void update_setting_from_several_threads(void *) {
    update_opening(set_from_several_threads);
}

TEST_CHILD(opens_one_window_for_setters_on_several_threads) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_setting_from_several_threads, nullptr);
    run();
    CHECK_EQ_UINT(first_reading_known(), first_created);
#if TARGET_OS_OSX
    CHECK_EQ_UINT(1, windows_when_applied);
    CHECK_EQ_UINT(1, windows_at_end);
#endif
}

TEST(setters_called_from_several_threads_before_one_frame_open_the_window_read_created_from_the_first_update_after_on_macos_one_nswindow) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(opens_one_window_for_setters_on_several_threads, &child);
    check_child(&child);
}

// Renders with the window open, on the fake surface's target, reading the display's refresh rate on the main thread.
// On Linux the display is RandR's, read from X11 under Wayland too, whose rate is 0 where the display's mode gives none,
// as Xvfb's (api.md, Window; architecture.md, Display), and x11_tests.c checks it is the rate xrandr computes. The
// window, with text input off, has no on-screen keyboard over it, on a desktop with none or a phone alike.
static uint64_t renders;
static double refresh_rate;
static cog_rect keyboard_area;

static void render_reading_the_refresh_rate(void *, cog_gfx_texture) {
    refresh_rate = platform_api->get_display_refresh_rate();
    __atomic_fetch_add(&renders, 1, __ATOMIC_RELEASE);
}

static void update_until_rendered(void *) {
    updates++;
    if (updates == 1) platform_api->set_window_title("cog");
    if (__atomic_load_n(&renders, __ATOMIC_ACQUIRE)) {
        keyboard_area = text_input_api->get_keyboard_area();
        platform_api->quit();
    }
}

TEST_CHILD(renders_reading_the_refresh_rate) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_until_rendered, nullptr);
    platform_api->on_render(render_reading_the_refresh_rate, nullptr);
    run();
#if defined(__linux__) && !defined(__ANDROID__)
    CHECK(refresh_rate >= 0);
#else
    CHECK(refresh_rate > 0);
#endif
    CHECK_EQ_FLOAT(0, keyboard_area.x, 0);
    CHECK_EQ_FLOAT(0, keyboard_area.y, 0);
    CHECK_EQ_FLOAT(0, keyboard_area.w, 0);
    CHECK_EQ_FLOAT(0, keyboard_area.h, 0);
}

TEST(with_the_window_open_frames_render_and_read_the_displays_refresh_rate_and_no_keyboard_area) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(renders_reading_the_refresh_rate, &child);
    check_child(&child);
}

// A rectangle cut to the window, as each system's on-screen keyboard's area is: its edges rounded to whole pixels.

static void check_rect(cog_rect expected, cog_rect rect) {
    CHECK_EQ_FLOAT(expected.x, rect.x, 0);
    CHECK_EQ_FLOAT(expected.y, rect.y, 0);
    CHECK_EQ_FLOAT(expected.w, rect.w, 0);
    CHECK_EQ_FLOAT(expected.h, rect.h, 0);
}

TEST(a_rectangle_cut_to_the_window_keeps_what_lies_inside_it_in_whole_pixels) {
    // An iPhone 17's keyboard, 336 points high at scale 3, across its portrait window.
    check_rect((cog_rect){0, 2622 - 1008, 1206, 1008},
               cog_window_cut_rect((cog_size){1206, 2622}, (cog_rect){0, (874 - 336) * 3, 402 * 3, 336 * 3}));
    // 216 points at 2.608 are 563.328 pixels, from 1356.672 to the bottom.
    check_rect((cog_rect){0, 1920 - 563, 1080, 563},
               cog_window_cut_rect((cog_size){1080, 1920}, (cog_rect){0, 1356.672f, 1079.712f, 563.328f}));
    // Wider than the window and reaching past its bottom, as a keyboard across the screen is in Split View.
    check_rect((cog_rect){0, 300, 640, 180},
               cog_window_cut_rect((cog_size){640, 480}, (cog_rect){-200, 300, 1200, 400}));
}

TEST(a_rectangle_cut_to_the_window_is_empty_where_none_of_it_lies_inside) {
    check_rect((cog_rect){}, cog_window_cut_rect((cog_size){640, 480}, (cog_rect){0, 480, 640, 200}));
    check_rect((cog_rect){}, cog_window_cut_rect((cog_size){640, 480}, (cog_rect){-300, 0, 300, 480}));
    check_rect((cog_rect){}, cog_window_cut_rect((cog_size){640, 480}, (cog_rect){100, 100, 0, 0}));
}

TEST_CHILD(fails_to_make_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_window_failure = "forced by a test";
    platform_api->set_window_title("cog");
    run();
}

TEST(a_window_that_cannot_be_made_logs_why_and_exits_with_1) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(fails_to_make_the_window, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: forced by a test\n"));
}

// A close request and ⌘Q, through AppKit, and the window's properties as the NSWindow shows them: macOS's own
// translation, which Windows' tests check in win32_tests.c and win32_window_tests.c and X11's in x11_tests.c.

#if TARGET_OS_OSX

// Asks the main thread, once the window is open, to end the run as the user would.
static void close_window(void *) {
    cog_macos_close_window();
}

static void terminate(void *) {
    cog_macos_terminate();
}

static void (*end_the_run)(void *);

static void update_ending_the_run(void *) {
    updates++;
    if (updates == 1) platform_api->set_window_title("cog");
    if (platform_api->is_window_created() && first_created == UINT64_MAX) {
        first_created = updates - 1;
        platform_loop_queue(end_the_run, nullptr, 0);
    }
}

static void run_until_ended_by(void (*end)(void *)) {
    end_the_run = end;
    platform_api->on_update(update_ending_the_run, nullptr);
    run();
    CHECK(first_created != UINT64_MAX);
}

TEST_CHILD(ends_on_a_close_request) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_until_ended_by(close_window);
}

TEST(a_close_request_ends_cog_run) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(ends_on_a_close_request, &child);
    check_child(&child);
}

TEST_CHILD(ends_on_terminate) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_until_ended_by(terminate);
}

TEST(terminate_ends_cog_run) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(ends_on_terminate, &child);
    check_child(&child);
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
    platform_loop_queue(read_into, &info, sizeof info);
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

// The size each update read, by its number, kept for every update however many run, and the setters' update, which
// reads it again after them.
static cog_size *sizes_read;
static uint64_t setters_at = UINT64_MAX;
static cog_size size_after_setting;

// The first update after the window opened: the setters' update.
static bool first_open_update(void) {
    if (!platform_api->is_window_created() || first_created != UINT64_MAX) return false;
    first_created = setters_at = updates - 1;
    return true;
}

// Counts the update and keeps the size it read.
static void record_update(void) {
    updates++;
    sizes_read = core_api->realloc(sizes_read, updates * sizeof *sizes_read);
    sizes_read[updates - 1] = platform_api->get_window_size();
}

// Reads the NSWindow two updates after the first to read the change, and then quits.
static void read_window_and_quit(void *) {
    cog_macos_read_window(&shown);
    platform_api->quit();
}

static void read_once_read_back(void) {
    uint64_t first = first_reading_known();
    if (first != UINT64_MAX && updates - 1 == first + 2) platform_loop_queue(read_window_and_quit, nullptr, 0);
}

static bool not_resizable(void) {
    cog_macos_window_info info;
    cog_macos_read_window(&info);
    return !info.resizable;
}

static void update_setting_the_properties(void *) {
    record_update();
    if (updates == 1) {
        platform_api->set_window_size((cog_size){800, 600});
        platform_api->set_window_title("opened");
    }
    if (first_open_update()) {
        watch_then(not_resizable);
        platform_api->set_window_title("cog properties");
        platform_api->set_window_size((cog_size){500, 400});
        platform_api->set_window_size((cog_size){640, 480});
        platform_api->set_window_min_size((cog_size){320, 240});
        // Last, so that once the watch sees it, every setter's change has been applied.
        platform_api->set_window_resizable(false);
        size_after_setting = platform_api->get_window_size();
    }
    read_once_read_back();
}

TEST_CHILD(applies_the_properties_at_a_frame_after_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_setting_the_properties, nullptr);
    run();
    uint64_t first = first_reading_known();
    CHECK(first > setters_at && first + 2 < updates);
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
    // A game's window is an ordinary one, unlike a test run's.
    CHECK(!shown.above_normal);
    CHECK(!shown.on_every_space);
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
    record_update();
    if (updates == 1) platform_api->set_window_title("cog minimum size");
    if (first_open_update()) {
        watch_then(raised);
        platform_api->set_window_min_size((cog_size){700, 500});
        platform_api->set_window_size((cog_size){400, 300});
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
        platform_api->set_window_min_size((cog_size){900, 640});
    } else {
        read_once_read_back();
    }
}

TEST_CHILD(bounds_the_content_by_the_minimum_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_bounding_the_size, nullptr);
    run();
    uint64_t first = first_reading_known();
    CHECK(raised_first <= setters_at && first > setters_at && first + 2 < updates);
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

#endif

#if defined(_WIN32) || TARGET_OS_OSX || (defined(__linux__) && !defined(__ANDROID__))

// The window as a desktop's loop ends: off the screen before any plugin's shutdown, which may wait.

static bool has_window_on_screen(void) {
#if defined(_WIN32)
    return IsWindowVisible(cog_windows_window());
#elif TARGET_OS_OSX
    return cog_macos_window_count() > 0;
#else
    if (!cog_x11_connection()) return cog_wayland_toplevel();
    XWindowAttributes attributes;
    return cog_xlib.XGetWindowAttributes(cog_x11_connection(), cog_x11_window(), &attributes) &&
           attributes.map_state != IsUnmapped;
#endif
}

static bool was_on_screen_in_body, was_on_screen_at_shutdown;

static int body_noting_the_screen(void *) {
    platform_api->test_step();
    was_on_screen_in_body = has_window_on_screen();
    return 0;
}

static void note_the_screen(void *) {
    was_on_screen_at_shutdown = has_window_on_screen();
}

TEST_CHILD(hides_the_window_as_it_ends) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_once_open;
    cog_hooks.present = present_nothing;
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.shutdown = note_the_screen}, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_noting_the_screen, nullptr));
    CHECK(was_on_screen_in_body);
    CHECK(!was_on_screen_at_shutdown);
}

TEST(on_desktop_the_window_is_off_the_screen_before_any_plugin_s_shutdown) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(hides_the_window_as_it_ends, &child);
    check_child(&child);
}

#endif
