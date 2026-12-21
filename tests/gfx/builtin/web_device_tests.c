// gfx's device on the web, through cog.js's webgpu.h in Chromium: the device arriving some steps after the window
// opens while updates run, and before an offscreen body starts, the formats as its features say, its uncaptured errors
// logged; the canvas's surface, its configuration, and the target and screen-sized targets following the canvas's
// size; and webgpu.h itself, its handles freed by their releases, limits, adapter info, error scopes and the device's
// loss, each answer delivered from wgpuInstanceProcessEvents, and buffers' mapped ranges copied into wasm memory and
// freed as they are unmapped (architecture.md, Build, Graphics and Errors). cog_test_run runs once per page, so each
// test runs its body in a child.

#include "gfx/builtin/gfx.h"
#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "allocations.h"
#include "test.h"

#if defined(__wasm__)

#include "gfx/builtin/web/web.h"
#include "platform/builtin/platform.h"
#include "webgpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Keeps the browser's last adapter and device in the page as lastAdapter and lastDevice, for checks to read, and makes
// each device asked for leave out the features in leftOut, the page's.
static void keep_the_last_adapter_and_device(void) {
    test_web_run_script("window.leftOut = [];"
                        "const requestAdapter = GPU.prototype.requestAdapter;"
                        "GPU.prototype.requestAdapter = async function (options) {"
                        "  return (window.lastAdapter = await requestAdapter.call(this, options));"
                        "};"
                        "const requestDevice = GPUAdapter.prototype.requestDevice;"
                        "GPUAdapter.prototype.requestDevice = async function (descriptor = {}) {"
                        "  const requiredFeatures ="
                        "    (descriptor.requiredFeatures ?? []).filter((f) => !leftOut.includes(f));"
                        "  return (window.lastDevice ="
                        "    await requestDevice.call(this, { ...descriptor, requiredFeatures }));"
                        "};"
                        "return 0;");
}

// ---- gfx's device

static uint64_t web_device_updates;

static void count_web_device_update(void *) {
    web_device_updates++;
}

// Steps until the device has come, as gfx_api->is_format_supported tells, counting the steps: with no time limit, the
// runner's timeout ending a device that never comes.
static uint64_t step_until_the_device_comes(void) {
    uint64_t steps = 0;
    while (!gfx_api->is_format_supported(COG_GFX_FORMAT_RGBA8)) {
        platform_api->test_step();
        steps++;
    }
    return steps;
}

// The window opens before the body, so the device is asked for, but no step has delivered it yet; every step until
// it comes runs its update.
static void wait_for_the_device_counting_updates(void) {
    CHECK(!gfx_api->is_format_supported(COG_GFX_FORMAT_RGBA8));
    CHECK_EQ_STR("", cog_gfx_adapter_vendor());
    uint64_t steps = step_until_the_device_comes();
    CHECK(steps > 0);
    CHECK_EQ_UINT(steps, web_device_updates);
    char same_vendor[160];
    snprintf(same_vendor, sizeof same_vendor, "return lastAdapter.info.vendor === \"%s\";", cog_gfx_adapter_vendor());
    CHECK(test_web_run_script(same_vendor));
}

static int body_waiting_for_the_device(void *) {
    wait_for_the_device_counting_updates();
    return 0;
}

TEST_CHILD(web_device_arrives) {
    cog_plugin_register_builtins();
    test_get_apis();
    keep_the_last_adapter_and_device();
    platform_api->on_update(count_web_device_update, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_waiting_for_the_device, nullptr));
}

TEST(on_the_web_the_device_comes_some_steps_after_the_window_opens_while_updates_run) {
    struct test_child child;
    SPAWN(web_device_arrives, &child);
    check_child(&child);
}

// Each compressed format is supported as the device's features say: ETC2 is left out of the device, whatever the
// adapter has.

static const struct {
    cog_gfx_format format;
    const char *feature;
} compressed_formats[] = {
    {COG_GFX_FORMAT_BC1, "texture-compression-bc"},        {COG_GFX_FORMAT_BC3, "texture-compression-bc"},
    {COG_GFX_FORMAT_BC5, "texture-compression-bc"},        {COG_GFX_FORMAT_BC7, "texture-compression-bc"},
    {COG_GFX_FORMAT_ETC2_RGB8, "texture-compression-etc2"}, {COG_GFX_FORMAT_ETC2_RGBA8, "texture-compression-etc2"},
    {COG_GFX_FORMAT_ASTC_4X4, "texture-compression-astc"},
};

