// The cursor: the changes its setters record, which ask for no window, also under cog_run, the shape read as last set,
// a focus loss asking the lock off, and the lock held read from the snapshot; on macOS, the shape the window shows from
// the step after the update set it, the shape set before the window opened, and, on CI's disposable runner alone,
// hiding and the lock, which move the real cursor (api.md, Window; architecture.md, Window: Cursor). Each test that
// opens a window runs in a child, on a fake surface, so no GPU device is made.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>


// A system's open and apply, which keep the changes given.
static cog_window_changes opened_with, applied_with;
static uint32_t opens, applies;

static const char *fake_open(const cog_window_changes *changes) {
    opens++;
    opened_with = *changes;
    return nullptr;
}

static void fake_apply(const cog_window_changes *changes) {
    applies++;
    applied_with = *changes;
}

static void begin_frame(void) {
    cog_window_begin_frame(fake_open, fake_apply);
}

// A child that runs no cog_run, so writes nothing unless a check fails.
static void check_quiet_child(struct test_child *child) {
    CHECK_EQ_STR("", child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

// The cursor's changes, shared by every system.

TEST_CHILD(records_the_cursor_without_opening) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_cursor(COG_CURSOR_TEXT);
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->set_cursor_visible(false);
    platform_api->set_cursor_locked(true);
    begin_frame();
    CHECK_EQ_UINT(0, opens);
    platform_api->set_window_title("cog");
    begin_frame();
    CHECK_EQ_UINT(1, opens);
    CHECK(opened_with.cursor_set);
    CHECK_EQ_INT(COG_CURSOR_HAND, opened_with.cursor);
    CHECK(opened_with.cursor_visible_set && !opened_with.cursor_visible);
    CHECK(opened_with.cursor_locked_set && opened_with.cursor_locked);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
    platform_api->set_cursor(COG_CURSOR_WAIT);
    begin_frame();
    CHECK_EQ_UINT(1, applies);
    CHECK(applied_with.cursor_set);
    CHECK_EQ_INT(COG_CURSOR_WAIT, applied_with.cursor);
    CHECK(!applied_with.title && !applied_with.cursor_visible_set && !applied_with.cursor_locked_set);
}

TEST(cursor_setters_open_no_window_and_the_window_opens_with_their_last_values_then_takes_only_later_ones) {
    struct test_child child;
    SPAWN(records_the_cursor_without_opening, &child);
    check_quiet_child(&child);
}

TEST_CHILD(gives_the_shape_last_set) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(COG_CURSOR_ARROW, platform_api->get_cursor());
    platform_api->set_cursor(COG_CURSOR_MOVE);
    CHECK_EQ_INT(COG_CURSOR_MOVE, platform_api->get_cursor());
    platform_api->set_window_title("cog");
    begin_frame();
    CHECK_EQ_INT(COG_CURSOR_MOVE, platform_api->get_cursor());
    platform_api->set_cursor(COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST);
    CHECK_EQ_INT(COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST, platform_api->get_cursor());
    platform_api->set_cursor((cog_cursor)(COG_CURSOR_MOVE + 1));
    CHECK_EQ_INT(COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST, platform_api->get_cursor());
}

TEST(the_cursor_read_is_the_arrow_until_set_then_the_shape_last_set_at_once_kept_past_the_window_taking_it) {
    struct test_child child;
    SPAWN(gives_the_shape_last_set, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "platform_api->set_cursor: cursor 11 is not a cog_cursor\n"));
}

TEST_CHILD(refuses_a_cursor_out_of_range) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_window_title("cog");
    begin_frame();
    platform_api->set_cursor((cog_cursor)(COG_CURSOR_MOVE + 1));
    CHECK_EQ_STR("platform_api->set_cursor: cursor 11 is not a cog_cursor", core_api->get_last_error());
    platform_api->set_cursor((cog_cursor)-1);
    begin_frame();
    CHECK_EQ_UINT(0, applies);
}

TEST(a_cursor_out_of_range_changes_nothing_and_sets_the_last_error) {
    struct test_child child;
    SPAWN(refuses_a_cursor_out_of_range, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "platform_api->set_cursor: cursor 11 is not a cog_cursor\n"));
    CHECK(strstr(child.output, "platform_api->set_cursor: cursor -1 is not a cog_cursor\n"));
}

static void report_focus(bool focused) {
    cog_window_report(&(cog_window_state){.size = {1280, 720}, .focused = focused, .scale = 1});
}

TEST_CHILD(asks_the_lock_off_on_a_focus_loss) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_window_title("cog");
    begin_frame();
    report_focus(true);
    // A lock asked before the loss is let go.
    platform_api->set_cursor_locked(true);
    report_focus(false);
    begin_frame();
    CHECK_EQ_UINT(1, applies);
    CHECK(applied_with.cursor_locked_set && !applied_with.cursor_locked);
    // One asked after it is kept.
    report_focus(true);
    report_focus(false);
    platform_api->set_cursor_locked(true);
    begin_frame();
    CHECK_EQ_UINT(2, applies);
    CHECK(applied_with.cursor_locked_set && applied_with.cursor_locked);
    // Gaining focus asks nothing.
    report_focus(true);
    begin_frame();
    CHECK_EQ_UINT(2, applies);
}

