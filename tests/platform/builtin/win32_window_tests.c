// Windows' window past its opening: fullscreen, borderless over the monitor and back; the minimum size answered at
// WM_GETMINMAXINFO; resizability as the sizing border and the maximise box; the cursor's shapes, hiding and the lock
// held by ClipCursor at the client area's centre; and the display getters reading the monitor holding the window, or
// the primary one without a window (api.md, Window; architecture.md, Window: Cursor and Display). cog_test_run runs
// once per process, so each test runs its body in a child, on a fake surface, so no GPU device is made. The cursor's
// system calls are a fake's but where CI's disposable runner moves the pointer with SendInput, takes the foreground and
// reads the cursor Windows shows and its clip.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)

#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "win32_real_input.h"

// The resizes heard, each as "resize WxH ", written on the update's thread, read by the body once its step has
// waited for the update.
static char resizes_heard[256];

static void hear_resize(void *, cog_size size) {
    size_t length = strlen(resizes_heard);
    snprintf(resizes_heard + length, sizeof resizes_heard - length, "resize %dx%d ", (int)size.w, (int)size.h);
}

// What the last update read.
static struct {
    cog_size size;
    bool fullscreen;
    bool cursor_locked;
    cog_display_state display;
} read_in_update;

// The cursor lock the next update asks, if any.
static bool lock_in_update;