static void check_formats_as_the_device_has_them(void) {
    for (size_t i = 0; i < sizeof compressed_formats / sizeof *compressed_formats; i++) {
        char has[96];
        snprintf(has, sizeof has, "return lastDevice.features.has(\"%s\");", compressed_formats[i].feature);
        CHECK_EQ_INT(test_web_run_script(has), gfx_api->is_format_supported(compressed_formats[i].format));
    }
    CHECK(!gfx_api->is_format_supported(COG_GFX_FORMAT_ETC2_RGB8));
}

static int body_reading_the_formats(void *) {
    step_until_the_device_comes();
    check_formats_as_the_device_has_them();
    return 0;
}

TEST_CHILD(web_device_formats) {
    cog_plugin_register_builtins();
    test_get_apis();
    keep_the_last_adapter_and_device();
    test_web_run_script("leftOut.push('texture-compression-etc2'); return 0;");
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_reading_the_formats, nullptr));
}

TEST(on_the_web_each_compressed_format_is_supported_as_the_devices_features_say) {
    struct test_child child;
    SPAWN(web_device_formats, &child);
    check_child(&child);
}

// Without compression asked for, no compressed format is supported.

static void check_no_compressed_format(void) {
    for (size_t i = 0; i < sizeof compressed_formats / sizeof *compressed_formats; i++)
        CHECK(!gfx_api->is_format_supported(compressed_formats[i].format));
}

static int body_reading_no_compressed_format(void *) {
    step_until_the_device_comes();
    check_no_compressed_format();
    return 0;
}

TEST_CHILD(web_device_without_compression) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_gfx_without_compression = true;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_reading_no_compressed_format, nullptr));
}

TEST(on_the_web_a_device_made_without_compression_supports_no_compressed_format) {
    struct test_child child;
    SPAWN(web_device_without_compression, &child);
    check_child(&child);
}

// An uncaptured error the browser dispatches on the device is logged at the next step, which delivers it.

static int body_dispatching_an_uncaptured_error(void *) {
    step_until_the_device_comes();
    test_web_run_script("lastDevice.dispatchEvent(new GPUUncapturedErrorEvent('uncapturederror',"
                        "  { error: new GPUValidationError('a test dispatched this') }));"
                        "return 0;");
    platform_api->test_step();
    return 0;
}

TEST_CHILD(web_device_uncaptured_error) {
    cog_plugin_register_builtins();
    test_get_apis();
    keep_the_last_adapter_and_device();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_dispatching_an_uncaptured_error, nullptr));
}

TEST(on_the_web_an_uncaptured_error_on_the_device_is_logged_at_error) {
    struct test_child child;
    SPAWN(web_device_uncaptured_error, &child);
    CHECK_EQ_STR("ERROR: the GPU device: validation error: a test dispatched this\n", after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
}

// An offscreen body starts with the device made, as natively.

static void check_the_device_made(void) {
    CHECK(cog_gfx_has_device());
    CHECK(gfx_api->is_format_supported(COG_GFX_FORMAT_RGBA8));
}

static int body_reading_the_device_at_once(void *) {
    check_the_device_made();
    return 0;
}

TEST_CHILD(web_device_offscreen) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_reading_the_device_at_once, nullptr));
}

TEST(on_the_web_an_offscreen_body_starts_with_the_device_made) {
    struct test_child child;
    SPAWN(web_device_offscreen, &child);
    check_child(&child);
}

// ---- The canvas's surface

// The screen format the page's preferred canvas format gives: its sRGB variant.
static cog_gfx_format screen_format_of_the_page(void) {
    return test_web_run_script("return navigator.gpu.getPreferredCanvasFormat() === 'bgra8unorm';")
               ? COG_GFX_FORMAT_BGRA8_SRGB
               : COG_GFX_FORMAT_RGBA8_SRGB;
}

// The screen format is the sRGB variant of the preferred canvas format from the window's opening, before the device,
// and the canvas, once configured, reads back that plain format, the sRGB view format, opaque alpha, and use as a
// render target and a copy source.

