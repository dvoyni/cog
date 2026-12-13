// cog_run while windowless, on every system with threads to sleep and no window code of its own yet: frames run as
// updates fall due, sleeping between them (api.md, Main loop; architecture.md, Main loop and Window). On Linux each
// frame first reads the gamepads.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

void cog_run(void) {
#if defined(__linux__) && !defined(__ANDROID__)
    cog_linux_gamepads_start("/dev/input");
    cog_hooks.begin_frame = cog_linux_gamepads_read;
#endif
    cog_loop_start();
    while (cog_loop_frame()) cog_loop_sleep();
    cog_loop_stop();
#if defined(__linux__) && !defined(__ANDROID__)
    cog_linux_gamepads_stop();
#endif
}
