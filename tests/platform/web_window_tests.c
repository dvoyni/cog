// The web's window, the page's canvas: its size in pixels its box times the device pixel ratio, following the page's
// viewport and the ratio, with the window's size sizing the box; the scale the ratio; the title the page's, set at the
// next frame; the minimum size and resizability ignored; focus the page's, a blur releasing what is held; and a hidden
// page suspending the app inside its visibility change, shown again resuming it with nothing caught up (api.md,
// Window, Window events and lifecycle; architecture.md, Window, Window events and lifecycle). cog_test_run runs once
// per page, so each test runs its body in a child, on a fake surface, so no GPU device is made; the page's events are
// dispatched by the body's scripts.

#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// What the callbacks heard, in order, each as words and a space, the update's last: read and emptied by the body.
static char heard[512];

static void hear(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void hear(const char *format, ...) {
    size_t length = strlen(heard);
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(heard + length, sizeof heard - length, format, arguments);
    va_end(arguments);
}

static void hear_resize(void *, cog_size size) {
    hear("resize %dx%d ", (int)size.w, (int)size.h);
}

static void hear_focus(void *, bool focused) {
    hear("focus %s ", focused ? "gained" : "lost");
}

static void hear_suspend(void *) {
    hear("suspend ");
}

static void hear_resume(void *) {
    hear("resume ");
}

// What the last update read.
static struct {
    cog_size size;
    float scale;
    bool focused;
    bool key_down, key_released;
} read_in_update;

static void update_reading(void *) {
    hear("update ");
    read_in_update.size = cog_get_window_size();
    read_in_update.scale = cog_get_window_scale();
    read_in_update.focused = cog_has_window_focus();
    read_in_update.key_down = cog_is_key_down(COG_KEY_A);
    read_in_update.key_released = cog_is_key_released(COG_KEY_A);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

// Calls the checks a body makes, its payload; the checks return early as one fails.
static int body_checking(void *payload) {
    ((void (*)(void))payload)();
    return 0;
}

// A fake surface and every callback heard, then checks called from the body, on a 320 by 240 canvas.
static int run_windowed(void (*checks)(void)) {
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_on_update(update_reading, nullptr);
    cog_on_window_resize(hear_resize, nullptr);
    cog_on_window_focus(hear_focus, nullptr);
    cog_on_app_suspend(hear_suspend, nullptr);
    cog_on_app_resume(hear_resume, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_checking, (void *)checks);
}

// Steps once, and gives what it heard, emptied.
static const char *step_taking_heard(void) {
    static char taken[sizeof heard];
    heard[0] = 0;
    cog_test_step();
    snprintf(taken, sizeof taken, "%s", heard);
    heard[0] = 0;
    return taken;
}

#define SKIP_WITHOUT_WEBGPU()                                                                                          \
    do {                                                                                                               \
        if (!test_web_run_script("return navigator.gpu !== undefined"))                                                \
            SKIP("the browser has no WebGPU, which the canvas needs");                                                 \
    } while (0)

// The viewport resized: the canvas, laid out at half the viewport, reads the new size in pixels, with one resize.

static void check_resizing_the_viewport(void) {
    // The viewport's size kept to give back, and the one it takes: 200 by 100 CSS pixels smaller, sides even.
    test_web_run_script("window.cogViewport = [window.top.innerWidth, window.top.innerHeight];"
                        "window.cogResized = [(window.top.innerWidth - 200) & ~1, (window.top.innerHeight - 100) & ~1];"
                        "const canvas = document.querySelector('canvas');"
                        "canvas.style.width = '50vw';"
                        "canvas.style.height = '50vh';");
    cog_test_step();
    test_web_resize_viewport(test_web_run_script("return window.cogResized[0];"),
                             test_web_run_script("return window.cogResized[1];"));
    cog_size expected = {test_web_run_script("return Math.round(window.cogResized[0] / 2 * devicePixelRatio);"),
                         test_web_run_script("return Math.round(window.cogResized[1] / 2 * devicePixelRatio);")};
    // Stepped until the update reads the new size, should the page's layout follow the viewport a frame late: the
    // step that reads it heard the one resize.
    const char *heard_in_step;
    do heard_in_step = step_taking_heard();
    while (read_in_update.size.w != expected.w || read_in_update.size.h != expected.h);
    char expected_heard[64];
    snprintf(expected_heard, sizeof expected_heard, "resize %dx%d update ", (int)expected.w, (int)expected.h);
    CHECK_EQ_STR(expected_heard, heard_in_step);
    CHECK_EQ_INT(expected.w, test_web_run_script("return document.querySelector('canvas').width;"));
    CHECK_EQ_INT(expected.h, test_web_run_script("return document.querySelector('canvas').height;"));
    CHECK_EQ_STR("update ", step_taking_heard());
    test_web_resize_viewport(test_web_run_script("return window.cogViewport[0];"),
                             test_web_run_script("return window.cogViewport[1];"));
}

TEST_CHILD(web_window_follows_the_viewport) {
    CHECK_EQ_INT(0, run_windowed(check_resizing_the_viewport));
}

TEST(on_the_web_resizing_the_viewport_resizes_the_canvas_laid_out_in_it_with_one_resize) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_follows_the_viewport, &child);
    check_child(&child);
}

// A device pixel ratio of 2: the scale reads 2 and the size is twice the box, a resize; the window's size then sizes
// the box to half as many CSS pixels.

