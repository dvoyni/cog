// Linux's X11 window: windowless without DISPLAY, and the window refused without DISPLAY or libX11.so.6; then, under an
// X server, the window's size, title and class read through the test's own connection, a clear read back, the close
// request, a resize, minimising under a window manager and focus without one, the scale from the root's resources,
// WM_NORMAL_HINTS, fullscreen under a window manager, the cursor's shapes and lock, and the display (api.md, Window,
// Window events and lifecycle; architecture.md, Window, Window events and lifecycle, Platform code and Testing).
// cog_run and cog_test_run run once per process, so each test runs its body in a child.
//
// The test's connection and cog's are two clients of the server: a request of the test's has been done once the test's
// XSync returns, and cog_x11_sync then reads every event it gave cog's, for the next step to take. Where a window
// manager acts on a request, as on a minimise, the test steps until the state changes, with no time limit.
//
// Each child unsets WAYLAND_DISPLAY, so its window is X11's under a Wayland compositor too.

// unsetenv and usleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "bundle_icons.h"
#include "gfx/builtin/gfx.h"
#include "platform/builtin/linux/x11.h"
#include "gfx/builtin/probe.h"

#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Without DISPLAY: a run with no window setter never opens a display, and one with a setter cannot open the window.

static uint64_t updates_without_display;
static cog_display_state display_without_display;

static void update_windowless(void *) {
    display_without_display = (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
    if (++updates_without_display == 15) platform_api->quit();
}

TEST_CHILD(x11_runs_windowless_without_display) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("DISPLAY");
    platform_api->on_update(update_windowless, nullptr);
    cog_run();
    CHECK_EQ_UINT(15, updates_without_display);
    CHECK_EQ_INT(0, display_without_display.size.w);
    CHECK_EQ_INT(0, display_without_display.size.h);
    CHECK_EQ_FLOAT(0, display_without_display.refresh_rate, 0);
}

TEST(without_display_an_x11_run_with_no_window_setter_updates_reads_a_display_of_0_and_exits_normally) {
    struct test_child child;
    SPAWN(x11_runs_windowless_without_display, &child);
    check_child(&child);
}

TEST_CHILD(x11_refuses_the_window_without_display) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("DISPLAY");
    platform_api->set_window_title("cog");
    cog_run();
}

TEST(without_display_an_x11_window_setter_logs_that_no_display_opened_and_exits_with_1) {
    struct test_child child;
    SPAWN(x11_refuses_the_window_without_display, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: Wayland: WAYLAND_DISPLAY is not set; X11: "
                               "no X11 display: DISPLAY is not set\n"));
}

TEST_CHILD(x11_refuses_the_window_without_libx11) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    cog_xlib_library = "libcog-test-no-such-library.so.6";
    platform_api->set_window_title("cog");
    cog_run();
}

TEST(without_libx11_a_window_setter_logs_that_it_could_not_be_loaded_and_exits_with_1) {
    struct test_child child;
    SPAWN(x11_refuses_the_window_without_libx11, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: Wayland: WAYLAND_DISPLAY is not set; X11: "
                               "libcog-test-no-such-library.so.6 could not be loaded: "));
}

// Under an X server: the test's own connection.

static Display *test_connection;

static void close_test_connection(void) {
    cog_xlib.XCloseDisplay(test_connection);
    test_connection = nullptr;
}

// Why no X11 window can open here, NULL when one can; otherwise the test's connection is open. It stays open until the
// program ends: an X server resets as its last client leaves, refusing the clients that connect meanwhile, so a
// connection opened as a child's ends could find it resetting.
static const char *why_no_x11_display(void) {
    const char *why = cog_xlib_load();
    if (why) return why;
    const char *name = getenv("DISPLAY");
    if (!name || !*name) return "DISPLAY is not set, so no X11 window can open";
    if (!test_connection) test_connection = cog_xlib.XOpenDisplay(nullptr);
    if (!test_connection) return "the X11 display does not open, so no X11 window can";
    return nullptr;
}

#define SKIP_WITHOUT_X11_DISPLAY()                                                                                     \
    do {                                                                                                               \
        const char *no_display_ = why_no_x11_display();                                                                \
        if (no_display_) SKIP("%s", no_display_);                                                                      \
    } while (0)

// The child's own connection, opened as its body starts, while the engine's window is open.
static void open_test_connection(void) {
    test_connection = cog_xlib.XOpenDisplay(nullptr);
}

// The test's requests done, and every event they gave cog's connection read, for the next step to take.
static void sync_both(void) {
    cog_xlib.XSync(test_connection, False);
    cog_x11_sync();
}

// of's property of type, through the test's connection: its items, which XFree frees, and their count; NULL for none.
static unsigned char *read_items(Window of, Atom property, Atom type, unsigned long *count) {
    Atom given_type;
    int format;
    unsigned long after;
    unsigned char *items = nullptr;
    *count = 0;
    if (cog_xlib.XGetWindowProperty(test_connection, of, property, 0, 1L << 22, False, type, &given_type, &format,
                                    count, &after, &items) != Success)
        return nullptr;
    if (items && given_type != type) {
        cog_xlib.XFree(items);
        return nullptr;
    }
    return items;
}

// The window's property of type, as bytes, cut to fit text, "" for none.
static void read_text_property(Atom property, Atom type, char *text, size_t size) {
    unsigned long count;
    unsigned char *items = read_items(cog_x11_window(), property, type, &count);
    size_t length = items ? (count < size - 1 ? count : size - 1) : 0;
    if (items) memcpy(text, items, length);
    text[length] = '\0';
    if (items) cog_xlib.XFree(items);
}

static cog_size read_x11_size(void) {
    XWindowAttributes attributes;
    cog_xlib.XGetWindowAttributes(test_connection, cog_x11_window(), &attributes);
    return (cog_size){attributes.width, attributes.height};
}

