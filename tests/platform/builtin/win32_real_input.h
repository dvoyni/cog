// What Windows' real-input tests share, those that move the real pointer or send keys with SendInput on CI's
// disposable runner: the foreground taken, and the test skipped where another window takes it mid-test, a window
// described by everything that says what it is and where, the pointer's points checked to be the test window's own,
// and the test window placed where no other window covers them.
//
// Windows refuses a background process the foreground while another process's window has it, as the runner's own
// windows can on windows-11-arm, such as the hosted agent's console or a terminal; nor does it keep the test's window
// raised to HWND_TOPMOST above that one. It gives the foreground to the process that sent the last input
// (SetForegroundWindow's conditions), so the tests send a mouse move of nothing first, and take the foreground for the
// window, which raises it above every application's window.
//
// The shell's own surfaces, such as Start, Search and the screen capture Print Screen opens, sit in a band above
// every application's windows, so the foreground window still lies under them. The test window opens at the work
// area's centre, where Start and Search open too; a test moves it, within the work area, to a place where none of its
// points is covered, and leaves the shell's windows alone. Where no place is free, the check of the first point fails
// the test, printing what covers it.

#pragma once

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <windows.h>

// What a child prints, before the window that took it, where another window takes the foreground from the test's
// window mid-test: the input sent may have gone to that window, so its test skips, as one refused the foreground does.
// Which window takes it is the runner's, not the test's: CI's Windows Terminal on x64, a hidden one of wsl.exe's on
// arm64.
static const char foreground_stolen[] =
    "another window took the foreground mid-test, so the input sent may have gone to it";

// The line of output starting with lead, its length without the line's end in *length; NULL where there is none.
static inline const char *find_line_starting(const char *output, const char *lead, int *length) {
    const char *line = strstr(output, lead);
    if (!line) return nullptr;
    const char *end = strchr(line, '\n');
    *length = end ? (int)(end - line) : (int)strlen(line);
    return line;
}

// Skips the test whose child, ending well, printed foreground_stolen, naming the window that took the foreground.
#define SKIP_WHERE_STOLEN(child)                                                                                       \
    do {                                                                                                               \
        int stolen_length_;                                                                                            \
        const char *stolen_ = find_line_starting((child)->output, foreground_stolen, &stolen_length_);                 \
        if ((child)->exit_code == 0 && stolen_) SKIP("%.*s", stolen_length_, stolen_);                                 \
    } while (0)

// Asks Windows to give window the foreground, having made this process the last input's sender with SendInput's mouse
// move of nothing, which leaves the pointer where it is. Whether it did, the caller reads.
static inline void ask_foreground(HWND window) {
    INPUT input = {.type = INPUT_MOUSE, .mi = {.dwFlags = MOUSEEVENTF_MOVE}};
    SendInput(1, &input, sizeof input);
    SetForegroundWindow(window);
}

// Where a frame of frame_size may go in work: start first, then 5 by 5 places spread over the work area from its top
// left, row by row, the frame wholly inside it where it fits, at its top left where it does not. The first place
// is_free accepts goes into free_place, and true; false where it accepts none.
static inline bool find_free_place(RECT work, SIZE frame_size, POINT start,
                                   bool (*is_free)(POINT top_left, void *payload), void *payload, POINT *free_place) {
    if (is_free(start, payload)) {
        *free_place = start;
        return true;
    }
    constexpr int places_per_side = 5;
    LONG span_x = work.right - work.left - frame_size.cx, span_y = work.bottom - work.top - frame_size.cy;
    int columns = span_x > 0 ? places_per_side : 1, rows = span_y > 0 ? places_per_side : 1;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            POINT place = {work.left + (columns > 1 ? span_x * column / (columns - 1) : 0),
                           work.top + (rows > 1 ? span_y * row / (rows - 1) : 0)};
            if (place.x == start.x && place.y == start.y) continue;
            if (!is_free(place, payload)) continue;
            *free_place = place;
            return true;
        }
    }
    return false;
}

// Writes a wide string into utf8 as UTF-8, cut to fit.
static inline void copy_as_utf8(char *utf8, size_t size, const wchar_t *wide) {
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, (int)size, nullptr, nullptr)) utf8[0] = '\0';
}

// Whether DWM cloaks window, hiding it though it is visible, as it hides the shell's surfaces while they are closed:
// DWM_CLOAKED_APP 1, DWM_CLOAKED_SHELL 2, DWM_CLOAKED_INHERITED 4, 0 for none. DwmGetWindowAttribute is looked up,
// since the tests do not link dwmapi.
static inline DWORD cloaking_of(HWND window) {
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    if (!dwmapi) return 0;
    typedef HRESULT(WINAPI * get_attribute_fn)(HWND, DWORD, void *, DWORD);
    get_attribute_fn get_attribute =
        (get_attribute_fn)(void (*)(void))GetProcAddress(dwmapi, "DwmGetWindowAttribute");
    constexpr DWORD dwmwa_cloaked = 14;
    DWORD cloaked = 0;
    if (get_attribute && get_attribute(window, dwmwa_cloaked, &cloaked, sizeof cloaked) != S_OK) cloaked = 0;
    FreeLibrary(dwmapi);
    return cloaked;
}

