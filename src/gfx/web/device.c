// gfx's device on the web, through cog.js's webgpu.h: the instance, adapter and device, requested as the window
// opens, or as a test's offscreen run starts, and given some frames later, each answer delivered from
// wgpuInstanceProcessEvents as a frame's target is acquired; until the device comes, frames render nothing and uploads
// wait for it. No adapter or device ends the engine. The error scopes buffers, textures and samplers are made and
// written in (gpu_objects.c) are answered then too, in a later frame. The window's surface is the canvas's WebGPU
// context, configured in the browser's preferred format with its sRGB variant as a view format, opaque, once the device
// comes; each frame's target is the sRGB view of the canvas's texture, of the canvas's size then, which the textures
// following the screen take. The offscreen target, and every pass, draw, dispatch and readback, are still to come;
// shaders and pipelines are made through gfx/gpu.h's shared code once the device has come, and textures neither grow
// nor have their mips generated, which need command encoders (api.md, Handles and formats, Buffers, Textures,
// Samplers, Shaders, Pipelines, Passes, Drawing, Readback; architecture.md, Graphics, Window and Errors; gfx.h).
//
// Device loss (architecture.md, Resources, Device loss): the browser tells of a lost device through its lost callback,
// as it drops a background tab's GPU process or the page's own script destroys it, and cog_test_lose_device destroys
// it at the next acquire. Either way the device, its queue and its adapter are let go at once, so the browser's report
// of a device cog destroyed itself is never delivered, and from then until the new device comes there is no device:
// frames render nothing and uploads wait, as before the first. A browser's adapter gives one device only, so a new
// adapter is asked for, then a device, each given at a later frame's acquire; with it the canvas is configured again,
// gfx's shared loss.c loses what the old device held, requests its ids again and records the lost event, and the
// uploads waiting are made. That frame renders nothing either, so, as natively, none renders between the loss and the
// lost event's update. No new adapter or device ends the engine.
//
// All of it is the main thread's, but the formats and the adapter's info, which any thread reads.

#include "core/core.h"
#include "gfx/gpu.h"
#include "gfx/web/web.h"
#include "cog.h"

#include <stdio.h>
#include <string.h>

const char *cog_gfx_device_failure, *cog_gfx_surface_failure;
bool cog_gfx_window_occluded, cog_gfx_without_compression, cog_gfx_readbacks_held;

static struct {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    WGPUSurface surface;           // the canvas's, once the window opens
    WGPUTextureFormat format;      // the canvas's, the browser's preferred
    WGPUTextureFormat view_format; // its sRGB variant, which the target is drawn through
    // The render callback's target, a texture resource in its handle whose GPU texture and view are the frame's, NULL
    // between frames, and whose size is the canvas's as last acquired.
    cog_gfx_object *screen;
    cog_gfx_texture screen_handle;
    cog_size (*pixels)(void); // an offscreen test's size now, which the textures following the screen take
    bool lost; // the device was lost, and a new adapter, then a new device, asked for: false once it has come
} gpu;

// From acquiring a target to presenting it: while the render callback runs.
static bool rendering;

// A cog_gfx_format, which updates read.
static uint32_t screen_format;

// The adapter's vendor and name, written once as the device is made, then published by adapter_known, an atomic, for
// any thread to read.
static char adapter_vendor[64], adapter_name[128];
static bool adapter_known;

// The formats a texture can be made in, a bit for each cog_gfx_format, set once the device is made, atomically.
static uint64_t supported_formats;

// A string view's length, for "%.*s".
static int length(WGPUStringView text) {
    if (!text.data) return 0;
    return (int)(text.length == WGPU_STRLEN ? strlen(text.data) : text.length);
}

[[noreturn]] static void cannot_go_on(const char *what, WGPUStringView why) {
    cog_fail_engine("cog_run: %s: %.*s", what, length(why), why.data);
}

static WGPUStringView string_view(const char *text) {
    return (WGPUStringView){text, WGPU_STRLEN};
}

