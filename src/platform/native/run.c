// cog_run while windowless, on every system with threads to sleep: frames run as updates fall due, sleeping between
// them (api.md, Main loop; architecture.md, Main loop and Window).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <math.h>

void cog_run(void) {
    cog_loop_start();
    while (cog_loop_frame()) {
        uint32_t signal = __atomic_load_n(&cog_loop_signal, __ATOMIC_SEQ_CST);
        double wait = cog_loop_next_frame_time() - cog_hooks.clock();
        if (wait > 0) cog_wait_for(&cog_loop_signal, signal, (uint32_t)ceil(wait * 1000));
    }
    cog_loop_wait_for_update();
}
