// cog_run on the web, which returns at once: the browser drives the frames from then on, through cog.js's
// requestAnimationFrame. Beside it, the entry points cog.js calls, so a static link brings them along with cog_run
// (architecture.md, Main loop and Entry points).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

// cog.js's: whether the browser offers WebGPU, which the window's canvas needs.
[[clang::import_module("cog"), clang::import_name("has_webgpu")]] bool cog_web_has_webgpu(void);

// Whether main called cog_run, so the frames are cog.js's to drive.
static bool running;

// The canvas is the window: without WebGPU it cannot be drawn to. Its size, title and the rest come with the window's
// own web code.
static const char *open_window(const cog_window_changes *) {
    return cog_web_has_webgpu() ? nullptr : "the browser has no WebGPU";
}

static void apply_window_changes(const cog_window_changes *) {}

static void begin_frame(void) {
    cog_window_begin_frame(open_window, apply_window_changes);
}

void cog_run(void) {
    cog_hooks.begin_frame = begin_frame;
    cog_loop_start();
    running = true;
}

// Clang names main after its signature on wasm: __main_void for main(void), which then replaces this one, and
// __main_argc_argv for main(int, char **), which this one calls with no arguments. Weak, so a game with main(void)
// links without the other.
[[gnu::weak]] int __main_argc_argv(int argc, char **argv);

[[gnu::weak]] int __main_void(void) {
    static char *no_arguments[] = {nullptr};
    return __main_argc_argv(0, no_arguments);
}

// cog.js's, once, after libc's _initialize: runs main. True when main called cog_run, so frames are to follow.
[[clang::export_name("cog_web_start")]] bool cog_web_start(void) {
    __main_void();
    return running;
}

// cog.js's, on every animation frame while it returns true: runs one frame of the loop. Once the game has quit, ends
// the loop as cog_run ends it natively, and returns false.
[[clang::export_name("cog_web_frame")]] bool cog_web_frame(void) {
    if (cog_loop_frame()) return true;
    cog_loop_stop();
    return false;
}
