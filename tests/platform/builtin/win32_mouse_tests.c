// Windows' mouse: the position in client-area pixels from the top left with its change as the delta, the delta from raw
// input while the cursor is locked, the five buttons with the mouse captured while one is down, wheel notches, and a
// focus loss releasing the buttons, each listed in the ordered events, the focus loss as cancels (api.md, Input;
// architecture.md, Input: Mouse). The window procedure is handed the messages Windows would send it, and WM_INPUT's raw
// input is a stand-in's; on CI's disposable runner alone, SendInput moves, clicks and scrolls as a mouse would.
// cog_test_run runs once per process, so each test runs its body in a child, on a fake surface, so no GPU device is
// made.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"
#include "input_events.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)

#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "win32_real_input.h"

static void check_vec2(cog_vec2 expected, cog_vec2 actual) {
    CHECK_EQ_FLOAT(expected.x, actual.x, 1e-4f);
    CHECK_EQ_FLOAT(expected.y, actual.y, 1e-4f);
}

// The cursor lock the next update asks, if any.
static bool lock_in_update;

static void update_locking(void *) {
    if (!lock_in_update) return;
    lock_in_update = false;
    platform_api->set_cursor_locked(true);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void clip_cursor_fake(const void *) {}

static void set_cursor_fake(void *) {}

// A fake surface and cursor, so the lock clips nothing of the user's, and an update that locks when asked.
static void use_fakes(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_windows_clip_cursor = clip_cursor_fake;
    cog_windows_set_cursor = set_cursor_fake;
    platform_api->on_update(update_locking, nullptr);
}

// Turns the mouse's messages Windows posts into WM_NULL before the window procedure is handed them, leaving the ones a
// test sends, which never pass through the queue.
static LRESULT CALLBACK drop_posted_mouse_messages(int code, WPARAM wparam, LPARAM lparam) {
    MSG *message = (MSG *)lparam;
    if (code == HC_ACTION &&
        ((message->message >= WM_MOUSEFIRST && message->message <= WM_MOUSELAST) || message->message == WM_INPUT))
        message->message = WM_NULL;
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

// Shuts the real mouse out of this thread's windows, so a test reads only the messages it sends: the real pointer can
// lie over the window, as the tests that move it leave it on CI, and Windows posts a move as the window opens under it.
static void shut_out_the_real_mouse(void) {
    SetWindowsHookExW(WH_GETMESSAGE, drop_posted_mouse_messages, nullptr, GetCurrentThreadId());
}

static int run_windowed(cog_test_fn body) {
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body, nullptr);
}

static HWND cog_window(void) {
    return (HWND)cog_windows_window();
}

// lParam's client-area point, each coordinate a signed 16-bit number.
static LPARAM pack_point(int32_t x, int32_t y) {
    return MAKELPARAM((uint16_t)(int16_t)x, (uint16_t)(int16_t)y);
}

static void send_move(int32_t x, int32_t y) {
    SendMessageW(cog_window(), WM_MOUSEMOVE, 0, pack_point(x, y));
}

static void give_focus(bool focused) {
    SendMessageW(cog_window(), WM_ACTIVATE, focused ? WA_ACTIVE : WA_INACTIVE, 0);
}

// Moves read the position and its change from the last as the delta, the first placing the mouse with none, and each is
// listed; while a button holds the capture, a move outside the client area reads there too.

static cog_vec2 first_position, first_delta, moved_position, moved_delta, outside_position, still_delta;
static char first_events[128], moved_events[128], outside_events[128];

static int body_moving(void *) {
    platform_api->test_step();
    send_move(40, 30);
    platform_api->test_step();
    first_position = platform_api->get_mouse_position();
    first_delta = platform_api->get_mouse_delta();
    describe_input_events(first_events, sizeof first_events);
    send_move(61, 22);
    send_move(70, 25);
    platform_api->test_step();
    moved_position = platform_api->get_mouse_position();
    moved_delta = platform_api->get_mouse_delta();
    describe_input_events(moved_events, sizeof moved_events);
    send_move(-5, 300);
    platform_api->test_step();
    outside_position = platform_api->get_mouse_position();
    describe_input_events(outside_events, sizeof outside_events);
    platform_api->test_step();
    still_delta = platform_api->get_mouse_delta();
    return 0;
}

TEST_CHILD(win32_mouse_moves) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    shut_out_the_real_mouse();
    CHECK_EQ_INT(0, run_windowed(body_moving));
    check_vec2((cog_vec2){40, 30}, first_position);
    check_vec2((cog_vec2){}, first_delta);
    check_vec2((cog_vec2){70, 25}, moved_position);
    check_vec2((cog_vec2){30, -5}, moved_delta);
    check_vec2((cog_vec2){-5, 300}, outside_position);
    check_vec2((cog_vec2){}, still_delta);
    CHECK_EQ_STR("move left 40,30 mouse", first_events);
    CHECK_EQ_STR("move left 61,22 mouse | move left 70,25 mouse", moved_events);
    CHECK_EQ_STR("move left -5,300 mouse", outside_events);
}

