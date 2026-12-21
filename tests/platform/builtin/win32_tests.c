// Windows' window: cog_run's window opening with gfx's surface and rendering, a windowed test's client area, title and
// clear, and the messages Windows sends turned into the close, resize, focus, minimised and scale the shared code
// records, each sent to the window as the system sends it; a window class that cannot be registered and a surface that
// cannot be made each end the process (api.md, Window, Window events and lifecycle; architecture.md, Main loop, Window,
// Window events and lifecycle, Platform code). cog_run and cog_test_run run once per process, so each test runs its
// body in a child. The window is shown without being activated, and only CI's runner takes the foreground.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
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

// What the callbacks heard, in order, each as a word or two and a space: written on the update's thread, read by the
// body once its step has waited for the update.
static char heard[1024];

static void hear(const char *what) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s ", what);
}

static uint32_t closes_heard;

static void hear_close(void *) {
    closes_heard++;
    hear("close");
}

// The resizes alone, as heard does: the user's own clicks on the window, which it shows, may change its focus.
static char resizes_heard[256];

static void hear_resize(void *, cog_size size) {
    char what[32];
    snprintf(what, sizeof what, "resize %dx%d", (int)size.w, (int)size.h);
    hear(what);
    size_t length = strlen(resizes_heard);
    snprintf(resizes_heard + length, sizeof resizes_heard - length, "%s ", what);
}

static void hear_focus(void *, bool focused) {
    hear(focused ? "focus" : "blur");
}

// The window's state the last update read, and the updates and renders run.
static struct {
    cog_size size;
    bool minimized, focused;
    float scale;
} read_in_update;
static uint64_t updates_run, renders;

static void update_reading(void *) {
    updates_run++;
    read_in_update.size = platform_api->get_window_size();
    read_in_update.minimized = platform_api->is_window_minimized();
    read_in_update.focused = platform_api->has_window_focus();
    read_in_update.scale = platform_api->get_window_scale();
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void count_render(void *, cog_gfx_texture) {
    renders++;
}

// A fake surface, so tests that read no pixels make no GPU device, and the callbacks hearing every event.
static void use_fake_surface_hearing_all(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_render(count_render, nullptr);
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_close(hear_close, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->on_window_focus(hear_focus, nullptr);
}

static HWND cog_window(void) {
    return (HWND)cog_windows_window();
}

// Gives the window's client area size, in pixels, as a user's resize would.
static void resize_client_area(HWND window, int32_t w, int32_t h) {
    RECT frame = {0, 0, w, h};
    AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongPtrW(window, GWL_STYLE), FALSE,
                             (DWORD)GetWindowLongPtrW(window, GWL_EXSTYLE), GetDpiForWindow(window));
    SetWindowPos(window, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static cog_size client_area(HWND window) {
    RECT client;
    GetClientRect(window, &client);
    return (cog_size){client.right, client.bottom};
}

#define CHECK_SIZE(w_expected, h_expected, size)                                                                       \
    do {                                                                                                               \
        cog_size checked = (size);                                                                                     \
        CHECK_EQ_INT(w_expected, checked.w);                                                                           \
        CHECK_EQ_INT(h_expected, checked.h);                                                                           \
    } while (0)

// cog_run: windowless without a setter, then with one, a window rendering through gfx's surface.

static void update_windowless(void *) {
    updates++;
    if (platform_api->is_window_created() || cog_windows_window()) hear("window");
    if (updates == 15) platform_api->quit();
}

TEST_CHILD(win32_runs_windowless) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_windowless, nullptr);
    cog_run();
    CHECK_EQ_STR("", heard);
}

TEST(without_a_window_setter_cog_run_makes_no_window) {
    struct test_child child;
    SPAWN(win32_runs_windowless, &child);
    check_child(&child);
}

// Waits for its renders with no time limit, since making the GPU device can take seconds on a busy machine.
constexpr uint64_t renders_wanted = 30;
static uint64_t renders_counted; // an atomic
static bool render_errors;

static void render_clearing_and_counting(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    gfx_api->pass_end();
    render_errors |= *core_api->get_last_error() != 0;
    __atomic_fetch_add(&renders_counted, 1, __ATOMIC_RELEASE);
}

static void update_until_rendered(void *) {
    if (updates++ == 0) platform_api->set_window_title("cog");
    if (__atomic_load_n(&renders_counted, __ATOMIC_ACQUIRE) >= renders_wanted) platform_api->quit();
}

TEST_CHILD(win32_renders_through_the_surface) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_until_rendered, nullptr);
    platform_api->on_render(render_clearing_and_counting, nullptr);
    cog_run();
    CHECK(__atomic_load_n(&renders_counted, __ATOMIC_ACQUIRE) >= renders_wanted);
    CHECK(!render_errors);
}

