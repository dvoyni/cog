// The GPU as the engine quits (architecture.md, Window events and lifecycle, Quitting), natively, each in a child
// stepping an offscreen cog_test_run: it returns once the GPU has finished the work submitted to it, so the process
// exits with the driver's threads idle, as lavapipe's crashed at exit when they were not; and it returns after its
// device was destroyed, the loss delivered or not. The web's browser finishes the work itself, and its page never exits
// under it.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if !defined(__wasm__)

#include "wgpu.h"

// ---- the last frame's work finished

// Each invocation steps a generator 100 000 times, so the dispatch keeps a GPU, lavapipe's above all, at work for a
// while after it is submitted.
static const char busy_wgsl[] = "@group(0) @binding(0) var<storage, read_write> out: array<u32, 64>;\n"
                                "@compute @workgroup_size(64) fn busy(@builtin(global_invocation_id) id: vec3u) {\n"
                                "    var x = id.x;\n"
                                "    for (var k = 0u; k < 100000u; k++) { x = x * 1664525u + 1013904223u; }\n"
                                "    out[id.x] = x;\n"
                                "}\n";

static struct {
    cog_gfx_pipeline pipeline;
    cog_gfx_buffer out;
    bool dispatch;
} busy;

// Dispatches the busy pipeline in the frame the body asks it in.
static void render_busy(void *, cog_gfx_texture) {
    if (!busy.dispatch) return;
    busy.dispatch = false;
    gfx_api->set_pipeline(busy.pipeline);
    COG_GFX_SET_GROUP(0, {.buffer = busy.out});
    gfx_api->dispatch(1, 1, 1);
}

// Whether the GPU has told it has finished the work submitted before the body returned. Only a poll that waits for the
// GPU, or finds the work done, delivers it, and none comes after the body's last step but the engine's own.
static bool work_done;

static void submitted_work_done(WGPUQueueWorkDoneStatus status, WGPUStringView, void *, void *) {
    work_done = status == WGPUQueueWorkDoneStatus_Success;
}

// Makes the pipeline, steps the frame that dispatches it, and returns at once, asking to be told when the GPU is done.
static int body_dispatching(void *) {
    busy.out = gfx_api->buffer_create(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, (cog_bytes){nullptr, 64 * 4});
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), busy_wgsl, nullptr, 0);
    busy.pipeline = gfx_api->pipeline_create(core_api->new_resource_id(),
                                             &(cog_gfx_pipeline_desc){.shader = shader, .compute = "busy"});
    while (gfx_api->pipeline_get_state(busy.pipeline) == COG_RESOURCE_PENDING)
        if (!platform_api->test_step()) return 1;
    if (gfx_api->pipeline_get_state(busy.pipeline) != COG_RESOURCE_READY) return 1;
    busy.dispatch = true;
    if (!platform_api->test_step()) return 1;
    wgpuQueueOnSubmittedWorkDone(cog_gfx_queue(), (WGPUQueueWorkDoneCallbackInfo){
                                                      .mode = WGPUCallbackMode_AllowSpontaneous,
                                                      .callback = submitted_work_done,
                                                  });
    return 0;
}

TEST_CHILD(quits_as_the_gpu_works) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_busy, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body_dispatching, nullptr));
    CHECK(work_done);
}

TEST(cog_test_run_returns_once_the_gpu_has_finished_the_work_its_last_frame_submitted) {
    struct test_child child;
    SPAWN(quits_as_the_gpu_works, &child);
    check_child(&child);
}

// ---- a destroyed device

// Destroys the device from the body, which returns: the loss delivered first if delivered.
static int body_destroying(void *delivered) {
    if (!platform_api->test_step()) return 1;
    WGPUDevice device = cog_gfx_device();
    wgpuDeviceDestroy(device);
    if (*(bool *)delivered) wgpuDevicePoll(device, true, nullptr);
    return 0;
}

static void run_destroying(bool delivered) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body_destroying, &delivered));
}

TEST_CHILD(quits_with_the_device_destroyed) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_destroying(false);
}

TEST_CHILD(quits_with_the_device_lost) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_destroying(true);
}

TEST(cog_test_run_returns_after_its_device_was_destroyed_its_loss_delivered_or_not) {
    struct test_child child;
    SPAWN(quits_with_the_device_destroyed, &child);
    check_child(&child);
    SPAWN(quits_with_the_device_lost, &child);
    check_child(&child);
}

#else

TEST(cog_test_run_returns_once_the_gpu_has_finished_the_work_its_last_frame_submitted) {
    SKIP("the browser finishes the work submitted, and the page never exits under it");
}

TEST(cog_test_run_returns_after_its_device_was_destroyed_its_loss_delivered_or_not) {
    SKIP("the browser finishes the work submitted, and the page never exits under it");
}

#endif