// What the callbacks heard, in order, each as a word or two and a space, and what each update read.
static char heard[512];
static uint64_t updates_read;

static void hear(const char *what) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s ", what);
}

static void hear_resize(void *, cog_size size) {
    char what[32];
    snprintf(what, sizeof what, "resize %dx%d", (int)size.w, (int)size.h);
    hear(what);
}

static void hear_focus(void *, bool focused) {
    hear(focused ? "focus" : "blur");
}

static struct {
    cog_size size;
    bool focused, minimized, fullscreen, cursor_locked;
    float scale;
    cog_display_state display;
} read_in_update;

static void update_reading(void *) {
    updates_read++;
    read_in_update.size = platform_api->get_window_size();
    read_in_update.focused = platform_api->has_window_focus();
    read_in_update.minimized = platform_api->is_window_minimized();
    read_in_update.fullscreen = platform_api->is_window_fullscreen();
    read_in_update.cursor_locked = platform_api->is_cursor_locked();
    read_in_update.scale = platform_api->get_window_scale();
    read_in_update.display = (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
}

// A fake surface, so tests that read no pixels make no GPU device, and the renders it counts.
static uint64_t renders;

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void count_render(void *, cog_gfx_texture) {
    renders++;
}

static void use_fake_surface(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_render(count_render, nullptr);
}

// Steps, the test's requests synced first, until done reads true, giving the window manager time between steps where
// one acts: false if the engine quits first.
static bool step_until(bool (*done)(void)) {
    while (true) {
        sync_both();
        if (!platform_api->test_step()) return false;
        if (done()) return true;
        usleep(1000);
    }
}

static bool is_resized_to_400_by_300(void) {
    return read_in_update.size.w == 400 && read_in_update.size.h == 300;
}

// The title, size and class, read through the test's connection, then a title and a size set from the body.

static const char title[] = "cog — тест ✓";
static cog_size opened_size, resized_size, resized_read_in_update;
static char net_wm_name[64], wm_name[64], wm_class[64], retitled[64];

static int body_reading_the_properties(void *) {
    open_test_connection();
    platform_api->test_step();
    opened_size = read_x11_size();
    Atom utf8_string = cog_xlib.XInternAtom(test_connection, "UTF8_STRING", False);
    Atom net_wm_name_property = cog_xlib.XInternAtom(test_connection, "_NET_WM_NAME", False);
    read_text_property(net_wm_name_property, utf8_string, net_wm_name, sizeof net_wm_name);
    read_text_property(XA_WM_NAME, utf8_string, wm_name, sizeof wm_name);
    // WM_CLASS is its name and its class, each terminated.
    read_text_property(XA_WM_CLASS, XA_STRING, wm_class, sizeof wm_class);
    wm_class[strlen(wm_class)] = ' ';

    platform_api->set_window_title("second");
    platform_api->set_window_size((cog_size){400, 300});
    if (!step_until(is_resized_to_400_by_300)) return 1;
    resized_read_in_update = read_in_update.size;
    resized_size = read_x11_size();
    read_text_property(net_wm_name_property, utf8_string, retitled, sizeof retitled);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_shows_the_properties) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    platform_api->set_window_title(title);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_properties, nullptr));
    CHECK_EQ_INT(320, opened_size.w);
    CHECK_EQ_INT(240, opened_size.h);
    CHECK_EQ_STR(title, net_wm_name);
    CHECK_EQ_STR(title, wm_name);
    CHECK_EQ_STR("test-platform test-platform", wm_class);
    CHECK_EQ_STR("second", retitled);
    CHECK_EQ_INT(400, resized_size.w);
    CHECK_EQ_INT(300, resized_size.h);
    CHECK_EQ_INT(400, resized_read_in_update.w);
    CHECK_EQ_INT(300, resized_read_in_update.h);
}

TEST(the_x11_windows_size_utf8_title_and_class_read_through_another_connection_are_what_was_set) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_shows_the_properties, &child);
    check_child(&child);
}

// The icon: what the bundle has beside the executable, read through the test's connection, each size's width and the
// colour of its first pixel, ARGB.

static struct {
    size_t count;
    unsigned long sizes[8], pixels[8];
} icons_read;

static int body_reading_the_icon(void *) {
    open_test_connection();
    platform_api->test_step();
    unsigned long count;
    unsigned char *property = read_items(cog_x11_window(), cog_xlib.XInternAtom(test_connection, "_NET_WM_ICON", False),
                                         XA_CARDINAL, &count);
    const unsigned long *items = (const unsigned long *)property;
    for (unsigned long at = 0; at < count && icons_read.count < 8; at += 2 + items[at] * items[at + 1]) {
        icons_read.sizes[icons_read.count] = items[at];
        icons_read.pixels[icons_read.count++] = items[at + 2] & 0xffffffff;
    }
    if (property) cog_xlib.XFree(property);
    close_test_connection();
    return 0;
}

static void run_reading_the_icon(void) {
    unsetenv("WAYLAND_DISPLAY");
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_icon, nullptr));
}

TEST_CHILD(x11_wears_the_bundles_icons) {
    cog_plugin_register_builtins();
    test_get_apis();
    put_icons();
    run_reading_the_icon();
    CHECK_EQ_UINT(3, icons_read.count);
    CHECK_EQ_UINT(16, icons_read.sizes[0]);
    CHECK_EQ_UINT(0xff0a141e, icons_read.pixels[0]);
    CHECK_EQ_UINT(24, icons_read.sizes[1]);
    CHECK_EQ_UINT(0x80c86432, icons_read.pixels[1]);
    CHECK_EQ_UINT(256, icons_read.sizes[2]);
    CHECK_EQ_UINT(0xff0a141e, icons_read.pixels[2]);
}

TEST(the_x11_window_wears_the_icons_beside_the_executable_whatever_the_current_folder) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_wears_the_bundles_icons, &child);
    check_child(&child);
}