static void check_the_canvas_configuration(void) {
    CHECK_EQ_INT(screen_format_of_the_page(), gfx_api->get_screen_format());
    CHECK(!gfx_api->is_format_supported(COG_GFX_FORMAT_RGBA8));
    step_until_the_device_comes();
    CHECK(test_web_run_script("const configuration = document.querySelector('canvas').getContext('webgpu')"
                              "  .getConfiguration();"
                              "const format = navigator.gpu.getPreferredCanvasFormat();"
                              "return configuration.format === format"
                              "  && configuration.viewFormats.length === 1"
                              "  && configuration.viewFormats[0] === format + '-srgb';"));
    CHECK(test_web_run_script("return document.querySelector('canvas').getContext('webgpu')"
                              "  .getConfiguration().alphaMode === 'opaque';"));
    CHECK(test_web_run_script("return document.querySelector('canvas').getContext('webgpu').getConfiguration().usage"
                              "  === (GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_SRC);"));
}

static int body_checking_the_canvas_configuration(void *) {
    check_the_canvas_configuration();
    return 0;
}

TEST_CHILD(web_canvas_configuration) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, gfx_api->get_screen_format());
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_checking_the_canvas_configuration, nullptr));
}

TEST(on_the_web_the_canvas_is_configured_in_the_preferred_format_viewed_as_srgb_opaque_and_as_a_copy_source) {
    struct test_child child;
    SPAWN(web_canvas_configuration, &child);
    check_child(&child);
}

// The render callback's target takes the canvas's size every frame, and each frame's texture and view are let go as
// it is presented.

static struct {
    uint64_t renders;
    cog_size size;
} canvas_target;

static void render_reading_the_target(void *, cog_gfx_texture target) {
    canvas_target.renders++;
    canvas_target.size = gfx_api->texture_get_size(target);
}

// Steps until the render callback has run once more.
static void step_until_rendered(void) {
    uint64_t renders = canvas_target.renders;
    while (canvas_target.renders == renders) platform_api->test_step();
}

// Lays the canvas's box out at w by h pixels, which its pixels follow from the next frame.
static void size_the_canvas(int32_t w, int32_t h) {
    char script[192];
    snprintf(script, sizeof script,
             "const canvas = document.querySelector('canvas');"
             "canvas.style.width = `${%d / devicePixelRatio}px`; canvas.style.height = `${%d / devicePixelRatio}px`;",
             w, h);
    test_web_run_script(script);
}

static void follow_the_canvas(void) {
    step_until_the_device_comes();
    step_until_rendered();
    CHECK_EQ_INT(test_web_run_script("return document.querySelector('canvas').width;"), canvas_target.size.w);
    CHECK_EQ_INT(test_web_run_script("return document.querySelector('canvas').height;"), canvas_target.size.h);
    uint32_t handles = cog_gfx_web_handle_count();
    size_the_canvas(200, 100);
    step_until_rendered();
    CHECK_EQ_INT(200, canvas_target.size.w);
    CHECK_EQ_INT(100, canvas_target.size.h);
    CHECK_EQ_UINT(handles, cog_gfx_web_handle_count());
}

static int body_following_the_canvas(void *) {
    follow_the_canvas();
    return 0;
}

TEST_CHILD(web_canvas_target_size) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_following_the_canvas, nullptr));
}

TEST(on_the_web_the_render_callbacks_target_is_the_canvass_size_and_follows_it) {
    struct test_child child;
    SPAWN(web_canvas_target_size, &child);
    check_child(&child);
}

// A screen-sized render target keeps its handle as the canvas is resized, and takes its size times its screen_scale.

static void step_until_settled(cog_gfx_texture texture) {
    while (gfx_api->texture_get_state(texture) == COG_RESOURCE_PENDING) platform_api->test_step();
}

static void follow_the_canvas_with_a_target(void) {
    cog_gfx_texture half = gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .screen_scale = 0.5f, .render_target = true});
    step_until_settled(half);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(half));
    step_until_rendered();
    cog_size canvas = {test_web_run_script("return document.querySelector('canvas').width;"),
                       test_web_run_script("return document.querySelector('canvas').height;")};
    cog_size size = gfx_api->texture_get_size(half);
    CHECK_EQ_INT(cog_gfx_screen_scaled(canvas, 0.5f).w, size.w);
    CHECK_EQ_INT(cog_gfx_screen_scaled(canvas, 0.5f).h, size.h);
    size_the_canvas(200, 100);
    step_until_rendered();
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(half));
    size = gfx_api->texture_get_size(half);
    CHECK_EQ_INT(100, size.w);
    CHECK_EQ_INT(50, size.h);
    gfx_api->texture_destroy(half);
}

