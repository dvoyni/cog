// cog_run on the web, which returns at once: the browser drives the frames from then on, through cog.js's
// requestAnimationFrame (architecture.md, Main loop and Entry points).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

void cog_run(void) {
    cog_loop_start();
}
