// Drives a side of the proof, offscreen, one frame at a time: for each count of sprites, the side's waves fill the view,
// then FRAMES frames are measured: the calls into cog an update makes, the update's time and the whole frame's,
// rendering included. Prints a row a count.

#include "bench.h"

// The nodes side builds against v0.1.0's headers, where the test calls are in cog_test.h; platform's api holds the step since.
#if __has_include(<cog_test.h>)
#include <cog_test.h>
#endif

#include <stdio.h>
#include <time.h>

#if defined(COG_CORE_API)
// This tree's core, platform and gfx are apis, got right after the composition; v0.1.0's names their functions flat.
static const cog_core_api *core_api;
static const cog_platform_api *platform_api;
static const cog_gfx_api *gfx_api;
#define NEW_RESOURCE_ID() core_api->new_resource_id()
#define ON_UPDATE(fn) platform_api->on_update(fn, NULL)
#define SET_UPDATE_RATE(rate) platform_api->set_update_rate(rate, 0)
#define ATLAS_CREATE(res, desc) gfx_api->atlas_create(res, desc)
#define ATLAS_INSERT(res, atlas, pixels, size, desc) gfx_api->atlas_insert(res, atlas, pixels, size, desc)
#define STEP() platform_api->test_step()
#else
#define NEW_RESOURCE_ID() cog_new_resource_id()
#define ON_UPDATE(fn) cog_on_update(fn, NULL)
#define SET_UPDATE_RATE(rate) cog_set_update_rate(rate, 0)
#define ATLAS_CREATE(res, desc) cog_gfx_atlas_create(res, desc)
#define ATLAS_INSERT(res, atlas, pixels, size, desc) cog_gfx_atlas_insert(res, atlas, pixels, size, desc)
#define STEP() cog_test_step()
#endif

enum { FRAMES = 8 * WAVE_UPDATES };

uint32_t calls;
cog_gfx_sprite spark;

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// What the measured updates added up to.
static struct {
    uint64_t calls;
    uint32_t most;
    double seconds;
} measured;

static void update(void *payload) {
    calls = 0;
    double start = now();
    scenario_update(payload);
    measured.seconds += now() - start;
    measured.calls += calls;
    if (calls > measured.most) measured.most = calls;
}

static int body(void *payload) {
    (void)payload;
    // A 4 by 4 white square, tinted by each sprite.
    cog_color pixels[16];
    for (int i = 0; i < 16; i++) pixels[i] = (cog_color){255, 255, 255, 255};
    cog_gfx_atlas_desc desc = {.format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST};
    cog_gfx_atlas atlas = ATLAS_CREATE(NEW_RESOURCE_ID(), &desc);
    cog_bytes bytes = {pixels, sizeof pixels};
    cog_size size = {4, 4};
    spark = ATLAS_INSERT(NEW_RESOURCE_ID(), atlas, bytes, size, NULL);

    printf("%-12s %8s %14s %6s %10s %10s\n", "side", "sprites", "calls a frame", "most", "update ms", "frame ms");
    const uint32_t counts[] = {100, 1000, 10000};
    for (int i = 0; i < 3; i++) {
        scenario_start(counts[i] / WAVES);
        ON_UPDATE(update);
        for (int frame = 0; frame <= WAVES * WAVE_UPDATES; frame++) STEP();
        measured.calls = measured.most = 0;
        measured.seconds = 0;
        double start = now();
        for (int frame = 0; frame < FRAMES; frame++) STEP();
        double frames = now() - start;
        ON_UPDATE(NULL);
        scenario_end();
        printf("%-12s %8u %14.1f %6u %10.3f %10.3f\n", side, counts[i], (double)measured.calls / FRAMES, measured.most,
               1e3 * measured.seconds / FRAMES, 1e3 * frames / FRAMES);
        fflush(stdout);
    }
    return 0;
}

int main(void) {
#if defined(COG_CORE_API)
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
#endif
    SET_UPDATE_RATE(RATE);
    return cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, body, NULL);
}
