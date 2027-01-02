// Linux's choice between Wayland and X11, and the Wayland window: the choice made from known compositors' globals,
// the connection's reasons, the window refused where neither can be used; then, under a compositor, the window on
// Wayland with fifo-v1, X11's without it while an X11 display opens, Wayland anyway without either, and the toplevel's
// close, configure and activated state handed on through wayland.h (api.md, Window, Window events and lifecycle;
// architecture.md, Window, Window events and lifecycle, Platform code and Testing). cog_run and cog_test_run run once
// per process, so each window's test runs its body in a child.
//
// No compositor can be asked to configure or close a client's toplevel, so those tests hand the events on through the
// listener's own calls in wayland.h. Events the compositor sends meanwhile follow them, so a test reads only what
// came first.

// unsetenv and setenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "bundle_icons.h"
#include "gfx/builtin/gfx.h"
#include "platform/builtin/linux/wayland.h"
#include "platform/builtin/linux/x11.h"
#include "gfx/builtin/probe.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The choice, from the globals of known compositors.

#define COUNT(array) (sizeof(array) / sizeof *(array))

// The interfaces each announces, in part: what the choice reads, among others.
static const char *const kwin_globals[] = {
    "wl_compositor", "wl_subcompositor", "wl_shm", "wl_seat", "wl_output", "wl_data_device_manager", "xdg_wm_base",
    "zxdg_decoration_manager_v1", "org_kde_kwin_server_decoration_manager", "wp_viewporter",
    "wp_fractional_scale_manager_v1", "wp_fifo_manager_v1", "wp_presentation", "zwp_linux_dmabuf_v1",
    "wp_cursor_shape_manager_v1", "zwp_text_input_manager_v3", "xdg_activation_v1",
};
static const char *const mutter_48_globals[] = {
    "wl_compositor", "wl_subcompositor", "wl_shm", "wl_seat", "wl_output", "wl_data_device_manager", "xdg_wm_base",
    "wp_viewporter", "wp_fractional_scale_manager_v1", "wp_fifo_manager_v1", "wp_commit_timing_manager_v1",
    "wp_presentation", "zwp_linux_dmabuf_v1", "wp_cursor_shape_manager_v1", "zwp_text_input_manager_v3",
    "gtk_shell1", "xdg_activation_v1",
};
static const char *const sway_globals[] = {
    "wl_compositor", "wl_subcompositor", "wl_shm", "wl_seat", "wl_output", "wl_data_device_manager", "xdg_wm_base",
    "zxdg_decoration_manager_v1", "org_kde_kwin_server_decoration_manager", "wp_viewporter",
    "wp_fractional_scale_manager_v1", "wp_presentation", "zwp_linux_dmabuf_v1", "wp_cursor_shape_manager_v1",
    "zwp_text_input_manager_v3", "xdg_activation_v1",
};
static const char *const wslg_globals[] = {
    "wl_compositor", "wl_subcompositor", "wl_shm", "wl_seat", "wl_output", "wl_data_device_manager", "xdg_wm_base",
    "wp_viewporter", "wp_presentation", "zwp_linux_dmabuf_v1", "zwp_text_input_manager_v1", "weston_capture_v1",
};
static const char *const wl_shell_globals[] = {"wl_compositor", "wl_shm", "wl_seat", "wl_output", "wl_shell"};

static cog_window_system_choice choose(const char *const *globals, size_t count, bool libdecor_loads,
                                       bool may_fall_back_to_x11) {
    return cog_choose_window_system(&(cog_window_system_facts){
        .globals = globals,
        .global_count = count,
        .libdecor_loads = libdecor_loads,
        .may_fall_back_to_x11 = may_fall_back_to_x11,
    });
}

TEST(the_wayland_choice_is_wayland_for_kwins_globals_and_for_mutter_48s_when_libdecor_loads) {
    cog_window_system_choice kwin = choose(kwin_globals, COUNT(kwin_globals), false, true);
    CHECK(kwin.wayland);
    CHECK_EQ_PTR(nullptr, kwin.reason);
    cog_window_system_choice mutter = choose(mutter_48_globals, COUNT(mutter_48_globals), true, true);
    CHECK(mutter.wayland);
    CHECK_EQ_PTR(nullptr, mutter.reason);
}

