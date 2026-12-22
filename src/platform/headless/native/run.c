// Headless platform's run and test_run natively, over the virtual window: cog_run's frames, slept between until each
// falls due, and closed as the system asks the process to end; and cog_test_run's body, its steps paced by the test
// alone (architecture.md, Headless platform and Testing; headless.h).

#include "core/builtin/core.h"
#include "platform/headless/headless.h"
#include "cog.h"

#include <math.h>
#include <stdint.h>

static bool close_asked; // an atomic, lock-free, as a signal's handler sets it

void cog_platform_headless_ask_to_close(void) {
    __atomic_store_n(&close_asked, true, __ATOMIC_RELAXED);
}

// A run's step 1. The close is heard here, at the next frame, as a real window's is: what asks wakes no sleep.
static void begin_run_frame(void) {
    if (__atomic_exchange_n(&close_asked, false, __ATOMIC_RELAXED)) cog_event_record((cog_event){COG_EVENT_CLOSE});
    cog_platform_headless_begin_frame();
}

// Sleeps until the next frame falls due, or the game quits from a job.
static void wait_for_next_frame(void) {
    for (;;) {
        uint32_t signal = __atomic_load_n(&cog_loop_signal, __ATOMIC_SEQ_CST);
        double wait = cog_platform_headless_schedule_next_frame();
        if (wait <= 0 || cog_loop_next_frame_time() == -INFINITY) return;
        cog_wait_for(&cog_loop_signal, signal, (uint32_t)fmin(INT32_MAX, ceil(wait * 1000)));
    }
}

void cog_platform_headless_run(void) {
    cog_hooks.begin_frame = begin_run_frame;
    cog_platform_headless_start_hearing_close();
    cog_platform_headless_start_run();
    while (cog_platform_headless_run_frame()) wait_for_next_frame();
    cog_loop_stop();
    // Only now, so that a second ask cuts no write short.
    cog_platform_headless_stop_hearing_close();
}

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