static long refuse_large_requests(Display *) {
    return 0;
}

TEST_CHILD(x11_wears_the_icons_that_fit) {
    cog_plugin_register_builtins();
    test_get_apis();
    put_icons();
    cog_xlib_load();
    cog_xlib.XExtendedMaxRequestSize = refuse_large_requests;
    run_reading_the_icon();
    CHECK_EQ_UINT(2, icons_read.count);
    CHECK_EQ_UINT(24, icons_read.sizes[1]);
}

TEST(on_an_x11_server_without_large_requests_the_window_wears_the_icons_that_fit_one) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_wears_the_icons_that_fit, &child);
    check_child(&child);
}

TEST_CHILD(x11_does_without_broken_icons) {
    cog_plugin_register_builtins();
    test_get_apis();
    put_icons();
    // One cut short, one of another size than its folder's, one that is a folder.
    put_icon(16, (cog_bytes){translucent_png, sizeof translucent_png / 2});
    put_icon(32, COG_BYTES(translucent_png));
    put_file(exe_folder, "icons/hicolor/48x48/apps/test-platform.png/file", "");
    run_reading_the_icon();
    CHECK_EQ_UINT(2, icons_read.count);
    CHECK_EQ_UINT(24, icons_read.sizes[0]);
    CHECK_EQ_UINT(256, icons_read.sizes[1]);
}

TEST(a_broken_icon_beside_the_executable_is_left_out_with_a_warning_and_the_x11_window_opens_with_the_others) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_does_without_broken_icons, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "WARN: cog_run: the window does without its icon of 16 pixels, "));
    CHECK(strstr(child.output, "32x32/apps/test-platform.png: the PNG is 24 x 24 pixels\n"));
    CHECK(strstr(child.output, "48x48/apps/test-platform.png: "));
}

// The window's surface, on the GPU, cleared to red and read back at probe points.

static void render_clearing_red(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    gfx_api->pass_end();
    probe_read(target);
}

static void check_cleared_red(void) {
    // Red in the screen format's byte order.
    uint8_t r = 255, b = 0;
    if (gfx_api->get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB) r = 0, b = 255;
    PROBE({0, 0, {r, 0, b, 255}}, {319, 0, {r, 0, b, 255}}, {0, 239, {r, 0, b, 255}}, {319, 239, {r, 0, b, 255}},
          {160, 120, {r, 0, b, 255}});
}

static int body_clearing(void *) {
    platform_api->test_step();
    check_cleared_red();
    return 0;
}

TEST_CHILD(x11_reads_the_cleared_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_render(render_clearing_red, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_clearing, nullptr));
}

TEST(the_x11_windows_vulkan_surface_cleared_to_red_reads_back_red_at_probe_points) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_reads_the_cleared_window, &child);
    check_child(&child);
}

// WM_DELETE_WINDOW from the test: the close event, quitting without a callback.

static void send_delete_window(void) {
    XEvent event = {.xclient = {
                        .type = ClientMessage,
                        .window = cog_x11_window(),
                        .message_type = cog_xlib.XInternAtom(test_connection, "WM_PROTOCOLS", False),
                        .format = 32,
                        .data.l = {(long)cog_xlib.XInternAtom(test_connection, "WM_DELETE_WINDOW", False), CurrentTime},
                    }};
    // With no event mask, the event goes to the window's own client.
    cog_xlib.XSendEvent(test_connection, cog_x11_window(), False, NoEventMask, &event);
    sync_both();
}

static uint64_t closes;
static bool steps_on_close[2], step_without_callback;

static void count_close(void *) {
    closes++;
}

static int body_closing(void *) {
    open_test_connection();
    platform_api->test_step();
    platform_api->on_window_close(count_close, nullptr);
    send_delete_window();
    steps_on_close[0] = platform_api->test_step();
    send_delete_window();
    steps_on_close[1] = platform_api->test_step();
    platform_api->on_window_close(nullptr, nullptr);
    send_delete_window();
    step_without_callback = platform_api->test_step();
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_closes_on_wm_delete_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_closing, nullptr));
    CHECK(steps_on_close[0]);
    CHECK(steps_on_close[1]);
    CHECK_EQ_UINT(2, closes);
    CHECK(!step_without_callback);
}

TEST(wm_delete_window_to_the_x11_window_calls_only_the_close_callback_set_and_without_one_ends_the_steps) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_closes_on_wm_delete_window, &child);
    check_child(&child);
}

// Under cog_run, with gfx's surface: the window a title set from an update opens renders, and WM_DELETE_WINDOW ends
// the run.

static uint64_t renders_in_run;

static void render_counting(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}});
    gfx_api->pass_end();
    __atomic_fetch_add(&renders_in_run, 1, __ATOMIC_RELEASE);
}

static void close_from_the_main_thread(void *) {
    open_test_connection();
    send_delete_window();
    close_test_connection();
}

static void update_closing_once_rendered(void *) {
    static bool asked;
    if (++updates == 1) platform_api->set_window_title("cog");
    if (asked || !__atomic_load_n(&renders_in_run, __ATOMIC_ACQUIRE)) return;
    asked = true;
    platform_loop_queue(close_from_the_main_thread, nullptr, 0);
}

TEST_CHILD(x11_run_ends_on_wm_delete_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_closing_once_rendered, nullptr);
    platform_api->on_render(render_counting, nullptr);
    cog_run();
    CHECK(renders_in_run > 0);
}

TEST(under_cog_run_the_x11_window_renders_through_its_vulkan_surface_and_wm_delete_window_ends_the_run) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_run_ends_on_wm_delete_window, &child);
    check_child(&child);
}

// XResizeWindow from the test gives one resize. Under a window manager the window may have been resized before it was
// mapped, which cog_test_run waits for: the X server may give this child's window the id the last test's window had,
// and the window manager, letting that one go, act on this one. So what is heard counts from the test's resize.

