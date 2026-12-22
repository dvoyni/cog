// cog_run on the web, builtin platform's run, which returns at once: the browser drives the frames from then on,
// through cog.js's requestAnimationFrame. Beside it, the entry points cog.js calls, so a static link brings them along
// with builtin platform's struct, which names run, and cog_test_run, builtin platform's test_run, whose steps wait for
// the browser's frames through JSPI (architecture.md, Main loop, Entry points and Testing).

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "cog.h"

// cog.js's: once main returns, it runs a frame of the loop on every animation frame, rather than ending the game with
// main's exit code.
[[clang::import_module("cog"), clang::import_name("start_frames")]] void cog_web_start_frames(void);

// cog.js's, through JSPI: suspends the game until the browser's next animation frame. Without JSPI, it traps.
[[clang::import_module("cog"), clang::import_name("wait_for_frame")]] void cog_web_wait_for_frame(void);

// cog.js's: sets what cog_web_may_items_wait gives, false at first.
[[clang::import_module("cog"), clang::import_name("let_items_wait")]] void cog_web_let_items_wait(bool may);

// cog.js's: from the loop's start until the game stops, tells the game of the page's focus and its visibility.
[[clang::import_module("cog"), clang::import_name("watch_page_focus_and_visibility")]] void
cog_web_watch_page_focus_and_visibility(void);

static void start_loop(void) {
    cog_loop_start();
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

void platform_run(void) {
    use_window_hooks();
    cog_hooks.begin_frame = begin_frame;
    start_loop();
    cog_web_watch_keyboard();
    cog_web_gamepads_start();
    cog_web_start_frames();
}

// A test's step 1: the browser's next animation frame waited for, and further ones until the disks' operations it still
// has are answered, those begun before cog_test_run or left by the step a visibility change ran; then the gamepads
// read if the test started them, then the step 1 of the window, or of the test where it put its own in place.
static void (*test_begin_frame)(void);

static void begin_test_step(void) {
    do cog_web_wait_for_frame();
    while (cog_web_disk_operations_in_browser());
    cog_web_read_gamepads();
    if (test_begin_frame) test_begin_frame();
}

bool cog_web_wait_for_frame_in_test(void) {
    if (cog_hooks.begin_frame != begin_test_step) return false;
    cog_web_wait_for_frame();
    return true;
}

// The window's size as last reported, which the offscreen target follows.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    test_begin_frame = cog_hooks.begin_frame;
    cog_hooks.begin_frame = begin_test_step;
    start_loop();
    if (desc.offscreen) {
        // The offscreen frames, unless a test put its own in place, which ask for the device; no window opens. The
        // device comes some frames after it is asked for, and the body starts with it, as natively.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
        // The frame whose acquire delivers it, rendering nothing, is presented at once.
        if (cog_loop_open_offscreen(reported_pixels))
            while (!cog_loop_gfx_get()->has_device()) {
                cog_web_wait_for_frame();
                cog_loop_acquire_offscreen();
                cog_loop_present_offscreen();
            }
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
    cog_web_let_items_wait(false);
    return code;
}

// Clang names main after its signature on wasm: __main_void for main(void), which then replaces this one, and
// __main_argc_argv for main(int, char **), which this one calls with no arguments. Weak, so a game with main(void)
// links without the other.
[[gnu::weak]] int __main_argc_argv(int argc, char **argv);

[[gnu::weak]] int __main_void(void) {
    static char *no_arguments[] = {nullptr};
    return __main_argc_argv(0, no_arguments);
}

// cog.js's, once, after libc's _initialize, through JSPI where the browser has it, so cog_test_run's steps can wait
// for frames: runs main and gives its exit code, which ends the game unless main called cog_run.
[[clang::export_name("cog_web_start")]] int cog_web_start(void) {
    return __main_void();
}

// cog.js's, on every animation frame while it returns true: runs one frame of the loop. Once the game has quit, ends
// the loop and stops the gamepads, as cog_run ends it natively, and returns false.
[[clang::export_name("cog_web_frame")]] bool cog_web_frame(void) {
    if (cog_loop_frame()) return true;
    cog_loop_stop();
    cog_web_gamepads_stop();
    return false;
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