static int body_following_the_canvas_with_a_target(void *) {
    step_until_the_device_comes();
    follow_the_canvas_with_a_target();
    return 0;
}

TEST_CHILD(web_canvas_screen_sized_target) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_following_the_canvas_with_a_target, nullptr));
}

TEST(on_the_web_a_screen_sized_target_keeps_its_handle_and_takes_the_canvass_size_times_its_scale) {
    struct test_child child;
    SPAWN(web_canvas_screen_sized_target, &child);
    check_child(&child);
}

// ---- webgpu.h itself, offscreen with frames of the test's own, where gfx makes no device of its own

static cog_gfx_texture acquire_nothing(void) {
    return (cog_gfx_texture){};
}

static void present_nothing(void) {}

// Runs body offscreen with frames that render nothing, so gfx asks for no device.
static void run_without_gfx(cog_test_fn body) {
    cog_hooks.acquire = acquire_nothing;
    cog_hooks.present = present_nothing;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body, nullptr));
}

// What a callback was given, once it was called.
typedef struct answer {
    bool answered;
    uint32_t status;
    void *handle;  // the adapter or device given, or the device lost
    uint32_t reason_or_error_type; // the device's loss reason, or the error type a scope caught
    char message[256];
} answer;

static void answer_with(answer *answer, uint32_t status, void *handle, uint32_t reason_or_error_type,
                        WGPUStringView message) {
    *answer = (struct answer){
        .answered = true, .status = status, .handle = handle, .reason_or_error_type = reason_or_error_type};
    snprintf(answer->message, sizeof answer->message, "%.*s", (int)message.length, message.data);
}

static void adapter_answered(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void *to,
                             void *) {
    answer_with(to, status, adapter, 0, message);
}

static void device_answered(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void *to,
                            void *) {
    answer_with(to, status, device, 0, message);
}

static void device_lost(WGPUDevice const *device, WGPUDeviceLostReason reason, WGPUStringView message, void *to,
                        void *) {
    answer_with(to, 0, *device, reason, message);
}

static void scope_popped(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *to, void *) {
    answer_with(to, status, nullptr, type, message);
}

// Steps, each followed by instance's events, until a has its answer: with no time limit, the runner's timeout ending
// one that never comes.
static void wait_for(WGPUInstance instance, const answer *a) {
    while (!a->answered) {
        platform_api->test_step();
        wgpuInstanceProcessEvents(instance);
    }
}

// Asks for a device of adapter with the features given and the adapter's own limits, its losses told to lost.
static void request_device(WGPUAdapter adapter, const WGPULimits *limits, const WGPUFeatureName *features,
                           size_t feature_count, answer *device, answer *lost) {
    WGPUDeviceDescriptor descriptor = {
        .label = {"a test's device", WGPU_STRLEN},
        .requiredFeatureCount = feature_count,
        .requiredFeatures = features,
        .requiredLimits = limits,
        .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowProcessEvents,
                                   .callback = device_lost,
                                   .userdata1 = lost},
    };
    wgpuAdapterRequestDevice(adapter, &descriptor,
                             (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                             .callback = device_answered,
                                                             .userdata1 = device});
}

// Whether the page's expression is true of the value, as text.
static bool page_value_equals(const char *expression, unsigned long long value) {
    char script[160];
    snprintf(script, sizeof script, "return %s === %llu;", expression, value);
    return test_web_run_script(script);
}