static void update_reading(void *) {
    read_in_update.size = platform_api->get_window_size();
    read_in_update.fullscreen = platform_api->is_window_fullscreen();
    read_in_update.cursor_locked = platform_api->is_cursor_locked();
    read_in_update.display = (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
    if (!lock_in_update) return;
    lock_in_update = false;
    platform_api->set_cursor_locked(true);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// The calls ClipCursor and SetCursor would have had: the last clip, empty when let go, and the clips and cursors set.
static RECT last_clip;
static uint32_t clips, cursors_set;
static void *last_cursor_set;

static void clip_cursor_fake(const void *rect) {
    clips++;
    last_clip = rect ? *(const RECT *)rect : (RECT){};
}

static void set_cursor_fake(void *cursor) {
    cursors_set++;
    last_cursor_set = cursor;
}

// A fake surface, the cursor's system calls a fake's, and the update reading the window.
static void use_fakes(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_windows_clip_cursor = clip_cursor_fake;
    cog_windows_set_cursor = set_cursor_fake;
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
}

static int run_windowed(cog_test_fn body) {
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

static HWND cog_window(void) {
    return (HWND)cog_windows_window();
}

static cog_size client_area(void) {
    RECT client;
    GetClientRect(cog_window(), &client);
    return (cog_size){client.right, client.bottom};
}

// Gives the window's frame the size for a client area of w by h at its style and DPI, as a user's resize would.
static void resize_client_area(int32_t w, int32_t h) {
    RECT frame = {0, 0, w, h};
    AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongPtrW(cog_window(), GWL_STYLE), FALSE,
                             (DWORD)GetWindowLongPtrW(cog_window(), GWL_EXSTYLE), GetDpiForWindow(cog_window()));
    SetWindowPos(cog_window(), nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static LONG_PTR style(void) {
    return GetWindowLongPtrW(cog_window(), GWL_STYLE);
}

static RECT frame(void) {
    RECT rect;
    GetWindowRect(cog_window(), &rect);
    return rect;
}

static MONITORINFOEXW window_monitor(void) {
    MONITORINFOEXW info = {};
    info.cbSize = sizeof info;
    GetMonitorInfoW(MonitorFromWindow(cog_window(), MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&info);
    return info;
}

#define CHECK_SIZE(w_expected, h_expected, size)                                                                       \
    do {                                                                                                               \
        cog_size checked = (size);                                                                                     \
        CHECK_EQ_INT(w_expected, checked.w);                                                                           \
        CHECK_EQ_INT(h_expected, checked.h);                                                                           \
    } while (0)

#define CHECK_RECT(expected, rect)                                                                                     \
    do {                                                                                                               \
        RECT expected_ = (expected), checked_ = (rect);                                                                \
        CHECK_EQ_INT(expected_.left, checked_.left);                                                                   \
        CHECK_EQ_INT(expected_.top, checked_.top);                                                                     \
        CHECK_EQ_INT(expected_.right, checked_.right);                                                                 \
        CHECK_EQ_INT(expected_.bottom, checked_.bottom);                                                               \
    } while (0)

// Fullscreen: borderless over the monitor with one resize, and back to the frame it had with another; a size set in
// fullscreen applies as it leaves.

static RECT frame_before, frame_fullscreen, frame_after, monitor_rect;
static LONG_PTR style_before, style_fullscreen, style_after;
static bool fullscreen_read, windowed_read, fullscreen_still_read;
static char resizes_entering[64], resizes_leaving[128];
static cog_size size_in_fullscreen, size_left_with;

static int body_going_fullscreen(void *) {
    platform_api->test_step();
    frame_before = frame();
    style_before = style();
    platform_api->set_window_fullscreen(true);
    platform_api->test_step();
    frame_fullscreen = frame();
    style_fullscreen = style();
    monitor_rect = window_monitor().rcMonitor;
    fullscreen_read = read_in_update.fullscreen;
    snprintf(resizes_entering, sizeof resizes_entering, "%s", resizes_heard);
    platform_api->set_window_fullscreen(false);
    platform_api->test_step();
    frame_after = frame();
    style_after = style();
    windowed_read = !read_in_update.fullscreen;
    // A size set in fullscreen waits for the window to leave it.
    platform_api->set_window_fullscreen(true);
    platform_api->test_step();
    platform_api->set_window_size((cog_size){400, 300});
    platform_api->test_step();
    size_in_fullscreen = read_in_update.size;
    fullscreen_still_read = read_in_update.fullscreen;
    platform_api->set_window_fullscreen(false);
    platform_api->test_step();
    size_left_with = client_area();
    snprintf(resizes_leaving, sizeof resizes_leaving, "%s", resizes_heard);
    return 0;
}

TEST_CHILD(win32_goes_fullscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_going_fullscreen));
    CHECK(fullscreen_read);
    CHECK_RECT(monitor_rect, frame_fullscreen);
    CHECK(!(style_fullscreen & (WS_CAPTION | WS_THICKFRAME)));
    CHECK(style_fullscreen & WS_VISIBLE);
    int32_t w = monitor_rect.right - monitor_rect.left, h = monitor_rect.bottom - monitor_rect.top;
    char expected[128];
    snprintf(expected, sizeof expected, "resize %dx%d ", (int)w, (int)h);
    CHECK_EQ_STR(expected, resizes_entering);
    CHECK(windowed_read);
    CHECK_RECT(frame_before, frame_after);
    CHECK_EQ_INT(style_before, style_after);
    CHECK(fullscreen_still_read);
    CHECK_SIZE(w, h, size_in_fullscreen);
    CHECK_SIZE(400, 300, size_left_with);
    snprintf(expected, sizeof expected, "resize %dx%d resize 320x240 resize %dx%d resize 400x300 ", (int)w, (int)h,
             (int)w, (int)h);
    CHECK_EQ_STR(expected, resizes_leaving);
}

TEST(fullscreen_makes_the_window_borderless_over_its_monitor_with_one_resize_and_leaving_restores_its_frame) {
    struct test_child child;
    SPAWN(win32_goes_fullscreen, &child);
    check_child(&child);
}

// The minimum size: a window below a new minimum grows to it, a smaller size set is raised to it, and a SetWindowPos
// below it leaves the client area at it, as Windows asks WM_GETMINMAXINFO.

static cog_size grown, raised, kept_by_windows, above;

static int body_bounding_the_size(void *) {
    platform_api->test_step();
    platform_api->set_window_min_size((cog_size){400, 300});
    platform_api->test_step();
    grown = client_area();
    platform_api->set_window_size((cog_size){200, 100});
    platform_api->test_step();
    raised = client_area();
    resize_client_area(250, 150);
    platform_api->test_step();
    kept_by_windows = client_area();
    resize_client_area(500, 350);
    platform_api->test_step();
    above = read_in_update.size;
    return 0;
}

TEST_CHILD(win32_bounds_the_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_bounding_the_size));
    CHECK_SIZE(400, 300, grown);
    CHECK_SIZE(400, 300, raised);
    CHECK_SIZE(400, 300, kept_by_windows);
    CHECK_SIZE(500, 350, above);
    CHECK_EQ_STR("resize 400x300 resize 500x350 ", resizes_heard);
}

TEST(a_window_below_a_new_minimum_grows_to_it_and_neither_a_size_set_nor_setwindowpos_takes_it_below) {
    struct test_child child;
    SPAWN(win32_bounds_the_size, &child);
    check_child(&child);
}

// Resizability: the sizing border and the maximise box go and come back, the client area keeping its size.

static LONG_PTR style_resizable_at_open, style_fixed, style_resizable_again;
static cog_size client_fixed;

static int body_toggling_resizability(void *) {
    platform_api->test_step();
    style_resizable_at_open = style();
    platform_api->set_window_resizable(false);
    platform_api->test_step();
    style_fixed = style();
    client_fixed = client_area();
    platform_api->set_window_resizable(true);
    platform_api->test_step();
    style_resizable_again = style();
    return 0;
}

TEST_CHILD(win32_toggles_resizability) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_toggling_resizability));
    LONG_PTR sizing = WS_THICKFRAME | WS_MAXIMIZEBOX;
    CHECK_EQ_INT(sizing, style_resizable_at_open & sizing);
    CHECK_EQ_INT(0, style_fixed & sizing);
    CHECK(style_fixed & WS_CAPTION);
    CHECK_EQ_INT(sizing, style_resizable_again & sizing);
    CHECK_SIZE(320, 240, client_fixed);
    CHECK_EQ_STR("", resizes_heard);
}

