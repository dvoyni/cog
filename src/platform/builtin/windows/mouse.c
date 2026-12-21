// Windows' mouse, read in the window procedure into the input snapshot (api.md, Input; architecture.md, Input: Mouse),
// as SDL's and GLFW's Win32 code reads it:
//
// - WM_MOUSEMOVE gives the position in client-area pixels from the top left, and its change from the last position
//   adds up into the delta; the first move after the window opens or the lock goes places the mouse with none. While
//   the lock holds the cursor, the position is held and the delta comes from raw input's WM_INPUT, registered for the
//   window only while the lock is held: the device's own counts, unaccelerated and not stopped by the screen's edge,
//   or for a device that places the pointer, as a remote desktop's does, its change of position in pixels.
// - The left, right and middle buttons' messages, and the X buttons' as back, XBUTTON1, and forward, XBUTTON2. A
//   button going down captures the mouse with SetCapture, so a release outside the window still arrives, and the
//   capture is let go once no button is down.
// - WM_MOUSEWHEEL and WM_MOUSEHWHEEL in notches, their deltas over WHEEL_DELTA, so a precise touchpad's fractions add
//   up: +Y away from the user, +X to the right. Windows does not tell a precise device, so a turn of a fraction of a
//   notch is listed precise.
//
// A focus loss releases the buttons through the shared code, which hears it from the window's report.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

#include <windowsx.h>

// The generic desktop page's mouse, as raw input names devices.
constexpr USHORT usage_page_generic = 0x01, usage_generic_mouse = 0x02;

// The flags of the buttons a mouse message says are down.
constexpr WPARAM button_down_flags = MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2;

static struct {
    bool locked;                              // the lock is held, raw input registered
    bool position_known;                      // a move placed the mouse since the window opened or the lock went
    bool absolute_known;                      // an absolute device placed the pointer since the lock was taken
    int32_t last_absolute_x, last_absolute_y; // its last position, 0 to 65535
} mouse;

static bool read_raw_mouse_system(void *raw_input, cog_windows_raw_mouse *read) {
    RAWINPUT raw;
    UINT size = sizeof raw;
    if (GetRawInputData(raw_input, RID_INPUT, &raw, &size, sizeof raw.header) == (UINT)-1 ||
        raw.header.dwType != RIM_TYPEMOUSE)
        return false;
    *read = (cog_windows_raw_mouse){raw.data.mouse.usFlags, raw.data.mouse.lLastX, raw.data.mouse.lLastY};
    return true;
}

bool (*cog_windows_read_raw_mouse)(void *raw_input, cog_windows_raw_mouse *mouse) = read_raw_mouse_system;

void cog_windows_set_mouse_locked(bool locked) {
    RAWINPUTDEVICE device = {.usUsagePage = usage_page_generic,
                             .usUsage = usage_generic_mouse,
                             .dwFlags = locked ? 0 : RIDEV_REMOVE,
                             .hwndTarget = locked ? cog_windows_window() : nullptr};
    if (!RegisterRawInputDevices(&device, 1, sizeof device) && locked)
        core_api->fail_later("RegisterRawInputDevices failed with error %lu, so the mouse moves no delta while locked",
                       GetLastError());
    mouse.locked = locked;
    mouse.position_known = false;
    mouse.absolute_known = false;
}

static void move(LPARAM lparam) {
    if (mouse.locked) return;
    cog_vec2 position = {(float)GET_X_LPARAM(lparam), (float)GET_Y_LPARAM(lparam)};
    if (mouse.position_known)
        cog_input_mouse_move(position);
    else
        cog_input_mouse_motion(position, (cog_vec2){});
    mouse.position_known = true;
}

static void read_raw_input(LPARAM lparam) {
    cog_windows_raw_mouse raw;
    if (!mouse.locked || !cog_windows_read_raw_mouse((void *)lparam, &raw)) return;
    if (!(raw.flags & MOUSE_MOVE_ABSOLUTE)) {
        cog_input_mouse_delta((cog_vec2){(float)raw.x, (float)raw.y});
        return;
    }
    if (mouse.absolute_known) {
        bool desktop = raw.flags & MOUSE_VIRTUAL_DESKTOP;
        float w = (float)GetSystemMetrics(desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
        float h = (float)GetSystemMetrics(desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
        float moved_x = (float)(raw.x - mouse.last_absolute_x), moved_y = (float)(raw.y - mouse.last_absolute_y);
        cog_input_mouse_delta((cog_vec2){moved_x * w / 65535, moved_y * h / 65535});
    }
    mouse.absolute_known = true;
    mouse.last_absolute_x = raw.x;
    mouse.last_absolute_y = raw.y;
}

// wparam's flags are the buttons down once the message's change is made.
static void press(HWND hwnd, cog_mouse_button button, bool down, WPARAM wparam) {
    cog_input_mouse_button(button, down);
    if (down)
        SetCapture(hwnd);
    else if (!(wparam & button_down_flags) && GetCapture() == hwnd)
        ReleaseCapture();
}

static void press_x_button(HWND hwnd, bool down, WPARAM wparam) {
    switch (GET_XBUTTON_WPARAM(wparam)) {
    case XBUTTON1: press(hwnd, COG_MOUSE_BACK, down, wparam); break;
    case XBUTTON2: press(hwnd, COG_MOUSE_FORWARD, down, wparam); break;
    }
}

// A wheel's message, in notches along axis.
static void scroll(cog_vec2 axis, WPARAM wparam) {
    cog_vec2 notches = cog_vec2_scale(axis, (float)GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA);
    cog_input_mouse_wheel(notches, cog_input_wheel_turned_a_fraction(notches));
}

void cog_windows_receive_mouse(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_MOUSEMOVE: move(lparam); break;
    case WM_INPUT: read_raw_input(lparam); break;
    case WM_LBUTTONDOWN: press(hwnd, COG_MOUSE_LEFT, true, wparam); break;
    case WM_LBUTTONUP: press(hwnd, COG_MOUSE_LEFT, false, wparam); break;
    case WM_RBUTTONDOWN: press(hwnd, COG_MOUSE_RIGHT, true, wparam); break;
    case WM_RBUTTONUP: press(hwnd, COG_MOUSE_RIGHT, false, wparam); break;
    case WM_MBUTTONDOWN: press(hwnd, COG_MOUSE_MIDDLE, true, wparam); break;
    case WM_MBUTTONUP: press(hwnd, COG_MOUSE_MIDDLE, false, wparam); break;
    case WM_XBUTTONDOWN: press_x_button(hwnd, true, wparam); break;
    case WM_XBUTTONUP: press_x_button(hwnd, false, wparam); break;
    case WM_MOUSEWHEEL: scroll((cog_vec2){0, 1}, wparam); break;
    case WM_MOUSEHWHEEL: scroll((cog_vec2){1, 0}, wparam); break;
    }
}