TEST(wm_mousemove_reads_the_client_area_pixel_from_the_top_left_and_its_change_since_the_last_update_as_the_delta) {
    struct test_child child;
    SPAWN(win32_mouse_moves, &child);
    check_child(&child);
}

// Each of the five buttons reads down after its down message, the mouse captured, and released after its up message
// outside the client area, the capture let go; with two down, the capture holds until both are up.

typedef struct button_message {
    UINT down, up;
    WPARAM held; // its MK_ flag
    WORD x_button;
} button_message;

static const button_message button_messages[COG_MOUSE_BUTTON_COUNT] = {
    [COG_MOUSE_LEFT] = {WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON},
    [COG_MOUSE_RIGHT] = {WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON},
    [COG_MOUSE_MIDDLE] = {WM_MBUTTONDOWN, WM_MBUTTONUP, MK_MBUTTON},
    [COG_MOUSE_BACK] = {WM_XBUTTONDOWN, WM_XBUTTONUP, MK_XBUTTON1, XBUTTON1},
    [COG_MOUSE_FORWARD] = {WM_XBUTTONDOWN, WM_XBUTTONUP, MK_XBUTTON2, XBUTTON2},
};

// Sends button's down or up message at the client area's x, y, with the flags of the buttons down after it in held;
// what the window procedure answered.
static LRESULT send_button(cog_mouse_button button, bool down, WPARAM held, int32_t x, int32_t y) {
    const button_message *sent = &button_messages[button];
    return SendMessageW(cog_window(), down ? sent->down : sent->up, MAKEWPARAM(held, sent->x_button), pack_point(x, y));
}

typedef struct button_read {
    bool down, pressed, released;
} button_read;

static button_read read_button(cog_mouse_button button) {
    return (button_read){platform_api->is_mouse_button_down(button), platform_api->is_mouse_button_pressed(button),
                         platform_api->is_mouse_button_released(button)};
}

static button_read after_down[COG_MOUSE_BUTTON_COUNT], after_up[COG_MOUSE_BUTTON_COUNT];
static bool captured_down[COG_MOUSE_BUTTON_COUNT], captured_up[COG_MOUSE_BUTTON_COUNT];
static LRESULT answered_down[COG_MOUSE_BUTTON_COUNT], answered_up[COG_MOUSE_BUTTON_COUNT];
static bool captured_with_one_left, captured_with_none_left;

static int body_pressing_each_button(void *) {
    platform_api->test_step();
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        answered_down[button] = send_button(button, true, button_messages[button].held, 40, 30);
        captured_down[button] = GetCapture() == cog_window();
        platform_api->test_step();
        after_down[button] = read_button(button);
        answered_up[button] = send_button(button, false, 0, -20, 400);
        captured_up[button] = GetCapture() == cog_window();
        platform_api->test_step();
        after_up[button] = read_button(button);
    }
    send_button(COG_MOUSE_LEFT, true, MK_LBUTTON, 40, 30);
    send_button(COG_MOUSE_FORWARD, true, MK_LBUTTON | MK_XBUTTON2, 40, 30);
    send_button(COG_MOUSE_LEFT, false, MK_XBUTTON2, 40, 30);
    captured_with_one_left = GetCapture() == cog_window();
    send_button(COG_MOUSE_FORWARD, false, 0, 40, 30);
    captured_with_none_left = GetCapture() == cog_window();
    return 0;
}

TEST_CHILD(win32_mouse_presses_each_button) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    shut_out_the_real_mouse();
    CHECK_EQ_INT(0, run_windowed(body_pressing_each_button));
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        CHECK(after_down[button].down && after_down[button].pressed && !after_down[button].released);
        CHECK(!after_up[button].down && !after_up[button].pressed && after_up[button].released);
        CHECK(captured_down[button] && !captured_up[button]);
        // An X button's messages are answered TRUE, as Windows asks; the others 0.
        LRESULT answer = button >= COG_MOUSE_BACK;
        CHECK_EQ_INT(answer, answered_down[button]);
        CHECK_EQ_INT(answer, answered_up[button]);
    }
    CHECK(captured_with_one_left);
    CHECK(!captured_with_none_left);
}