static char heard_resizing[64];

static int body_resizing(void *) {
    open_test_connection();
    platform_api->test_step();
    heard[0] = '\0';
    cog_xlib.XResizeWindow(test_connection, cog_x11_window(), 400, 300);
    if (!step_until(is_resized_to_400_by_300)) return 1;
    for (int i = 0; i < 2; i++) {
        sync_both();
        platform_api->test_step();
    }
    snprintf(heard_resizing, sizeof heard_resizing, "%s", heard);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_resizes) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_resizing, nullptr));
    CHECK_EQ_STR("resize 400x300 ", heard_resizing);
}

TEST(xresizewindow_on_the_x11_window_gives_one_resize) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_resizes, &child);
    check_child(&child);
}

// Under a window manager, XIconifyWindow minimises: render stops and updates go on; activating the window restores it,
// as a taskbar does, through _NET_ACTIVE_WINDOW from a pager. Mapping it again would not do under every window manager:
// Cinnamon's keeps a minimised window mapped, so XMapWindow maps nothing and no MapRequest reaches it.

static bool is_minimized(void) {
    return read_in_update.minimized;
}

static bool is_restored(void) {
    return !read_in_update.minimized;
}

static uint64_t renders_while_minimised, updates_while_minimised, renders_restored;

// _NET_ACTIVE_WINDOW for the window, from a pager (source 2), to the root, where the window manager reads it.
static void activate_from_a_pager(void) {
    Window root = DefaultRootWindow(test_connection);
    XEvent event = {.xclient = {
                        .type = ClientMessage,
                        .window = cog_x11_window(),
                        .message_type = cog_xlib.XInternAtom(test_connection, "_NET_ACTIVE_WINDOW", False),
                        .format = 32,
                        .data.l = {2, CurrentTime},
                    }};
    cog_xlib.XSendEvent(test_connection, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &event);
    cog_xlib.XFlush(test_connection);
}

static int body_minimising(void *) {
    open_test_connection();
    platform_api->test_step();
    cog_xlib.XIconifyWindow(test_connection, cog_x11_window(), DefaultScreen(test_connection));
    if (!step_until(is_minimized)) return 1;
    uint64_t renders_at = renders, updates_at = updates_read;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    renders_while_minimised = renders - renders_at;
    updates_while_minimised = updates_read - updates_at;
    activate_from_a_pager();
    if (!step_until(is_restored)) return 2;
    renders_at = renders;
    for (int i = 0; i < 3; i++) platform_api->test_step();
    renders_restored = renders - renders_at;
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_minimises_under_a_window_manager) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_minimising, nullptr));
    CHECK_EQ_UINT(0, renders_while_minimised);
    CHECK_EQ_UINT(3, updates_while_minimised);
    CHECK_EQ_UINT(3, renders_restored);
}

// What only the tests call, from the libraries cog loads or from XFixes' and XTest's: library's function of name,
// NULL where either is missing.
static void *load_test_function(const char *library, const char *name) {
    void *handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    return handle ? dlsym(handle, name) : nullptr;
}

// The window of's _NET_SUPPORTING_WM_CHECK names, None for none or where of does not exist.
static Window read_check_window(Window of) {
    unsigned long count;
    Atom check = cog_xlib.XInternAtom(test_connection, "_NET_SUPPORTING_WM_CHECK", False);
    Window *items = (Window *)read_items(of, check, XA_WINDOW, &count);
    Window named = items && count == 1 ? items[0] : None;
    if (items) cog_xlib.XFree(items);
    return named;
}

static int ignore_x11_error(Display *, XErrorEvent *) {
    return 0;
}

// Whether a window manager runs: the root names its check window, which exists and names itself, as EWMH has it. A
// manager that has ended may leave the root's property behind, naming a window that is gone.
static bool has_window_manager(void) {
    Window named = read_check_window(DefaultRootWindow(test_connection));
    if (!named) return false;
    // A window that is gone answers BadWindow, which Xlib's own handler ends the process for.
    typeof(XSetErrorHandler) *set_error_handler = load_test_function("libX11.so.6", "XSetErrorHandler");
    XErrorHandler before = set_error_handler(ignore_x11_error);
    bool names_itself = read_check_window(named) == named;
    cog_xlib.XSync(test_connection, False);
    set_error_handler(before);
    return names_itself;
}

TEST(under_an_x11_window_manager_xiconifywindow_minimises_stopping_render_but_not_updates_and_activating_restores) {
    SKIP_WITHOUT_X11_DISPLAY();
    if (!has_window_manager()) SKIP("no window manager runs, and only one minimises an X11 window");
    struct test_child child;
    SPAWN(x11_minimises_under_a_window_manager, &child);
    check_child(&child);
}

// Without a window manager, XSetInputFocus to the window and away gives a focus gain, then a loss. A window manager may
// hand the focus back to the window as it goes to the root, as openbox does, or not, by when it reads its events, so
// the events heard under one depend on timing.

static bool is_focused(void) {
    return read_in_update.focused;
}

static bool is_unfocused(void) {
    return !read_in_update.focused;
}

static char heard_focusing[64];

static int body_focusing(void *) {
    open_test_connection();
    platform_api->test_step();
    // Away first, so the focus starts at the root.
    Window root = DefaultRootWindow(test_connection);
    cog_xlib.XSetInputFocus(test_connection, root, RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 1;
    platform_api->on_window_focus(hear_focus, nullptr);
    cog_xlib.XSetInputFocus(test_connection, cog_x11_window(), RevertToNone, CurrentTime);
    if (!step_until(is_focused)) return 2;
    cog_xlib.XSetInputFocus(test_connection, root, RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 3;
    snprintf(heard_focusing, sizeof heard_focusing, "%s", heard);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_focuses_without_a_window_manager) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_focusing, nullptr));
    CHECK_EQ_STR("focus blur ", heard_focusing);
}