TEST(the_wayland_choice_is_x11_for_sways_wslgs_and_mutter_48s_without_libdecor_saying_what_each_lacks) {
    cog_window_system_choice sway = choose(sway_globals, COUNT(sway_globals), true, true);
    CHECK(!sway.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no fifo-v1", sway.reason);
    cog_window_system_choice wslg = choose(wslg_globals, COUNT(wslg_globals), true, true);
    CHECK(!wslg.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no fifo-v1", wslg.reason);
    cog_window_system_choice mutter = choose(mutter_48_globals, COUNT(mutter_48_globals), false, true);
    CHECK(!mutter.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no xdg-decoration and libdecor does not load", mutter.reason);
}

TEST(the_wayland_choice_without_an_x11_display_takes_a_compositor_lacking_fifo_v1_anyway_saying_so) {
    cog_window_system_choice sway = choose(sway_globals, COUNT(sway_globals), false, false);
    CHECK(sway.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no fifo-v1", sway.reason);
    cog_window_system_choice mutter = choose(mutter_48_globals, COUNT(mutter_48_globals), false, false);
    CHECK(mutter.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no xdg-decoration and libdecor does not load", mutter.reason);
}

TEST(the_wayland_choice_is_x11_without_xdg_shell_even_without_an_x11_display) {
    cog_window_system_choice choice = choose(wl_shell_globals, COUNT(wl_shell_globals), true, false);
    CHECK(!choice.wayland);
    CHECK_EQ_STR("the Wayland compositor offers no xdg-shell", choice.reason);
}

TEST(the_wayland_choice_is_x11_where_no_compositor_answered_giving_why_even_without_an_x11_display) {
    const char *reasons[] = {"WAYLAND_DISPLAY is not set", "the Wayland display \"wayland-9\" did not answer",
                             "libwayland-client.so.0 could not be loaded: no such file"};
    for (size_t i = 0; i < COUNT(reasons); i++) {
        for (int x11 = 0; x11 < 2; x11++) {
            cog_window_system_choice choice = cog_choose_window_system(&(cog_window_system_facts){
                .why_no_wayland = reasons[i], .libdecor_loads = true, .may_fall_back_to_x11 = x11});
            CHECK(!choice.wayland);
            CHECK_EQ_STR(reasons[i], choice.reason);
        }
    }
}

// The connection's reasons: WAYLAND_DISPLAY unset, a display that does not answer, and a libwayland that does not load.

// WAYLAND_DISPLAY as it was, put back as the test ends.
static char wayland_display_before[256];
static bool had_wayland_display;

static void put_wayland_display_back(void) {
    if (had_wayland_display)
        setenv("WAYLAND_DISPLAY", wayland_display_before, 1);
    else
        unsetenv("WAYLAND_DISPLAY");
}

// Keeps WAYLAND_DISPLAY to put back as the test ends.
static void keep_wayland_display(void) {
    const char *before = getenv("WAYLAND_DISPLAY");
    had_wayland_display = before;
    if (before) snprintf(wayland_display_before, sizeof wayland_display_before, "%s", before);
    test_at_end(put_wayland_display_back);
}

static void set_wayland_display(const char *name) {
    if (name)
        setenv("WAYLAND_DISPLAY", name, 1);
    else
        unsetenv("WAYLAND_DISPLAY");
}

TEST(wayland_connects_to_no_compositor_without_wayland_display_or_where_its_display_does_not_answer) {
    keep_wayland_display();
    set_wayland_display(nullptr);
    CHECK_EQ_STR("WAYLAND_DISPLAY is not set", cog_wayland_connect());
    const char *no_library = cog_wayland_load();
    if (no_library) SKIP("%s, so no display can be asked", no_library);
    set_wayland_display("cog-test-no-such-display");
    CHECK_EQ_STR("the Wayland display \"cog-test-no-such-display\" did not answer", cog_wayland_connect());
}

TEST_CHILD(wayland_connects_to_nothing_without_libwayland) {
    cog_plugin_register_builtins();
    test_get_apis();
    setenv("WAYLAND_DISPLAY", "cog-test-display", 1);
    cog_wayland_library = "libcog-test-no-such-wayland.so.0";
    const char *reason = cog_wayland_connect();
    CHECK(reason && strstr(reason, "libcog-test-no-such-wayland.so.0 could not be loaded: ") == reason);
}

TEST(without_libwayland_wayland_connects_to_no_compositor_saying_the_library_could_not_be_loaded) {
    struct test_child child;
    SPAWN(wayland_connects_to_nothing_without_libwayland, &child);
    check_child(&child);
}

// Where neither Wayland nor X11 can be used, the first window setter logs both reasons and exits with 1.

TEST_CHILD(wayland_and_x11_both_refuse_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    setenv("WAYLAND_DISPLAY", "cog-test-display", 1);
    cog_wayland_library = "libcog-test-no-such-wayland.so.0";
    cog_xlib_library = "libcog-test-no-such-x11.so.6";
    platform_api->set_window_title("cog");
    cog_run();
}

TEST(where_neither_wayland_nor_x11_can_be_used_a_window_setter_logs_both_reasons_and_exits_with_1) {
    struct test_child child;
    SPAWN(wayland_and_x11_both_refuse_the_window, &child);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "ERROR: cog_run: the window cannot be made: Wayland: libcog-test-no-such-wayland.so.0 "
                               "could not be loaded: "));
    CHECK(strstr(child.output, "; X11: libcog-test-no-such-x11.so.6 could not be loaded: "));
}

// Under a compositor: what it offers, asked through a connection of the test's own.

static struct {
    bool asked, answered, xdg_shell, fifo, xdg_decoration, fractional_scale, wayland_if_x11;
    char why_not[256];
} compositor;

static bool announced(const char *const *globals, size_t count, const char *interface) {
    for (size_t i = 0; i < count; i++)
        if (strcmp(globals[i], interface) == 0) return true;
    return false;
}

// Asks the compositor WAYLAND_DISPLAY names what it offers, once.
static void ask_compositor(void) {
    if (compositor.asked) return;
    compositor.asked = true;
    const char *why_no_wayland = cog_wayland_connect();
    if (why_no_wayland) {
        snprintf(compositor.why_not, sizeof compositor.why_not, "%s", why_no_wayland);
        return;
    }
    compositor.answered = true;
    size_t count;
    const char *const *globals = cog_wayland_globals(&count);
    compositor.xdg_shell = announced(globals, count, "xdg_wm_base");
    compositor.fifo = announced(globals, count, "wp_fifo_manager_v1");
    compositor.xdg_decoration = announced(globals, count, "zxdg_decoration_manager_v1");
    compositor.fractional_scale =
        announced(globals, count, "wp_fractional_scale_manager_v1") && announced(globals, count, "wp_viewporter");
    compositor.wayland_if_x11 =
        cog_choose_window_system(&(cog_window_system_facts){.globals = globals,
                                                            .global_count = count,
                                                            .libdecor_loads = !cog_libdecor_load(),
                                                            .may_fall_back_to_x11 = true})
            .wayland;
    cog_wayland_disconnect();
}

// Skips a test that opens a Wayland window where no compositor offering xdg-shell answers.
#define SKIP_WITHOUT_WAYLAND_COMPOSITOR()                                                                              \
    do {                                                                                                               \
        ask_compositor();                                                                                              \
        if (!compositor.answered) SKIP("no Wayland compositor answers: %s", compositor.why_not);                       \
        if (!compositor.xdg_shell) SKIP("the Wayland compositor offers no xdg-shell, so no window opens on it");       \
    } while (0)

// The X11 display the test opened, kept open until the program ends, as the X11 tests keep theirs: an X server resets
// as its last client leaves.
static Display *x11_connection;

static const char *why_no_x11_display(void) {
    const char *why = cog_xlib_load();
    if (why) return why;
    const char *name = getenv("DISPLAY");
    if (!name || !*name) return "DISPLAY is not set, so no X11 window can open";
    if (!x11_connection) x11_connection = cog_xlib.XOpenDisplay(nullptr);
    if (!x11_connection) return "the X11 display does not open, so no X11 window can";
    return nullptr;
}

// The window's surface cleared to red and read back at probe points.

static void render_clearing_red(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    gfx_api->pass_end();
    probe_read(target);
}

static bool opened_on_wayland, opened_on_x11;

static void note_the_window_system(void) {
    opened_on_wayland = cog_wayland_toplevel();
    opened_on_x11 = cog_x11_window();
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
    note_the_window_system();
    check_cleared_red();
    return 0;
}

TEST_CHILD(wayland_reads_the_cleared_window_without_display) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_render(render_clearing_red, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_clearing, nullptr));
    CHECK(opened_on_wayland);
}

TEST(under_a_compositor_offering_fifo_v1_without_display_the_window_is_a_wayland_toplevel_cleared_red_at_probes) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    if (!compositor.wayland_if_x11) SKIP("the Wayland compositor lacks fifo-v1 or decorations, which this test needs");
    struct test_child child;
    SPAWN(wayland_reads_the_cleared_window_without_display, &child);
    check_child(&child);
}