TEST(a_focus_loss_reported_asks_the_lock_off_overriding_a_lock_asked_before_it_but_not_one_asked_after) {
    struct test_child child;
    SPAWN(asks_the_lock_off_on_a_focus_loss, &child);
    check_quiet_child(&child);
}

TEST_CHILD(reads_the_lock_held_from_the_snapshot) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(!platform_api->is_cursor_locked());
    cog_window_report_cursor_locked(true);
    CHECK(!platform_api->is_cursor_locked());
    cog_window_snapshot();
    CHECK(platform_api->is_cursor_locked());
    cog_window_report_cursor_locked(false);
    cog_window_snapshot();
    CHECK(!platform_api->is_cursor_locked());
}

TEST(cog_is_cursor_locked_reads_the_lock_the_system_reported_held_as_of_the_last_snapshot) {
    struct test_child child;
    SPAWN(reads_the_lock_held_from_the_snapshot, &child);
    check_quiet_child(&child);
}

// A fake surface, so engine tests make no GPU device.

static cog_gfx_texture acquire_once_open(void) {
    return (cog_gfx_texture){cog_window_is_open() ? 1 : 0};
}

static void present_nothing(void) {}

static void use_fake_surface(void) {
    cog_hooks.acquire = acquire_once_open;
    cog_hooks.present = present_nothing;
}

// Under cog_run, the cursor's setters called from an update leave the game windowless; on macOS, with no
// NSApplication made.

static bool created_while_windowless;

static void update_setting_the_cursor(void *) {
    updates++;
    created_while_windowless |= platform_api->is_window_created();
    if (updates == 1) {
        platform_api->set_cursor(COG_CURSOR_HAND);
        platform_api->set_cursor_visible(false);
        platform_api->set_cursor_locked(true);
    }
    if (updates == 5) platform_api->quit();
}

TEST_CHILD(runs_windowless_after_the_cursor_setters) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_setting_the_cursor, nullptr);
    use_fake_surface();
    cog_run();
    CHECK(!created_while_windowless);
#if TARGET_OS_OSX
    CHECK(!cog_macos_has_application());
#endif
}

TEST(cursor_setters_called_from_an_update_open_no_window_and_on_macos_make_no_application) {
    SKIP_QUITTING_ON_IOS();
    struct test_child child;
    SPAWN(runs_windowless_after_the_cursor_setters, &child);
    check_child(&child);
}

// The shape the window shows, hiding and the lock, as AppKit's NSCursor and the real cursor read them: macOS's own
// translation, which Windows' tests check in win32_window_tests.c and X11's in x11_tests.c.

#if TARGET_OS_OSX

// Runs body in a window of the default size on the fake surface, checking it returned 0.
#define RUN_WINDOWED(body)                                                                                             \
    do {                                                                                                               \
        use_fake_surface();                                                                                            \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, (body), nullptr));                                          \
    } while (0)

// The shape: the arrow by default, and each shape the update sets shown from the step after it, each but the arrow a
// cursor other than the arrow.

static cog_cursor wanted; // the shape the next update sets
static bool set_in_update;

static void update_setting_the_shape(void *) {
    if (!set_in_update) return;
    set_in_update = false;
    platform_api->set_cursor(wanted);
}

static cog_macos_cursor_info read_cursor(void) {
    cog_macos_cursor_info info;
    cog_macos_read_cursor(&info);
    return info;
}

static cog_macos_cursor_info at_start, set_but_unapplied[COG_CURSOR_MOVE + 1], shown[COG_CURSOR_MOVE + 1];

static int body_setting_each_shape(void *) {
    platform_api->test_step();
    at_start = read_cursor();
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        wanted = shape;
        set_in_update = true;
        platform_api->test_step();
        set_but_unapplied[shape] = read_cursor();
        platform_api->test_step();
        shown[shape] = read_cursor();
    }
    return 0;
}

TEST_CHILD(shows_each_shape_set_from_the_update) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_setting_the_shape, nullptr);
    RUN_WINDOWED(body_setting_each_shape);
    CHECK_EQ_INT(COG_CURSOR_ARROW, at_start.shape);
    CHECK(at_start.visible && !at_start.locked);
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        CHECK_EQ_INT(shape ? shape - 1 : COG_CURSOR_ARROW, set_but_unapplied[shape].shape);
        CHECK_EQ_INT(shape, shown[shape].shape);
        CHECK_EQ_INT(shape == COG_CURSOR_ARROW, shown[shape].arrow);
        CHECK(shown[shape].visible);
    }
}

