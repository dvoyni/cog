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

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "gfx/gfx.h"
#include "platform/linux/wayland.h"
#include "platform/linux/x11.h"
#include "probe.h"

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
    setenv("WAYLAND_DISPLAY", "cog-test-display", 1);
    cog_wayland_library = "libcog-test-no-such-wayland.so.0";
    cog_xlib_library = "libcog-test-no-such-x11.so.6";
    cog_set_window_title("cog");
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
    bool asked, answered, xdg_shell, fifo, wayland_if_x11;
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
    cog_gfx_pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = {1, 0, 0, 1}}});
    cog_gfx_pass_end();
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
    if (cog_gfx_get_screen_format() == COG_GFX_FORMAT_BGRA8_SRGB) r = 0, b = 255;
    PROBE({0, 0, {r, 0, b, 255}}, {319, 0, {r, 0, b, 255}}, {0, 239, {r, 0, b, 255}}, {319, 239, {r, 0, b, 255}},
          {160, 120, {r, 0, b, 255}});
}

static int body_clearing(void *) {
    cog_test_step();
    note_the_window_system();
    check_cleared_red();
    return 0;
}

TEST_CHILD(wayland_reads_the_cleared_window_without_display) {
    unsetenv("DISPLAY");
    cog_on_render(render_clearing_red, nullptr);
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
    unsetenv("DISPLAY");
    cog_on_render(render_clearing_red, nullptr);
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
    cog_test_step();
    note_the_window_system();
    return 0;
}

TEST_CHILD(wayland_leaves_the_window_to_x11_without_fifo_v1) {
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

static void configure(int32_t width, int32_t height, bool activated) {
    uint32_t states[] = {XDG_TOPLEVEL_STATE_ACTIVATED};
    cog_wayland_hear_toplevel_configure(width, height, states, activated ? 1 : 0);
    cog_wayland_take_configure();
}

static int body_configuring_and_closing(void *) {
    cog_test_step();
    note_the_window_system();
    heard[0] = '\0';
    // At the size the compositor gave, which may be its own, as a kiosk's is.
    cog_size given = cog_window_reported()->size;
    configure(given.w, given.h, false);
    configure(given.w, given.h, true);
    configure(400, 300, true);
    cog_test_step();
    snprintf(heard_after_configures, sizeof heard_after_configures, "%s", heard);
    cog_wayland_hear_toplevel_close();
    stepped_after_close = cog_test_step();
    return 0;
}

TEST_CHILD(wayland_configures_and_closes) {
    unsetenv("DISPLAY");
    use_fake_surface();
    cog_on_window_resize(hear_resize, nullptr);
    cog_on_window_focus(hear_focus, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_configuring_and_closing, nullptr));
    CHECK(opened_on_wayland);
    // A blur first where the compositor had activated the window.
    const char *after_blur = heard_after_configures;
    if (strncmp(after_blur, "blur ", 5) == 0) after_blur += 5;
    static const char expected[] = "focus resize 400x300 ";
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

#endif
