// Windows' window: one window class and window procedure, the process per-monitor v2 DPI aware before the window
// exists, the window's client area at the size asked in pixels, centred on the primary monitor, its title, minimum
// size, resizability and fullscreen, given the changes the setters asked (architecture.md, Window and Platform code).
// The class takes the executable's own icon, resource 1, which the .rc that cogtool bundle windows writes gives it.
//
// The minimum size answers WM_GETMINMAXINFO, turned from the client area's size to the frame's at the window's DPI,
// and a size asked, or the size the window has as a new minimum comes, is raised to it. Resizability is the sizing
// border and the maximise box, the client area keeping its size. Fullscreen is borderless over the monitor holding the
// window, as SDL's and the Go engine's are, with no change of the display's mode; leaving it gives back the windowed
// style and frame, then the size asked meanwhile, if any. The changes of one frame report the window once, so they
// give one resize at most.
//
// The display reported is the monitor holding the window, read again when the window moves to another monitor or the
// display's mode changes; cog_run reports the primary monitor before any window opens.
//
// The window procedure reports the window's state whenever a message may have changed it, so that the shared code
// records the resize and focus events: the client area's size from WM_SIZE, kept while minimised, so a restore to the
// same size is no resize; focus from activation; the scale as the window's DPI over 96, from WM_DPICHANGED, whose
// suggested rectangle is applied as a resize. WM_CLOSE is recorded as the close event, and the window stays open
// (architecture.md, Window events and lifecycle). Nothing is reported until the window is made and shown, so opening it
// is no resize. After the messages each frame, the touch keyboard's area is read from input_pane.c, reported where it
// changed. Key messages and the layout's changes go to keys.c, WM_CHAR and the IME's composition messages to text.c,
// kept from DefWindowProcW but WM_IME_SETCONTEXT, which goes on without the composition window, and the window menu,
// which Alt or F10 would open and which takes the next key, is refused. The mouse's messages, raw input's WM_INPUT
// among them, go to mouse.c.

#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>

static const wchar_t class_name[] = L"cog";

// The executable's icon, as cogtool bundle windows' .rc names it.
constexpr int icon_resource = 1;

bool cog_windows_class_refused;

static struct {
    HWND hwnd;
    bool reporting; // made and shown, and no changes being applied: messages report the state
    UINT dpi;
    bool focused;
    bool minimized;
    cog_size size; // the client area's, as last seen while not minimised
    bool fullscreen;
    bool resizable;         // as asked
    cog_size min_size;      // as asked; {0, 0} for none
    cog_size kept;          // a size asked and not yet given, as in fullscreen, until out; {0, 0} for none
    RECT windowed_frame;    // the frame the window had as it entered fullscreen
    cog_size windowed_size; // and its client area's size
    HMONITOR monitor;       // the display reported is this monitor's
    cog_rect keyboard_area; // the touch keyboard's, as read at the last frame
} window;

static void report(void) {
    if (!window.reporting) return;
    cog_window_report(&(cog_window_state){
        .size = window.size,
        .fullscreen = window.fullscreen,
        .focused = window.focused,
        .minimized = window.minimized,
        .scale = (float)window.dpi / USER_DEFAULT_SCREEN_DPI,
        .safe_area = {0, 0, (float)window.size.w, (float)window.size.h},
        .keyboard_area = window.keyboard_area,
    });
}

// The frame's size for a client area of size, in pixels, at the window's style and DPI.
static SIZE frame_size(cog_size size) {
    RECT frame = {0, 0, size.w, size.h};
    AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongPtrW(window.hwnd, GWL_STYLE), FALSE,
                             (DWORD)GetWindowLongPtrW(window.hwnd, GWL_EXSTYLE), window.dpi);
    return (SIZE){frame.right - frame.left, frame.bottom - frame.top};
}