static void check_at_a_ratio_of_2(void) {
    CHECK_EQ_STR("update ", step_taking_heard());
    CHECK_EQ_FLOAT(1, read_in_update.scale, 0);
    CHECK_EQ_INT(320, read_in_update.size.w);
    test_web_run_script("Object.defineProperty(window, 'devicePixelRatio', {get: () => 2, configurable: true});");
    CHECK_EQ_STR("resize 640x480 update ", step_taking_heard());
    CHECK_EQ_FLOAT(2, read_in_update.scale, 0);
    CHECK_EQ_INT(320, test_web_run_script("return document.querySelector('canvas').getBoundingClientRect().width;"));
    CHECK_EQ_INT(240, test_web_run_script("return document.querySelector('canvas').getBoundingClientRect().height;"));
    CHECK_EQ_INT(640, read_in_update.size.w);
    CHECK_EQ_INT(480, read_in_update.size.h);
    cog_set_window_size((cog_size){301, 201});
    CHECK_EQ_STR("resize 301x201 update ", step_taking_heard());
    CHECK(test_web_run_script("const box = document.querySelector('canvas').getBoundingClientRect();"
                              "return box.width === 150.5 && box.height === 100.5;"));
}

TEST_CHILD(web_window_at_a_ratio_of_2) {
    CHECK_EQ_INT(0, run_windowed(check_at_a_ratio_of_2));
}

TEST(on_the_web_at_a_device_pixel_ratio_of_2_the_scale_is_2_and_the_size_twice_the_box) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_at_a_ratio_of_2, &child);
    check_child(&child);
}

// The title: the page's own until set, then the one set from the next frame.

static void check_setting_the_title(void) {
    cog_test_step();
    CHECK(test_web_run_script("return document.title === 'cog test program';"));
    cog_set_window_title("Game");
    CHECK(test_web_run_script("return document.title === 'cog test program';"));
    cog_test_step();
    CHECK(test_web_run_script("return document.title === 'Game';"));
}

TEST_CHILD(web_window_sets_the_title) {
    CHECK_EQ_INT(0, run_windowed(check_setting_the_title));
}

TEST(on_the_web_the_title_is_the_pages_own_until_set_and_the_one_set_from_the_next_frame) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_sets_the_title, &child);
    check_child(&child);
}

// The minimum size and resizability change nothing: neither the size nor the box.

static void check_setting_the_ignored(void) {
    cog_test_step();
    cog_set_window_min_size((cog_size){2000, 2000});
    cog_set_window_resizable(false);
    CHECK_EQ_STR("update ", step_taking_heard());
    CHECK_EQ_INT(320, read_in_update.size.w);
    CHECK_EQ_INT(240, read_in_update.size.h);
    CHECK(test_web_run_script("const canvas = document.querySelector('canvas');"
                              "return canvas.style.width === '320px' && canvas.style.height === '240px';"));
}

TEST_CHILD(web_window_ignores_the_minimum_size_and_resizability) {
    CHECK_EQ_INT(0, run_windowed(check_setting_the_ignored));
}

TEST(on_the_web_the_minimum_size_and_resizability_change_nothing) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_ignores_the_minimum_size_and_resizability, &child);
    check_child(&child);
}

// Focus: the page's blur and focus events tell it, and a blur releases a key held.

static const char dispatch_focus[] = "window.dispatchEvent(new Event('focus'));";
static const char dispatch_blur[] = "window.dispatchEvent(new Event('blur'));";

static void check_losing_focus(void) {
    // Focused first, whether the page had focus or not.
    test_web_run_script(dispatch_focus);
    cog_test_step();
    cog_test_key_down(COG_KEY_A);
    CHECK_EQ_STR("update ", step_taking_heard());
    CHECK(read_in_update.focused);
    CHECK(read_in_update.key_down);
    test_web_run_script(dispatch_blur);
    CHECK_EQ_STR("focus lost update ", step_taking_heard());
    CHECK(!read_in_update.focused);
    CHECK(!read_in_update.key_down);
    CHECK(read_in_update.key_released);
    test_web_run_script(dispatch_focus);
    CHECK_EQ_STR("focus gained update ", step_taking_heard());
    CHECK(read_in_update.focused);
}

TEST_CHILD(web_window_follows_the_pages_focus) {
    CHECK_EQ_INT(0, run_windowed(check_losing_focus));
}

TEST(on_the_web_blur_and_focus_tell_the_windows_focus_and_a_blur_releases_a_key_held) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_follows_the_pages_focus, &child);
    check_child(&child);
}

// A hidden page: the last update runs inside the visibility change, none while hidden, and shown again the next
// step's single update hears resume first.

static const char *dispatch_visibility(const char *state) {
    static char script[256];
    snprintf(script, sizeof script,
             "Object.defineProperty(document, 'visibilityState', {get: () => '%s', configurable: true});"
             "document.dispatchEvent(new Event('visibilitychange'));",
             state);
    return script;
}

static void check_hiding_the_page(void) {
    cog_test_step();
    heard[0] = 0;
    test_web_run_script(dispatch_visibility("hidden"));
    CHECK_EQ_STR("suspend update ", heard);
    for (int i = 0; i < 5; i++) CHECK_EQ_STR("", step_taking_heard());
    test_web_run_script(dispatch_visibility("visible"));
    CHECK_EQ_STR("", heard);
    CHECK_EQ_STR("resume update ", step_taking_heard());
    CHECK_EQ_STR("update ", step_taking_heard());
}

TEST_CHILD(web_window_suspends_while_hidden) {
    CHECK_EQ_INT(0, run_windowed(check_hiding_the_page));
}

TEST(on_the_web_a_hidden_page_runs_the_last_update_at_once_none_while_hidden_and_resumes_shown) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_suspends_while_hidden, &child);
    check_child(&child);
}

#endif