// The child's output after the version's line, with the one line telling that Wayland is taken anyway left out: how
// many there were.
static int drop_anyway_lines(struct test_child *child) {
    static const char anyway[] = "WARN: cog_run: the window is Wayland's anyway, paced by frame callbacks: ";
    int count = 0;
    for (char *line; (line = strstr(child->output, anyway)); count++) {
        char *end = strchr(line, '\n');
        end = end ? end + 1 : line + strlen(line);
        memmove(line, end, strlen(end) + 1);
    }
    return count;
}

TEST_CHILD(wayland_reads_the_cleared_window_anyway) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_render(render_clearing_red, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_clearing, nullptr));
    CHECK(opened_on_wayland);
}

TEST(under_a_compositor_lacking_fifo_v1_without_display_wayland_is_taken_anyway_saying_why_once_and_clears_red) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    if (compositor.fifo) SKIP("the Wayland compositor offers fifo-v1, so Wayland is no last resort here");
    struct test_child child;
    SPAWN(wayland_reads_the_cleared_window_anyway, &child);
    CHECK(strstr(child.output, "frame callbacks: the Wayland compositor offers no fifo-v1, and X11 cannot be used: no "
                               "X11 display: DISPLAY is not set\n"));
    CHECK_EQ_INT(1, drop_anyway_lines(&child));
    check_child(&child);
}

