// cog_run on the web, which returns at once: the browser drives the frames from then on, through cog.js's
// requestAnimationFrame. Beside it, the entry points cog.js calls, so a static link brings them along with cog_run, and
// cog_test_run, whose steps wait for the browser's frames through JSPI (architecture.md, Main loop, Entry points and
// Testing).

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"

// cog.js's: whether the browser offers WebGPU, which the window's canvas needs.
[[clang::import_module("cog"), clang::import_name("has_webgpu")]] bool cog_web_has_webgpu(void);

// cog.js's: once main returns, it runs a frame of the loop on every animation frame, rather than ending the game with
// main's exit code.
[[clang::import_module("cog"), clang::import_name("start_frames")]] void cog_web_start_frames(void);

// cog.js's, through JSPI: suspends the game until the browser's next animation frame. Without JSPI, it traps.
[[clang::import_module("cog"), clang::import_name("wait_for_frame")]] void cog_web_wait_for_frame(void);

// The canvas is the window: without WebGPU it cannot be drawn to. Once open, gfx asks for its device, unless a test put
// its own frames in place. Its size, title and the rest come with the window's own web code.
static const char *open_window(const cog_window_changes *) {
    if (!cog_web_has_webgpu()) return "the browser has no WebGPU";
    if (cog_hooks.acquire == cog_gfx_acquire_window) cog_gfx_open_window(&(cog_gfx_window){});
    return nullptr;
}

static void apply_window_changes(const cog_window_changes *) {}

static void begin_frame(void) {
    cog_window_begin_frame(open_window, apply_window_changes);
}

// The window's frames, gfx's, unless a test put its own in place.
static void use_window_hooks(void) {
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_window;
}

void cog_run(void) {
    use_window_hooks();
    cog_hooks.begin_frame = begin_frame;
    cog_loop_start();
    cog_web_start_frames();
}

// A test's step 1: the browser's next animation frame waited for, then the step 1 of the window, or of the test where
// it put its own in place.
static void (*test_begin_frame)(void);

static void begin_test_step(void) {
    cog_web_wait_for_frame();
    if (test_begin_frame) test_begin_frame();
}

// The window's size as last reported, which the offscreen target follows.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

int cog_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    test_begin_frame = cog_hooks.begin_frame;
    cog_hooks.begin_frame = begin_test_step;
    if (desc.offscreen) {
        // gfx's offscreen frames, unless a test put its own in place; no window opens. The device comes some frames
        // after it is asked for, and the body starts with it, as natively.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_offscreen;
        cog_loop_start();
        if (cog_hooks.acquire == cog_gfx_acquire_offscreen) cog_gfx_open_offscreen(reported_pixels);
        while (cog_hooks.acquire == cog_gfx_acquire_offscreen && !cog_gfx_has_device()) {
            cog_web_wait_for_frame();
            cog_gfx_acquire_offscreen();
        }
    } else {
        cog_loop_start();
        // The canvas, open before the body; without WebGPU the engine cannot go on.
        use_window_hooks();
        if (!test_begin_frame) test_begin_frame = begin_frame;
        cog_set_window_size(desc.size);
        cog_window_begin_frame(open_window, apply_window_changes);
    }
    int code = cog_test_body(body, payload);
    cog_loop_stop();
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
// the loop as cog_run ends it natively, and returns false.
[[clang::export_name("cog_web_frame")]] bool cog_web_frame(void) {
    if (cog_loop_frame()) return true;
    cog_loop_stop();
    return false;
}
