// The web's clock comes from the browser through cog.js; until cog.js brings it, time stands at 0. wasi-libc's
// clock must never reach the web build, where it would import WASI.

#include "core/core.h"
#include "cog.h"

double cog_get_time(void) {
    return 0;
}