TEST(each_of_the_five_buttons_reads_down_after_its_message_with_the_mouse_captured_and_released_after_its_up_outside) {
    struct test_child child;
    SPAWN(win32_mouse_presses_each_button, &child);
    check_child(&child);
}

// The wheel in notches, the deltas over WHEEL_DELTA: 120 and 240 read 3 on Y, -60 reads -0.5, and a horizontal 120
// reads 1 on X; each turn is listed at the mouse's position, and Windows telling no precise device, -60's alone, a
// fraction of a notch, as precise.

static cog_vec2 wheel_away, wheel_half_toward, wheel_right, wheel_after;
static char away_events[128], half_toward_events[128];

static void send_wheel(UINT message, int16_t delta) {
    SendMessageW(cog_window(), message, MAKEWPARAM(0, (uint16_t)delta), pack_point(400, 300));
}

static int body_scrolling(void *) {
    platform_api->test_step();
    send_move(40, 30);
    send_wheel(WM_MOUSEWHEEL, 120);
    send_wheel(WM_MOUSEWHEEL, 240);
    platform_api->test_step();
    wheel_away = platform_api->get_mouse_wheel();
    describe_input_events(away_events, sizeof away_events);
    send_wheel(WM_MOUSEWHEEL, -60);
    platform_api->test_step();
    wheel_half_toward = platform_api->get_mouse_wheel();
    describe_input_events(half_toward_events, sizeof half_toward_events);
    send_wheel(WM_MOUSEHWHEEL, 120);
    platform_api->test_step();
    wheel_right = platform_api->get_mouse_wheel();
    platform_api->test_step();
    wheel_after = platform_api->get_mouse_wheel();
    return 0;
}

TEST_CHILD(win32_mouse_scrolls) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    shut_out_the_real_mouse();
    CHECK_EQ_INT(0, run_windowed(body_scrolling));
    check_vec2((cog_vec2){0, 3}, wheel_away);
    check_vec2((cog_vec2){0, -0.5f}, wheel_half_toward);
    check_vec2((cog_vec2){1, 0}, wheel_right);
    check_vec2((cog_vec2){}, wheel_after);
    CHECK_EQ_STR("move left 40,30 mouse | wheel 0,1 at 40,30 mouse | wheel 0,2 at 40,30 mouse", away_events);
    CHECK_EQ_STR("wheel 0,-0.5 at 40,30 mouse precise", half_toward_events);
}

TEST(wheel_deltas_of_120_and_240_read_3_notches_on_y_minus_60_minus_half_and_precise_and_a_horizontal_120_1_on_x) {
    struct test_child child;
    SPAWN(win32_mouse_scrolls, &child);
    check_child(&child);
}

// While the cursor is locked, raw input is registered for the window, moves leave the position, and WM_INPUT's motion
// adds up into the delta: a device's own counts, or an absolute device's change of position in the desktop's pixels.
// Once the lock goes, so does raw input, and moves read again.

// The raw input the stand-in reads for each WM_INPUT's handle, a number from 1.
static cog_windows_raw_mouse raw_inputs[8];
static bool raw_input_is_keyboard[8];

static bool read_raw_mouse_fake(void *raw_input, cog_windows_raw_mouse *mouse) {
    uintptr_t index = (uintptr_t)raw_input;
    if (!index || index > sizeof raw_inputs / sizeof *raw_inputs || raw_input_is_keyboard[index - 1]) return false;
    *mouse = raw_inputs[index - 1];
    return true;
}

static uintptr_t raw_inputs_sent;

static void send_raw(uint16_t flags, int32_t x, int32_t y) {
    raw_inputs[raw_inputs_sent++] = (cog_windows_raw_mouse){flags, x, y};
    SendMessageW(cog_window(), WM_INPUT, RIM_INPUT, (LPARAM)raw_inputs_sent);
}

// The mouse's raw input device the process has registered: its window, NULL for none.
static HWND raw_mouse_window(void) {
    RAWINPUTDEVICE devices[8];
    UINT count = sizeof devices / sizeof *devices;
    UINT listed = GetRegisteredRawInputDevices(devices, &count, sizeof *devices);
    for (UINT i = 0; i < listed && listed != (UINT)-1; i++)
        if (devices[i].usUsagePage == 0x01 && devices[i].usUsage == 0x02) return devices[i].hwndTarget;
    return nullptr;
}