TEST(resizable_false_removes_the_sizing_border_and_maximise_box_and_true_restores_them_keeping_the_client_area) {
    struct test_child child;
    SPAWN(win32_toggles_resizability, &child);
    check_child(&child);
}

TEST_CHILD(win32_opens_fixed) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_window_resizable(false);
    CHECK_EQ_INT(0, run_windowed(body_toggling_resizability));
    CHECK_EQ_INT(0, style_resizable_at_open & (WS_THICKFRAME | WS_MAXIMIZEBOX));
    CHECK_SIZE(320, 240, client_fixed);
}

TEST(a_window_set_not_resizable_before_it_opens_opens_without_the_sizing_border_at_its_size) {
    struct test_child child;
    SPAWN(win32_opens_fixed, &child);
    check_child(&child);
}

// The cursor's shapes: the system's IDC_ cursor for each, the arrow until set, a shape set before the window opens
// shown as it opens, and none while hidden, the shape kept for when it shows again.

static LPCWSTR const system_cursors[COG_CURSOR_MOVE + 1] = {IDC_ARROW,    IDC_IBEAM,    IDC_HAND,   IDC_CROSS,
                                                            IDC_SIZEWE,   IDC_SIZENS,   IDC_NO,     IDC_WAIT,
                                                            IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEALL};

static cog_windows_cursor_info read_cursor(void) {
    cog_windows_cursor_info info;
    cog_windows_read_cursor(&info);
    return info;
}

static cog_windows_cursor_info as_opened, shapes_shown[COG_CURSOR_MOVE + 1], hidden, hidden_with_a_new_shape,
    shown_again;

static int body_setting_each_shape(void *) {
    as_opened = read_cursor();
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        platform_api->test_step();
        shapes_shown[shape] = read_cursor();
    }
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    hidden = read_cursor();
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->test_step();
    hidden_with_a_new_shape = read_cursor();
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    shown_again = read_cursor();
    return 0;
}

TEST_CHILD(win32_shows_each_shape) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    platform_api->set_cursor(COG_CURSOR_CROSSHAIR);
    CHECK_EQ_INT(0, run_windowed(body_setting_each_shape));
    CHECK_EQ_INT(COG_CURSOR_CROSSHAIR, as_opened.shape);
    CHECK_EQ_PTR(LoadCursorW(nullptr, IDC_CROSS), as_opened.shown);
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        CHECK_EQ_INT(shape, shapes_shown[shape].shape);
        CHECK_EQ_PTR(LoadCursorW(nullptr, system_cursors[shape]), shapes_shown[shape].shown);
    }
    CHECK_EQ_PTR(nullptr, hidden.shown);
    CHECK_EQ_INT(COG_CURSOR_MOVE, hidden.shape);
    CHECK_EQ_PTR(nullptr, hidden_with_a_new_shape.shown);
    CHECK_EQ_INT(COG_CURSOR_HAND, hidden_with_a_new_shape.shape);
    CHECK_EQ_PTR(LoadCursorW(nullptr, IDC_HAND), shown_again.shown);
    CHECK(!shown_again.locked);
    CHECK_EQ_UINT(0, clips);
}

