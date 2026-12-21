// The web's window, the page's canvas: its size in pixels its box times the device pixel ratio, following the page's
// viewport and the ratio, with the window's size sizing the box; the scale the ratio; the title the page's, set at the
// next frame; the minimum size and resizability ignored; focus the page's, a blur releasing what is held; and a hidden
// page suspending the app inside its visibility change, shown again resuming it with nothing caught up; fullscreen and
// the pointer lock taken at the next trusted click, not at a dispatched one or an Escape, followed as the browser
// leaves them, and logged as it refuses them; the cursor's CSS cursor; and the display's size and refresh rate (api.md,
// Window, Window events and lifecycle; architecture.md, Window, Window events and lifecycle). cog_test_run runs once
// per page, so each test runs its body in a child, on a fake surface, so no GPU device is made; the page's events are
// dispatched by the body's scripts, and trusted input comes from the runner.

#include "platform/builtin/platform.h"
#include "cog.h"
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
    bool fullscreen;
    bool cursor_locked;
    cog_size display_size;
    float refresh_rate;
    cog_rect keyboard_area;
} read_in_update;

static void update_reading(void *) {
    hear("update ");
    read_in_update.size = platform_api->get_window_size();
    read_in_update.scale = platform_api->get_window_scale();
    read_in_update.focused = platform_api->has_window_focus();
    read_in_update.key_down = platform_api->is_key_down(COG_KEY_A);
    read_in_update.key_released = platform_api->is_key_released(COG_KEY_A);
    read_in_update.fullscreen = platform_api->is_window_fullscreen();
    read_in_update.cursor_locked = platform_api->is_cursor_locked();
    read_in_update.display_size = platform_api->get_display_size();
    read_in_update.refresh_rate = platform_api->get_display_refresh_rate();
    read_in_update.keyboard_area = platform_api->get_window_keyboard_area();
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
    platform_api->on_update(update_reading, nullptr);
    platform_api->on_window_resize(hear_resize, nullptr);
    platform_api->on_window_focus(hear_focus, nullptr);
    platform_api->on_app_suspend(hear_suspend, nullptr);
    platform_api->on_app_resume(hear_resume, nullptr);
    return cog_test_run(&(cog_test_desc){.size = {320, 240}}, body_checking, (void *)checks);
}

// Steps once, and gives what it heard, emptied.
static const char *step_taking_heard(void) {
    static char taken[sizeof heard];
    heard[0] = 0;
    platform_api->test_step();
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
    platform_api->test_step();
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
    cog_plugin_register_builtins();
    test_get_apis();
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
    platform_api->set_window_size((cog_size){301, 201});
    CHECK_EQ_STR("resize 301x201 update ", step_taking_heard());
    CHECK(test_web_run_script("const box = document.querySelector('canvas').getBoundingClientRect();"
                              "return box.width === 150.5 && box.height === 100.5;"));
}

TEST_CHILD(web_window_at_a_ratio_of_2) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_at_a_ratio_of_2));
}

TEST(on_the_web_at_a_device_pixel_ratio_of_2_the_scale_is_2_and_the_size_twice_the_box) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_at_a_ratio_of_2, &child);
    check_child(&child);
}

// The on-screen keyboard's area: none on a desktop; navigator.virtualKeyboard's rectangle where it tells one, else the
// strip the visual viewport loses at the bottom, each in the canvas's pixels and cut to it, both stood in for by the
// body's scripts, the browser's own given back after.

#define CHECK_KEYBOARD_AREA(x_expected, y_expected, w_expected, h_expected)                                          \
    do {                                                                                                               \
        CHECK_EQ_FLOAT(x_expected, read_in_update.keyboard_area.x, 0);                                                 \
        CHECK_EQ_FLOAT(y_expected, read_in_update.keyboard_area.y, 0);                                                 \
        CHECK_EQ_FLOAT(w_expected, read_in_update.keyboard_area.w, 0);                                                 \
        CHECK_EQ_FLOAT(h_expected, read_in_update.keyboard_area.h, 0);                                                 \
    } while (0)

