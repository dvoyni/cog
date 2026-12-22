// The browser's animation frames on the web, as cog_test_run's steps wait for them through JSPI, whatever implementation
// of platform runs the test (architecture.md, Testing; base.h).

#include "platform/builtin/base/base.h"

void cog_web_wait_for_test_step(void) {
    do cog_web_wait_for_frame();
    while (cog_web_disk_operations_in_browser());
}

bool cog_web_wait_for_frame_in_test(void) {
    if (!cog_web_may_items_wait()) return false;
    cog_web_wait_for_frame();
    return true;
}
