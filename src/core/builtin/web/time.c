// The web's clock: performance.now() through cog.js, counted from when cog.js loaded (api.md, Time, random).
// wasi-libc's clock must never reach the web build, where it would import WASI.

#include "core/builtin/core.h"
#include "cog.h"

// cog.js's: the seconds since it loaded, from performance.now(), which never decreases.
[[clang::import_module("cog"), clang::import_name("time")]] double cog_web_time(void);

double core_get_time(void) {
    return cog_web_time();
}