TEST(each_shape_is_its_system_cursor_one_set_before_the_window_shows_as_it_opens_and_hiding_shows_none_keeping_it) {
    struct test_child child;
    SPAWN(win32_shows_each_shape, &child);
    check_child(&child);
}

// Under cog_run, the cursor's setters called from an update leave the game windowless.

static bool window_while_windowless;

static void update_setting_the_cursor(void *) {
    updates++;
    window_while_windowless |= platform_api->is_window_created() || cog_windows_window();
    if (updates == 1) {
        platform_api->set_cursor(COG_CURSOR_HAND);
        platform_api->set_cursor_visible(false);
        platform_api->set_cursor_locked(true);
    }
    if (updates == 5) platform_api->quit();
}

TEST_CHILD(win32_runs_windowless_after_the_cursor_setters) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_clip_cursor = clip_cursor_fake;
    cog_windows_set_cursor = set_cursor_fake;
    platform_api->on_update(update_setting_the_cursor, nullptr);
    cog_run();
    CHECK(!window_while_windowless);
    CHECK_EQ_UINT(0, clips);
}

TEST(cursor_setters_called_from_an_update_under_cog_run_make_no_window) {
    struct test_child child;
    SPAWN(win32_runs_windowless_after_the_cursor_setters, &child);
    check_child(&child);
}

// WM_SETCURSOR sets the cursor over the client area alone, and leaves the frame's to Windows.

static uint32_t set_over_client, set_over_caption;
static void *cursor_over_client;

static int body_answering_wm_setcursor(void *) {
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    uint32_t before = cursors_set;
    LRESULT answered =
        SendMessageW(cog_window(), WM_SETCURSOR, (WPARAM)cog_window(), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    set_over_client = answered ? cursors_set - before : 0;
    cursor_over_client = last_cursor_set;
    before = cursors_set;
    SendMessageW(cog_window(), WM_SETCURSOR, (WPARAM)cog_window(), MAKELPARAM(HTCAPTION, WM_MOUSEMOVE));
    set_over_caption = cursors_set - before;
    return 0;
}

TEST_CHILD(win32_answers_wm_setcursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_answering_wm_setcursor));
    CHECK_EQ_UINT(1, set_over_client);
    CHECK_EQ_PTR(nullptr, cursor_over_client);
    CHECK_EQ_UINT(0, set_over_caption);
}

TEST(wm_setcursor_over_the_client_area_sets_cogs_cursor_and_over_the_frame_leaves_it_to_windows) {
    struct test_child child;
    SPAWN(win32_answers_wm_setcursor, &child);
    check_child(&child);
}

// The lock: asked from an update while the window has focus, held from the next, the cursor hidden and clipped to the
// client area's centre, clipped again as the window moves and resizes; a focus loss, WM_ACTIVATE's or one injected,
// lets it go, and it reads unlocked until the game locks again.

// The one-pixel clip at the client area's centre, in screen pixels.
static RECT centre_clip(void) {
    RECT client;
    GetClientRect(cog_window(), &client);
    POINT centre = {client.right / 2, client.bottom / 2};
    ClientToScreen(cog_window(), &centre);
    return (RECT){centre.x, centre.y, centre.x + 1, centre.y + 1};
}

typedef struct after_step {
    bool read_locked;
    cog_windows_cursor_info cursor;
    RECT clip, expected;
} after_step;

static after_step step_and_read(void) {
    platform_api->test_step();
    return (after_step){read_in_update.cursor_locked, read_cursor(), last_clip, centre_clip()};
}

static after_step asked, held, moved, resized, released, later;

static void give_focus(bool focused) {
    SendMessageW(cog_window(), WM_ACTIVATE, focused ? WA_ACTIVE : WA_INACTIVE, 0);
}