// Without fifo-v1, with an X11 display: the window is X11's.

// A fake surface, so tests that read no pixels make no GPU device.
static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void use_fake_surface(void) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
}

static int body_noting_the_window_system(void *) {
    platform_api->test_step();
    note_the_window_system();
    return 0;
}

TEST_CHILD(wayland_leaves_the_window_to_x11_without_fifo_v1) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_noting_the_window_system, nullptr));
    CHECK(opened_on_x11);
    CHECK(!opened_on_wayland);
}

TEST(under_a_compositor_lacking_fifo_v1_with_an_x11_display_the_window_is_x11s) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    if (compositor.fifo) SKIP("the Wayland compositor offers fifo-v1, so the window would be Wayland's");
    const char *no_x11 = why_no_x11_display();
    if (no_x11) SKIP("%s", no_x11);
    struct test_child child;
    SPAWN(wayland_leaves_the_window_to_x11_without_fifo_v1, &child);
    check_child(&child);
}

// The toplevel's close, configure and activated state, handed on through wayland.h.

static char heard[256], heard_after_configures[256];
static bool stepped_after_close;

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

static void configure_with(int32_t width, int32_t height, const uint32_t *states, size_t count) {
    cog_wayland_hear_toplevel_configure(width, height, states, count);
    cog_wayland_take_configure();
}

static void configure(int32_t width, int32_t height, bool activated) {
    uint32_t states[] = {XDG_TOPLEVEL_STATE_ACTIVATED};
    configure_with(width, height, states, activated ? 1 : 0);
}

// A size in logical units, in pixels at scale, rounded as the window rounds it.
static cog_size scale_to_pixels(cog_size logical, float scale) {
    return (cog_size){(int32_t)floorf(logical.w * scale + 0.5f), (int32_t)floorf(logical.h * scale + 0.5f)};
}

static cog_size configured_400_by_300;

static int body_configuring_and_closing(void *) {
    platform_api->test_step();
    note_the_window_system();
    heard[0] = '\0';
    // At the size the compositor gave, which may be its own, as a kiosk's is.
    cog_size given = cog_wayland_logical_size();
    configure(given.w, given.h, false);
    configure(given.w, given.h, true);
    configure(400, 300, true);
    configured_400_by_300 = scale_to_pixels((cog_size){400, 300}, cog_window_reported()->scale);
    platform_api->test_step();
    snprintf(heard_after_configures, sizeof heard_after_configures, "%s", heard);
    cog_wayland_hear_toplevel_close();
    stepped_after_close = platform_api->test_step();
    return 0;
}