TEST(a_window_setter_opens_the_window_and_cog_run_renders_into_its_surface_without_errors) {
    struct test_child child;
    SPAWN(win32_renders_through_the_surface, &child);
    check_child(&child);
}

// A windowed test: the client area at the size set, the title as set, and a clear read back at probe points.

static const char title[] = "cog — café ✓ 日本";
static const wchar_t title_wide[] = L"cog — café ✓ 日本";

static void render_clearing_and_reading(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0.25f, 0.5f, 0.75f, 1}}});
    gfx_api->pass_end();
    render_errors |= *core_api->get_last_error() != 0;
    probe_read(target);
}

static wchar_t title_shown[64];
static cog_size client_shown, client_set;
static cog_platform_info info_with_window;

static void probe_the_clear(void) {
    uint8_t b = srgb_byte(0.75), g = srgb_byte(0.5), r = srgb_byte(0.25);
    bool bgra = gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB;
    uint8_t first = bgra ? b : r, third = bgra ? r : b;
    PROBE({0, 0, {first, g, third, 255}, 1}, {639, 0, {first, g, third, 255}, 1}, {320, 240, {first, g, third, 255}, 1},
          {0, 479, {first, g, third, 255}, 1}, {639, 479, {first, g, third, 255}, 1});
}

static int body_titling_sizing_and_clearing(void *) {
    client_shown = client_area(cog_window());
    platform_api->set_window_title(title);
    platform_api->set_window_size((cog_size){640, 480});
    platform_api->test_step();
    GetWindowTextW(cog_window(), title_shown, sizeof title_shown / sizeof *title_shown);
    client_set = client_area(cog_window());
    info_with_window = platform_api->get_platform_info();
    probe_the_clear();
    return 0;
}

TEST_CHILD(win32_titles_sizes_and_clears) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_render(render_clearing_and_reading, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_titling_sizing_and_clearing, nullptr));
    CHECK_SIZE(320, 240, client_shown);
    CHECK_SIZE(640, 480, client_set);
    CHECK_SIZE(640, 480, read_in_update.size);
    CHECK(wcscmp(title_wide, title_shown) == 0);
    CHECK(!render_errors);
    // With the window, the GPU device exists, so the GPU's fields are filled, and no string is NULL.
    const char *strings[] = {info_with_window.os_name,     info_with_window.os_version, info_with_window.device_vendor,
                             info_with_window.device_name, info_with_window.cpu_name,   info_with_window.gpu_vendor,
                             info_with_window.gpu_name,    info_with_window.locale};
    for (size_t i = 0; i < sizeof strings / sizeof *strings; i++) CHECK(strings[i]);
    CHECK(*info_with_window.gpu_name);
}

TEST(a_windowed_tests_client_area_has_the_size_set_in_pixels_its_title_reads_back_a_clear_reads_back_and_the_gpu_is_named) {
    struct test_child child;
    SPAWN(win32_titles_sizes_and_clears, &child);
    check_child(&child);
}

// Close: WM_SYSCOMMAND's SC_CLOSE, as the close button and Alt+F4 send it.

static bool steps_after_close[2];

static int body_closing(void *) {
    platform_api->test_step();
    SendMessageW(cog_window(), WM_SYSCOMMAND, SC_CLOSE, 0);
    steps_after_close[0] = platform_api->test_step();
    platform_api->on_window_close(nullptr, nullptr);
    SendMessageW(cog_window(), WM_SYSCOMMAND, SC_CLOSE, 0);
    steps_after_close[1] = platform_api->test_step();
    return 0;
}

TEST_CHILD(win32_closes) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface_hearing_all();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_closing, nullptr));
    CHECK(steps_after_close[0]);
    CHECK(!steps_after_close[1]);
    CHECK_EQ_UINT(1, closes_heard);
}

TEST(sc_close_only_calls_the_close_callback_where_one_is_set_and_without_one_makes_the_step_return_false) {
    struct test_child child;
    SPAWN(win32_closes, &child);
    check_child(&child);
}