static HWND registered_before, registered_locked, registered_after, window_locked;
static bool read_locked;
static cog_vec2 position_before, position_locked, delta_locked, delta_absolute, position_after_keyboard,
    delta_after_keyboard, delta_unlocked_raw, position_unlocked, delta_unlocked;
static float virtual_width, virtual_height;

static int body_moving_locked(void *) {
    cog_windows_read_raw_mouse = read_raw_mouse_fake;
    give_focus(true);
    send_move(40, 30);
    platform_api->test_step();
    position_before = platform_api->get_mouse_position();
    registered_before = raw_mouse_window();
    lock_in_update = true;
    platform_api->test_step();
    platform_api->test_step();
    read_locked = platform_api->is_cursor_locked();
    registered_locked = raw_mouse_window();
    window_locked = cog_window();
    send_move(160, 120);
    send_raw(MOUSE_MOVE_RELATIVE, 15, -7);
    send_raw(MOUSE_MOVE_RELATIVE, 5, 0);
    platform_api->test_step();
    position_locked = platform_api->get_mouse_position();
    delta_locked = platform_api->get_mouse_delta();
    // An absolute device's first position places it; the next reads its change in the desktop's pixels.
    virtual_width = (float)GetSystemMetrics(SM_CXVIRTUALSCREEN);
    virtual_height = (float)GetSystemMetrics(SM_CYVIRTUALSCREEN);
    send_raw(MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP, 30000, 30000);
    send_raw(MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP, 36000, 27000);
    platform_api->test_step();
    delta_absolute = platform_api->get_mouse_delta();
    raw_input_is_keyboard[raw_inputs_sent] = true;
    send_raw(MOUSE_MOVE_RELATIVE, 9, 9);
    platform_api->test_step();
    position_after_keyboard = platform_api->get_mouse_position();
    delta_after_keyboard = platform_api->get_mouse_delta();
    give_focus(false);
    platform_api->test_step();
    registered_after = raw_mouse_window();
    send_raw(MOUSE_MOVE_RELATIVE, 3, 3);
    platform_api->test_step();
    delta_unlocked_raw = platform_api->get_mouse_delta();
    // The first move after the lock places the mouse with no delta; the next reads its change.
    send_move(100, 100);
    send_move(110, 104);
    platform_api->test_step();
    position_unlocked = platform_api->get_mouse_position();
    delta_unlocked = platform_api->get_mouse_delta();
    return 0;
}

TEST_CHILD(win32_mouse_moves_locked) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    shut_out_the_real_mouse();
    CHECK_EQ_INT(0, run_windowed(body_moving_locked));
    CHECK_EQ_PTR(nullptr, registered_before);
    CHECK(read_locked);
    CHECK(window_locked);
    CHECK_EQ_PTR(window_locked, registered_locked);
    check_vec2((cog_vec2){40, 30}, position_before);
    check_vec2((cog_vec2){40, 30}, position_locked);
    check_vec2((cog_vec2){20, -7}, delta_locked);
    check_vec2((cog_vec2){6000 * virtual_width / 65535, -3000 * virtual_height / 65535}, delta_absolute);
    check_vec2((cog_vec2){40, 30}, position_after_keyboard);
    check_vec2((cog_vec2){}, delta_after_keyboard);
    CHECK_EQ_PTR(nullptr, registered_after);
    check_vec2((cog_vec2){}, delta_unlocked_raw);
    check_vec2((cog_vec2){110, 104}, position_unlocked);
    check_vec2((cog_vec2){10, 4}, delta_unlocked);
}

TEST(locked_raw_input_is_registered_and_its_motion_reads_as_the_delta_while_the_position_stays_until_the_lock_goes) {
    struct test_child child;
    SPAWN(win32_mouse_moves_locked, &child);
    check_child(&child);
}

// A focus loss releases every button still down, listed as cancels.

static button_read left_before_loss, back_before_loss, left_after_loss, back_after_loss;
static char events_before_loss[128], events_after_loss[128];