TEST(without_an_x11_window_manager_xsetinputfocus_to_the_window_and_away_gives_a_gain_then_a_loss) {
    SKIP_WITHOUT_X11_DISPLAY();
    if (has_window_manager()) SKIP("a window manager runs, and may hand the focus back to the window when it acts");
    struct test_child child;
    SPAWN(x11_focuses_without_a_window_manager, &child);
    check_child(&child);
}

// The scale: Xft.dpi over 96 from the root's RESOURCE_MANAGER, read again as it changes; 1 without it.

static float scale_without_dpi, scale_at_192;

static void set_resources(const char *resources) {
    cog_xlib.XChangeProperty(test_connection, DefaultRootWindow(test_connection), XA_RESOURCE_MANAGER, XA_STRING, 8,
                             PropModeReplace, (const unsigned char *)resources, (int)strlen(resources));
}

static int body_reading_the_scale(void *) {
    open_test_connection();
    set_resources("Xft.antialias:\t1\n");
    sync_both();
    platform_api->test_step();
    scale_without_dpi = read_in_update.scale;
    set_resources("Xft.antialias:\t1\nXft.dpi:\t192\n");
    sync_both();
    platform_api->test_step();
    scale_at_192 = read_in_update.scale;
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_reads_the_scale) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("GDK_SCALE");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_scale, nullptr));
    CHECK_EQ_FLOAT(1, scale_without_dpi, 0);
    CHECK_EQ_FLOAT(2, scale_at_192, 0);
}

// The root's resources as they were, put back as the test ends.
static unsigned char *resources_before;
static unsigned long resources_before_length;

static void put_resources_back(void) {
    Window root = DefaultRootWindow(test_connection);
    if (resources_before)
        cog_xlib.XChangeProperty(test_connection, root, XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                                 resources_before, (int)resources_before_length);
    else
        cog_xlib.XDeleteProperty(test_connection, root, XA_RESOURCE_MANAGER);
    cog_xlib.XSync(test_connection, False);
    if (resources_before) cog_xlib.XFree(resources_before);
    resources_before = nullptr;
}

TEST(xft_dpi_192_in_the_x11_roots_resource_manager_gives_scale_2_at_a_later_update_and_1_without_it) {
    SKIP_WITHOUT_X11_DISPLAY();
    Window root = DefaultRootWindow(test_connection);
    resources_before = read_items(root, XA_RESOURCE_MANAGER, XA_STRING, &resources_before_length);
    test_at_end(put_resources_back);
    struct test_child child;
    SPAWN(x11_reads_the_scale, &child);
    check_child(&child);
}

// Steps, then waits until the server has done what the step asked of it, for the test's connection to read.
static void step_and_sync(void) {
    platform_api->test_step();
    cog_x11_sync();
}

// WM_NORMAL_HINTS, read by the test: the minimum asked, and the size as both minimum and maximum while the window isn't
// resizable. Bare X applies sizes as asked, so the size raised to the minimum is cog's.

// The window's WM_NORMAL_HINTS: which of the minimum and maximum it gives, and those sizes.
typedef struct size_hints {
    bool has_min, has_max;
    cog_size min, max;
} size_hints;

static size_hints read_size_hints(void) {
    unsigned long count;
    // Xlib gives a 32-bit property's items as longs: flags, then four unused, then the minimum and maximum.
    long *items = (long *)read_items(cog_x11_window(), XA_WM_NORMAL_HINTS, XA_WM_SIZE_HINTS, &count);
    size_hints hints = {};
    if (items && count >= 9)
        hints = (size_hints){
            .has_min = items[0] & PMinSize,
            .has_max = items[0] & PMaxSize,
            .min = {(int32_t)items[5], (int32_t)items[6]},
            .max = {(int32_t)items[7], (int32_t)items[8]},
        };
    if (items) cog_xlib.XFree(items);
    return hints;
}

static size_hints hints_at_open, hints_fixed, hints_fixed_resized, hints_resizable_again;
static cog_size size_raised, size_grown;

static bool is_resized_to_300_by_400(void) {
    return read_in_update.size.w == 300 && read_in_update.size.h == 400;
}

static bool is_resized_to_600_by_450(void) {
    return read_in_update.size.w == 600 && read_in_update.size.h == 450;
}

static int body_reading_the_size_hints(void *) {
    open_test_connection();
    step_and_sync();
    hints_at_open = read_size_hints();
    platform_api->set_window_resizable(false);
    step_and_sync();
    hints_fixed = read_size_hints();
    // Narrower than the minimum, so widened to it.
    platform_api->set_window_size((cog_size){200, 400});
    if (!step_until(is_resized_to_300_by_400)) return 1;
    size_raised = read_x11_size();
    cog_x11_sync();
    hints_fixed_resized = read_size_hints();
    platform_api->set_window_resizable(true);
    // A minimum above the window's size grows it.
    platform_api->set_window_min_size((cog_size){600, 450});
    if (!step_until(is_resized_to_600_by_450)) return 2;
    size_grown = read_x11_size();
    cog_x11_sync();
    hints_resizable_again = read_size_hints();
    close_test_connection();
    return 0;
}

#define CHECK_SIZE(expected_w, expected_h, read)                                                                       \
    do {                                                                                                               \
        CHECK_EQ_INT((expected_w), (read).w);                                                                          \
        CHECK_EQ_INT((expected_h), (read).h);                                                                          \
    } while (0)