static int body_locking(void *) {
    give_focus(true);
    lock_in_update = true;
    asked = step_and_read();
    held = step_and_read();
    RECT at = frame();
    SetWindowPos(cog_window(), nullptr, at.left + 40, at.top + 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    moved = step_and_read();
    resize_client_area(400, 300);
    resized = step_and_read();
    give_focus(false);
    released = step_and_read();
    give_focus(true);
    later = step_and_read();
    return 0;
}

TEST_CHILD(win32_locks_and_releases_on_a_focus_loss) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_locking));
    CHECK(!asked.read_locked && !asked.cursor.locked);
    CHECK(held.read_locked && held.cursor.locked);
    CHECK_EQ_PTR(nullptr, held.cursor.shown);
    CHECK_RECT(held.expected, held.clip);
    CHECK_RECT(moved.expected, moved.clip);
    CHECK(moved.expected.left != held.expected.left);
    CHECK_RECT(resized.expected, resized.clip);
    CHECK(resized.expected.left != moved.expected.left);
    CHECK(!released.read_locked && !released.cursor.locked);
    CHECK_RECT(((RECT){}), released.clip);
    CHECK_EQ_PTR(LoadCursorW(nullptr, IDC_ARROW), released.cursor.shown);
    CHECK(!later.read_locked && !later.cursor.locked);
}

TEST(a_lock_clips_the_hidden_cursor_to_the_centre_again_after_moves_and_resizes_and_a_focus_loss_lets_it_go) {
    struct test_child child;
    SPAWN(win32_locks_and_releases_on_a_focus_loss, &child);
    check_child(&child);
}

static after_step waiting, given, injected_loss;

static int body_locking_without_focus(void *) {
    give_focus(false);
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    waiting = step_and_read();
    // Gained, the focus takes the lock that waited, unasked again.
    give_focus(true);
    given = step_and_read();
    platform_api->test_window_focus(false);
    platform_api->test_step();
    injected_loss = step_and_read();
    return 0;
}

TEST_CHILD(win32_waits_for_focus_to_lock) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_locking_without_focus));
    CHECK(!waiting.read_locked && !waiting.cursor.locked);
    CHECK_EQ_PTR(LoadCursorW(nullptr, IDC_ARROW), waiting.cursor.shown);
    CHECK(given.read_locked && given.cursor.locked);
    CHECK_RECT(given.expected, given.clip);
    CHECK(!injected_loss.read_locked && !injected_loss.cursor.locked);
    CHECK_RECT(((RECT){}), injected_loss.clip);
}

TEST(a_lock_asked_without_focus_is_held_once_focus_comes_and_an_injected_focus_loss_lets_it_go) {
    struct test_child child;
    SPAWN(win32_waits_for_focus_to_lock, &child);
    check_child(&child);
}

// The display: the monitor holding the window, its size in pixels and refresh rate as GetMonitorInfoW and
// EnumDisplaySettingsW give them, read from the update after the window opens; the primary monitor without a window.

static cog_display_state monitor_display(HMONITOR monitor) {
    MONITORINFOEXW info = {};
    info.cbSize = sizeof info;
    GetMonitorInfoW(monitor, (MONITORINFO *)&info);
    DEVMODEW mode = {.dmSize = sizeof mode};
    EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode);
    return (cog_display_state){{(int32_t)mode.dmPelsWidth, (int32_t)mode.dmPelsHeight},
                               mode.dmDisplayFrequency > 1 ? (float)mode.dmDisplayFrequency : 0};
}

#define CHECK_DISPLAY(expected, read)                                                                                  \
    do {                                                                                                               \
        cog_display_state expected_ = (expected), checked_ = (read);                                                   \
        CHECK_EQ_INT(expected_.size.w, checked_.size.w);                                                               \
        CHECK_EQ_INT(expected_.size.h, checked_.size.h);                                                               \
        CHECK_EQ_FLOAT(expected_.refresh_rate, checked_.refresh_rate, 0);                                              \
    } while (0)

static cog_display_state window_display, window_display_read;
static RECT window_monitor_rect;

static int body_reading_the_display(void *) {
    platform_api->test_step();
    window_display = monitor_display(MonitorFromWindow(cog_window(), MONITOR_DEFAULTTONEAREST));
    window_monitor_rect = window_monitor().rcMonitor;
    window_display_read = read_in_update.display;
    return 0;
}

TEST_CHILD(win32_reads_the_window_display) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_reading_the_display));
    CHECK(window_display.size.w > 0 && window_display.size.h > 0);
    // The process is per-monitor DPI aware with the window open, so the monitor's rectangle is in pixels too.
    CHECK_SIZE(window_monitor_rect.right - window_monitor_rect.left,
               window_monitor_rect.bottom - window_monitor_rect.top, window_display.size);
    CHECK_DISPLAY(window_display, window_display_read);
}

