// gfx's device on the web, through cog.js's webgpu.h in Chromium: the device arriving some steps after the window
// opens while updates run, the formats as its features say, its uncaptured errors logged; the canvas's surface, its
// configuration, and the target and screen-sized targets following the canvas's size; and webgpu.h itself, its
// handles freed by their releases, limits, adapter info, error scopes and the device's loss, each answer delivered
// from wgpuInstanceProcessEvents (architecture.md, Build, Graphics and Errors). cog_test_run runs once per page, so
// each test runs its body in a child.

#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#if defined(__wasm__)

#include "gfx/web/web.h"
#include "platform/platform.h"
#include "webgpu.h"

#include <stdio.h>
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

// Steps until the device has come, as cog_gfx_is_format_supported tells, counting the steps: with no time limit, the
// runner's timeout ending a device that never comes.
static uint64_t step_until_the_device_comes(void) {
    uint64_t steps = 0;
    while (!cog_gfx_is_format_supported(COG_GFX_FORMAT_RGBA8)) {
        cog_test_step();
        steps++;
    }
    return steps;
}

// The window opens before the body, so the device is asked for, but no step has delivered it yet; every step until
// it comes runs its update.
static void wait_for_the_device_counting_updates(void) {
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_RGBA8));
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
    keep_the_last_adapter_and_device();
    cog_on_update(count_web_device_update, nullptr);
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
        CHECK_EQ_INT(test_web_run_script(has), cog_gfx_is_format_supported(compressed_formats[i].format));
    }
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_ETC2_RGB8));
}

static int body_reading_the_formats(void *) {
    step_until_the_device_comes();
    check_formats_as_the_device_has_them();
    return 0;
}

TEST_CHILD(web_device_formats) {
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
        CHECK(!cog_gfx_is_format_supported(compressed_formats[i].format));
}

static int body_reading_no_compressed_format(void *) {
    step_until_the_device_comes();
    check_no_compressed_format();
    return 0;
}

TEST_CHILD(web_device_without_compression) {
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
    cog_test_step();
    return 0;
}

TEST_CHILD(web_device_uncaptured_error) {
    keep_the_last_adapter_and_device();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_dispatching_an_uncaptured_error, nullptr));
}

TEST(on_the_web_an_uncaptured_error_on_the_device_is_logged_at_error) {
    struct test_child child;
    SPAWN(web_device_uncaptured_error, &child);
    CHECK_EQ_STR("ERROR: the GPU device: validation error: a test dispatched this\n", after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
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
    CHECK_EQ_INT(screen_format_of_the_page(), cog_gfx_get_screen_format());
    CHECK(!cog_gfx_is_format_supported(COG_GFX_FORMAT_RGBA8));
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
    CHECK_EQ_INT(COG_GFX_FORMAT_NONE, cog_gfx_get_screen_format());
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
    canvas_target.size = cog_gfx_texture_get_size(target);
}

// Steps until the render callback has run once more.
static void step_until_rendered(void) {
    uint64_t renders = canvas_target.renders;
    while (canvas_target.renders == renders) cog_test_step();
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
    cog_on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_following_the_canvas, nullptr));
}

TEST(on_the_web_the_render_callbacks_target_is_the_canvass_size_and_follows_it) {
    struct test_child child;
    SPAWN(web_canvas_target_size, &child);
    check_child(&child);
}

// A screen-sized render target keeps its handle as the canvas is resized, and takes its size times its screen_scale.
// Until the web makes GPU objects, its make fails, and the test skips.

static const char no_gpu_objects[] = "GPU objects are not made on the web yet";

static void step_until_settled(cog_gfx_texture texture) {
    while (cog_gfx_texture_get_state(texture) == COG_RESOURCE_PENDING) cog_test_step();
}

static void follow_the_canvas_with_a_target(void) {
    cog_gfx_texture half = cog_gfx_texture_create(
        cog_new_resource_id(),
        &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .screen_scale = 0.5f, .render_target = true});
    step_until_settled(half);
    // The failure is logged, for the parent to skip on.
    if (cog_gfx_texture_get_state(half) == COG_RESOURCE_FAILED) return;
    step_until_rendered();
    cog_size canvas = {test_web_run_script("return document.querySelector('canvas').width;"),
                       test_web_run_script("return document.querySelector('canvas').height;")};
    cog_size size = cog_gfx_texture_get_size(half);
    CHECK_EQ_INT(cog_gfx_screen_scaled(canvas, 0.5f).w, size.w);
    CHECK_EQ_INT(cog_gfx_screen_scaled(canvas, 0.5f).h, size.h);
    size_the_canvas(200, 100);
    step_until_rendered();
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(half));
    size = cog_gfx_texture_get_size(half);
    CHECK_EQ_INT(100, size.w);
    CHECK_EQ_INT(50, size.h);
    cog_gfx_texture_destroy(half);
}

static int body_following_the_canvas_with_a_target(void *) {
    step_until_the_device_comes();
    follow_the_canvas_with_a_target();
    return 0;
}

TEST_CHILD(web_canvas_screen_sized_target) {
    cog_on_render(render_reading_the_target, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, body_following_the_canvas_with_a_target, nullptr));
}

TEST(on_the_web_a_screen_sized_target_keeps_its_handle_and_takes_the_canvass_size_times_its_scale) {
    struct test_child child;
    SPAWN(web_canvas_screen_sized_target, &child);
    if (strstr(child.output, no_gpu_objects))
        SKIP("%s: a screen-sized target waits for #1617's textures", no_gpu_objects);
    check_child(&child);
}

// ---- webgpu.h itself, offscreen, where gfx makes no device of its own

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
        cog_test_step();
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

// Frames of the test's own, so gfx asks for no device of its own, whose handles the checks would count.
static cog_gfx_texture acquire_none(void) {
    return (cog_gfx_texture){};
}

TEST_CHILD(web_webgpu_handles) {
    keep_the_last_adapter_and_device();
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_holding_and_releasing, nullptr));
}

TEST(on_the_web_webgpu_h_gives_its_answers_from_process_events_and_each_release_frees_its_handle) {
    struct test_child child;
    SPAWN(web_webgpu_handles, &child);
    check_child(&child);
}

#endif