TEST_CHILD(x11_sets_the_size_hints) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    platform_api->set_window_min_size((cog_size){300, 200});
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_size_hints, nullptr));
    CHECK(hints_at_open.has_min && !hints_at_open.has_max);
    CHECK_SIZE(300, 200, hints_at_open.min);
    CHECK(hints_fixed.has_min && hints_fixed.has_max);
    CHECK_SIZE(320, 240, hints_fixed.min);
    CHECK_SIZE(320, 240, hints_fixed.max);
    CHECK_SIZE(300, 400, size_raised);
    CHECK(hints_fixed_resized.has_min && hints_fixed_resized.has_max);
    CHECK_SIZE(300, 400, hints_fixed_resized.min);
    CHECK_SIZE(300, 400, hints_fixed_resized.max);
    CHECK_SIZE(600, 450, size_grown);
    CHECK(hints_resizable_again.has_min && !hints_resizable_again.has_max);
    CHECK_SIZE(600, 450, hints_resizable_again.min);
}

TEST(the_x11_windows_wm_normal_hints_hold_the_minimum_and_while_it_isnt_resizable_its_size_as_minimum_and_maximum) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_sets_the_size_hints, &child);
    check_child(&child);
}

// The window manager's own state, its fullscreen, and the pointer moved and grabbed by XTest reach the display the
// user works on wherever DISPLAY is theirs, so those tests run on GitHub Actions' disposable runner alone.
#define SKIP_OFF_CI(what)                                                                                              \
    do {                                                                                                               \
        if (!on_github_actions())                                                                                      \
            SKIP("%s the user's display, so it runs on GitHub Actions' disposable runner alone", (what));              \
    } while (0)

// Fullscreen under a window manager: the screen's size, _NET_WM_STATE_FULLSCREEN and one resize; leaving it, the size
// the window had.

static bool is_fullscreen_at_screen_size(void) {
    return read_in_update.fullscreen && read_in_update.size.w == DisplayWidth(test_connection, 0) &&
           read_in_update.size.h == DisplayHeight(test_connection, 0);
}

static bool is_windowed_at_320_by_240(void) {
    return !read_in_update.fullscreen && read_in_update.size.w == 320 && read_in_update.size.h == 240;
}

// Whether the window's _NET_WM_STATE holds _NET_WM_STATE_FULLSCREEN, as the test's connection reads it.
static bool wm_state_holds_fullscreen(void) {
    unsigned long count;
    Atom state = cog_xlib.XInternAtom(test_connection, "_NET_WM_STATE", False);
    Atom fullscreen = cog_xlib.XInternAtom(test_connection, "_NET_WM_STATE_FULLSCREEN", False);
    long *held = (long *)read_items(cog_x11_window(), state, XA_ATOM, &count);
    bool holds = false;
    for (unsigned long i = 0; held && i < count; i++) holds |= (Atom)held[i] == fullscreen;
    if (held) cog_xlib.XFree(held);
    return holds;
}

static cog_size screen_size, fullscreen_size, restored_size;
static bool fullscreen_in_wm_state, fullscreen_left_wm_state;
static char heard_entering[64];

static int body_going_fullscreen(void *) {
    open_test_connection();
    screen_size = (cog_size){DisplayWidth(test_connection, 0), DisplayHeight(test_connection, 0)};
    step_and_sync();
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->set_window_fullscreen(true);
    if (!step_until(is_fullscreen_at_screen_size)) return 1;
    for (int i = 0; i < 2; i++) {
        sync_both();
        platform_api->test_step();
    }
    snprintf(heard_entering, sizeof heard_entering, "%s", heard);
    fullscreen_size = read_x11_size();
    fullscreen_in_wm_state = wm_state_holds_fullscreen();
    platform_api->set_window_fullscreen(false);
    if (!step_until(is_windowed_at_320_by_240)) return 2;
    restored_size = read_x11_size();
    fullscreen_left_wm_state = !wm_state_holds_fullscreen();
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_goes_fullscreen_under_a_window_manager) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_going_fullscreen, nullptr));
    char expected[64];
    snprintf(expected, sizeof expected, "resize %dx%d ", (int)screen_size.w, (int)screen_size.h);
    CHECK_EQ_STR(expected, heard_entering);
    CHECK_SIZE(screen_size.w, screen_size.h, fullscreen_size);
    CHECK(fullscreen_in_wm_state);
    CHECK_SIZE(320, 240, restored_size);
    CHECK(fullscreen_left_wm_state);
}

TEST(under_an_x11_window_manager_fullscreen_gives_the_screens_size_its_wm_state_and_one_resize_and_leaving_restores) {
    SKIP_WITHOUT_X11_DISPLAY();
    if (!has_window_manager()) SKIP("no window manager runs, and only one takes an X11 window fullscreen");
    SKIP_OFF_CI("it takes the screen of");
    struct test_child child;
    SPAWN(x11_goes_fullscreen_under_a_window_manager, &child);
    check_child(&child);
}

// The cursor: with the pointer moved over the window by XTest, the cursor the server shows there, through XFixes, is
// each shape's from the cursor theme, which names it, and a blank one, of no name, once hidden.

static typeof(XTestFakeMotionEvent) *fake_motion;
static typeof(XFixesGetCursorImage) *get_cursor_image;

// Loads XTest's and XFixes' functions, in the test and again in its child: NULL, or why it could not.
static const char *load_xtest_and_xfixes(void) {
    fake_motion = load_test_function("libXtst.so.6", "XTestFakeMotionEvent");
    if (!fake_motion) return "libXtst.so.6 is not installed, so XTest cannot move the pointer";
    get_cursor_image = load_test_function("libXfixes.so.3", "XFixesGetCursorImage");
    if (!get_cursor_image) return "libXfixes.so.3 is not installed, so the cursor shown cannot be read";
    return nullptr;
}

// Translates the window's point x, y, in pixels from its top left corner, to the root's *root_x, *root_y.
static void translate_to_root(int x, int y, int *root_x, int *root_y) {
    Window child;
    cog_xlib.XTranslateCoordinates(test_connection, cog_x11_window(), DefaultRootWindow(test_connection), x, y, root_x,
                                   root_y, &child);
}

