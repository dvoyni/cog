// The GPU's time of a frame, cog.gpu (architecture.md, The GPU's time), read through core_api's list alone, in a child
// stepping offscreen on a device with timestamps: in the list from its first answer, of a frame of compute alone too
// and of one with more passes than have timestamps of their own, all of them, never longer than by the clock, though
// its first pass and its last only clear, which Metal gives no end; standing through frames with no pass and a device
// loss; and frames that find the earlier answers on their way left out.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/builtin/lacks.h"
#include "metrics.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>

#if !defined(__wasm__)

// Each invocation steps a generator, so that a dispatch takes a GPU a while.
static const char busy_wgsl[] = "@group(0) @binding(0) var<storage, read_write> out: array<u32, 64>;\n"
                                "@compute @workgroup_size(64) fn busy(@builtin(global_invocation_id) id: vec3u) {\n"
                                "    var x = id.x;\n"
                                "    for (var k = 0u; k < 10000u; k++) { x = x * 1664525u + 1013904223u; }\n"
                                "    out[id.x] = x;\n"
                                "}\n";

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer out;
    uint32_t dispatch_count; // the next frame's
} busy;

static void clear_only(cog_gfx_texture target) {
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target}});
    gfx_api->pass_end();
}

static void render_busy(void *, cog_gfx_texture target) {
    if (!busy.dispatch_count) return;
    clear_only(target);
    for (uint32_t i = 0; i < busy.dispatch_count; i++) {
        gfx_api->set_pipeline(busy.pipeline);
        COG_GFX_SET_GROUP(0, {.buffer = busy.out});
        gfx_api->dispatch(1, 1, 1);
    }
    clear_only(target);
}

static bool make_busy(void) {
    busy.out =
        gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){nullptr, 64 * 4});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), busy_wgsl, nullptr, 0);
    busy.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(),
                                             &(cog_gfx_pipeline_desc){.shader = shader, .compute = "busy"});
    while (gfx_api->pipeline_get_state(busy.pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return false;
    return gfx_api->pipeline_get_state(busy.pipeline) == COG_RESOURCE_READY;
}

// Steps a frame of dispatch_count dispatches, then twice waits for the GPU and steps one of none: on Metal the first
// copies the timestamps, whose answer the second's end reads. cog.gpu then.
static cog_metric_value measure_dispatches(uint32_t dispatch_count) {
    busy.dispatch_count = dispatch_count;
    platform_api->test_step();
    busy.dispatch_count = 0;
    for (int i = 0; i < 2; i++) {
        cog_gfx_wait_for_gpu();
        platform_api->test_step();
    }
    return find_metric("cog.gpu");
}

static void check_times(void) {
    if (!wgpuDeviceHasFeature(cog_gfx_device(), WGPUFeatureName_TimestampQuery)) {
        printf("%stimestamps\n", lacks);
        return;
    }
    CHECK(make_busy());
    CHECK(!measure_dispatches(0).name);

    // Of one pass, a few times, the shortest kept, which many passes, all of them measured, take longer than.
    static const uint32_t dispatch_counts[] = {1, 1, 1, 300};
    double shortest = INFINITY;
    for (size_t i = 0; i < 4; i++) {
        double began = core_api->get_time();
        cog_metric_value gpu_time = measure_dispatches(dispatch_counts[i]);
        CHECK(gpu_time.name && gpu_time.stands);
        CHECK_EQ_INT(COG_METRIC_SECONDS, gpu_time.unit);
        CHECK(gpu_time.value > 0);
        CHECK(gpu_time.value < core_api->get_time() - began);
        CHECK(measure_dispatches(0).value == gpu_time.value);
        if (dispatch_counts[i] > 1)
            CHECK(gpu_time.value > 2 * shortest);
        else if (gpu_time.value < shortest)
            shortest = gpu_time.value;
    }

    // More frames than are measured at once, none of whose answers is asked for meanwhile.
    cog_gfx_readbacks_held = true;
    busy.dispatch_count = 1;
    for (int i = 0; i < 6; i++) platform_api->test_step();
    cog_gfx_readbacks_held = false;
    double known = measure_dispatches(0).value;

    uint64_t losses = cog_gfx_losses_get();
    platform_api->test_lose_device();
    while (cog_gfx_losses_get() == losses) platform_api->test_step();
    CHECK(measure_dispatches(0).value == known);
    CHECK(make_busy());
    while (measure_dispatches(1).value == known) {}
}

static int body_checking_times(void *) {
    check_times();
    return 0;
}

TEST_CHILD(measures_the_gpu) {
    test_register_builtins();
    cog_core_metrics_register();
    test_get_apis();
    platform_api->on_render(render_busy, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {16, 16}}, body_checking_times, nullptr));
}

TEST(the_gpus_time_joins_the_list_with_its_first_answer_and_stands_until_the_next_through_a_loss_too) {
    struct test_child child;
    SPAWN(measures_the_gpu, &child);
    CHECK_CHILD_OR_SKIP(&child);
}

#else

TEST(the_gpus_time_joins_the_list_with_its_first_answer_and_stands_until_the_next_through_a_loss_too) {
    SKIP("the GPU's time is not told on the web");
}

#endif