TEST(with_the_window_open_the_display_getters_give_its_monitors_size_in_pixels_and_refresh_rate) {
    struct test_child child;
    SPAWN(win32_reads_the_window_display, &child);
    check_child(&child);
}

static cog_display_state windowless_read;

static void update_reading_windowless(void *) {
    updates++;
    windowless_read = (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
    platform_api->quit();
}

TEST_CHILD(win32_reads_the_primary_display_windowless) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading_windowless, nullptr);
    cog_run();
    CHECK(!cog_windows_window());
    HMONITOR monitor = MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    cog_display_state primary = monitor_display(monitor);
    CHECK(primary.size.w > 0 && primary.size.h > 0);
    CHECK_DISPLAY(primary, windowless_read);
    // In pixels though no window made the process DPI aware: its monitor's rectangle once it is.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    MONITORINFO info = {.cbSize = sizeof info};
    GetMonitorInfoW(monitor, &info);
    CHECK_SIZE(info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top,
               windowless_read.size);
}

TEST(windowless_the_display_getters_give_the_primary_monitors_size_in_pixels_and_refresh_rate) {
    struct test_child child;
    SPAWN(win32_reads_the_primary_display_windowless, &child);
    check_child(&child);
}

// A free place for the real-input tests' window, fed rectangles: the screen's windows above it as covers, and the
// points it needs uncovered as offsets from its frame's top left.

static struct {
    const RECT *covers;
    size_t cover_count;
    const POINT *offsets;
    size_t offset_count;
    POINT tried[32];
    size_t tried_count;
} placement_search;

static bool is_free_of_covers(POINT top_left, void *) {
    if (placement_search.tried_count < sizeof placement_search.tried / sizeof *placement_search.tried)
        placement_search.tried[placement_search.tried_count++] = top_left;
    for (size_t i = 0; i < placement_search.offset_count; i++) {
        POINT at = {top_left.x + placement_search.offsets[i].x, top_left.y + placement_search.offsets[i].y};
        for (size_t j = 0; j < placement_search.cover_count; j++)
            if (PtInRect(&placement_search.covers[j], at)) return false;
    }
    return true;
}

static bool place_among(const RECT *covers, size_t cover_count, RECT work, SIZE frame_size, POINT start,
                        POINT *found) {
    static const POINT offsets[] = {{48, 61}, {108, 151}, {208, 151}};
    placement_search.covers = covers;
    placement_search.cover_count = cover_count;
    placement_search.offsets = offsets;
    placement_search.offset_count = sizeof offsets / sizeof *offsets;
    placement_search.tried_count = 0;
    return find_free_place(work, frame_size, start, is_free_of_covers, nullptr, found);
}

static const RECT runner_work_area = {0, 0, 1024, 728};
static const SIZE test_frame_size = {336, 279};
static const POINT centred_frame = {344, 224};

#define CHECK_POINT(expected_x, expected_y, point)                                                                     \
    do {                                                                                                               \
        POINT checked_ = (point);                                                                                      \
        CHECK_EQ_INT(expected_x, checked_.x);                                                                          \
        CHECK_EQ_INT(expected_y, checked_.y);                                                                          \
    } while (0)

TEST(with_nothing_over_its_points_the_real_input_window_stays_where_it_opened) {
    POINT found = {};
    CHECK(place_among(nullptr, 0, runner_work_area, test_frame_size, centred_frame, &found));
    CHECK_POINT(344, 224, found);
    CHECK_EQ_UINT(1, placement_search.tried_count);
}

TEST(a_cover_over_the_work_areas_centre_moves_the_real_input_window_to_the_work_areas_top_left) {
    // Start's menu, as Windows 11 centres it above the taskbar.
    const RECT start_menu = {262, 180, 762, 728};
    POINT found = {};
    CHECK(place_among(&start_menu, 1, runner_work_area, test_frame_size, centred_frame, &found));
    CHECK_POINT(0, 0, found);
    CHECK_EQ_UINT(2, placement_search.tried_count);
}