TEST(the_cursor_is_the_arrow_until_set_and_each_shape_the_update_sets_shows_from_the_step_after) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(shows_each_shape_set_from_the_update, &child);
    check_child(&child);
}

// A shape set before the window opens shows as it opens.

static cog_macos_cursor_info as_opened;

static int body_reading_the_cursor(void *) {
    as_opened = read_cursor();
    return 0;
}

TEST_CHILD(shows_the_shape_set_before_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_cursor(COG_CURSOR_CROSSHAIR);
    RUN_WINDOWED(body_reading_the_cursor);
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, as_opened.shape);
    CHECK(as_opened.visible);
}

TEST(a_shape_set_before_the_window_opens_shows_as_it_opens) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(shows_the_shape_set_before_the_window, &child);
    check_child(&child);
}

// Hiding and the lock move the real cursor, so they run on CI's disposable runner alone.

#define SKIP_OFF_CI()                                                                                                  \
    do {                                                                                                               \
        const char *actions = getenv("GITHUB_ACTIONS");                                                                \
        if (!actions || strcmp(actions, "true") != 0)                                                                  \
            SKIP("it hides or moves the user's cursor, so it runs on GitHub Actions' disposable runner alone");       \
        SKIP_WITHOUT_WINDOW_SERVER();                                                                                  \
    } while (0)

// Hiding: the cursor over the window turns invisible, keeping the shape set meanwhile for when it shows again.

static cog_macos_cursor_info hidden_at_open, shown_again, hidden_with_a_new_shape, shown_with_it;

static int body_hiding_and_showing(void *) {
    hidden_at_open = read_cursor();
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    shown_again = read_cursor();
    platform_api->set_cursor_visible(false);
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->test_step();
    hidden_with_a_new_shape = read_cursor();
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    shown_with_it = read_cursor();
    return 0;
}

TEST_CHILD(hides_and_shows_the_cursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->set_cursor(COG_CURSOR_TEXT);
    platform_api->set_cursor_visible(false);
    RUN_WINDOWED(body_hiding_and_showing);
    CHECK(!hidden_at_open.visible);
    CHECK_EQ_INT(COG_CURSOR_TEXT, hidden_at_open.shape);
    CHECK(shown_again.visible);
    CHECK_EQ_INT(COG_CURSOR_TEXT, shown_again.shape);
    CHECK(!hidden_with_a_new_shape.visible);
    CHECK_EQ_INT(COG_CURSOR_HAND, hidden_with_a_new_shape.shape);
    CHECK(shown_with_it.visible);
    CHECK_EQ_INT(COG_CURSOR_HAND, shown_with_it.shape);
    CHECK(!hidden_at_open.locked && !shown_with_it.locked);
}

TEST(hiding_turns_the_cursor_over_the_window_invisible_and_a_shape_set_while_hidden_shows_when_visible_again) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(hides_and_shows_the_cursor, &child);
    check_child(&child);
}

// The lock: asked from an update, held from the next, the cursor hidden at the content's centre; an injected focus
// loss lets it go, and it reads unlocked until the game locks again.

static bool lock_in_update;
static bool locked_in_update; // as the last update read it

static void update_locking(void *) {
    locked_in_update = platform_api->is_cursor_locked();
    if (!lock_in_update) return;
    lock_in_update = false;
    platform_api->set_cursor_locked(true);
}

// What the body read after each step: the cursor, and whether that step's update read it locked.
typedef struct after_step {
    cog_macos_cursor_info cursor;
    bool read_locked;
} after_step;

static after_step asked, held, released, later;

static after_step step_and_read(void) {
    platform_api->test_step();
    return (after_step){read_cursor(), locked_in_update};
}

static int body_locking(void *) {
    // A lock holds only while the window has focus, which CI's runner never gives it.
    if (!cog_window_reported()->focused) platform_api->test_window_focus(true);
    lock_in_update = true;
    asked = step_and_read();
    held = step_and_read();
    platform_api->test_window_focus(false);
    released = step_and_read();
    platform_api->test_window_focus(true);
    later = step_and_read();
    return 0;
}

TEST_CHILD(locks_and_releases_on_a_focus_loss) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_locking, nullptr);
    RUN_WINDOWED(body_locking);
    CHECK(!asked.read_locked && !asked.cursor.locked);
    CHECK(held.read_locked && held.cursor.locked);
    CHECK(!held.cursor.visible);
    CHECK(fabs(held.cursor.x) <= 1 && fabs(held.cursor.y) <= 1);
    CHECK(!released.read_locked && !released.cursor.locked);
    CHECK(released.cursor.visible);
    CHECK(!later.read_locked && !later.cursor.locked);
}

TEST(a_lock_asked_from_an_update_holds_the_hidden_cursor_at_the_centre_and_an_injected_focus_loss_lets_it_go) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(locks_and_releases_on_a_focus_loss, &child);
    check_child(&child);
}

#endif
