// Headless platform's test_run on the web: as natively, but each step waits through JSPI for the browser, whose answers
// its files and builtin gfx's device need (architecture.md, Headless platform and Testing; headless.h).

#include "platform/headless/headless.h"
#include "cog.h"

static void begin_test_step(void) {
    cog_web_wait_for_test_step();
    cog_platform_headless_begin_frame();
}

int cog_platform_headless_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    cog_web_disk_use_jobs(true);
    cog_hooks.begin_frame = begin_test_step;
    cog_loop_start();
    platform_set_window_size(desc.size);
    cog_platform_headless_begin_frame();
    cog_web_wait_for_offscreen_device();
    cog_web_let_items_wait(true);
    int code = cog_test_body(body, payload);
    cog_loop_stop();
    cog_web_let_items_wait(false);
    cog_web_disk_use_jobs(false);
    return code;
}