static void uncaptured_error(WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *, void *) {
    cog_fail_later("the GPU device: %s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
}

// ---- The canvas's surface

// The sRGB variant of a plain format, or Undefined.
static WGPUTextureFormat srgb_variant(WGPUTextureFormat format) {
    switch (format) {
    case WGPUTextureFormat_BGRA8Unorm: return WGPUTextureFormat_BGRA8UnormSrgb;
    case WGPUTextureFormat_RGBA8Unorm: return WGPUTextureFormat_RGBA8UnormSrgb;
    default: return WGPUTextureFormat_Undefined;
    }
}

// The canvas's surface, in the browser's preferred format, drawn through its sRGB variant.
static void make_surface(void) {
    static const char problem[] = "the window's surface cannot be made";
    gpu.surface = cog_gfx_web_canvas_surface(gpu.instance);
    if (!gpu.surface) cannot_go_on(problem, string_view("the canvas gives no WebGPU context"));
    gpu.format = cog_gfx_web_preferred_canvas_format();
    gpu.view_format = srgb_variant(gpu.format);
    if (!gpu.view_format)
        cannot_go_on(problem, string_view("the browser's preferred canvas format has no sRGB variant"));
}

// Configures the canvas for the device: opaque, as a copy source, with the sRGB view format.
static void configure_canvas(void) {
    wgpuSurfaceConfigure(gpu.surface, &(WGPUSurfaceConfiguration){
                                          .device = gpu.device,
                                          .format = gpu.format,
                                          .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
                                          .viewFormatCount = 1,
                                          .viewFormats = &gpu.view_format,
                                          .alphaMode = WGPUCompositeAlphaMode_Opaque,
                                      });
}

// The screen's target's GPU texture and view, or none, and its size.
static void set_screen(WGPUTexture texture, WGPUTextureView view, cog_size size) {
    gpu.screen->gpu = texture;
    gpu.screen->view = view;
    __atomic_store_n(&gpu.screen->texture.size.w, size.w, __ATOMIC_RELAXED);
    __atomic_store_n(&gpu.screen->texture.size.h, size.h, __ATOMIC_RELAXED);
}

// Makes the screen's target, a texture resource whose GPU objects the frames give, in an unmanaged handle, of size
// {0, 0} until the first frame, and gives the screen format the format it is drawn through.
static void make_screen(void) {
    cog_gfx_format screen =
        gpu.view_format == WGPUTextureFormat_BGRA8UnormSrgb ? COG_GFX_FORMAT_BGRA8_SRGB : COG_GFX_FORMAT_RGBA8_SRGB;
    // Its handle's reference, and the device's, kept for good.
    gpu.screen = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    gpu.screen->screen = true;
    gpu.screen->texture = (cog_gfx_texture_shape){
        .format = screen, .layers = 1, .mips = 1, .samples = 1, .render_target = true};
    cog_resource res = cog_new_resource_id();
    gpu.screen->handle = res.id;
    gpu.screen_handle.id =
        cog_resource_put_part(res, &cog_gfx_texture_resource, gpu.screen, COG_RESOURCE_READY, "cog_run");
    __atomic_store_n(&screen_format, screen, __ATOMIC_RELEASE);
}

// ---- Making the device

// Keeps the formats the device makes textures in: every uncompressed one, and the compressed ones whose features it
// has.
static void keep_supported_formats(WGPUDevice device) {
    uint64_t formats = 0;
    for (cog_gfx_format format = COG_GFX_FORMAT_R8; format <= COG_GFX_FORMAT_ASTC_4X4; format++) {
        WGPUFeatureName feature = cog_gfx_format_feature(format);
        if (!feature || wgpuDeviceHasFeature(device, feature)) formats |= (uint64_t)1 << format;
    }
    __atomic_store_n(&supported_formats, formats, __ATOMIC_RELEASE);
}

bool cog_gfx_is_format_supported(cog_gfx_format format) {
    return format <= COG_GFX_FORMAT_ASTC_4X4 &&
           __atomic_load_n(&supported_formats, __ATOMIC_ACQUIRE) & ((uint64_t)1 << format);
}

// Keeps the adapter's vendor and name.
static void keep_adapter_info(WGPUAdapter adapter) {
    WGPUAdapterInfo info = {};
    wgpuAdapterGetInfo(adapter, &info);
    snprintf(adapter_vendor, sizeof adapter_vendor, "%.*s", length(info.vendor), info.vendor.data);
    snprintf(adapter_name, sizeof adapter_name, "%.*s", length(info.device), info.device.data);
    wgpuAdapterInfoFreeMembers(info);
    __atomic_store_n(&adapter_known, true, __ATOMIC_RELEASE);
}

const char *cog_gfx_adapter_vendor(void) {
    return __atomic_load_n(&adapter_known, __ATOMIC_ACQUIRE) ? adapter_vendor : "";
}

const char *cog_gfx_adapter_name(void) {
    return __atomic_load_n(&adapter_known, __ATOMIC_ACQUIRE) ? adapter_name : "";
}

// The problem the engine stops with when no device comes: first_time's, or after a loss, that the lost device cannot be
// made again.
static const char *device_problem(const char *first_time) {
    return gpu.lost ? "the lost GPU device cannot be made again" : first_time;
}

// The device, from wgpuInstanceProcessEvents: its queue and formats kept, the canvas configured for it, and after a
// loss, what the lost device held lost and its ids requested again; then the uploads waiting for it made, on it.
static void device_given(WGPURequestDeviceStatus, WGPUDevice device, WGPUStringView why, void *, void *) {
    if (!device) cannot_go_on(device_problem("no GPU device"), why);
    gpu.device = device;
    gpu.queue = wgpuDeviceGetQueue(device);
    keep_supported_formats(device);
    if (gpu.surface) configure_canvas();
    if (gpu.lost) {
        gpu.lost = false;
        cog_gfx_lose_made();
    }
    cog_gfx_upload_waiting();
}

static void request_adapter(void);

// Lets the lost device go, its queue and adapter with it, and asks for a new adapter, then a new device: until it
// comes there is no device. A lost device's own report, if still to come, is never delivered once it is let go.
static void lose_device(void) {
    wgpuQueueRelease(gpu.queue);
    wgpuDeviceRelease(gpu.device);
    wgpuAdapterRelease(gpu.adapter);
    gpu.queue = nullptr;
    gpu.device = nullptr;
    gpu.adapter = nullptr;
    gpu.lost = true;
    request_adapter();
}

// The browser's report of the device's loss, from wgpuInstanceProcessEvents: lost as the browser drops it, or
// destroyed by the page's own script, it is made again. One never made, or no longer held, is not the device's.
static void device_lost(WGPUDevice const *device, WGPUDeviceLostReason reason, WGPUStringView, void *, void *) {
    if (reason == WGPUDeviceLostReason_FailedCreation || reason == WGPUDeviceLostReason_CallbackCancelled ||
        *device != gpu.device)
        return;
    lose_device();
}

// Asks the adapter for the device, with each of these features it has: float32-filterable, so 32-bit float textures
// can be bound to the filterable bindings reflection gives every f32 texture; bgra8unorm-storage, for BGRA8 storage
// textures; and the texture compressions, unless a test asks for none.
static void request_device(WGPUAdapter adapter) {
    if (cog_gfx_device_failure) cannot_go_on(device_problem("no GPU device"), string_view(cog_gfx_device_failure));
    static const WGPUFeatureName wanted[] = {WGPUFeatureName_Float32Filterable, WGPUFeatureName_BGRA8UnormStorage};
    static const WGPUFeatureName compressions[] = {WGPUFeatureName_TextureCompressionBC,
                                                   WGPUFeatureName_TextureCompressionETC2,
                                                   WGPUFeatureName_TextureCompressionASTC};
    WGPUFeatureName features[2 + 3];
    size_t count = 0;
    for (size_t i = 0; i < 2; i++)
        if (wgpuAdapterHasFeature(adapter, wanted[i])) features[count++] = wanted[i];
    for (size_t i = 0; i < 3 && !cog_gfx_without_compression; i++)
        if (wgpuAdapterHasFeature(adapter, compressions[i])) features[count++] = compressions[i];
    WGPUDeviceDescriptor desc = {
        .requiredFeatureCount = count,
        .requiredFeatures = features,
        .uncapturedErrorCallbackInfo = {.callback = uncaptured_error},
        .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowProcessEvents, .callback = device_lost},
    };
    wgpuAdapterRequestDevice(adapter, &desc,
                             (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                             .callback = device_given});
}

