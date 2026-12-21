// gfx's device on the web, through cog.js's webgpu.h: the instance, adapter and device, requested as the window opens,
// or as a test's offscreen run starts, and given some frames later, each answer delivered from
// wgpuInstanceProcessEvents as a frame's target is acquired; until the device comes, frames render nothing and uploads
// wait for it. No adapter or device ends the engine. The error scopes GPU objects are made and written in are answered
// then too, in a later frame, and so are readbacks' maps. The window's surface is the canvas's WebGPU context,
// configured in the browser's preferred format with its sRGB variant as a view format, opaque, once the device comes;
// each frame's target is the sRGB view of the canvas's texture, of the canvas's size then, which the textures following
// the screen take. A test's offscreen target is a BGRA8_SRGB texture of the test's size, made once the device comes.
// Everything else, objects, passes, draws, dispatches and readbacks, is gfx/builtin/gpu.h's shared code (api.md,
// Handles and formats, Passes, Readback; architecture.md, Graphics, Window and Errors; gfx.h).
//
// Device loss (architecture.md, Resources, Device loss): the browser tells of a lost device through its lost callback,
// as it drops a background tab's GPU process or the page's own script destroys it, and gfx_api->lose_device destroys it
// at the next acquire. Either way the device, its queue and its adapter are let go at once, so the browser's report of
// a device cog destroyed itself is never delivered, and from then until the new device comes there is no device: frames
// render nothing and uploads wait, as before the first. A browser's adapter gives one device only, so a new adapter is
// asked for, then a device, each given at a later frame's acquire; with it the canvas is configured again, gfx's shared
// loss.c loses what the old device held, requests its ids again and records the lost event, and the uploads waiting are
// made. The shared code's bind groups, uniform blocks, mips objects and readbacks' copies are let go with the old
// device, and a test's offscreen target is made again on the new one. That frame renders nothing either, so, as
// natively, none renders between the loss and the lost event's update. No new adapter or device ends the engine.
//
// All of it is the main thread's, but the formats and the adapter's info, which any thread reads.

#include "gfx/builtin/gpu.h"
#include "gfx/builtin/web/web.h"
#include "cog.h"
#include "core/api.h"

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
    core_api->fail_engine("cog_run: %s: %.*s", what, length(why), why.data);
}

static WGPUStringView string_view(const char *text) {
    return (WGPUStringView){text, WGPU_STRLEN};
}

static void uncaptured_error(WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *, void *) {
    core_api->fail_later("the GPU device: %s error: %.*s", cog_gfx_error_name(type), length(message), message.data);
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
    cog_resource res = core_api->new_resource_id();
    gpu.screen->handle = res.id;
    gpu.screen_handle.id =
        core_api->resource_put_part(res, &cog_gfx_texture_resource, gpu.screen, COG_RESOURCE_READY, "cog_run");
    __atomic_store_n(&screen_format, screen, __ATOMIC_RELEASE);
}