static void hold_and_release(void) {
    CHECK_EQ_UINT(0, cog_gfx_web_handle_count());
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    CHECK(instance);
    CHECK_EQ_UINT(1, cog_gfx_web_handle_count());
    wgpuInstanceAddRef(instance);
    wgpuInstanceRelease(instance);
    CHECK_EQ_UINT(1, cog_gfx_web_handle_count());

    // The adapter, held until released; its limits and info as the browser's.
    answer adapter = {};
    wgpuInstanceRequestAdapter(instance, &(WGPURequestAdapterOptions){.featureLevel = WGPUFeatureLevel_Core},
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                .callback = adapter_answered,
                                                                .userdata1 = &adapter});
    CHECK(!adapter.answered);
    wait_for(instance, &adapter);
    CHECK_EQ_UINT(WGPURequestAdapterStatus_Success, adapter.status);
    CHECK(adapter.handle);
    CHECK_EQ_UINT(2, cog_gfx_web_handle_count());
    WGPULimits limits = {};
    CHECK_EQ_UINT(WGPUStatus_Success, wgpuAdapterGetLimits(adapter.handle, &limits));
    CHECK(page_value_equals("lastAdapter.limits.maxTextureDimension2D", limits.maxTextureDimension2D));
    CHECK(page_value_equals("lastAdapter.limits.maxBufferSize", limits.maxBufferSize));
    WGPUAdapterInfo info = {};
    CHECK_EQ_UINT(WGPUStatus_Success, wgpuAdapterGetInfo(adapter.handle, &info));
    CHECK_EQ_UINT(WGPUBackendType_WebGPU, info.backendType);
    char same_device[200];
    snprintf(same_device, sizeof same_device, "return lastAdapter.info.device === \"%.*s\";", (int)info.device.length,
             info.device.data);
    CHECK(test_web_run_script(same_device));
    wgpuAdapterInfoFreeMembers(info);

    // A feature the adapter lacks fails the device, which is lost as never made.
    WGPUFeatureName lacked = 0;
    for (WGPUFeatureName feature = WGPUFeatureName_CoreFeaturesAndLimits;
         feature <= WGPUFeatureName_TextureComponentSwizzle && !lacked; feature++)
        if (!wgpuAdapterHasFeature(adapter.handle, feature)) lacked = feature;
    if (lacked) {
        answer refused = {}, never_made = {};
        request_device(adapter.handle, nullptr, &lacked, 1, &refused, &never_made);
        wait_for(instance, &refused);
        CHECK_EQ_UINT(WGPURequestDeviceStatus_Error, refused.status);
        CHECK(!refused.handle);
        CHECK(refused.message[0]);
        CHECK(never_made.answered);
        CHECK_EQ_UINT(WGPUDeviceLostReason_FailedCreation, never_made.reason_or_error_type);
        CHECK_EQ_UINT(2, cog_gfx_web_handle_count());
    }

    // The device, asking for the adapter's own limits, which it then has; its one queue, held by each get.
    answer device = {}, lost = {};
    request_device(adapter.handle, &limits, nullptr, 0, &device, &lost);
    wait_for(instance, &device);
    CHECK_EQ_UINT(WGPURequestDeviceStatus_Success, device.status);
    CHECK_EQ_UINT(3, cog_gfx_web_handle_count());
    CHECK(test_web_run_script("return lastDevice.label === \"a test's device\";"));
    WGPULimits device_limits = {};
    CHECK_EQ_UINT(WGPUStatus_Success, wgpuDeviceGetLimits(device.handle, &device_limits));
    CHECK_EQ_UINT(limits.maxBufferSize, device_limits.maxBufferSize);
    CHECK_EQ_UINT(limits.maxStorageBufferBindingSize, device_limits.maxStorageBufferBindingSize);
    WGPUQueue queue = wgpuDeviceGetQueue(device.handle);
    CHECK(queue == wgpuDeviceGetQueue(device.handle));
    CHECK_EQ_UINT(4, cog_gfx_web_handle_count());
    wgpuQueueRelease(queue);
    CHECK_EQ_UINT(4, cog_gfx_web_handle_count());
    wgpuQueueRelease(queue);
    CHECK_EQ_UINT(3, cog_gfx_web_handle_count());

    // Error scopes: an error the page causes is caught by the innermost, a scope with none gives NoError, and popping
    // none fails.
    wgpuDevicePushErrorScope(device.handle, WGPUErrorFilter_OutOfMemory);
    wgpuDevicePushErrorScope(device.handle, WGPUErrorFilter_Validation);
    test_web_run_script("lastDevice.createBuffer({"
                        "  size: 4, usage: GPUBufferUsage.MAP_READ | GPUBufferUsage.MAP_WRITE });"
                        "return 0;");
    answer caught = {}, clean = {}, none = {};
    WGPUPopErrorScopeCallbackInfo popped = {.mode = WGPUCallbackMode_AllowProcessEvents, .callback = scope_popped};
    popped.userdata1 = &caught;
    wgpuDevicePopErrorScope(device.handle, popped);
    popped.userdata1 = &clean;
    wgpuDevicePopErrorScope(device.handle, popped);
    popped.userdata1 = &none;
    wgpuDevicePopErrorScope(device.handle, popped);
    wait_for(instance, &none);
    CHECK_EQ_UINT(WGPUPopErrorScopeStatus_Success, caught.status);
    CHECK_EQ_UINT(WGPUErrorType_Validation, caught.reason_or_error_type);
    CHECK(caught.message[0]);
    CHECK_EQ_UINT(WGPUPopErrorScopeStatus_Success, clean.status);
    CHECK_EQ_UINT(WGPUErrorType_NoError, clean.reason_or_error_type);
    CHECK_EQ_UINT(WGPUPopErrorScopeStatus_Error, none.status);
    CHECK_EQ_UINT(WGPUErrorType_NoError, none.reason_or_error_type);

    // Destroyed, the device is lost, still held until released.
    wgpuDeviceDestroy(device.handle);
    wait_for(instance, &lost);
    CHECK_EQ_UINT(WGPUDeviceLostReason_Destroyed, lost.reason_or_error_type);
    CHECK(lost.handle == device.handle);
    CHECK_EQ_UINT(3, cog_gfx_web_handle_count());
    wgpuDeviceRelease(device.handle);
    CHECK_EQ_UINT(2, cog_gfx_web_handle_count());
    wgpuAdapterRelease(adapter.handle);
    CHECK_EQ_UINT(1, cog_gfx_web_handle_count());
    wgpuInstanceRelease(instance);
    CHECK_EQ_UINT(0, cog_gfx_web_handle_count());
}