static void adapter_given(WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView why, void *, void *) {
    if (!adapter) cannot_go_on(device_problem("no GPU adapter"), why);
    gpu.adapter = adapter;
    keep_adapter_info(adapter);
    request_device(adapter);
}

// The instance, with which the device is asked for, and the canvas's surface made.
static void make_instance(void) {
    gpu.instance = wgpuCreateInstance(nullptr);
    if (!gpu.instance) cannot_go_on("no GPU instance", string_view("the browser has no WebGPU"));
}

// Asks the browser for the adapter, then the device, each given at a later frame's acquire.
static void request_adapter(void) {
    wgpuInstanceRequestAdapter(gpu.instance, nullptr,
                               (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                .callback = adapter_given});
}

void cog_gfx_open_window(const cog_gfx_window *) {
    make_instance();
    make_surface();
    make_screen();
    request_adapter();
}

// The device alone, with no surface: the offscreen target comes with the web's passes and readbacks, so a test's
// offscreen frames render nothing until then, but its buffers, textures, samplers, shaders and pipelines are made.
void cog_gfx_open_offscreen(cog_size (*pixels)(void)) {
    gpu.pixels = pixels;
    make_instance();
    request_adapter();
}

WGPUQueue cog_gfx_queue(void) {
    return gpu.queue;
}

