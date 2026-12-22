// The composition tests of headless platform start from in their children.

#pragma once

#include "cog.h"

// Core and headless platform alone, with neither gfx nor audio; the caller adds what it wants, then gets the apis.
static inline void compose_core_and_headless_platform(void) {
    cog_core_builtin_register();
    cog_platform_headless_register();
}