TEST(a_cover_over_the_work_areas_left_moves_the_real_input_window_along_the_top_row_until_its_points_are_free) {
    const RECT left_board = {0, 0, 400, 728};
    POINT found = {};
    CHECK(place_among(&left_board, 1, runner_work_area, test_frame_size, centred_frame, &found));
    // The top row's places are 172 apart: 0, 172, 344 and then 516, whose points at x 564 and more are free.
    CHECK_POINT(516, 0, found);
    CHECK_POINT(172, 0, placement_search.tried[2]);
    CHECK_POINT(344, 0, placement_search.tried[3]);
}

TEST(the_real_input_windows_places_spread_over_the_work_area_and_skip_the_one_it_opened_at) {
    const RECT everything = runner_work_area;
    POINT found = {};
    CHECK(!place_among(&everything, 1, runner_work_area, (SIZE){344, 278}, (POINT){170, 225}, &found));
    // The start, then 5 by 5 places 170 apart across and 112 or 113 down, less the start's own.
    CHECK_EQ_UINT(1 + 25 - 1, placement_search.tried_count);
    CHECK_POINT(170, 225, placement_search.tried[0]);
    CHECK_POINT(0, 0, placement_search.tried[1]);
    CHECK_POINT(680, 0, placement_search.tried[5]);
    CHECK_POINT(0, 112, placement_search.tried[6]);
    CHECK_POINT(0, 225, placement_search.tried[11]);
    CHECK_POINT(340, 225, placement_search.tried[12]);
    CHECK_POINT(510, 450, placement_search.tried[23]);
    CHECK_POINT(680, 450, placement_search.tried[24]);
}

TEST(a_real_input_window_larger_than_the_work_area_has_only_the_work_areas_top_left_to_move_to) {
    const RECT under_the_start = {300, 300, 600, 500};
    POINT found = {};
    CHECK(place_among(&under_the_start, 1, (RECT){0, 0, 300, 200}, test_frame_size, (POINT){300, 300}, &found));
    CHECK_POINT(0, 0, found);
    CHECK_EQ_UINT(2, placement_search.tried_count);
    CHECK(!place_among(&(RECT){0, 0, 1000, 1000}, 1, (RECT){0, 0, 300, 200}, test_frame_size, (POINT){300, 300},
                       &found));
    CHECK_EQ_UINT(2, placement_search.tried_count);
}

// The real cursor, on CI's disposable runner alone: moved over the client area with SendInput, the cursor Windows
// shows there is each shape's system cursor, and none while hidden; and with the foreground, a lock clips it to the
// centre until focus moves to another window, which lets the clip go. The cursor's body first takes the foreground for
// the window and moves it where no shell surface covers the points the pointer moves to (win32_real_input.h): shown
// without activation, it can open behind the window in front, which then takes the moves and sets the cursor there.

#define SKIP_OFF_CI()                                                                                                  \
    do {                                                                                                               \
        if (!on_github_actions())                                                                                      \
            SKIP("it moves, hides or clips the user's cursor, so it runs on GitHub Actions' disposable runner alone"); \
    } while (0)

// The cursor Windows shows, NULL for none.
static HCURSOR cursor_showing(void) {
    CURSORINFO info = {.cbSize = sizeof info};
    if (!GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING)) return nullptr;
    return info.hCursor;
}

// Steps until Windows shows cursor, with no limit, since SendInput's move reaches the window in its own time; what it
// shows then, or last before the engine quit.
static HCURSOR step_until_showing(HCURSOR cursor) {
    while (cursor_showing() != cursor && platform_api->test_step()) {}
    return cursor_showing();
}

// Moves the pointer to the client area's point with SendInput, as a mouse would: false, saying why, where another
// window lies over the point or SendInput refuses the move, so the test fails rather than waits for it forever.
static bool move_pointer_to(POINT client_point) {
    if (!is_client_point_uncovered(cog_window(), client_point)) return false;
    POINT at = client_point;
    ClientToScreen(cog_window(), &at);
    int32_t left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int32_t w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT input = {.type = INPUT_MOUSE,
                   .mi = {.dx = (LONG)(((at.x - left) * 65535 + w / 2) / (w - 1)),
                          .dy = (LONG)(((at.y - top) * 65535 + h / 2) / (h - 1)),
                          .dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK}};
    if (SendInput(1, &input, sizeof input) == 1) return true;
    printf("SendInput refused the move with error %lu\n", GetLastError());
    return false;
}