static int body_holding_and_releasing(void *) {
    hold_and_release();
    return 0;
}

TEST_CHILD(web_webgpu_handles) {
    cog_plugin_register_builtins();
    test_get_apis();
    keep_the_last_adapter_and_device();
    run_without_gfx(body_holding_and_releasing);
}

TEST(on_the_web_webgpu_h_gives_its_answers_from_process_events_and_each_release_frees_its_handle) {
    struct test_child child;
    SPAWN(web_webgpu_handles, &child);
    check_child(&child);
}

// Buffers: bytes written into a map-read buffer come back in wasm memory once it is mapped, as a copy that unmapping
// frees, which a counting core sees; a buffer mapped at creation takes what is written into its range; and an
// unmap before the map has answered aborts it.

// The copy unmapping is to free, and whether the counting core has seen it freed.
static const void *watched_copy;
static bool watched_copy_freed;

// The counting core's on_free.
static void watch_free(void *ptr) {
    if (ptr == __atomic_load_n(&watched_copy, __ATOMIC_ACQUIRE)) __atomic_store_n(&watched_copy_freed, true, __ATOMIC_RELEASE);
}

static void buffer_mapped(WGPUMapAsyncStatus status, WGPUStringView message, void *to, void *) {
    answer_with(to, status, nullptr, 0, message);
}

// Maps buffer for mode, size bytes from offset, its answer told to mapped.
static void map(WGPUBuffer buffer, WGPUMapMode mode, size_t offset, size_t size, answer *mapped) {
    wgpuBufferMapAsync(buffer, mode, offset, size,
                       (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                   .callback = buffer_mapped,
                                                   .userdata1 = mapped});
}

