// The web's entry points, which cog.js calls whatever implementation of platform runs: main's start, and the loop's
// frames from requestAnimationFrame once cog_run was called; and the wait for gfx's device before a test's body
// (architecture.md, Entry points, Main loop and Testing; base.h).

#include "platform/builtin/base/base.h"

bool (*cog_web_run_frame)(void) = cog_loop_frame;
void (*cog_web_end_loop)(void) = cog_loop_stop;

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

[[clang::export_name("cog_web_frame")]] bool cog_web_frame(void) {
    if (cog_web_run_frame()) return true;
    cog_web_end_loop();
    return false;
}

void cog_web_wait_for_offscreen_device(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (!gfx || cog_hooks.acquire != cog_loop_acquire_offscreen) return;
    // The frame whose acquire delivers the device, rendering nothing, is presented at once.
    while (!gfx->has_device()) {
        cog_web_wait_for_frame();
        cog_loop_acquire_offscreen();
        cog_loop_present_offscreen();
    }
}