static int body_losing_focus_with_buttons_down(void *) {
    give_focus(true);
    send_button(COG_MOUSE_LEFT, true, MK_LBUTTON, 40, 30);
    send_button(COG_MOUSE_BACK, true, MK_LBUTTON | MK_XBUTTON1, 40, 30);
    platform_api->test_step();
    left_before_loss = read_button(COG_MOUSE_LEFT);
    back_before_loss = read_button(COG_MOUSE_BACK);
    describe_input_events(events_before_loss, sizeof events_before_loss);
    give_focus(false);
    platform_api->test_step();
    left_after_loss = read_button(COG_MOUSE_LEFT);
    back_after_loss = read_button(COG_MOUSE_BACK);
    describe_input_events(events_after_loss, sizeof events_after_loss);
    return 0;
}

TEST_CHILD(win32_mouse_releases_on_a_focus_loss) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    shut_out_the_real_mouse();
    CHECK_EQ_INT(0, run_windowed(body_losing_focus_with_buttons_down));
    CHECK(left_before_loss.down && back_before_loss.down);
    CHECK(!left_after_loss.down && left_after_loss.released);
    CHECK(!back_after_loss.down && back_after_loss.released);
    CHECK_EQ_STR("press left 0,0 mouse | press back 0,0 mouse", events_before_loss);
    CHECK_EQ_STR("cancel left 0,0 mouse | cancel back 0,0 mouse", events_after_loss);
}

TEST(a_focus_loss_releases_every_mouse_button_still_down_listed_as_cancels) {
    struct test_child child;
    SPAWN(win32_mouse_releases_on_a_focus_loss, &child);
    check_child(&child);
}

// The real mouse, on CI's disposable runner alone: SendInput's moves, buttons and wheel reach the window as a mouse's
// would, and with the foreground, the lock's relative motion reads in the delta and focus moving to another window
// releases a button held. SendInput's input reaches the window's queue in its own time, so each read steps until what
// it waits for arrives, with no limit, or, where the body took the foreground, until another window takes it, which
// the input may then go to, skipping the test and naming that window. Each body first takes the foreground for the
// window, since shown without activation it can open behind the window in front, which then takes the pointer's moves
// and clicks; and moves it where no shell surface covers the points it uses (win32_real_input.h).

#define SKIP_OFF_CI()                                                                                                  \
    do {                                                                                                               \
        if (!on_github_actions())                                                                                      \
            SKIP("it moves the user's pointer and clicks with SendInput, so it runs on GitHub Actions' disposable "    \
                 "runner alone");                                                                                      \
    } while (0)

static const char foreground_refused[] = "Windows refuses the foreground to this process, so its windows cannot be "
                                         "activated";

// Whether the body took the foreground for the window, and whether another window has taken it since.
static bool foreground_taken, foreground_lost;

// Takes the foreground for the window: whether Windows gave it.
static bool take_foreground(void) {
    ask_foreground(cog_window());
    platform_api->test_step();
    foreground_taken = GetForegroundWindow() == cog_window();
    return foreground_taken;
}

// Whether the window still has the foreground the body took, or the body took none: false once another window has
// taken it, printing foreground_stolen and that window the first time, so a wait for input that may have gone to that
// window ends at once and the test skips saying what took it.
static bool keeps_foreground(void) {
    if (foreground_lost) return false;
    if (!foreground_taken || GetForegroundWindow() == cog_window()) return true;
    foreground_lost = true;
    print_window(foreground_stolen, GetForegroundWindow());
    return false;
}

// Sends the mouse's input with SendInput: false, saying why, where it refuses it, so the test fails rather than waits
// for the input forever.
static bool send_input(DWORD flags, LONG dx, LONG dy, DWORD data) {
    INPUT input = {.type = INPUT_MOUSE, .mi = {.dx = dx, .dy = dy, .mouseData = data, .dwFlags = flags}};
    if (SendInput(1, &input, sizeof input) == 1) return true;
    printf("SendInput refused the mouse's input 0x%lx with error %lu\n", flags, GetLastError());
    return false;
}

// Moves the pointer to the screen's point x, y with an absolute SendInput, as a mouse would: whether SendInput took it.
static bool move_pointer_to_screen(int32_t x, int32_t y) {
    int32_t left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int32_t w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return send_input(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
                      (LONG)(((x - left) * 65535 + w / 2) / (w - 1)), (LONG)(((y - top) * 65535 + h / 2) / (h - 1)),
                      0);
}

// Moves the pointer to the client area's point x, y: false, saying why, where another window lies over the point or
// SendInput refuses the move, so the test fails rather than waits for the move forever.
static bool move_pointer_to(int32_t x, int32_t y) {
    if (!is_client_point_uncovered(cog_window(), (POINT){x, y})) return false;
    POINT at = {x, y};
    ClientToScreen(cog_window(), &at);
    return move_pointer_to_screen(at.x, at.y);
}