static void map_and_read(void) {
    WGPUInstance instance = wgpuCreateInstance(nullptr);
    answer adapter = {}, device = {}, lost = {};
    wgpuInstanceRequestAdapter(instance, nullptr,
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                .callback = adapter_answered,
                                                                .userdata1 = &adapter});
    wait_for(instance, &adapter);
    request_device(adapter.handle, nullptr, nullptr, 0, &device, &lost);
    wait_for(instance, &device);
    CHECK(device.handle);
    WGPUQueue queue = wgpuDeviceGetQueue(device.handle);
    uint32_t held = cog_gfx_web_handle_count();

    // Written, then mapped: the range's copy holds what was written, and unmapping frees it.
    static const uint8_t written[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    WGPUBuffer readable = wgpuDeviceCreateBuffer(
        device.handle, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = 16});
    CHECK(readable);
    CHECK_EQ_UINT(held + 1, cog_gfx_web_handle_count());
    CHECK_EQ_UINT(16, wgpuBufferGetSize(readable));
    wgpuQueueWriteBuffer(queue, readable, 0, written, sizeof written);
    answer mapped = {};
    map(readable, WGPUMapMode_Read, 0, WGPU_WHOLE_MAP_SIZE, &mapped);
    CHECK_EQ_UINT(WGPUBufferMapState_Pending, wgpuBufferGetMapState(readable));
    wait_for(instance, &mapped);
    CHECK_EQ_UINT(WGPUMapAsyncStatus_Success, mapped.status);
    CHECK_EQ_UINT(WGPUBufferMapState_Mapped, wgpuBufferGetMapState(readable));
    const uint8_t *whole = wgpuBufferGetConstMappedRange(readable, 0, WGPU_WHOLE_MAP_SIZE);
    CHECK(whole);
    CHECK(memcmp(whole, written, sizeof written) == 0);
    __atomic_store_n(&watched_copy, whole, __ATOMIC_RELEASE);
    wgpuBufferUnmap(readable);
    CHECK(__atomic_load_n(&watched_copy_freed, __ATOMIC_ACQUIRE));
    CHECK_EQ_UINT(WGPUBufferMapState_Unmapped, wgpuBufferGetMapState(readable));

    // A part of it, mapped again.
    map(readable, WGPUMapMode_Read, 8, 8, (mapped = (answer){}, &mapped));
    wait_for(instance, &mapped);
    CHECK_EQ_UINT(WGPUMapAsyncStatus_Success, mapped.status);
    const uint8_t *part = wgpuBufferGetConstMappedRange(readable, 8, 8);
    CHECK(part);
    CHECK(memcmp(part, written + 8, 8) == 0);
    // A range the map does not hold is refused.
    CHECK(!wgpuBufferGetConstMappedRange(readable, 0, 8));
    wgpuBufferUnmap(readable);

    // Unmapped before it answers, a map is aborted.
    map(readable, WGPUMapMode_Read, 0, 16, (mapped = (answer){}, &mapped));
    wgpuBufferUnmap(readable);
    wait_for(instance, &mapped);
    CHECK_EQ_UINT(WGPUMapAsyncStatus_Aborted, mapped.status);
    CHECK(mapped.message[0]);

    // Mapped at creation, the range written in wasm memory is written back as it is unmapped.
    WGPUBuffer created = wgpuDeviceCreateBuffer(
        device.handle, &(WGPUBufferDescriptor){
                           .usage = WGPUBufferUsage_MapRead, .size = 16, .mappedAtCreation = true});
    uint8_t *range = wgpuBufferGetMappedRange(created, 0, 16);
    CHECK(range);
    for (int i = 0; i < 16; i++) range[i] = (uint8_t)(100 + i);
    wgpuBufferUnmap(created);
    map(created, WGPUMapMode_Read, 0, 16, (mapped = (answer){}, &mapped));
    wait_for(instance, &mapped);
    const uint8_t *back = wgpuBufferGetConstMappedRange(created, 0, 16);
    CHECK(back);
    for (int i = 0; i < 16; i++) CHECK_EQ_UINT(100 + i, back[i]);

    // Released while mapped, its copy goes with its last reference; destroyed, a buffer is unmapped.
    wgpuBufferRelease(created);
    map(readable, WGPUMapMode_Read, 0, 16, (mapped = (answer){}, &mapped));
    wait_for(instance, &mapped);
    CHECK(wgpuBufferGetConstMappedRange(readable, 0, 16));
    wgpuBufferDestroy(readable);
    CHECK_EQ_UINT(WGPUBufferMapState_Unmapped, wgpuBufferGetMapState(readable));
    wgpuBufferRelease(readable);
    CHECK_EQ_UINT(held, cog_gfx_web_handle_count());

    wgpuQueueRelease(queue);
    wgpuDeviceRelease(device.handle);
    wgpuAdapterRelease(adapter.handle);
    wgpuInstanceRelease(instance);
    CHECK_EQ_UINT(0, cog_gfx_web_handle_count());
}

static int body_mapping_and_reading(void *) {
    map_and_read();
    return 0;
}

TEST_CHILD(web_webgpu_mapped_reads) {
    test_allocations.on_free = watch_free;
    test_compose_counting_core();
    run_without_gfx(body_mapping_and_reading);
}

TEST(on_the_web_a_buffers_mapped_range_is_copied_into_wasm_memory_and_unmapping_frees_the_copy) {
    struct test_child child;
    SPAWN(web_webgpu_mapped_reads, &child);
    check_child(&child);
}

#endif