// ---- Frames

// Destroys the device for a loss cog_test_lose_device asked for, if there is one, then delivers the answers that came
// since the last frame, the device's and its loss among them. Whether the frame renders: there is a device, and it is
// no new one replacing a lost device, which, as natively, renders from the next frame, once the lost event has come.
static bool take_answers(void) {
    if (gpu.device && cog_gfx_loss_asked()) {
        wgpuDeviceDestroy(gpu.device);
        lose_device();
    }
    bool replacing = gpu.lost;
    wgpuInstanceProcessEvents(gpu.instance);
    return gpu.device && !replacing;
}

// Takes the answers, then once there is a device, gives the sRGB view of the canvas's texture, at the canvas's size
// now, which the textures following the screen take first.
cog_gfx_texture cog_gfx_acquire_window(void) {
    if (!gpu.instance) return (cog_gfx_texture){};
    if (!take_answers()) return (cog_gfx_texture){};
    WGPUSurfaceTexture acquired = {};
    wgpuSurfaceGetCurrentTexture(gpu.surface, &acquired);
    if (acquired.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal) return (cog_gfx_texture){};
    cog_size size = {(int32_t)wgpuTextureGetWidth(acquired.texture), (int32_t)wgpuTextureGetHeight(acquired.texture)};
    WGPUTextureView view = wgpuTextureCreateView(acquired.texture, &(WGPUTextureViewDescriptor){
                                                                       .format = gpu.view_format,
                                                                       .dimension = WGPUTextureViewDimension_2D,
                                                                       .mipLevelCount = 1,
                                                                       .arrayLayerCount = 1,
                                                                       .aspect = WGPUTextureAspect_All,
                                                                   });
    set_screen(acquired.texture, view, size);
    cog_gfx_follow_screen(size);
    rendering = true;
    return gpu.screen_handle;
}

// Lets the frame's target go: the browser shows the canvas's texture itself, so presenting it does nothing.
void cog_gfx_present_window(void) {
    if (!rendering) return;
    rendering = false;
    wgpuSurfacePresent(gpu.surface);
    wgpuTextureViewRelease(gpu.screen->view);
    wgpuTextureRelease(gpu.screen->gpu);
    set_screen(nullptr, nullptr, cog_gfx_mip_size(&gpu.screen->texture, 0));
}

// Takes the answers, then makes the textures following the screen again at the test's size, if it changed; with no
// offscreen target yet, there is no target to give.
cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    if (!gpu.instance) return (cog_gfx_texture){};
    take_answers();
    if (gpu.device) cog_gfx_follow_screen(gpu.pixels());
    return (cog_gfx_texture){};
}

void cog_gfx_present_offscreen(void) {}

cog_gfx_format cog_gfx_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

void cog_gfx_pass_begin(const cog_gfx_pass *) {
    cog_fail_at_call("cog_gfx_pass_begin", "valid only inside the render callback");
}

void cog_gfx_pass_end(void) {
    cog_fail_at_call("cog_gfx_pass_end", "valid only inside the render callback");
}

void cog_gfx_set_pipeline(cog_gfx_pipeline) {
    cog_fail_at_call("cog_gfx_set_pipeline", "valid only inside the render callback");
}

void cog_gfx_set_vertex_buffers(const cog_gfx_buffer *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_vertex_buffers", "valid only inside the render callback");
}

void cog_gfx_set_binding(cog_gfx_slot, cog_gfx_bind) {
    cog_fail_at_call("cog_gfx_set_binding", "valid only inside the render callback");
}

void cog_gfx_set_viewport(cog_rect) {
    cog_fail_at_call("cog_gfx_set_viewport", "valid only inside the render callback");
}

void cog_gfx_set_scissor(cog_rect) {
    cog_fail_at_call("cog_gfx_set_scissor", "valid only inside the render callback");
}

void cog_gfx_set_group(uint32_t, const cog_gfx_bind *, uint32_t) {
    cog_fail_at_call("cog_gfx_set_group", "valid only inside the render callback");
}