// The executable of the process that made window, as a path in UTF-8, or "" where Windows will not say.
static inline void copy_process_image(char *image, size_t size, HWND window) {
    image[0] = '\0';
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (!process) return;
    wchar_t path[MAX_PATH] = L"";
    DWORD length = MAX_PATH;
    if (QueryFullProcessImageNameW(process, 0, path, &length)) copy_as_utf8(image, size, path);
    CloseHandle(process);
}

// Prints window's class, title, frame on the screen, styles, visibility, cloaking and process, after lead, on one
// line; "none" for no window.
static inline void print_window(const char *lead, HWND window) {
    if (!window) {
        printf("%s: none\n", lead);
        return;
    }
    char class_name[256] = "", title[256] = "", image[MAX_PATH * 3] = "";
    GetClassNameA(window, class_name, sizeof class_name);
    wchar_t wide_title[128] = L"";
    GetWindowTextW(window, wide_title, sizeof wide_title / sizeof *wide_title);
    copy_as_utf8(title, sizeof title, wide_title);
    copy_process_image(image, sizeof image, window);
    RECT frame = {};
    GetWindowRect(window, &frame);
    printf("%s: class \"%s\", title \"%s\", frame %ld, %ld to %ld, %ld, style 0x%lx, extended style 0x%lx, %s, "
           "cloaked 0x%lx, process \"%s\"\n",
           lead, class_name, title, frame.left, frame.top, frame.right, frame.bottom,
           (unsigned long)GetWindowLongW(window, GWL_STYLE), (unsigned long)GetWindowLongW(window, GWL_EXSTYLE),
           IsWindowVisible(window) ? "visible" : "hidden", (unsigned long)cloaking_of(window), image);
}

// Whether the last placement found a place where every point it was given lay uncovered.
static bool placement_found_free_place = true;

// Whether client_point of window is window's own to the pointer: true, or false, printing what lies over it, where the
// window, its monitor and work area are, which window has the foreground, and whether a free place was looked for in
// vain, so a failure on CI says what to act on.
static inline bool is_client_point_uncovered(HWND window, POINT client_point) {
    POINT at = client_point;
    ClientToScreen(window, &at);
    HWND window_at_point = WindowFromPoint(at);
    if (window_at_point == window) return true;
    char class_name[256] = "";
    GetClassNameA(window_at_point, class_name, sizeof class_name);
    printf("a window of class \"%s\" lies over the client area's point %ld, %ld, the screen's %ld, %ld\n", class_name,
           client_point.x, client_point.y, at.x, at.y);
    print_window("  the window over it", window_at_point);
    HWND root = GetAncestor(window_at_point, GA_ROOT);
    if (root && root != window_at_point) print_window("  its top-level window", root);
    HWND owner = root ? GetWindow(root, GW_OWNER) : nullptr;
    if (owner) print_window("  that window's owner", owner);
    print_window("  the test's window", window);
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    printf("  its monitor: %ld, %ld to %ld, %ld, work area %ld, %ld to %ld, %ld\n", monitor.rcMonitor.left,
           monitor.rcMonitor.top, monitor.rcMonitor.right, monitor.rcMonitor.bottom, monitor.rcWork.left,
           monitor.rcWork.top, monitor.rcWork.right, monitor.rcWork.bottom);
    print_window("  the foreground window", GetForegroundWindow());
    if (!placement_found_free_place) printf("  no place in the work area left every point the test uses uncovered\n");
    return false;
}

// What a place for the window is checked with: the window, and the client points that must lie uncovered there.
struct client_points_check {
    HWND window;
    const POINT *client_points;
    size_t count;
};

// Moves the window to top_left, keeping its size and its place in the z-order: whether each client point is its own
// to the pointer there.
static inline bool are_client_points_uncovered_at(POINT top_left, void *payload) {
    const struct client_points_check *check = payload;
    SetWindowPos(check->window, nullptr, top_left.x, top_left.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    for (size_t i = 0; i < check->count; i++) {
        POINT at = check->client_points[i];
        ClientToScreen(check->window, &at);
        if (WindowFromPoint(at) != check->window) return false;
    }
    return true;
}

// Asks the foreground for window, raising it above every application's window, and raises it to HWND_TOPMOST where
// Windows keeps it there, then moves it within its monitor's work area to the first place where every one of the count
// client points lies uncovered, keeping it where it is when nothing covers them there. Where no place is free, the
// window goes back where it was, and is_client_point_uncovered's failure says so.
static inline void place_where_uncovered(HWND window, const POINT *client_points, size_t count) {
    ask_foreground(window);
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    RECT frame;
    GetWindowRect(window, &frame);
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    struct client_points_check check = {window, client_points, count};
    POINT start = {frame.left, frame.top}, free_place;
    placement_found_free_place =
        find_free_place(monitor.rcWork, (SIZE){frame.right - frame.left, frame.bottom - frame.top}, start,
                        are_client_points_uncovered_at, &check, &free_place);
    if (!placement_found_free_place) are_client_points_uncovered_at(start, &check);
}