static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CLOSE:
        cog_event_record((cog_event){COG_EVENT_CLOSE});
        return 0;
    case WM_SIZE:
        window.minimized = wparam == SIZE_MINIMIZED;
        if (!window.minimized) {
            window.size = (cog_size){LOWORD(lparam), HIWORD(lparam)};
            cog_windows_recentre_cursor_lock();
        }
        report();
        return 0;
    case WM_MOVE:
        cog_windows_recentre_cursor_lock();
        if (window.hwnd && MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != window.monitor)
            cog_windows_report_display();
        return 0;
    case WM_DISPLAYCHANGE:
        cog_windows_report_display();
        break;
    case WM_ACTIVATE:
        // DefWindowProcW gives the activated window the keyboard focus.
        window.focused = LOWORD(wparam) != WA_INACTIVE;
        if (!window.focused) cog_windows_forget_keys();
        report();
        cog_windows_cursor_focus(window.focused);
        break;
    case WM_GETMINMAXINFO:
        if (window.min_size.w && !window.fullscreen) {
            SIZE min = frame_size(window.min_size);
            ((MINMAXINFO *)lparam)->ptMinTrackSize = (POINT){min.cx, min.cy};
        }
        return 0;
    case WM_SETCURSOR:
        // Over the frame, Windows' own resize cursors.
        if (LOWORD(lparam) != HTCLIENT) break;
        cog_windows_set_cursor(cog_windows_cursor_shown());
        return TRUE;
    case WM_DPICHANGED: {
        window.dpi = LOWORD(wparam);
        const RECT *suggested = (const RECT *)lparam;
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        report();
        return 0;
    }
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        // DefWindowProcW still makes Alt+F4 the close command.
        cog_windows_receive_key(message, wparam, lparam);
        break;
    case WM_CHAR:
        cog_windows_receive_char(wparam);
        return 0;
    case WM_IME_SETCONTEXT:
        // IMM32 draws no composition window; the candidates' it still draws.
        lparam &= ~(LPARAM)ISC_SHOWUICOMPOSITIONWINDOW;
        break;
    case WM_IME_STARTCOMPOSITION:
        return 0;
    case WM_IME_COMPOSITION:
        cog_windows_receive_composition(hwnd, lparam);
        return 0;
    case WM_IME_ENDCOMPOSITION:
        cog_input_composition("", 0, 0);
        return 0;
    case WM_SYSCOMMAND:
        // Alt or F10 alone, or Alt with a key, would open the window menu, which takes the next key: refused, as GLFW
        // and SDL refuse it.
        if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_INPUTLANGCHANGE:
        cog_windows_read_labels();
        break;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        cog_windows_receive_mouse(hwnd, message, wparam, lparam);
        // An X button's message is answered TRUE, as Windows asks.
        return message == WM_XBUTTONDOWN || message == WM_XBUTTONUP;
    case WM_INPUT:
        // DefWindowProcW cleans up after it.
        cog_windows_receive_mouse(hwnd, message, wparam, lparam);
        break;
    case WM_PAINT:
        // gfx's surface draws the client area.
        ValidateRect(hwnd, nullptr);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

// Why call failed, as Windows tells it: "<call> failed: <the system's message>", in storage of its own.
static const char *describe_failure(const char *call) {
    static char reason[512];
    DWORD error = GetLastError();
    wchar_t message[256];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
                                  message, sizeof message / sizeof *message, nullptr);
    while (length && (message[length - 1] == L'\r' || message[length - 1] == L'\n' || message[length - 1] == L' '))
        length--;
    int written = snprintf(reason, sizeof reason, "%s failed: ", call);
    int converted = WideCharToMultiByte(CP_UTF8, 0, message, (int)length, reason + written,
                                        (int)sizeof reason - written - 1, nullptr, nullptr);
    if (!converted) converted = snprintf(reason + written, sizeof reason - (size_t)written, "error %lu", error);
    reason[written + converted] = '\0';
    return reason;
}

static void set_title(const char *utf8) {
    int count = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (!count) {
        SetWindowTextW(window.hwnd, L"");
        return;
    }
    wchar_t *wide = core_api->alloc((size_t)count * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, count);
    SetWindowTextW(window.hwnd, wide);
    core_api->free(wide);
}