// Resize, minimise and restore, through SetWindowPos and ShowWindow on the window, not activating it.

static char resizes_after_resize[256], resizes_after_restore[256];
static cog_size resized_read;
static bool minimized_read, restored_read;
static uint64_t updates_minimised, renders_minimised, renders_restored;

static int body_resizing_and_minimising(void *) {
    platform_api->test_step();
    resize_client_area(cog_window(), 400, 300);
    platform_api->test_step();
    snprintf(resizes_after_resize, sizeof resizes_after_resize, "%s", resizes_heard);
    resized_read = read_in_update.size;

    ShowWindow(cog_window(), SW_SHOWMINNOACTIVE);
    uint64_t updates_at = updates_run, renders_at = renders;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    minimized_read = read_in_update.minimized;
    updates_minimised = updates_run - updates_at;
    renders_minimised = renders - renders_at;

    ShowWindow(cog_window(), SW_SHOWNOACTIVATE);
    renders_at = renders;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    restored_read = !read_in_update.minimized;
    renders_restored = renders - renders_at;
    snprintf(resizes_after_restore, sizeof resizes_after_restore, "%s", resizes_heard);
    return 0;
}

TEST_CHILD(win32_resizes_and_minimises) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface_hearing_all();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_resizing_and_minimising, nullptr));
    CHECK_EQ_STR("resize 400x300 ", resizes_after_resize);
    CHECK_SIZE(400, 300, resized_read);
    CHECK(minimized_read);
    CHECK_EQ_UINT(3, updates_minimised);
    CHECK_EQ_UINT(0, renders_minimised);
    CHECK(restored_read);
    CHECK_EQ_UINT(3, renders_restored);
    CHECK_EQ_STR("resize 400x300 ", resizes_after_restore);
}

TEST(setwindowpos_gives_one_resize_a_minimise_stops_render_while_updates_go_on_and_the_restore_gives_no_resize) {
    struct test_child child;
    SPAWN(win32_resizes_and_minimises, &child);
    check_child(&child);
}

// Scale: the DPI over 96, and WM_DPICHANGED as Windows sends it, with the new DPI and its suggested rectangle.

static float scale_at_open, scale_after_change;
static UINT dpi_at_open;
static cog_size size_after_change;

static int body_changing_dpi(void *) {
    platform_api->test_step();
    dpi_at_open = GetDpiForWindow(cog_window());
    scale_at_open = read_in_update.scale;
    RECT suggested = {0, 0, 500, 350};
    AdjustWindowRectExForDpi(&suggested, (DWORD)GetWindowLongPtrW(cog_window(), GWL_STYLE), FALSE,
                             (DWORD)GetWindowLongPtrW(cog_window(), GWL_EXSTYLE), dpi_at_open);
    RECT frame;
    GetWindowRect(cog_window(), &frame);
    OffsetRect(&suggested, frame.left - suggested.left, frame.top - suggested.top);
    UINT doubled = dpi_at_open * 2;
    SendMessageW(cog_window(), WM_DPICHANGED, MAKEWPARAM(doubled, doubled), (LPARAM)&suggested);
    platform_api->test_step();
    scale_after_change = read_in_update.scale;
    size_after_change = read_in_update.size;
    return 0;
}

TEST_CHILD(win32_changes_dpi) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface_hearing_all();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_changing_dpi, nullptr));
    CHECK(dpi_at_open >= USER_DEFAULT_SCREEN_DPI);
    CHECK_EQ_FLOAT((float)dpi_at_open / USER_DEFAULT_SCREEN_DPI, scale_at_open, 0);
    CHECK_EQ_FLOAT(2 * scale_at_open, scale_after_change, 0);
    CHECK_SIZE(500, 350, size_after_change);
    CHECK_EQ_STR("resize 500x350 ", resizes_heard);
}

TEST(the_scale_is_the_dpi_over_96_and_wm_dpichanged_gives_its_scale_and_its_rectangle_as_one_resize) {
    struct test_child child;
    SPAWN(win32_changes_dpi, &child);
    check_child(&child);
}

// Focus from activation: WM_ACTIVATE as Windows sends it, and on CI's runner, where the test may take the foreground,
// the activation of a window of the test's own and of cog's again.

static int body_sending_activation(void *) {
    platform_api->test_step();
    SendMessageW(cog_window(), WM_ACTIVATE, WA_ACTIVE, 0);
    platform_api->test_step();
    SendMessageW(cog_window(), WM_ACTIVATE, WA_INACTIVE, 0);
    platform_api->test_step();
    return 0;
}

