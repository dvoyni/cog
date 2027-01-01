// What scene's drawing tests share beside scene_run.h: its render callback reading the target for PROBE, settling a
// shader, its variants or a sprite until the device has answered about them, the whole target read, and two reads
// compared. It reads builtin gfx's device, so a test composed on headless shares scene_run.h alone.

#pragma once

#include "gfx/builtin/gpu.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "test.h"

#include "scene_run.h"

#include <stdio.h>

// draw_scene, then the target read for PROBE.
static inline void render_scene(void *, cog_gfx_texture target) {
    draw_scene(nullptr, target);
    probe_read(target);
}

// Steps while the device's answers about the shaders and pipelines made are unread: on the web, whose device answers
// some frames after they are made, until they are; natively, where it answers at once, never.
static inline bool settle_answers(void) {
    while (cog_gfx_unread_answer_count())
        if (!platform_api->test_step()) return false;
    return true;
}

// Steps while a variant a render asked for is pending, so the next render draws through it. On the web, whose device
// answers a pipeline some frames after a render makes it, it then steps once more, so a render makes the pipelines it
// draws with, and on until their answers are read, so that a test counting renders from here counts the same ones as
// natively.
static inline bool settle_variants(void) {
    if (!step_until_variants_ready()) return false;
#if defined(__wasm__)
    if (!platform_api->test_step()) return false;
#endif
    return settle_answers();
}

// step_until_shader_ready, then until the device has answered about what it draws with.
static inline bool settle_shader(cog_gfx_shader shader) {
    return step_until_shader_ready(shader) && settle_variants();
}

// step_until_sprite_ready, then until the device has answered about what it draws with.
static inline bool settle_sprite(cog_gfx_sprite sprite) {
    return step_until_sprite_ready(sprite) && settle_variants();
}

// Has every render from now on read the target for PROBE, where a body shared with a test on headless had it only
// drawn, and waits until the device has answered about what it draws with.
[[maybe_unused]] static bool start_probing(void) {
    platform_api->on_render(render_scene, nullptr);
    return settle_variants();
}

// The whole target as the next render draws it, into target: its B, G, R and A bytes row by row from its top left.
[[maybe_unused]] static bool read_whole_target(uint8_t target[target_width * target_height * 4]) {
    if (!probe_step_until_read(__FILE__, __LINE__)) return false;
    cog_bytes data = gfx_api->readback_get_data(probe.readback);
    bool whole = data.size == (size_t)target_width * target_height * 4;
    if (whole) memcpy(target, data.ptr, data.size);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return test_check(whole, __FILE__, __LINE__, "the whole target was read");
}

// The bytes of pixel x, y of target as read_whole_target reads it.
static inline const uint8_t *pixel_in(const uint8_t *target, int32_t x, int32_t y) {
    return target + ((size_t)y * target_width + (size_t)x) * 4;
}

// Whether target reads as expected everywhere, each byte within tolerance, failing the test at the first pixel that
// does not. Both are as read_whole_target reads them.
[[maybe_unused]] static bool has_same_pixels(const uint8_t *target, const uint8_t *expected, uint8_t tolerance) {
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *is = pixel_in(target, x, y), *wanted = pixel_in(expected, x, y);
            if (probe_near(is, wanted, tolerance)) continue;
            char message[128];
            snprintf(message, sizeof message, "(%d, %d) reads (%u, %u, %u, %u), not (%u, %u, %u, %u)", x, y, is[0],
                     is[1], is[2], is[3], wanted[0], wanted[1], wanted[2], wanted[3]);
            return test_check(false, __FILE__, __LINE__, message);
        }
    return true;
}

// How many pixels of target do not read as expected, each byte within tolerance. Both are as read_whole_target reads
// them.
[[maybe_unused]] static uint32_t count_other_pixels(const uint8_t *target, const uint8_t *expected,
                                                    uint8_t tolerance) {
    uint32_t count = 0;
    for (int32_t i = 0; i < target_width * target_height; i++)
        count += !probe_near(&target[i * 4], &expected[i * 4], tolerance);
    return count;
}

// The target pixel of world position x, y.
#define AT(x, y) target_width / 2 + (x), target_height / 2 - (y)

// Checks that the pixels at x, above and below 0, are lit, and alike within 1.
[[maybe_unused]] static void check_twins(const uint8_t *target, int32_t x) {
    const uint8_t *above = pixel_in(target, AT(x, 50)), *below = pixel_in(target, AT(x, -50));
    CHECK(below[0] > 20 && below[0] < 250);
    CHECK(probe_near(above, below, 1));
}

// Colours as the target reads them, in BGRA order.
#define WHITE {255, 255, 255, 255}
#define BLACK {0, 0, 0, 255}
#define RED {0, 0, 255, 255}
#define GREEN {0, 255, 0, 255}
#define BLUE {255, 0, 0, 255}
#define YELLOW {0, 255, 255, 255}
#define MAGENTA {255, 0, 255, 255}
#define CYAN {255, 255, 0, 255}