static void check_the_keyboard_area(void) {
    platform_api->test_step();
    CHECK_KEYBOARD_AREA(0, 0, 0, 0);
    // The canvas's top in the viewport, kept for the stand-ins.
    test_web_run_script("window.cogCanvasTop = document.querySelector('canvas').getBoundingClientRect().top;"
                        "window.cogVisualViewport = Object.getOwnPropertyDescriptor(window, 'visualViewport');");
    // A keyboard across the viewport from 140 pixels into the canvas, reaching past its bottom.
    test_web_run_script("Object.defineProperty(navigator, 'virtualKeyboard', {configurable: true, value: "
                        "{boundingRect: new DOMRect(0, window.cogCanvasTop + 140, 4000, 4000)}});");
    platform_api->test_step();
    CHECK_KEYBOARD_AREA(0, 140, 320, 100);
    // Without it, the visual viewport ending 200 pixels into the canvas.
    test_web_run_script("Object.defineProperty(navigator, 'virtualKeyboard', {configurable: true, value: undefined});"
                        "Object.defineProperty(window, 'visualViewport', {configurable: true, value: "
                        "{offsetTop: 0, height: window.cogCanvasTop + 200}});");
    platform_api->test_step();
    CHECK_KEYBOARD_AREA(0, 200, 320, 40);
    test_web_run_script("delete navigator.virtualKeyboard;"
                        "if (window.cogVisualViewport)"
                        "    Object.defineProperty(window, 'visualViewport', window.cogVisualViewport);"
                        "else"
                        "    delete window.visualViewport;");
    platform_api->test_step();
    CHECK_KEYBOARD_AREA(0, 0, 0, 0);
}

TEST_CHILD(web_window_reads_the_keyboard_area) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_keyboard_area));
}

TEST(on_the_web_the_keyboard_area_is_the_virtual_keyboards_rectangle_else_what_the_visual_viewport_loses_cut_to_the_canvas) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_reads_the_keyboard_area, &child);
    check_child(&child);
}

// The title: the page's own until set, then the one set from the next frame.

static void check_setting_the_title(void) {
    platform_api->test_step();
    CHECK(test_web_run_script("return document.title === 'cog test program';"));
    platform_api->set_window_title("Game");
    CHECK(test_web_run_script("return document.title === 'cog test program';"));
    platform_api->test_step();
    CHECK(test_web_run_script("return document.title === 'Game';"));
}

TEST_CHILD(web_window_sets_the_title) {
    cog_plugin_register_builtins();
    test_get_apis();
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
    platform_api->test_step();
    platform_api->set_window_min_size((cog_size){2000, 2000});
    platform_api->set_window_resizable(false);
    CHECK_EQ_STR("update ", step_taking_heard());
    CHECK_EQ_INT(320, read_in_update.size.w);
    CHECK_EQ_INT(240, read_in_update.size.h);
    CHECK(test_web_run_script("const canvas = document.querySelector('canvas');"
                              "return canvas.style.width === '320px' && canvas.style.height === '240px';"));
}

TEST_CHILD(web_window_ignores_the_minimum_size_and_resizability) {
    cog_plugin_register_builtins();
    test_get_apis();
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
    platform_api->test_step();
    platform_api->test_key_down(COG_KEY_A);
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
    cog_plugin_register_builtins();
    test_get_apis();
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
    platform_api->test_step();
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
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_hiding_the_page));
}

TEST(on_the_web_a_hidden_page_runs_the_last_update_at_once_none_while_hidden_and_resumes_shown) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_suspends_while_hidden, &child);
    check_child(&child);
}

// Fullscreen: asked, the canvas stays windowed through a dispatched click and a trusted Escape, which give no user
// activation, and goes fullscreen at the next trusted click, read from the next update; the browser leaving it reads
// windowed, and so does the game asking it off.

static const char canvas_is_fullscreen[] = "return document.fullscreenElement === document.querySelector('canvas');";

// A click dispatched on the canvas by the page's script, untrusted: a mouse button's down, up and click.
static const char dispatch_click[] =
    "const canvas = document.querySelector('canvas');"
    "for (const type of ['pointerdown', 'mousedown', 'pointerup', 'mouseup', 'click'])"
    "  canvas.dispatchEvent(new (type.startsWith('pointer') ? PointerEvent : MouseEvent)(type,"
    "    {bubbles: true, clientX: 160, clientY: 120, pointerType: 'mouse'}));";

// Where the runner's trusted clicks land: the canvas's middle, the child's page at the top left of the viewport.
static void click_the_canvas(void) {
    test_web_trusted_click(160, 120);
}

// Steps while the page's script says so, with no time limit.
static void step_while(const char *script) {
    while (test_web_run_script(script)) platform_api->test_step();
}

// The marker a child writes for its parent to skip on, when the browser refuses what the test needs.
#define REFUSED_HERE "refused by this browser\n"

