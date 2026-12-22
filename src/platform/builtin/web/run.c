// cog_run on the web, builtin platform's run, which returns at once: the browser drives the frames from then on,
// through cog.js's requestAnimationFrame, each cog_web_frame, base's. Beside it, cog_test_run, builtin platform's
// test_run, whose steps wait for the browser's frames through JSPI, and what cog.js calls as the page's visibility
// changes (architecture.md, Main loop, Entry points and Testing).

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "cog.h"

// cog.js's: once main returns, it runs a frame of the loop on every animation frame, rather than ending the game with
// main's exit code.
[[clang::import_module("cog"), clang::import_name("start_frames")]] void cog_web_start_frames(void);

// cog.js's: from the loop's start until the game stops, tells the game of the page's focus and its visibility.
[[clang::import_module("cog"), clang::import_name("watch_page_focus_and_visibility")]] void
cog_web_watch_page_focus_and_visibility(void);

static void start_loop(void) {
    cog_loop_start();
    cog_device_start();
    cog_web_watch_page_focus_and_visibility();
}

// The window's frames, gfx's, unless a test put its own in place.
static void use_window_hooks(void) {
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_loop_present_window;
}

// cog_run's step 1: the gamepads read, then the window's.
static void begin_frame(void) {
    cog_web_read_gamepads();
    cog_web_window_begin_frame();
}

// Ends the loop, letting go what the engine held, with the gamepads read no more.
static void end_loop(void) {
    cog_loop_stop();
    cog_device_stop();
    cog_web_gamepads_stop();
}

void platform_run(void) {
    use_window_hooks();
    cog_web_end_loop = end_loop;
    cog_hooks.begin_frame = begin_frame;
    start_loop();
    cog_web_watch_keyboard();
    cog_web_gamepads_start();
    cog_web_start_frames();
}

// A test's step 1: the browser waited for; then the gamepads read if the test started them, then the step 1 of the
// window, or of the test where it put its own in place.
static void (*test_begin_frame)(void);

static void begin_test_step(void) {
    cog_web_wait_for_test_step();
    cog_web_read_gamepads();
    if (test_begin_frame) test_begin_frame();
}

// The window's size as last reported, which the offscreen target follows.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    cog_web_disk_use_jobs(true);
    test_begin_frame = cog_hooks.begin_frame;
    cog_hooks.begin_frame = begin_test_step;
    start_loop();
    if (desc.offscreen) {
        // The offscreen frames, unless a test put its own in place, which ask for the device; no window opens.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
        cog_loop_open_offscreen(reported_pixels);
        cog_web_wait_for_offscreen_device();
    } else {
        // The canvas, open before the body; without WebGPU the engine cannot go on. Its keys are heard and the layout
        // read only here: an offscreen test, as natively, hears no keys and keeps the US labels or those it records.
        cog_web_watch_keyboard();
        use_window_hooks();
        if (!test_begin_frame) test_begin_frame = cog_web_window_begin_frame;
        platform_set_window_size(desc.size);
        cog_web_window_begin_frame();
    }
    cog_web_let_items_wait(true);
    int code = cog_test_body(body, payload);
    cog_loop_stop();
    cog_device_stop();
    cog_web_let_items_wait(false);
    cog_web_disk_use_jobs(false);
    return code;
}

// cog.js's, as the page's visibility changes: hidden suspends the app, shown resumes it, the time
// hidden not caught up. Animation frames stop once the page is hidden, so the frame that runs the last update runs
// here, inside the visibility change; in a test, a step does, inside the body's script that changed it, waiting for
// no animation frame and taking no step's time. Returns false once the game has quit, as cog_web_frame does.
[[clang::export_name("cog_web_visibility_changed")]] bool cog_web_visibility_changed(bool hidden) {
    if (!hidden) {
        cog_loop_resume();
        return true;
    }
    cog_loop_suspend();
    if (cog_hooks.begin_frame != begin_test_step) return cog_web_frame();
    cog_hooks.begin_frame = test_begin_frame;
    cog_web_let_items_wait(false);
    cog_loop_step();
    cog_web_let_items_wait(true);
    cog_hooks.begin_frame = begin_test_step;
    return true;
}