// The client point most bodies move the pointer to, the one place the window needs uncovered for them.
static const POINT pointer_point[] = {{40, 30}};

// A screen point outside the window's frame: left of it, or right of it where it touches the desktop's left edge.
static POINT point_outside_window(void) {
    RECT frame;
    GetWindowRect(cog_window(), &frame);
    LONG y = (frame.top + frame.bottom) / 2;
    if (frame.left - 40 >= GetSystemMetrics(SM_XVIRTUALSCREEN)) return (POINT){frame.left - 40, y};
    return (POINT){frame.right + 40, y};
}

static bool is_near(cog_vec2 a, cog_vec2 b) {
    return fabsf(a.x - b.x) < 1e-4f && fabsf(a.y - b.y) < 1e-4f;
}

// Steps until the position reads expected; what it read last, the engine quitting or the foreground going first.
static cog_vec2 step_until_position(cog_vec2 expected) {
    while (!is_near(platform_api->get_mouse_position(), expected) && keeps_foreground() && platform_api->test_step()) {}
    return platform_api->get_mouse_position();
}

// Whether total has come as far as expected along one axis, so a wait for it ends even where more arrives.
static bool has_reached_along(float total, float expected) {
    if (expected > 0) return total >= expected - 1e-4f;
    if (expected < 0) return total <= expected + 1e-4f;
    return true;
}

static bool has_reached(cog_vec2 total, cog_vec2 expected) {
    return has_reached_along(total.x, expected.x) && has_reached_along(total.y, expected.y);
}

// Steps, adding up the deltas or the wheels read, until they reach expected, or the foreground goes; the total.
static cog_vec2 step_until_total(cog_vec2 (*read)(void), cog_vec2 expected) {
    cog_vec2 total = {};
    while (!has_reached(total, expected) && keeps_foreground() && platform_api->test_step()) total = cog_vec2_add(total, read());
    return total;
}

// Steps until button reads down, or up, or the foreground goes; whether it was pressed, or released, meanwhile.
static bool step_until_button(cog_mouse_button button, bool down) {
    bool seen = false;
    while (platform_api->is_mouse_button_down(button) != down && keeps_foreground() && platform_api->test_step())
        seen |= down ? platform_api->is_mouse_button_pressed(button) : platform_api->is_mouse_button_released(button);
    return seen && platform_api->is_mouse_button_down(button) == down;
}

// An absolute move over the client area reads its pixel, and a second its change as the delta.

static cog_vec2 real_first, real_second, real_delta;

static int body_moving_the_real_pointer(void *) {
    place_where_uncovered(cog_window(), (const POINT[]){{40, 30}, {100, 70}}, 2);
    platform_api->test_step();
    if (!move_pointer_to(40, 30)) return 2;
    real_first = step_until_position((cog_vec2){40, 30});
    if (!move_pointer_to(100, 70)) return 2;
    cog_vec2 delta = {};
    while (!is_near(platform_api->get_mouse_position(), (cog_vec2){100, 70}) && platform_api->test_step())
        delta = cog_vec2_add(delta, platform_api->get_mouse_delta());
    real_second = platform_api->get_mouse_position();
    real_delta = delta;
    return 0;
}

TEST_CHILD(win32_mouse_moves_the_real_pointer) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_moving_the_real_pointer));
    check_vec2((cog_vec2){40, 30}, real_first);
    check_vec2((cog_vec2){100, 70}, real_second);
    check_vec2((cog_vec2){60, 40}, real_delta);
}

TEST(an_absolute_sendinput_move_over_the_client_area_reads_its_pixel_from_the_top_left_and_its_change_as_the_delta) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(win32_mouse_moves_the_real_pointer, &child);
    check_child(&child);
}

// Locked, relative moves of (15, -7) and (5, 0) read a delta of (20, -7), the position staying.

static bool real_refused, real_locked;
static cog_vec2 real_before_lock, real_locked_delta, real_locked_position;