TEST_CHILD(wayland_configures_and_closes) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    use_fake_surface();
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->on_window_focus(hear_focus, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_configuring_and_closing, nullptr));
    CHECK(opened_on_wayland);
    // A blur first where the compositor had activated the window.
    const char *after_blur = heard_after_configures;
    if (strncmp(after_blur, "blur ", 5) == 0) after_blur += 5;
    char expected[64];
    snprintf(expected, sizeof expected, "focus resize %dx%d ", (int)configured_400_by_300.w,
             (int)configured_400_by_300.h);
    if (strncmp(after_blur, expected, strlen(expected)) != 0) CHECK_EQ_STR(expected, after_blur);
    CHECK(!stepped_after_close);
}

TEST(the_wayland_toplevels_activated_configure_gives_a_focus_gain_a_new_size_one_resize_and_its_close_ends_the_steps) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_configures_and_closes, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// Decorations: a libdecor frame where the compositor offers no xdg-decoration, and the compositor's own, asked through
// a decoration manager of the test's own, where it does, since no compositor CI runs offers it.

#define CHECK_SIZE(w_expected, h_expected, size)                                                                       \
    do {                                                                                                               \
        cog_size checked = (size);                                                                                     \
        CHECK_EQ_INT((w_expected), checked.w);                                                                         \
        CHECK_EQ_INT((h_expected), checked.h);                                                                         \
    } while (0)

// The window's getters as the last update read them.
static struct {
    cog_size size;
    bool fullscreen;
    float scale;
} read_in_update;

static void update_reading(void *) {
    read_in_update.size = platform_api->get_window_size();
    read_in_update.fullscreen = platform_api->is_window_fullscreen();
    read_in_update.scale = platform_api->get_window_scale();
}

// What the window read after its first step.
static struct {
    bool framed;
    struct xdg_toplevel *toplevel;
    cog_size size;
} window_read;

static int body_reading_the_window(void *) {
    platform_api->test_step();
    window_read.framed = cog_wayland_libdecor_frame();
    window_read.toplevel = cog_wayland_toplevel();
    window_read.size = read_in_update.size;
    return 0;
}

TEST_CHILD(wayland_frames_the_window_with_libdecor) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_window, nullptr));
    CHECK(window_read.framed);
    CHECK(window_read.toplevel);
    CHECK_SIZE(320, 240, window_read.size);
}

TEST(under_a_compositor_without_xdg_decoration_the_wayland_window_gets_a_libdecor_frame_sized_without_decorations) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    if (compositor.xdg_decoration) SKIP("the Wayland compositor offers xdg-decoration, so it decorates the window");
    const char *no_libdecor = cog_libdecor_load();
    if (no_libdecor) SKIP("%s", no_libdecor);
    struct test_child child;
    SPAWN(wayland_frames_the_window_with_libdecor, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// The requests the fake decoration manager and decoration are given, heard in order.
static int fake_decoration_manager, fake_decoration;
static struct xdg_toplevel *decorated_toplevel;

static struct zxdg_toplevel_decoration_v1 *get_fake_decoration(struct zxdg_decoration_manager_v1 *manager,
                                                               struct xdg_toplevel *decorated) {
    hear(manager == (void *)&fake_decoration_manager ? "get" : "get-from-another-manager");
    decorated_toplevel = decorated;
    return (struct zxdg_toplevel_decoration_v1 *)&fake_decoration;
}

static void set_fake_decoration_mode(struct zxdg_toplevel_decoration_v1 *decoration, uint32_t mode) {
    if (decoration != (void *)&fake_decoration)
        hear("set-mode-of-another");
    else
        hear(mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE ? "server-side" : "client-side");
}

static void destroy_fake_decoration(struct zxdg_toplevel_decoration_v1 *decoration) {
    hear(decoration == (void *)&fake_decoration ? "destroy" : "destroy-another");
}

TEST_CHILD(wayland_asks_for_server_side_decorations) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    cog_wayland_decoration_manager = (struct zxdg_decoration_manager_v1 *)&fake_decoration_manager;
    cog_wayland_decoration_requests = (cog_wayland_decoration_calls){
        .get = get_fake_decoration, .set_mode = set_fake_decoration_mode, .destroy = destroy_fake_decoration};
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_window, nullptr));
    CHECK(!window_read.framed);
    CHECK(window_read.toplevel && decorated_toplevel == window_read.toplevel);
    CHECK_EQ_STR("get server-side destroy ", heard);
    CHECK_SIZE(320, 240, window_read.size);
}

TEST(with_xdg_decoration_offered_the_wayland_window_asks_for_server_side_decorations_and_makes_no_libdecor_frame) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_asks_for_server_side_decorations, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// The icon, by a manager and an icon of the test's own.
static int fake_icon_manager, fake_icon;
static struct xdg_toplevel *icon_toplevel;

