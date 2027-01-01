// What the tests of kept shadow maps share (architecture.md, Scene, Shadows): how many maps a frame drew and how many
// it kept, by cog's own two counts, so a child calls cog_core_metrics_register, and a change after which so many are
// drawn again, and then kept once more.

#pragma once

#include "metrics.h"
#include "scene_run.h"
#include "test.h"

#include "cog.h"

#include <stdio.h>

// Whether the frame stepped drew and kept as many maps, saying what it did where it did not.
static inline bool has_maps(const char *after, uint32_t drawn, uint32_t kept, const char *file, int line) {
    const double has_drawn = find_metric("cog.scene.shadow_maps").value,
                 has_kept = find_metric("cog.scene.shadow_maps_kept").value;
    char message[160];
    snprintf(message, sizeof message, "after %s %g maps drawn and %g kept, not %u and %u", after, has_drawn, has_kept,
             drawn, kept);
    return test_check(has_drawn == drawn && has_kept == kept, file, line, message);
}

#define CHECK_MAPS(after, drawn, kept)                                                                                 \
    CHECK(platform_api->test_step() && has_maps(after, drawn, kept, __FILE__, __LINE__))

// Checks that change, of a scene of count maps that are all kept, has drawn of them drawn and the others kept in the
// next frame, and each kept once it has stood still for one.
#define CHECK_DRAWN_AGAIN(drawn, count, ...)                                                                           \
    do {                                                                                                               \
        __VA_ARGS__;                                                                                                   \
        CHECK_MAPS(#__VA_ARGS__, drawn, (count) - (drawn));                                                            \
        CHECK(platform_api->test_step());                                                                              \
        CHECK_MAPS(#__VA_ARGS__ ", and a still frame", 0, count);                                                      \
    } while (0)
