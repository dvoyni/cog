// Windows' window: one window class and window procedure, the process per-monitor v2 DPI aware before the window
// exists, the window's client area at the size asked in pixels, centred on the primary monitor, and its title, given
// the changes the setters asked (architecture.md, Window and Platform code). The class takes the executable's own
// icon, resource 1, which the .rc that cogtool bundle windows writes gives it.
//
// The window procedure reports the window's state whenever a message may have changed it, so that the shared code
// records the resize and focus events: the client area's size from WM_SIZE, kept while minimised, so a restore to the
// same size is no resize; focus from activation; the scale as the window's DPI over 96, from WM_DPICHANGED, whose
// suggested rectangle is applied as a resize. WM_CLOSE is recorded as the close event, and the window stays open
// (architecture.md, Window events and lifecycle). Nothing is reported until the window is made and shown, so opening it
// is no resize. Key messages and the layout's changes go to keys.c, and the window menu, which Alt or F10 would open
// and which takes the next key, is refused.

#include "core/core.h"
#include "platform/platform.h"
#include "platform/windows/win32.h"
#include "cog.h"

#include <stdio.h>

static const wchar_t class_name[] = L"cog";

// The executable's icon, as cogtool bundle windows' .rc names it.
constexpr int icon_resource = 1;

bool cog_windows_class_refused;

static struct {
    HWND hwnd;
    bool reporting; // made and shown: messages report the state
    UINT dpi;
    bool focused;
    bool minimized;
    cog_size size; // the client area's, as last seen while not minimised
} window;

static void report(void) {
    if (!window.reporting) return;
    cog_window_report(&(cog_window_state){
        .size = window.size,
        .focused = window.focused,
        .minimized = window.minimized,
        .scale = (float)window.dpi / USER_DEFAULT_SCREEN_DPI,
        .safe_area = {0, 0, (float)window.size.w, (float)window.size.h},
    });
}

static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CLOSE:
        cog_event_record((cog_event){COG_EVENT_CLOSE});
        return 0;
    case WM_SIZE:
        window.minimized = wparam == SIZE_MINIMIZED;
        if (!window.minimized) window.size = (cog_size){LOWORD(lparam), HIWORD(lparam)};
        report();
        return 0;
    case WM_ACTIVATE:
        // DefWindowProcW gives the activated window the keyboard focus.
        window.focused = LOWORD(wparam) != WA_INACTIVE;
        if (!window.focused) cog_windows_forget_keys();
        report();
        break;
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
    case WM_SYSCOMMAND:
        // Alt or F10 alone, or Alt with a key, would open the window menu, which takes the next key: refused, as GLFW
        // and SDL refuse it.
        if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_INPUTLANGCHANGE:
        cog_windows_read_labels();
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
    wchar_t *wide = cog_alloc((size_t)count * sizeof *wide);
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, count);
    SetWindowTextW(window.hwnd, wide);
    cog_free(wide);
}

// Gives the client area size, in pixels, at the window's DPI, its frame's top left corner kept in place; while
// minimised, the size the restore gives it.
static void set_client_size(cog_size size) {
    RECT frame = {0, 0, size.w, size.h};
    AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongPtrW(window.hwnd, GWL_STYLE), FALSE,
                             (DWORD)GetWindowLongPtrW(window.hwnd, GWL_EXSTYLE), window.dpi);
    LONG w = frame.right - frame.left, h = frame.bottom - frame.top;
    if (!IsIconic(window.hwnd)) {
        SetWindowPos(window.hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    WINDOWPLACEMENT placement = {.length = sizeof placement};
    GetWindowPlacement(window.hwnd, &placement);
    placement.rcNormalPosition.right = placement.rcNormalPosition.left + w;
    placement.rcNormalPosition.bottom = placement.rcNormalPosition.top + h;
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

// Applies the title and the size; the rest of the changes come with their own tickets.
static void apply_changes(const cog_window_changes *changes) {
    if (changes->title) set_title(changes->title);
    if (changes->size.w) set_client_size(changes->size);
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
    apply_changes(changes);
    centre();
    ShowWindow(window.hwnd, for_test ? SW_SHOWNOACTIVATE : SW_SHOW);
    window.reporting = true;
    report();
    return nullptr;
}

void cog_windows_apply_window_changes(const cog_window_changes *changes) {
    apply_changes(changes);
}

void cog_windows_pump_messages(void) {
    for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    cog_windows_release_lost_keys();
}

void cog_windows_close_window_now(void) {
    window.reporting = false;
    DestroyWindow(window.hwnd);
    UnregisterClassW(class_name, GetModuleHandleW(nullptr));
    window.hwnd = nullptr;
}

void *cog_windows_window(void) {
    return window.hwnd;
}