static int body_moving_the_real_mouse_locked(void *) {
    place_where_uncovered(cog_window(), pointer_point, 1);
    if (!take_foreground()) {
        real_refused = true;
        return 0;
    }
    if (!move_pointer_to(40, 30)) return 2;
    real_before_lock = step_until_position((cog_vec2){40, 30});
    lock_in_update = true;
    // The lock holds once the activation's focus has reached the window, in its own time.
    while (!platform_api->is_cursor_locked() && keeps_foreground() && platform_api->test_step()) {}
    real_locked = platform_api->is_cursor_locked();
    if (!send_input(MOUSEEVENTF_MOVE, 15, -7, 0) || !send_input(MOUSEEVENTF_MOVE, 5, 0, 0)) return 2;
    real_locked_delta = step_until_total(platform_api->get_mouse_delta, (cog_vec2){20, -7});
    real_locked_position = platform_api->get_mouse_position();
    return keeps_foreground() ? 0 : 2;
}

TEST_CHILD(win32_mouse_moves_the_real_mouse_locked) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    int code = run_windowed(body_moving_the_real_mouse_locked);
    if (real_refused) {
        printf("%s\n", foreground_refused);
        return;
    }
    if (foreground_lost) return;
    CHECK_EQ_INT(0, code);
    check_vec2((cog_vec2){40, 30}, real_before_lock);
    CHECK(real_locked);
    check_vec2((cog_vec2){20, -7}, real_locked_delta);
    check_vec2((cog_vec2){40, 30}, real_locked_position);
}

// Runs a child that may find the foreground refused, or taken from it mid-test, skipping the test where it did, saying
// which window took it.
#define SPAWN_IN_FOREGROUND(name)                                                                                      \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        if (strstr(child.output, foreground_refused)) SKIP("%s", foreground_refused);                                 \
        SKIP_WHERE_STOLEN(&child);                                                                                     \
        check_child(&child);                                                                                           \
    } while (0)

TEST(locked_relative_sendinput_moves_of_15_minus_7_and_5_0_read_a_delta_of_20_minus_7_while_the_position_stays) {
    SKIP_OFF_CI();
    SPAWN_IN_FOREGROUND(win32_mouse_moves_the_real_mouse_locked);
}

// Each of the five buttons reads down after its press and released after its release, the X buttons through
// MOUSEEVENTF_XDOWN, also when the pointer moved outside the window before the release.

static const struct {
    DWORD down, up, data;
} real_buttons[COG_MOUSE_BUTTON_COUNT] = {
    [COG_MOUSE_LEFT] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP},
    [COG_MOUSE_RIGHT] = {MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP},
    [COG_MOUSE_MIDDLE] = {MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP},
    [COG_MOUSE_BACK] = {MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON1},
    [COG_MOUSE_FORWARD] = {MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON2},
};

static bool real_pressed[COG_MOUSE_BUTTON_COUNT], real_released[COG_MOUSE_BUTTON_COUNT],
    real_pressed_outside[COG_MOUSE_BUTTON_COUNT], real_released_outside[COG_MOUSE_BUTTON_COUNT];

static int body_clicking_the_real_buttons(void *) {
    POINT points[COG_MOUSE_BUTTON_COUNT];
    for (int button = 0; button < COG_MOUSE_BUTTON_COUNT; button++) points[button] = (POINT){40 + button * 10, 30};
    place_where_uncovered(cog_window(), points, COG_MOUSE_BUTTON_COUNT);
    platform_api->test_step();
    POINT outside = point_outside_window();
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        DWORD down_flags = real_buttons[button].down, up_flags = real_buttons[button].up;
        DWORD mouse_data = real_buttons[button].data;
        if (!move_pointer_to(points[button].x, points[button].y)) return 2;
        step_until_position((cog_vec2){40 + (float)button * 10, 30});
        if (!send_input(down_flags, 0, 0, mouse_data)) return 2;
        real_pressed[button] = step_until_button(button, true);
        if (!send_input(up_flags, 0, 0, mouse_data)) return 2;
        real_released[button] = step_until_button(button, false);
        if (!send_input(down_flags, 0, 0, mouse_data)) return 2;
        real_pressed_outside[button] = step_until_button(button, true);
        if (!move_pointer_to_screen(outside.x, outside.y) || !send_input(up_flags, 0, 0, mouse_data)) return 2;
        real_released_outside[button] = step_until_button(button, false);
    }
    return 0;
}

TEST_CHILD(win32_mouse_clicks_the_real_buttons) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    CHECK_EQ_INT(0, run_windowed(body_clicking_the_real_buttons));
    for (cog_mouse_button button = COG_MOUSE_LEFT; button < COG_MOUSE_BUTTON_COUNT; button++) {
        CHECK(real_pressed[button] && real_released[button]);
        CHECK(real_pressed_outside[button] && real_released_outside[button]);
    }
}

