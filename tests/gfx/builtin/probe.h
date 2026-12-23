// Probe pixels (architecture.md, Testing): a test's render callback reads its target with probe_read once it has
// drawn, and the test's body checks the bytes read at chosen points with PROBE, which steps until the read is ready.
// Bytes are the target's, in its format's order: B, G, R, A for the screen format on desktop systems.

#pragma once

#include "cog.h"
#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// An opaque colour's 4 bytes in the window's target's order: B, G, R, A, but R, G, B, A where the screen format is
// RGBA8_SRGB, as on Android and on the web where the browser prefers it.
#define SCREEN_BYTES(r, g, b)                                                                                          \
    gfx_api->get_screen_format() == COG_GFX_FORMAT_RGBA8_SRGB ? (r) : (b), (g),                                        \
        gfx_api->get_screen_format() == COG_GFX_FORMAT_RGBA8_SRGB ? (b) : (r), 255

// A point of the target, in pixels from its top left, and the bytes expected there, each within tolerance of it.
typedef struct probe_point {
    int32_t x, y;
    uint8_t bytes[4];
    uint8_t tolerance; // 0: exactly
} probe_point;

// Whether each of read's 4 bytes is within tolerance of expected's.
static inline bool probe_near(const uint8_t *read, const uint8_t *expected, uint8_t tolerance) {
    for (int i = 0; i < 4; i++)
        if (read[i] > expected[i] + tolerance || read[i] + tolerance < expected[i]) return false;
    return true;
}

// The read PROBE waits for: asked for, then started by the render callback, of a target of size. The main thread's.
static struct {
    bool wanted;
    cog_gfx_readback readback;
    cog_size size;
} probe;

// From the render callback, once it has drawn: reads target if PROBE waits for it. On the web, whose device answers
// about the shaders and pipelines made some frames later, where natively it answers at once, the read waits for a
// render made once every answer has been read, so it draws what natively the first would.
static inline void probe_read(cog_gfx_texture target) {
    if (!probe.wanted || probe.readback.id) return;
#if defined(__wasm__)
    if (cog_gfx_unread_answer_count()) return;
#endif
    probe.readback = gfx_api->read_texture(target, nullptr);
    probe.size = cog_gfx_target_size();
}

// value, linear from 0 to 1, sRGB-encoded in a byte, as an sRGB target stores it.
static inline uint8_t srgb_byte(double value) {
    double encoded = value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1 / 2.4) - 0.055;
    return (uint8_t)lround(encoded * 255);
}

// Fails the test with message, false.
[[gnu::format(printf, 3, 4)]] static inline bool probe_fail(const char *file, int line, const char *fmt, ...) {
    char message[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof message, fmt, args);
    va_end(args);
    return test_check(false, file, line, message);
}

// Steps until *readback, which a render may have yet to start, has landed, however many steps that takes: false,
// failing the test, if it fails or the engine quits first. Where the window is occluded, and never drawn, prints
// run.h's never_drawn instead of failing, as SPAWN_DRAWN asks.
static inline bool probe_step_until_landed(const cog_gfx_readback *readback, const char *file, int line) {
    cog_gfx_readback_state state = COG_GFX_READBACK_PENDING;
    while (!readback->id || (state = gfx_api->readback_poll(*readback)) == COG_GFX_READBACK_PENDING) {
        if (!platform_api->test_step()) return probe_fail(file, line, "the engine quit before the target was read");
        if (cog_gfx_window_occluded) {
            printf("%s\n", never_drawn);
            return false;
        }
    }
    if (state == COG_GFX_READBACK_FAILED)
        return probe_fail(file, line, "the target's readback failed");
    return true;
}

// Steps until the next render's read of its target has landed, as probe_step_until_landed does.
static inline bool probe_step_until_read(const char *file, int line) {
    probe.wanted = true;
    return probe_step_until_landed(&probe.readback, file, line);
}

// Checks the read's bytes: their count, and those at each point. False, failing the test, if any differ.
static inline bool probe_check_bytes(const probe_point *points, size_t count, const char *file, int line) {
    cog_bytes data = gfx_api->readback_get_data(probe.readback);
    size_t want = (size_t)probe.size.w * (size_t)probe.size.h * 4;
    if (data.size != want)
        return probe_fail(file, line, "read %zu bytes, not the %zu of a {%d, %d} target", data.size, want,
                          (int)probe.size.w, (int)probe.size.h);
    bool same = true;
    for (size_t i = 0; i < count; i++) {
        const probe_point *p = &points[i];
        if (p->x < 0 || p->y < 0 || p->x >= probe.size.w || p->y >= probe.size.h) {
            same = probe_fail(file, line, "the point (%d, %d) is outside the {%d, %d} target", (int)p->x, (int)p->y,
                              (int)probe.size.w, (int)probe.size.h);
            continue;
        }
        const uint8_t *read = (const uint8_t *)data.ptr + ((size_t)p->y * (size_t)probe.size.w + (size_t)p->x) * 4;
        if (probe_near(read, p->bytes, p->tolerance)) continue;
        char within[24] = "";
        if (p->tolerance) snprintf(within, sizeof within, "within %u of ", p->tolerance);
        same = probe_fail(file, line, "the pixel at (%d, %d) is (%u, %u, %u, %u), not %s(%u, %u, %u, %u)", (int)p->x,
                          (int)p->y, read[0], read[1], read[2], read[3], within, p->bytes[0], p->bytes[1], p->bytes[2],
                          p->bytes[3]);
    }
    return same;
}

// Reads the target at the next render, as probe_read leaves it, and checks the bytes at count points.
static inline bool probe_check(const probe_point *points, size_t count, const char *file, int line) {
    bool same = probe_step_until_read(file, line) && probe_check_bytes(points, count, file, line);
    gfx_api->readback_close(probe.readback);
    probe = (typeof(probe)){};
    return same;
}

// Checks the target's bytes at the points given, each a probe_point: PROBE({0, 0, {0, 0, 255, 255}}, ...), or
// {0, 0, {0, 0, 188, 255}, 1} for bytes each within 1 of those. A
// difference fails the test, naming the point and both colours, and returns from the function it is written in.
#define PROBE(...)                                                                                                     \
    do {                                                                                                               \
        const probe_point probe_points_[] = {__VA_ARGS__};                                                             \
        if (!probe_check(probe_points_, sizeof probe_points_ / sizeof probe_points_[0], __FILE__, __LINE__)) return;   \
    } while (0)