static struct xdg_toplevel_icon_v1 *create_fake_icon(struct xdg_toplevel_icon_manager_v1 *) {
    hear("create");
    return (struct xdg_toplevel_icon_v1 *)&fake_icon;
}

static void add_fake_icon_buffer(struct xdg_toplevel_icon_v1 *, struct wl_buffer *buffer, int32_t scale) {
    hear(buffer && scale == 1 ? "add" : "add-wrong");
}

static void set_fake_icon(struct xdg_toplevel_icon_manager_v1 *, struct xdg_toplevel *toplevel,
                          struct xdg_toplevel_icon_v1 *icon) {
    hear(icon == (void *)&fake_icon ? "set" : "set-another");
    icon_toplevel = toplevel;
}

static void destroy_fake_icon(struct xdg_toplevel_icon_v1 *) {
    hear("destroy");
}

static void run_with_a_fake_icon_manager(void) {
    unsetenv("DISPLAY");
    use_fake_surface();
    cog_wayland_icon_manager = (struct xdg_toplevel_icon_manager_v1 *)&fake_icon_manager;
    cog_wayland_icon_requests = (cog_wayland_icon_calls){
        .create = create_fake_icon, .add_buffer = add_fake_icon_buffer, .set = set_fake_icon, .destroy = destroy_fake_icon};
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_reading_the_window, nullptr));
}

TEST_CHILD(wayland_wears_the_bundles_icons) {
    cog_plugin_register_builtins();
    test_get_apis();
    put_icons();
    run_with_a_fake_icon_manager();
    CHECK_EQ_STR("create add add add set destroy ", heard);
    CHECK(icon_toplevel && icon_toplevel == window_read.toplevel);
}

TEST(with_xdg_toplevel_icon_offered_the_wayland_window_wears_the_icons_beside_the_executable) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_wears_the_bundles_icons, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

TEST_CHILD(wayland_wears_no_icon) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_with_a_fake_icon_manager();
    CHECK_EQ_STR("", heard);
}

TEST(with_no_icons_beside_the_executable_the_wayland_window_sets_none) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_wears_no_icon, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

TEST(a_wayland_icons_pixels_are_argb_with_their_colours_multiplied_by_alpha) {
    uint8_t rgba[] = {200, 100, 50, 128, 200, 100, 50, 255, 200, 100, 50, 0, 255, 255, 255, 1};
    uint32_t pixels[4];
    cog_wayland_write_icon_pixels(&(cog_decoded_image){.size = {4, 1}, .data = rgba, .data_size = sizeof rgba}, pixels);
    CHECK_EQ_UINT(0x80643219, pixels[0]);
    CHECK_EQ_UINT(0xffc86432, pixels[1]);
    CHECK_EQ_UINT(0, pixels[2]);
    CHECK_EQ_UINT(0x01010101, pixels[3]);
}

// What the compositor's outputs tell, through a connection of the test's own: how many there are, and the first's
// scale and current mode, in pixels.

static struct {
    size_t count;
    int32_t scale;
    cog_size mode;
} outputs_read;

static void ignore_output_geometry(void *, struct wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t,
                                   const char *, const char *, int32_t) {}

static void read_output_mode(void *first, struct wl_output *, uint32_t flags, int32_t width, int32_t height, int32_t) {
    if (first && (flags & WL_OUTPUT_MODE_CURRENT)) outputs_read.mode = (cog_size){width, height};
}

static void ignore_output_done(void *, struct wl_output *) {}

static void read_output_scale(void *first, struct wl_output *, int32_t factor) {
    if (first) outputs_read.scale = factor;
}

static const struct wl_output_listener output_listener = {
    .geometry = ignore_output_geometry,
    .mode = read_output_mode,
    .done = ignore_output_done,
    .scale = read_output_scale,
};

static void bind_each_output(void *, struct wl_registry *registry, uint32_t name, const char *interface,
                             uint32_t version) {
    if (strcmp(interface, "wl_output") != 0 || version < 2) return;
    struct wl_output *output = wl_registry_bind(registry, name, &wl_output_interface, 2);
    wl_output_add_listener(output, &output_listener, outputs_read.count++ == 0 ? &outputs_read : nullptr);
}

static void ignore_global_removal(void *, struct wl_registry *, uint32_t) {}