TEST(each_of_the_five_sendinput_buttons_reads_down_after_its_press_and_released_after_its_release_also_outside) {
    SKIP_OFF_CI();
    struct test_child child;
    SPAWN(win32_mouse_clicks_the_real_buttons, &child);
    check_child(&child);
}

// Wheel deltas of 120 and 240 read 3 notches on Y, -60 reads -0.5, and a horizontal 120 reads 1 on X.

static cog_vec2 real_wheel_away, real_wheel_toward, real_wheel_right;

static int body_scrolling_the_real_wheel(void *) {
    place_where_uncovered(cog_window(), pointer_point, 1);
    if (!take_foreground()) {
        real_refused = true;
        return 0;
    }
    if (!move_pointer_to(40, 30)) return 2;
    step_until_position((cog_vec2){40, 30});
    if (!send_input(MOUSEEVENTF_WHEEL, 0, 0, 120) || !send_input(MOUSEEVENTF_WHEEL, 0, 0, 240)) return 2;
    real_wheel_away = step_until_total(platform_api->get_mouse_wheel, (cog_vec2){0, 3});
    if (!send_input(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)-60)) return 2;
    real_wheel_toward = step_until_total(platform_api->get_mouse_wheel, (cog_vec2){0, -0.5f});
    if (!send_input(MOUSEEVENTF_HWHEEL, 0, 0, 120)) return 2;
    real_wheel_right = step_until_total(platform_api->get_mouse_wheel, (cog_vec2){1, 0});
    return keeps_foreground() ? 0 : 2;
}

TEST_CHILD(win32_mouse_scrolls_the_real_wheel) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    int code = run_windowed(body_scrolling_the_real_wheel);
    if (real_refused) {
        printf("%s\n", foreground_refused);
        return;
    }
    if (foreground_lost) return;
    CHECK_EQ_INT(0, code);
    check_vec2((cog_vec2){0, 3}, real_wheel_away);
    check_vec2((cog_vec2){0, -0.5f}, real_wheel_toward);
    check_vec2((cog_vec2){1, 0}, real_wheel_right);
}

TEST(sendinput_wheel_deltas_of_120_and_240_read_3_notches_minus_60_reads_minus_half_and_a_horizontal_120_reads_1) {
    SKIP_OFF_CI();
    SPAWN_IN_FOREGROUND(win32_mouse_scrolls_the_real_wheel);
}

// Focus moved to another window releases a button still down.

static bool real_held, real_released_by_focus;

static int body_moving_focus_with_a_button_down(void *) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW), .lpfnWndProc = DefWindowProcW,
                                    .hInstance = instance, .lpszClassName = L"cog mouse test's own"});
    HWND own = CreateWindowExW(0, L"cog mouse test's own", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr,
                               instance, nullptr);
    ShowWindow(own, SW_SHOWNOACTIVATE);
    place_where_uncovered(cog_window(), pointer_point, 1);
    if (!take_foreground()) {
        real_refused = true;
        DestroyWindow(own);
        return 0;
    }
    if (!move_pointer_to(40, 30)) return 2;
    step_until_position((cog_vec2){40, 30});
    if (!send_input(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0)) return 2;
    real_held = step_until_button(COG_MOUSE_RIGHT, true);
    bool kept = keeps_foreground();
    if (kept) {
        // Given up on purpose, so the wait for the release goes on without it.
        foreground_taken = false;
        SetForegroundWindow(own);
        real_released_by_focus = step_until_button(COG_MOUSE_RIGHT, false);
    }
    // The button the runner's mouse holds goes up again.
    send_input(MOUSEEVENTF_RIGHTUP, 0, 0, 0);
    platform_api->test_step();
    DestroyWindow(own);
    return kept ? 0 : 2;
}

TEST_CHILD(win32_mouse_releases_the_real_button_on_a_focus_move) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fakes();
    int code = run_windowed(body_moving_focus_with_a_button_down);
    if (real_refused) {
        printf("%s\n", foreground_refused);
        return;
    }
    if (foreground_lost) return;
    CHECK_EQ_INT(0, code);
    CHECK(real_held);
    CHECK(real_released_by_focus);
}

TEST(focus_moved_to_another_window_releases_a_sendinput_button_still_down) {
    SKIP_OFF_CI();
    SPAWN_IN_FOREGROUND(win32_mouse_releases_the_real_button_on_a_focus_move);
}

#endif