// The pointer moved by XTest to the root's point x, y, the move done.
static void move_pointer(int x, int y) {
    fake_motion(test_connection, 0, x, y, CurrentTime);
    cog_xlib.XSync(test_connection, False);
}

static void move_pointer_to_window_centre(void) {
    cog_size size = read_x11_size();
    int x, y;
    translate_to_root(size.w / 2, size.h / 2, &x, &y);
    move_pointer(x, y);
}

// The cursor the server shows: its name, "" for none, and whether every pixel is transparent.
typedef struct shown_cursor {
    char name[32];
    bool blank;
} shown_cursor;

static shown_cursor read_shown_cursor(void) {
    shown_cursor shown = {};
    XFixesCursorImage *image = get_cursor_image(test_connection);
    if (!image) return shown;
    snprintf(shown.name, sizeof shown.name, "%s", image->name ? image->name : "");
    shown.blank = true;
    for (int i = 0; i < image->width * image->height; i++) shown.blank &= (image->pixels[i] >> 24) == 0;
    cog_xlib.XFree(image);
    return shown;
}

static const char *const css_names[] = {"default",     "text",        "pointer",     "crosshair",
                                        "ew-resize",   "ns-resize",   "not-allowed", "wait",
                                        "nwse-resize", "nesw-resize", "move"};
static shown_cursor shown_at_open, shown_shapes[COG_CURSOR_MOVE + 1], shown_hidden, shown_again;

static int body_showing_the_cursors(void *) {
    open_test_connection();
    step_and_sync();
    move_pointer_to_window_centre();
    shown_at_open = read_shown_cursor();
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        step_and_sync();
        shown_shapes[shape] = read_shown_cursor();
    }
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->set_cursor_visible(false);
    step_and_sync();
    shown_hidden = read_shown_cursor();
    platform_api->set_cursor_visible(true);
    step_and_sync();
    shown_again = read_shown_cursor();
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_shows_the_cursors) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    load_xtest_and_xfixes();
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_showing_the_cursors, nullptr));
    CHECK_EQ_STR("default", shown_at_open.name);
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++)
        CHECK_EQ_STR(css_names[shape], shown_shapes[shape].name);
    CHECK_EQ_STR("", shown_hidden.name);
    CHECK(shown_hidden.blank);
    CHECK_EQ_STR("pointer", shown_again.name);
}

TEST(over_the_x11_window_each_shape_shows_the_cursor_themes_cursor_of_its_css_name_and_hiding_a_blank_one) {
    SKIP_WITHOUT_X11_DISPLAY();
    SKIP_OFF_CI("it moves the pointer on");
    const char *why_not = load_xtest_and_xfixes();
    if (why_not) SKIP("%s", why_not);
    if (cog_xcursor_load() || !cog_xcursor.XcursorLibraryLoadCursor(test_connection, "default"))
        SKIP("no cursor theme is installed, so the shapes come from the core cursor font, which names none");
    struct test_child child;
    SPAWN(x11_shows_the_cursors, &child);
    check_child(&child);
}

// Under cog_run, the cursor's setters called from an update leave the game windowless.

static bool created_after_the_cursor_setters;

static void update_setting_the_cursor(void *) {
    created_after_the_cursor_setters |= platform_api->is_window_created();
    if (++updates == 1) {
        platform_api->set_cursor(COG_CURSOR_HAND);
        platform_api->set_cursor_visible(false);
        platform_api->set_cursor_locked(true);
    }
    if (updates == 5) platform_api->quit();
}

TEST_CHILD(x11_runs_windowless_after_the_cursor_setters) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_setting_the_cursor, nullptr);
    use_fake_surface();
    cog_run();
    CHECK(!created_after_the_cursor_setters);
    CHECK(!cog_x11_connection());
}

TEST(under_cog_run_the_cursor_setters_called_from_an_update_open_no_x11_window) {
    struct test_child child;
    SPAWN(x11_runs_windowless_after_the_cursor_setters, &child);
    check_child(&child);
}

// The lock, asked from the body: read true at the next update, the pointer kept in the window whatever XTest moves it
// to; focus moved away by the test reads it false, and the pointer leaves.

static bool lock_read_at_next_update, kept_in_window, unlocked_on_focus_loss, left_once_unlocked;

static bool is_locked(void) {
    return read_in_update.cursor_locked;
}

// Whether the pointer is within the window, as the server tells.
static bool pointer_in_window(void) {
    typeof(XQueryPointer) *query_pointer = load_test_function("libX11.so.6", "XQueryPointer");
    Window root = DefaultRootWindow(test_connection), under, child;
    int x, y, window_x, window_y;
    unsigned int buttons;
    query_pointer(test_connection, root, &under, &child, &x, &y, &window_x, &window_y, &buttons);
    int left, top;
    translate_to_root(0, 0, &left, &top);
    cog_size size = read_x11_size();
    return x >= left && y >= top && x < left + size.w && y < top + size.h;
}

static int body_locking_the_cursor(void *) {
    open_test_connection();
    step_and_sync();
    // A lock holds only while the window has focus, which bare X never gives it.
    cog_xlib.XSetInputFocus(test_connection, cog_x11_window(), RevertToNone, CurrentTime);
    if (!step_until(is_focused)) return 1;
    move_pointer_to_window_centre();
    platform_api->set_cursor_locked(true);
    sync_both();
    platform_api->test_step();
    lock_read_at_next_update = read_in_update.cursor_locked;
    cog_x11_sync();
    kept_in_window = true;
    int corners[][2] = {{0, 0}, {DisplayWidth(test_connection, 0) - 1, DisplayHeight(test_connection, 0) - 1}};
    for (size_t i = 0; i < sizeof corners / sizeof *corners; i++) {
        move_pointer(corners[i][0], corners[i][1]);
        kept_in_window &= pointer_in_window();
    }
    move_pointer_to_window_centre();
    cog_xlib.XSetInputFocus(test_connection, DefaultRootWindow(test_connection), RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 2;
    unlocked_on_focus_loss = !read_in_update.cursor_locked;
    cog_x11_sync();
    move_pointer(corners[1][0], corners[1][1]);
    left_once_unlocked = !pointer_in_window();
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_locks_the_cursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    load_xtest_and_xfixes();
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_locking_the_cursor, nullptr));
    CHECK(lock_read_at_next_update);
    CHECK(kept_in_window);
    CHECK(unlocked_on_focus_loss);
    CHECK(left_once_unlocked);
}