static const struct wl_registry_listener output_registry_listener = {.global = bind_each_output,
                                                             .global_remove = ignore_global_removal};

// Reads the outputs into outputs_read.
static void read_outputs(void) {
    outputs_read = (typeof(outputs_read)){.scale = 1};
    if (cog_wayland_load()) return;
    struct wl_display *display = cog_wayland.wl_display_connect(nullptr);
    if (!display) return;
    wl_registry_add_listener(wl_display_get_registry(display), &output_registry_listener, nullptr);
    cog_wayland.wl_display_roundtrip(display);
    cog_wayland.wl_display_roundtrip(display);
    cog_wayland.wl_display_disconnect(display);
}

// Fullscreen, asked of a window shown, cleared each frame, and left.

static void render_clearing(void *, cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {0, 0, 1, 1}}});
    gfx_api->pass_end();
}

static int resizes_heard;

static void count_resize(void *, cog_size) {
    resizes_heard++;
}

static struct {
    cog_size in_fullscreen, after;
    int resizes_entering;
    bool still_floating;
} fullscreen_read;

static int body_going_fullscreen(void *) {
    platform_api->test_step();
    fullscreen_read.still_floating = !read_in_update.fullscreen;
    resizes_heard = 0;
    platform_api->set_window_fullscreen(true);
    // Waits for the compositor, with no time limit.
    while (!read_in_update.fullscreen)
        if (!platform_api->test_step()) return 1;
    fullscreen_read.in_fullscreen = read_in_update.size;
    fullscreen_read.resizes_entering = resizes_heard;
    platform_api->set_window_fullscreen(false);
    while (read_in_update.fullscreen)
        if (!platform_api->test_step()) return 1;
    fullscreen_read.after = read_in_update.size;
    return 0;
}

TEST_CHILD(wayland_goes_fullscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    read_outputs();
    platform_api->on_render(render_clearing, nullptr);
    platform_api->on_window_resize(count_resize, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_going_fullscreen, nullptr));
    CHECK(fullscreen_read.still_floating);
    CHECK_SIZE(outputs_read.mode.w, outputs_read.mode.h, fullscreen_read.in_fullscreen);
    CHECK_EQ_INT(1, fullscreen_read.resizes_entering);
    CHECK_SIZE(320, 240, fullscreen_read.after);
}

TEST(wayland_fullscreen_gives_the_outputs_size_with_one_resize_and_leaving_it_restores_the_floating_size) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    read_outputs();
    if (outputs_read.count != 1)
        SKIP("the Wayland compositor has %zu outputs, so the one fullscreen fills is unknown", outputs_read.count);
    struct test_child child;
    SPAWN(wayland_goes_fullscreen, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// The size asked, in pixels, raised to the minimum asked.

static struct {
    cog_size set, logical_set, grown_to_minimum, raised_to_minimum;
    float scale;
} sizes_read;

static int body_sizing(void *) {
    platform_api->test_step();
    platform_api->set_window_size((cog_size){400, 300});
    platform_api->test_step();
    sizes_read.set = read_in_update.size;
    sizes_read.logical_set = cog_wayland_logical_size();
    sizes_read.scale = read_in_update.scale;
    platform_api->set_window_min_size((cog_size){480, 360});
    platform_api->test_step();
    sizes_read.grown_to_minimum = read_in_update.size;
    platform_api->set_window_size((cog_size){200, 100});
    platform_api->test_step();
    sizes_read.raised_to_minimum = read_in_update.size;
    return 0;
}

TEST_CHILD(wayland_sizes_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_sizing, nullptr));
    CHECK_SIZE(400, 300, sizes_read.set);
    cog_size expected = scale_to_pixels(sizes_read.logical_set, sizes_read.scale);
    CHECK_SIZE(expected.w, expected.h, sizes_read.set);
    CHECK_SIZE(480, 360, sizes_read.grown_to_minimum);
    CHECK_SIZE(480, 360, sizes_read.raised_to_minimum);
}

TEST(a_wayland_windows_size_set_reads_back_in_pixels_and_a_minimum_size_raises_it_before_and_after) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_sizes_the_window, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// Configures handed on through wayland.h: a fullscreen one demands its size and the fullscreen state, leaving it gives
// the floating size back whatever the configure suggests, a floating one's suggestion is taken by a resizable window
// and not by one that is not.

static uint32_t fullscreen_state[] = {XDG_TOPLEVEL_STATE_FULLSCREEN};