static void check_fullscreen_at_the_next_click(void) {
    test_web_run_script("document.addEventListener('fullscreenerror', () => window.cogRefused = true);");
    // A click with nothing asked does nothing, and focuses the child's page, so its Escape reaches it.
    click_the_canvas();
    platform_api->test_step();
    platform_api->set_window_fullscreen(true);
    platform_api->test_step();
    test_web_trusted_key_press("Escape");
    test_web_run_script(dispatch_click);
    platform_api->test_step();
    platform_api->test_step();
    CHECK(!test_web_run_script(canvas_is_fullscreen));
    CHECK(!read_in_update.fullscreen);
    click_the_canvas();
    step_while("return document.fullscreenElement === null && !window.cogRefused;");
    if (test_web_run_script("return window.cogRefused === true;")) {
        printf(REFUSED_HERE);
        return;
    }
    CHECK(test_web_run_script(canvas_is_fullscreen));
    platform_api->test_step();
    CHECK(read_in_update.fullscreen);
    // Left through the browser.
    test_web_run_script("document.exitFullscreen();");
    step_while(canvas_is_fullscreen);
    platform_api->test_step();
    CHECK(!read_in_update.fullscreen);
    // Asked again, then asked off by the game.
    platform_api->set_window_fullscreen(true);
    platform_api->test_step();
    click_the_canvas();
    step_while("return document.fullscreenElement === null;");
    platform_api->test_step();
    CHECK(read_in_update.fullscreen);
    platform_api->set_window_fullscreen(false);
    platform_api->test_step();
    step_while(canvas_is_fullscreen);
    platform_api->test_step();
    CHECK(!read_in_update.fullscreen);
}

TEST_CHILD(web_window_goes_fullscreen_at_the_next_click) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_fullscreen_at_the_next_click));
}

TEST(on_the_web_fullscreen_waits_for_a_trusted_click_and_follows_the_browser_leaving_it) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_goes_fullscreen_at_the_next_click, &child);
    if (strstr(child.output, REFUSED_HERE)) SKIP("this browser refuses fullscreen to the test's page");
    check_child(&child);
}

// The lock: asked, the pointer stays free through a dispatched click and a trusted Escape, and is locked at the next
// trusted click, read from the next update; the browser letting it go reads unlocked.

static const char canvas_holds_the_lock[] = "return document.pointerLockElement === document.querySelector('canvas');";

static void check_locking_at_the_next_click(void) {
    test_web_run_script("document.addEventListener('pointerlockerror', () => window.cogRefused = true);");
    click_the_canvas();
    platform_api->test_step();
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    test_web_trusted_key_press("Escape");
    test_web_run_script(dispatch_click);
    platform_api->test_step();
    platform_api->test_step();
    CHECK(!test_web_run_script(canvas_holds_the_lock));
    CHECK(!read_in_update.cursor_locked);
    click_the_canvas();
    step_while("return document.pointerLockElement === null && !window.cogRefused;");
    if (test_web_run_script("return window.cogRefused === true;")) {
        printf(REFUSED_HERE);
        return;
    }
    CHECK(test_web_run_script(canvas_holds_the_lock));
    platform_api->test_step();
    CHECK(read_in_update.cursor_locked);
    // Let go by the browser.
    test_web_run_script("document.exitPointerLock();");
    step_while(canvas_holds_the_lock);
    platform_api->test_step();
    CHECK(!read_in_update.cursor_locked);
}

TEST_CHILD(web_window_locks_the_pointer_at_the_next_click) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_locking_at_the_next_click));
}

TEST(on_the_web_the_lock_waits_for_a_trusted_click_and_follows_the_browser_letting_it_go) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_locks_the_pointer_at_the_next_click, &child);
    if (strstr(child.output, REFUSED_HERE)) SKIP("this browser refuses the pointer lock to the test's page");
    check_child(&child);
}

// Refusals: the browser refusing fullscreen or the lock, stood in for by the canvas's requests replaced with ones that
// refuse, leaves both off and logs why.

static void check_refusals(void) {
    test_web_run_script("const refuse = (what) => function () { return Promise.reject(new TypeError(what)); };"
                        "HTMLCanvasElement.prototype.requestFullscreen = refuse('no fullscreen today');"
                        "HTMLCanvasElement.prototype.requestPointerLock = refuse('no lock today');");
    platform_api->test_step();
    platform_api->set_window_fullscreen(true);
    platform_api->set_cursor_locked(true);
    platform_api->test_step();
    click_the_canvas();
    platform_api->test_step();
    platform_api->test_step();
    CHECK(!read_in_update.fullscreen);
    CHECK(!read_in_update.cursor_locked);
}

TEST_CHILD(web_window_logs_refusals) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_refusals));
}

TEST(on_the_web_fullscreen_or_a_lock_the_browser_refuses_stays_off_and_is_logged_with_why) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_logs_refusals, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "platform_api->set_window_fullscreen: the browser refused fullscreen: no fullscreen today\n"));
    CHECK(strstr(child.output, "platform_api->set_cursor_locked: the browser refused the pointer lock: no lock today\n"));
}

// The cursor: the arrow's CSS cursor until set, each shape's from the step after it is set, none while hidden, and
// a shape set while hidden shown once visible again.