// Makes the offscreen target at size, in place of the one before, if any: the handle stays.
static void make_offscreen_target(cog_size size) {
    if (gpu.screen->gpu) {
        wgpuTextureViewRelease(gpu.screen->view);
        wgpuTextureRelease(gpu.screen->gpu);
    }
    WGPUTexture texture = wgpuDeviceCreateTexture(
        gpu.device, &(WGPUTextureDescriptor){
                        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                                 WGPUTextureUsage_TextureBinding,
                        .dimension = WGPUTextureDimension_2D,
                        .size = {(uint32_t)size.w, (uint32_t)size.h, 1},
                        .format = gpu.view_format,
                        .mipLevelCount = 1,
                        .sampleCount = 1,
                    });
    set_screen(texture, wgpuTextureCreateView(texture, nullptr), size);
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

bool gfx_is_format_supported(cog_gfx_format format) {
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
    if (gpu.surface)
        configure_canvas();
    else
        make_offscreen_target(gpu.pixels());
    if (gpu.lost) {
        gpu.lost = false;
        cog_gfx_lose_made();
    }
    cog_gfx_upload_waiting();
}

static void request_adapter(void);

// Lets the lost device go, its queue and adapter with it, and what the shared code made on it, and asks for a new
// adapter, then a new device: until it comes there is no device. A lost device's own report, if still to come, is never delivered once it is let go.
static void lose_device(void) {
    cog_gfx_readbacks_abandon();
    cog_gfx_bind_groups_forget_all();
    cog_gfx_uniforms_lose();
    cog_gfx_mips_lose();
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

// The canvas's surface is never taken back, so there is none to let go of.
void cog_gfx_drop_surface(void) {}

// The device, with no surface, and the offscreen target in the screen format desktops have, BGRA8_SRGB, made once the
// device comes, of the test's size.
void cog_gfx_open_offscreen(cog_size (*pixels)(void)) {
    gpu.pixels = pixels;
    gpu.view_format = WGPUTextureFormat_BGRA8UnormSrgb;
    make_instance();
    make_screen();
    request_adapter();
}

WGPUQueue cog_gfx_queue(void) {
    return gpu.queue;
}

bool cog_gfx_makes_indirect_buffers(void) {
    return true;
}

// ---- Frames

// Destroys the device for a loss gfx_api->lose_device asked for, if there is one, then delivers the answers that came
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
    return cog_gfx_frame_begin(gpu.screen, gpu.screen_handle);
}

// Submits the frame's commands and lets its target go: the browser shows the canvas's texture itself, so presenting it
// does nothing.
void cog_gfx_present_window(void) {
    if (!cog_gfx_rendering()) return;
    cog_gfx_frame_end(true);
    wgpuSurfacePresent(gpu.surface);
    wgpuTextureViewRelease(gpu.screen->view);
    wgpuTextureRelease(gpu.screen->gpu);
    set_screen(nullptr, nullptr, cog_gfx_mip_size(&gpu.screen->texture, 0));
}

// Takes the answers, then once there is a device, gives the offscreen target, made again first at the test's size if
// it changed.
cog_gfx_texture cog_gfx_acquire_offscreen(void) {
    if (!gpu.instance || !take_answers() || !gpu.screen->gpu) return (cog_gfx_texture){};
    cog_size size = gpu.pixels();
    if ((uint32_t)size.w != wgpuTextureGetWidth(gpu.screen->gpu) ||
        (uint32_t)size.h != wgpuTextureGetHeight(gpu.screen->gpu))
        make_offscreen_target(size);
    return cog_gfx_frame_begin(gpu.screen, gpu.screen_handle);
}

// Submits the frame's commands, and if it read back, waits for the copies' maps and lands them, so a test's readbacks
// land in the step that started them, as natively.
void cog_gfx_present_offscreen(void) {
    if (!cog_gfx_rendering() || !cog_gfx_frame_end(true)) return;
    cog_gfx_web_poll();
}

void cog_gfx_web_poll(void) {
    cog_gfx_web_wait_for_maps();
    wgpuInstanceProcessEvents(gpu.instance);
}

cog_gfx_format gfx_get_screen_format(void) {
    return (cog_gfx_format)__atomic_load_n(&screen_format, __ATOMIC_ACQUIRE);
}

bool cog_gfx_has_device(void) {
    return gpu.device;
}

WGPUDevice cog_gfx_device(void) {
    return gpu.device;
}

cog_size cog_gfx_target_size(void) {
    return cog_gfx_rendering() ? cog_gfx_mip_size(&gpu.screen->texture, 0) : (cog_size){};
}

// ---- Error scopes

// What the two scopes cog_gfx_catch_errors pushed caught, answered in a later frame: the object made or written into,
// held, and its GPU object at the call, or NULL where no object was made; and the first error's message.
typedef struct caught {
    cog_gfx_object *object;
    void *gpu;
    void (*refused)(cog_gfx_object *object, const char *why);
    uint32_t answers;
    bool failed;
    char why[cog_gfx_why_size];
} caught;

// Once both scopes have answered, an error is told to refused unless the object has been released, or no longer holds
// the GPU object it held, unmade or made again since; with no object, it is logged.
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
    } else if (c->failed) {
        core_api->fail_later("the GPU device: %s", c->why);
    }
    core_api->free(c);
}

void cog_gfx_catch_errors(void) {
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_OutOfMemory);
}

// Pops both scopes into c, which they answer in a later frame.
static void pop_scopes(caught *c) {
    for (int i = 0; i < 2; i++)
        wgpuDevicePopErrorScope(gpu.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents,
                                                                            .callback = scope_answered,
                                                                            .userdata1 = c});
}

bool cog_gfx_caught(char *) {
    pop_scopes(core_api->alloc_zero(sizeof(caught)));
    return true;
}

bool cog_gfx_object_caught(cog_gfx_object *object, void (*fill)(cog_gfx_object *object),
                           void (*refused)(cog_gfx_object *object, const char *why), char *) {
    if (fill && object->gpu) fill(object);
    caught *c = core_api->alloc(sizeof *c);
    *c = (caught){.object = object->gpu ? object : nullptr, .gpu = object->gpu, .refused = refused};
    if (c->object) cog_gfx_object_hold(object);
    pop_scopes(c);
    return true;
}

// The browser finishes the work submitted, and the page never exits under it.
void cog_gfx_wait_for_gpu(void) {}

// From the loss until the new device has come.
bool cog_gfx_device_lost(void) {
    return gpu.lost;
}
