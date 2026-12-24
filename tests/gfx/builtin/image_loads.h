// What the tests of textures and prebaked atlases from image files share: holding their decodes, hearing the errors
// logged, and losing the device.

#pragma once

#include "cog.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// While held, no image decodes.
static inline void hold_images(bool held) {
    __atomic_store_n(&cog_gfx_image_decodes_held, held, __ATOMIC_RELEASE);
}

// The errors heard in place of being written, from any thread.
static struct {
    cog_mutex lock;
    int count;
    char messages[16][256];
} heard;

static inline void hear(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR) return;
    core_api->mutex_lock(&heard.lock);
    if (heard.count < 16) snprintf(heard.messages[heard.count], sizeof heard.messages[0], "%s", message);
    heard.count++;
    core_api->mutex_unlock(&heard.lock);
}

// How many of the errors heard name text.
static inline int heard_times(const char *text) {
    int times = 0;
    core_api->mutex_lock(&heard.lock);
    for (int i = 0; i < heard.count && i < 16; i++) times += strstr(heard.messages[i], text) != nullptr;
    core_api->mutex_unlock(&heard.lock);
    return times;
}

// Loses the device at the next step, and steps until the loss has been taken.
static inline void lose(void) {
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device()) CHECK(platform_api->test_step());
}