void cog_gfx_set_index_buffer(cog_gfx_buffer, cog_gfx_index_format) {
    cog_fail_at_call("cog_gfx_set_index_buffer", "valid only inside the render callback");
}

void cog_gfx_draw(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw", "valid only inside the render callback");
}

void cog_gfx_draw_indexed(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_draw_indexed", "valid only inside the render callback");
}

void cog_gfx_draw_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indirect", "valid only inside the render callback");
}

void cog_gfx_draw_indexed_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_draw_indexed_indirect", "valid only inside the render callback");
}

void cog_gfx_dispatch(uint32_t, uint32_t, uint32_t) {
    cog_fail_at_call("cog_gfx_dispatch", "valid only inside the render callback");
}

void cog_gfx_dispatch_indirect(cog_gfx_buffer, uint64_t) {
    cog_fail_at_call("cog_gfx_dispatch_indirect", "valid only inside the render callback");
}

cog_gfx_readback cog_gfx_read_texture(cog_gfx_texture texture, const cog_gfx_texture_region *) {
    if (texture.id) cog_fail_at_call("cog_gfx_read_texture", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

cog_gfx_readback cog_gfx_read_buffer(cog_gfx_buffer buffer, uint64_t, uint64_t) {
    if (buffer.id) cog_fail_at_call("cog_gfx_read_buffer", "valid only inside the render callback");
    return (cog_gfx_readback){};
}

bool cog_gfx_has_device(void) {
    return gpu.device;
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

bool cog_gfx_rendering(void) {
    return rendering;
}

cog_gfx_targets cog_gfx_pass_targets(void) {
    return (cog_gfx_targets){};
}

cog_size cog_gfx_target_size(void) {
    return rendering ? cog_gfx_mip_size(&gpu.screen->texture, 0) : (cog_size){};
}

// ---- Error scopes, and what needs command encoders

// What the two scopes cog_gfx_catch_errors pushed caught, answered in a later frame: the object made or written into,
// held, NULL where nothing was made, and its GPU object at the call; and the first error's message.
typedef struct caught {
    cog_gfx_object *object;
    void *gpu;
    void (*refused)(cog_gfx_object *object, const char *why);
    uint32_t answers;
    bool failed;
    char why[cog_gfx_why_size];
} caught;

// Once both scopes have answered, an error is told to refused unless the object has been released, or no longer holds
// the GPU object it held, unmade or made again since.
static void scope_answered(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *to,
                           void *) {
    caught *c = to;
    if (!c->failed && status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError) {
        c->failed = true;
        snprintf(c->why, sizeof c->why, "%s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
    }
    if (++c->answers < 2) return;
    if (c->object) {
        if (c->failed && c->object->gpu == c->gpu && !__atomic_load_n(&c->object->released, __ATOMIC_ACQUIRE))
            c->refused(c->object, c->why);
        cog_gfx_object_drop(c->object);
    }
    cog_free(c);
}

void cog_gfx_catch_errors(void) {
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_OutOfMemory);
}

bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*refused)(cog_gfx_object *object, const char *why), char *) {
    if (fill && object->gpu) fill(object);
    caught *c = cog_alloc(sizeof *c);
    *c = (caught){.object = object->gpu ? object : nullptr, .gpu = object->gpu, .refused = refused};
    if (c->object) cog_gfx_object_hold(object);
    for (int i = 0; i < 2; i++)
        wgpuDevicePopErrorScope(gpu.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                            .callback = scope_answered,
                                                                            .userdata1 = c});
    return true;
}

// No bind group is made on the web yet: they come with the web's draws.
void cog_gfx_bind_groups_forget(const cog_gfx_object *) {}
void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout) {}

// Mips are generated by render passes, which come with the web's command encoders.
bool cog_gfx_generate_mips(cog_gfx_object *, uint32_t, uint32_t, char *why) {
    snprintf(why, cog_gfx_why_size, "mips are not generated on the web yet");
    return false;
}

// A texture grows by copies, which come with the web's command encoders; one that need not grow is left as it is.
bool cog_gfx_grow_texture(cog_gfx_object *texture, char *why) {
    if (texture->texture.type != COG_GFX_TEXTURE_2D_ARRAY ||
        cog_gfx_mip_layers(&texture->texture, 0) <= wgpuTextureGetDepthOrArrayLayers(texture->gpu))
        return true;
    snprintf(why, cog_gfx_why_size, "textures are not grown on the web yet");
    return false;
}
