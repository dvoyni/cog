// Linux's X11 window: windowless without DISPLAY, and the window refused without DISPLAY or libX11.so.6; then, under
// an X server, the window's size, title and class read through the test's own connection, a clear read back, the
// close request, a resize, focus, minimising under a window manager and the scale from the root's resources (api.md,
// Window, Window events and lifecycle; architecture.md, Window, Window events and lifecycle, Platform code and
// Testing). cog_run and cog_test_run run once per process, so each test runs its body in a child.
//
// The test's connection and cog's are two clients of the server: a request of the test's has been done once the test's
// XSync returns, and cog_x11_sync then reads every event it gave cog's, for the next step to take. Where a window
// manager acts on a request, as on a minimise, the test steps until the state changes, with no time limit.
//
// Each child unsets WAYLAND_DISPLAY, so its window is X11's under a Wayland compositor too.

// unsetenv and usleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "gfx/gfx.h"
#include "platform/linux/x11.h"
#include "probe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Without DISPLAY: a run with no window setter never opens a display, and one with a setter cannot open the window.

static uint64_t updates_without_display;

static void update_windowless(void *) {
    if (++updates_without_display == 15) cog_quit();
}

TEST_CHILD(x11_runs_windowless_without_display) {
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("DISPLAY");
    cog_on_update(update_windowless, nullptr);
    cog_run();
    CHECK_EQ_UINT(15, updates_without_display);
}

TEST(without_display_an_x11_run_with_no_window_setter_updates_and_exits_normally) {
    struct test_child child;
    SPAWN(x11_runs_windowless_without_display, &child);
    check_child(&child);
}

TEST_CHILD(x11_refuses_the_window_without_display) {
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("DISPLAY");
    cog_set_window_title("cog");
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
    unsetenv("WAYLAND_DISPLAY");
    cog_xlib_library = "libcog-test-no-such-library.so.6";
    cog_set_window_title("cog");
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
    bool focused, minimized;
    float scale;
} read_in_update;

static void update_reading(void *) {
    updates_read++;
    read_in_update.size = cog_get_window_size();
    read_in_update.focused = cog_has_window_focus();
    read_in_update.minimized = cog_is_window_minimized();
    read_in_update.scale = cog_get_window_scale();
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
    cog_on_render(count_render, nullptr);
}

// Steps, the test's requests synced first, until done reads true, giving the window manager time between steps where
// one acts: false if the engine quits first.
static bool step_until(bool (*done)(void)) {
    while (true) {
        sync_both();
        if (!cog_test_step()) return false;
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
    cog_test_step();
    opened_size = read_x11_size();
    Atom utf8_string = cog_xlib.XInternAtom(test_connection, "UTF8_STRING", False);
    Atom net_wm_name_property = cog_xlib.XInternAtom(test_connection, "_NET_WM_NAME", False);
    read_text_property(net_wm_name_property, utf8_string, net_wm_name, sizeof net_wm_name);
    read_text_property(XA_WM_NAME, utf8_string, wm_name, sizeof wm_name);
    // WM_CLASS is its name and its class, each terminated.
    read_text_property(XA_WM_CLASS, XA_STRING, wm_class, sizeof wm_class);
    wm_class[strlen(wm_class)] = ' ';

    cog_set_window_title("second");
    cog_set_window_size((cog_size){400, 300});
    if (!step_until(is_resized_to_400_by_300)) return 1;
    resized_read_in_update = read_in_update.size;
    resized_size = read_x11_size();
    read_text_property(net_wm_name_property, utf8_string, retitled, sizeof retitled);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_shows_the_properties) {
    unsetenv("WAYLAND_DISPLAY");
    cog_on_update(update_reading, nullptr);
    use_fake_surface();
    cog_set_window_title(title);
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

// The window's surface, on the GPU, cleared to red and read back at probe points.

static void render_clearing_red(void *, cog_gfx_texture target) {
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    cog_gfx_pass_end();
    probe_read(target);
}

static void check_cleared_red(void) {
    // Red in the screen format's byte order.
    uint8_t r = 255, b = 0;
    if (cog_gfx_get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB) r = 0, b = 255;
    PROBE({0, 0, {r, 0, b, 255}}, {319, 0, {r, 0, b, 255}}, {0, 239, {r, 0, b, 255}}, {319, 239, {r, 0, b, 255}},
          {160, 120, {r, 0, b, 255}});
}

static int body_clearing(void *) {
    cog_test_step();
    check_cleared_red();
    return 0;
}

TEST_CHILD(x11_reads_the_cleared_window) {
    unsetenv("WAYLAND_DISPLAY");
    cog_on_render(render_clearing_red, nullptr);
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
    cog_test_step();
    cog_on_window_close(count_close, nullptr);
    send_delete_window();
    steps_on_close[0] = cog_test_step();
    send_delete_window();
    steps_on_close[1] = cog_test_step();
    cog_on_window_close(nullptr, nullptr);
    send_delete_window();
    step_without_callback = cog_test_step();
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_closes_on_wm_delete_window) {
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
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}});
    cog_gfx_pass_end();
    __atomic_fetch_add(&renders_in_run, 1, __ATOMIC_RELEASE);
}

static void close_from_the_main_thread(void *) {
    open_test_connection();
    send_delete_window();
    close_test_connection();
}