TEST(a_lock_on_the_x11_window_reads_true_at_the_next_update_keeps_the_pointer_in_it_and_a_focus_loss_ends_it) {
    SKIP_WITHOUT_X11_DISPLAY();
    SKIP_OFF_CI("it moves and grabs the pointer on");
    const char *why_not = load_xtest_and_xfixes();
    if (why_not) SKIP("%s", why_not);
    struct test_child child;
    SPAWN(x11_locks_the_cursor, &child);
    check_child(&child);
}

// The display: what xrandr gives for the monitor holding the window's centre, or for the primary one without a window,
// read through the test's own connection.

// The display xrandr shows for the monitor holding the root's point x, y, or the primary one, else the first, where
// holding is false or none holds it: its CRTC's size and its mode's rate, the dot clock over the mode's total pixels.
static cog_display_state xrandr_display(bool holding, int x, int y) {
    Window root = DefaultRootWindow(test_connection);
    XRRScreenResources *resources = cog_xrandr.XRRGetScreenResourcesCurrent(test_connection, root);
    RROutput primary_output = cog_xrandr.XRRGetOutputPrimary(test_connection, root);
    RRCrtc primary = None;
    if (primary_output) {
        XRROutputInfo *output = cog_xrandr.XRRGetOutputInfo(test_connection, resources, primary_output);
        primary = output->crtc;
        cog_xrandr.XRRFreeOutputInfo(output);
    }
    cog_display_state first = {}, chosen = {};
    bool found = false;
    for (int i = 0; i < resources->ncrtc && !found; i++) {
        XRRCrtcInfo *crtc = cog_xrandr.XRRGetCrtcInfo(test_connection, resources, resources->crtcs[i]);
        if (crtc->mode != None) {
            cog_display_state display = {{(int32_t)crtc->width, (int32_t)crtc->height}};
            for (int j = 0; j < resources->nmode; j++) {
                XRRModeInfo *mode = &resources->modes[j];
                double lines = mode->vTotal * (mode->modeFlags & RR_DoubleScan ? 2.0 : 1.0) /
                               (mode->modeFlags & RR_Interlace ? 2.0 : 1.0);
                if (mode->id == crtc->mode && mode->hTotal && mode->vTotal)
                    display.refresh_rate = (float)((double)mode->dotClock / ((double)mode->hTotal * lines));
            }
            if (!first.size.w) first = display;
            if (holding ? x >= crtc->x && y >= crtc->y && x < crtc->x + (int)crtc->width &&
                              y < crtc->y + (int)crtc->height
                        : resources->crtcs[i] == primary) {
                chosen = display;
                found = true;
            }
        }
        cog_xrandr.XRRFreeCrtcInfo(crtc);
    }
    cog_xrandr.XRRFreeScreenResources(resources);
    return found ? chosen : holding ? xrandr_display(false, 0, 0) : first;
}

#define CHECK_DISPLAY(expected, read)                                                                                  \
    do {                                                                                                               \
        CHECK_SIZE((expected).size.w, (expected).size.h, (read).size);                                                 \
        CHECK_EQ_FLOAT((expected).refresh_rate, (read).refresh_rate, 0.001);                                           \
    } while (0)

static cog_display_state display_with_window, xrandr_with_window;

static int body_reading_the_display(void *) {
    open_test_connection();
    step_and_sync();
    display_with_window = read_in_update.display;
    cog_size size = read_x11_size();
    int x, y;
    translate_to_root(size.w / 2, size.h / 2, &x, &y);
    xrandr_with_window = xrandr_display(true, x, y);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_reads_the_display_with_a_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_display, nullptr));
    CHECK(display_with_window.size.w > 0);
    CHECK_DISPLAY(xrandr_with_window, display_with_window);
}

static cog_display_state display_windowless;

static void update_reading_the_display(void *) {
    display_windowless = (cog_display_state){platform_api->get_display_size(), platform_api->get_display_refresh_rate()};
    if (++updates == 3) platform_api->quit();
}

TEST_CHILD(x11_reads_the_display_without_a_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("WAYLAND_DISPLAY");
    platform_api->on_update(update_reading_the_display, nullptr);
    cog_run();
    open_test_connection();
    cog_display_state expected = xrandr_display(false, 0, 0);
    close_test_connection();
    CHECK(display_windowless.size.w > 0);
    CHECK_DISPLAY(expected, display_windowless);
}

// Why RandR cannot be read here, NULL where it can.
static const char *why_no_randr(void) {
    int event_base, error_base;
    if (cog_xrandr_load()) return "libXrandr.so.2 is not installed, so the display's monitors cannot be read";
    if (!cog_xrandr.XRRQueryExtension(test_connection, &event_base, &error_base))
        return "the X server has no RandR, so the display's monitors cannot be read";
    return nullptr;
}

TEST(the_x11_display_getters_read_xrandrs_size_and_rate_of_the_monitor_holding_the_window_and_the_primary_one_without) {
    SKIP_WITHOUT_X11_DISPLAY();
    const char *why_not = why_no_randr();
    if (why_not) SKIP("%s", why_not);
    struct test_child child;
    SPAWN(x11_reads_the_display_with_a_window, &child);
    check_child(&child);
    SPAWN(x11_reads_the_display_without_a_window, &child);
    check_child(&child);
}

#endif
