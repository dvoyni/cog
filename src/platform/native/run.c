// cog_run while windowless, on every system with threads to sleep and no window code of its own yet: frames run as
// updates fall due, sleeping between them (api.md, Main loop; architecture.md, Main loop and Window).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

void cog_run(void) {
    cog_loop_start();
    while (cog_loop_frame()) cog_loop_sleep();
    cog_loop_wait_for_update();
}