static struct {
    cog_size floating, fullscreen, fullscreen_expected, left, suggested, kept_fixed;
    bool fullscreen_read, left_read;
} read_after_configures;

static int body_taking_configures(void *) {
    platform_api->test_step();
    read_after_configures.floating = cog_wayland_logical_size();
    cog_size floating = read_after_configures.floating;
    configure_with(640, 480, fullscreen_state, 1);
    read_after_configures.fullscreen = cog_window_reported()->size;
    read_after_configures.fullscreen_expected = scale_to_pixels((cog_size){640, 480}, cog_window_reported()->scale);
    read_after_configures.fullscreen_read = cog_window_reported()->fullscreen;
    configure_with(700, 500, nullptr, 0);
    read_after_configures.left = cog_wayland_logical_size();
    read_after_configures.left_read = cog_window_reported()->fullscreen;
    configure_with(floating.w + 10, floating.h + 20, nullptr, 0);
    read_after_configures.suggested = cog_wayland_logical_size();
    platform_api->set_window_resizable(false);
    platform_api->test_step();
    configure_with(floating.w + 50, floating.h + 50, nullptr, 0);
    read_after_configures.kept_fixed = cog_wayland_logical_size();
    return 0;
}

TEST_CHILD(wayland_takes_configures) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    use_fake_surface();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_taking_configures, nullptr));
    cog_size floating = read_after_configures.floating;
    CHECK(read_after_configures.fullscreen_read);
    CHECK_SIZE(read_after_configures.fullscreen_expected.w, read_after_configures.fullscreen_expected.h,
               read_after_configures.fullscreen);
    CHECK(!read_after_configures.left_read);
    CHECK_SIZE(floating.w, floating.h, read_after_configures.left);
    CHECK_SIZE(floating.w + 10, floating.h + 20, read_after_configures.suggested);
    CHECK_SIZE(floating.w + 10, floating.h + 20, read_after_configures.kept_fixed);
}

TEST(a_wayland_fullscreen_configure_demands_its_size_leaving_gives_back_the_floating_size_and_a_fixed_window_keeps_it) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_takes_configures, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

// The scale: the outputs' where the compositor offers no fractional scale, the size in pixels the logical size times
// it; a change keeps the logical size, giving a resize.

// The window before the scale changed, and after.
static struct {
    cog_size size, logical;
    float scale;
} unscaled, rescaled;

static int body_rescaling(void *) {
    platform_api->test_step();
    unscaled.size = read_in_update.size;
    unscaled.logical = cog_wayland_logical_size();
    unscaled.scale = read_in_update.scale;
    heard[0] = '\0';
    cog_wayland_take_scale(unscaled.scale * 2);
    rescaled.logical = cog_wayland_logical_size();
    rescaled.size = cog_window_reported()->size;
    rescaled.scale = cog_window_reported()->scale;
    platform_api->test_step();
    return 0;
}

TEST_CHILD(wayland_scales_the_window) {
    cog_plugin_register_builtins();
    test_get_apis();
    unsetenv("DISPLAY");
    platform_api->on_update(update_reading, nullptr);
    ask_compositor();
    read_outputs();
    use_fake_surface();
    platform_api->on_window_resize(hear_resize, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_rescaling, nullptr));
    if (!compositor.fractional_scale) CHECK_EQ_FLOAT((float)outputs_read.scale, unscaled.scale, 0);
    CHECK_SIZE(320, 240, unscaled.size);
    cog_size expected = scale_to_pixels(unscaled.logical, unscaled.scale);
    CHECK_SIZE(expected.w, expected.h, unscaled.size);
    CHECK_SIZE(unscaled.logical.w, unscaled.logical.h, rescaled.logical);
    CHECK_EQ_FLOAT(unscaled.scale * 2, rescaled.scale, 0);
    CHECK_SIZE(640, 480, rescaled.size);
    // The resize the new scale gave, first of any the compositor's events gave after it.
    static const char resized[] = "resize 640x480 ";
    if (strncmp(heard, resized, strlen(resized)) != 0) CHECK_EQ_STR(resized, heard);
}

TEST(a_wayland_windows_scale_is_its_outputs_its_size_in_pixels_the_logical_size_times_it_and_a_change_resizes_it) {
    SKIP_WITHOUT_WAYLAND_COMPOSITOR();
    struct test_child child;
    SPAWN(wayland_scales_the_window, &child);
    drop_anyway_lines(&child);
    check_child(&child);
}

#endif