static HCURSOR showing_by_shape[COG_CURSOR_MOVE + 1], showing_hidden;

// The client points the pointer moves to: one for each shape, each another so Windows asks WM_SETCURSOR again, then the
// hidden cursor's.
constexpr int real_cursor_point_count = COG_CURSOR_MOVE + 2;

static int body_showing_the_real_cursor(void *) {
    POINT points[real_cursor_point_count];
    for (int i = 0; i < real_cursor_point_count; i++) points[i] = (POINT){100 + i * 10, 120};
    place_where_uncovered(cog_window(), points, real_cursor_point_count);
    platform_api->test_step();
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        platform_api->test_step();
        if (!move_pointer_to(points[shape])) return 2;
        showing_by_shape[shape] = step_until_showing(LoadCursorW(nullptr, system_cursors[shape]));
    }
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    if (!move_pointer_to(points[COG_CURSOR_MOVE + 1])) return 2;
    showing_hidden = step_until_showing(nullptr);
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(win32_shows_the_real_cursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, run_windowed(body_showing_the_real_cursor));
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++)
        CHECK_EQ_PTR(LoadCursorW(nullptr, system_cursors[shape]), showing_by_shape[shape]);
    CHECK_EQ_PTR(nullptr, showing_hidden);
}

TEST(with_the_pointer_moved_over_the_client_area_windows_shows_each_shapes_system_cursor_and_none_while_hidden) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(win32_shows_the_real_cursor, &child);
    check_child(&child);
}

static const char *foreground_refused;
static bool foreground_lost; // whether another window took the foreground mid-test
static RECT real_clip_held, real_clip_expected, real_clip_after;
static bool real_read_held, real_read_after;

static int body_locking_the_real_cursor(void *) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW), .lpfnWndProc = DefWindowProcW,
                                    .hInstance = instance, .lpszClassName = L"cog lock test's own"});
    HWND own = CreateWindowExW(0, L"cog lock test's own", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr,
                               instance, nullptr);
    ShowWindow(own, SW_SHOWNOACTIVATE);
    ask_foreground(cog_window());
    platform_api->test_step();
    if (GetForegroundWindow() != cog_window()) {
        foreground_refused = "Windows refuses the foreground to this process, so its windows cannot be activated";
        DestroyWindow(own);
        return 0;
    }
    // Given the foreground, the window is activated in its own time, so this steps with no limit until an update reads
    // the focus, or until another window takes the foreground; then the lock asked is held from the next update.
    while (!platform_api->has_window_focus() && GetForegroundWindow() == cog_window() && platform_api->test_step()) {}
    lock_in_update = true;
    platform_api->test_step();
    platform_api->test_step();
    // Taken by another window meanwhile, the lock may never have held: the test skips, saying which took it.
    if (GetForegroundWindow() != cog_window()) {
        foreground_lost = true;
        print_window(foreground_stolen, GetForegroundWindow());
        DestroyWindow(own);
        return 0;
    }
    real_read_held = read_in_update.cursor_locked;
    GetClipCursor(&real_clip_held);
    real_clip_expected = centre_clip();
    SetForegroundWindow(own);
    // The activation reaches the window in its own time, so this steps with no limit.
    while (read_in_update.cursor_locked && platform_api->test_step()) {}
    real_read_after = read_in_update.cursor_locked;
    GetClipCursor(&real_clip_after);
    DestroyWindow(own);
    return 0;
}

TEST_CHILD(win32_locks_the_real_cursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(update_reading, nullptr);
    CHECK_EQ_INT(0, run_windowed(body_locking_the_real_cursor));
    if (foreground_refused) {
        printf("%s\n", foreground_refused);
        return;
    }
    if (foreground_lost) return;
    CHECK(real_read_held);
    CHECK_RECT(real_clip_expected, real_clip_held);
    CHECK(!real_read_after);
    CHECK(real_clip_after.right - real_clip_after.left > 1);
}

TEST(a_lock_clips_the_real_cursor_to_the_centre_and_focus_moving_to_another_window_reads_unlocked_without_the_clip) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(win32_locks_the_real_cursor, &child);
    if (strstr(child.output, "Windows refuses the foreground"))
        SKIP("%s", "Windows refuses the foreground to this process, so its windows cannot be activated");
    SKIP_WHERE_STOLEN(&child);
    check_child(&child);
}

#endif