static void update_closing_once_rendered(void *) {
    static bool asked;
    if (++updates == 1) cog_set_window_title("cog");
    if (asked || !__atomic_load_n(&renders_in_run, __ATOMIC_ACQUIRE)) return;
    asked = true;
    cog_loop_queue(close_from_the_main_thread, nullptr, 0);
}

TEST_CHILD(x11_run_ends_on_wm_delete_window) {
    unsetenv("WAYLAND_DISPLAY");
    cog_on_update(update_closing_once_rendered, nullptr);
    cog_on_render(render_counting, nullptr);
    cog_run();
    CHECK(renders_in_run > 0);
}

TEST(under_cog_run_the_x11_window_renders_through_its_vulkan_surface_and_wm_delete_window_ends_the_run) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_run_ends_on_wm_delete_window, &child);
    check_child(&child);
}

// XResizeWindow from the test gives one resize; XSetInputFocus to the window and away, a focus gain, then a loss.

static bool is_focused(void) {
    return read_in_update.focused;
}

static bool is_unfocused(void) {
    return !read_in_update.focused;
}

static char heard_resizing[64], heard_focusing[64];

static int body_resizing_and_focusing(void *) {
    open_test_connection();
    cog_test_step();
    cog_xlib.XResizeWindow(test_connection, cog_x11_window(), 400, 300);
    if (!step_until(is_resized_to_400_by_300)) return 1;
    for (int i = 0; i < 2; i++) {
        sync_both();
        cog_test_step();
    }
    snprintf(heard_resizing, sizeof heard_resizing, "%s", heard);

    // Focus heard from here on; away first, where a window manager focused the window as it mapped.
    cog_on_window_focus(hear_focus, nullptr);
    Window root = DefaultRootWindow(test_connection);
    cog_xlib.XSetInputFocus(test_connection, root, RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 2;
    heard[0] = '\0';
    cog_xlib.XSetInputFocus(test_connection, cog_x11_window(), RevertToNone, CurrentTime);
    if (!step_until(is_focused)) return 3;
    cog_xlib.XSetInputFocus(test_connection, root, RevertToNone, CurrentTime);
    if (!step_until(is_unfocused)) return 4;
    snprintf(heard_focusing, sizeof heard_focusing, "%s", heard);
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_resizes_and_focuses) {
    unsetenv("WAYLAND_DISPLAY");
    cog_on_update(update_reading, nullptr);
    cog_on_window_resize(hear_resize, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_resizing_and_focusing, nullptr));
    CHECK_EQ_STR("resize 400x300 ", heard_resizing);
    CHECK_EQ_STR("focus blur ", heard_focusing);
}

TEST(xresizewindow_on_the_x11_window_gives_one_resize_and_xsetinputfocus_to_it_and_away_a_gain_then_a_loss) {
    SKIP_WITHOUT_X11_DISPLAY();
    struct test_child child;
    SPAWN(x11_resizes_and_focuses, &child);
    check_child(&child);
}

// Under a window manager, XIconifyWindow minimises: render stops and updates go on; mapping the window restores it.

static bool is_minimized(void) {
    return read_in_update.minimized;
}

static bool is_restored(void) {
    return !read_in_update.minimized;
}

static uint64_t renders_while_minimised, updates_while_minimised, renders_restored;

static int body_minimising(void *) {
    open_test_connection();
    cog_test_step();
    cog_xlib.XIconifyWindow(test_connection, cog_x11_window(), DefaultScreen(test_connection));
    if (!step_until(is_minimized)) return 1;
    uint64_t renders_at = renders, updates_at = updates_read;
    for (int i = 0; i < 3; i++) cog_test_step();
    renders_while_minimised = renders - renders_at;
    updates_while_minimised = updates_read - updates_at;
    cog_xlib.XMapWindow(test_connection, cog_x11_window());
    if (!step_until(is_restored)) return 2;
    renders_at = renders;
    for (int i = 0; i < 3; i++) cog_test_step();
    renders_restored = renders - renders_at;
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_minimises_under_a_window_manager) {
    unsetenv("WAYLAND_DISPLAY");
    cog_on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_minimising, nullptr));
    CHECK_EQ_UINT(0, renders_while_minimised);
    CHECK_EQ_UINT(3, updates_while_minimised);
    CHECK_EQ_UINT(3, renders_restored);
}

// Whether a window manager runs: the root names its check window, as EWMH's managers do.
static bool has_window_manager(void) {
    unsigned long count;
    Atom check = cog_xlib.XInternAtom(test_connection, "_NET_SUPPORTING_WM_CHECK", False);
    unsigned char *items = read_items(DefaultRootWindow(test_connection), check, XA_WINDOW, &count);
    bool has_manager = items && count == 1;
    if (items) cog_xlib.XFree(items);
    return has_manager;
}

TEST(under_an_x11_window_manager_xiconifywindow_minimises_stopping_render_but_not_updates_and_mapping_restores) {
    SKIP_WITHOUT_X11_DISPLAY();
    if (!has_window_manager()) SKIP("no window manager runs, and only one minimises an X11 window");
    struct test_child child;
    SPAWN(x11_minimises_under_a_window_manager, &child);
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
    cog_test_step();
    scale_without_dpi = read_in_update.scale;
    set_resources("Xft.antialias:\t1\nXft.dpi:\t192\n");
    sync_both();
    cog_test_step();
    scale_at_192 = read_in_update.scale;
    close_test_connection();
    return 0;
}

TEST_CHILD(x11_reads_the_scale) {
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("GDK_SCALE");
    cog_on_update(update_reading, nullptr);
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

#endif
