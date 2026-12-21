// cog_loop_sleep, for each system's driver while no display paces it (platform.h).

#include "core/builtin/core.h"
#include "platform/builtin/platform.h"

#include <math.h>

void cog_loop_sleep(void) {
    uint32_t signal = __atomic_load_n(&cog_loop_signal, __ATOMIC_SEQ_CST);
    double wait = cog_loop_next_frame_time() - cog_hooks.clock();
    if (wait > 0) cog_wait_for(&cog_loop_signal, signal, (uint32_t)ceil(wait * 1000));
}