TEST_CHILD(win32_hears_activation) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface_hearing_all();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_sending_activation, nullptr));
    CHECK_EQ_STR("focus blur ", heard);
}

TEST(wm_activate_gives_a_focus_gain_and_wa_inactive_a_loss) {
    struct test_child child;
    SPAWN(win32_hears_activation, &child);
    check_child(&child);
}

static const char *foreground_refused; // why the test could not take the foreground, if it could not
static bool foreground_lost;           // whether another window took it mid-test
static char heard_activating_cog[64], heard_activating_own[64], heard_activating_cog_again[64];

// Steps with no limit until the update reads focus as wanted, which the activation brings in its own time, for as long
// as activated_window keeps the foreground. Where another window takes it first, prints foreground_stolen and which,
// so the test skips; where the engine quits first, prints which window has it.
static void step_until_focus(bool focused, HWND activated_window) {
    while (read_in_update.focused != focused && GetForegroundWindow() == activated_window && platform_api->test_step()) {}
    if (read_in_update.focused == focused) return;
    foreground_lost = GetForegroundWindow() != activated_window;
    print_window(foreground_lost ? foreground_stolen
                 : focused       ? "the focus never came; the foreground window"
                                 : "the focus never left; the foreground window",
                 GetForegroundWindow());
}

static int body_activating_windows(void *) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW), .lpfnWndProc = DefWindowProcW,
                                    .hInstance = instance, .lpszClassName = L"cog test's own"});
    HWND own = CreateWindowExW(0, L"cog test's own", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr,
                               instance, nullptr);
    ShowWindow(own, SW_SHOWNOACTIVATE);
    ask_foreground(cog_window());
    platform_api->test_step();
    if (GetForegroundWindow() != cog_window()) {
        foreground_refused = "Windows refuses the foreground to this process, so its windows cannot be activated";
        DestroyWindow(own);
        return 0;
    }
    step_until_focus(true, cog_window());
    snprintf(heard_activating_cog, sizeof heard_activating_cog, "%s", heard);
    heard[0] = '\0';
    SetForegroundWindow(own);
    step_until_focus(false, own);
    snprintf(heard_activating_own, sizeof heard_activating_own, "%s", heard);
    heard[0] = '\0';
    ask_foreground(cog_window());
    step_until_focus(true, cog_window());
    snprintf(heard_activating_cog_again, sizeof heard_activating_cog_again, "%s", heard);
    DestroyWindow(own);
    return 0;
}

TEST_CHILD(win32_activates_windows) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface_hearing_all();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_activating_windows, nullptr));
    if (foreground_refused) {
        printf("%s\n", foreground_refused);
        return;
    }
    if (foreground_lost) return;
    CHECK_EQ_STR("focus ", heard_activating_cog);
    CHECK_EQ_STR("blur ", heard_activating_own);
    CHECK_EQ_STR("focus ", heard_activating_cog_again);
}

TEST(activating_a_window_of_the_tests_own_gives_a_focus_loss_and_activating_cogs_again_a_gain) {
    if (!on_github_actions()) SKIP("taking the foreground from the user's windows is left to CI's runner");
    struct test_child child;
    SPAWN(win32_activates_windows, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *refused = strstr(child.output, "Windows refuses the foreground");
    if (refused) SKIP("%s", "Windows refuses the foreground to this process, so its windows cannot be activated");
    SKIP_WHERE_STOLEN(&child);
    check_child(&child);
}

// What cannot be made ends the process.

TEST_CHILD(win32_fails_to_register_the_class) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_windows_class_refused = true;
    platform_api->set_window_title("cog");
    cog_run();
}

TEST(a_window_class_that_fails_to_register_logs_why_and_exits_with_1) {
    struct test_child child;
    SPAWN(win32_fails_to_register_the_class, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: RegisterClassExW failed: "));
}

TEST_CHILD(win32_fails_to_make_the_surface) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_gfx_surface_failure = "forced by a test";
    platform_api->set_window_title("cog");
    cog_run();
}

TEST(a_surface_that_cannot_be_made_logs_why_and_exits_with_1) {
    struct test_child child;
    SPAWN(win32_fails_to_make_the_surface, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window's surface cannot be made: forced by a test\n"));
}

#endif