// Gives the client area size, in pixels, at the window's style and DPI, its frame's top left corner kept in place, a
// change of style applied with it; while minimised, the size the restore gives it.
static void set_client_size(cog_size size) {
    SIZE frame = frame_size(size);
    if (!IsIconic(window.hwnd)) {
        SetWindowPos(window.hwnd, nullptr, 0, 0, frame.cx, frame.cy,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        return;
    }
    WINDOWPLACEMENT placement = {.length = sizeof placement};
    GetWindowPlacement(window.hwnd, &placement);
    placement.rcNormalPosition.right = placement.rcNormalPosition.left + frame.cx;
    placement.rcNormalPosition.bottom = placement.rcNormalPosition.top + frame.cy;
    placement.showCmd = SW_SHOWMINNOACTIVE;
    SetWindowPlacement(window.hwnd, &placement);
}

// Centres the window on the monitor it is on.
static void centre(void) {
    RECT frame;
    GetWindowRect(window.hwnd, &frame);
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(window.hwnd, MONITOR_DEFAULTTOPRIMARY), &monitor);
    RECT work = monitor.rcWork;
    LONG x = work.left + (work.right - work.left - (frame.right - frame.left)) / 2;
    LONG y = work.top + (work.bottom - work.top - (frame.bottom - frame.top)) / 2;
    SetWindowPos(window.hwnd, nullptr, x, y > work.top ? y : work.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Gives the window style, keeping whether it is shown or minimised; a maximised window is maximised no longer, as the
// size that follows sets it, and as the Go engine's fullscreen had it.
static void set_style(DWORD style) {
    LONG_PTR state = GetWindowLongPtrW(window.hwnd, GWL_STYLE) & (WS_VISIBLE | WS_MINIMIZE);
    SetWindowLongPtrW(window.hwnd, GWL_STYLE, (LONG_PTR)style | state);
}

// The windowed style as asked: resizable, with the sizing border and the maximise box, or not.
static DWORD windowed_style(void) {
    return window.resizable ? WS_OVERLAPPEDWINDOW : WS_OVERLAPPEDWINDOW & ~(DWORD)(WS_THICKFRAME | WS_MAXIMIZEBOX);
}

// Out of fullscreen: the windowed style as asked, and the client area at the size kept for it, or at the size it has,
// raised to the minimum either way.
static void fit(void) {
    cog_size size = window.kept.w ? window.kept : window.size;
    window.kept = (cog_size){};
    if (size.w < window.min_size.w) size.w = window.min_size.w;
    if (size.h < window.min_size.h) size.h = window.min_size.h;
    set_style(windowed_style());
    set_client_size(size);
}

// Borderless over the monitor holding the window, the frame kept for leaving.
static void enter_fullscreen(void) {
    GetWindowRect(window.hwnd, &window.windowed_frame);
    window.windowed_size = window.size;
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(window.hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT area = monitor.rcMonitor;
    window.fullscreen = true;
    set_style(WS_POPUP | WS_MINIMIZEBOX);
    SetWindowPos(window.hwnd, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

// The frame the window had back, the client area then fitted to the size it had or the size asked meanwhile.
static void leave_fullscreen(void) {
    window.fullscreen = false;
    set_style(windowed_style());
    RECT frame = window.windowed_frame;
    SetWindowPos(window.hwnd, nullptr, frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (!window.kept.w) window.kept = window.windowed_size;
}

// Applies the changes but the cursor's, reporting the window once they are all applied.
static void apply_changes(const cog_window_changes *changes) {
    bool was_reporting = window.reporting;
    window.reporting = false;
    if (changes->title) set_title(changes->title);
    if (changes->resizable_set) window.resizable = changes->resizable;
    if (changes->min_size.w) window.min_size = changes->min_size;
    if (changes->size.w) window.kept = changes->size;
    if (changes->fullscreen_set && changes->fullscreen != window.fullscreen) {
        if (changes->fullscreen)
            enter_fullscreen();
        else
            leave_fullscreen();
    }
    if (!window.fullscreen && (changes->resizable_set || changes->min_size.w || window.kept.w)) fit();
    window.reporting = was_reporting;
    report();
}

const char *cog_windows_open_window(const cog_window_changes *changes, bool for_test) {
    // Fails, harmlessly, where the executable's manifest or the game made the process DPI aware already.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class = {
        .cbSize = cog_windows_class_refused ? 0 : sizeof window_class,
        .lpfnWndProc = window_procedure,
        .hInstance = instance,
        .hIcon = LoadIconW(instance, MAKEINTRESOURCEW(icon_resource)),
        .hCursor = LoadCursorW(nullptr, IDC_ARROW),
        .lpszClassName = class_name,
    };
    if (!RegisterClassExW(&window_class)) return describe_failure("RegisterClassExW");
    // Made on the primary monitor's work area, at its DPI, and centred there once sized.
    MONITORINFO primary = {.cbSize = sizeof primary};
    GetMonitorInfoW(MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary);
    window.hwnd = CreateWindowExW(0, class_name, L"", WS_OVERLAPPEDWINDOW, primary.rcWork.left, primary.rcWork.top,
                                  CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, instance, nullptr);
    if (!window.hwnd) {
        const char *reason = describe_failure("CreateWindowExW");
        UnregisterClassW(class_name, instance);
        return reason;
    }
    window.dpi = GetDpiForWindow(window.hwnd);
    cog_windows_input_pane_open(window.hwnd);
    if (changes->text_input_area_set)
        cog_windows_set_text_input_area(changes->text_input_area, changes->text_input_caret_x);
    cog_windows_set_text_input(changes->text_input_set ? changes->text_input : COG_TEXT_INPUT_OFF);
    // Centred at its windowed size, which leaving fullscreen gives back.
    cog_window_changes windowed = *changes;
    windowed.fullscreen_set = false;
    apply_changes(&windowed);
    centre();
    if (changes->fullscreen_set)
        apply_changes(&(cog_window_changes){.fullscreen_set = true, .fullscreen = changes->fullscreen});
    ShowWindow(window.hwnd, for_test ? SW_SHOWNOACTIVATE : SW_SHOW);
    window.reporting = true;
    report();
    cog_windows_report_display();
    cog_windows_apply_cursor(changes);
    return nullptr;
}

void cog_windows_apply_window_changes(const cog_window_changes *changes) {
    apply_changes(changes);
    cog_windows_apply_cursor(changes);
    if (changes->text_input_area_set)
        cog_windows_set_text_input_area(changes->text_input_area, changes->text_input_caret_x);
    if (changes->text_input_set) cog_windows_set_text_input(changes->text_input);
}

void cog_windows_pump_messages(void) {
    for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    cog_windows_release_lost_keys();
    cog_rect area = cog_windows_input_pane_area(window.hwnd, window.size, (float)window.dpi / USER_DEFAULT_SCREEN_DPI);
    if (area.x != window.keyboard_area.x || area.y != window.keyboard_area.y || area.w != window.keyboard_area.w ||
        area.h != window.keyboard_area.h) {
        window.keyboard_area = area;
        report();
    }
}

void cog_windows_hide_window(void) {
    cog_windows_cursor_focus(false);
    window.reporting = false;
    ShowWindow(window.hwnd, SW_HIDE);
}

void cog_windows_close_window_now(void) {
    cog_windows_input_pane_close();
    DestroyWindow(window.hwnd);
    UnregisterClassW(class_name, GetModuleHandleW(nullptr));
    window.hwnd = nullptr;
}

void *cog_windows_window(void) {
    return window.hwnd;
}

void cog_windows_report_display(void) {
    HMONITOR monitor = window.hwnd ? MonitorFromWindow(window.hwnd, MONITOR_DEFAULTTONEAREST)
                                   : MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    window.monitor = monitor;
    // The mode's size is in pixels whether or not the process is DPI aware yet.
    MONITORINFOEXW info = {};
    info.cbSize = sizeof info;
    DEVMODEW mode = {.dmSize = sizeof mode};
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info) ||
        !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        cog_display_report(&(cog_display_state){});
        return;
    }
    // A frequency of 0 or 1 is the hardware's default, which Windows does not tell.
    cog_display_report(&(cog_display_state){
        .size = {(int32_t)mode.dmPelsWidth, (int32_t)mode.dmPelsHeight},
        .refresh_rate = mode.dmDisplayFrequency > 1 ? (float)mode.dmDisplayFrequency : 0,
    });
}