static const char *const css_cursors[] = {"default",   "text",        "pointer",     "crosshair",
                                          "ew-resize", "ns-resize",   "not-allowed", "wait",
                                          "nwse-resize", "nesw-resize", "move"};

static bool canvas_cursor_is(const char *css) {
    char script[128];
    snprintf(script, sizeof script, "return document.querySelector('canvas').style.cursor === '%s';", css);
    return test_web_run_script(script);
}

static void check_setting_the_cursor(void) {
    platform_api->test_step();
    CHECK(canvas_cursor_is("default"));
    for (cog_cursor shape = COG_CURSOR_ARROW; shape <= COG_CURSOR_MOVE; shape++) {
        platform_api->set_cursor(shape);
        CHECK(canvas_cursor_is(css_cursors[shape ? shape - 1 : 0]));
        platform_api->test_step();
        CHECK(canvas_cursor_is(css_cursors[shape]));
    }
    platform_api->set_cursor_visible(false);
    platform_api->test_step();
    CHECK(canvas_cursor_is("none"));
    platform_api->set_cursor(COG_CURSOR_HAND);
    platform_api->test_step();
    CHECK(canvas_cursor_is("none"));
    platform_api->set_cursor_visible(true);
    platform_api->test_step();
    CHECK(canvas_cursor_is("pointer"));
}

TEST_CHILD(web_window_sets_the_cursor) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_setting_the_cursor));
}

TEST(on_the_web_each_cursor_is_its_css_cursor_on_the_canvas_and_hiding_sets_none) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_sets_the_cursor, &child);
    check_child(&child);
}

// The cursor's setters open no canvas: frames of the canvas's window, as cog_run's while windowless, leave it
// untouched, and it opens with them only once a window setter asks for it.

static void check_setting_the_cursor_windowless(void) {
    platform_api->set_cursor(COG_CURSOR_CROSSHAIR);
    platform_api->set_cursor_visible(false);
    platform_api->set_cursor_locked(true);
    for (int i = 0; i < 3; i++) platform_api->test_step();
    CHECK(!platform_api->is_window_created());
    CHECK(canvas_cursor_is(""));
    CHECK(test_web_run_script("return document.querySelector('canvas').style.width === '';"));
    platform_api->set_window_title("Game");
    platform_api->test_step();
    platform_api->test_step();
    CHECK(platform_api->is_window_created());
    CHECK(canvas_cursor_is("none"));
}

TEST_CHILD(web_window_stays_closed_after_the_cursor_setters) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    cog_hooks.begin_frame = cog_web_window_begin_frame;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking,
                                     (void *)check_setting_the_cursor_windowless));
}

TEST(on_the_web_the_cursors_setters_open_no_canvas_and_apply_as_it_opens) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_stays_closed_after_the_cursor_setters, &child);
    check_child(&child);
}

// The display: the screen's size times the device pixel ratio, following the ratio, and the refresh rate the
// animation frames come at, measured from their timestamps, which a slow frame now and then leaves as it is. The test
// gives the frames their timestamps, 1/72 s apart but every tenth frame's, 100 ms, so the rate does not rest on the
// real frames' timing.

static void check_the_display(void) {
    test_web_run_script("const requestFrame = window.requestAnimationFrame.bind(window);"
                        "let frames = 0, time = performance.now();"
                        "window.requestAnimationFrame = (callback) => requestFrame(() => {"
                        "  time += ++frames % 10 === 0 ? 100 : 1000 / 72;"
                        "  callback(time);"
                        "});");
    for (int i = 0; i < 40; i++) platform_api->test_step();
    CHECK_EQ_INT(test_web_run_script("return Math.round(screen.width * devicePixelRatio);"),
                 read_in_update.display_size.w);
    CHECK_EQ_INT(test_web_run_script("return Math.round(screen.height * devicePixelRatio);"),
                 read_in_update.display_size.h);
    CHECK_EQ_FLOAT(72, read_in_update.refresh_rate, 0.001);
    test_web_run_script("Object.defineProperty(window, 'devicePixelRatio', {get: () => 2, configurable: true});");
    platform_api->test_step();
    CHECK_EQ_INT(test_web_run_script("return screen.width * 2;"), read_in_update.display_size.w);
    CHECK_EQ_INT(test_web_run_script("return screen.height * 2;"), read_in_update.display_size.h);
}

TEST_CHILD(web_window_reads_the_display) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, run_windowed(check_the_display));
}

TEST(on_the_web_the_display_is_the_screen_times_the_ratio_at_the_rate_the_animation_frames_come) {
    SKIP_WITHOUT_WEBGPU();
    struct test_child child;
    SPAWN(web_window_reads_the_display, &child);
    check_child(&child);
}

#endif
