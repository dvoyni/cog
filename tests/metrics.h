// A metric looked up in core's list, as a game reads it (architecture.md, Testing: profiling). A test's child composes
// with test_register_headless or test_register_builtins, then calls cog_core_metrics_register, then test_get_apis.

#pragma once

#include "test.h"

#include "cog.h"

#include <string.h>

// The metric of name in the last finished frame, read from the whole list; its name is NULL where it is not there.
static inline cog_metric_value find_metric(const char *name) {
    cog_metric_value values[256];
    uint32_t count = core_api->metrics_read(values, 256, nullptr);
    for (uint32_t i = 0; i < count && i < 256; i++)
        if (strcmp(values[i].name, name) == 0) return values[i];
    return (cog_metric_value){};
}
