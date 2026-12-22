// Headless platform's test_run natively: cog_test_run's body over the virtual window, its steps paced by the test alone
// (architecture.md, Headless platform and Testing; headless.h).

#include "platform/headless/headless.h"
#include "cog.h"

int cog_platform_headless_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    cog_hooks.begin_frame = cog_platform_headless_begin_frame;
    cog_loop_start();
    platform_set_window_size(desc.size);
    cog_platform_headless_begin_frame();
    int code = cog_test_body(body, payload);
    cog_loop_stop();
    return code;
}
